// Elecrow CrowPanel 1.28-inch: board wiring from the pinned vendor bundle.
// A minimal driver/encoder diagnostic independent of the vendor LVGL demo.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <math.h>
#include <CircleWire.h>
static_assert(circle::MaxPayload == 226, "Unexpected wire payload budget");

class Display : public lgfx::LGFX_Device {
  lgfx::Bus_SPI bus;
  lgfx::Panel_GC9A01 panel;

public:
  Display() {
    auto spi = bus.config();
    spi.spi_host = SPI2_HOST;
    spi.spi_mode = 0;
    spi.freq_write = 40000000;
    spi.spi_3wire = true;
    spi.use_lock = true;
    spi.dma_channel = SPI_DMA_CH_AUTO;
    spi.pin_sclk = 10;
    spi.pin_mosi = 11;
    spi.pin_miso = -1;
    spi.pin_dc = 3;
    bus.config(spi);
    panel.setBus(&bus);
    auto lcd = panel.config();
    lcd.pin_cs = 9;
    lcd.pin_rst = 14;
    lcd.pin_busy = -1;
    lcd.memory_width = lcd.panel_width = 240;
    lcd.memory_height = lcd.panel_height = 240;
    lcd.readable = false;
    lcd.invert = true;
    lcd.rgb_order = false;
    lcd.bus_shared = false;
    panel.config(lcd);
    setPanel(&panel);
  }
};

Display screen;
int32_t position = 0;
uint8_t previous = 0;
int lastX = 120, lastY = 34;

void setup() {
  Serial.begin(115200);
  pinMode(1, OUTPUT); digitalWrite(1, HIGH);
  pinMode(2, OUTPUT); digitalWrite(2, HIGH);
  pinMode(45, INPUT_PULLUP);
  pinMode(42, INPUT_PULLUP);
  pinMode(41, INPUT_PULLUP);
  previous = (digitalRead(45) << 1) | digitalRead(42);
  screen.init();
  screen.fillScreen(0x0000);
  screen.drawCircle(120, 120, 86, 0x07FF);
  screen.setTextColor(0x07FF, 0x0000);
  screen.setTextSize(6);
  screen.setCursor(103, 83);
  screen.print("B");
  screen.setTextSize(1);
  screen.setCursor(87, 144);
  screen.print("240 x 240");
  ledcSetup(0, 5000, 8);
  ledcAttachPin(46, 0);
  ledcWrite(0, 128);
}

void loop() {
  static const int8_t quadrature[] = {0,-1,1,0,1,0,0,-1,-1,0,0,1,0,1,-1,0};
  uint8_t current = (digitalRead(45) << 1) | digitalRead(42);
  position += quadrature[(previous << 2) | current];
  previous = current;
  static uint32_t lastFrame = 0, lastReport = 0;
  if (millis() - lastFrame >= 30) {
    lastFrame = millis();
    screen.fillCircle(lastX, lastY, 5, 0x0000);
    float angle = position * 0.025f - 1.5708f;
    lastX = 120 + int(cosf(angle) * 73);
    lastY = 120 + int(sinf(angle) * 73);
    screen.fillCircle(lastX, lastY, 5, digitalRead(41) ? 0xFFE0 : 0xF81F);
  }
  if (millis() - lastReport >= 1000) {
    lastReport = millis();
    Serial.printf("{\"board\":\"crowpanel-small\",\"label\":\"B\",\"width\":240,\"height\":240,\"encoder\":%ld,\"pressed\":%s}\n",
                  long(position), digitalRead(41) ? "false" : "true");
  }
  delay(1);
}
