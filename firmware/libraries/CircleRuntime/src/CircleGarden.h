#pragma once
#include "CircleWire.h"
#include "CircleInteraction.h"
#include <math.h>
#include <stdio.h>

namespace circle {
namespace garden {
constexpr uint16_t App = 256;
constexpr float Tau = 6.28318530718f;
enum class Mode : uint8_t { Race=0, Duet=1, Repel=2, Field=3, Gravity=4 };
inline const char* modeName(Mode mode) {
  switch(mode) { case Mode::Race:return "RACE"; case Mode::Repel:return "REPEL"; case Mode::Field:return "FIELD"; case Mode::Gravity:return "GRAVITY"; default:return "DUET"; }
}
struct State {
  uint32_t seed = 1;
  float phase = 0, frequency = .7f, coupling = .35f, pulse = 0;
  Mode mode=Mode::Duet;
  float angle=.25f,spread=.5f,hue=.58f,momentum=0,field=.5f;
  bool touching=false,pressed=false;
  void rotate(int detents) { frequency = fminf(4, fmaxf(.05f, frequency + detents * .025f)); }
  void step(float dt, bool linked, float peerPhase) {
    stepInfluence(dt,linked?sinf(Tau*(peerPhase-phase)):0);
  }
  float stepInfluence(float dt,float influence) {
    dt = fminf(.1f, fmaxf(0, dt));
    float gain=mode==Mode::Race?0:mode==Mode::Repel?-coupling:mode==Mode::Field?coupling*(.1f+field*.9f):coupling;
    float advance=(frequency + momentum*.15f + gain*influence) * dt;
    phase += advance;
    phase -= floorf(phase);
    pulse *= expf(-2.5f*dt);
    momentum*=expf(-3*dt);
    return advance;
  }
  void touch(uint16_t x,uint16_t y,bool down) {
    if(down) {
      float dx=x/32767.5f-1,dy=y/32767.5f-1;
      float r=unit(sqrtf(dx*dx+dy*dy));
      if(r>.04f) { angle=atan2f(dy,dx)/Tau; angle-=floorf(angle); }
      spread=spread*.65f+r*.35f;
      if(!touching) pulse=1;
    }
    touching=down;
  }
  void encodeLegacy(uint8_t* out) const {
    out[0]=1; write32(out+1,seed); write16(out+5,lroundf(phase*65535));
    write16(out+7,lroundf(frequency*1000)); write16(out+9,lroundf(coupling*1000));
    write16(out+11,lroundf(pulse*65535));
  }
  void encode(uint8_t* out) const {
    encodeLegacy(out); out[0]=2; out[13]=uint8_t(mode);
    write16(out+14,lroundf(angle*65535)); write16(out+16,lroundf(spread*65535));
    write16(out+18,lroundf(hue*65535)); write16(out+20,uint16_t(int16_t(lroundf(momentum*1000))));
    out[22]=lroundf(unit(field)*255); out[23]=(touching?1:0)|(pressed?2:0);
  }
  bool decode(const uint8_t* p, size_t size) {
    if (!p || !((size==13 && p[0]==1)||(size==24 && p[0]==2)) || read16(p+7)<50 || read16(p+7)>4000 || read16(p+9)>(size==24?1000:4000)) return false;
    if(size==24 && (p[13]>4 || (p[23]&~3) || int16_t(read16(p+20))<-2000 || int16_t(read16(p+20))>2000)) return false;
    seed=read32(p+1); phase=read16(p+5)/65535.f; frequency=read16(p+7)/1000.f;
    coupling=read16(p+9)/1000.f; pulse=read16(p+11)/65535.f;
    mode=Mode::Duet; angle=.25f; spread=.5f; hue=.58f; momentum=0; field=.5f; touching=false; pressed=false;
    if(size==24) {
      mode=Mode(p[13]); angle=read16(p+14)/65535.f; spread=read16(p+16)/65535.f;
      hue=read16(p+18)/65535.f; momentum=int16_t(read16(p+20))/1000.f;
      field=p[22]/255.f; touching=p[23]&1; pressed=p[23]&2;
    }
    return true;
  }
};

inline uint16_t color(float hue, float value=1) {
  hue-=floorf(hue); float x=hue*6, f=x-floorf(x), r=0,g=0,b=0;
  switch (int(x)) {
    case 0:r=1;g=f;break; case 1:r=1-f;g=1;break; case 2:g=1;b=f;break;
    case 3:g=1-f;b=1;break; case 4:r=f;b=1;break; default:r=1;b=1-f;
  }
  return (uint16_t(r*value*31)<<11)|(uint16_t(g*value*63)<<5)|uint16_t(b*value*31);
}

} // namespace garden
} // namespace circle
