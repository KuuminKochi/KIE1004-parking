// Parking assignment bench test: 3x HC-SR04 round-robin + 16x2 I2C LCD
// Pins: TRIG/ECHO = D2/D3, D4/D5, D6/D7; LCD SDA/SCL = A4/A5
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

const uint8_t TRIG[3] = {2, 4, 6};
const uint8_t ECHO[3] = {3, 5, 7};
const unsigned long TIMEOUT_US = 25000;  // ~4.3 m
const unsigned long GAP_MS = 40;         // between pings, lets echoes die

LiquidCrystal_I2C *lcd;
unsigned long lastPing = 0;
uint8_t cur = 0;
int cm[3] = {-1, -1, -1};

uint8_t findLcd() {
  for (uint8_t a = 0x20; a < 0x40; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) return a;
  }
  return 0;
}

int readCm(uint8_t i) {
  digitalWrite(TRIG[i], LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG[i], HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG[i], LOW);
  unsigned long d = pulseIn(ECHO[i], HIGH, TIMEOUT_US);
  if (d == 0) return -1;
  return (int)(d * 0.0343 / 2);
}

void show() {
  char line[17];
  lcd->setCursor(0, 0);
  snprintf(line, sizeof line, "A%-3d B%-3d C%-3d ", cm[0], cm[1], cm[2]);
  for (uint8_t i = 0; i < 3; i++) {}  // -1 shows as "-1" = no echo
  lcd->print(line);
  lcd->setCursor(0, 1);
  lcd->print("cm  -1 = no echo");
}

void setup() {
  Serial.begin(9600);
  Wire.begin();
  for (uint8_t i = 0; i < 3; i++) {
    pinMode(TRIG[i], OUTPUT);
    pinMode(ECHO[i], INPUT);
  }
  uint8_t addr = findLcd();
  Serial.print("LCD I2C addr: 0x");
  Serial.println(addr, HEX);
  if (!addr) addr = 0x27;
  lcd = new LiquidCrystal_I2C(addr, 16, 2);
  lcd->init();
  lcd->backlight();
  lcd->setCursor(0, 0);
  lcd->print("Parking test");
  lcd->setCursor(0, 1);
  lcd->print("addr 0x");
  lcd->print(addr, HEX);
  delay(1500);
  lcd->clear();
}

void loop() {
  if (millis() - lastPing >= GAP_MS) {
    lastPing = millis();
    cm[cur] = readCm(cur);
    cur = (cur + 1) % 3;
    if (cur == 0) {
      show();
      Serial.print(cm[0]); Serial.print(',');
      Serial.print(cm[1]); Serial.print(',');
      Serial.println(cm[2]);
    }
  }
}
