/**
 * @file    CLOCKFINALV2.ino
 * @brief   16-Digit 7-Segment LED Clock with DS3231 RTC, Temperature Tracking,
 *          IR Proximity Gesture Control, and Luxury VFD-Style Marquee Cards.
 *
 * @hardware
 *   - MCU     : Arduino Pro Mini (ATmega328P @ 16 MHz, 5V)
 *   - RTC     : DS3231 over I2C (SDA = A4, SCL = A5, Address = 0x68)
 *   - Display : 16-digit 7-segment + DP multiplexed array:
 *                 * Segments A..F -> PORTD bits 2..7 (Arduino pins D2..D7)
 *                 * Segment G     -> PORTB bit 0    (Arduino pin D8)
 *                 * Decimal Point -> PORTB bit 1    (Arduino pin D9)
 *                 * Digit Addr 0..15 -> PORTB bits 2..5 (Arduino pins D10..D13 -> 4-to-16 decoder)
 *   - Sensor  : Active-LOW IR Proximity Sensor on A7 (ADC7, analog-only pin)
 *   - Serial  : Optional 9600 baud UART (D0/D1) for setting RTC time without reflashing
 */

#include <Wire.h>          // I2C (TWI) library for communicating with the DS3231 RTC
#include <avr/pgmspace.h>  // AVR Flash memory (PROGMEM) macros to save precious SRAM

// ============================================================================
// Hardware & Sensor Configuration Constants
// ============================================================================

#define CLOCK_ADDRESS    0x68   // 7-bit I2C slave address of the DS3231 RTC module

// Proximity sensor connected to Arduino Pro Mini A7 (ADC7, analog-only input).
// Sensor is Active-LOW: ADC reads ~5-20 when blocked by a hand, ~700+ when clear.
#define PROX_ADC_CH      7      // Hardware ADC multiplexer channel 7 (A7)
#define PROX_THRESH_LOW  300    // Falling threshold: trigger "detected" below this ADC value
#define PROX_THRESH_HIGH 450    // Rising threshold: release to "clear" above this (hysteresis)
#define PROX_DEBOUNCE_MS 70UL   // Minimum stable duration (ms) to accept a proximity state change
#define PROX_DEBUG       false  // Set to true to stream live A7 ADC readings over Serial
#define PROX_PRINT_MS    200UL  // Serial debug print interval (ms) when PROX_DEBUG is enabled

// ============================================================================
// UI & Marquee Timing Constants (Senior-Friendly Readability)
// ============================================================================

#define SCROLL_BASE_MS   75UL     // Base step interval (ms) during mid-screen card scrolling
#define HOLD_NORMAL_MS   8000UL   // Default card display hold time (8 seconds)
#define HOLD_EXTEND_MS   10000UL  // Extended hold time (10 seconds) when re-triggered mid-card

// ============================================================================
// Flash (PROGMEM) Lookup Tables & Custom Bitmasks
// ============================================================================

// Seven-segment representations of weekday names stored in Flash memory (PROGMEM).
// Mixed case is chosen intentionally so each letter is maximally legible on 7-segment digits.
const char DAY_0[] PROGMEM = "SUNdAY";     // Sunday (DOW = 1)
const char DAY_1[] PROGMEM = "MOndAY";     // Monday (DOW = 2)
const char DAY_2[] PROGMEM = "tUESdAY";    // Tuesday (DOW = 3)
const char DAY_3[] PROGMEM = "WEdnESdAY";  // Wednesday (DOW = 4)
const char DAY_4[] PROGMEM = "tHURSdAY";   // Thursday (DOW = 5)
const char DAY_5[] PROGMEM = "FRIdAY";     // Friday (DOW = 6)
const char DAY_6[] PROGMEM = "SAtURdAY";   // Saturday (DOW = 7)

// Array of pointers to weekday strings in Flash
const char* const DAYS[7] PROGMEM = {
  DAY_0, DAY_1, DAY_2, DAY_3, DAY_4, DAY_5, DAY_6
};

// Three-letter month abbreviations stored in Flash memory (PROGMEM)
const char MON_0[]  PROGMEM = "JAn";  // January
const char MON_1[]  PROGMEM = "FEb";  // February
const char MON_2[]  PROGMEM = "MAR";  // March
const char MON_3[]  PROGMEM = "APR";  // April
const char MON_4[]  PROGMEM = "MAY";  // May
const char MON_5[]  PROGMEM = "JUn";  // June
const char MON_6[]  PROGMEM = "JUL";  // July
const char MON_7[]  PROGMEM = "AUG";  // August
const char MON_8[]  PROGMEM = "SEP";  // September
const char MON_9[]  PROGMEM = "OCt";  // October
const char MON_10[] PROGMEM = "nOV";  // November
const char MON_11[] PROGMEM = "dEC";  // December

// Array of pointers to month strings in Flash
const char* const MONTHS[12] PROGMEM = {
  MON_0, MON_1, MON_2, MON_3, MON_4, MON_5,
  MON_6, MON_7, MON_8, MON_9, MON_10, MON_11
};

// DS3231 reports fractional temperature in 0.25 C steps (2-bit value 0..3).
// Maps quarter-degrees (0.00, 0.25, 0.50, 0.75) to single tenths digit (0, 2, 5, 7).
const uint8_t quarterToTenth[4] PROGMEM = {0, 2, 5, 7};

// Segment bit layout per byte: Bit 7 = DP, Bit 6 = G, Bits 5..0 = F..A.
// Pre-masked 16-digit "Mohanty Family" greeting stored directly in Flash (PROGMEM).
const uint8_t MOHANTY_FAMILY_MASK[] PROGMEM = {
  0x37, // 'M' left half  (segments a+b+c+e+f)
  0x37, // 'M' right half (segments a+b+c+e+f)
  0x5C, // 'o'            (segments c+d+e+g)
  0x74, // 'h'            (segments c+e+f+g)
  0x77, // 'a'            (segments a+b+c+e+f+g)
  0x54, // 'n'            (segments c+e+g)
  0x78, // 't'            (segments d+e+f+g)
  0x6E, // 'y'            (segments b+c+d+f+g)
  0x00, // [space]        (all segments off)
  0x71, // 'F'            (segments a+e+f+g)
  0x77, // 'a'            (segments a+b+c+e+f+g)
  0x37, // 'm' left half  (segments a+b+c+e+f)
  0x37, // 'm' right half (segments a+b+c+e+f)
  0x06, // 'i'            (segments b+c)
  0x38, // 'l'            (segments d+e+f)
  0x6E  // 'y'            (segments b+c+d+f+g)
};

// Number of digits in the custom family mask (16)
const uint8_t MOHANTY_FAMILY_LEN = sizeof(MOHANTY_FAMILY_MASK) / sizeof(MOHANTY_FAMILY_MASK[0]);

// ============================================================================
// Global State Variables
// ============================================================================

// Live 16-digit framebuffer read by Timer2 ISR and written by main-loop renderers.
// Index 0 = rightmost digit, Index 15 = leftmost digit.
volatile uint8_t displayBuf[16];

// Current RTC date/time fields decoded from BCD
uint8_t sec, min_, hr24, dow, date_, month_, year_;

// Current temperature integer part (C) and tenths digit (0..9)
int8_t  tempInt = 0;
uint8_t tempDec = 0;

// Daily min/max temperature tracking stored in tenths of a degree (temp * 10)
int16_t minTempX10 = 999, maxTempX10 = -999;
uint8_t lastResetDate = 0;  // Tracks calendar date to reset min/max at midnight
bool    rtcPresent = false; // Flag indicating whether DS3231 responded on I2C

// Finite State Machine (FSM) states for the proximity-triggered info cards
enum UiState : uint8_t {
  UI_IDLE = 0,    // Normal clock display
  UI_SCROLL_IN,   // Card gliding onto the display from right to left
  UI_HOLD,        // Card paused in the center for reading
  UI_SCROLL_OUT   // Card gliding off the display to the right
};

UiState  uiState = UI_IDLE;             // Current UI FSM state
uint8_t  cardBuf[16];                   // Staging buffer for the active info card
uint8_t  cardIndex = 0;                 // Active card index (0..4)
uint8_t  scrollStep = 0;                // Current horizontal scroll offset (0..16)
uint32_t lastScrollStep = 0;            // Timestamp (ms) of the last scroll animation frame
uint32_t holdStart = 0;                 // Timestamp (ms) when UI_HOLD began
uint32_t holdDuration = HOLD_NORMAL_MS; // Active hold duration (8s normal, 10s extended)

// Proximity sensor debouncing & edge-detection state
bool     proxRawLast = false;   // Last raw thresholded sensor state
bool     proxStable = false;    // Debounced sensor state
bool     proxPrevStable = false;// Previous loop's debounced state (for rising-edge detection)
uint32_t proxLastChange = 0;    // Timestamp (ms) when raw proximity state last changed

// Non-blocking periodic polling timestamps
uint32_t lastTimeRead = 0;      // Last RTC time poll timestamp (ms)
uint32_t lastTempRead = 0;      // Last DS3231 temperature poll timestamp (ms)

// ============================================================================
// Character & Segment Mapping
// ============================================================================

/**
 * @brief  Converts an ASCII character into its 7-segment bitmask.
 * @param  c  Input ASCII character (0-9, A-Z, selected lowercase, '-', '*', space).
 * @return 7-segment byte: bit 7 = DP, bit 6 = G, bits 5..0 = F..A.
 */
uint8_t charToSeg(char c) {
  switch (c) {
    case '0': return 0x3F;  // a+b+c+d+e+f
    case '1': return 0x06;  // b+c
    case '2': return 0x5B;  // a+b+d+e+g
    case '3': return 0x4F;  // a+b+c+d+g
    case '4': return 0x66;  // b+c+f+g
    case '5': return 0x6D;  // a+c+d+f+g
    case '6': return 0x7D;  // a+c+d+e+f+g
    case '7': return 0x07;  // a+b+c
    case '8': return 0x7F;  // a+b+c+d+e+f+g
    case '9': return 0x6F;  // a+b+c+d+f+g
    case 'A': return 0x77;  // a+b+c+e+f+g
    case 'b': case 'B': return 0x7C; // Lowercase 'b': c+d+e+f+g
    case 'C': return 0x39;  // a+d+e+f
    case 'd': case 'D': return 0x5E; // Lowercase 'd': b+c+d+e+g
    case 'E': return 0x79;  // a+d+e+f+g
    case 'F': return 0x71;  // a+e+f+g
    case 'G': return 0x3D;  // a+c+d+e+f
    case 'H': return 0x76;  // b+c+e+f+g
    case 'I': return 0x06;  // b+c
    case 'J': return 0x1E;  // b+c+d+e
    case 'L': return 0x38;  // d+e+f
    case 'M': return 0x37;  // Half-M glyph (a+b+c+e+f); paired across 2 digits for full M
    case 'n': case 'N': return 0x54; // Lowercase 'n': c+e+g
    case 'O': return 0x3F;  // a+b+c+d+e+f
    case 'o': return 0x5C;  // Lowercase 'o': c+d+e+g
    case 'P': return 0x73;  // a+b+e+f+g
    case 'R': return 0x50;  // Lowercase 'r': e+g
    case 'S': return 0x6D;  // a+c+d+f+g
    case 't': case 'T': return 0x78; // Lowercase 't': d+e+f+g
    case 'U': return 0x3E;  // b+c+d+e+f
    case 'V': return 0x3E;  // Approximated as U (b+c+d+e+f)
    case 'W': return 0x2A;  // Stylized W (b+d+f)
    case 'Y': return 0x6E;  // b+c+d+f+g
    case '-': return 0x40;  // Center bar (g)
    case '*': return 0x63;  // Degree symbol (upper box: a+b+f+g)
    default:  return 0x00;  // Blank / Space
  }
}

// ============================================================================
// Arduino Setup & Main Loop
// ============================================================================

/**
 * @brief  Initializes GPIO ports, Serial, I2C, bare-metal ADC, power savings,
 *         Timer2 display multiplexing, and plays the startup VFD animation.
 */
void setup() {
  // Clear display buffer immediately to prevent random segment flicker on power-up
  memset((void*)displayBuf, 0, sizeof(displayBuf));

  // Configure PD2..PD7 (D2..D7) as outputs for segments A..F; preserve PD0/PD1 (UART RX/TX)
  DDRD |= 0xFC;
  // Configure PB0..PB5 (D8..D13) as outputs for segment G, DP, and 4-bit digit address
  DDRB |= 0x3F;
  // Drive all segment and address pins LOW initially
  PORTD &= 0x03;
  PORTB &= 0xC0;

  Serial.begin(9600);      // Enable 9600 baud UART for optional time-setting & debug
  Wire.begin();            // Join I2C bus as master
  Wire.setClock(400000);   // Run I2C at 400 kHz Fast Mode for minimal bus blocking

  // Bare-metal ADC configuration for A7 (ADC7):
  // REFS0 = 1 selects AVcc (5V) as reference; MUX bits select PROX_ADC_CH (7)
  ADMUX  = (1 << REFS0) | PROX_ADC_CH;
  // Enable ADC (ADEN) with prescaler 128 (16 MHz / 128 = 125 kHz ADC clock)
  ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);
  ADCSRA |= (1 << ADSC);            // Start an initial dummy conversion
  while (ADCSRA & (1 << ADSC));     // Wait for ADC settling conversion to complete and discard

  // Power Reduction Register: disable unused SPI and Timer1 clocks; keep ADC & Timer2 active
  PRR |= (1 << PRSPI) | (1 << PRTIM1);

  // Configure Timer2 for ~4.032 kHz interrupt rate -> ~252 Hz full-frame refresh across 16 digits
  cli();                   // Disable global interrupts during timer setup
  TCCR2A = (1 << WGM21);   // Enable CTC (Clear Timer on Compare Match) mode
  TCCR2B = (1 << CS22);    // Select prescaler 64 (16 MHz / 64 = 250 kHz timer tick)
  OCR2A  = 61;             // Compare match at 61 -> 250 kHz / (61 + 1) = 4032.26 Hz
  TIMSK2 = (1 << OCIE2A);  // Enable Timer2 Compare Match A interrupt
  sei();                   // Re-enable global interrupts

  playBootAnimation();     // Run 3-phase mecha/VFD power-on display sweep (~3.5s)

  rtcPresent = isRtcPresent();  // Probe DS3231 on I2C bus
  if (rtcPresent) {
    readTime();                 // Fetch initial date & time from RTC
    readTemperature();          // Fetch initial temperature & seed min/max
    renderClock();              // Render initial HH-MM-SS AM/PM view
  } else {
    // Show centered error message if RTC is disconnected or unresponsive
    buildCardFromText("RtC AbSEnt", (uint8_t*)displayBuf);
  }
}

/**
 * @brief  Non-blocking main control loop: polls RTC, temperature, proximity sensor,
 *         UI card state machine, and optional Serial time-setting commands.
 */
void loop() {
  uint32_t now = millis();  // Capture current uptime in milliseconds once per iteration

  // If RTC is absent, periodically probe every 1000 ms until it comes online
  if (!rtcPresent) {
    if (now - lastTimeRead >= 1000) {
      lastTimeRead = now;
      if (isRtcPresent()) {
        rtcPresent = true;
        readTime();
        readTemperature();
        renderClock();
      } else {
        buildCardFromText("RtC AbSEnt", (uint8_t*)displayBuf);
      }
    }
    checkSerialCommands();  // Still allow Serial commands while waiting for RTC
    return;
  }

  updateProximity(now);     // Sample & debounce A7 proximity sensor and trigger/extend cards

  // Poll RTC time every 250 ms for crisp, low-latency second transitions
  if (now - lastTimeRead >= 250) {
    lastTimeRead = now;
    readTime();
    // Only overwrite displayBuf with the clock when no info card is active
    if (rtcPresent && uiState == UI_IDLE) renderClock();
  }

  // Poll DS3231 internal temperature sensor every 10 seconds
  if (now - lastTempRead >= 10000) {
    lastTempRead = now;
    readTemperature();
  }

  updateCardUi(now);        // Advance marquee scroll/hold animations if active
  checkSerialCommands();    // Process any incoming 'T ...' time-set command over Serial
}

// ============================================================================
// DS3231 RTC & Temperature Functions
// ============================================================================

/**
 * @brief  Checks whether the DS3231 RTC acknowledges its 7-bit I2C address.
 * @return true if ACK received, false otherwise.
 */
bool isRtcPresent() {
  Wire.beginTransmission((uint8_t)CLOCK_ADDRESS);  // Start I2C write to 0x68
  return (Wire.endTransmission() == 0);            // Status 0 = ACK received
}

/**
 * @brief  Plays a 3-phase 90s Japanese mecha / hi-fi VFD power-on animation (~3.5 s).
 */
void playBootAnimation() {
  // Lookup table of single perimeter segments (a, b, c, d, e, f) stored in Flash
  static const uint8_t ringSegs[6] PROGMEM = {0x01, 0x02, 0x04, 0x08, 0x10, 0x20};

  // Phase 1: Center-out visor power-up expanding from middle digits (7/8) to edges (0/15)
  for (uint8_t step = 0; step < 8; step++) {
    uint8_t left  = 8 + step;             // Leftward expanding digit index (8..15)
    uint8_t right = 7 - step;             // Rightward expanding digit index (7..0)
    displayBuf[left]  = 0x7F;             // Full '8' bright wavefront
    displayBuf[right] = 0x7F;
    if (step > 0) {
      displayBuf[left - 1]  = 0x49;       // Trailing 3-bar horizontal trail (a+d+g)
      displayBuf[right + 1] = 0x49;
    }
    if (step > 1) {
      displayBuf[left - 2]  = 0x40;       // Fading single center bar (g)
      displayBuf[right + 2] = 0x40;
    }
    delay(75);
  }

  // Phase 2: Cascading perimeter segment orbit across all 16 digits
  for (uint8_t frame = 0; frame < 48; frame++) {
    for (uint8_t d = 0; d < 16; d++) {
      uint8_t sIdx = (frame + d) % 6;                   // Staggered phase offset per digit
      displayBuf[d] = pgm_read_byte(&ringSegs[sIdx]);   // Read segment pattern from Flash
    }
    delay(42);
  }

  // Phase 3: Lock-in horizontal flash followed by edge-to-center collapse
  for (uint8_t d = 0; d < 16; d++) displayBuf[d] = 0x49; // Flash all 3 horizontal bars
  delay(180);
  for (uint8_t d = 0; d < 16; d++) displayBuf[d] = 0x40; // Dim to center bar only
  delay(160);
  for (uint8_t step = 0; step < 8; step++) {
    displayBuf[15 - step] = 0x00;         // Extinguish from outer edges inward
    displayBuf[step]      = 0x00;
    delay(70);
  }
}

/**
 * @brief  Reads 7 time/date registers (0x00..0x06) from the DS3231 and resets
 *         daily min/max temperature records when the calendar date rolls over.
 */
void readTime() {
  Wire.beginTransmission(CLOCK_ADDRESS);  // Address DS3231
  Wire.write((uint8_t)0x00);              // Set register pointer to 0x00 (Seconds)
  Wire.endTransmission();

  // Request 7 consecutive BCD registers; handle bus failure gracefully
  if (Wire.requestFrom((uint8_t)CLOCK_ADDRESS, (uint8_t)7) != 7) {
    rtcPresent = false;
    buildCardFromText("RtC AbSEnt", (uint8_t*)displayBuf);
    return;
  }

  sec    = bcdToDec(Wire.read() & 0x7F);  // Mask out CH/oscillator bit (bit 7)
  min_   = bcdToDec(Wire.read());         // Minutes (00..59)
  hr24   = bcdToDec(Wire.read() & 0x3F);  // 24-hour mode (mask bits 6..7)
  dow    = bcdToDec(Wire.read());         // Day of week (1..7)
  date_  = bcdToDec(Wire.read());         // Day of month (01..31)
  month_ = bcdToDec(Wire.read() & 0x1F);  // Month (01..12, mask century bit 7)
  year_  = bcdToDec(Wire.read());         // Year (00..99)

  // Reset daily Hi/Lo temperature trackers whenever the date changes (midnight)
  if (date_ != lastResetDate) {
    lastResetDate = date_;
    minTempX10 = 999;
    maxTempX10 = -999;
  }
}

/**
 * @brief  Reads the DS3231 temperature registers (0x11..0x12) and updates daily Hi/Lo.
 */
void readTemperature() {
  Wire.beginTransmission(CLOCK_ADDRESS);  // Address DS3231
  Wire.write((uint8_t)0x11);              // Set register pointer to 0x11 (Temp MSB)
  Wire.endTransmission();

  if (Wire.requestFrom((uint8_t)CLOCK_ADDRESS, (uint8_t)2) != 2) return;

  tempInt = Wire.read();  // Signed 8-bit integer temperature (-128..+127 C)
  // Upper 2 bits of 0x12 hold 0.25 C resolution; map to tenths (0, 2, 5, 7) via Flash LUT
  tempDec = pgm_read_byte(&quarterToTenth[Wire.read() >> 6]);

  // Combine into signed tenths-of-a-degree for integer-only min/max comparison
  int16_t curX10 = (int16_t)tempInt * 10 + (tempInt < 0 ? -tempDec : tempDec);
  if (curX10 < minTempX10) minTempX10 = curX10;
  if (curX10 > maxTempX10) maxTempX10 = curX10;
}

// ============================================================================
// Display Rendering & String/Card Formatting
// ============================================================================

/**
 * @brief  Formats the current 12-hour time into displayBuf as " HH-MM-SS  AMM  "
 *         or " HH-MM-SS  PMM  " (with 2-digit wide 'M' for clear distance reading).
 */
void renderClock() {
  uint8_t hr12 = hr24 % 12;               // Convert 0..23 to 0..11
  if (hr12 == 0) hr12 = 12;               // Midnight (0) and Noon (12) both display as 12
  char ampm = (hr24 >= 12) ? 'P' : 'A';   // Select 'A' or 'P' indicator

  memset((void*)displayBuf, 0, sizeof(displayBuf));  // Blank all 16 digits first

  uint8_t hrTens = hr12 / 10;                        // Extract hours tens digit (0 or 1)
  displayBuf[14] = hrTens ? charToSeg('0' + hrTens) : 0x00;  // Suppress leading zero
  displayBuf[13] = charToSeg('0' + (hr12 % 10));     // Hours ones digit
  displayBuf[12] = charToSeg('-');                   // Separator dash
  displayBuf[11] = charToSeg('0' + (min_ / 10));     // Minutes tens digit
  displayBuf[10] = charToSeg('0' + (min_ % 10));     // Minutes ones digit
  displayBuf[9]  = charToSeg('-');                   // Separator dash
  displayBuf[8]  = charToSeg('0' + (sec / 10));      // Seconds tens digit
  displayBuf[7]  = charToSeg('0' + (sec % 10));      // Seconds ones digit
  displayBuf[4]  = charToSeg(ampm);                  // 'A' or 'P'
  displayBuf[3]  = 0x37;                             // 'M' left half  (a+b+c+e+f)
  displayBuf[2]  = 0x37;                             // 'M' right half (a+b+c+e+f)
}

/**
 * @brief  Centers an ASCII string into a 16-byte segment buffer.
 *         Supports '.' (attaches DP to preceding digit) and double-width 'M'/'m'.
 * @param  text    Null-terminated ASCII string to render.
 * @param  outBuf  Destination 16-byte display buffer (index 15 = left, 0 = right).
 */
void buildCardFromText(const char* text, uint8_t outBuf[16]) {
  memset(outBuf, 0, 16);  // Clear destination buffer

  // Pass 1: Calculate total display digit slots required
  uint8_t slots = 0;
  for (uint8_t i = 0; text[i] != '\0'; i++) {
    char c = text[i];
    if (c == 'M' || c == 'm') slots += 2;  // 'M' spans two adjacent digits
    else if (c != '.') slots++;            // '.' shares the previous digit's DP bit
  }
  if (slots > 16) slots = 16;              // Clamp to physical display width

  // Pass 2: Populate digits starting from centered left offset
  uint8_t pos = (16 - slots) / 2;          // Leftmost logical position (0 = left edge)
  for (uint8_t i = 0; text[i] != '\0'; i++) {
    char c = text[i];
    if (c == '.') {
      // Attach Decimal Point (bit 7 = 0x80) to the previously written digit
      if (pos > 0) outBuf[16 - pos] |= 0x80;
    } else if (c == 'M' || c == 'm') {
      // Render wide 'M' across two consecutive digit positions
      if (pos < 16) { outBuf[15 - pos] = 0x37; pos++; }
      if (pos < 16) { outBuf[15 - pos] = 0x37; pos++; }
    } else if (pos < 16) {
      outBuf[15 - pos] = charToSeg(c);     // Map character and store in reversed hardware order
      pos++;
    }
  }
}

/**
 * @brief  Copies a PROGMEM string into a temporary SRAM buffer and renders it.
 * @param  progStr  Pointer to null-terminated string in Flash (PROGMEM).
 * @param  outBuf   Destination 16-byte display buffer.
 */
void buildCardFromProgmem(const char* progStr, uint8_t outBuf[16]) {
  char tmp[17];  // Temporary SRAM buffer (max 16 chars + null terminator)
  uint8_t i = 0;
  char c;
  // Read byte-by-byte from Flash until null terminator or buffer limit
  while (i < 16 && (c = (char)pgm_read_byte(progStr + i)) != '\0') {
    tmp[i++] = c;
  }
  tmp[i] = '\0';                 // Null-terminate local string
  buildCardFromText(tmp, outBuf);
}

// Lightweight integer-to-ASCII helpers (avoids ~1.5 KB Flash/SRAM overhead of snprintf)

/**
 * @brief  Appends a zero-padded 2-digit unsigned integer (00..99) to dst[idx].
 */
uint8_t appendTwoDigits(char* dst, uint8_t idx, uint8_t val) {
  dst[idx++] = '0' + (val / 10);  // Tens digit
  dst[idx++] = '0' + (val % 10);  // Ones digit
  return idx;
}

/**
 * @brief  Appends a signed integer (-999..999) without leading zeros to dst[idx].
 */
uint8_t appendInt(char* dst, uint8_t idx, int16_t val) {
  if (val < 0) {
    dst[idx++] = '-';             // Emit minus sign for negative numbers
    val = -val;
  }
  if (val >= 100) {
    dst[idx++] = '0' + (val / 100);  // Hundreds digit
    val %= 100;
    dst[idx++] = '0' + (val / 10);   // Tens digit
  } else if (val >= 10) {
    dst[idx++] = '0' + (val / 10);   // Tens digit (no hundreds)
  }
  dst[idx++] = '0' + (val % 10);     // Ones digit
  return idx;
}

/**
 * @brief  Appends a fixed-point tenths value (e.g., 254 -> "25.4") to dst[idx].
 */
uint8_t appendTenths(char* dst, uint8_t idx, int16_t valX10) {
  if (valX10 < 0) {
    dst[idx++] = '-';             // Emit minus sign once before integer part
    valX10 = -valX10;
  }
  idx = appendInt(dst, idx, valX10 / 10);  // Integer degrees
  dst[idx++] = '.';                        // Decimal point
  dst[idx++] = '0' + (valX10 % 10);        // Tenths digit
  return idx;
}

/**
 * @brief  Populates cardBuf[16] with the formatted content for card index 0..4.
 * @param  idx  Card index: 0=Day, 1=Date, 2=Temp, 3=Hi/Lo Temp, 4=Family Banner.
 */
void loadCard(uint8_t idx) {
  char buf[20];                                        // Scratch formatting buffer
  uint8_t len = 0;                                     // Current write cursor in buf
  uint8_t dIdx = (dow >= 1 && dow <= 7) ? (dow - 1) : 0;         // Safe 0..6 weekday index
  uint8_t mIdx = (month_ >= 1 && month_ <= 12) ? (month_ - 1) : 0; // Safe 0..11 month index

  switch (idx) {
    case 0: // Card 0: Full Day of Week name from PROGMEM
      buildCardFromProgmem((const char*)pgm_read_ptr(&DAYS[dIdx]), cardBuf);
      break;

    case 1: { // Card 1: Full Date formatted as "DD MMM 20YY"
      len = appendTwoDigits(buf, len, date_);
      buf[len++] = ' ';
      const char* monPtr = (const char*)pgm_read_ptr(&MONTHS[mIdx]);  // Fetch Flash pointer
      for (uint8_t i = 0; i < 3; i++) {
        buf[len++] = (char)pgm_read_byte(monPtr + i);                 // Copy 3-char month
      }
      buf[len++] = ' ';
      buf[len++] = '2';
      buf[len++] = '0';
      len = appendTwoDigits(buf, len, year_);
      buf[len] = '\0';
      buildCardFromText(buf, cardBuf);
      break;
    }

    case 2: // Card 2: Current Temperature formatted as "tEMP X.Y*C"
      buf[len++] = 't'; buf[len++] = 'E'; buf[len++] = 'M'; buf[len++] = 'P'; buf[len++] = ' ';
      len = appendInt(buf, len, tempInt);
      buf[len++] = '.';
      buf[len++] = '0' + tempDec;
      buf[len++] = '*'; buf[len++] = 'C';
      buf[len] = '\0';
      buildCardFromText(buf, cardBuf);
      break;

    case 3: // Card 3: Daily High & Low Temperature formatted as "HI X.Y  Lo X.Y"
      buf[len++] = 'H'; buf[len++] = 'I'; buf[len++] = ' ';
      len = appendTenths(buf, len, maxTempX10);
      buf[len++] = ' '; buf[len++] = ' ';
      buf[len++] = 'L'; buf[len++] = 'o'; buf[len++] = ' ';
      len = appendTenths(buf, len, minTempX10);
      buf[len] = '\0';
      buildCardFromText(buf, cardBuf);
      break;

    case 4: // Card 4: Custom pre-masked "Mohanty Family" banner
    default: {
      memset(cardBuf, 0, sizeof(cardBuf));
      uint8_t leftPad = (16 - MOHANTY_FAMILY_LEN) / 2;  // Center within 16 digits
      for (uint8_t i = 0; i < MOHANTY_FAMILY_LEN; i++) {
        // Copy pre-masked segment bytes from Flash in reversed hardware index order
        cardBuf[15 - (leftPad + i)] = pgm_read_byte(&MOHANTY_FAMILY_MASK[i]);
      }
      break;
    }
  }
}

/**
 * @brief  Copies cardBuf into displayBuf shifted right by `offset` digits (scroll-in).
 */
void renderCardScrollIn(uint8_t offset) {
  for (uint8_t d = 0; d < 16; d++) {
    uint8_t src = d + offset;
    displayBuf[d] = (src < 16) ? cardBuf[src] : 0x00;  // Pad incoming right edge with blanks
  }
}

/**
 * @brief  Copies cardBuf into displayBuf shifted right by `shift` digits (scroll-out).
 */
void renderCardScrollOut(uint8_t shift) {
  for (uint8_t d = 0; d < 16; d++) {
    displayBuf[d] = (d >= shift) ? cardBuf[d - shift] : 0x00;  // Vacate right edge to blanks
  }
}

// ============================================================================
// Proximity Sensor & Card Marquee State Machine
// ============================================================================

/**
 * @brief  Performs a bare-metal 4-sample averaged ADC conversion on A7 (~0.4 ms).
 * @return Averaged 10-bit ADC reading (0..1023).
 */
uint16_t readProxAdc4() {
  uint16_t sum = 0;
  ADMUX = (1 << REFS0) | PROX_ADC_CH;  // Ensure AVcc reference & ADC7 channel selected
  for (uint8_t i = 0; i < 4; i++) {
    ADCSRA |= (1 << ADSC);             // Start single conversion
    while (ADCSRA & (1 << ADSC));      // Poll ADSC bit until hardware clears it (~104 us)
    sum += ADC;                        // Accumulate 10-bit result
  }
  return sum >> 2;                     // Divide sum by 4 via bit-shift
}

/**
 * @brief  Reads, applies hysteresis, and debounces the IR proximity sensor,
 *         then triggers the card sequence or extends the active hold timer.
 */
void updateProximity(uint32_t now) {
  uint16_t adcVal = readProxAdc4();    // Read averaged ADC value on A7

  // Apply Schmitt-trigger hysteresis for active-LOW sensor (~5-20 blocked, ~700+ clear)
  bool detected = proxRawLast;
  if (adcVal < PROX_THRESH_LOW) {
    detected = true;                   // Hand detected below lower threshold
  } else if (adcVal > PROX_THRESH_HIGH) {
    detected = false;                  // Sensor clear above upper threshold
  }

  // Track raw state transitions to reset the debounce timer
  if (detected != proxRawLast) {
    proxRawLast = detected;
    proxLastChange = now;
  }

  // Commit new stable state once input has remained steady for PROX_DEBOUNCE_MS
  if ((now - proxLastChange) >= PROX_DEBOUNCE_MS) {
    proxStable = proxRawLast;
  }

#if PROX_DEBUG
  static uint32_t lastProxPrint = 0;
  if (now - lastProxPrint >= PROX_PRINT_MS) {
    lastProxPrint = now;
    Serial.print(F("A7 ADC: "));
    Serial.print(adcVal);
    Serial.print(F(" | Detected: "));
    Serial.println(proxStable ? F("YES") : F("NO"));
  }
#endif

  // Detect rising edge of debounced proximity presence (clear -> detected)
  bool freshTrigger = (proxStable && !proxPrevStable);
  proxPrevStable = proxStable;

  if (uiState == UI_IDLE) {
    // Launch card carousel from card 0 on a fresh hand wave
    if (freshTrigger) {
      cardIndex = 0;
      loadCard(cardIndex);
      scrollStep = 16;                 // Start completely off-screen
      lastScrollStep = now;
      holdDuration = HOLD_NORMAL_MS;   // Standard 8-second hold
      uiState = UI_SCROLL_IN;
    }
  } else {
    // If waved at again while viewing a card, extend hold time to 10 seconds
    if (freshTrigger) {
      holdDuration = HOLD_EXTEND_MS;
      if (uiState == UI_HOLD) {
        holdStart = now;               // Restart hold timer immediately if already holding
      }
    }
  }
}

/**
 * @brief  Returns ease-in / ease-out step delay (ms) based on distance from edge.
 *         Creates a smooth decelerating glide into center and accelerating exit.
 */
uint16_t getScrollDelay(uint8_t edgeDist) {
  if (edgeDist <= 1) return 190;       // Slowest near resting/edge position
  if (edgeDist == 2) return 140;
  if (edgeDist == 3) return 105;
  return SCROLL_BASE_MS;               // Full cruise speed (75 ms) in the middle
}

/**
 * @brief  Advances the non-blocking card marquee UI state machine.
 */
void updateCardUi(uint32_t now) {
  if (uiState == UI_IDLE) return;      // Nothing to animate while showing the clock

  if (uiState == UI_SCROLL_IN) {
    // Glide card onto the display until scrollStep reaches 0
    if (now - lastScrollStep >= getScrollDelay(scrollStep)) {
      lastScrollStep = now;
      if (scrollStep > 0) scrollStep--;
      renderCardScrollIn(scrollStep);
      if (scrollStep == 0) {
        holdStart = now;               // Card is centered; begin hold timer
        uiState = UI_HOLD;
      }
    }
  } else if (uiState == UI_HOLD) {
    // Wait for holdDuration (8s normal or 10s extended) before scrolling out
    if (now - holdStart >= holdDuration) {
      scrollStep = 0;
      lastScrollStep = now;
      holdDuration = HOLD_NORMAL_MS;   // Reset hold duration for subsequent cards
      uiState = UI_SCROLL_OUT;
    }
  } else if (uiState == UI_SCROLL_OUT) {
    // Glide card off the display until scrollStep reaches 16
    if (now - lastScrollStep >= getScrollDelay(scrollStep + 1)) {
      lastScrollStep = now;
      scrollStep++;
      renderCardScrollOut(scrollStep);
      if (scrollStep >= 16) {
        cardIndex++;                   // Advance to next card in sequence
        if (cardIndex < 5) {
          loadCard(cardIndex);
          scrollStep = 16;
          uiState = UI_SCROLL_IN;
        } else {
          uiState = UI_IDLE;           // All 5 cards complete; return to live clock
          renderClock();
        }
      }
    }
  }
}

// ============================================================================
// Serial Time-Setting & BCD Utilities
// ============================================================================

/**
 * @brief  Parses optional Serial command to set DS3231 date & time without reflashing.
 *         Format: "T YY MM DD HH MM SS W" (e.g., "T 26 12 06 14 30 00 1").
 */
void checkSerialCommands() {
  if (!Serial.available()) return;     // Exit immediately if no UART data pending
  if (Serial.read() == 'T') {
    // Parse 7 space-separated integer fields from the Serial stream
    uint8_t y = Serial.parseInt(), mo = Serial.parseInt(), d = Serial.parseInt();
    uint8_t h = Serial.parseInt(), mi = Serial.parseInt(), s = Serial.parseInt();
    uint8_t w = Serial.parseInt();

    // Write all 7 time/date registers to DS3231 starting at 0x00 in BCD format
    Wire.beginTransmission(CLOCK_ADDRESS);
    Wire.write((uint8_t)0x00);
    Wire.write(decToBcd(s));
    Wire.write(decToBcd(mi));
    Wire.write(decToBcd(h));
    Wire.write(decToBcd(w));
    Wire.write(decToBcd(d));
    Wire.write(decToBcd(mo));
    Wire.write(decToBcd(y));
    Wire.endTransmission();
  }
}

/**
 * @brief  Converts a Binary-Coded Decimal (BCD) byte to standard binary integer.
 */
uint8_t bcdToDec(uint8_t v) { return ((v >> 4) * 10) + (v & 0x0F); }

/**
 * @brief  Converts a standard binary integer (0..99) to Binary-Coded Decimal (BCD).
 */
uint8_t decToBcd(uint8_t v) { return ((v / 10) << 4) | (v % 10); }

// ============================================================================
// Timer2 Hardware Multiplexing Interrupt Service Routine
// ============================================================================

/**
 * @brief  Timer2 Compare Match A ISR (~4.032 kHz -> 252 Hz full-frame refresh).
 *         Multiplexes one digit per interrupt with anti-ghosting blanking (~1.5 us).
 */
ISR(TIMER2_COMPA_vect) {
  static uint8_t idx = 0;              // Current active digit index (0..15)
  uint8_t seg = displayBuf[idx];       // Fetch segment byte for this digit

  // Step 1: Blank all segment outputs before changing digit address (anti-ghosting)
  PORTD &= 0x03;                       // Clear PD2..PD7 while preserving PD0/PD1 (UART)
  PORTB &= 0xC0;                       // Clear PB0..PB5 while preserving PB6/PB7 (XTAL)

  // Step 2: Drive new 4-bit digit address (PB2..PB5), DP (PB1), and segment G (PB0)
  PORTB |= (idx << 2) | ((seg & 0x80) ? 0x02 : 0x00) | ((seg >> 6) & 0x01);
  // Step 3: Drive segments A..F onto PD2..PD7
  PORTD |= (seg << 2);

  idx = (idx + 1) & 0x0F;              // Advance to next digit, wrapping 15 -> 0
}
