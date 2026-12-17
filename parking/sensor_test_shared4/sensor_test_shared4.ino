// Parking bench test v3: 4x HC-SR04 on ONE shared TRIG, echoes read in parallel
// Pins: TRIG (all four joined) = D2; ECHO A/B/C/D = D3/D4/D5/D6; LCD SDA/SCL = A4/A5
// 2x 74HC595 daisy-chained for the RGB LEDs: SER = D8, SRCLK (clk) = D9, RCLK (latch) = D10,
// SRCLR (reset, active LOW) = D11. Tie OE (pin 13) to GND, SRCLR (pin 10 on the chip) to D11.
// Wire colours: grey = SRCLK (D9), purple = RCLK (D10), blue = SER (D8), green = SRCLR (D11)
// v7: yellow dimmed via Timer1 ISR (red full, green 1 of 4 phases); Timer1 used so tone() stays free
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

// LED -> 595 bit map [B, G, R], from the user's walk on 2026-12-17 (after rewiring):
//   right: 0 = B, 1 = G, 2 = R (CONFIRMED, user 17 Dec after more rewiring)
//   left:  3 = B, 5 = G (seen); 4 = R (inferred)
//   middle: 13 = G, 14 = B, 15 = R (CONFIRMED)
const uint8_t LED_BITS[3][3] = {{0, 1, 2}, {3, 5, 4}, {14, 13, 15}};  // [right,left,middle][B,G,R]
const char *LED_NAME[3] = {"right", "left", "middle"};
// One buzzer per space: right = ACTIVE on 595 bit 9 (second chip, QB, shrill ~2.6 kHz), left = A0 and
// middle = A1 (passive, so the ISR plays a ~2.6 kHz square wave to match the right one).
const uint8_t BUZZ_BIT_RIGHT = 9;
const uint8_t BUZZ_LEFT = A0;
const uint8_t BUZZ_MIDDLE = A1;
volatile uint16_t buzBits = 0;   // OR-ed into every word the ISR shifts out
const bool BUZZER_TEST = false;  // true = at boot sound right, left, middle buzzer 0.6 s each
const bool BOOT_TEST = false;  // true = run the LED self-test at power-up (~10 s)
const bool WALK_TEST = false;  // true = raw bit walk (to find the middle LED's bits)
const uint8_t WALK_TO = 7;     // last bit of the walk
const uint8_t WALK_FROM = 0;   // first bit of the walk
const unsigned WALK_MS = 2000; // time per bit
const unsigned long REPEAT_MS = 0;     // re-run the LED test this long after it ends (0 = boot only)
unsigned long lastLedTest = 0;

uint16_t colour(uint8_t led, bool b, bool g, bool r) {
  return ((uint16_t)b << LED_BITS[led][0]) | ((uint16_t)g << LED_BITS[led][1]) |
         ((uint16_t)r << LED_BITS[led][2]);
}

// Distance bands in cm, set by the user on 17 Dec: 10+ green, 5-7 yellow, under 5 red
// (8-9 is covered as yellow). Original plan was 30/15.
const int SAFE_ABOVE = 9;     // d > 9 (10+)  -> green (idle readings sit at 12-22 cm)
const int DANGER_BELOW = 3;   // d < 3       -> red; 3 to 9 -> yellow
// Sensor -> LED. Physically A = left space, B = middle, C = right (user, 17 Dec), so the right
// LED follows C, the left LED follows A, the middle LED follows B. D has no LED. No echo = off.
const uint8_t SENSOR_LED[3] = {2, 0, 1};  // [right,left,middle LED] -> sensor index (A=0..)

#ifndef ALL_ON_TEST
#define ALL_ON_TEST 0   // wiring check, build with -D: 1 = all colours on, 2 = red only, 3 = green only, 4 = blue only
#endif
const uint16_t ALL_LED_BITS = (ALL_ON_TEST == 2) ? 0x8014   // red:   bits 2, 4, 15
                            : (ALL_ON_TEST == 3) ? 0x2022   // green: bits 1, 5, 13
                            : (ALL_ON_TEST == 4) ? 0x4009   // blue:  bits 0, 3, 14
                            : 0xE03F;                       // every LED leg (not the spare outputs)
const int HYST = 1;                 // cm a reading must cross a threshold by before the band changes
const uint8_t MISS_LIMIT = 5;       // consecutive no-echo readings before the LED goes off
int8_t band[3] = {-1, -1, -1};      // -1 off, 0 safe (green), 1 caution (yellow), 2 danger (red)
uint8_t miss[3] = {0, 0, 0};

// Parked = a car that has stopped: occupied (yellow/red) and the distance has stayed within STABLE_CM
// for STABLE_MS. Parked spaces show BLUE and stop beeping. A parked car counts as moving again if it
// moves more than LEAVE_CM, or the space goes green / loses the echo.
const int STABLE_CM = 2;
const unsigned long STABLE_MS = 3000;
const int LEAVE_CM = 4;
bool parked[3] = {false, false, false};
int refCm[3] = {0, 0, 0};
unsigned long stableSince[3] = {0, 0, 0};

// Right LED first, then left, then middle: red, yellow (G+R), green, 0.8 s each.
void ledMapTest() {
  lcd->clear();
  lcd->print("LED map test");
  const char *cn[3] = {"red   ", "yellow", "green "};
  for (uint8_t l = 0; l < 3; l++) {
    for (uint8_t c = 0; c < 3; c++) {
      lcd->setCursor(0, 1);
      lcd->print(LED_NAME[l]);
      lcd->print(' ');
      lcd->print(cn[c]);
      lcd->print("   ");
      shiftWord(colour(l, false, c != 0, c != 2));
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
  for (uint8_t n = WALK_FROM; n <= WALK_TO; n++) {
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

const uint8_t YELLOW_GREEN_PHASES = 5;  // green phases of 16 in yellow: 4 = orangy, 6 = too green, 1-2 = red, 16 = yellowish-green

// Timer1 ISR (~15.6 kHz) multiplexes the dimmed-green word so yellow looks yellow, even while
// pingAll() blocks. Uses direct PORTB writes (D8=SER PB0, D9=SRCLK PB1, D10=RCLK PB2).
// Timer1 is used instead of Timer2 so tone() stays free for the buzzer.
volatile uint16_t wFull = 0, wDim = 0;
volatile uint8_t phase = 0;
uint16_t isrLast = 0xFFFF;

void shiftFast(uint16_t w) {
  for (int8_t i = 15; i >= 0; i--) {
    if ((w >> i) & 1) PORTB |= 0x01; else PORTB &= ~0x01;
    PORTB |= 0x02; PORTB &= ~0x02;
  }
  PORTB |= 0x04; PORTB &= ~0x04;
}

// Servo gates, driven from the Timer1 ISR (the Servo library would take Timer1 and clash with it).
// Gate 0 = D7 (PD7), gate 1 = D12 (PB4). 20 ms frame = 312 ticks of 64 us. Rising edges are on tick
// boundaries (gate 1 is staggered 160 ticks after gate 0 so the two never overlap); the falling edge
// uses Timer1 compare B, which gives 4 us resolution (~0.2 degrees) instead of 64 us.
const bool GATE_ACTIVE_HIGH = true;   // true: button to 5V + 4.7k pull-down on A2; false: button to GND, internal pull-up
const uint16_t GATE_NEUTRAL_US = 1500;
const int16_t GATE_TRIM_US[2] = {0, 0};           // per-servo centre offset, +/- a few tens of us
// Per gate [D7, D12]. D7's servo is mounted the other way round, so its numbers are mirrored.
const uint16_t GATE_CLOSED_US[2] = {2250, 832};   // D7: 2250 hums at the stop but closes fully (user accepts); D12 user-tuned
const uint16_t GATE_OPEN_US[2] = {1152, 1792};    // tune to your gates' travel
const bool SERVO_TEST = false;                    // true = both gates keep opening and closing
const uint16_t GATE_START_TICK[2] = {0, 160};
volatile uint16_t gateEndTick[2] = {0, 0};
volatile uint8_t gateEndOff[2] = {0, 0};          // 4 us counts into the end tick
volatile uint8_t fallGate = 0;
uint16_t servoTick = 0;

void setGateUs(uint8_t g, uint16_t us) {          // call from the main loop
  us += GATE_TRIM_US[g];
  if (us < 500) us = 500;
  if (us > 2500) us = 2500;
  uint16_t et = GATE_START_TICK[g] + us / 64;
  uint8_t eo = (us % 64) / 4;
  noInterrupts();
  gateEndTick[g] = et;
  gateEndOff[g] = eo;
  interrupts();
}

inline void gateFall(uint8_t g) {
  if (g == 0) PORTD &= ~0x80; else PORTB &= ~0x10;
}

ISR(TIMER1_COMPB_vect) {                          // falling edge, exactly OCR1B counts into the tick
  gateFall(fallGate);
  TIMSK1 &= ~(1 << OCIE1B);
}

volatile bool sndLeft = false, sndMiddle = false;  // gate the ~2.6 kHz square wave on A0 / A1
uint8_t toneDiv = 0, toneLevel = 0;

ISR(TIMER1_COMPA_vect, ISR_NOBLOCK) {      // NOBLOCK so compare B (servo edge) can interrupt the 595 shifting
  // servo section first, to keep the rising edge close to the tick
  if (++servoTick >= 312) servoTick = 0;
  if (servoTick == GATE_START_TICK[0]) PORTD |= 0x80;
  if (servoTick == GATE_START_TICK[1]) PORTB |= 0x10;
  for (uint8_t g = 0; g < 2; g++) {
    if (servoTick == gateEndTick[g]) {
      uint8_t off = gateEndOff[g];
      if (off < 2) gateFall(g);                   // too close to the tick to arm compare B in time
      else {
        fallGate = g;
        OCR1B = off;
        TIFR1 = (1 << OCF1B);
        TIMSK1 |= (1 << OCIE1B);
      }
    }
  }
  phase = (phase + 1) & 15;
  // software tone for the two passive buzzers (A0 = PC0, A1 = PC1), up to 2 at once; PC4/PC5 (I2C) untouched
  if (++toneDiv >= 3) { toneDiv = 0; toneLevel ^= 1; }
  uint8_t pc = toneLevel ? ((sndLeft ? 0x01 : 0) | (sndMiddle ? 0x02 : 0)) : 0;
  PORTC = (PORTC & ~0x03) | pc;
  uint16_t w = ((phase < YELLOW_GREEN_PHASES) ? wFull : wDim) | buzBits;
  if (w != isrLast) { isrLast = w; shiftFast(w); }
}

void startLedIsr() {
  noInterrupts();
  TCCR1A = 0;
  TCCR1B = (1 << WGM12) | (1 << CS11) | (1 << CS10);  // CTC, /64
  OCR1A = 15;                                          // 16 MHz / 64 / 16 = ~15.6 kHz tick; tone = tick / 6 = ~2.6 kHz
  TCNT1 = 0;
  TIMSK1 = (1 << OCIE1A);
  interrupts();
}

unsigned long lastLatch = 0;

void updateLeds() {
  uint16_t full = 0, dim = 0;
  for (uint8_t l = 0; l < 3; l++) {
    int d = cm[SENSOR_LED[l]];
    if (d < 0) {
      if (miss[l] < MISS_LIMIT) miss[l]++;
      if (miss[l] >= MISS_LIMIT) band[l] = -1;     // keep the old band until enough misses
    } else {
      miss[l] = 0;
      int8_t b = band[l];
      // hysteresis: from a band, only leave it once past its edge by HYST
      int8_t want = d > SAFE_ABOVE ? 0 : (d < DANGER_BELOW ? 2 : 1);
      if (b < 0) b = want;
      else if (want < b && d > (b == 2 ? DANGER_BELOW : SAFE_ABOVE) + HYST) b = want;
      else if (want > b && d < (b == 0 ? SAFE_ABOVE : DANGER_BELOW) - HYST) b = want;
      band[l] = b;
    }
    if (band[l] < 1) { parked[l] = false; stableSince[l] = 0; }           // free or no echo: not parked
    else if (d >= 0) {
      if (parked[l]) {
        if (abs(d - refCm[l]) > LEAVE_CM) { parked[l] = false; refCm[l] = d; stableSince[l] = millis(); }
      } else if (stableSince[l] == 0 || abs(d - refCm[l]) > STABLE_CM) {
        refCm[l] = d; stableSince[l] = millis();                         // moved: restart the timer
      } else if (millis() - stableSince[l] >= STABLE_MS) {
        parked[l] = true;
      }
    }
    if (band[l] < 0) continue;
    if (parked[l]) {                                                      // parked: blue only
      full |= colour(l, true, false, false);
      dim |= colour(l, true, false, false);
      continue;
    }
    bool g = band[l] != 2, r = band[l] != 0;
    full |= colour(l, false, g, r);
    dim |= colour(l, false, g && band[l] != 1, r);  // yellow: green only in its short phase
  }
  if (ALL_ON_TEST) full = dim = ALL_LED_BITS;
  noInterrupts();
  wFull = full;
  wDim = dim;
  if (millis() - lastLatch > 1000) { isrLast = 0xFFFF; lastLatch = millis(); }  // periodic refresh
  interrupts();
}

// Warning pattern per space: green = silent, yellow = 100 ms beep every 800 ms, red = every 200 ms.
// LED index l: 0 = right, 1 = left, 2 = middle (same as LED_BITS / band[]).
void updateBuzzer() {
  bool on[3];
  for (uint8_t l = 0; l < 3; l++) {
    int8_t b = band[l];
    on[l] = (b >= 1) && !parked[l] && ((millis() % ((b == 2) ? 200 : 800)) < 100);
  }
  sndLeft = on[1];
  sndMiddle = on[2];
  uint16_t bits = on[0] ? ((uint16_t)1 << BUZZ_BIT_RIGHT) : 0;
  noInterrupts();
  buzBits = bits;
  interrupts();
}

const bool BOOT_JINGLE = true;   // short startup sound on all three buzzers, one at a time (~1.5 s)

void note(uint8_t pin, unsigned freq, unsigned ms) {
  tone(pin, freq, ms);
  delay(ms + 30);
}

void bootJingle() {
  shiftWord((uint16_t)1 << BUZZ_BIT_RIGHT); delay(120); shiftWord(0); delay(80);  // right (active) chirp
  note(BUZZ_LEFT, 880, 120);  note(BUZZ_LEFT, 1320, 120);  note(BUZZ_LEFT, 1760, 160);
  note(BUZZ_MIDDLE, 1320, 120); note(BUZZ_MIDDLE, 1760, 120); note(BUZZ_MIDDLE, 2349, 160);
  shiftWord((uint16_t)1 << BUZZ_BIT_RIGHT); delay(200); shiftWord(0);               // right closes it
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
  initButtons();
  pinMode(7, OUTPUT);
  pinMode(12, OUTPUT);
  pinMode(BUZZ_LEFT, OUTPUT);
  pinMode(BUZZ_MIDDLE, OUTPUT);
  digitalWrite(BUZZ_LEFT, LOW);
  digitalWrite(BUZZ_MIDDLE, LOW);
  if (BUZZER_TEST) {
    lcd->clear();
    lcd->print("buzzer test");
    lcd->setCursor(0, 1); lcd->print("right (595 b9)  ");
    shiftWord((uint16_t)1 << BUZZ_BIT_RIGHT); delay(600); shiftWord(0);
    lcd->setCursor(0, 1); lcd->print("left (A0)       ");
    tone(BUZZ_LEFT, 2600, 600); delay(700);
    lcd->setCursor(0, 1); lcd->print("middle (A1)     ");
    tone(BUZZ_MIDDLE, 2600, 600); delay(700);
  }
  if (BOOT_JINGLE) bootJingle();
  if (BOOT_TEST) ledSelfTest();
  lcd->clear();
  lastLedTest = millis();
  setGateUs(0, GATE_CLOSED_US[0]);  // gates start closed
  setGateUs(1, GATE_CLOSED_US[1]);
  startLedIsr();
}

// Gate button on A2 (other leg to GND, internal pull-up): each press toggles both gates open/closed.
// Two gate buttons, one per gate. A2 (left, active low: button to GND, internal pull-up) toggles gate 1 (D12);
// A3 (right, active low, same wiring) toggles gate 0 (D7). A gate must ONLY move on a real click: the press has to stay high for
// 120 ms, buttons are ignored for the first second after power-up and for 1.2 s after any gate moves
// (servo current spikes were coupling into the button lines and re-triggering them).
const unsigned long BUTTON_HOLD_MS = 120;
const unsigned long BUTTON_LOCKOUT_MS = 1200;
unsigned long lastGateMove = 0;
bool gateOpen[2] = {false, false};   // both start closed
unsigned long openedAt[2] = {0, 0};
const unsigned long GATE_AUTO_CLOSE_MS = 5000;   // an open gate closes by itself after this long

struct Button { uint8_t pin; bool activeHigh; uint8_t gate; bool lastRaw, stable; unsigned long changed; };
Button buttons[2] = {
  {A2, false, 1, true, true, 0},    // left button -> D12 gate, active LOW (A2 to GND, internal pull-up, no resistor)
  {A3, false, 0, true, true, 0},    // right button -> D7 gate, active LOW (A3 to GND, internal pull-up, no resistor)
};

void initButtons() {
  for (uint8_t i = 0; i < 2; i++) {
    pinMode(buttons[i].pin, buttons[i].activeHigh ? INPUT : INPUT_PULLUP);
    bool idle = buttons[i].activeHigh ? LOW : HIGH;
    buttons[i].lastRaw = buttons[i].stable = idle;
  }
}

void updateGateButton() {
  for (uint8_t i = 0; i < 2; i++) {
    Button &b = buttons[i];
    bool raw = digitalRead(b.pin);
    if (raw != b.lastRaw) { b.lastRaw = raw; b.changed = millis(); }
    if (millis() - b.changed >= BUTTON_HOLD_MS && raw != b.stable) {   // must stay changed for 120 ms
      b.stable = raw;
      bool locked = millis() < 1000 || millis() - lastGateMove < BUTTON_LOCKOUT_MS;
      if (!locked && b.stable == (b.activeHigh ? HIGH : LOW)) {        // pressed
        lastGateMove = millis();
        gateOpen[b.gate] = !gateOpen[b.gate];
        if (gateOpen[b.gate]) openedAt[b.gate] = millis();
        Serial.print("gate "); Serial.print(b.gate == 0 ? "D7 " : "D12 "); Serial.println(gateOpen[b.gate] ? "OPEN" : "CLOSED");
        setGateUs(b.gate, gateOpen[b.gate] ? GATE_OPEN_US[b.gate] : GATE_CLOSED_US[b.gate]);
      }
    }
  }
}

// LCD: "Occupied:" and the count of occupied spaces out of 3 (e.g. "2/3"), then the letters (A, B, C =
// the sensors) of the occupied ones. Occupied = that space's band is yellow or red, same as its LED.
void showOccupied() {
  static char last[17] = "";
  char letters[8] = "";
  uint8_t count = 0, n = 0;
  for (uint8_t s = 0; s < 3; s++) {
    for (uint8_t l = 0; l < 3; l++) {
      if (SENSOR_LED[l] == s && band[l] >= 1) {
        count++;
        if (n) letters[n++] = ' ';
        letters[n++] = 'A' + s;
      }
    }
  }
  letters[n] = 0;
  char line[17];
  snprintf(line, sizeof line, "%u/3  %-9s", count, letters);   // padded to clear old characters
  if (strcmp(line, last) == 0) return;   // only touch the LCD when it changes
  strcpy(last, line);
  lcd->setCursor(0, 0);
  lcd->print("Occupied:       ");
  lcd->setCursor(0, 1);
  lcd->print(line);
}

void autoCloseGates() {
  for (uint8_t g = 0; g < 2; g++) {
    if (gateOpen[g] && millis() - openedAt[g] >= GATE_AUTO_CLOSE_MS) {
      gateOpen[g] = false;
      Serial.print("gate "); Serial.print(g == 0 ? "D7 " : "D12 "); Serial.println("AUTO-CLOSED");
      setGateUs(g, GATE_CLOSED_US[g]);
    }
  }
}

void loop() {
  updateGateButton();
  autoCloseGates();
  if (SERVO_TEST) {  // toggle both gates every 1.5 s
    static unsigned long lastGate = 0;
    static bool open = false;
    if (millis() - lastGate >= 1500) {
      lastGate = millis();
      open = !open;
      for (uint8_t g = 0; g < 2; g++) setGateUs(g, open ? GATE_OPEN_US[g] : GATE_CLOSED_US[g]);
    }
  }
  if (false && REPEAT_MS && millis() - lastLedTest >= REPEAT_MS) {
    ledSelfTest();
    lcd->clear();
    lastLedTest = millis();
  }
  if (millis() - lastPing >= GAP_MS) {
    lastPing = millis();
    pingAll();
    updateLeds();
    showOccupied();
    updateBuzzer();
    for (uint8_t i = 0; i < N; i++) {
      Serial.print(cm[i]);
      Serial.print(i < N - 1 ? ',' : '\n');
    }
  }
}
