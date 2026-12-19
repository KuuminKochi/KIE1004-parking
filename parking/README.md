# Smart parking bench model (KIE1004)

Arduino Uno model of a three-space car park: distance sensors, RGB status LEDs, buzzers, two servo gates with buttons, and an LCD occupancy count.

**Final sketch: [`sensor_test_shared4/`](sensor_test_shared4/sensor_test_shared4.ino)**. The other folders are earlier bench tests kept for reference.

## Behaviour

| Reading (per space) | LED | Buzzer |
|---|---|---|
| > 9 cm | green | silent |
| 3 to 9 cm | yellow | 100 ms beep every 800 ms |
| < 3 cm | red | 100 ms beep every 200 ms |
| occupied, steady within 2 cm for 3 s ("parked") | blue | silent |

- Bands use 1 cm hysteresis; a space turns off after 5 missed echoes.
- A parked space is released when the distance moves more than 4 cm, the space goes green, or the echo is lost.
- LCD: `Occupied:` and a count such as `2/3  A C` (A, B, C = left, middle, right).
- Gate buttons toggle their gate. An open gate closes by itself after 5 s.
- Serial (9600 baud): a CSV line `A,B,C,D` in cm every ~60 ms, plus gate open/close events.

## Hardware and pins

| Pin | Use |
|---|---|
| D2 | TRIG, shared by all four HC-SR04 |
| D3 to D6 | ECHO of sensor A, B, C, D (A = left, B = middle, C = right; D has no LED) |
| D8, D9, D10, D11 | two daisy-chained 74HC595: SER, SRCLK, RCLK, SRCLR (OE to GND) |
| D7, D12 | servo signal, gate 0 and gate 1 |
| A0, A1 | passive buzzers (left, middle); the right buzzer is active, on 595 bit 9 |
| A2, A3 | gate buttons to GND (internal pull-up): A2 opens D12, A3 opens D7 |
| A4, A5 | LCD I2C (SDA, SCL) |

All four echoes are timed in parallel from one shared TRIG pulse. The 595 chain drives the three RGB LEDs and the right buzzer.

## How it works

Timer1 fires a ~15.6 kHz interrupt that keeps running while the blocking ultrasonic read is in progress. It does three jobs:

1. **Yellow:** a dimmed green word is multiplexed with the full-brightness word (green on for 5 of 16 phases), so red + dim green looks yellow.
2. **Tone:** a 2.6 kHz square wave on A0/A1 for the passive buzzers.
3. **Servos:** 20 ms frames of 312 ticks of 64 us; rising edges on tick boundaries (gate 1 staggered by 160 ticks), falling edges from Timer1 compare B for 4 us resolution. The Servo library is not used because it takes Timer1.

Pulse widths (closed D7 2250 us, D12 832 us; open D7 1152 us, D12 1792 us) were tuned by eye and calculated, not measured with a scope. D7's servo is mounted mirrored.

## Build

Needs the `LiquidCrystal_I2C` library.

```
arduino-cli compile -b arduino:avr:uno parking/sensor_test_shared4
arduino-cli upload  -b arduino:avr:uno -p /dev/ttyACM0 parking/sensor_test_shared4
```

Compiles to 12008 bytes of flash (37%) and 698 bytes of RAM (34%).

## Other folders

- `sensor_test/`: 3x HC-SR04 read round-robin, each with its own TRIG/ECHO, plus the LCD.
- `sensor_test_shared/`: 3x HC-SR04 on one shared TRIG, echoes read in parallel.
- `rgb_test/`: wiring check for the first, directly wired RGB LEDs (before the 74HC595s).

## Ready-to-flash firmware

`release/parking_final.hex` is the compiled final sketch for an Arduino Uno (built from `sensor_test_shared4`):

```
avrdude -p atmega328p -c arduino -P /dev/ttyACM0 -b 115200 -U flash:w:parking/release/parking_final.hex:i
```
