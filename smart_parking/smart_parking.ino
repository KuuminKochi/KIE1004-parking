/*
 * Smart parking for three spaces (KIE1004), Arduino Uno.
 *
 * Each space has a distance sensor, an RGB LED and a buzzer. The spaces are checked one after the
 * other, round and round (round-robin). A 16x2 LCD shows the status, parking time and fee.
 *
 * Session rule: a session starts when a car has stood still in the space for 3 seconds, and ends
 * when no car has been seen there for 3 seconds.
 *
 * The other tabs hold the hardware details: lights_and_sound, screen, and gates (an optional extra).
 */

// ---- Settings ----------------------------------------------------------------------------------

const int SPACES = 3;
const char NAME[SPACES] = {'A', 'B', 'C'};    // left, middle, right

const int TRIG_PIN = 2;                       // one trigger wire shared by all sensors
const int ECHO_PIN[SPACES] = {3, 4, 5};
const unsigned long ECHO_TIMEOUT_US = 25000;
const int NO_ECHO = 400;                      // cm; nothing in range counts as "very far away"

const int CAUTION_CM = 9;                     // 9 cm or less: a car is in the space
const int DANGER_CM = 3;                      // less than 3 cm: too close
const int EDGE_CM = 1;                        // extra distance needed to go back to a safer zone
const int STILL_CM = 3;                       // a change of up to 3 cm still counts as standing still

const unsigned long VISIT_GAP_MS = 60;        // lets old echoes die out before the next reading
const unsigned long STILL_MS = 3000;          // standing still this long: parked
const unsigned long EMPTY_MS = 3000;          // no car seen for this long: it has left

const unsigned long MS_PER_MINUTE = 1000;     // demo: 1 real second = 1 parking minute
const long FREE_MINUTES = 15;
const long LIMIT_MINUTES = 180;               // longer than 3 hours is an overstay
const int HOURLY_RATE = 2;                    // RM for each hour started after the free period

const unsigned long BEEP_MS = 100;
const unsigned long CAUTION_BEEP_EVERY_MS = 800;
const unsigned long DANGER_BEEP_EVERY_MS = 200;
const unsigned long OVERSTAY_BLINK_MS = 1000;

const unsigned long PAGE_MS = 2000;           // the LCD shows each space for 2 seconds
const unsigned long REDRAW_MS = 1000;

enum Zone { SAFE, CAUTION, DANGER };
enum Colour { OFF, GREEN, YELLOW, RED, BLUE, PURPLE };

// ---- What we remember about each space ---------------------------------------------------------

Zone zone[SPACES];                    // starts as SAFE
int stillDistance[SPACES];            // where the car stopped
unsigned long stillSince[SPACES];     // when it stopped there
bool parked[SPACES];                  // the car is standing still

bool occupied[SPACES];                // a parking session is running
unsigned long startedAt[SPACES];      // when the session started
unsigned long lastSeen[SPACES];       // when a car was last seen
long lastMinutes[SPACES];             // length and fee of the last finished session
long lastFee[SPACES];

int currentSpace = 0;                 // the space to check next
unsigned long lastVisit = 0;

int shownSpace = 0;                   // the space on the LCD
unsigned long pageSince = 0;
unsigned long drawnAt = 0;

// ---- Main program ------------------------------------------------------------------------------

void setup() {
  pinMode(TRIG_PIN, OUTPUT);
  for (int space = 0; space < SPACES; space++) {
    pinMode(ECHO_PIN[space], INPUT);
  }
  setupLightsAndSound();
  setupScreen();
  setupGates();
}

void loop() {
  if (millis() - lastVisit >= VISIT_GAP_MS) {
    lastVisit = millis();
    checkSpace(currentSpace);
    currentSpace = (currentSpace + 1) % SPACES;   // 0, 1, 2, 0, 1, 2, ...
  }
  for (int space = 0; space < SPACES; space++) {
    showWarning(space);
  }
  updateLcd();
  updateGates();
}

void checkSpace(int space) {
  int distance = readDistance(space);

  // A car was here a moment ago, so this is probably just a missed echo. Skip this reading.
  if (distance == NO_ECHO && millis() - lastSeen[space] < EMPTY_MS) {
    return;
  }
  zone[space] = classify(distance, zone[space]);
  updateParked(space, distance);
  updateTimer(space);
}

// ---- Distance ----------------------------------------------------------------------------------

int readDistance(int space) {
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  // pulseInLong, because pulseIn reads too short while the light and sound interrupt is running.
  unsigned long echoTime = pulseInLong(ECHO_PIN[space], HIGH, ECHO_TIMEOUT_US);
  if (echoTime == 0) {
    return NO_ECHO;
  }
  return echoTime / 58;               // sound needs 58 microseconds per cm, there and back
}

// Going back to a safer zone needs 1 cm extra, so a car right on the edge does not flicker.
Zone classify(int distance, Zone lastZone) {
  int dangerLimit = DANGER_CM;
  int cautionLimit = CAUTION_CM;
  if (lastZone == DANGER) {
    dangerLimit = DANGER_CM + EDGE_CM;
  }
  if (lastZone != SAFE) {
    cautionLimit = CAUTION_CM + EDGE_CM;
  }

  if (distance < dangerLimit) {
    return DANGER;
  } else if (distance <= cautionLimit) {
    return CAUTION;
  } else {
    return SAFE;
  }
}

// ---- Parking session ---------------------------------------------------------------------------

void updateParked(int space, int distance) {
  bool moved = abs(distance - stillDistance[space]) > STILL_CM;
  if (zone[space] == SAFE || moved) {   // no car, or it is still moving: start waiting again
    stillDistance[space] = distance;
    stillSince[space] = millis();
  }
  parked[space] = (millis() - stillSince[space] >= STILL_MS);
}

void updateTimer(int space) {
  if (zone[space] != SAFE) {
    lastSeen[space] = millis();
  }

  if (!occupied[space] && parked[space]) {
    occupied[space] = true;
    startedAt[space] = stillSince[space];   // count from the moment the car stopped
    showPage(space);
  }

  if (occupied[space] && millis() - lastSeen[space] >= EMPTY_MS) {
    occupied[space] = false;
    lastMinutes[space] = minutesParked(space);
    lastFee[space] = calculateFee(lastMinutes[space]);
    showPage(space);
  }
}

// Counts up to when the car was last seen, so the 3 seconds we wait at the end are not charged.
long minutesParked(int space) {
  return (lastSeen[space] - startedAt[space]) / MS_PER_MINUTE;
}

long calculateFee(long minutes) {
  long fee = 0;
  long minutesToPay = minutes - FREE_MINUTES;
  while (minutesToPay > 0) {          // add the rate once for every hour started
    fee = fee + HOURLY_RATE;
    minutesToPay = minutesToPay - 60;
  }
  return fee;
}

bool isOverstay(long minutes) {
  return minutes > LIMIT_MINUTES;
}

// ---- Lights and buzzers ------------------------------------------------------------------------

void showWarning(int space) {
  if (parked[space] && isOverstay(minutesParked(space))) {
    blinkPurple(space);
    setBuzzer(space, false);
  } else if (parked[space]) {
    setLed(space, BLUE);
    setBuzzer(space, false);
  } else if (zone[space] == DANGER) {
    setLed(space, RED);
    beep(space, DANGER_BEEP_EVERY_MS);
  } else if (zone[space] == CAUTION) {
    setLed(space, YELLOW);
    beep(space, CAUTION_BEEP_EVERY_MS);
  } else {
    setLed(space, GREEN);
    setBuzzer(space, false);
  }
}

void beep(int space, unsigned long every) {
  bool on = millis() % every < BEEP_MS;   // on for the first 100 ms of each period
  setBuzzer(space, on);
}

void blinkPurple(int space) {
  if (millis() % OVERSTAY_BLINK_MS < OVERSTAY_BLINK_MS / 2) {
    setLed(space, PURPLE);
  } else {
    setLed(space, OFF);
  }
}

// ---- LCD ---------------------------------------------------------------------------------------

void updateLcd() {
  if (millis() - pageSince >= PAGE_MS) {
    showPage((shownSpace + 1) % SPACES);
  }
  if (millis() - drawnAt >= REDRAW_MS) {
    showOnLcd(shownSpace);
  }
}

// Also called when a car parks or leaves, so that space appears at once.
void showPage(int space) {
  shownSpace = space;
  pageSince = millis();
  repairLcd();                        // noise can scramble the LCD, so never trust it for long
  showOnLcd(space);
}

void showOnLcd(int space) {
  drawnAt = millis();
  String name = String(NAME[space]) + ": ";
  long minutes = minutesParked(space);

  if (occupied[space]) {
    if (isOverstay(minutes)) {
      printLine(0, name + "OVERSTAY");
    } else {
      printLine(0, name + "OCCUPIED");
    }
    printLine(1, "Time: " + String(minutes) + " min");
  } else {
    printLine(0, name + "AVAILABLE");
    if (lastMinutes[space] > 0) {     // what the last car had to pay
      printLine(1, String(lastMinutes[space]) + " min = RM" + String(lastFee[space]));
    } else {
      printLine(1, "");
    }
  }
}
