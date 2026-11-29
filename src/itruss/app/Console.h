/**
 * @file Console.h
 * @brief Serial command line and telemetry stream.
 *
 * Open the serial monitor at 115200 baud and type `help`. The console is how
 * the sculpture is calibrated, tuned and debugged without re-flashing, and its
 * telemetry stream (one JSON object per line) is what a PC, a browser or a
 * data logger listens to. See docs/SERIAL_PROTOCOL.md.
 *
 * Member and load-cell numbers are 1-based on the console (M1 is member 0).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_APP_CONSOLE_H
#define ITRUSS_APP_CONSOLE_H

#include "../core/DemoPlayer.h"
#include "../core/LightEngine.h"
#include "../core/Platform.h"
#include "../core/SoundEngine.h"
#include "../core/Structure.h"
#include "../drivers/LoadCellArray.h"
#include "Settings.h"
#include "Text.h"

namespace itruss {

/** Everything the console can talk to. Only `structure` is required. */
struct ConsoleTargets {
  Structure* structure;
  LightEngine* lights;
  SoundEngine* sound;
  LoadCellArrayBase* cells;
  DemoPlayer* demo;
  Settings* settings;
  ConsoleTargets()
      : structure(nullptr), lights(nullptr), sound(nullptr), cells(nullptr), demo(nullptr),
        settings(nullptr) {}
};

class Console : public EventListener {
 public:
  Console(TextPort& port, const ConsoleTargets& targets);

  /** Print the banner and register for events. Call after the structure has begun. */
  void begin();

  /** Read pending input, run completed commands, emit telemetry. Never blocks. */
  void update(uint32_t nowMs);

  /** Telemetry period in ms; 0 switches the stream off (default). */
  void setStreamMs(uint16_t periodMs) { streamMs_ = periodMs; }
  uint16_t streamMs() const { return streamMs_; }

  /** Print the load cell readings a few times per second (the `watch` command). */
  void setWatch(bool on) { watch_ = on; }

  /** Run one command line as if it had been typed. */
  void execute(const char* line, uint32_t nowMs);

  void onEvent(const Event& event, uint32_t nowMs);

 private:
  void printHelp();
  void printStatus();
  void printStructure();
  void printWatch();
  void printTelemetry(uint32_t nowMs);
  void reply(FlashString message);
  SettingsTargets settingsTargets() const;

  TextWriter out_;
  TextPort& port_;
  ConsoleTargets targets_;
  uint32_t lastStream_;
  uint32_t lastWatch_;
  uint16_t streamMs_;
  uint8_t length_;
  bool watch_;
  char line_[40];
};

}  // namespace itruss

#endif  // ITRUSS_APP_CONSOLE_H
