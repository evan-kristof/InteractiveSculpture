/**
 * @file fakes.h
 * @brief Test doubles: pixel buffer, audio recorder, event log, text port, storage, and a
 *        behavioural model of the HX711 chip with its timing rules.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef ITRUSS_TESTS_FAKES_H
#define ITRUSS_TESTS_FAKES_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "InteractiveTruss.h"

namespace fakes {

// ---- pixels -------------------------------------------------------------------------------

struct PixelBuffer : itruss::PixelSink {
  std::vector<uint8_t> rgb;
  int shows = 0;
  int scaled = 0;

  explicit PixelBuffer(int pixels) : rgb((size_t)pixels * 3, 0) {}

  uint16_t pixelCount() const override { return (uint16_t)(rgb.size() / 3); }
  void setPixel(uint16_t i, uint8_t r, uint8_t g, uint8_t b) override {
    rgb[(size_t)i * 3] = r;
    rgb[(size_t)i * 3 + 1] = g;
    rgb[(size_t)i * 3 + 2] = b;
  }
  void clear() override { std::fill(rgb.begin(), rgb.end(), (uint8_t)0); }
  void scaleAll(uint8_t scale) override {
    ++scaled;
    for (uint8_t& v : rgb) v = (uint8_t)((v * scale) >> 8);
  }
  void show() override { ++shows; }

  int r(int i) const { return rgb[(size_t)i * 3]; }
  int g(int i) const { return rgb[(size_t)i * 3 + 1]; }
  int b(int i) const { return rgb[(size_t)i * 3 + 2]; }
  long sum(int first, int count) const {
    long total = 0;
    for (int i = first * 3; i < (first + count) * 3; ++i) total += rgb[(size_t)i];
    return total;
  }
  long sumChannel(int first, int count, int channel) const {
    long total = 0;
    for (int i = first; i < first + count; ++i) total += rgb[(size_t)i * 3 + (size_t)channel];
    return total;
  }
};

// ---- audio --------------------------------------------------------------------------------

struct AudioLog : itruss::AudioSink {
  struct Entry {
    uint8_t sound, intensity, place;
  };
  std::vector<Entry> played;
  int updates = 0;

  void play(uint8_t sound, uint8_t intensity, uint8_t place) override {
    played.push_back(Entry{sound, intensity, place});
  }
  void update(uint32_t) override { ++updates; }
  int count(uint8_t sound) const {
    int n = 0;
    for (const Entry& e : played) n += e.sound == sound ? 1 : 0;
    return n;
  }
};

// ---- events -------------------------------------------------------------------------------

struct EventLog : itruss::EventListener {
  struct Entry {
    uint8_t type, index, value;
    uint32_t at;
  };
  std::vector<Entry> events;

  void onEvent(const itruss::Event& event, uint32_t nowMs) override {
    events.push_back(Entry{event.type, event.index, event.value, nowMs});
  }
  int count(uint8_t type) const {
    int n = 0;
    for (const Entry& e : events) n += e.type == type ? 1 : 0;
    return n;
  }
  const Entry* first(uint8_t type) const {
    for (const Entry& e : events) {
      if (e.type == type) return &e;
    }
    return nullptr;
  }
};

// ---- text ---------------------------------------------------------------------------------

struct TextBuffer : itruss::TextPort {
  std::string out;
  std::string in;
  size_t readAt = 0;

  int readByte() override { return readAt < in.size() ? (uint8_t)in[readAt++] : -1; }
  void writeByte(uint8_t value) override { out.push_back((char)value); }
  void type(const std::string& text) { in += text; }
  std::string take() {
    std::string result = out;
    out.clear();
    return result;
  }
};

struct CharGrid : itruss::CharDisplay {
  char cells[2][21];
  uint8_t col = 0, row = 0;
  int writes = 0;

  CharGrid() {
    for (auto& line : cells) {
      for (char& c : line) c = ' ';
      line[20] = '\0';
    }
  }
  void setCursor(uint8_t column, uint8_t r) override {
    col = column;
    row = r;
  }
  void writeChar(char c) override {
    if (row < 2 && col < 20) cells[row][col] = c;
    ++col;
    ++writes;
  }
  std::string line(int r, int columns = 16) const { return std::string(cells[r], (size_t)columns); }
};

// ---- storage ------------------------------------------------------------------------------

struct MemoryStorage : itruss::Storage {
  std::vector<uint8_t> bytes = std::vector<uint8_t>(512, 0xFF);
  int writes = 0;
  int commits = 0;

  uint8_t readByte(uint16_t address) override { return bytes[address]; }
  void writeByte(uint16_t address, uint8_t value) override {
    bytes[address] = value;
    ++writes;
  }
  bool failCommit = false;  ///< a flash that refuses the write
  bool commit() override {
    ++commits;
    return !failCommit;
  }
};

struct ByteLog : itruss::ByteSink {
  std::vector<std::vector<uint8_t>> frames;
  void writeBytes(const uint8_t* data, uint8_t length) override {
    frames.emplace_back(data, data + length);
  }
};

struct ToneLog : itruss::ToneOutput {
  std::vector<uint16_t> tones;  // 0 = off
  uint16_t current = 0;
  void toneOn(uint16_t hertz) override {
    current = hertz;
    tones.push_back(hertz);
  }
  void toneOff() override {
    current = 0;
    tones.push_back(0);
  }
};

// ---- HX711 chip model + board ---------------------------------------------------------------

/**
 * Behavioural model of one HX711, following the datasheet:
 *   - a conversion completes every `periodUs`; DOUT then goes low until the result is read
 *   - each rising clock edge shifts out the next bit, MSB first
 *   - after 24 bits, 1..3 further pulses select the next gain; DOUT returns high
 *   - a clock pulse longer than 60 us powers the chip down
 * It also counts protocol violations so tests can assert that the driver never commits one.
 */
struct Hx711Chip {
  int32_t value = 0;          // what the "load cell" currently produces (24-bit signed)
  uint32_t periodUs = 100000; // 10 samples per second
  bool connected = true;
  int noise = 0;              // +/- counts of deterministic pseudo noise

  // observed behaviour
  int conversionsRead = 0;
  int lastPulseCount = 0;
  int clockedWhileBusy = 0;  // pulses received while a conversion was still running
  int longPulses = 0;        // clock held high for more than the 50 us the datasheet allows
  int shortPulses = 0;       // clock high for less than 1 us (the datasheet minimum is 0.2 us)
  int powerCycles = 0;       // times the chip was put to sleep (clock high > 60 us) and reset

  bool asleep(uint64_t nowUs) const { return clockHigh && nowUs - riseAt > 60; }

  bool dout(uint64_t nowUs) {
    service(nowUs);
    if (!connected) return true;  // pulled up by the board
    if (asleep(nowUs)) return true;
    if (shifting) return bitOut;
    return !ready;
  }

  void clockRise(uint64_t nowUs) {
    service(nowUs);
    riseAt = nowUs;
    clockHigh = true;
    if (!connected) return;
    if (!ready && !shifting) {
      ++clockedWhileBusy;
      return;
    }
    if (!shifting) {
      shifting = true;
      pulses = 0;
      shiftReg = (uint32_t)latched & 0x00FFFFFFu;
    }
    ++pulses;
    if (pulses <= 24) {
      bitOut = ((shiftReg >> (24 - pulses)) & 1u) != 0;
    } else {
      bitOut = true;  // DOUT returns high after the 25th pulse
    }
    lastEdgeAt = nowUs;
  }

  void clockFall(uint64_t nowUs) {
    if (!clockHigh) return;
    const uint64_t high = nowUs - riseAt;
    clockHigh = false;
    lastEdgeAt = nowUs;
    if (!connected) return;
    if (high < 1) ++shortPulses;
    if (high > 60) {
      // It went to sleep while the clock was high; this edge resets it.
      ++powerCycles;
      ready = false;
      shifting = false;
      nextReadyAt = nowUs + (uint64_t)periodUs * 4;  // settling time after a reset
    } else if (high > 50) {
      ++longPulses;
    }
  }

 private:
  void service(uint64_t nowUs) {
    // A read is over once the clock has rested low for a while after at least 25 pulses.
    if (shifting && !clockHigh && pulses >= 25 && nowUs - lastEdgeAt > 30) {
      shifting = false;
      ready = false;
      lastPulseCount = pulses;
      ++conversionsRead;
      nextReadyAt = nowUs + periodUs;
    }
    if (!ready && !shifting && nowUs >= nextReadyAt) {
      ready = true;
      ++sampleIndex;
      int jitter = 0;
      if (noise > 0) {
        const uint32_t h = (uint32_t)sampleIndex * 2654435761u;
        jitter = (int)((h >> 16) % (uint32_t)(2 * noise + 1)) - noise;
      }
      latched = value + jitter;
    }
  }

  bool ready = false;
  bool shifting = false;
  bool bitOut = true;
  bool clockHigh = false;
  int pulses = 0;
  int sampleIndex = 0;
  uint32_t shiftReg = 0;
  int32_t latched = 0;
  uint64_t nextReadyAt = 400000;  // first result 400 ms after power-up
  uint64_t riseAt = 0;
  uint64_t lastEdgeAt = 0;
};

/** A simulated board: pins wired to HX711 chips, a microsecond clock, a critical-section check. */
struct SimBoard : itruss::Hal {
  uint64_t nowUs = 0;
  uint32_t pinOpCostUs = 4;  // roughly what digitalWrite/digitalRead cost on a 16 MHz AVR
  std::map<uint8_t, std::vector<Hx711Chip*>> onClock;  // clock pin -> chips
  std::map<uint8_t, Hx711Chip*> onData;                // data pin  -> chip
  std::map<uint8_t, bool> level;
  int criticalDepth = 0;
  int maxCriticalUs = 0;
  uint64_t criticalSince = 0;
  int unbalancedCritical = 0;
  std::map<uint8_t, bool> pullUps;

  void attach(Hx711Chip& chip, uint8_t dataPin, uint8_t clockPin) {
    onData[dataPin] = &chip;
    onClock[clockPin].push_back(&chip);
  }
  uint32_t millis() const { return (uint32_t)(nowUs / 1000); }
  void advanceMs(uint32_t ms) { nowUs += (uint64_t)ms * 1000; }

  void pinOutput(uint8_t) override {}
  void pinInput(uint8_t pin, bool pullUp) override { pullUps[pin] = pullUp; }
  void pinWrite(uint8_t pin, bool high) override {
    nowUs += pinOpCostUs;
    const bool was = level[pin];
    level[pin] = high;
    auto found = onClock.find(pin);
    if (found == onClock.end() || was == high) return;
    for (Hx711Chip* chip : found->second) {
      if (high) {
        chip->clockRise(nowUs);
      } else {
        chip->clockFall(nowUs);
      }
    }
  }
  bool pinRead(uint8_t pin) override {
    nowUs += pinOpCostUs;
    auto found = onData.find(pin);
    if (found == onData.end()) return pullUps[pin];  // nothing connected
    return found->second->dout(nowUs);
  }
  void delayMicros(uint16_t microseconds) override { nowUs += microseconds; }
  void enterCritical() override {
    if (criticalDepth++ == 0) criticalSince = nowUs;
  }
  void exitCritical() override {
    if (criticalDepth == 0) {
      ++unbalancedCritical;
      return;
    }
    if (--criticalDepth == 0) {
      const int took = (int)(nowUs - criticalSince);
      if (took > maxCriticalUs) maxCriticalUs = took;
    }
  }
};

}  // namespace fakes

#endif  // ITRUSS_TESTS_FAKES_H
