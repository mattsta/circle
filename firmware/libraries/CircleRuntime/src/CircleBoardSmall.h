#pragma once
#define LGFX_USE_V1
#include <Wire.h>
#include <LovyanGFX.hpp>
#if defined(CIRCLE_BIKE)
#include <CircleBikeBaseLeds.h>
#include <CircleBikeRuntime.h>
#elif defined(CIRCLE_GALLERY)
#include <CircleGalleryRuntime.h>
#else
#include <CircleGardenRuntime.h>
#endif
#include <CircleGardenInputs.h>
#ifndef CIRCLE_BIKE
#include <Adafruit_NeoPixel.h>
#endif

class Display : public lgfx::LGFX_Device {
  lgfx::Bus_SPI bus;
  lgfx::Panel_GC9A01 panel;
public:
  Display() {
    auto spi=bus.config(); spi.spi_host=SPI2_HOST; spi.spi_mode=0; spi.freq_write=40000000;
    spi.spi_3wire=true; spi.use_lock=true; spi.dma_channel=SPI_DMA_CH_AUTO;
    spi.pin_sclk=10; spi.pin_mosi=11; spi.pin_miso=-1; spi.pin_dc=3; bus.config(spi); panel.setBus(&bus);
    auto lcd=panel.config(); lcd.pin_cs=9; lcd.pin_rst=14; lcd.pin_busy=-1;
    lcd.memory_width=lcd.panel_width=240; lcd.memory_height=lcd.panel_height=240;
    lcd.readable=false; lcd.invert=true; lcd.rgb_order=false; lcd.bus_shared=false; panel.config(lcd); setPanel(&panel);
  }
};
Display screen;
lgfx::LGFX_Sprite canvas(&screen);
#if defined(CIRCLE_BIKE)
// RX on the external UART connector. Serial uses native USB.
constexpr gpio_num_t BikeReedPin = GPIO_NUM_44;
constexpr gpio_num_t BikeButtonPin = GPIO_NUM_41;
constexpr uint8_t BikeBacklight = 150;
circle::bike::Runtime bikeComputer;
circle::bike::BaseLeds baseLeds;
#elif defined(CIRCLE_GALLERY)
circle::gallery::Runtime garden(2);
#else
circle::garden::Runtime garden(2);
#endif
circle::garden::Encoder encoder;
#ifndef CIRCLE_BIKE
Adafruit_NeoPixel ambientLeds(5,48,NEO_GRB+NEO_KHZ800);
bool touchReady=false;
#endif
void IRAM_ATTR encoderEdge();
void setup();
void loop();
void IRAM_ATTR encoderEdge() { encoder.edge(); }

void setup() {
  Serial.setTxBufferSize(4096); Serial.setTxTimeoutMs(0); Serial.begin(115200);
  // The vendor schematic/demo requires both display rails enabled, independent
  // of SPI initialization and the backlight PWM. A running renderer cannot detect this.
  pinMode(1,OUTPUT); digitalWrite(1,HIGH);
  pinMode(2,OUTPUT); digitalWrite(2,HIGH);
  encoder.begin(45,42); pinMode(41,INPUT_PULLUP);
  attachInterrupt(45,encoderEdge,CHANGE); attachInterrupt(42,encoderEdge,CHANGE);
  screen.init(); canvas.setColorDepth(16);
  if (!canvas.createSprite(240,240)) { Serial.println("{\"error\":\"canvas allocation failed\"}"); while(true) delay(1000); }
  ledcSetup(0,5000,8); ledcAttachPin(46,0);
#ifdef CIRCLE_BIKE
  ledcWrite(0,BikeBacklight);
  baseLeds.begin();
  bikeComputer.begin(BikeReedPin);
#else
  ledcWrite(0,150);
  Wire1.begin(6,7); Wire1.setTimeOut(10);
  pinMode(5,OUTPUT); digitalWrite(5,HIGH); delay(1); digitalWrite(5,LOW); delay(1);
  pinMode(13,OUTPUT); digitalWrite(13,LOW); delay(10); digitalWrite(13,HIGH); delay(300);
  Wire1.beginTransmission(0x15); Wire1.write(0xFE); Wire1.write(0xFF); Wire1.endTransmission();
  touchReady=circle::garden::touchPresent(Wire1);
  garden.begin();
  ambientLeds.begin(); ambientLeds.clear(); ambientLeds.show();
#endif
}
void loop() {
  uint32_t now=millis();
#ifdef CIRCLE_BIKE
  static uint32_t frameTime=0, lightTime=0;
  static bool panelAsleep=false, backlightPending=false;
  bikeComputer.input(!digitalRead(BikeButtonPin), encoder.consume(), now);
  bikeComputer.tick(now);
  now=millis();
  const bool blank=bikeComputer.screenOff(now);
  if (blank) {
    if (!panelAsleep) {
      ledcWrite(0,0);
      screen.sleep();
      panelAsleep=true;
    }
  } else {
    if (panelAsleep) {
      screen.wakeup();
      frameTime=millis();
      panelAsleep=false;
      backlightPending=true;
    }
    if (uint32_t(millis()-frameTime)>=(backlightPending ? 120 : 40)) {
      frameTime=millis();
      bikeComputer.render(canvas, now);
      canvas.pushSprite(0,0);
      if (backlightPending) {
        ledcWrite(0,BikeBacklight);
        backlightPending=false;
        bikeComputer.displayAwake();
      }
    }
  }
  if (uint32_t(now-lightTime)>=50) {
    lightTime=now;
    baseLeds.update(blank ? circle::bike::LightFrame{} : bikeComputer.lights(now));
  }
  if (blank) bikeComputer.standby(now, BikeReedPin, BikeButtonPin);
  bikeComputer.report(millis(), baseLeds.status(), baseLeds.pinCheck(), baseLeds.litPixels());
  delay(1);
#else
  static uint32_t inputTime=0,frameTime=0,ledTime=0;
  if (uint32_t(now-inputTime)>=15) {
    inputTime=now;
    garden.touchInput(touchReady?circle::garden::readTouch(Wire1,240):circle::TouchPoint{},now);
    garden.press(!digitalRead(41),now);
  }
  garden.rotate(encoder.consume());
  garden.tick(now);
  if (uint32_t(now-frameTime)>=40) {
    frameTime=now;
    uint32_t started=micros();
    garden.render(canvas,240);
    canvas.pushSprite(0,0); garden.renderTiming.add(micros()-started); ++garden.frames;
  }
  if(uint32_t(now-ledTime)>=50) {
    ledTime=now; uint16_t color=circle::garden::identityColor(garden.node);
    for(uint8_t i=0;i<5;++i) {
      float level=garden.ambient()*(.5f+.5f*sinf(garden.ambientPhase()*circle::garden::Tau-i));
      ambientLeds.setPixelColor(i,((color>>11)&31)*255/31*level,((color>>5)&63)*255/63*level,(color&31)*255/31*level);
    }
    ambientLeds.show();
  }
  garden.report(240,touchReady); delay(1);
#endif
}
