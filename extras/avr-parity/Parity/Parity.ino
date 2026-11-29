/*
 * Parity - prints a deterministic work-out of the library on the serial port.
 *
 * Not an example: run.py builds this for an ATmega2560, runs it in the simavr simulator and
 * compares the output with the same routine compiled for the desktop. It also runs on a real
 * Mega 2560 (115200 baud) if you want to check a physical board.
 */
#include <InteractiveTruss.h>
#include <avr/sleep.h>

#include "parity.h"

itruss::StreamPort port(Serial);

void setup() {
  Serial.begin(115200);
  parity::run(port);
  Serial.flush();
  // Sleeping with interrupts off tells the simulator that the program has finished.
  cli();
  sleep_enable();
  sleep_cpu();
}

void loop() {}
