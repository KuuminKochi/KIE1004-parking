/*
 * 16x2 I2C LCD. The main file only uses printLine() and repairLcd().
 *
 * Each character is sent as two halves. If electrical noise adds or drops one half, every character
 * after it is garbage. So repairLcd() sets the LCD up again each time a new page is shown.
 */
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

const unsigned long I2C_TIMEOUT_US = 2000;   // give up on a stuck wire instead of freezing

LiquidCrystal_I2C *lcd;   // created in setupScreen(), once we know the address
byte lcdAddress;
String shownText[2];      // what is on each row now

void setupScreen() {
  Wire.begin();
  Wire.setWireTimeout(I2C_TIMEOUT_US, true);
  lcdAddress = findAddress();
  lcd = new LiquidCrystal_I2C(lcdAddress, 16, 2);
  lcd->init();
  lcd->backlight();
}

// LCD boards come with different addresses, so use the first one that answers.
byte findAddress() {
  for (byte address = 0x20; address < 0x40; address++) {
    if (answers(address)) {
      return address;
    }
  }
  return 0x27;            // the most common one
}

bool answers(byte address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

// The start-up steps from the LCD's datasheet. They work whatever state it is in, even after it lost
// power. lcd->init() does the same, but it stops the program for a second and blanks the screen.
void repairLcd() {
  if (!answers(lcdAddress)) {
    return;
  }
  for (int i = 0; i < 3; i++) {
    sendHalf(0x3);        // three times: whole-byte mode, which clears up any leftover half
    delay(5);
  }
  sendHalf(0x2);          // back to sending in halves
  sendHalf(0x2);          // 0x28: two rows
  sendHalf(0x8);
  lcd->display();
  lcd->leftToRight();
  lcd->home();
  shownText[0] = "";      // forget what was shown, so both rows are written again
  shownText[1] = "";
}

// Sends half a command: put it on the wires with "enable" on, then switch "enable" off.
void sendHalf(byte half) {
  const byte BACKLIGHT = 0x08;
  const byte ENABLE = 0x04;
  byte enableOff = (half << 4) | BACKLIGHT;
  byte enableOn = enableOff | ENABLE;
  byte steps[3] = {enableOff, enableOn, enableOff};
  for (int i = 0; i < 3; i++) {
    Wire.beginTransmission(lcdAddress);
    Wire.write(steps[i]);
    Wire.endTransmission();
  }
  delayMicroseconds(50);
}

// Writes over the old text instead of clearing the screen, which would flicker.
void printLine(int row, String text) {
  while (text.length() < 16) {
    text += ' ';
  }
  if (text != shownText[row] && answers(lcdAddress)) {
    shownText[row] = text;
    lcd->setCursor(0, row);
    lcd->print(text);
  }
}
