#pragma once
#include "CircleGarden.h"

namespace circle {
namespace garden {
constexpr size_t SettingsSize=34;
inline void encodeSettings(const State& state,bool enabled,float brightness,
                           int8_t low,int8_t high,uint8_t* out,bool calibrated=false) {
  out[0]='P'; out[1]='G'; out[2]=3; out[3]=enabled;
  State preset=state; preset.phase=0; preset.pulse=0; preset.momentum=0; preset.touching=false; preset.pressed=false;
  preset.encode(out+4); out[28]=lroundf(brightness*255); out[29]=uint8_t(low); out[30]=uint8_t(high); out[31]=calibrated;
  write16(out+32,crc16(out,32));
}
inline bool decodeSettings(const uint8_t* p,size_t size,State& state,bool& enabled,
                           float& brightness,int8_t& low,int8_t& high,bool* calibrated=nullptr) {
  if(!p || size!=SettingsSize || p[0]!='P' || p[1]!='G' || (p[2]!=2 && p[2]!=3) || p[3]>1 || p[28]>77 || (p[31]&~1) || (p[2]==2 && p[31]) || read16(p+32)!=crc16(p,32)) return false;
  int8_t lo=int8_t(p[29]),hi=int8_t(p[30]);
  if(lo<-110 || hi>0 || hi-lo<6) return false;
  State next; if(!next.decode(p+4,24)) return false;
  state=next; enabled=p[3]; brightness=fminf(.3f,p[28]/255.f); low=lo; high=hi;
  if(calibrated)*calibrated=p[31]&1; return true;
}
} // namespace garden
} // namespace circle
