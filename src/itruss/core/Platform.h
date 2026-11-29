/**
 * @file Platform.h
 * @brief Portability shims shared by every InteractiveTruss source file.
 *
 * The core is plain C++11 with no STL, heap, exceptions or RTTI so that the
 * same sources build for an 8-bit ATmega328P, a dual-core ESP32, a desktop
 * unit-test binary and WebAssembly.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_CORE_PLATFORM_H
#define ITRUSS_CORE_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

#define ITRUSS_VERSION_MAJOR 3
#define ITRUSS_VERSION_MINOR 0
#define ITRUSS_VERSION_PATCH 0
#define ITRUSS_VERSION_STRING "3.0.0"

/*
 * Flash-resident constants.
 *
 * Classic AVR is a Harvard machine: `const` data is copied into RAM at boot
 * unless it is explicitly placed in program memory, and an Uno only has 2 KB.
 * Every table and string literal in the core therefore goes through these
 * macros. On all other targets they collapse to ordinary const data.
 */
#if defined(__AVR__)
#include <avr/pgmspace.h>
#define ITRUSS_FLASH PROGMEM
#define ITRUSS_FLASH_U8(ptr) pgm_read_byte(ptr)
#define ITRUSS_FLASH_U16(ptr) pgm_read_word(ptr)
#define ITRUSS_FLASH_COPY(dst, src, size) memcpy_P((dst), (src), (size))
#define ITRUSS_STR(literal) PSTR(literal)
#else
#include <string.h>
#define ITRUSS_FLASH
#define ITRUSS_FLASH_U8(ptr) (*(const uint8_t*)(ptr))
#define ITRUSS_FLASH_U16(ptr) (*(const uint16_t*)(ptr))
#define ITRUSS_FLASH_COPY(dst, src, size) memcpy((dst), (src), (size))
#define ITRUSS_STR(literal) (literal)
#endif

/** Keeps a function out of line where inlining it into several callers would cost flash. */
#if defined(__GNUC__)
#define ITRUSS_NOINLINE __attribute__((noinline))
#else
#define ITRUSS_NOINLINE
#endif

namespace itruss {

/** Pointer to a string created with ITRUSS_STR(); read it with ITRUSS_FLASH_U8(). */
typedef const char* FlashString;

/** Index value meaning "no joint / member / sensor". */
static const uint8_t kNone = 0xFF;

/** Capacity value meaning "this member never snaps". */
static const float kNoLimit = 1.0e30f;

}  // namespace itruss

#endif  // ITRUSS_CORE_PLATFORM_H
