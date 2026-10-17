#pragma once
#include "CircleGardenMotion.h"

namespace circle {
namespace garden {
template<class Canvas> void renderArtwork(Canvas& c,int size,const State& state,
    const RadioMaterial& signal,uint16_t localColor,float rotation) {
  int mid=size/2; float radius=size*.43f,scale=size/240.f;
  c.fillScreen(0);
  c.drawCircle(mid,mid,int(radius),0x1084);
  c.drawCircle(mid,mid,int(radius*.96f),0x0842);
  for(uint8_t strand=0;strand<5;++strand) {
    int previousX=0,previousY=0;
    for(uint8_t i=0;i<=64;++i) {
      auto point=filamentPoint(state,strand,i*Tau/64,rotation);
      int x=mid+point.x*radius,y=mid+point.y*radius;
      if(i && !(signal.stress>.15f && i%7<int(signal.stress*5)))
        c.drawLine(previousX,previousY,x,y,color(state.hue+strand*.045f+i*.0009f,.24f+strand*.13f));
      previousX=x; previousY=y;
    }
  }
  for(int i=0;i<36;++i) {
    float a=i*2.399963f+state.phase*Tau;
    float r=radius*sqrtf((i+1)/38.f)*(.8f+.06f*sinf(a*2));
    c.fillCircle(mid+cosf(a)*r,mid+sinf(a)*r,int(scale*(1+(i%4==0)))+int(state.pulse*scale*2),color(state.hue+i*.008f,.65f));
  }
  int focusX=mid+cosf(state.angle*Tau)*radius*state.spread*.8f;
  int focusY=mid+sinf(state.angle*Tau)*radius*state.spread*.8f;
  if(state.pulse>.03f)c.drawCircle(focusX,focusY,int(radius*(1-state.pulse)*.65f),color(state.hue+.2f,state.pulse*.8f));
  if(state.touching)c.drawCircle(focusX,focusY,int(scale*5),0xFFFF);
  float a=state.phase*Tau-Tau/4;
  c.fillCircle(mid+cosf(a)*radius,mid+sinf(a)*radius,int(scale*3),localColor);
}
} // namespace garden
} // namespace circle
