// Parking bench test: 3x common-cathode RGB LED (only red + green wired, blue unused)
// Pins (from the parking pin map): space 1 R/G = D8/D9, space 2 = D10/D11, space 3 = D12/D13
// Wiring check: common cathode to GND, each wired leg through its resistor
// (~330 ohm red, ~220 ohm green). Open Serial Monitor at 9600 to see which pin is lit.
//
// Phase 1: every pin alone, 1 s each (finds swapped / dead legs)
// Phase 2: per space, SAFE (green) -> CAUTION (red+green = yellow) -> DANGER (red)
// Phase 3: all three spaces at once in each colour

const uint8_t RED[3]   = {8, 10, 12};
const uint8_t GREEN[3] = {9, 11, 13};

void setSpace(uint8_t s, bool r, bool g) {
  digitalWrite(RED[s], r);
  digitalWrite(GREEN[s], g);
}

void allOff() {
  for (uint8_t s = 0; s < 3; s++) setSpace(s, LOW, LOW);
}

void setup() {
  Serial.begin(9600);
  for (uint8_t s = 0; s < 3; s++) {
    pinMode(RED[s], OUTPUT);
    pinMode(GREEN[s], OUTPUT);
  }
  allOff();
}

void loop() {
  Serial.println(F("--- phase 1: single pins ---"));
  for (uint8_t s = 0; s < 3; s++) {
    Serial.print(F("space ")); Serial.print(s + 1); Serial.print(F(" RED   D")); Serial.println(RED[s]);
    digitalWrite(RED[s], HIGH);   delay(1000); digitalWrite(RED[s], LOW);   delay(300);
    Serial.print(F("space ")); Serial.print(s + 1); Serial.print(F(" GREEN D")); Serial.println(GREEN[s]);
    digitalWrite(GREEN[s], HIGH); delay(1000); digitalWrite(GREEN[s], LOW); delay(300);
  }

  Serial.println(F("--- phase 2: SAFE / CAUTION / DANGER per space ---"));
  for (uint8_t s = 0; s < 3; s++) {
    Serial.print(F("space ")); Serial.println(s + 1);
    setSpace(s, LOW,  HIGH); delay(800);   // SAFE    green
    setSpace(s, HIGH, HIGH); delay(800);   // CAUTION yellow
    setSpace(s, HIGH, LOW);  delay(800);   // DANGER  red
    setSpace(s, LOW,  LOW);  delay(300);
  }

  Serial.println(F("--- phase 3: all spaces together ---"));
  for (uint8_t c = 0; c < 3; c++) {
    bool r = (c != 0), g = (c != 2);       // green, yellow, red
    for (uint8_t s = 0; s < 3; s++) setSpace(s, r, g);
    delay(1000);
  }
  allOff();
  delay(1000);
}
