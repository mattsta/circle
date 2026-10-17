#pragma once
#include "CircleParticles.h"
#include "CircleGardenRender.h"

namespace circle {
namespace garden {
template<class Canvas> void renderInstallation(Canvas& c,int size,const State& state,
    const Group& group,uint16_t node,const Particles& particles,const RadioMaterial& signal,
    bool enabled,bool held,uint32_t now,const SceneMotion& motion,bool clutched=false) {
  int mid=size/2; float radius=size*.43f,scale=size/240.f;
  uint16_t ownColor=identityColor(node);
  if(state.mode!=Mode::Gravity)
    renderArtwork(c,size,motion.sample(state),signal,ownColor,motion.rotation);
  else {
    c.fillScreen(0); c.drawCircle(mid,mid,int(radius),0x1084);
    for(const auto& p:particles.items) {
      int x=mid+p.x*radius,y=mid+p.y*radius;
      c.drawLine(x,y,x-int(p.vx*scale*4),y-int(p.vy*scale*4),color(state.hue,.65f));
      c.drawPixel(x,y,0xEFFF);
    }
    auto drawWell=[&](const State& s,uint16_t id) {
      auto well=attractor(s,id);
      int x=mid+well.x*radius,y=mid+well.y*radius;
      c.drawCircle(x,y,int((3+sqrtf(well.mass)*2)*scale),identityColor(id));
    };
    drawWell(state,node);
    for(const auto& peer:group.peers) if(enabled && peer.fresh(now)) drawWell(peer.state,peer.id);
  }
  // Colors identify devices, independent of the evolving artistic palette.
  for(const auto& peer:group.peers) if(enabled && peer.fresh(now)) {
    float a=peer.phase(now)*Tau-Tau/4;
    int x=mid+cosf(a)*radius,y=mid+sinf(a)*radius;
    c.fillCircle(x,y,int(3*scale),identityColor(peer.id));
  }
  float ownAngle=state.phase*Tau-Tau/4;
  int ownX=mid+cosf(ownAngle)*radius,ownY=mid+sinf(ownAngle)*radius;
  c.drawCircle(ownX,ownY,int(5*scale),ownColor);
  char label[40];
  auto centered=[&](const char* text,int y,uint16_t ink,int textSize=2) {
    c.setTextSize(textSize);
    c.setTextColor(ink,0); c.setCursor(mid-int(strlen(text)*3*textSize),mid+int(y*scale)); c.print(text);
  };
  centered(state.mode==Mode::Gravity?"GRAVITY FIELD":"PHASE GARDEN",-40,0xBDF7);
  if(state.mode==Mode::Gravity) snprintf(label,sizeof(label),clutched?"DRAG %.2f":"MASS x%.2f",double(clutched?state.frequency:attractor(state,node).mass));
  else snprintf(label,sizeof(label),held?"PULL %.2f":"%.3f Hz",double(held?state.coupling:state.frequency));
  centered(label,-12,ownColor); centered(modeName(state.mode),12,color(state.hue+.15f));
  uint8_t count=enabled?group.freshCount(now):0;
  snprintf(label,sizeof(label),!enabled?"SOLO":count?"LINK %u":"SEEK",count);
  if(state.mode==Mode::Field && signal.fresh) snprintf(label,sizeof(label),"%s %d dBm",count?"LINK":"SEEK",int(signal.smoothed));
  if(signal.calibrating) snprintf(label,sizeof(label),"CALIBRATING");
  if(group.conflicts && uint32_t(now-group.lastConflict)<5000) snprintf(label,sizeof(label),"ID COLLISION");
  centered(label,36,count?0x07F4:0x8410);
}
} // namespace garden
} // namespace circle
