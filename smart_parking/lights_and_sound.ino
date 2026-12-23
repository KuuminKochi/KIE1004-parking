/*
 * RGB LEDs and buzzers. The main file only uses setLed() and setBuzzer().
 *
 * The LEDs and the right buzzer hang on two chained 74HC595 chips, which turn 3 Uno pins into 16
 * outputs. A timer interrupt runs 15625 times a second, even while the main program waits for an echo:
 *   - it sends the 16 on/off values to the chips
 *   - yellow = red all the time + green 5/16 of the time (full green looks yellowish-green)
 *   - it makes the 2.6 kHz tone for the two passive buzzers, to match the active one on the right
 */

// 74HC595 wires. The interrupt uses them as bits 0, 1, 2 of PORTB, as digitalWrite is too slow there.
const int DATA_PIN = 8;
const int CLOCK_PIN = 9;
const int LATCH_PIN = 10;
const int CLEAR_PIN = 11;   // LOW clears the chips

// 74HC595 output number of each LED leg, for spaces A, B, C (found by testing, 17 Dec 2026)
const int RED_BIT[SPACES] = {4, 15, 2};
const int GREEN_BIT[SPACES] = {5, 13, 1};
const int BLUE_BIT[SPACES] = {3, 14, 0};

// Buzzers: A and B are passive (A0 and A1), C is active on a 74HC595 output
const int BUZZER_A_PIN = A0;
const int BUZZER_B_PIN = A1;
const int BUZZER_C_BIT = 9;

const byte YELLOW_GREEN_PART = 5;   // out of 16; 4 looks orange, 6 too green

// "volatile" because the interrupt reads these while the main program changes them
volatile unsigned int steadyBits = 0;   // outputs that are on all the time
volatile unsigned int dimBits = 0;      // outputs that are on 5/16 of the time (green in yellow)
volatile bool buzzerAOn = false;
volatile bool buzzerBOn = false;

void setupLightsAndSound() {
  pinMode(DATA_PIN, OUTPUT);
  pinMode(CLOCK_PIN, OUTPUT);
  pinMode(LATCH_PIN, OUTPUT);
  pinMode(CLEAR_PIN, OUTPUT);
  pinMode(BUZZER_A_PIN, OUTPUT);
  pinMode(BUZZER_B_PIN, OUTPUT);
  digitalWrite(CLEAR_PIN, LOW);
  digitalWrite(CLEAR_PIN, HIGH);

  // Timer2: 16 MHz / 8 / 128 = 15625 interrupts a second. (Timer1 belongs to the Servo library.)
  noInterrupts();
  TCCR2A = bit(WGM21);
  TCCR2B = bit(CS21);
  OCR2A = 127;
  TIMSK2 = bit(OCIE2A);
  interrupts();
}

void setLed(int space, Colour colour) {
  unsigned int steady = steadyBits;
  unsigned int dim = dimBits;
  bitWrite(steady, RED_BIT[space], colour == RED || colour == YELLOW || colour == PURPLE);
  bitWrite(steady, GREEN_BIT[space], colour == GREEN);
  bitWrite(steady, BLUE_BIT[space], colour == BLUE || colour == PURPLE);
  bitWrite(dim, GREEN_BIT[space], colour == YELLOW);
  setOutputs(steady, dim);
}

void setBuzzer(int space, bool on) {
  if (space == 0) {
    buzzerAOn = on;
  } else if (space == 1) {
    buzzerBOn = on;
  } else {
    unsigned int steady = steadyBits;
    bitWrite(steady, BUZZER_C_BIT, on);
    setOutputs(steady, dimBits);
  }
}

// Interrupts are paused so that the interrupt never sees a half-written value.
void setOutputs(unsigned int steady, unsigned int dim) {
  noInterrupts();
  steadyBits = steady;
  dimBits = dim;
  interrupts();
}

// NOBLOCK lets the servo pulses interrupt this one, otherwise the gates would shake.
ISR(TIMER2_COMPA_vect, ISR_NOBLOCK) {
  static unsigned int tick = 0;
  static unsigned int lastSent = 0;
  static byte toneTick = 0;
  static bool toneHigh = false;
  tick++;

  // Tone: flip every 3 ticks
  toneTick++;
  if (toneTick == 3) {
    toneTick = 0;
    toneHigh = !toneHigh;
  }
  if (buzzerAOn && toneHigh) bitSet(PORTC, 0); else bitClear(PORTC, 0);   // A0
  if (buzzerBOn && toneHigh) bitSet(PORTC, 1); else bitClear(PORTC, 1);   // A1

  // LEDs: send only changes, plus a refresh about once a second in case noise upset the chips
  unsigned int outputs = steadyBits;
  if (tick % 16 < YELLOW_GREEN_PART) {
    outputs = outputs | dimBits;
  }
  if (outputs != lastSent || tick % 16384 == 0) {
    lastSent = outputs;
    sendToChips(outputs);
  }
}

// Shift 16 values out, output 15 first, then show them all at once with the latch.
void sendToChips(unsigned int outputs) {
  for (byte i = 0; i < 16; i++) {
    if (outputs & 0x8000) bitSet(PORTB, 0); else bitClear(PORTB, 0);   // data
    bitSet(PORTB, 1);                                                  // clock
    bitClear(PORTB, 1);
    outputs = outputs << 1;
  }
  bitSet(PORTB, 2);                                                    // latch
  bitClear(PORTB, 2);
}
