# Arduino-16-segment-clock

A 16-digit 7-segment LED clock built on an **Arduino Pro Mini (ATmega328P @ 16 MHz, 5V)** without shift registers—using direct-port hardware multiplexing, a **DS3231 RTC** with daily temperature tracking, and an **IR proximity sensor** for touchless gesture-triggered info cards.

---

## Hardware Schematic

![Hardware Schematic](schematic.svg)

---

## Key Features

- **Direct-Port 252 Hz Multiplexing (No Shift Registers):**
  - Driven by `Timer2` CTC interrupt at **~4.032 kHz** (`OCR2A = 61`, prescaler 64) for a **~252 Hz** full-frame refresh across all 16 digits.
  - Anti-ghosting blanking clears segment ports before switching the 4-bit digit address (`~1.5 µs` ISR execution).
- **DS3231 RTC & Temperature Monitoring:**
  - Polls time over **400 kHz I2C** every 250 ms and internal temperature every 10 s.
  - Tracks daily **High / Low** temperatures and automatically resets at midnight.
  - Displays `RtC AbSEnt` if the DS3231 is disconnected and auto-recovers when reconnected.
- **Touchless IR Proximity Gesture Control:**
  - Bare-metal 4-sample averaged ADC reads on **A7 (`ADC7`)** with Schmitt-trigger hysteresis (`300` / `450`) and `70 ms` debouncing.
  - Waving a hand launches a **5-card VFD-style ease-in / ease-out marquee carousel**:
    1. **Day of Week** (e.g., `SUNdAY`)
    2. **Full Date** (e.g., `07 dEC 2026`)
    3. **Current Temperature** (e.g., `tEMP 25.5*C`)
    4. **Daily High / Low Temperature** (e.g., `HI 28.2  Lo 21.0`)
    5. **Custom Family Banner** (`Mohanty Family`)
  - Waving again during a card extends the reading hold from **8 s** to **10 s**.
- **90s Mecha / Hi-Fi VFD Boot Animation:**
  - 3-phase power-on sweep (~3.5 s) before entering the live clock view (` HH-MM-SS  AMM  ` / ` PMM  `).
- **Memory & Power Optimized:**
  - Lookup tables, weekday/month names, and custom masks are stored in **Flash (`PROGMEM`)**.
  - Unused peripherals (`SPI`, `Timer1`) are powered down via `PRR`.
  - Lightweight custom integer formatters avoid `snprintf` Flash/SRAM overhead.

---

## Pinout & Hardware Mapping

| Arduino Pin | AVR Port / Pin | Function |
| :--- | :--- | :--- |
| `D2` – `D7` | `PD2` – `PD7` | 7-Segment lines **A, B, C, D, E, F** (via 220 Ω–330 Ω resistors) |
| `D8` | `PB0` | 7-Segment line **G** |
| `D9` | `PB1` | Decimal Point (**DP**) |
| `D10` – `D13` | `PB2` – `PB5` | 4-bit Digit Address (`A0..A3`) → 4-to-16 Decoder → 3× **ULN2003** (`DIG0..DIG15`) |
| `A4` / `A5` | `PC4` / `PC5` | I2C **SDA** / **SCL** → DS3231 RTC (`0x68`) |
| `A7` | `ADC7` | Active-LOW IR Proximity Sensor analog output |
| `D0` / `D1` | `PD0` / `PD1` | Optional UART Serial (`9600 baud`) for time setting & debug |

---

## Setting the Time via Serial

Connect a USB-TTL adapter (`9600 baud`) and send a `T` command in the format:

```text
T YY MM DD HH MM SS W
```

- `YY`: Year (`00`–`99`)
- `MM`: Month (`01`–`12`)
- `DD`: Date (`01`–`31`)
- `HH`: Hour in 24-hour format (`00`–`23`)
- `MM`: Minute (`00`–`59`)
- `SS`: Second (`00`–`59`)
- `W`: Day of Week (`1` = Sunday .. `7` = Saturday)

**Example:** `T 26 12 07 11 55 00 2`

---

## Files

- [CLOCKFINALV2.ino](CLOCKFINALV2.ino) — Main Arduino firmware with full inline documentation.
- [schematic.svg](schematic.svg) — Vector hardware wiring diagram.
- [LICENSE](LICENSE) — Project license.
