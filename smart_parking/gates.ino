/*
 * Two servo gates with push buttons: an extra, not needed for the parking system.
 * A press opens or closes its gate, and an open gate closes by itself after 5 seconds.
 */
#include <Servo.h>

const int GATES = 2;
const int SERVO_PIN[GATES] = {7, 12};
const int BUTTON_PIN[GATES] = {A3, A2};         // button to GND, so pressed = LOW

// Servo pulse widths in microseconds, tuned by eye. The first servo is mounted the other way round.
const int CLOSED_US[GATES] = {2250, 832};
const int OPEN_US[GATES] = {1152, 1792};

const unsigned long AUTO_CLOSE_MS = 5000;
const unsigned long BUTTON_HOLD_MS = 120;       // a shorter press is treated as noise
const unsigned long BUTTON_LOCK_MS = 1200;      // servo current disturbs the buttons after a move

Servo servo[GATES];
bool isOpen[GATES];
unsigned long movedAt[GATES];
unsigned long lastMove = 0;                     // last move of either gate

bool lastReading[GATES];                        // true = button down
bool pressed[GATES];                            // the same, but only after BUTTON_HOLD_MS
unsigned long changedAt[GATES];

void setupGates() {
  for (int gate = 0; gate < GATES; gate++) {
    pinMode(BUTTON_PIN[gate], INPUT_PULLUP);
    moveGate(gate, false);                      // set the position first, so it starts closed
    servo[gate].attach(SERVO_PIN[gate]);
  }
}

void updateGates() {
  for (int gate = 0; gate < GATES; gate++) {
    if (buttonClicked(gate) && millis() - lastMove >= BUTTON_LOCK_MS) {
      moveGate(gate, !isOpen[gate]);
    }
    if (isOpen[gate] && millis() - movedAt[gate] >= AUTO_CLOSE_MS) {
      moveGate(gate, false);
    }
  }
}

void moveGate(int gate, bool open) {
  isOpen[gate] = open;
  movedAt[gate] = millis();
  lastMove = millis();
  if (open) {
    servo[gate].writeMicroseconds(OPEN_US[gate]);
  } else {
    servo[gate].writeMicroseconds(CLOSED_US[gate]);
  }
}

// True once per press, after the button has been down for BUTTON_HOLD_MS.
bool buttonClicked(int gate) {
  bool down = (digitalRead(BUTTON_PIN[gate]) == LOW);
  if (down != lastReading[gate]) {
    lastReading[gate] = down;
    changedAt[gate] = millis();
  }
  if (down != pressed[gate] && millis() - changedAt[gate] >= BUTTON_HOLD_MS) {
    pressed[gate] = down;
    return down;
  }
  return false;
}
