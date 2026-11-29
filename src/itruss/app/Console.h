/**
 * @file Console.h
 * @brief Serial command line and telemetry stream.
 *
 * Open the serial monitor at 115200 baud and type `help`. The console is how
 * the sculpture is calibrated, tuned and debugged without re-flashing, and its
 * telemetry stream (one JSON object per line) is what a PC, a browser or a
 * data logger listens to. See docs/SERIAL_CONSOLE.md.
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

/**
 * Everything the console can talk to. Every pointer may be null; commands that need a
 * missing object say so (the Calibration example has load cells and settings, nothing else).
 */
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

  /**
   * Read pending input, run completed commands, emit telemetry. The telemetry stream never
   * waits for the port: a line goes out a piece at a time as the port's send buffer has room
   * (on ports that can tell, see TextPort::writeRoom()). Replies to commands and event
   * lines are written at once, and wait for the port if they have to.
   */
  void update(uint32_t nowMs);

  /**
   * Telemetry period in ms; 0 switches the stream off (default). Never faster than 20 ms,
   * and never faster than the port can send the lines: a new line starts only when the
   * previous one has gone.
   */
  void setStreamMs(uint16_t periodMs) {
    streamMs_ = (periodMs != 0 && periodMs < 20) ? (uint16_t)20 : periodMs;
  }
  uint16_t streamMs() const { return streamMs_; }

  /** Print the load cell readings a few times per second (the `watch` command). */
  void setWatch(bool on) { watch_ = on; }

  /** Run one command line as if it had been typed. */
  void execute(const char* line, uint32_t nowMs);

  /**
   * Finish a telemetry line that is half sent (waiting for the port if it has to). Call it
   * before the sketch prints anything of its own to the console's port, so that nothing
   * lands in the middle of a line.
   */
  void finishTelemetry() {
    if (part_ != 0) sendTelemetry(true);
  }

  void onEvent(const Event& event, uint32_t nowMs);

 private:
  void printHelp();
  void printStatus();
  void printStructure();
  void printWatch();
  bool sendTelemetry(bool all);
  void reply(FlashString message);
  SettingsTargets settingsTargets() const;

  TextWriter out_;
  TextPort& port_;
  ConsoleTargets targets_;
  uint32_t lastStream_;
  uint32_t lastWatch_;
  uint32_t lineAt_;  // time stamp of the telemetry line being sent
  uint16_t streamMs_;
  uint8_t length_;
  uint8_t part_;     // where the telemetry line being sent has got to; 0 = no line
  uint8_t item_;
  bool watch_;
  char line_[40];
};

}  // namespace itruss

#endif  // ITRUSS_APP_CONSOLE_H
