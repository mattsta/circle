// Elecrow CrowPanel 2.1-inch: board wiring and panel timings from the pinned vendor bundle.
// A minimal driver/encoder diagnostic independent of the vendor LVGL demo.
#include <Arduino_GFX_Library.h>
#include <PCF8574.h>
#include <Wire.h>
#include <math.h>
#include <CircleWire.h>
static_assert(circle::MaxPayload == 226, "Unexpected wire payload budget");

PCF8574 expander(0x21);
Arduino_ESP32RGBPanel *bus = new Arduino_ESP32RGBPanel(
  16, 2, 1, 40, 7, 15, 41,
  46, 3, 8, 18, 17,
  14, 13, 12, 11, 10, 9,
  5, 45, 48, 47, 21);
Arduino_ST7701_RGBPanel *screen = new Arduino_ST7701_RGBPanel(
  bus, GFX_NOT_DEFINED, 0, false, 480, 480,
  st7701_type5_init_operations, sizeof(st7701_type5_init_operations), true,
  10, 4, 20, 10, 4, 20);
int32_t position = 0;
uint8_t previous = 0;
int lastX = 240, lastY = 80;

void setup() {
  Serial.begin(115200);
  Wire.begin(38, 39);
  expander.pinMode(P0, OUTPUT);
  expander.pinMode(P2, OUTPUT);
  expander.pinMode(P3, OUTPUT);
  expander.pinMode(P4, OUTPUT);
  expander.pinMode(P5, INPUT_PULLUP);
  if (!expander.begin()) {
    Serial.println("{\"error\":\"PCF8574 initialization failed\"}");
    while (true) delay(1000);
  }
  expander.digitalWrite(P3, HIGH);
  expander.digitalWrite(P4, HIGH);
  delay(100);
  expander.digitalWrite(P4, LOW);
  delay(120);
  expander.digitalWrite(P4, HIGH);
  expander.digitalWrite(P0, HIGH);
  expander.digitalWrite(P2, HIGH);
  delay(120);
  screen->begin();
  screen->fillScreen(0x0000);
  screen->drawCircle(240, 240, 170, 0xFD20);
  screen->setTextColor(0xFD20, 0x0000);
  screen->setTextSize(12);
  screen->setCursor(205, 170);
  screen->print("A");
  screen->setTextSize(2);
  screen->setCursor(180, 290);
  screen->print("480 x 480");
  ledcSetup(0, 5000, 8);
  ledcAttachPin(6, 0);
  ledcWrite(0, 128);
  expander.digitalWrite(P3, LOW);
  pinMode(42, INPUT_PULLUP);
  pinMode(4, INPUT_PULLUP);
  previous = (digitalRead(42) << 1) | digitalRead(4);
}

void loop() {
  static const int8_t quadrature[] = {0,-1,1,0,1,0,0,-1,-1,0,0,1,0,1,-1,0};
  uint8_t current = (digitalRead(42) << 1) | digitalRead(4);
  position += quadrature[(previous << 2) | current];
  previous = current;
  static uint32_t lastFrame = 0, lastReport = 0;
  if (millis() - lastFrame >= 30) {
    lastFrame = millis();
    screen->fillCircle(lastX, lastY, 7, 0x0000);
    float angle = position * 0.025f - 1.5708f;
    lastX = 240 + int(cosf(angle) * 155);
    lastY = 240 + int(sinf(angle) * 155);
    screen->fillCircle(lastX, lastY, 7, 0xFFE0);
  }
  if (millis() - lastReport >= 1000) {
    lastReport = millis();
    Serial.printf("{\"board\":\"crowpanel-large\",\"label\":\"A\",\"width\":480,\"height\":480,\"encoder\":%ld}\n", long(position));
  }
  delay(1);
}
