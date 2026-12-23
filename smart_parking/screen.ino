/*
 * 16x2 I2C LCD. The main file only uses printLine().
 */
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

LiquidCrystal_I2C *lcd;   // created in setupScreen(), once we know the address
String shownText[2];      // what is on each row now

void setupScreen() {
  Wire.begin();
  lcd = new LiquidCrystal_I2C(findAddress(), 16, 2);
  lcd->init();
  lcd->backlight();
}

// LCD boards come with different addresses, so use the first one that answers.
byte findAddress() {
  for (byte address = 0x20; address < 0x40; address++) {
    Wire.beginTransmission(address);
    if (Wire.endTransmission() == 0) {
      return address;
    }
  }
  return 0x27;            // the most common one
}

// Writes over the old text instead of clearing the screen, which would flicker.
void printLine(int row, String text) {
  while (text.length() < 16) {
    text += ' ';
  }
  if (text != shownText[row]) {
    shownText[row] = text;
    lcd->setCursor(0, row);
    lcd->print(text);
  }
}
