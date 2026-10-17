#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace circle {
constexpr size_t HeaderSize = 22;
constexpr size_t Overhead = 24;
constexpr size_t MaxFrame = 250;
constexpr size_t MaxPayload = MaxFrame - Overhead;
constexpr uint8_t Version = 1;

enum class Kind : uint8_t { Hello=1, Input=2, State=3, Command=4, Ack=5, Clock=6, Heartbeat=7, Error=8 };
struct Header {
  Kind kind;
  uint8_t flags;
  uint16_t app, sender;
  uint32_t session;
  uint16_t sequence;
  uint32_t tick;
};
struct View { Header header; const uint8_t* payload; uint16_t size; };

inline uint16_t read16(const uint8_t* p) { return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }
inline uint32_t read32(const uint8_t* p) { return uint32_t(read16(p)) | (uint32_t(read16(p+2)) << 16); }
inline void write16(uint8_t* p, uint16_t v) { p[0]=uint8_t(v); p[1]=uint8_t(v>>8); }
inline void write32(uint8_t* p, uint32_t v) { write16(p,uint16_t(v)); write16(p+2,uint16_t(v>>16)); }
inline uint16_t crc16(const uint8_t* data, size_t size) {
  uint16_t crc=0xffff;
  for (size_t n=0; n<size; ++n) {
    crc ^= uint16_t(data[n]) << 8;
    for (uint8_t bit=0; bit<8; ++bit) crc = (crc & 0x8000) ? uint16_t((crc<<1)^0x1021) : uint16_t(crc<<1);
  }
  return crc;
}
inline bool valid(const Header& h) {
  uint8_t kind=uint8_t(h.kind);
  return kind>=1 && kind<=8 && !(h.flags & ~uint8_t(1)) && !(h.kind==Kind::Ack && h.flags);
}
inline size_t encode(const Header& h, const uint8_t* payload, uint16_t size, uint8_t* out, size_t capacity) {
  if (!out || (size && !payload) || size>MaxPayload || capacity<size+Overhead || !valid(h)) return 0;
  out[0]='C'; out[1]='R'; out[2]=Version; out[3]=uint8_t(h.kind); out[4]=h.flags; out[5]=0;
  write16(out+6,h.app); write16(out+8,h.sender); write32(out+10,h.session);
  write16(out+14,h.sequence); write32(out+16,h.tick); write16(out+20,size);
  if (size) memcpy(out+HeaderSize,payload,size);
  write16(out+HeaderSize+size,crc16(out,HeaderSize+size));
  return size+Overhead;
}
inline bool decode(const uint8_t* data, size_t size, View& out) {
  if (!data || size<Overhead || size>MaxFrame || data[0]!='C' || data[1]!='R' || data[2]!=Version || data[5]) return false;
  uint16_t payload=read16(data+20);
  if (payload!=size-Overhead || read16(data+size-2)!=crc16(data,size-2)) return false;
  Header h{Kind(data[3]),data[4],read16(data+6),read16(data+8),read32(data+10),read16(data+14),read32(data+16)};
  if (!valid(h)) return false;
  out={h,data+HeaderSize,payload};
  return true;
}
} // namespace circle
