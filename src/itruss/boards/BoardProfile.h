/**
 * @file BoardProfile.h
 * @brief Suggested wiring for each supported board family.
 *
 * The examples take their pin numbers from here so that one sketch builds for
 * every board. Nothing in the library depends on these values: use any pins
 * you like in your own sketch.
 *
 * Pin choices avoid the usual traps: serial pins 0/1 on classic Arduinos,
 * boot-strapping and input-only pins on ESP32, and the default I2C pins (so an
 * I2C LCD can be added later). See docs/BOARDS.md for the tables and for the
 * 3.3 V versus 5 V notes.
 *
 * Every constant can be overridden before including the library, e.g.
 *     #define ITRUSS_PIN_PIXELS 5
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_BOARDS_BOARD_PROFILE_H
#define ITRUSS_BOARDS_BOARD_PROFILE_H

#if defined(ARDUINO)

#include <Arduino.h>

// ---- board families ---------------------------------------------------------------------

#if defined(ARDUINO_ARCH_ESP32)

#if defined(CONFIG_IDF_TARGET_ESP32S3)
#define ITRUSS_BOARD_NAME "ESP32-S3"
#define ITRUSS_DEFAULT_PIXELS 4
#define ITRUSS_DEFAULT_BUZZER 5
#define ITRUSS_DEFAULT_BUTTON 6
#define ITRUSS_DEFAULT_HX_CLOCK 7
#define ITRUSS_DEFAULT_HX_DATA {15, 16, 17, 18, 10, 11}
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
#define ITRUSS_BOARD_NAME "ESP32-C3"
#define ITRUSS_DEFAULT_PIXELS 10
#define ITRUSS_DEFAULT_BUZZER 3
#define ITRUSS_DEFAULT_BUTTON 9  /* the BOOT button on most dev boards */
#define ITRUSS_DEFAULT_HX_CLOCK 4
#define ITRUSS_DEFAULT_HX_DATA {5, 6, 7, 0, 1, 2}
#else
#define ITRUSS_BOARD_NAME "ESP32"
#define ITRUSS_DEFAULT_PIXELS 16
#define ITRUSS_DEFAULT_BUZZER 25
#define ITRUSS_DEFAULT_BUTTON 27
#define ITRUSS_DEFAULT_HX_CLOCK 18
#define ITRUSS_DEFAULT_HX_DATA {19, 23, 32, 33, 26, 14}
#endif
#define ITRUSS_LOGIC_3V3 1
#define ITRUSS_BOARD_BIG 1

#elif defined(ARDUINO_ARCH_ESP8266)

#define ITRUSS_BOARD_NAME "ESP8266"
#define ITRUSS_DEFAULT_PIXELS 14 /* D5 */
#define ITRUSS_DEFAULT_BUZZER 12 /* D6 */
#define ITRUSS_DEFAULT_BUTTON 0  /* D3, the FLASH button */
#define ITRUSS_DEFAULT_HX_CLOCK 5 /* D1 */
#define ITRUSS_DEFAULT_HX_DATA {4, 13, 16, 16, 16, 16} /* D2, D7, D0: three cells at most */
#define ITRUSS_DEFAULT_HX_MAX 3
#define ITRUSS_LOGIC_3V3 1
#define ITRUSS_BOARD_BIG 1

#elif defined(ARDUINO_ARCH_RP2040)

#define ITRUSS_BOARD_NAME "RP2040"
#define ITRUSS_DEFAULT_PIXELS 16
#define ITRUSS_DEFAULT_BUZZER 17
#define ITRUSS_DEFAULT_BUTTON 18
#define ITRUSS_DEFAULT_HX_CLOCK 2
#define ITRUSS_DEFAULT_HX_DATA {3, 4, 5, 6, 7, 8}
#define ITRUSS_LOGIC_3V3 1
#define ITRUSS_BOARD_BIG 1

#elif defined(ARDUINO_AVR_MEGA2560) || defined(ARDUINO_AVR_MEGA)

#define ITRUSS_BOARD_NAME "Mega 2560"
#define ITRUSS_DEFAULT_PIXELS 6
#define ITRUSS_DEFAULT_BUZZER 9
#define ITRUSS_DEFAULT_BUTTON 7
#define ITRUSS_DEFAULT_HX_CLOCK 22
#define ITRUSS_DEFAULT_HX_DATA {23, 24, 25, 26, 27, 28}
#define ITRUSS_BOARD_BIG 1

#else  // Uno, Nano, Leonardo, Nano Every, Uno R4, Zero, MKR, Nano 33, Teensy, STM32 Nucleo ...

#if defined(ARDUINO_ARCH_RENESAS)
#define ITRUSS_BOARD_NAME "Uno R4"
#define ITRUSS_BOARD_BIG 1
#elif defined(ARDUINO_ARCH_SAMD)
#define ITRUSS_BOARD_NAME "SAMD21"
#define ITRUSS_LOGIC_3V3 1
#define ITRUSS_BOARD_BIG 1
#elif defined(ARDUINO_ARCH_MEGAAVR)
#define ITRUSS_BOARD_NAME "megaAVR"
#define ITRUSS_BOARD_BIG 1
#elif defined(TEENSYDUINO)
#define ITRUSS_BOARD_NAME "Teensy"
#define ITRUSS_LOGIC_3V3 1
#define ITRUSS_BOARD_BIG 1
#elif defined(ARDUINO_ARCH_STM32)
#define ITRUSS_BOARD_NAME "STM32"
#define ITRUSS_LOGIC_3V3 1
#define ITRUSS_BOARD_BIG 1
#elif defined(ARDUINO_ARCH_AVR)
#define ITRUSS_BOARD_NAME "AVR"
#else
#define ITRUSS_BOARD_NAME "Arduino"
#define ITRUSS_BOARD_BIG 1
#endif
#define ITRUSS_DEFAULT_PIXELS 6
#define ITRUSS_DEFAULT_BUZZER 9
#define ITRUSS_DEFAULT_BUTTON 7
#define ITRUSS_DEFAULT_HX_CLOCK 2
#define ITRUSS_DEFAULT_HX_DATA {3, 4, 5, A0, A1, A2}

#endif

// ---- derived / overridable ----------------------------------------------------------------

#if !defined(ITRUSS_LOGIC_3V3)
#define ITRUSS_LOGIC_3V3 0
#endif
/** 1 on boards with enough RAM for the 23-member bridge (more than the 2 KB of an Uno). */
#if !defined(ITRUSS_BOARD_BIG)
#define ITRUSS_BOARD_BIG 0
#endif
/** Number of entries of ITRUSS_PIN_HX_DATA that are usable on this board. */
#if !defined(ITRUSS_DEFAULT_HX_MAX)
#define ITRUSS_DEFAULT_HX_MAX 6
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

#endif  // ARDUINO
#endif  // ITRUSS_BOARDS_BOARD_PROFILE_H
