#pragma once
#include "CircleGarden.h"

namespace circle {
namespace garden {
// Presentation state is local and transient: never quantize or send it over the wire.
class SceneMotion {
public:
  float rotation=0;
  void reset(const State& state) { shown_=state; rotation=0; }
  void step(float elapsed,float phaseAdvance,const State& target) {
    // Integrate actual signed travel, not the difference of two wrapped phase samples.
    // Keep the angle bounded for stable float precision over long installations.
    rotation+=phaseAdvance*.18f;
    rotation-=floorf(rotation);
    float alpha=1-expf(-fminf(.1f,fmaxf(0,elapsed))/.09f);
    shown_.angle=turnToward(shown_.angle,target.angle,alpha);
    shown_.hue=turnToward(shown_.hue,target.hue,alpha);
    shown_.spread+=(target.spread-shown_.spread)*alpha;
    shown_.field+=(target.field-shown_.field)*alpha;
    shown_.momentum+=(target.momentum-shown_.momentum)*alpha;
  }
  State sample(const State& target) const {
    State result=target;
    result.angle=shown_.angle; result.hue=shown_.hue;
    result.spread=shown_.spread; result.field=shown_.field; result.momentum=shown_.momentum;
    return result;
  }
private:
  State shown_;
  static float turnToward(float from,float to,float alpha) {
    float delta=to-from; delta-=floorf(delta+.5f);
    float result=from+delta*alpha; return result-floorf(result);
  }
};

struct ArtworkPoint { float x,y; };
inline ArtworkPoint filamentPoint(const State& state,uint8_t strand,float t,float rotation) {
  float spin=state.phase*Tau,lobes=2+unit(state.spread)*5;
  float lower=floorf(lobes),mix=lobes-lower;
  // Blend closed integer harmonics. Fractional lobe counts would open the contour seam.
  float offset=spin+strand+state.angle*Tau;
  float wave=(1-mix)*sinf(t*lower+offset)+mix*sinf(t*(lower+1)+offset);
  float r=.35f+strand*.105f+(.04f+.05f*state.field)*wave;
  r+=.06f*state.pulse*sinf(t*5-spin);
  float angle=t+rotation*Tau+strand*.11f+state.momentum*.15f;
  return {cosf(angle)*r,sinf(angle)*r};
}
} // namespace garden
} // namespace circle
