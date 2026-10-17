#pragma once
#include "CircleParticles.h"
#include "CircleGardenMotion.h"
#include "CircleGalleryInstruments.h"
#include "CircleMetrics.h"
#include <stdlib.h>

namespace circle {
namespace gallery {
constexpr uint16_t ShellId=263,WeaveId=264;
constexpr uint8_t AppCount=7,MenuCount=AppCount+4;
inline uint16_t appId(uint8_t index) { static const uint16_t ids[]={256,258,WeaveId,257,265,266,metrics::AppId};return index<AppCount?ids[index]:0; }
inline const char* appName(uint8_t index) { static const char* names[]={"phase-garden","polyrhythm","radio-weave","time-microscope","field-loom","sensor-observatory","metrics-lens"};return index<AppCount?names[index]:"unknown"; }
inline const char* appTitle(uint8_t index) { static const char* names[]={"PHASE GARDEN","POLYRHYTHM","RADIO WEAVE","TIME MICROSCOPE","FIELD LOOM","OBSERVATORY","METRICS LENS"};return index<AppCount?names[index]:"UNKNOWN"; }
inline int appIndex(uint16_t id) {for(uint8_t i=0;i<AppCount;++i)if(id==appId(i))return i;return -1;}

class Navigation {
public:
  enum Action { None,Click,Long,Menu };
  PressGesture button;
  Action update(bool down,uint32_t now) {
    auto event=button.update(down,now);
    if(event==PressGesture::Long) { pending_=false; return Long; }
    if(event==PressGesture::Short) {
      if(pending_ && uint32_t(now-released_)<=320) { pending_=false; return Menu; }
      pending_=true; released_=now;
    }
    if(pending_ && !down && !button.held && uint32_t(now-released_)>320) {
      pending_=false; return Click;
    }
    return None;
  }
  void turn() { if(button.held) { button.clutch(); pending_=false; } }
  void cancel() { pending_=false; button.clutch(); }
private:
  bool pending_=false; uint32_t released_=0;
};

struct Sensors {
  TouchPoint touch;
  float motion=0,contact=0;
  void turn(int steps) { motion=unit(motion+abs(steps)*.06f); }
  void tick(float dt) {
    motion*=expf(-fminf(.1f,dt)*2);
    contact+=(float(touch.down)-contact)*(1-expf(-fminf(.1f,dt)/.08f));
  }
  float radius() const {
    float x=touch.x/32767.5f-1,y=touch.y/32767.5f-1;
    return unit(sqrtf(x*x+y*y));
  }
};

struct Rhythm {
  uint8_t length=16,rotation=0;
  uint32_t pattern=0x1111;
  bool muted=false;
  int touched=-1;
  uint32_t painted=0;bool paintOn=false;
  void rotate(int amount) { rotation=(int(rotation)+amount%length+length)%length; }
  uint8_t step(double beat) const { return uint32_t(floor(beat*4))%length; }
  bool hasBeat(uint8_t slot) const { return pattern&(uint32_t(1)<<((slot+length-rotation)%length)); }
  bool hit(uint8_t slot) const { return !muted && hasBeat(slot); }
  void touch(const TouchPoint& point) {
    if(!point.down) { touched=-1;painted=0; return; }
    float x=point.x/32767.5f-1,y=point.y/32767.5f-1;
    if(x*x+y*y<.12f)return;
    float a=atan2f(y,x)/garden::Tau+.25f; a-=floorf(a);
    int slot=int(a*length)%length;
    uint32_t bit=uint32_t(1)<<((slot+length-rotation)%length);
    if(touched<0) {painted=0;paintOn=!(pattern&bit);}
    if(!(painted&bit)) {if(paintOn)pattern|=bit;else pattern&=~bit;painted|=bit;}
    touched=slot;
  }
  void setLength(uint8_t value) { length=value<4?4:value>32?32:value; rotation%=length; touched=-1;painted=0; }
  void encode(uint8_t* p) const {
    p[0]=1;p[1]=length;p[2]=rotation;p[3]=muted;write32(p+4,pattern);
  }
  bool decode(const uint8_t* p,size_t size) {
    if(size!=8 || p[0]!=1 || p[1]<4 || p[1]>32 || p[2]>=p[1] || p[3]>1)return false;
    length=p[1];rotation=p[2];muted=p[3];pattern=read32(p+4);return true;
  }
};

struct Weave {
  enum Source : uint8_t { Signal,Touch,Motion };
  Source source=Signal;
  float intensity=.5f,hue=.55f,value=.5f,rotation=0,wave=0;
  bool frozen=false;
  void tick(float dt,const Sensors& sensors,const RadioMaterial& radio) {
    dt=fminf(.1f,fmaxf(0,dt));
    float target=source==Signal?radio.strength:source==Touch?sensors.contact*sensors.radius():sensors.motion;
    if(!frozen) {
      value+=(target-value)*(1-expf(-dt/.35f));
      rotation+=dt*(.025f+intensity*.12f); rotation-=floorf(rotation);
      wave+=dt*(.08f+value*.35f);wave-=floorf(wave);
    }
  }
  void encode(uint8_t* p) const {
    p[0]=1;p[1]=source;write16(p+2,lroundf(intensity*65535));write16(p+4,lroundf(hue*65535));p[6]=frozen;
  }
  bool decode(const uint8_t* p,size_t size) {
    if(size!=7 || p[0]!=1 || p[1]>2 || p[6]>1)return false;
    source=Source(p[1]);intensity=read16(p+2)/65535.f;hue=read16(p+4)/65535.f;frozen=p[6];return true;
  }
};

// The clock reports arrival-based phase quality; it is not an audio-grade sync claim.
class GroupClock {
public:
  double beat=0;
  float bpm=120,errorMs=0;
  bool acquired=false;
  void tick(uint32_t elapsed,bool leader) {
    double correction=leader?0:fmax(-.25,fmin(.25,error_*.8));
    double advance=elapsed*(bpm/60000.0+correction/1000.0);
    beat+=advance;
    if(!leader)error_-=correction*elapsed*.001;
  }
  void encode(uint8_t* p) const {
    p[0]=1;write32(p+1,uint32_t(floor(beat)));
    write16(p+5,uint16_t((beat-floor(beat))*65535));write16(p+7,lroundf(bpm*100));
  }
  bool receive(const uint8_t* p,size_t size) {
    if(size!=9 || p[0]!=1 || read16(p+7)<4000 || read16(p+7)>24000)return false;
    double target=read32(p+1)+read16(p+5)/65535.0;
    bpm=read16(p+7)/100.f;
    if(!acquired) { beat=target;acquired=true;error_=0; }
    else error_=target-beat;
    errorMs=error_*60000/bpm;
    return true;
  }
private:
  double error_=0;
};

struct Member {
  uint16_t id=0,app=0,sequence=0;
  uint32_t session=0,visit=0,lastHello=0,lastState=0,helloTick=0;
  uint8_t mac[6]{},size=0,data[24]{};
  bool hasState=false;
  uint32_t actionId=0;uint16_t actionValue=0;bool hasAction=false;
  RadioMaterial signal;
  bool present(uint32_t now) const { return id && (uint32_t(now-lastHello)<5000 || (hasState && uint32_t(now-lastState)<5000)); }
  bool fresh(uint32_t now) const { return present(now) && hasState && uint32_t(now-lastState)<500; }
  bool tempoAction(uint32_t request,uint16_t value,bool& apply) {
    apply=false;if(value<4000 || value>24000)return false;
    if(hasAction && request==actionId)return value==actionValue;
    if(hasAction && int32_t(request-actionId)<=0)return false;
    actionId=request;actionValue=value;hasAction=true;apply=true;return true;
  }
};
class Members {
public:
  Member items[15];uint32_t rejected=0,conflicts=0;
  Member* find(const uint8_t* mac) { for(auto& p:items)if(p.id && !memcmp(mac,p.mac,6))return &p;return nullptr; }
  Member* hello(uint16_t local,const Header& h,const uint8_t* mac,uint16_t app,uint32_t visit,uint32_t now) {
    if(!h.sender || h.sender==65535 || !h.session || appIndex(app)<0) { ++rejected;return nullptr; }
    if(h.sender==local) { ++conflicts;return nullptr; }
    Member* slot=nullptr;
    for(auto& p:items) {
      if(p.id==h.sender || (p.id && !memcmp(p.mac,mac,6))) {
        if(p.present(now) && (p.id!=h.sender || memcmp(p.mac,mac,6) || (p.session!=h.session && p.fresh(now)))) { ++conflicts;return nullptr; }
        slot=&p;break;
      }
    }
    if(!slot)for(auto& p:items)if(!p.present(now)) {slot=&p;break;}
    if(!slot) {++rejected;return nullptr;}
    if(slot->id!=h.sender || slot->session!=h.session || memcmp(slot->mac,mac,6)) {
      *slot=Member{};slot->id=h.sender;slot->session=h.session;memcpy(slot->mac,mac,6);
    }
    if(slot->present(now) && slot->app && int32_t(h.tick-slot->helloTick)<0) {++rejected;return nullptr;}
    if(int32_t(h.tick-visit)<0) {++rejected;return nullptr;}
    if(!slot->present(now))slot->hasState=false;
    if(slot->app!=app || slot->visit!=visit)slot->hasState=false;
    slot->app=app;slot->visit=visit;slot->lastHello=now;slot->helloTick=h.tick;return slot;
  }
  bool snapshot(Member& peer,const View& frame,uint32_t now) {
    if(!peer.present(now) || peer.session!=frame.header.session || peer.id!=frame.header.sender ||
       peer.app!=frame.header.app || int32_t(frame.header.tick-peer.visit)<0 || frame.size>sizeof(peer.data)) {++rejected;return false;}
    uint16_t distance=uint16_t(frame.header.sequence-peer.sequence);
    if(peer.hasState && (!distance || distance>=32768)) {++rejected;return false;}
    garden::State garden;Rhythm rhythm;Weave weave;TraceView trace;LoomControl loom;
    bool valid=peer.app==256?garden.decode(frame.payload,frame.size):peer.app==258?rhythm.decode(frame.payload,frame.size):peer.app==WeaveId?weave.decode(frame.payload,frame.size):peer.app==265?loom.decode(frame.payload,frame.size):peer.app==metrics::AppId?metrics::Lens::validState(frame.payload,frame.size):trace.decode(frame.payload,frame.size);
    if(!valid) {++rejected;return false;}
    memcpy(peer.data,frame.payload,frame.size);peer.size=frame.size;peer.hasState=true;
    peer.sequence=frame.header.sequence;peer.lastState=now;return true;
  }
  uint8_t count(uint32_t now) const { uint8_t n=0;for(const auto& p:items)if(p.present(now))++n;return n; }
  uint16_t leader(uint16_t local,uint32_t now) const {
    uint16_t id=local;for(const auto& p:items)if(p.present(now) && p.id<id)id=p.id;return id;
  }
};

struct Applications {
  uint8_t active=0;
  garden::State gardenState;
  garden::Group gardenPeers;
  garden::Particles particles;
  garden::SceneMotion motion;
  Rhythm rhythm;
  Weave weave;
  TraceView microscope,observatory;
  Loom loom;
  History history;
  metrics::Lens metricsLens;
  uint32_t sampledAt=0;
  void begin(uint16_t node) {
    gardenState.seed=node*7919;gardenState.frequency=node==1?.7f:.85f;
    gardenState.hue=fmodf(.08f+(node-1)*.4142f,1.f);
    rhythm.pattern=node==1?0x1111:0x4444;
    particles.reset(gardenState.seed);motion.reset(gardenState);
    loom.hue=gardenState.hue;loom.reset(node*7919);
    microscope.channel=1;
  }
  bool activate(uint8_t index) { if(index>=AppCount)return false;active=index;gardenPeers=garden::Group{};gardenState.touching=false;gardenState.pressed=false;rhythm.touched=-1;loom.touching=false;return true; }
  void tick(float dt,uint32_t now,const Sensors& sensors,const RadioMaterial& radio,bool enabled,uint16_t node) {
    if(active==0) {
      gardenState.field=radio.strength;
      float advance=gardenState.stepInfluence(dt,enabled?gardenPeers.influence(gardenState,now):0);
      motion.step(dt,advance,gardenState);
      if(gardenState.mode==garden::Mode::Gravity) {
        garden::Attractor wells[16];uint8_t n=0;wells[n++]=garden::attractor(gardenState,node);
        for(const auto& p:gardenPeers.peers)if(enabled && p.fresh(now))wells[n++]=garden::attractor(p.state,p.id);
        particles.step(dt,wells,n,gardenState.frequency);
      }
    } else if(active==2)weave.tick(dt,sensors,radio);
  }
  void capture(uint32_t now,const Sensors& sensors,const RadioMaterial& radio,uint8_t peers,float clockError,bool clockValid) {
    if(history.count && uint32_t(now-sampledAt)<100)return;
    if(history.count && uint32_t(now-sampledAt)<200)sampledAt+=100;else sampledAt=now;
    TraceSample sample;sample.tick=now;sample.motion=lroundf(sensors.motion*65535);
    sample.radius=lroundf(sensors.radius()*65535);sample.signal=lroundf(radio.strength*65535);
    sample.rssi=radio.fresh?lroundf(radio.smoothed):0;
    sample.clockError=lroundf(fmaxf(-32767,fminf(32767,clockError)));sample.peers=peers;
    sample.flags=uint8_t(sensors.touch.down)|(uint8_t(radio.fresh)<<1)|(uint8_t(clockValid)<<2);history.append(sample);
  }
  void tickLoom(float dt,const Sensors& sensors,const Members& members,uint32_t now,bool enabled) {
    if(active!=4)return;
    loom.touch(sensors.touch);float x[15],y[15];uint8_t count=0;
    for(const auto& p:members.items)if(enabled && p.app==265 && p.fresh(now)) {
      LoomControl other;if(other.decode(p.data,p.size) && other.touching) {x[count]=other.focusX;y[count++]=other.focusY;}
    }
    loom.tick(dt,x,y,count);
  }
  uint8_t encode(uint8_t* p) const {
    if(active==0) {gardenState.encode(p);return 24;}
    if(active==1) {rhythm.encode(p);return 8;}
    if(active==2) {weave.encode(p);return 7;}
    if(active==3) {microscope.encode(p);return 4;}
    if(active==4) {loom.encode(p);return 10;}
    if(active==5)observatory.encode(p);else metricsLens.encode(p);return 4;
  }
};
} // namespace gallery
} // namespace circle
