#pragma once
#include <Arduino.h>
#include <Wire.h>
#include "CircleInteraction.h"

namespace circle {
namespace garden {
// Bounded CST8xx reads: a disconnected touch controller cannot stall animation.
inline bool touchPresent(TwoWire& wire) {
  wire.beginTransmission(0x15); return wire.endTransmission()==0;
}
inline TouchPoint readTouch(TwoWire& wire,int extent) {
  TouchPoint point;
  wire.beginTransmission(0x15); wire.write(uint8_t(2));
  if (wire.endTransmission(false)) return point;
  if (wire.requestFrom(uint8_t(0x15),uint8_t(5))!=5) return point;
  point.down=(wire.read()&15)!=0;
  uint16_t x=(wire.read()&15)<<8; x|=wire.read();
  uint16_t y=(wire.read()&15)<<8; y|=wire.read();
  point.x=uint32_t(x>=extent?extent-1:x)*65535/(extent-1);
  point.y=uint32_t(y>=extent?extent-1:y)*65535/(extent-1);
  return point;
}
class Encoder {
public:
  volatile int32_t edges=0;
  void begin(int a,int b) { a_=a; b_=b; pinMode(a,INPUT_PULLUP); pinMode(b,INPUT_PULLUP); previous_=(digitalRead(a)<<1)|digitalRead(b); }
  void IRAM_ATTR edge() {
    // Table in RAM because the callback can run while flash cache is disabled.
    static DRAM_ATTR const int8_t table[]={0,-1,1,0,1,0,0,-1,-1,0,0,1,0,1,-1,0};
    uint8_t current=(digitalRead(a_)<<1)|digitalRead(b_); edges+=table[(previous_<<2)|current]; previous_=current;
  }
  int consume() { noInterrupts(); int32_t value=edges; int steps=value/4; edges-=steps*4; interrupts(); return steps; }
private:
  int a_=0,b_=0; uint8_t previous_=0;
};
class Button {
public:
  bool update(bool down,uint32_t now) {
    if (down!=candidate_) { candidate_=down; changed_=now; }
    if (uint32_t(now-changed_)>=35 && stable_!=candidate_) { stable_=candidate_; return stable_; }
    return false;
  }
private:
  bool candidate_=false,stable_=false; uint32_t changed_=0;
};
} // namespace garden
} // namespace circle
