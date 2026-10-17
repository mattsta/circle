#pragma once
#include "CircleGardenGroup.h"

namespace circle {
namespace garden {
struct Attractor { float x,y,mass; uint16_t id; };
struct Particle { float x,y,vx,vy; };
class Particles {
public:
  static constexpr uint8_t Count=64;
  Particle items[Count]{};
  void reset(uint32_t seed) {
    random_=seed?seed:1;
    for(auto& p:items) {
      float a=uniform()*Tau,r=sqrtf(uniform())*.85f;
      p.x=cosf(a)*r; p.y=sinf(a)*r; p.vx=-sinf(a)*.2f; p.vy=cosf(a)*.2f;
    }
  }
  void step(float elapsed,const Attractor* wells,uint8_t count,float drag) {
    elapsed=fminf(.1f,fmaxf(0,elapsed));
    uint8_t steps=uint8_t(ceilf(elapsed*120)); if(!steps)return;
    float dt=elapsed/steps,damping=expf(-dt*(.1f+drag*.5f));
    for(uint8_t sub=0;sub<steps;++sub) for(auto& p:items) {
      float ax=0,ay=0;
      for(uint8_t w=0;w<count;++w) {
        float dx=wells[w].x-p.x,dy=wells[w].y-p.y,d2=dx*dx+dy*dy+.04f;
        float force=.08f*wells[w].mass/(d2*sqrtf(d2));
        ax+=dx*force; ay+=dy*force;
      }
      float a=sqrtf(ax*ax+ay*ay); if(a>8) { ax*=8/a; ay*=8/a; }
      p.vx=(p.vx+ax*dt)*damping; p.vy=(p.vy+ay*dt)*damping;
      float speed=sqrtf(p.vx*p.vx+p.vy*p.vy);
      if(speed>2) { p.vx*=2/speed; p.vy*=2/speed; }
      p.x+=p.vx*dt; p.y+=p.vy*dt;
      float r=sqrtf(p.x*p.x+p.y*p.y);
      if(r>.94f) {
        float nx=p.x/r,ny=p.y/r,dot=p.vx*nx+p.vy*ny;
        p.x=nx*.94f; p.y=ny*.94f;
        if(dot>0) { p.vx-=1.7f*dot*nx; p.vy-=1.7f*dot*ny; }
      }
    }
  }
private:
  uint32_t random_=1;
  float uniform() { random_^=random_<<13; random_^=random_>>17; random_^=random_<<5; return (random_&0xffff)/65535.f; }
};
inline Attractor attractor(const State& state,uint16_t id) {
  return {cosf(state.angle*Tau)*state.spread*.8f,sinf(state.angle*Tau)*state.spread*.8f,
          (.15f+state.coupling*2.5f)*(state.pressed?3:1),id};
}
} // namespace garden
} // namespace circle
