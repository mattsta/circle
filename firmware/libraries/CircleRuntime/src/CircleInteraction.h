#pragma once
#include <stdint.h>
#include <math.h>

namespace circle {
inline float unit(float v) { return fminf(1.f,fmaxf(0.f,v)); }
struct TouchPoint { bool down=false; uint16_t x=32768,y=32768; };

// Scene-independent, release-based short press and one-shot long press.
class PressGesture {
public:
  enum Event { None, Short, Long };
  bool held=false,clutched=false;
  Event update(bool raw,uint32_t now) {
    if (raw!=candidate_) { candidate_=raw; changed_=now; }
    if (uint32_t(now-changed_)>=30 && held!=candidate_) {
      held=candidate_;
      if (held) { pressed_=now; longSent_=false; clutched=false; }
      else if (!longSent_ && !clutched) return Short;
    }
    if (held && !longSent_ && !clutched && uint32_t(now-pressed_)>=1100) {
      longSent_=true; return Long;
    }
    return None;
  }
  void clutch() { if (held) clutched=true; }
private:
  bool candidate_=false,longSent_=false;
  uint32_t changed_=0,pressed_=0;
};

class DialMotion {
public:
  int accelerate(int steps,uint32_t now) {
    if (!steps) return 0;
    uint32_t gap=now-last_; last_=now;
    int multiplier=seen_ && gap<45?4:seen_ && gap<100?2:1;
    seen_=true;
    steps=steps>16?16:steps<-16?-16:steps;
    return steps*multiplier;
  }
private:
  uint32_t last_=0; bool seen_=false;
};

// Fixed logarithmic-ish bins: no allocations or retained samples in the MCU loop.
class Timing {
public:
  uint32_t count=0,maximum=0;
  uint32_t bins[9]{};
  void add(uint32_t us) {
    ++count; if (us>maximum) maximum=us;
    uint8_t i=0; while(i<8 && us>limits[i]) ++i; ++bins[i];
  }
  uint32_t p95() const {
    uint32_t n=0,target=(count*95+99)/100;
    for(uint8_t i=0;i<9;++i) { n+=bins[i]; if(n>=target) return i<8?limits[i]:maximum; }
    return 0;
  }
private:
  const uint32_t limits[8]={1000,2000,4000,8000,16000,25000,40000,60000};
};

class RadioMaterial {
public:
  float smoothed=-65,baseline=-65,strength=.5f,stress=0;
  int8_t minimum=-90,maximum=-35;
  uint32_t samples=0,last=0;
  bool calibrating=false,calibrationAccepted=false;
  bool fresh=false,calibrated=false;
  uint32_t calibrationSamples=0;
  void calibrate(uint32_t now) {
    calibrating=true; calibrationAccepted=false; started_=now;
    calibrationSamples=0; low_=0; high_=-127;
  }
  void sample(int8_t dbm,uint32_t now) {
    if (dbm<-110 || dbm>0) return;
    float dt=samples?fminf(1.f,uint32_t(now-last)*.001f):1;
    smoothed=samples?smoothed+(dbm-smoothed)*(1-expf(-dt/.45f)):dbm;
    baseline=samples?baseline+(dbm-baseline)*(1-expf(-dt/25.f)):dbm;
    ++samples; last=now;
    if (calibrating) {
      ++calibrationSamples; if(dbm<low_)low_=dbm; if(dbm>high_)high_=dbm;
    }
  }
  bool valid(uint32_t now) const { return samples && uint32_t(now-last)<=1000; }
  void tick(uint32_t now,float dt) {
    fresh=valid(now);
    float target=fresh?calibrated?unit((smoothed-minimum)/float(maximum-minimum)):unit(.5f+(smoothed-baseline)/12.f):.5f;
    strength+=(target-strength)*(1-expf(-fminf(.1f,dt)/.7f));
    if (calibrating && uint32_t(now-started_)>=10000) {
      calibrating=false;
      if (calibrationSamples>=20 && high_-low_>=6) {
        minimum=low_; maximum=high_; calibrationAccepted=true; calibrated=true;
      }
    }
  }
private:
  uint32_t started_=0; int8_t low_=0,high_=-127;
};
} // namespace circle
