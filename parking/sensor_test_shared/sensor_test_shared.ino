// Parking bench test v2: 3x HC-SR04 on ONE shared TRIG, echoes read in parallel
// Pins: TRIG (all three joined) = D2; ECHO A/B/C = D3/D4/D5; LCD SDA/SCL = A4/A5
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

const uint8_t TRIG = 2;
const uint8_t ECHO_MASK[3] = {1 << 3, 1 << 4, 1 << 5};  // PORTD bits = D3, D4, D5
const unsigned long TIMEOUT_US = 25000;
const unsigned long GAP_MS = 60;

LiquidCrystal_I2C *lcd;
unsigned long lastPing = 0;
int cm[3] = {-1, -1, -1};

uint8_t findLcd() {
  for (uint8_t a = 0x20; a < 0x40; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) return a;
  }
  return 0;
}

void pingAll() {
  unsigned long rise[3] = {0, 0, 0}, fall[3] = {0, 0, 0};
  bool up[3] = {false, false, false}, done[3] = {false, false, false};
  digitalWrite(TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG, LOW);
  unsigned long t0 = micros(), now;
  while ((now = micros()) - t0 < TIMEOUT_US) {
    uint8_t p = PIND;
    for (uint8_t i = 0; i < 3; i++) {
      bool hi = p & ECHO_MASK[i];
      if (hi && !up[i] && !done[i]) { up[i] = true; rise[i] = now; }
      else if (!hi && up[i] && !done[i]) { done[i] = true; fall[i] = now; }
    }
    if (done[0] && done[1] && done[2]) break;
  }
  for (uint8_t i = 0; i < 3; i++)
    cm[i] = done[i] ? (int)((fall[i] - rise[i]) * 0.0343 / 2) : -1;
}

void show() {
  char line[17];
  snprintf(line, sizeof line, "A%-3d B%-3d C%-3d ", cm[0], cm[1], cm[2]);
  lcd->setCursor(0, 0);
  lcd->print(line);
  lcd->setCursor(0, 1);
  lcd->print("shared TRIG D2  ");
}

void setup() {
  Serial.begin(9600);
  Wire.begin();
  pinMode(TRIG, OUTPUT);
  for (uint8_t i = 3; i <= 5; i++) pinMode(i, INPUT);
  uint8_t addr = findLcd();
  Serial.print("LCD I2C addr: 0x");
  Serial.println(addr, HEX);
  if (!addr) addr = 0x27;
  lcd = new LiquidCrystal_I2C(addr, 16, 2);
  lcd->init();
  lcd->backlight();
  lcd->print("Shared TRIG test");
  lcd->setCursor(0, 1);
  lcd->print("addr 0x");
  lcd->print(addr, HEX);
  delay(1500);
  lcd->clear();
}

void loop() {
  if (millis() - lastPing >= GAP_MS) {
    lastPing = millis();
    pingAll();
    show();
    Serial.print(cm[0]); Serial.print(',');
    Serial.print(cm[1]); Serial.print(',');
    Serial.println(cm[2]);
  }
}
