#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace circle {
struct SignalSample { uint8_t mac[6]; int8_t rssi; uint8_t channel; uint32_t tick; };
struct CsiSample { uint8_t mac[6]; uint32_t tick; uint16_t size; int8_t data[128]; };

// IEEE 802.11 management action header and Espressif vendor element, never arbitrary traffic.
inline bool espNowSignal(const uint8_t* p,size_t size,int8_t rssi,uint8_t channel,
                         uint32_t tick,SignalSample& out) {
  if(!p || size<39 || (p[0]&0xfc)!=0xd0 || (p[1]&3) || p[24]!=127 ||
     p[25]!=0x18 || p[26]!=0xfe || p[27]!=0x34 || p[32]!=221 || p[33]<5 ||
     p[34]!=0x18 || p[35]!=0xfe || p[36]!=0x34 || p[37]!=4) return false;
  if(size_t(p[33])+34>size) return false;
  memcpy(out.mac,p+10,6); out.rssi=rssi; out.channel=channel; out.tick=tick;
  return true;
}
} // namespace circle
