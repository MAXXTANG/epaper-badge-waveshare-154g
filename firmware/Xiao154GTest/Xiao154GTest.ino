#include <WiFi.h>
#include "EPD_1in54g.h"

// One-shot, serial-triggered diagnostics. Rebooting never refreshes the panel.
static uint8_t image[200 * 200 / 4];
static uint32_t lastTestFinished = 0;
static bool tested = false;
static String command;
uint32_t busyLowSamples = 0;
uint32_t busyHighSamples = 0;
uint32_t busyEdges = 0;

int DEV_Read(UWORD pin) {
  const int value = digitalRead(pin);
  if (pin == EPD_BUSY_PIN) {
    static int previous = -1;
    if (value) ++busyHighSamples; else ++busyLowSamples;
    if (value != previous) {
      if (previous != -1) ++busyEdges;
      previous = value;
      Serial.printf("BUSY level=%d ms=%lu\n", value, (unsigned long)millis());
    }
  }
  return value;
}

static void pixel(int x, int y, uint8_t color) {
  if (x < 0 || x >= 200 || y < 0 || y >= 200) return;
  const int offset = y * 50 + x / 4;
  const int shift = 6 - 2 * (x % 4);
  image[offset] = (image[offset] & ~(3 << shift)) | ((color & 3) << shift);
}

static void rectangle(int x, int y, int w, int h, uint8_t color) {
  for (int yy = y; yy < y + h; ++yy)
    for (int xx = x; xx < x + w; ++xx) pixel(xx, yy, color);
}

static const uint8_t *glyph(char c) {
  static const uint8_t blank[] = {0,0,0,0,0,0,0};
  static const uint8_t one[] = {4,12,4,4,4,4,14};
  static const uint8_t two[] = {14,17,1,2,4,8,31};
  static const uint8_t three[] = {30,1,1,14,1,1,30};
  static const uint8_t four[] = {2,6,10,18,31,2,2};
  static const uint8_t cc[] = {14,17,16,16,16,17,14};
  static const uint8_t gg[] = {14,17,16,23,17,17,14};
  static const uint8_t kk[] = {17,18,20,24,20,18,17};
  static const uint8_t rr[] = {30,17,17,30,20,18,17};
  static const uint8_t ww[] = {17,17,17,21,21,21,10};
  static const uint8_t yy[] = {17,17,10,4,4,4,4};
  switch (c) {
    case '1': return one; case '2': return two; case '3': return three;
    case '4': return four; case 'C': return cc; case 'G': return gg;
    case 'K': return kk; case 'R': return rr; case 'W': return ww;
    case 'Y': return yy; default: return blank;
  }
}

static void text(int x, int y, const char *s, uint8_t color, int scale) {
  while (*s) {
    const uint8_t *rows = glyph(*s++);
    for (int row = 0; row < 7; ++row)
      for (int col = 0; col < 5; ++col)
        if (rows[row] & (1 << (4-col)))
          rectangle(x + col * scale, y + row * scale, scale, scale, color);
    x += 6 * scale;
  }
}

static void makePattern() {
  memset(image, 0x55, sizeof(image)); // G palette: white=01.
  rectangle(0, 0, 200, 2, 0); rectangle(0, 198, 200, 2, 0);
  rectangle(0, 0, 2, 200, 0); rectangle(198, 0, 2, 200, 0);
  text(64, 8, "C3 G", 0, 3);
  rectangle(4, 36, 94, 78, EPD_1IN54G_WHITE);
  rectangle(102, 36, 94, 78, EPD_1IN54G_BLACK);
  rectangle(4, 118, 94, 78, EPD_1IN54G_RED);
  rectangle(102, 118, 94, 78, EPD_1IN54G_YELLOW);
  text(18, 65, "1 W", 0, 3); text(116, 65, "2 K", 1, 3);
  text(18, 147, "3 R", 0, 3); text(116, 147, "4 Y", 0, 3);
}

static void status() {
  Serial.printf("STATUS model=XIAO_ESP32C3 panel=1.54G busy=%d heap=%lu tested=%d driver_ok=%d\n",
    digitalRead(EPD_BUSY_PIN), (unsigned long)ESP.getFreeHeap(), tested, EPD_1IN54G_Ok());
}

static void displayTest() {
  if (tested && millis() - lastTestFinished < 5000) {
    Serial.println("WAIT at least 5 seconds between refreshes"); return;
  }
  tested = true;
  makePattern();
  Serial.println("TEST BEGIN pattern=C3_G_white_black_red_yellow");
  const uint32_t start = millis();
  EPD_1IN54G_Init();
  if (!EPD_1IN54G_Ok()) {
    Serial.println("TEST FAIL stage=init busy_timeout"); lastTestFinished = millis(); return;
  }
  const uint32_t lowBefore = busyLowSamples;
  const uint32_t edgesBefore = busyEdges;
  const uint32_t displayStart = millis();
  EPD_1IN54G_Display(image);
  const uint32_t elapsed = millis() - displayStart;
  const bool observedBusy = busyLowSamples > lowBefore && busyEdges > edgesBefore;
  const bool ok = EPD_1IN54G_Ok();
  Serial.printf("DISPLAY driver_ok=%d elapsed_ms=%lu busy_low_observed=%d busy_edges=%lu total_ms=%lu\n",
    ok, (unsigned long)elapsed, observedBusy, (unsigned long)(busyEdges - edgesBefore),
    (unsigned long)(millis() - start));
  if (ok) EPD_1IN54G_Sleep();
  Serial.printf("TEST %s visual_confirmation_required=1\n",
    (ok && EPD_1IN54G_Ok() && observedBusy && elapsed >= 3000) ? "SIGNALS_OK" : "INCONCLUSIVE");
  lastTestFinished = millis();
}

static void wifiTest() {
  Serial.println("WIFI SCAN BEGIN");
  WiFi.mode(WIFI_STA);
  const int count = WiFi.scanNetworks(false, true);
  int strongest = -127;
  for (int i = 0; i < count; ++i) strongest = max(strongest, int(WiFi.RSSI(i)));
  Serial.printf("WIFI SCAN networks=%d strongest_rssi=%d (no_internet_connection_test)\n", count, strongest);
  WiFi.scanDelete();
  WiFi.mode(WIFI_OFF);
}

void setup() {
  Serial.begin(115200);
  delay(1200);
  DEV_Module_Init();
  Serial.println("XIAO154GTest v1 READY commands=STATUS,TEST,WIFI");
  Serial.println("PINS VCC=3V3 GND=GND DIN=D10/GPIO10 CLK=D8/GPIO8 CS=D1/GPIO3 DC=D2/GPIO4 RST=D3/GPIO5 BUSY=D4/GPIO6");
  status();
}

void loop() {
  while (Serial.available()) {
    const char c = Serial.read();
    if (c == '\n') {
      command.trim();
      if (command == "TEST") displayTest();
      else if (command == "WIFI") wifiTest();
      else if (command == "STATUS") status();
      else if (command.length()) Serial.println("Commands: STATUS TEST WIFI");
      command = "";
    } else if (command.length() < 40 && c != '\r') command += c;
  }
  delay(5);
}
