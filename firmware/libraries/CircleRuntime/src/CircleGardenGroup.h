#pragma once
#include "CircleGarden.h"

namespace circle {
namespace garden {
constexpr uint8_t MaxPeers=15;
constexpr uint32_t DefaultGroup=0x43495243;
struct Peer {
  uint16_t id=0;
  uint8_t mac[6]{};
  uint32_t session=0,lastHello=0,lastState=0;
  uint16_t sequence=0;
  bool hasState=false;
  State state;
  RadioMaterial signal;
  bool fresh(uint32_t now) const { return id && hasState && uint32_t(now-lastState)<500; }
  float phase(uint32_t now) const {
    float p=state.phase+state.frequency*uint32_t(now-lastState)*.001f; return p-floorf(p);
  }
};
class Group {
public:
  Peer peers[MaxPeers];
  uint32_t conflicts=0,rejected=0,lastConflict=0;
  Peer* byMac(const uint8_t* mac) {
    for(auto& peer:peers) if(peer.id && !memcmp(peer.mac,mac,6)) return &peer;
    return nullptr;
  }
  bool hello(uint16_t local,uint16_t id,const uint8_t* mac,uint32_t session,uint32_t now) {
    if(!id || id==65535 || !session) { ++rejected; return false; }
    if(id==local) { ++conflicts; lastConflict=now; return false; }
    Peer* slot=nullptr;
    for(auto& peer:peers) {
      if(peer.id==id) {
        if(memcmp(peer.mac,mac,6) && uint32_t(now-peer.lastHello)<5000) { ++conflicts; lastConflict=now; return false; }
        slot=&peer; break;
      }
      if(peer.id && !memcmp(peer.mac,mac,6) && peer.id!=id) {
        if(uint32_t(now-peer.lastHello)<5000) { ++conflicts; lastConflict=now; return false; }
        slot=&peer; break;
      }
    }
    if(!slot) for(auto& peer:peers) if(!peer.id || uint32_t(now-peer.lastHello)>=5000) { slot=&peer; break; }
    if(!slot) { ++rejected; return false; }
    if(slot->id && slot->session!=session && slot->fresh(now)) { ++rejected; return false; }
    if(slot->id!=id || slot->session!=session || memcmp(slot->mac,mac,6)) {
      *slot=Peer{}; slot->id=id; slot->session=session; memcpy(slot->mac,mac,6);
    }
    if(slot->hasState && uint32_t(now-slot->lastState)>1500) slot->hasState=false;
    slot->lastHello=now; return true;
  }
  bool snapshot(uint16_t id,const uint8_t* mac,uint32_t session,uint16_t sequence,
                const uint8_t* data,size_t size,uint32_t now) {
    Peer* peer=byMac(mac);
    if(!peer || peer->id!=id || peer->session!=session) { ++rejected; return false; }
    uint16_t distance=uint16_t(sequence-peer->sequence);
    State state;
    if((peer->hasState && (!distance || distance>=32768)) || !state.decode(data,size)) { ++rejected; return false; }
    peer->state=state; peer->sequence=sequence; peer->hasState=true; peer->lastState=now; return true;
  }
  uint8_t freshCount(uint32_t now) const {
    uint8_t count=0; for(const auto& peer:peers) if(peer.fresh(now)) ++count; return count;
  }
  uint8_t activeCount(uint32_t now) const {
    uint8_t count=0; for(const auto& peer:peers)if(peer.id && uint32_t(now-peer.lastHello)<5000)++count; return count;
  }
  float influence(const State& local,uint32_t now) const {
    float force=0; uint8_t count=0;
    for(const auto& peer:peers) if(peer.fresh(now)) {
      float weight=local.mode==Mode::Field?.1f+.9f*peer.signal.strength:1;
      force+=weight*sinf(Tau*(peer.phase(now)-local.phase)); ++count;
    }
    return count?force/count:0;
  }
};
inline uint16_t identityColor(uint16_t id) {
  static const uint16_t colors[]={0xFD20,0x07FF,0xF81F,0x47E0,0x9ABF,0xFFE0,0xFFFF,0xFAAA,0xF800,0x04B3,0x349F,0x77F4,0xC4FF,0xBFE0,0xAD55,0xFCCF};
  return colors[(id-1)%16];
}
inline const char* identityColorName(uint16_t id) {
  static const char* names[]={"AMBER","CYAN","PINK","LIME","VIOLET","GOLD","WHITE","CORAL","RED","TEAL","BLUE","MINT","LILAC","LEMON","SILVER","PEACH"};
  return names[(id-1)%16];
}
inline void identityLabel(uint16_t id,char* out,size_t size) {
  if(id<=26) snprintf(out,size,"%c",'A'+id-1); else snprintf(out,size,"%u",id);
}
} // namespace garden
} // namespace circle
