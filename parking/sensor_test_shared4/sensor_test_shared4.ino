// Parking bench test v3: 4x HC-SR04 on ONE shared TRIG, echoes read in parallel
// Pins: TRIG (all four joined) = D2; ECHO A/B/C/D = D3/D4/D5/D6; LCD SDA/SCL = A4/A5
// 2x 74HC595 daisy-chained for the RGB LEDs: SER = D8, SRCLK (clk) = D9, RCLK (latch) = D10,
// SRCLR (reset, active LOW) = D11. Tie OE (pin 13) to GND, SRCLR (pin 10 on the chip) to D11.
// Wire colours: grey = SRCLK (D9), purple = RCLK (D10), blue = SER (D8), green = SRCLR (D11)
// v5: boot-time shift-register test walks one bit across all 16 outputs (see ledSelfTest)
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

const uint8_t N = 4;
const uint8_t TRIG = 2;
const uint8_t ECHO_MASK[N] = {1 << 3, 1 << 4, 1 << 5, 1 << 6};  // PORTD bits = D3..D6
const unsigned long TIMEOUT_US = 25000;
const unsigned long GAP_MS = 60;

const uint8_t SER = 8;     // 595 pin 14 (DS)
const uint8_t SRCLK = 9;   // 595 pin 11 (shift clock)
const uint8_t RCLK = 10;   // 595 pin 12 (latch)
const uint8_t SRCLR = 11;  // 595 pin 10 (reset, active LOW)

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

// Shift 16 bits out, MSB first, then latch. Bit n = Q(n%8) of chip n/8; the chip wired to
// the Uno (its QH' to the second chip's SER) is the one that ends up holding bits 8-15.
void shiftWord(uint16_t w) {
  for (int8_t i = 15; i >= 0; i--) {
    digitalWrite(SER, (w >> i) & 1);
    digitalWrite(SRCLK, HIGH);
    digitalWrite(SRCLK, LOW);
  }
  digitalWrite(RCLK, HIGH);
  digitalWrite(RCLK, LOW);
}

void ledReset() {  // async clear of the shift registers, then latch the empty state
  digitalWrite(SRCLR, LOW);
  delayMicroseconds(5);
  digitalWrite(SRCLR, HIGH);
  digitalWrite(RCLK, HIGH);
  digitalWrite(RCLK, LOW);
}

// LED -> 595 bit map. Guessed from the 16-bit walk on 2026-12-17: right LED = bits 0-2,
// left = bits 3-5, middle: G=bit 14, B=bit 15 CONFIRMED (user, 17 Dec); middle red unknown (13 is a placeholder). Right/left bits 0-5 still a guess. UNCONFIRMED: fix the numbers
// here if the LCD labels in ledSelfTest() disagree with what lights.
const uint8_t LED_BITS[3][3] = {{0, 1, 2}, {3, 4, 5}, {15, 14, 13}};  // [right,left,middle][B,G,R]
const char *LED_NAME[3] = {"right", "left", "middle"};
const bool WALK_TEST = true;   // true = raw bit walk (to find the middle LED's bits)
const uint8_t WALK_FROM = 0;   // first bit of the walk
const unsigned WALK_MS = 1000; // time per bit
const unsigned long REPEAT_MS = 8000;  // re-run the LED test this long after it ends (0 = boot only)
unsigned long lastLedTest = 0;

uint16_t colour(uint8_t led, bool b, bool g, bool r) {
  return ((uint16_t)b << LED_BITS[led][0]) | ((uint16_t)g << LED_BITS[led][1]) |
         ((uint16_t)r << LED_BITS[led][2]);
}

// Right LED first, then left, then middle: blue, green, red, yellow (G+R), 0.8 s each.
void ledMapTest() {
  lcd->clear();
  lcd->print("LED map test");
  const char *cn[4] = {"blue  ", "green ", "red   ", "yellow"};
  for (uint8_t l = 0; l < 3; l++) {
    for (uint8_t c = 0; c < 4; c++) {
      lcd->setCursor(0, 1);
      lcd->print(LED_NAME[l]);
      lcd->print(' ');
      lcd->print(cn[c]);
      lcd->print("   ");
      shiftWord(colour(l, c == 0, c == 1 || c == 3, c == 2 || c == 3));
      delay(800);
    }
    shiftWord(0);
    delay(300);
  }
  shiftWord(0xFFFF);
  lcd->setCursor(0, 1);
  lcd->print("all on          ");
  delay(1000);
  ledReset();
}

// Boot-time check: walk one bit across all 16 outputs (0.5 s each, LCD shows the bit number),
// then everything on, then clear with the reset pin. ~10 s, blocking.
void ledSelfTest() {
  if (!WALK_TEST) { ledMapTest(); return; }
  lcd->clear();
  lcd->print("595 test");
  for (uint8_t n = WALK_FROM; n < 16; n++) {
    lcd->setCursor(0, 1);
    lcd->print("bit ");
    lcd->print(n);
    lcd->print(" chip");
    lcd->print(n / 8 + 1);
    lcd->print(" Q");
    lcd->print(n % 8);
    lcd->print("  ");
    shiftWord((uint16_t)1 << n);
    delay(WALK_MS);
  }
  lcd->setCursor(0, 1);
  lcd->print("all on          ");
  shiftWord(0xFFFF);
  delay(1000);
  lcd->setCursor(0, 1);
  lcd->print("reset pin       ");
  ledReset();
  delay(800);
}

void setup() {
  Serial.begin(9600);
  Wire.begin();
  pinMode(TRIG, OUTPUT);
  for (uint8_t i = 3; i <= 6; i++) pinMode(i, INPUT);
  pinMode(SER, OUTPUT);
  pinMode(SRCLK, OUTPUT);
  pinMode(RCLK, OUTPUT);
  pinMode(SRCLR, OUTPUT);
  digitalWrite(SRCLR, HIGH);
  ledReset();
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
  ledSelfTest();
  lcd->clear();
  lastLedTest = millis();
}

void loop() {
  if (REPEAT_MS && millis() - lastLedTest >= REPEAT_MS) {
    ledSelfTest();
    lcd->clear();
    lastLedTest = millis();
  }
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
