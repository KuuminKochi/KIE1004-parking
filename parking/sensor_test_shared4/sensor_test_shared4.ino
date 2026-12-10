// Parking bench test v3: 4x HC-SR04 on ONE shared TRIG, echoes read in parallel
// Pins: TRIG (all four joined) = D2; ECHO A/B/C/D = D3/D4/D5/D6; LCD SDA/SCL = A4/A5
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

const uint8_t N = 4;
const uint8_t TRIG = 2;
const uint8_t ECHO_MASK[N] = {1 << 3, 1 << 4, 1 << 5, 1 << 6};  // PORTD bits = D3..D6
const unsigned long TIMEOUT_US = 25000;
const unsigned long GAP_MS = 60;

LiquidCrystal_I2C *lcd;
unsigned long lastPing = 0;
int cm[N] = {-1, -1, -1, -1};

uint8_t findLcd() {
  for (uint8_t a = 0x20; a < 0x40; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) return a;
  }
  return 0;
}

void pingAll() {
  unsigned long rise[N] = {0}, fall[N] = {0};
  bool up[N] = {false}, done[N] = {false};
  digitalWrite(TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG, LOW);
  unsigned long t0 = micros(), now;
  while ((now = micros()) - t0 < TIMEOUT_US) {
    uint8_t p = PIND;
    uint8_t finished = 0;
    for (uint8_t i = 0; i < N; i++) {
      bool hi = p & ECHO_MASK[i];
      if (hi && !up[i] && !done[i]) { up[i] = true; rise[i] = now; }
      else if (!hi && up[i] && !done[i]) { done[i] = true; fall[i] = now; }
      if (done[i]) finished++;
    }
    if (finished == N) break;
  }
  for (uint8_t i = 0; i < N; i++)
    cm[i] = done[i] ? (int)((fall[i] - rise[i]) * 0.0343 / 2) : -1;
}

void show() {
  char line[17];
  snprintf(line, sizeof line, "A%-4d B%-4d    ", cm[0], cm[1]);
  lcd->setCursor(0, 0);
  lcd->print(line);
  snprintf(line, sizeof line, "C%-4d D%-4d    ", cm[2], cm[3]);
  lcd->setCursor(0, 1);
  lcd->print(line);
}

void setup() {
  Serial.begin(9600);
  Wire.begin();
  pinMode(TRIG, OUTPUT);
  for (uint8_t i = 3; i <= 6; i++) pinMode(i, INPUT);
  uint8_t addr = findLcd();
  Serial.print("LCD I2C addr: 0x");
  Serial.println(addr, HEX);
  if (!addr) addr = 0x27;
  lcd = new LiquidCrystal_I2C(addr, 16, 2);
  lcd->init();
  lcd->backlight();
  lcd->print("4x shared TRIG");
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
    for (uint8_t i = 0; i < N; i++) {
      Serial.print(cm[i]);
      Serial.print(i < N - 1 ? ',' : '\n');
    }
  }
}
