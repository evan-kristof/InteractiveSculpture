/**
 * @file BoardProfile.h
 * @brief Suggested wiring for each supported board family.
 *
 * The examples take their pin numbers from here so that one sketch builds for
 * every board. Nothing in the library depends on these values: use any pins
 * you like in your own sketch.
 *
 * The defaults stay off the pins that bite: serial pins 0 and 1 on classic
 * Arduinos, the flash, PSRAM, boot-strapping and input-only pins of the ESP32,
 * ESP32-S3 and ESP32-C3 (a C3 has too few pins to avoid them all; see its comment;
 * other ESP32 chips have no defaults: a sketch names its own pins there), and the
 * I2C pins of the Uno, Nano, Mega and Raspberry Pi Pico. They do NOT keep clear
 * of I2C on the Leonardo and Micro (D2, D3) or the ESP8266 (GPIO4, GPIO5), where
 * a default load-cell pin is also a default I2C pin. The library uses no I2C; if
 * you add an I2C part there, move those pins. See docs/BOARDS.md for the tables
 * and for the 3.3 V versus 5 V notes.
 *
 * Everything a sketch reads can be set before the library is included:
 *     #define ITRUSS_PIN_PIXELS 5
 *     #define ITRUSS_PIN_HX_DATA {8, 10, 11}
 *     #define ITRUSS_BOARD_BIG 0
 *     #include <InteractiveTruss.h>
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_BOARDS_BOARD_PROFILE_H
#define ITRUSS_BOARDS_BOARD_PROFILE_H

#if defined(ARDUINO)

#include <Arduino.h>

// ---- board families ---------------------------------------------------------------------
// Each branch sets the ITRUSS_DEFAULT_* values of its family; the names a sketch uses are
// derived from them at the end of the file.
//
// ITRUSS_DEFAULT_HX_DATA lists the pins that can take a load-cell amplifier's data line and
// ITRUSS_DEFAULT_HX_MAX says how many there are. The examples check their number of cells
// against the list at compile time.

#if defined(ARDUINO_ARCH_ESP32)

#if defined(CONFIG_IDF_TARGET_ESP32S3)
#define ITRUSS_BOARD_NAME "ESP32-S3"
#define ITRUSS_DEFAULT_PIXELS 4
#define ITRUSS_DEFAULT_BUZZER 5
#define ITRUSS_DEFAULT_BUTTON 6
#define ITRUSS_DEFAULT_HX_CLOCK 7
#define ITRUSS_DEFAULT_HX_DATA {15, 16, 17, 18, 10, 11}
#define ITRUSS_DEFAULT_HX_MAX 6
#define ITRUSS_DEFAULT_DF_TX 13
#define ITRUSS_DEFAULT_DF_RX 12
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
#define ITRUSS_BOARD_NAME "ESP32-C3"
#define ITRUSS_DEFAULT_PIXELS 10
#define ITRUSS_DEFAULT_BUZZER 3
#define ITRUSS_DEFAULT_BUTTON 9  /* the BOOT button on most dev boards */
#define ITRUSS_DEFAULT_HX_CLOCK 4
// Five cells, not six: the pin that is left, GPIO2, must be high when the chip starts, and
// an HX711 with a conversion waiting holds its data line low.
#define ITRUSS_DEFAULT_HX_DATA {5, 6, 7, 0, 1}
#define ITRUSS_DEFAULT_HX_MAX 5
#define ITRUSS_DEFAULT_DF_TX 2   /* idles high, as GPIO2 must be at start-up */
#define ITRUSS_DEFAULT_DF_RX 8   /* not used by the driver; the LED on many C3 boards */
#elif defined(CONFIG_IDF_TARGET_ESP32)
#define ITRUSS_BOARD_NAME "ESP32"
#define ITRUSS_DEFAULT_PIXELS 13 /* not 16 or 17: WROVER modules use those for their PSRAM */
#define ITRUSS_DEFAULT_BUZZER 25
#define ITRUSS_DEFAULT_BUTTON 27
#define ITRUSS_DEFAULT_HX_CLOCK 18
#define ITRUSS_DEFAULT_HX_DATA {19, 23, 32, 33, 26, 14}
#define ITRUSS_DEFAULT_HX_MAX 6
#define ITRUSS_DEFAULT_DF_TX 4
#define ITRUSS_DEFAULT_DF_RX 35  /* input-only pin; the driver only sends */
#else
// ESP32-S2, C6, H2, P4 and later chips: their flash and USB pins sit where the pins above
// are, and some of those pins do not exist. Nothing here is tested on them. Define
// ITRUSS_PIN_PIXELS, ITRUSS_PIN_BUZZER, ITRUSS_PIN_BUTTON, ITRUSS_PIN_HX_CLOCK and
// ITRUSS_PIN_HX_DATA (and ITRUSS_PIN_DF_TX and ITRUSS_PIN_DF_RX for a DFPlayer) before
// including InteractiveTruss.h.
#define ITRUSS_BOARD_NAME "ESP32 (other)"
#if !defined(ITRUSS_PIN_PIXELS) || !defined(ITRUSS_PIN_BUZZER) || !defined(ITRUSS_PIN_BUTTON) || \
    !defined(ITRUSS_PIN_HX_CLOCK) || !defined(ITRUSS_PIN_HX_DATA)
#error "No default pins for this ESP32 chip: define ITRUSS_PIN_... first (see docs/BOARDS.md)"
#endif
#endif
// A DFPlayer on Serial1 needs pins named here: the core's own defaults for Serial1 are the
// flash pins (core 2.x) or pins this profile already uses (core 3.x).
#define ITRUSS_DEFAULT_3V3 1
#define ITRUSS_DEFAULT_BIG 1

#elif defined(ARDUINO_ARCH_ESP8266)

#define ITRUSS_BOARD_NAME "ESP8266"
#define ITRUSS_DEFAULT_PIXELS 14 /* D5 */
#define ITRUSS_DEFAULT_BUZZER 12 /* D6 */
#define ITRUSS_DEFAULT_BUTTON 0  /* D3, the FLASH button */
// The clock on D0 (GPIO16): an output needs no pull-up, and GPIO16 has none. A data pin
// without one would float when its amplifier is unplugged, and look like a slow amplifier.
#define ITRUSS_DEFAULT_HX_CLOCK 16 /* D0 */
// D2, D1, D7. There are no more free pins: three cells at most.
#define ITRUSS_DEFAULT_HX_DATA {4, 5, 13}
#define ITRUSS_DEFAULT_HX_MAX 3
#define ITRUSS_DEFAULT_3V3 1
#define ITRUSS_DEFAULT_BIG 1 /* plenty of memory; it is pins that are short */

#elif defined(ARDUINO_ARCH_RP2040)

#define ITRUSS_BOARD_NAME "RP2040"
#define ITRUSS_DEFAULT_PIXELS 16
#define ITRUSS_DEFAULT_BUZZER 17
#define ITRUSS_DEFAULT_BUTTON 18
#define ITRUSS_DEFAULT_HX_CLOCK 2
// Clear of GP0 and GP1 (Serial1) and of GP4 and GP5 (the default I2C pins).
#define ITRUSS_DEFAULT_HX_DATA {6, 7, 8, 9, 10, 11}
#define ITRUSS_DEFAULT_HX_MAX 6
#define ITRUSS_DEFAULT_3V3 1
#define ITRUSS_DEFAULT_BIG 1

#elif defined(ARDUINO_AVR_MEGA2560) || defined(ARDUINO_AVR_MEGA)

#define ITRUSS_BOARD_NAME "Mega 2560"
#define ITRUSS_DEFAULT_PIXELS 6
#define ITRUSS_DEFAULT_BUZZER 11 /* Timer 1's output: see Buzzer<> */
#define ITRUSS_DEFAULT_BUTTON 7
#define ITRUSS_DEFAULT_HX_CLOCK 22
#define ITRUSS_DEFAULT_HX_DATA {23, 24, 25, 26, 27, 28}
#define ITRUSS_DEFAULT_HX_MAX 6
#define ITRUSS_DEFAULT_3V3 0
#define ITRUSS_DEFAULT_BIG 1

#else  // boards with the Uno's pin names: Uno, Nano, Leonardo, Nano Every, Uno R4, Zero, MKR,
       // Nano 33, Teensy, STM32 Nucleo ...

#if defined(ARDUINO_ARCH_RENESAS)
#define ITRUSS_BOARD_NAME "Uno R4"
#define ITRUSS_DEFAULT_3V3 0
#define ITRUSS_DEFAULT_BIG 1
#elif defined(ARDUINO_ARCH_SAMD)
#define ITRUSS_BOARD_NAME "SAMD21"
#define ITRUSS_DEFAULT_3V3 1
#define ITRUSS_DEFAULT_BIG 1
#elif defined(ARDUINO_ARCH_MEGAAVR)
#define ITRUSS_BOARD_NAME "megaAVR"
#define ITRUSS_DEFAULT_3V3 0
#define ITRUSS_DEFAULT_BIG 1
#elif defined(TEENSYDUINO) && defined(__AVR__)
#define ITRUSS_BOARD_NAME "Teensy 2.0" /* or Teensy++ 2.0: 5 V AVR boards */
#define ITRUSS_DEFAULT_3V3 0
#if defined(__AVR_ATmega32U4__)
#define ITRUSS_DEFAULT_BIG 0
#else
#define ITRUSS_DEFAULT_BIG 1
#endif
#elif defined(TEENSYDUINO)
#define ITRUSS_BOARD_NAME "Teensy"
#define ITRUSS_DEFAULT_3V3 1
#define ITRUSS_DEFAULT_BIG 1
#elif defined(ARDUINO_ARCH_STM32)
#define ITRUSS_BOARD_NAME "STM32"
#define ITRUSS_DEFAULT_3V3 1
#define ITRUSS_DEFAULT_BIG 1
#elif defined(ARDUINO_ARCH_MBED) || defined(ARDUINO_ARCH_NRF52) || defined(ARDUINO_ARCH_NRF52840)
#define ITRUSS_BOARD_NAME "nRF52 / mbed" /* Nano 33 BLE and relatives */
#define ITRUSS_DEFAULT_3V3 1
#define ITRUSS_DEFAULT_BIG 1
#elif defined(ARDUINO_ARCH_AVR)
#define ITRUSS_BOARD_NAME "AVR" /* Uno, Nano, Leonardo, Micro: 32 KB of flash, 2 KB of RAM */
#define ITRUSS_DEFAULT_3V3 0
#define ITRUSS_DEFAULT_BIG 0
#else
#define ITRUSS_BOARD_NAME "Arduino" /* unknown: assume a modern 32-bit board */
#define ITRUSS_DEFAULT_3V3 1
#define ITRUSS_DEFAULT_BIG 1
#endif
#define ITRUSS_DEFAULT_PIXELS 6
#define ITRUSS_DEFAULT_BUZZER 9 /* on the AVR boards, Timer 1's output: see Buzzer<> */
#define ITRUSS_DEFAULT_BUTTON 7
#define ITRUSS_DEFAULT_HX_CLOCK 2
#define ITRUSS_DEFAULT_HX_DATA {3, 4, 5, A0, A1, A2}
#define ITRUSS_DEFAULT_HX_MAX 6

#endif

// ---- what a sketch reads (define any of these first to override it) -------------------------

/** 1 if the board's logic runs at 3.3 V. For your own use; nothing in the library reads it. */
#if !defined(ITRUSS_LOGIC_3V3)
#define ITRUSS_LOGIC_3V3 ITRUSS_DEFAULT_3V3
#endif
/**
 * 1 on boards with more flash and RAM than an Uno: room for the 23-member bridge, and for the
 * serial console in the sketches that have it as an option (USE_CONSOLE).
 */
#if !defined(ITRUSS_BOARD_BIG)
#define ITRUSS_BOARD_BIG ITRUSS_DEFAULT_BIG
#endif

#if !defined(ITRUSS_PIN_PIXELS)
#define ITRUSS_PIN_PIXELS ITRUSS_DEFAULT_PIXELS
#endif
#if !defined(ITRUSS_PIN_BUZZER)
#define ITRUSS_PIN_BUZZER ITRUSS_DEFAULT_BUZZER
#endif
#if !defined(ITRUSS_PIN_BUTTON)
#define ITRUSS_PIN_BUTTON ITRUSS_DEFAULT_BUTTON
#endif
#if !defined(ITRUSS_PIN_HX_CLOCK)
#define ITRUSS_PIN_HX_CLOCK ITRUSS_DEFAULT_HX_CLOCK
#endif
#if !defined(ITRUSS_PIN_HX_DATA)
#define ITRUSS_PIN_HX_DATA ITRUSS_DEFAULT_HX_DATA
#endif
#if defined(ITRUSS_DEFAULT_DF_TX) && !defined(ITRUSS_PIN_DF_TX)
#define ITRUSS_PIN_DF_TX ITRUSS_DEFAULT_DF_TX /* to the DFPlayer's RX, through 1 kOhm */
#endif
#if defined(ITRUSS_DEFAULT_DF_RX) && !defined(ITRUSS_PIN_DF_RX)
#define ITRUSS_PIN_DF_RX ITRUSS_DEFAULT_DF_RX
#endif

/**
 * Put this after the pin list in a sketch: it stops the build, with a readable message, when
 * the board's list is shorter than the number of load cells the sketch wants.
 *     const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
 *     ITRUSS_REQUIRE_HX_PINS(kHxData, kCells);
 */
#define ITRUSS_REQUIRE_HX_PINS(pins, cells)                                                       \
  static_assert(sizeof(pins) / sizeof((pins)[0]) >= (cells),                                      \
                "This board's profile has fewer load-cell data pins than the sketch needs: "     \
                "define ITRUSS_PIN_HX_DATA with your own pins, or use fewer cells")

#endif  // ARDUINO
#endif  // ITRUSS_BOARDS_BOARD_PROFILE_H
