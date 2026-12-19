/*
 * Smart parking bench model (KIE1004 assignment), Arduino Uno.
 *
 * Three parking spaces (A, B, C = left, middle, right) each have an HC-SR04 distance sensor, an RGB
 * LED and a buzzer. A fourth sensor (D) is read but has no LED. Two servo gates are opened by push
 * buttons and close themselves again. A 16x2 I2C LCD shows how many spaces are occupied.
 *
 * Behaviour
 *   - distance > 9 cm  -> space free     (green, silent)
 *   - 3..9 cm          -> car close      (yellow, short beep every 800 ms)
 *   - < 3 cm           -> car too close  (red, beep every 200 ms)
 *   - occupied and the distance stays within 2 cm for 3 s -> "parked": blue, silent
 *   - press a gate button -> that gate opens, closes by itself after 5 s (or on the next press)
 *
 * Pins
 *   D2          TRIG, shared by all four sensors
 *   D3..D6      ECHO of sensor A, B, C, D (read together from PORTD)
 *   D8/D9/D10/D11  two daisy-chained 74HC595: SER / SRCLK / RCLK / SRCLR (OE tied to GND)
 *               wire colours: blue = SER, grey = SRCLK, purple = RCLK, green = SRCLR
 *   D7, D12     servo signal for gate 0 / gate 1
 *   A0, A1      passive buzzers (left, middle); the right buzzer is active, on 595 bit 9
 *   A2, A3      gate buttons to GND (internal pull-up): A2 -> gate 1 (D12), A3 -> gate 0 (D7)
 *   A4/A5       LCD I2C (SDA/SCL)
 *
 * Timer1 runs a ~15.6 kHz interrupt that does three jobs so they keep running while the (blocking)
 * ultrasonic read is in progress: it multiplexes the dimmed-green LED word (so "yellow" looks yellow),
 * generates the 2.6 kHz tone for the passive buzzers, and produces the servo pulses.
 * Timer1 is used instead of Timer2 so that tone() stays available for the boot jingle.
 *
 * Library: LiquidCrystal_I2C.
 */
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ---------------------------------------------------------------------------------------------
// Configuration
// ---------------------------------------------------------------------------------------------

// Ultrasonic sensors
const uint8_t N = 4;                                            // sensors A..D
const uint8_t TRIG = 2;
const uint8_t ECHO_MASK[N] = {1 << 3, 1 << 4, 1 << 5, 1 << 6};  // PORTD bits = D3..D6
const unsigned long TIMEOUT_US = 25000;                         // no echo after this long = no reading
const unsigned long GAP_MS = 60;                                // time between ping rounds

// 74HC595 shift registers (RGB LEDs and the right buzzer)
const uint8_t SER = 8;     // 595 pin 14 (DS)
const uint8_t SRCLK = 9;   // 595 pin 11 (shift clock)
const uint8_t RCLK = 10;   // 595 pin 12 (latch)
const uint8_t SRCLR = 11;  // 595 pin 10 (reset, active LOW)

// LED index l: 0 = right, 1 = left, 2 = middle.
// LED_BITS[l] = 595 output bit of the {blue, green, red} leg, from the walk test of 17 Dec 2026.
const uint8_t LED_BITS[3][3] = {{0, 1, 2}, {3, 5, 4}, {14, 13, 15}};
// Physically A = left, B = middle, C = right, so the right LED follows C, left follows A, middle B.
const uint8_t SENSOR_LED[3] = {2, 0, 1};  // LED index -> sensor index (A = 0 ..)

// Distance bands (cm)
const int SAFE_ABOVE = 9;     // d > 9           -> green
const int DANGER_BELOW = 3;   // d < 3           -> red; 3 to 9 -> yellow
const int HYST = 1;           // cm a reading must cross a threshold by before the band changes
const uint8_t MISS_LIMIT = 5; // consecutive no-echo readings before the LED goes off

// Parked = occupied (yellow/red) and the distance stayed within STABLE_CM for STABLE_MS.
// A parked space shows blue and stops beeping. It stops being parked if the distance changes by
// more than LEAVE_CM, the space goes green, or the echo is lost.
const int STABLE_CM = 2;
const unsigned long STABLE_MS = 3000;
const int LEAVE_CM = 4;

// Yellow = red at full brightness + green in only YELLOW_GREEN_PHASES of 16 ISR phases.
// 4 looks orange, 6 too green, 16 yellowish-green.
const uint8_t YELLOW_GREEN_PHASES = 5;

// Buzzers: right = active buzzer on 595 bit 9; left (A0) and middle (A1) are passive and get a
// ~2.6 kHz square wave from the ISR so all three sound alike.
const uint8_t BUZZ_BIT_RIGHT = 9;
const uint8_t BUZZ_LEFT = A0;
const uint8_t BUZZ_MIDDLE = A1;
const bool BOOT_JINGLE = true;  // short startup sound, one buzzer at a time (~1.5 s)

// Servo gates. Index 0 = D7 (PD7), index 1 = D12 (PB4). D7's servo is mounted the other way round,
// so its closed/open pulse widths are mirrored. Pulse widths are calculated, not scope-measured.
const uint16_t GATE_CLOSED_US[2] = {2250, 832};   // D7 hums slightly at the stop but closes fully
const uint16_t GATE_OPEN_US[2] = {1152, 1792};
const int16_t GATE_TRIM_US[2] = {0, 0};           // per-servo offset, +/- a few tens of us
const uint16_t GATE_START_TICK[2] = {0, 160};     // rising edges staggered so the pulses never overlap
const unsigned long GATE_AUTO_CLOSE_MS = 5000;    // an open gate closes by itself after this long

// Gate buttons. A press must stay down for BUTTON_HOLD_MS; buttons are ignored for the first second
// after power-up and for BUTTON_LOCKOUT_MS after any gate move (servo current spikes coupled into
// the button lines and re-triggered them).
const unsigned long BUTTON_HOLD_MS = 120;
const unsigned long BUTTON_LOCKOUT_MS = 1200;
const unsigned long BUTTON_BOOT_LOCKOUT_MS = 1000;

// ---------------------------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------------------------

LiquidCrystal_I2C *lcd;
unsigned long lastPing = 0;
int cm[N] = {-1, -1, -1, -1};       // latest distances, -1 = no echo

// Per-LED state (index as LED_BITS)
int8_t band[3] = {-1, -1, -1};      // -1 off, 0 safe (green), 1 caution (yellow), 2 danger (red)
uint8_t miss[3] = {0, 0, 0};
bool parked[3] = {false, false, false};
int refCm[3] = {0, 0, 0};           // distance the parked timer is measured against
unsigned long stableSince[3] = {0, 0, 0};

// Shared with the Timer1 ISR
volatile uint16_t wFull = 0, wDim = 0;    // 595 word for the bright / dim phases
volatile uint16_t buzBits = 0;            // OR-ed into every word the ISR shifts out
volatile bool sndLeft = false, sndMiddle = false;   // gate the square wave on A0 / A1
volatile uint16_t gateEndTick[2] = {0, 0};
volatile uint8_t gateEndOff[2] = {0, 0};  // 4 us counts into the end tick
volatile uint8_t fallGate = 0;
volatile uint8_t phase = 0;
uint16_t isrLast = 0xFFFF;                // last word shifted out, to skip redundant shifts
uint16_t servoTick = 0;
uint8_t toneDiv = 0, toneLevel = 0;
unsigned long lastLatch = 0;

// Gates and buttons
struct Button { uint8_t pin; uint8_t gate; bool lastRaw, stable; unsigned long changed; };
Button buttons[2] = {
  {A2, 1, true, true, 0},   // left button  -> D12 gate
  {A3, 0, true, true, 0},   // right button -> D7 gate
};
bool gateOpen[2] = {false, false};        // both start closed
unsigned long openedAt[2] = {0, 0};
unsigned long lastGateMove = 0;

// ---------------------------------------------------------------------------------------------
// Ultrasonic sensors
// ---------------------------------------------------------------------------------------------

uint8_t findLcd() {  // scan the I2C bus for the LCD backpack, 0 if none answers
  for (uint8_t a = 0x20; a < 0x40; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) return a;
  }
  return 0;
}

// One shared TRIG pulse, then time all four echoes in parallel by polling PIND.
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
    cm[i] = done[i] ? (int)((fall[i] - rise[i]) * 0.0343 / 2) : -1;  // echo time -> cm (343 m/s, there and back)
}

// ---------------------------------------------------------------------------------------------
// LEDs and shift registers
// ---------------------------------------------------------------------------------------------

// Shift 16 bits out, MSB first, then latch. Bit n = Q(n%8) of chip n/8; the chip wired to the Uno
// (its QH' to the second chip's SER) ends up holding bits 8-15. Used outside the ISR.
void shiftWord(uint16_t w) {
  for (int8_t i = 15; i >= 0; i--) {
    digitalWrite(SER, (w >> i) & 1);
    digitalWrite(SRCLK, HIGH);
    digitalWrite(SRCLK, LOW);
  }
  digitalWrite(RCLK, HIGH);
  digitalWrite(RCLK, LOW);
}

// Same as shiftWord but with direct PORTB writes (D8 = PB0, D9 = PB1, D10 = PB2), fast enough for the ISR.
void shiftFast(uint16_t w) {
  for (int8_t i = 15; i >= 0; i--) {
    if ((w >> i) & 1) PORTB |= 0x01; else PORTB &= ~0x01;
    PORTB |= 0x02; PORTB &= ~0x02;
  }
  PORTB |= 0x04; PORTB &= ~0x04;
}

void ledReset() {  // async clear of the shift registers, then latch the empty state
  digitalWrite(SRCLR, LOW);
  delayMicroseconds(5);
  digitalWrite(SRCLR, HIGH);
  digitalWrite(RCLK, HIGH);
  digitalWrite(RCLK, LOW);
}

uint16_t colour(uint8_t led, bool b, bool g, bool r) {
  return ((uint16_t)b << LED_BITS[led][0]) | ((uint16_t)g << LED_BITS[led][1]) |
         ((uint16_t)r << LED_BITS[led][2]);
}

// Update each space's band (with hysteresis), parked state and LED word from the latest readings.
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
  noInterrupts();
  wFull = full;
  wDim = dim;
  if (millis() - lastLatch > 1000) { isrLast = 0xFFFF; lastLatch = millis(); }  // periodic refresh
  interrupts();
}

// ---------------------------------------------------------------------------------------------
// Buzzers
// ---------------------------------------------------------------------------------------------

// Warning pattern per space: green or parked = silent, yellow = 100 ms beep every 800 ms,
// red = 100 ms beep every 200 ms.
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

// ---------------------------------------------------------------------------------------------
// Servo gates and Timer1 interrupt
// ---------------------------------------------------------------------------------------------

// Servo pulses come from the Timer1 ISR (the Servo library would take Timer1 and clash with it).
// A 20 ms frame is 312 ticks of 64 us. Rising edges are on tick boundaries; the falling edge uses
// Timer1 compare B, which gives 4 us resolution (~0.2 degrees) instead of 64 us.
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
  // software tone for the two passive buzzers (A0 = PC0, A1 = PC1); PC4/PC5 (I2C) untouched
  if (++toneDiv >= 3) { toneDiv = 0; toneLevel ^= 1; }
  uint8_t pc = toneLevel ? ((sndLeft ? 0x01 : 0) | (sndMiddle ? 0x02 : 0)) : 0;
  PORTC = (PORTC & ~0x03) | pc;
  // LED word: bright phase for YELLOW_GREEN_PHASES of 16, dim phase otherwise; only shift on change
  uint16_t w = ((phase < YELLOW_GREEN_PHASES) ? wFull : wDim) | buzBits;
  if (w != isrLast) { isrLast = w; shiftFast(w); }
}

void startTimer1() {
  noInterrupts();
  TCCR1A = 0;
  TCCR1B = (1 << WGM12) | (1 << CS11) | (1 << CS10);  // CTC, /64
  OCR1A = 15;                                          // 16 MHz / 64 / 16 = ~15.6 kHz tick; tone = tick / 6 = ~2.6 kHz
  TCNT1 = 0;
  TIMSK1 = (1 << OCIE1A);
  interrupts();
}

// ---------------------------------------------------------------------------------------------
// Buttons and gates
// ---------------------------------------------------------------------------------------------

void initButtons() {
  for (uint8_t i = 0; i < 2; i++) pinMode(buttons[i].pin, INPUT_PULLUP);  // idle HIGH, pressed LOW
}

// Debounced press detection; each press toggles that button's gate.
void updateGateButton() {
  for (uint8_t i = 0; i < 2; i++) {
    Button &b = buttons[i];
    bool raw = digitalRead(b.pin);
    if (raw != b.lastRaw) { b.lastRaw = raw; b.changed = millis(); }
    if (millis() - b.changed >= BUTTON_HOLD_MS && raw != b.stable) {   // level must hold for BUTTON_HOLD_MS
      b.stable = raw;
      bool locked = millis() < BUTTON_BOOT_LOCKOUT_MS || millis() - lastGateMove < BUTTON_LOCKOUT_MS;
      if (!locked && b.stable == LOW) {                                // pressed
        lastGateMove = millis();
        gateOpen[b.gate] = !gateOpen[b.gate];
        if (gateOpen[b.gate]) openedAt[b.gate] = millis();
        Serial.print("gate "); Serial.print(b.gate == 0 ? "D7 " : "D12 "); Serial.println(gateOpen[b.gate] ? "OPEN" : "CLOSED");
        setGateUs(b.gate, gateOpen[b.gate] ? GATE_OPEN_US[b.gate] : GATE_CLOSED_US[b.gate]);
      }
    }
  }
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

// ---------------------------------------------------------------------------------------------
// LCD
// ---------------------------------------------------------------------------------------------

// Line 1 "Occupied:", line 2 the count out of 3 (e.g. "2/3") and the letters of the occupied spaces
// (A, B, C = sensors). Occupied = band yellow or red, the same as the LED. Parked spaces count too.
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

// ---------------------------------------------------------------------------------------------
// Arduino entry points
// ---------------------------------------------------------------------------------------------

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
  pinMode(7, OUTPUT);   // gate 0 servo
  pinMode(12, OUTPUT);  // gate 1 servo
  pinMode(BUZZ_LEFT, OUTPUT);
  pinMode(BUZZ_MIDDLE, OUTPUT);
  digitalWrite(BUZZ_LEFT, LOW);
  digitalWrite(BUZZ_MIDDLE, LOW);
  if (BOOT_JINGLE) bootJingle();
  lcd->clear();
  setGateUs(0, GATE_CLOSED_US[0]);  // gates start closed
  setGateUs(1, GATE_CLOSED_US[1]);
  startTimer1();
}

void loop() {
  updateGateButton();
  autoCloseGates();
  if (millis() - lastPing >= GAP_MS) {
    lastPing = millis();
    pingAll();
    updateLeds();
    showOccupied();
    updateBuzzer();
    for (uint8_t i = 0; i < N; i++) {          // CSV line "A,B,C,D" in cm for the Serial monitor
      Serial.print(cm[i]);
      Serial.print(i < N - 1 ? ',' : '\n');
    }
  }
}
