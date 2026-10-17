#pragma once
#include "CircleGalleryModel.h"
#include "CircleInstallationRender.h"

namespace circle {
namespace gallery {
template<class Canvas> void centered(Canvas& c,const char* text,int y,uint16_t color=0xFFFF) {
  c.setTextSize(2);c.setTextColor(color,0);c.setCursor(120-int(strlen(text))*6,y);c.print(text);
}
template<class Canvas> void renderMenu(Canvas& c,int selected) {
  c.fillScreen(0);c.drawCircle(120,120,105,0x2104);
  static const char* actions[]={"HELP","SENSORS","SAVE SETTINGS","BACK"};
  centered(c,"GALLERY",48,0xBDF7);centered(c,selected<AppCount?appTitle(selected):actions[selected-AppCount],102,0x07FF);
  centered(c,"TURN TO CHOOSE",142,0xBDF7);centered(c,"CLICK TO OPEN",168,0xBDF7);
  char line[16];snprintf(line,sizeof(line),"%d / %u",selected+1,MenuCount);centered(c,line,192,0x8410);
}
template<class Canvas> void renderHelp(Canvas& c,uint8_t app,int page) {
  c.fillScreen(0);centered(c,"CONTROLS",38,0xBDF7);
  if(page==0) {
    centered(c,appTitle(app),76,0x07FF);centered(c,"DOUBLE CLICK",110);
    centered(c,"OPEN GALLERY",134);centered(c,"TURN FOR HELP",174,0xBDF7);
  } else if(page==1) {
    static const char* turns[]={"TURN = RHYTHM","TURN = ROTATE","TURN = ENERGY","TURN = PAST","TURN = FLOW","TURN = SENSOR","TURN = PAGE"};
    static const char* middles[]={"HOLD + TURN","TOUCH = BEATS","CLICK = SOURCE","TOUCH = SEEK","TOUCH = PULL","HOLD + TURN","CLICK = VIEW"};
    static const char* bottoms[]={"ADJUST PULL","CLICK = MUTE","HOLD = PAUSE","CLICK = LIVE/HOLD","CLICK = REVERSE","CHANGE WINDOW","HOLD = FREEZE"};
    centered(c,turns[app],80);centered(c,middles[app],112);centered(c,bottoms[app],140);
  } else {
    static const char* tops[]={"CLICK = SCENE","HOLD + TURN","HOLD + TURN","HOLD + TURN","HOLD + TURN","CLICK = LIVE/HOLD","HOLD + TURN"};
    static const char* middles[]={"HOLD = SOLO","GROUP TEMPO","CHANGE COLOR","CHANGE WINDOW","CHANGE COLOR","HOLD = LIVE","CHANGE WINDOW"};
    static const char* bottoms[]={"GRAVITY: BOOST","HOLD = LENGTH","TOUCH TO BEND","HOLD = BOOKMARK","HOLD = PAUSE","GAPS = NO DATA","TOUCH = WINDOW"};
    centered(c,tops[app],80);centered(c,middles[app],112);centered(c,bottoms[app],140);
  }
  centered(c,"CLICK TO RETURN",182,0x8410);
}
template<class Canvas> void renderRhythm(Canvas& c,const Rhythm& rhythm,const Members& members,
    const GroupClock& clock,uint16_t node,uint32_t now,bool enabled) {
  c.fillScreen(0);uint16_t own=garden::identityColor(node);
  uint8_t current=rhythm.step(clock.beat);
  for(uint8_t i=0;i<rhythm.length;++i) {
    float a=i*garden::Tau/rhythm.length-garden::Tau/4;
    int x=120+cosf(a)*95,y=120+sinf(a)*95;
    c.drawCircle(x,y,5,0x4208);
    if(rhythm.hasBeat(i))c.fillCircle(x,y,4,rhythm.muted?0x4208:own);
    if(i==current)c.drawCircle(x,y,8,rhythm.hit(i)?0xFFFF:own);
  }
  for(const auto& p:members.items)if(enabled && p.app==258 && p.fresh(now)) {
    Rhythm other;if(!other.decode(p.data,p.size))continue;
    float a=other.step(clock.beat)*garden::Tau/other.length-garden::Tau/4;
    c.fillCircle(120+cosf(a)*78,120+sinf(a)*78,3,garden::identityColor(p.id));
  }
  char label[24];snprintf(label,sizeof(label),"%.0f BPM",double(clock.bpm));centered(c,label,86,own);
  snprintf(label,sizeof(label),"%u STEP LOOP",rhythm.length);centered(c,label,114,0xBDF7);
  centered(c,rhythm.muted?"MUTED":"PLAYING",142,rhythm.muted?0x8410:own);
}
template<class Canvas> void renderWeave(Canvas& c,const Weave& weave,uint16_t node,const RadioMaterial& signal,bool held=false) {
  c.fillScreen(0);
  for(uint8_t strand=0;strand<6;++strand) {
    int px=0,py=0;
    for(uint8_t i=0;i<=64;++i) {
      float t=i*garden::Tau/64;
      float r=.18f+strand*.12f+.04f*sinf(t*3+weave.wave*garden::Tau)+(.02f+weave.value*.08f)*sinf(t*2-weave.wave*garden::Tau);
      float a=t+weave.rotation*garden::Tau+strand*.13f;
      int x=120+cosf(a)*100*r,y=120+sinf(a)*100*r;
      if(i)c.drawLine(px,py,x,y,garden::color(weave.hue+strand*.055f,.3f+strand*.11f));
      px=x;py=y;
    }
  }
  char value[24];snprintf(value,sizeof(value),held?"%.0f HUE":"%.0f ENERGY",double(held?weave.hue*360:weave.intensity*100));
  centered(c,value,100,garden::identityColor(node));
  if(weave.frozen)snprintf(value,sizeof(value),"PAUSED");
  else if(weave.source==Weave::Signal && !signal.fresh)snprintf(value,sizeof(value),"RADIO WAIT");
  else snprintf(value,sizeof(value),"%s %.0f%%",weave.source==Weave::Signal?"RADIO":weave.source==Weave::Touch?"TOUCH":"MOTION",double(weave.value*100));
  centered(c,value,128,0xBDF7);
}
inline const char* traceChannel(uint8_t channel) {
  static const char* names[]={"RADIO dBm","DIAL ENERGY %","TOUCH RADIUS %","PEER COUNT","CLOCK ERROR ms"};return names[channel];
}
inline bool traceValue(const TraceSample& s,uint8_t channel,float& value,float& normalized) {
  if(channel==0) {value=s.rssi;normalized=unit((value+100)/70);return s.flags&2;}
  if(channel==1) {normalized=s.motion/65535.f;value=normalized*100;return true;}
  if(channel==2) {normalized=(s.flags&1)?s.radius/65535.f:0;value=normalized*100;return true;}
  if(channel==3) {value=s.peers;normalized=value/15;return true;}
  value=s.clockError;normalized=unit(.5f+value/150);return s.flags&4;
}
template<class Canvas> void renderTrace(Canvas& c,const TraceView& view,const History& history,uint16_t node,bool microscope) {
  c.fillScreen(0);uint16_t own=garden::identityColor(node);char line[24];
  centered(c,microscope?"TIME MICROSCOPE":"OBSERVATORY",42,0xBDF7);
  centered(c,traceChannel(view.channel),64,0xBDF7);
  uint16_t age=view.age(history);const TraceSample* selected=history.ago(age);
  float value=0,normalized=0;bool valid=selected && traceValue(*selected,view.channel,value,normalized);
  if(valid)snprintf(line,sizeof(line),"%.0f",double(value));else snprintf(line,sizeof(line),"WAITING");
  centered(c,line,88,own);
  uint16_t window=TraceView::window(view.scale);bool previous=false;int px=0,py=0;
  for(int x=32;x<=208;++x) {
    uint16_t offset=age+uint32_t(208-x)*(window-1)/176;
    const TraceSample* sample=history.ago(offset);
    bool ok=sample && traceValue(*sample,view.channel,value,normalized);
    int y=ok?154-lroundf(normalized*38):154;
    if(ok && previous)c.drawLine(px,py,x,y,own);
    previous=ok;px=x;py=y;
  }
  c.drawLine(32,156,208,156,0x4208);
  if(view.hasMark(history)) {
    uint16_t markAge=history.age(view.bookmark);
    if(markAge>=age && markAge<age+window) {int x=208-uint32_t(markAge-age)*176/(window-1);c.drawLine(x,112,x,158,0xFFFF);}
  }
  if(!selected || !history.ago(0))snprintf(line,sizeof(line),"COLLECTING");
  else if(view.live)snprintf(line,sizeof(line),"LIVE  %us",unsigned(window/10));
  else snprintf(line,sizeof(line),"-%.1fs  %us",double(uint32_t(history.ago(0)->tick-selected->tick)*.001f),unsigned(window/10));
  centered(c,line,170,view.live?own:0xBDF7);
  centered(c,view.expired(history)?"HISTORY EXPIRED":microscope?(view.hasMark(history)?"BOOKMARK SET":"TOUCH TO SEEK"):(view.live?"CLICK TO HOLD":"CLICK FOR LIVE"),190,0x8410);
}
template<class Canvas> void renderLoom(Canvas& c,const Loom& loom,const Members& members,uint16_t node,uint32_t now,bool enabled) {
  c.fillScreen(0);
  for(uint8_t n=0;n<Loom::Count;++n) {
    const auto& p=loom.particles[n];
    for(uint8_t j=Loom::Trail-1;j>0;--j)c.drawLine(120+p.x[j]*100,120+p.y[j]*100,120+p.x[j-1]*100,120+p.y[j-1]*100,garden::color(loom.hue+n*.006f,.2f+.65f*(Loom::Trail-j)/Loom::Trail));
  }
  if(loom.touching)c.drawCircle(120+loom.focusX*90,120+loom.focusY*90,7,garden::identityColor(node));
  for(const auto& p:members.items)if(enabled && p.app==265 && p.fresh(now)) {
    LoomControl other;if(other.decode(p.data,p.size) && other.touching)c.drawCircle(120+other.focusX*90,120+other.focusY*90,7,garden::identityColor(p.id));
  }
  char line[24];snprintf(line,sizeof(line),"%.0f FLOW",double(loom.energy*100));centered(c,line,84,garden::identityColor(node));
  centered(c,loom.frozen?"PAUSED":loom.reverse?"COUNTER FLOW":"FIELD LOOM",112,0xBDF7);
}
} // namespace gallery
} // namespace circle
