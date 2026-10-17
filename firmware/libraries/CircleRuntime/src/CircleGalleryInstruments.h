#pragma once
#include "CircleGardenMotion.h"

namespace circle { namespace gallery {
// Fixed 60-second, 10 Hz history. Acquisition runs independently of the active view.
struct TraceSample {
  uint32_t tick=0;
  uint16_t motion=0,radius=0,signal=32768;
  int16_t rssi=0,clockError=0;
  uint8_t peers=0,flags=0; // contact, valid RSSI, valid follower clock
};
class History {
public:
  static constexpr uint16_t Capacity=600;
  TraceSample samples[Capacity];
  uint16_t count=0,head=0;
  uint32_t newest=0;
  void append(const TraceSample& sample) {
    samples[head]=sample;head=(head+1)%Capacity;
    if(count<Capacity)++count;
    ++newest;
  }
  const TraceSample* ago(uint16_t age) const {
    return age<count?&samples[(head+Capacity-1-age)%Capacity]:nullptr;
  }
  uint16_t age(uint32_t ordinal) const {
    uint32_t distance=newest-ordinal;
    return count?uint16_t(distance>=count?count-1:distance):0;
  }
};
struct TraceView {
  uint8_t channel=0,scale=3;
  bool live=true,marked=false;
  uint32_t cursor=0,bookmark=0;
  bool seeking=false,picking=false;uint16_t seekBase=0;
  static uint16_t window(uint8_t scale) {
    static const uint16_t spans[]={20,40,80,160,320,600};return spans[scale<6?scale:5];
  }
  uint16_t age(const History& h) const {return live?0:h.age(cursor);}
  void scrub(int steps,const History& h) {
    if(!h.count)return;
    int next=int(age(h))+steps; // clockwise explores further back in time
    next=next<0?0:next>=h.count?h.count-1:next;
    live=false;cursor=h.newest-uint16_t(next);
  }
  void zoom(int steps) {scale=uint8_t(clamp(int(scale)+steps,0,5));}
  void toggle(const History& h) {if(live)cursor=h.newest;live=!live;}
  void mark(const History& h) {if(h.count) {bookmark=h.newest-age(h);marked=true;}}
  bool hasMark(const History& h) const {return marked && uint32_t(h.newest-bookmark)<h.count;}
  bool expired(const History& h) const {return !live && h.count && uint32_t(h.newest-cursor)>=h.count;}
  void touch(const TouchPoint& p,const History& h) {
    if(!p.down) {seeking=false;return;}
    if(!h.count)return;
    if(!seeking) {
      seekBase=age(h);seeking=true;picking=p.y<27000;
      if(picking)channel=(channel+1)%5;
    }
    if(picking)return;
    // Horizontal plot selection: left is older, right is newer.
    float x=unit((p.x/65535.f-.13f)/.74f);
    uint16_t offset=seekBase+lroundf((1-x)*(window(scale)-1));
    live=false;cursor=h.newest-(offset>=h.count?h.count-1:offset);
  }
  void encode(uint8_t* p) const {p[0]=1;p[1]=channel;p[2]=scale;p[3]=!live;}
  bool decode(const uint8_t* p,size_t size) {
    if(size!=4 || p[0]!=1 || p[1]>4 || p[2]>5 || p[3]>1)return false;
    channel=p[1];scale=p[2];live=!p[3];return true;
  }
private:
  static int clamp(int n,int low,int high) {return n<low?low:n>high?high:n;}
};
struct LoomControl {
  float energy=.5f,hue=.55f,focusX=0,focusY=0;
  bool touching=false,reverse=false,frozen=false;
  void encode(uint8_t* p) const {
    p[0]=1;p[1]=uint8_t(touching)|(uint8_t(reverse)<<1)|(uint8_t(frozen)<<2);
    write16(p+2,lroundf(energy*65535));write16(p+4,lroundf(hue*65535));
    write16(p+6,lroundf(unit(focusX*.5f+.5f)*65535));write16(p+8,lroundf(unit(focusY*.5f+.5f)*65535));
  }
  bool decode(const uint8_t* p,size_t size) {
    if(size!=10 || p[0]!=1 || p[1]>7)return false;
    touching=p[1]&1;reverse=p[1]&2;frozen=p[1]&4;
    energy=read16(p+2)/65535.f;hue=read16(p+4)/65535.f;
    focusX=read16(p+6)/32767.5f-1;focusY=read16(p+8)/32767.5f-1;return true;
  }
};
struct Loom : LoomControl {
  static constexpr uint8_t Count=48,Trail=6;
  struct Particle {float x[Trail]{},y[Trail]{};};
  Particle particles[Count];
  float phase=0;
  uint32_t seed=1;
  void reset(uint32_t value) {
    seed=value?value:1;
    for(auto& p:particles) {
      float a=random()*garden::Tau,r=.85f*sqrtf(random());
      for(uint8_t j=0;j<Trail;++j) {p.x[j]=cosf(a)*r;p.y[j]=sinf(a)*r;}
    }
  }
  void touch(const TouchPoint& p) {touching=p.down;if(p.down) {focusX=p.x/32767.5f-1;focusY=p.y/32767.5f-1;}}
  void tick(float dt,const float* peerX,const float* peerY,uint8_t peers) {
    if(frozen)return;
    dt=fminf(.05f,fmaxf(0,dt));phase+=dt*.08f;phase-=floorf(phase);
    for(auto& p:particles) {
      float x=p.x[0],y=p.y[0];
      float a=atan2f(y,x)+(reverse?-1:1)*1.35f;
      float vx=cosf(a)*(.12f+energy*.5f),vy=sinf(a)*(.12f+energy*.5f);
      vx+=.16f*sinf(y*5+phase*garden::Tau);vy+=.16f*cosf(x*5-phase*garden::Tau);
      if(touching)pull(x,y,focusX,focusY,vx,vy);
      for(uint8_t n=0;n<peers;++n)pull(x,y,peerX[n],peerY[n],vx,vy);
      float speed=sqrtf(vx*vx+vy*vy);if(speed>1.5f) {vx*=1.5f/speed;vy*=1.5f/speed;}
      for(uint8_t j=Trail-1;j>0;--j) {p.x[j]=p.x[j-1];p.y[j]=p.y[j-1];}
      x+=vx*dt;y+=vy*dt;float r=sqrtf(x*x+y*y);
      if(r>.9f) {x*=.9f/r;y*=.9f/r;}
      p.x[0]=x;p.y[0]=y;
    }
  }
private:
  float random() {seed=seed*1664525UL+1013904223UL;return (seed>>8)/16777216.f;}
  static void pull(float x,float y,float fx,float fy,float& vx,float& vy) {
    float dx=fx-x,dy=fy-y,gain=.12f/(.15f+dx*dx+dy*dy);
    vx+=dx*gain;vy+=dy*gain;
  }
};
} }
