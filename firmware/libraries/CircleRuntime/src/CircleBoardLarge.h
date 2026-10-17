#pragma once
#include <Arduino_GFX_Library.h>
#include <PCF8574.h>
#ifdef CIRCLE_GALLERY
#include <CircleGalleryRuntime.h>
#else
#include <CircleGardenRuntime.h>
#endif
#include <CircleGardenInputs.h>

PCF8574 expander(0x21);
Arduino_ESP32RGBPanel bus(16,2,1,40,7,15,41,46,3,8,18,17,14,13,12,11,10,9,5,45,48,47,21);
Arduino_ST7701_RGBPanel screen(&bus,GFX_NOT_DEFINED,0,false,480,480,
  st7701_type5_init_operations,sizeof(st7701_type5_init_operations),true,10,4,20,10,4,20);
class ScaledCanvas : public Arduino_Canvas {
public:
  ScaledCanvas():Arduino_Canvas(240,240,&screen) {}
  bool ready() const { return _framebuffer!=nullptr; }
  void flush() override {
    for(int y=0;y<240;++y) {
      const uint16_t* source=_framebuffer+y*240;
      for(int x=0;x<240;++x)rows_[x*2]=rows_[x*2+1]=source[x];
      memcpy(rows_+480,rows_,960);
      screen.draw16bitRGBBitmap(0,y*2,rows_,480,2);
    }
  }
private:
  uint16_t rows_[960]{};
};
ScaledCanvas canvas;
#ifdef CIRCLE_GALLERY
circle::gallery::Runtime garden(1);
#else
circle::garden::Runtime garden(1);
#endif
circle::garden::Encoder encoder;
bool touchReady=false;
void IRAM_ATTR encoderEdge();
void setup();
void loop();
void IRAM_ATTR encoderEdge() { encoder.edge(); }

void setup() {
  Serial.setTxBufferSize(4096); Serial.setTxTimeoutMs(0); Serial.begin(115200); Wire.begin(38,39); Wire.setTimeOut(10);
  expander.pinMode(P0,OUTPUT); expander.pinMode(P2,OUTPUT); expander.pinMode(P3,OUTPUT);
  expander.pinMode(P4,OUTPUT); expander.pinMode(P5,INPUT_PULLUP);
  if (!expander.begin()) { Serial.println("{\"error\":\"PCF8574 initialization failed\"}"); while(true) delay(1000); }
  expander.digitalWrite(P3,HIGH); delay(100);
  expander.digitalWrite(P4,HIGH); delay(100); expander.digitalWrite(P4,LOW); delay(120); expander.digitalWrite(P4,HIGH); delay(120);
  expander.digitalWrite(P0,HIGH); delay(100); expander.digitalWrite(P0,LOW); delay(120); expander.digitalWrite(P0,HIGH); delay(120);
  expander.digitalWrite(P2,HIGH); delay(120);
  canvas.begin();
  if(!canvas.ready()) { Serial.println("{\"error\":\"canvas allocation failed\"}"); while(true)delay(1000); }
  touchReady=circle::garden::touchPresent(Wire);
  // This board's channel order is opposite to the small board: clockwise is positive.
  encoder.begin(4,42); attachInterrupt(42,encoderEdge,CHANGE); attachInterrupt(4,encoderEdge,CHANGE);
  ledcSetup(0,5000,8); ledcAttachPin(6,0); ledcWrite(0,150); expander.digitalWrite(P3,LOW);
  garden.begin();
  ledcSetup(1,5000,8); ledcAttachPin(43,1); ledcWrite(1,0);
}
void loop() {
  uint32_t now=millis();
  static uint32_t inputTime=0,frameTime=0,ledTime=0;
  if (uint32_t(now-inputTime)>=15) {
    inputTime=now;
    garden.touchInput(touchReady?circle::garden::readTouch(Wire,480):circle::TouchPoint{},now);
    garden.press(!expander.digitalRead(P5),now);
  }
  garden.rotate(encoder.consume());
  garden.tick(now);
  if (uint32_t(now-frameTime)>=40) {
    frameTime=now;
    uint32_t started=micros();
    garden.render(canvas,240);
    canvas.flush(); garden.renderTiming.add(micros()-started); ++garden.frames;
  }
  if(uint32_t(now-ledTime)>=50) { ledTime=now; ledcWrite(1,lroundf(255*garden.ambient())); }
  garden.report(480,touchReady); delay(1);
}
