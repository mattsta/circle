#pragma once
#include "CircleWire.h"
#include <math.h>
#include <stdio.h>

namespace circle { namespace metrics {
constexpr uint16_t AppId=267;
constexpr uint8_t Slots=8;
inline float readFloat(const uint8_t* p) {uint32_t bits=read32(p);float value;memcpy(&value,&bits,4);return value;}
struct Slot {
  uint32_t epoch=0,revision=0,at=0;
  uint16_t ttl=5000,age=65535;
  uint8_t flags=0,precision=1;
  float value=0,low=0,high=1;
  float plotLow=0,plotHigh=1;
  char label[11]{},unit[4]{};
  uint8_t plot[64]{},pending[64]{},mask[4]{},pendingMask[4]{},parts=0;
  uint8_t window=255,pendingWindow=255;
  uint32_t plotRevision=0;
  bool expired=false;
  bool stale(uint32_t now) const {return expired || !epoch || uint64_t(uint32_t(now-at))+age>=ttl;}
  bool valid(uint32_t now) const {return (flags&1) && !stale(now);}
};
struct Page {
  uint8_t kind=0,count=0,slots[3]{};
  char title[11]{};
  bool same(const Page& other) const {return kind==other.kind && count==other.count && !memcmp(slots,other.slots,3) && !strcmp(title,other.title);}
};
struct PairedPlot {
  uint8_t data[2][64]{},mask[2][4]{};
  float low[2]{},high[2]{};
  uint32_t epoch=0,revision=0;
  uint8_t window=255;
};
struct Lens {
  Slot slots[Slots],heldSlot,heldSecond,heldThird;
  Page pages[4],pendingPages[4];
  uint8_t pageCount=0,page=0,pageParts=0,pendingCount=0;
  uint32_t configEpoch=0,pendingEpoch=0;
  PairedPlot plots[4],heldPlot;
  uint8_t selected=0,window=0;
  bool gauge=false,held=false,touchDown=false;
  uint32_t accepted=0,rejected=0;
  uint8_t visible() const {return pageCount?2:1;}
  uint8_t slotAt(uint8_t row) const {return pageCount?pages[page].slots[row]:selected;}
  const Slot& view(uint8_t row=0) const {return held?(row==0?heldSlot:row==1?heldSecond:heldThird):slots[slotAt(row)];}
  void tick(uint32_t now) {for(auto& slot:slots)if(slot.stale(now))slot.expired=true;if(held) {if(heldSlot.stale(now))heldSlot.expired=true;if(heldSecond.stale(now))heldSecond.expired=true;if(heldThird.stale(now))heldThird.expired=true;}}
  bool selectPage(uint8_t index) {if(index>=pageCount)return false;page=index;selected=pages[page].slots[0];held=false;return true;}
  void selectSlot(uint8_t index) {
    held=false;if(pageCount) {for(uint8_t i=0;i<pageCount;++i)for(uint8_t row=0;row<pages[i].count;++row)if(pages[i].slots[row]==index) {selectPage(i);return;}}
    else selected=index;
  }
  void turn(int steps,bool clutch) {
    held=false;
    if(clutch)window=(int(window)+steps%3+3)%3;
    else if(pageCount)selectPage((int(page)+steps%pageCount+pageCount)%pageCount);
    else {selected=(int(selected)+steps%Slots+Slots)%Slots;held=false;}
  }
  void hold() {if(!held) {heldSlot=slots[slotAt(0)];if(pageCount) {heldSecond=slots[slotAt(1)];heldPlot=plots[page];if(pages[page].count==3)heldThird=slots[slotAt(2)];}}held=!held;}
  void touch(bool down) {if(down && !touchDown) {window=(window+1)%3;held=false;}touchDown=down;}
  void encode(uint8_t* p) const {p[0]=1;p[1]=selected;p[2]=window;p[3]=gauge;}
  bool decode(const uint8_t* p,size_t size) {
    if(size!=4 || p[0]!=1 || p[1]>=Slots || p[2]>2 || p[3]>1)return false;
    selectSlot(p[1]);window=p[2];gauge=p[3];held=false;return true;
  }
  static bool validState(const uint8_t* p,size_t size) {return size==4 && p[0]==1 && p[1]<Slots && p[2]<3 && p[3]<2;}
  bool ingest(const uint8_t* p,size_t size,uint32_t now,bool chart=false) {
    bool ok=chart?acceptChart(p,size):acceptMeta(p,size,now);
    if(ok && chart)updatePairs();
    if(ok)++accepted;else ++rejected;return ok;
  }
  bool configure(const uint8_t* p,size_t size) {
    if(size!=22 || p[0]!=1 || !read32(p+1) || p[6]>4)return false;
    uint32_t epoch=read32(p+1);
    if(!p[6]) {
      for(uint8_t i=5;i<22;++i)if(p[i])return false;
      if(configEpoch!=epoch)for(auto& slot:slots)slot=Slot{};
      configEpoch=epoch;pageCount=0;page=0;pageParts=0;pendingEpoch=0;held=false;return true;
    }
    if(p[5]>=p[6] || p[7]<1 || p[7]>2 || (p[8]!=2 && p[8]!=3) || !printable(p+12,10))return false;
    Page entry;entry.kind=p[7];entry.count=p[8];
    for(uint8_t i=0;i<3;++i) {
      if(i>=entry.count) {if(p[9+i])return false;continue;}
      if(p[9+i]>=Slots)return false;
      for(uint8_t j=0;j<i;++j)if(p[9+i]==entry.slots[j])return false;
      entry.slots[i]=p[9+i];
    }
    memcpy(entry.title,p+12,10);entry.title[10]=0;
    if(epoch==configEpoch) return pageCount==p[6] && pages[p[5]].same(entry);
    if(epoch!=pendingEpoch) {pendingEpoch=epoch;pendingCount=p[6];pageParts=0;}
    if(pendingCount!=p[6])return false;
    if(pageParts&(1<<p[5]))return pendingPages[p[5]].same(entry);
    pendingPages[p[5]]=entry;pageParts|=1<<p[5];
    if(pageParts==uint8_t((1<<pendingCount)-1)) {
      for(uint8_t i=0;i<pendingCount;++i)pages[i]=pendingPages[i];
      pageCount=pendingCount;page=0;for(uint8_t i=0;i<pageCount;++i)if(pages[i].slots[0]==selected)page=i;
      selected=pages[page].slots[0];held=false;configEpoch=epoch;
      for(auto& slot:slots)slot=Slot{};
      for(auto& plot:plots)plot=PairedPlot{};
    }
    return true;
  }
private:
  void updatePairs() {
    for(uint8_t i=0;i<pageCount;++i) {
      const Slot& a=slots[pages[i].slots[0]];const Slot& b=slots[pages[i].slots[1]];
      if(a.epoch!=configEpoch || b.epoch!=configEpoch || !a.plotRevision || a.plotRevision!=b.plotRevision || a.window!=b.window)continue;
      if(pages[i].kind==2 && (a.plotLow!=b.plotLow || a.plotHigh!=b.plotHigh))continue;
      PairedPlot& plot=plots[i];plot.epoch=configEpoch;plot.revision=a.plotRevision;plot.window=a.window;
      const Slot* rows[]={&a,&b};
      for(uint8_t row=0;row<2;++row) {memcpy(plot.data[row],rows[row]->plot,64);memcpy(plot.mask[row],rows[row]->mask,4);plot.low[row]=rows[row]->plotLow;plot.high[row]=rows[row]->plotHigh;}
    }
  }
  static bool printable(const uint8_t* p,uint8_t n) {
    if(!p[0])return false;bool zero=false;
    for(uint8_t i=0;i<n;++i) {if(!p[i])zero=true;else if(zero || p[i]<32 || p[i]>126)return false;}
    return true;
  }
  bool acceptMeta(const uint8_t* p,size_t size,uint32_t now) {
    if(size!=41 || p[0]!=1 || p[1]>=Slots || (p[2]!=0 && p[2]!=1 && p[2]!=3 && p[2]!=5) || p[3]>3 || !read32(p+4) || !read32(p+8) || read16(p+12)<1000 || read16(p+12)>60000)return false;
    float value=readFloat(p+16),low=readFloat(p+20),high=readFloat(p+24);
    if(!isfinite(value) || !isfinite(low) || !isfinite(high) || !(low<high) || !printable(p+28,10) || !printable(p+38,3))return false;
    for(uint8_t i=0;i<pageCount;++i)for(uint8_t row=0;row<pages[i].count;++row)if(pages[i].slots[row]==p[1]) {
      if(pages[i].kind==2?(row==2?memcmp(p+38,"dBm",3):memcmp(p+38,"B/s",3)):(p[38]!='%' || p[39] || p[40]))return false;
      if(pages[i].kind==1 && (low!=0 || high!=100))return false;
    }
    Slot& s=slots[p[1]];uint32_t epoch=read32(p+4),revision=read32(p+8);
    if(pageCount && epoch!=configEpoch)return false;
    if(s.epoch==epoch && s.revision && int32_t(revision-s.revision)<=0)return false;
    if(s.epoch!=epoch)s=Slot{};
    s.epoch=epoch;s.revision=revision;s.at=now;s.ttl=read16(p+12);s.age=read16(p+14);s.flags=p[2];s.precision=p[3];
    s.expired=false;s.value=value;s.low=low;s.high=high;memcpy(s.label,p+28,10);s.label[10]=0;memcpy(s.unit,p+38,3);s.unit[3]=0;
    s.parts=0;s.pendingWindow=255;return true;
  }
  bool acceptChart(const uint8_t* p,size_t size) {
    if(size!=37 || p[0]!=1 || p[1]>=Slots || p[10]>2 || p[11]>3)return false;
    Slot& s=slots[p[1]];
    if(!s.epoch || s.epoch!=read32(p+2) || s.revision!=read32(p+6) || s.low!=readFloat(p+13) || s.high!=readFloat(p+17))return false;
    if(s.pendingWindow!=255 && s.pendingWindow!=p[10])return false;
    uint8_t chunk=p[11];
    for(uint8_t i=0;i<8;++i)if(p[21+i*2]>p[22+i*2])return false;
    if(s.parts&(1<<chunk))return s.pendingMask[chunk]==p[12] && !memcmp(s.pending+chunk*16,p+21,16);
    s.pendingWindow=p[10];memcpy(s.pending+chunk*16,p+21,16);s.pendingMask[chunk]=p[12];s.parts|=1<<chunk;
    if(s.parts==15) {memcpy(s.plot,s.pending,64);memcpy(s.mask,s.pendingMask,4);s.window=s.pendingWindow;s.plotRevision=s.revision;s.plotLow=s.low;s.plotHigh=s.high;}
    return true;
  }
};
inline void formatValue(char* out,size_t size,float value,uint8_t precision) {
  if(fabsf(value)>=1e16f) {snprintf(out,size,"%.2g",double(value));return;}
  if(value && fabsf(value)<powf(10,-int(precision))) {snprintf(out,size,"%.2g",double(value));return;}
  const char* suffix="";
  if(fabsf(value)>=1e12f) {value/=1e12f;suffix="T";}
  else if(fabsf(value)>=1e9f) {value/=1e9f;suffix="G";}
  else if(fabsf(value)>=1e6f) {value/=1e6f;suffix="M";}
  else if(fabsf(value)>=1e3f) {value/=1e3f;suffix="k";}
  snprintf(out,size,"%.*f%s",precision,value,suffix);
}
inline uint16_t ink(const Slot& s,uint16_t own,uint32_t now) {return s.valid(now)?(s.flags&4?0xF800:s.flags&2?0xFFE0:own):0x8410;}
inline void formatRate(char* out,size_t size,float value) {
  if(fabsf(value)>=1e16f) {snprintf(out,size,"%.1eB/s",double(value));return;}
  float rate=value;const char* prefix="";
  if(fabsf(rate)>=1e12f) {rate/=1e12f;prefix="T";}
  else if(fabsf(rate)>=1e9f) {rate/=1e9f;prefix="G";}
  else if(fabsf(rate)>=1e6f) {rate/=1e6f;prefix="M";}
  else if(fabsf(rate)>=1e3f) {rate/=1e3f;prefix="k";}
  snprintf(out,size,"%.*f%sB/s",prefix[0]?1:0,double(rate),prefix);
}
template<class Canvas> void renderDashboard(Canvas& c,const Lens& lens,uint16_t own,uint32_t now) {
  c.fillScreen(0);const Page& page=lens.pages[lens.page];char line[32],value[24];
  auto center=[&](const char* text,int y,uint16_t color) {c.setTextSize(2);c.setTextColor(color,0);c.setCursor(120-int(strlen(text))*6,y);c.print(text);};
  center(page.title,30,0xBDF7);
  const PairedPlot& plot=lens.held?lens.heldPlot:lens.plots[lens.page];
  bool plotted=plot.epoch==lens.configEpoch && plot.window==lens.window && plot.revision;
  for(uint8_t row=0;row<2;++row) {
    const Slot& s=lens.view(row);const char* label=page.kind==1?(row==0?"CPU BUSY":"MEM USED"):(row==0?"RX":"TX");
    if(!(s.flags&1))snprintf(value,sizeof(value),"--");
    else if(page.kind==2)formatRate(value,sizeof(value),s.value);
    else {char number[16];formatValue(number,sizeof(number),s.value,1);snprintf(value,sizeof(value),"%s%%",number);}
    snprintf(line,sizeof(line),"%s %s",label,value);center(line,row?112:56,ink(s,own,now));
    uint16_t color=s.valid(now)?(row==0?0x07FF:0xFD20):0x4208;
    int bottom=row?158:102;
    if(lens.gauge) {
      c.drawLine(36,bottom-8,204,bottom-8,0x4208);
      float fraction=fmaxf(0,fminf(1,(s.value-s.low)/(s.high-s.low)));
      if(s.flags&1)for(uint8_t y=0;y<3;++y)c.drawLine(36,bottom-10+y,36+fraction*168,bottom-10+y,color);
    } else if(plotted) {
      bool previous=false;int px=0,py=0;
      for(uint8_t i=0;i<32;++i) {
        int x=36+i*168/31;bool valid=plot.mask[row][i/8]&(1<<(i%8));
        int high=bottom-plot.data[row][i*2+1]*22/255,low=bottom-plot.data[row][i*2]*22/255;
        if(valid) {c.drawLine(x,high,x,low,color);if(previous)c.drawLine(px,py,x,(high+low)/2,color);}
        previous=valid;px=x;py=(high+low)/2;
      }
    }
  }
  if(page.kind==1) {
    const Slot* disk=page.count==3?&lens.view(2):nullptr;
    if(disk && disk->valid(now)) {formatValue(value,sizeof(value),disk->value,1);snprintf(line,sizeof(line),"DISK USED %.16s%%",value);}
    else snprintf(line,sizeof(line),"DISK USED --");
    center(line,172,disk?ink(*disk,own,now):0x8410);
  } else {
    const Slot* wifi=page.count==3?&lens.view(2):nullptr;
    if(!wifi || !wifi->epoch || !(wifi->flags&1))snprintf(line,sizeof(line),"WIFI N/A");
    else if(wifi->stale(now))snprintf(line,sizeof(line),"WIFI STALE");
    else snprintf(line,sizeof(line),"WIFI %.0fdBm",double(wifi->value));
    center(line,172,wifi?ink(*wifi,own,now):0x8410);
  }
  const Slot& a=lens.view(0);const Slot& b=lens.view(1);
  bool first=a.valid(now),second=b.valid(now);
  const char* status=!a.epoch && !b.epoch?"WAIT":!(a.flags&1) && !(b.flags&1)?"MISSING":!first && !second?"STALE":!first || !second?"PARTIAL":lens.held?"HELD":(a.flags|b.flags)&4?"CRITICAL":(a.flags|b.flags)&2?"WARNING":!lens.gauge && !plotted?"SYNC":"LIVE";
  if(lens.held && (!first || !second))status="HELD OLD";
  static const char* windows[]={"1m","1h","24h"};snprintf(line,sizeof(line),"%s %s",windows[lens.window],status);center(line,194,first && second?0xBDF7:0x8410);
}
template<class Canvas> void render(Canvas& c,const Lens& lens,uint16_t own,uint32_t now) {
  if(lens.pageCount) {renderDashboard(c,lens,own,now);return;}
  c.fillScreen(0);const Slot& s=lens.view();char line[24];
  auto center=[&](const char* text,int y,uint16_t color) {c.setTextSize(2);c.setTextColor(color,0);c.setCursor(120-int(strlen(text))*6,y);c.print(text);};
  center(s.epoch?s.label:"METRICS LENS",42,0xBDF7);
  uint16_t ink=s.valid(now)?(s.flags&4?0xF800:s.flags&2?0xFFE0:own):0x8410;
  if(s.flags&1)formatValue(line,sizeof(line),s.value,s.precision);else snprintf(line,sizeof(line),"WAITING");
  char combined[32];snprintf(combined,sizeof(combined),"%s %s",line,s.epoch?s.unit:"");center(combined,80,ink);
  if(s.epoch) {char low[16],high[16];bool plotted=!lens.gauge && s.plotRevision && s.window==lens.window;formatValue(low,sizeof(low),plotted?s.plotLow:s.low,s.precision);formatValue(high,sizeof(high),plotted?s.plotHigh:s.high,s.precision);snprintf(line,sizeof(line),"%.8s..%.8s",low,high);center(line,120,0x8410);}
  if(lens.gauge && s.epoch) {
    c.drawLine(32,156,208,156,0x4208);float amount=fmaxf(0,fminf(1,(s.value-s.low)/(s.high-s.low)));
    c.drawLine(32,154,32+176*amount,154,ink);c.drawLine(32,155,32+176*amount,155,ink);
  } else if(s.window==lens.window && s.plotRevision) {
    bool previous=false;int px=0,py=0;
    for(uint8_t i=0;i<32;++i) {
      int x=34+i*172/31;bool valid=s.mask[i/8]&(1<<(i%8));
      int high=168-s.plot[i*2+1]*28/255,low=168-s.plot[i*2]*28/255;
      if(valid) {c.drawLine(x,high,x,low,ink);if(previous)c.drawLine(px,py,x,(high+low)/2,ink);}
      previous=valid;px=x;py=(high+low)/2;
    }
  }
  static const char* windows[]={"1 MIN","1 HOUR","24H ROLL"};
  snprintf(line,sizeof(line),"%u/8  %s",lens.selected+1,windows[lens.window]);center(line,176,0xBDF7);
  const char* status=!s.epoch?"CONNECT HOST":s.stale(now)?(lens.held?"HELD STALE":"STALE"):!(s.flags&1)?"MISSING":lens.held?"HELD":s.flags&4?"CRITICAL":s.flags&2?"WARNING":"LIVE";
  center(status,198,ink);
}
} }
