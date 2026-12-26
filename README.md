# Beating Heart

A 3D-printed heart that lights up in time with your own pulse. Put a finger on the sensor in the base, and the heart starts beating with you.

![Beating Heart glowing red](images/heart.jpg)

## What it does

- Reads your pulse with an optical finger sensor
- Lights the heart from the inside with three LED rings, in time with your heartbeat
- Shows heart rate (BPM), heart rate variability (HRV, as RMSSD) and the live pulse curve on a small display
- Runs from USB-C

> **This is a decoration, not a medical device.** BPM and HRV are rough values. Do not use them for any health decision.

## Parts

| Part | Qty | Notes | Approx. price |
|---|---|---|---|
| Seeed Studio XIAO nRF52840 (BLE or BLE Sense) | 1 | [Amazon](https://www.amazon.de/dp/B09T94SZ8K). The plain BLE version is enough, the microphone and motion sensor are not used | 19 € (BLE), 28 € (Sense) |
| GY-MAX30102 pulse sensor | 1 | [Amazon](https://www.amazon.de/dp/B0DQZFG83P) | 3 to 5 € in German online shops |
| 1.3" OLED, 128×64, SH1106, I2C | 1 | [Amazon](https://www.amazon.de/dp/B0HHRDWYJX), sold as a 2-pack | 9 € per 2-pack |
| WS2812B LED ring, 8 LEDs, 5 V | 3 | [AliExpress](https://de.aliexpress.com/item/1005005413985458.html), sold as a 10-pack | 23 € per 10-pack |
| USB-C cable and 5 V power supply | 1 | 1 A or more recommended | |
| Wire, solder, screws | | 2 screws for 3.6 mm holes (max. 15 mm long), 1 screw for a 4 mm hole. | |

Prices checked in December 2026, without shipping. Buying everything new costs about 55 €, mostly because rings and displays come in multi-packs.

## Wiring

![Wiring diagram](images/wiring.png)

| Module | Module pin | XIAO pin |
|---|---|---|
| MAX30102 | VIN | 3V3 |
| | GND | GND |
| | SDA | D4 |
| | SCL | D5 |
| OLED (SH1106) | VCC | 3V3 |
| | GND | GND |
| | SDA | D0 |
| | SCL | D1 |
| LED ring 1 (bottom) | 5V | 5V |
| | GND | GND |
| | DIN | D6 |
| LED ring 2 (middle) | DIN | DOUT of ring 1 |
| LED ring 3 (top) | DIN | DOUT of ring 2 |

All three rings need 5V and GND. The sensor and the display use two separate I2C buses, so do not connect them to the same pins. If SDA and SCL of the display are swapped, the firmware detects it and still works.

## Printing

Printed on a Bambu Lab P1P with a 0.4 mm nozzle and the default settings of Bambu Studio (**0.20 mm Standard**: 2 walls, 15 % infill).

| Part | Color |
|---|---|
| Heart | White |
| Light rod | White |
| Long sleeve, 43 mm | White |
| Short sleeve, 10 mm | White |
| Base | Black |
| Bottom plate | Black |
| Long bar for the display | Black |
| Short bar for the sensor (2×) | Black |

The heart needs supports. Pay attention to the overhanging vessel at the top, it is the hardest part of the print.

## Assembly

Follow the picture guide: [Building instructions (PDF)](Beating-Heart-Building-Instructions-EN.pdf), also available [in German](Beating-Heart-Bauanleitung-DE.pdf).

Upload the firmware and test everything **before** you close the base.

## Firmware

The code is an Arduino sketch in the folder `BeatingHeart_Plotter`.

1. In the Arduino IDE, add the Seeed board URL under *Additional boards manager URLs*:
   `https://files.seeedstudio.com/arduino/package_seeeduino_boards_index.json`
2. Install **Seeed nRF52 mbed-enabled Boards**. The other Seeed package without "mbed" does not fit, because the display code uses the mbed version of `TwoWire`.
3. Install these libraries:
   - SparkFun MAX3010x Pulse and Proximity Sensor Library
   - Adafruit NeoPixel
   - Adafruit SH110X (accept its dependencies, Adafruit GFX and BusIO)
4. Open `BeatingHeart_Plotter.ino`, select your XIAO nRF52840 board and upload.

### How to use it

1. Without a finger, the heart glows softly and the display asks for a finger ("Finger auflegen").
2. Rest a finger on the sensor. After a few beats the display shows `LIVE` and your BPM, and the heart follows your pulse.
3. HRV appears after at least 20 usable heartbeat intervals, so keep still for about half a minute.
4. If the signal drops out briefly, the display shows `HOLD` with the last value.

### Serial commands

Open the Serial Plotter at 115200 baud to see the pulse curve, the detected peaks, BPM and HRV.

| Send | Effect |
|---|---|
| `0` | LEDs off, useful to check whether they disturb the measurement |
| `1` | LEDs on |
| `d` | Display status and detected pins |

## Troubleshooting

- **No pulse detected:** Rest your finger lightly on the sensor and keep still. Pressing hard squeezes the blood out of the fingertip.
- **Heart glows, but the display stays dark:** The firmware is probably waiting for the pulse sensor. Open the Serial Monitor. If it reports `MAX30102 fehlt`, check power, SDA (D4) and SCL (D5).
- **Sensor still not found:** Some GY-MAX30102 boards pull I2C up to 1.8 V only, which is too low for many 3.3 V controllers. Check the pull-up voltage on your board.
- **LEDs flicker:** Check the shared ground and keep the data wire short. The data signal is 3.3 V while the LEDs run on 5 V, which is slightly out of spec.

## Credits

Heart model, base and firmware: my own design.
