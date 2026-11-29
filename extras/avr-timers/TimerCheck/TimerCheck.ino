/*
 * TimerCheck - runs in the simavr simulator (extras/avr-timers/run.py) and checks the two
 * places where the Arduino glue reaches into an AVR's timers:
 *
 *   1. Buzzer<pin> on Timer 1's output pin: the tone comes out at the right pitch while
 *      interrupts are off the whole time (so the timer makes it, not an interrupt routine),
 *      and the timer is given back as it was found.
 *   2. NeoPixelSink on a Mega: millis() keeps time while a 230-LED strip, which holds
 *      interrupts off for 7 ms per frame, is written 50 times a second.
 *
 * It prints its findings on the serial port and then stops the simulated CPU.
 *
 * SPDX-License-Identifier: MIT
 */
#include <avr/sleep.h>
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>

using namespace itruss;

#if defined(__AVR_ATmega2560__)
const uint8_t kPin = 11;  // PB5 = OC1A
const uint8_t kBit = 5;
#else
const uint8_t kPin = 9;   // PB1 = OC1A
const uint8_t kBit = 1;
#endif

FixedTonePin<kPin> pinTone;

// Edges on the buzzer pin during `overflows` overflows of Timer 2 at clk/1024 (16.384 ms each
// at 16 MHz), counted with interrupts off the whole time.
long edges(uint8_t overflows) {
  noInterrupts();
  TCCR2A = 0;
  TCCR2B = 0;
  TCNT2 = 0;
  TIFR2 = _BV(TOV2);
  TCCR2B = _BV(CS22) | _BV(CS21) | _BV(CS20);
  long count = 0;
  uint8_t last = PINB & _BV(kBit);
  uint8_t seen = 0;
  while (seen < overflows) {
    const uint8_t now = PINB & _BV(kBit);
    if (now != last) {
      ++count;
      last = now;
    }
    if (TIFR2 & _BV(TOV2)) {
      TIFR2 = _BV(TOV2);
      ++seen;
    }
  }
  TCCR2B = 0;
  interrupts();
  return count;
}

void setup() {
  Serial.begin(115200);
  Serial.println(F("timercheck"));
  const uint8_t a = TCCR1A, b = TCCR1B;
  const uint16_t pitches[4] = {1000u, 440u, 5200u, 60u};
  for (uint8_t k = 0; k < 4; ++k) {
    const uint16_t hz = pitches[k];
    pinTone.toneOn(hz);
    const long n = edges(6);  // 98.304 ms
    Serial.print(F("tone "));
    Serial.print(hz);
    Serial.print(F(" Hz: "));
    Serial.print(n);
    Serial.print(F(" edges, expected "));
    Serial.println((long)(2.0 * hz * 0.098304 + 0.5));
  }
  pinTone.toneOff();
  Serial.print(F("timer 1 given back: "));
  Serial.println(TCCR1A == a && TCCR1B == b ? F("yes") : F("NO"));
  Serial.print(F("silent after: "));
  Serial.println(edges(2) == 0 ? F("yes") : F("NO"));

#if defined(__AVR_ATmega2560__)
  Adafruit_NeoPixel strip(230, 6, NEO_GRB + NEO_KHZ800);
  strip.begin();
  NeoPixelSink<Adafruit_NeoPixel> pixels(strip);
  // Timer 3 at clk/1024 as the reference clock: 64 us a tick.
  TCCR3A = 0;
  TCCR3B = 0;
  TCNT3 = 0;
  TCCR3B = _BV(CS32) | _BV(CS30);
  const uint32_t startMs = millis();
  for (uint8_t frame = 0; frame < 50; ++frame) {
    pixels.show();
    delayMicroseconds(13000);  // the rest of a 20 ms frame
  }
  const uint32_t realUs = (uint32_t)TCNT3 * 64u;
  const uint32_t clockMs = millis() - startMs;
  Serial.print(F("50 frames of 230 LEDs: real "));
  Serial.print(realUs / 1000u);
  Serial.print(F(" ms, millis() "));
  Serial.print(clockMs);
  Serial.println(F(" ms"));
#endif
  Serial.println(F("done"));
  Serial.flush();
  cli();  // simavr stops when the CPU sleeps with interrupts off
  sleep_enable();
  sleep_cpu();
}

void loop() {}
