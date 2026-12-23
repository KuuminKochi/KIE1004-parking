# Smart parking bench model (KIE1004)

Arduino Uno model of a three-space car park. Each space has a distance sensor, an RGB LED and a buzzer. An LCD shows status, parking time and fee. Two servo gates with buttons are an extra.

**Code to read and explain: [`smart_parking/smart_parking.ino`](smart_parking/smart_parking.ino)**. `bench_tests/` holds earlier wiring tests.

## Behaviour

| Space | LED | Buzzer |
|---|---|---|
| SAFE: more than 9 cm, no car | green | silent |
| CAUTION: 3 to 9 cm | yellow | 100 ms beep every 800 ms |
| DANGER: less than 3 cm | red | 100 ms beep every 200 ms |
| parked: standing still for 3 s | blue | silent |
| parked longer than the limit | blinking purple | silent |

**Session rule:** a session starts when a car has stood still in the space for 3 seconds, and ends when no car has been seen there for 3 seconds. The time runs from when the car stopped to when it was last seen, so neither 3-second wait is charged.

The LCD shows each space for 2 seconds, and jumps to a space when its car parks or leaves:

```
A: AVAILABLE      A: OCCUPIED       A: OVERSTAY       A: AVAILABLE
                  Time: 75 min      Time: 190 min     190 min = RM6
never used        parked            over 3 hours      after the car left
```

## Assumptions

- 1 real second = 1 parking minute, for the demo (`MS_PER_MINUTE`; 60000 gives real time).
- The first 15 minutes are free, then RM2 for every hour started: 15 min = RM0, 16 to 75 min = RM2, 76 min = RM4.
- More than 180 minutes is an overstay. It gives a warning, not an extra charge.
- "Still" means the distance changed by no more than 3 cm.
- A parked car stands within 9 cm of its sensor, and an empty space reads 11 cm or more. No echo for 3 seconds counts as empty, so an unplugged sensor also looks empty.
- If a car leaves and another arrives within 3 seconds, they count as one session.

## Main file, top to bottom

1. **Settings:** every pin, distance, time and price has a name.
2. **What we remember:** one array per fact, with one entry per space. Spaces never share an entry, so they cannot affect each other.
3. **`loop()`** checks one space every 60 ms: A, B, C, A, ... (round-robin). It also refreshes the warnings, LCD and gates. The only `delay()` calls are three of 5 ms in `repairLcd()`.
4. **`checkSpace()`** reads the distance, skips a missed echo, then updates the zone, the parked state and the timer.
5. **`readDistance()`** times the echo and converts it to cm. **`classify()`** turns cm into SAFE, CAUTION or DANGER.
6. **`updateParked()`** decides whether the car is standing still. **`updateTimer()`** starts and ends the session.
7. **`minutesParked()`**, **`calculateFee()`** and **`isOverstay()`** do the sums.
8. **`showWarning()`** picks the LED colour and the beep. **`updateLcd()`** and **`showOnLcd()`** fill the screen.

Times are compared as `millis() - start >= duration`, which stays correct when `millis()` wraps to zero after 49 days.

## Helper tabs

- `lights_and_sound.ino`: `setLed()` and `setBuzzer()`; drives the 74HC595 chips, mixes yellow and makes the buzzer tone in a Timer2 interrupt.
- `screen.ino`: `printLine()`; finds the LCD and rewrites a row only when its text changes. `repairLcd()` sets the LCD up again on every page, so garbage from electrical noise lasts 2 seconds at most.
- `gates.ino`: `setupGates()` and `updateGates()`; a button toggles its gate, which closes by itself after 5 s.

## Pins

| Pin | Use |
|---|---|
| D2 | TRIG, shared by all sensors |
| D3, D4, D5 | ECHO of A (left), B (middle), C (right) |
| D6 | not connected (spare) |
| D8, D9, D10, D11 | two chained 74HC595: SER, SRCLK, RCLK, SRCLR (OE to GND) |
| A0, A1 | passive buzzers of A and B; C has an active buzzer on 74HC595 output 9. Buzzer middle pins go to 5 V |
| D7, D12 | gate servos (Timer1, through the Servo library) |
| A3, A2 | gate buttons to GND: A3 for the D7 gate, A2 for the D12 gate |
| A4, A5 | LCD SDA, SCL |

## Build

Needs the `LiquidCrystal_I2C` and `Servo` libraries.

```
arduino-cli compile -b arduino:avr:uno smart_parking
arduino-cli upload  -b arduino:avr:uno -p /dev/ttyACM0 smart_parking
```

10364 bytes of flash (32%) and 540 bytes of RAM (26%).
