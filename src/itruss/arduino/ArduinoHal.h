/**
 * @file ArduinoHal.h
 * @brief Board services implemented with the portable Arduino API.
 *
 * The portable Arduino API serves every board (AVR, megaAVR, SAMD, Renesas,
 * ESP32, ESP8266, RP2040, STM32, Teensy) with two exceptions, each behind its
 * own #if: a FreeRTOS critical section on the ESP32 family, and Timer 1 for
 * Buzzer<> on the classic AVR chips.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_ARDUINO_HAL_H
#define ITRUSS_ARDUINO_HAL_H

#if defined(ARDUINO)

#include <Arduino.h>

#include "../app/Text.h"
#include "../drivers/Hal.h"
#include "../drivers/ToneSequencer.h"

namespace itruss {

class ArduinoHal : public Hal {
 public:
  void pinOutput(uint8_t pin) { pinMode(pin, OUTPUT); }
  void pinInput(uint8_t pin, bool pullUp) { pinMode(pin, pullUp ? INPUT_PULLUP : INPUT); }
  void pinWrite(uint8_t pin, bool high) { digitalWrite(pin, high ? HIGH : LOW); }
  bool pinRead(uint8_t pin) { return digitalRead(pin) != LOW; }
  void delayMicros(uint16_t microseconds) { delayMicroseconds(microseconds); }
#if defined(ARDUINO_ARCH_ESP32)
  // A FreeRTOS critical section. noInterrupts() is not enough here: before version 2 of
  // the ESP32 core it did nothing at all, and the HX711 goes to sleep if its clock stays
  // high for 60 microseconds.
  void enterCritical() { portENTER_CRITICAL(lock()); }
  void exitCritical() { portEXIT_CRITICAL(lock()); }

 private:
  static portMUX_TYPE* lock() {
    static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    return &mux;
  }
#else
  void enterCritical() { noInterrupts(); }
  void exitCritical() { interrupts(); }
#endif
};

/** A pin driven by tone(): piezo buzzer, or a small speaker behind a transistor. */
class TonePin : public ToneOutput {
 public:
  explicit TonePin(uint8_t pin) : pin_(pin) {}
  void toneOn(uint16_t hertz) { tone(pin_, hertz); }
  void toneOff() { noTone(pin_); }

 private:
  uint8_t pin_;
};

/**
 * Sound effects on a buzzer pin chosen at run time, through tone().
 * @code
 *   itruss::BuzzerAudio buzzer(pin);
 *   sculpture.attachAudio(&buzzer);
 * @endcode
 * When the pin is known when the sketch is compiled, which is nearly always, use Buzzer<pin>.
 */
class BuzzerAudio : private TonePin, public ToneSequencer {
 public:
  explicit BuzzerAudio(uint8_t pin) : TonePin(pin), ToneSequencer(static_cast<TonePin&>(*this)) {}
};

// The pin of Timer 1's output A on the classic AVR boards (not on a Teensy 2.0, whose
// ATmega32U4 has its own pin numbering: there it is tone()).
#if !defined(ITRUSS_BUZZER_USE_TONE) && !defined(TEENSYDUINO)
#if defined(__AVR_ATmega328P__) || defined(__AVR_ATmega328__) || defined(__AVR_ATmega168__) || \
    defined(__AVR_ATmega168P__) || defined(__AVR_ATmega32U4__)
#define ITRUSS_TIMER1_PIN 9  /* Uno, Nano, Pro Mini, Leonardo, Micro */
#elif defined(__AVR_ATmega2560__) || defined(__AVR_ATmega1280__)
#define ITRUSS_TIMER1_PIN 11 /* Mega */
#endif
#endif

/** A tone source on a pin fixed at compile time: Timer 1 where it can, tone() elsewhere. */
template <uint8_t Pin>
class FixedTonePin : public ToneOutput {
 public:
  FixedTonePin() : savedA_(0), savedB_(0), playing_(false) {}

  void toneOn(uint16_t hertz) {
#if defined(ITRUSS_TIMER1_PIN)
    if (Pin == ITRUSS_TIMER1_PIN) {  // decided by the compiler: the other branch is not built
      timerOn(hertz);
      return;
    }
#endif
    tone(Pin, hertz);
  }

  void toneOff() {
#if defined(ITRUSS_TIMER1_PIN)
    if (Pin == ITRUSS_TIMER1_PIN) {
      timerOff();
      return;
    }
#endif
    noTone(Pin);
  }

 private:
#if defined(ITRUSS_TIMER1_PIN)
  // Fast PWM with OCR1A as TOP (mode 15), output A toggling at every TOP: a square wave of
  // F_CPU / (2 x 8 x (OCR1A + 1)) made entirely by the timer. OCR1A is double-buffered in
  // this mode, so the sweeps retune without a glitch.
  void timerOn(uint16_t hertz) {
    if (hertz == 0) {
      timerOff();
      return;
    }
    uint32_t period = (uint32_t)(F_CPU / 16UL) / hertz;
    if (period > 65536UL) period = 65536UL;
    if (period < 1UL) period = 1UL;
    if (playing_) {
      OCR1A = (uint16_t)(period - 1UL);
      return;
    }
    // Borrow the timer, remembering what it was doing (init() runs it as a PWM timer).
    savedA_ = TCCR1A;
    savedB_ = TCCR1B;
    digitalWrite(Pin, LOW);
    pinMode(Pin, OUTPUT);
    TCCR1B = 0;  // stopped, and in normal mode, where OCR1A is written at once
    TCCR1A = 0;
    OCR1A = (uint16_t)(period - 1UL);
    TCNT1 = 0;
    TCCR1A = (uint8_t)(_BV(COM1A0) | _BV(WGM11) | _BV(WGM10));
    TCCR1B = (uint8_t)(_BV(WGM13) | _BV(WGM12) | _BV(CS11));  // prescaler 8
    playing_ = true;
  }

  void timerOff() {
    if (!playing_) return;
    TCCR1B = 0;
    TCCR1A = savedA_;  // output A disconnected again: the pin goes back to LOW
    // The tone left the counter anywhere up to OCR1A; in the core's 8-bit PWM mode a count
    // above 255 would run on to 65535 first, and PWM on the timer's other pin would stall
    // for up to a quarter of a second.
    TCNT1 = 0;
    TCCR1B = savedB_;
    playing_ = false;
  }
#endif

  uint8_t savedA_;
  uint8_t savedB_;
  bool playing_;
};

/**
 * Sound effects on a buzzer pin, with the pin fixed when the sketch is compiled.
 * @code
 *   itruss::Buzzer<ITRUSS_PIN_BUZZER> buzzer;
 *   sculpture.attachAudio(&buzzer);
 * @endcode
 *
 * On an Uno, Nano, Pro Mini, Leonardo or Micro with the buzzer on pin 9, or on a Mega with it
 * on pin 11 (the board profiles' defaults), the 16-bit Timer 1 makes the tone by itself. No
 * interrupt routine is involved, so the tone stays clean while the LED strip is being
 * written (which holds interrupts off for 30 microseconds per LED), and the sketch is about
 * 1 to 1.5 KB smaller than with tone() (measured: 1044 bytes on an Uno, 1532 to 1534 on a Mega).
 * The timer is borrowed while a tone sounds and put back as it was afterwards; in the
 * meantime analogWrite() stops on the other pin the core drives from Timer 1: 10 on an Uno,
 * Nano or Leonardo, 12 on a Mega (the core runs the Mega's pin 13 from Timer 0). The Servo
 * library takes Timer 1 on an Uno, Nano or Leonardo, so it cannot be used alongside there
 * (on a Mega it uses Timer 5 first, and Timer 1 only for its 13th servo and up). To use
 * tone() instead (Timer 2, or Timer 3 on a Leonardo), define ITRUSS_BUZZER_USE_TONE before
 * including the library. On any other pin or board this is tone(), exactly like
 * BuzzerAudio.
 */
template <uint8_t Pin>
class Buzzer : private FixedTonePin<Pin>, public ToneSequencer {
 public:
  Buzzer() : FixedTonePin<Pin>(), ToneSequencer(static_cast<FixedTonePin<Pin>&>(*this)) {}
};

/** Any Arduino Stream (Serial, Serial1, SoftwareSerial, ...) as console port or byte sink. */
class StreamPort : public TextPort, public ByteSink {
 public:
  explicit StreamPort(Stream& stream) : stream_(stream), most_(0) {}
  int readByte() { return stream_.available() > 0 ? stream_.read() : -1; }
  void writeByte(uint8_t value) { stream_.write(value); }
  void writeBytes(const uint8_t* data, uint8_t length) { stream_.write(data, length); }
  /**
   * Room in the port's send buffer, or -1 for "cannot tell". Some streams have no buffer
   * to speak of and answer a fixed 0 or 1 (AVR SoftwareSerial, EspSoftwareSerial, the Pico
   * core's Serial1 and Serial2, whose answer is "the hardware FIFO has a free byte"). A
   * stream that has never reported room for a few dozen bytes is taken to be one of those,
   * and written to at once, as before telemetry was paced.
   */
  int writeRoom() {
    const int room = stream_.availableForWrite();
    if (room > most_) most_ = room;
    return most_ >= kUsefulRoom ? room : -1;
  }

 private:
  static const int kUsefulRoom = 32;  // more than the longest piece the console sends at once
  Stream& stream_;
  int most_;
};

/**
 * Debounced push button with short and long press.
 * Wire the button between the pin and GND (activeLow, uses the internal pull-up), or
 * between the pin and VCC with an external pull-down (activeLow = false, as on the 2021
 * build).
 */
class PushButton {
 public:
  enum Press { kNone = 0, kShort = 1, kLong = 2 };

  explicit PushButton(uint8_t pin, bool activeLow = true, uint16_t longPressMs = 1200)
      : changedAt_(0), pressedAt_(0), longPressMs_(longPressMs), pin_(pin),
        activeLow_(activeLow), stable_(false), raw_(false), reported_(false) {}

  void begin() { pinMode(pin_, activeLow_ ? INPUT_PULLUP : INPUT); }

  /** Call every loop() pass. Reports a short press on release and a long press while held. */
  Press update(uint32_t nowMs) {
    const bool pressed = (digitalRead(pin_) == LOW) == activeLow_;
    if (pressed != raw_) {
      raw_ = pressed;
      changedAt_ = nowMs;
    }
    if ((uint32_t)(nowMs - changedAt_) < (uint32_t)30) return kNone;  // still bouncing
    if (raw_ != stable_) {
      stable_ = raw_;
      if (stable_) {
        reported_ = false;
        pressedAt_ = nowMs;
      } else if (!reported_) {
        return kShort;
      }
    } else if (stable_ && !reported_ && (uint32_t)(nowMs - pressedAt_) >= longPressMs_) {
      reported_ = true;
      return kLong;
    }
    return kNone;
  }

 private:
  uint32_t changedAt_;
  uint32_t pressedAt_;
  uint16_t longPressMs_;
  uint8_t pin_;
  bool activeLow_;
  bool stable_;
  bool raw_;
  bool reported_;
};

}  // namespace itruss

#endif  // ARDUINO
#endif  // ITRUSS_ARDUINO_HAL_H
