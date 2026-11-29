/**
 * @file test_hardware.cpp
 * @brief Drivers and application helpers: load-cell channel, HX711 protocol (against a model
 *        of the chip and its timing rules), settings, console, LCD, and the whole chain from
 *        simulated load cells to pixels.
 * SPDX-License-Identifier: MIT
 */
#include <algorithm>
#include <string>
#include <vector>

#include "InteractiveTruss.h"
#include "fakes.h"
#include "mini_test.h"

using namespace itruss;

namespace {

/// Feed `count` samples around `counts` with a little noise (a real cell is never dead still).
uint32_t feed(LoadCell& cell, int32_t counts, int count, uint32_t now, int noise = 3) {
  for (int i = 0; i < count; ++i) {
    cell.addSample(counts + (i * 5 + 1) % (2 * noise + 1) - noise, now);
    now += 100;
  }
  return now;
}

bool contains(const std::string& haystack, const std::string& needle) {
  return haystack.find(needle) != std::string::npos;
}

}  // namespace

// ---- load cell channel -----------------------------------------------------------------------

TEST(loadcell_converts_counts_to_force) {
  LoadCell cell;
  cell.setCalibration(1000.0f, 500);
  CHECK(cell.valid());  // "no samples yet" is not a fault
  CHECK_NEAR(cell.force(), 0.0, 1e-6);
  feed(cell, 10500, 12, 0);
  CHECK(cell.valid());
  CHECK_NEAR(cell.force(), 10.0, 0.01);
  CHECK_EQ(cell.fault(), LoadCell::kFaultNone);
}

TEST(loadcell_ignores_a_single_wild_sample) {
  LoadCell cell;
  cell.setCalibration(1000.0f, 0);
  uint32_t now = feed(cell, 5000, 10, 0);
  cell.addSample(4000000, now);  // a glitch on a long cable
  CHECK_NEAR(cell.force(), 5.0, 0.02);
  feed(cell, 5000, 5, now + 100);
  CHECK_NEAR(cell.force(), 5.0, 0.02);
}

TEST(loadcell_smoothing_settles_quickly) {
  LoadCell cell;
  cell.setCalibration(1000.0f, 0);
  uint32_t now = feed(cell, 0, 10, 0);
  feed(cell, 10000, 6, now);  // step of 10 units; default smoothing 0.5 per sample
  CHECK(cell.force() > 9.0f && cell.force() < 10.05f);
  cell.setSmoothing(5.0f);  // out-of-range values are clamped, not trusted
  cell.setSmoothing(-1.0f);
  CHECK(cell.valid());
}

TEST(loadcell_tare_is_non_blocking_and_reports_completion_once) {
  LoadCell cell;
  cell.setCalibration(1000.0f, 0);
  uint32_t now = feed(cell, 123400, 6, 0);
  CHECK_NEAR(cell.force(), 123.4, 0.05);
  cell.tare(8);
  CHECK(cell.taring());
  now = feed(cell, 123400, 7, now);
  CHECK(cell.taring());
  CHECK(!cell.takeTareDone());
  CHECK_NEAR(cell.force(), 0.0, 1e-6);  // reads "no load" until the new zero is known
  CHECK(!cell.calibrate(5.0f));         // and cannot be calibrated meanwhile
  feed(cell, 123400, 1, now);
  CHECK(!cell.taring());
  CHECK(cell.takeTareDone());
  CHECK(!cell.takeTareDone());  // only once
  CHECK_NEAR(cell.zero(), 123400, 4);
  CHECK_NEAR(cell.force(), 0.0, 0.01);
}

TEST(loadcell_calibration_keeps_the_sign_convention) {
  LoadCell cell;
  uint32_t now = feed(cell, 2000, 6, 0);
  cell.tare(4);
  now = feed(cell, 2000, 4, now);

  CHECK(!cell.calibrate(1.0f));  // nothing on the cell: nothing to calibrate against
  CHECK(!cell.calibrate(0.0f));

  // The member is being SQUEEZED with 2.0 and the amplifier happens to count downwards.
  now = feed(cell, 2000 - 5000, 30, now);
  CHECK(cell.calibrate(-2.0f));
  CHECK_NEAR(cell.countsPerUnit(), 2500.0, 5.0);
  CHECK_NEAR(cell.force(), -2.0, 0.01);
  // The same member stretched now reads positive: no sign flip, unlike the 2021 routine.
  feed(cell, 2000 + 2500, 10, now);
  CHECK_NEAR(cell.force(), 1.0, 0.01);

  // A cell wired the other way round gets a negative scale and still reads correctly.
  LoadCell reversed;
  now = feed(reversed, 0, 6, 0);
  now = feed(reversed, 5000, 30, now);
  CHECK(reversed.calibrate(-2.0f));
  CHECK(reversed.countsPerUnit() < 0.0f);
  feed(reversed, -2500, 10, now);
  CHECK_NEAR(reversed.force(), 1.0, 0.01);

  // A scale of zero would divide by zero later: refused.
  reversed.setCalibration(0.0f, 0);
  CHECK(reversed.countsPerUnit() < 0.0f);
}

TEST(loadcell_detects_railed_frozen_and_missing_signals) {
  LoadCell cell;
  cell.setCalibration(1000.0f, 0);
  uint32_t now = feed(cell, 3000, 6, 0);
  CHECK(cell.valid());

  // Open bridge wire: the ADC sits on its positive rail.
  for (int i = 0; i < 3; ++i) cell.addSample(8388607, now += 100);
  CHECK(cell.valid());  // three in a row could still be a brutal overload
  cell.addSample(8388607, now += 100);
  CHECK(!cell.valid());
  CHECK_EQ(cell.fault(), LoadCell::kFaultRailed);
  CHECK_NEAR(cell.force(), 0.0, 1e-6);  // a faulted cell reports nothing, not garbage
  now = feed(cell, 3000, 3, now + 100);
  CHECK(cell.valid());

  // Amplifier with a stuck data line: the same code over and over.
  for (int i = 0; i < 20; ++i) cell.addSample(0, now += 100);
  CHECK_EQ(cell.fault(), LoadCell::kFaultFrozen);
  CHECK(!cell.valid());
  now = feed(cell, 3000, 3, now + 100);
  CHECK(cell.valid());

  // No data at all.
  cell.markMissing();
  CHECK_EQ(cell.fault(), LoadCell::kFaultMissing);
  CHECK(!cell.valid());
  feed(cell, 3000, 3, now + 100);
  CHECK(cell.valid());
  CHECK_NEAR(cell.force(), 3.0, 0.02);
}

TEST(loadcell_overload_flag_has_hysteresis) {
  LoadCell cell;
  cell.setCalibration(100.0f, 0);
  cell.setRatedCapacity(50.0f);
  uint32_t now = feed(cell, 4000, 8, 0);  // 40 = 80 % of the rating
  CHECK(!cell.overloaded());
  now = feed(cell, 4600, 8, now);  // 92 %
  CHECK(cell.overloaded());
  now = feed(cell, 4200, 8, now);  // 84 %: still flagged
  CHECK(cell.overloaded());
  now = feed(cell, 3800, 8, now);  // 76 %: released
  CHECK(!cell.overloaded());
  feed(cell, -4700, 8, now);  // compression counts as well
  CHECK(cell.overloaded());

  LoadCell unknown;  // no rating given: never alarms
  unknown.setCalibration(100.0f, 0);
  feed(unknown, 8000000, 8, 0, 50);
  CHECK(!unknown.overloaded());
}

TEST(loadcell_zero_tracking_removes_drift_but_never_a_real_load) {
  LoadCell cell;
  cell.setCalibration(1000.0f, 0);
  cell.setZeroTracking(0.05f, 1000);  // 0.05 units = 50 counts
  uint32_t now = feed(cell, 0, 6, 0);

  // Temperature drift: 40 counts over 60 seconds.
  for (int i = 0; i < 600; ++i) {
    cell.addSample(i * 40 / 600 + (i * 7) % 5 - 2, now);
    now += 100;
  }
  CHECK(cell.zero() > 25);                // the zero followed
  CHECK_NEAR(cell.force(), 0.0, 0.012);   // so the member stays dark

  // Somebody leans on it for a whole minute: that is load, not drift.
  const int32_t zeroBefore = cell.zero();
  for (int i = 0; i < 600; ++i) {
    cell.addSample(zeroBefore + 2000 + (i * 7) % 5 - 2, now);
    now += 100;
  }
  CHECK_EQ(cell.zero(), zeroBefore);
  CHECK_NEAR(cell.force(), 2.0, 0.01);

  // Tracking off (the default): the zero never moves by itself.
  LoadCell fixed;
  fixed.setCalibration(1000.0f, 0);
  now = feed(fixed, 30, 300, 0);
  CHECK_EQ(fixed.zero(), 0);
}

// ---- HX711 protocol ----------------------------------------------------------------------------

namespace {

struct BankRig {
  fakes::SimBoard board;
  std::vector<fakes::Hx711Chip> chips;
  std::vector<Hx711Channel> channels;
  Hx711Bank bank;

  /// sharedClock = true: all chips on clock pin 2. false: chip i on clock pin 20 + i.
  BankRig(int count, bool sharedClock)
      : chips((size_t)count), channels((size_t)count), bank(board, channels.data(), (uint8_t)count) {
    for (int i = 0; i < count; ++i) {
      channels[(size_t)i].dataPin = (uint8_t)(10 + i);
      channels[(size_t)i].clockPin = sharedClock ? (uint8_t)2 : (uint8_t)(20 + i);
      board.attach(chips[(size_t)i], channels[(size_t)i].dataPin, channels[(size_t)i].clockPin);
    }
  }
  /// Poll once per simulated millisecond; returns how many values arrived in total.
  int run(uint32_t ms) {
    int delivered = 0;
    for (uint32_t i = 0; i < ms; ++i) {
      delivered += bank.poll(board.millis());
      board.advanceMs(1);
    }
    return delivered;
  }
  int violations() const {
    int total = board.unbalancedCritical;
    for (const auto& chip : chips) total += chip.clockedWhileBusy + chip.longPulses + chip.shortPulses;
    return total;
  }
};

}  // namespace

TEST(hx711_reads_values_bit_for_bit) {
  BankRig rig(1, true);
  rig.bank.begin(128, 0);
  const int32_t values[] = {0, 1, -1, 123456, -123456, 8388607, -8388608, 0x2AAAAA, -0x2AAAAB};
  for (int32_t value : values) {
    rig.chips[0].value = value;
    rig.run(250);  // let a fresh conversion with this value come through
    while (rig.bank.takeFresh(0)) {}
    rig.run(150);
    CHECK(rig.bank.takeFresh(0));
    CHECK_EQ(rig.bank.raw(0), value);
  }
  CHECK(!rig.bank.takeFresh(0));  // each value is reported once
  CHECK_EQ(rig.violations(), 0);
}

TEST(hx711_selects_gain_with_the_number_of_extra_pulses) {
  const int gains[] = {128, 32, 64, 99};
  const int pulses[] = {25, 26, 27, 25};  // an unknown gain falls back to 128
  for (int i = 0; i < 4; ++i) {
    BankRig rig(1, true);
    rig.bank.begin((uint8_t)gains[i], 0);
    rig.run(700);
    CHECK(rig.chips[0].conversionsRead >= 2);
    CHECK_EQ(rig.chips[0].lastPulseCount, pulses[i]);
  }
}

TEST(hx711_never_waits_for_a_missing_amplifier) {
  BankRig rig(1, true);
  rig.chips[0].connected = false;
  rig.bank.begin(128, 0);
  CHECK_EQ(rig.bank.poll(0), 0);  // returns at once, where the 2021 driver hung forever
  CHECK_EQ(rig.run(500), 0);
  CHECK(!rig.bank.timedOut(0));   // not yet
  rig.run(200);
  CHECK(rig.bank.timedOut(0));    // 600 ms without data
  CHECK(!rig.bank.takeFresh(0));
  // The pull-up on the data line is what makes "unplugged" read as "not ready".
  CHECK(rig.board.pullUps[10]);

  // Plug it in: it recovers by itself.
  rig.chips[0].connected = true;
  rig.chips[0].value = 4242;
  rig.run(600);
  CHECK(!rig.bank.timedOut(0));
  CHECK(rig.bank.takeFresh(0));
  CHECK_EQ(rig.bank.raw(0), 4242);
}

TEST(hx711_shared_clock_reads_all_amplifiers_together) {
  BankRig rig(6, true);
  for (int i = 0; i < 6; ++i) rig.chips[(size_t)i].value = (i - 3) * 100000 + i;
  rig.bank.begin(128, 0);
  const int delivered = rig.run(2000);
  CHECK(delivered >= 6 * 14);  // 10 samples per second each, after 0.4 s of settling
  for (int i = 0; i < 6; ++i) {
    CHECK(rig.bank.takeFresh((uint8_t)i));
    CHECK_EQ(rig.bank.raw((uint8_t)i), (i - 3) * 100000 + i);
    CHECK_EQ(rig.chips[(size_t)i].conversionsRead, rig.chips[0].conversionsRead);
  }
  CHECK_EQ(rig.violations(), 0);
}

TEST(hx711_shared_clock_waits_for_slower_amplifiers) {
  // Internal oscillators differ by a few percent from chip to chip.
  BankRig rig(3, true);
  rig.chips[0].periodUs = 97000;
  rig.chips[1].periodUs = 100000;
  rig.chips[2].periodUs = 104000;
  for (auto& chip : rig.chips) chip.value = 777;
  rig.bank.begin(128, 0);
  rig.run(5000);
  for (auto& chip : rig.chips) {
    CHECK(chip.conversionsRead >= 40);
    CHECK_EQ(chip.clockedWhileBusy, 0);  // nobody was clocked in mid-conversion
  }
  CHECK_EQ(rig.violations(), 0);
}

TEST(hx711_dead_amplifier_does_not_stall_its_neighbours) {
  BankRig rig(3, true);
  rig.chips[1].connected = false;
  rig.chips[0].value = 111;
  rig.chips[2].value = -333;
  rig.bank.begin(128, 0);
  rig.run(3000);
  CHECK(rig.bank.timedOut(1));
  CHECK(!rig.bank.timedOut(0));
  CHECK(!rig.bank.timedOut(2));
  CHECK(rig.chips[0].conversionsRead >= 15);  // the others run at close to full rate
  CHECK(rig.chips[2].conversionsRead >= 15);
  CHECK_EQ(rig.bank.raw(0), 111);
  CHECK_EQ(rig.bank.raw(2), -333);
  CHECK_EQ(rig.chips[0].clockedWhileBusy + rig.chips[2].clockedWhileBusy, 0);
}

TEST(hx711_separate_clock_pins_as_wired_in_2021) {
  BankRig rig(3, false);
  rig.chips[0].value = 10;
  rig.chips[1].value = 20;
  rig.chips[2].value = 30;
  rig.chips[1].periodUs = 12500;  // one amplifier strapped for 80 samples per second
  rig.bank.begin(128, 0);
  rig.run(2000);
  CHECK_EQ(rig.bank.raw(0), 10);
  CHECK_EQ(rig.bank.raw(1), 20);
  CHECK_EQ(rig.bank.raw(2), 30);
  // Independent clocks: the fast one is not held back by the slow ones.
  CHECK(rig.chips[1].conversionsRead > 4 * rig.chips[0].conversionsRead);
  CHECK_EQ(rig.violations(), 0);
}

TEST(hx711_timing_holds_on_slow_and_fast_processors) {
  // Cost of one digitalWrite/digitalRead in microseconds: a 16 MHz AVR needs about 4,
  // a 240 MHz ESP32 well under 1.
  const uint32_t costs[] = {4, 1, 0};
  for (uint32_t cost : costs) {
    BankRig rig(6, true);
    rig.board.pinOpCostUs = cost;
    for (auto& chip : rig.chips) chip.value = -5;
    rig.bank.begin(128, 0);
    rig.run(1500);
    CHECK(rig.chips[0].conversionsRead >= 8);
    CHECK_EQ(rig.violations(), 0);       // never too long (50 us), never too short (0.2 us)
    CHECK(rig.board.maxCriticalUs <= 10);  // interrupts are off for a few microseconds only
    CHECK_EQ(rig.board.criticalDepth, 0);
    CHECK_EQ(rig.bank.raw(5), -5);
  }
}

TEST(hx711_power_down_and_up) {
  BankRig rig(2, true);
  rig.chips[0].value = 5;
  rig.chips[1].value = 6;
  rig.bank.begin(128, 0);
  rig.run(800);
  CHECK(rig.chips[0].conversionsRead > 0);

  rig.bank.powerDown();
  CHECK(rig.chips[0].asleep(rig.board.nowUs));
  CHECK(rig.chips[1].asleep(rig.board.nowUs));
  const int before = rig.chips[0].conversionsRead;
  CHECK_EQ(rig.run(500), 0);
  CHECK_EQ(rig.chips[0].conversionsRead, before);

  rig.bank.powerUp(rig.board.millis());
  CHECK_EQ(rig.chips[0].powerCycles, 1);
  rig.run(900);  // settling time, then data again
  CHECK(rig.chips[0].conversionsRead > before);
  CHECK(!rig.bank.timedOut(0));
  CHECK_EQ(rig.bank.raw(1), 6);
}

// ---- load cell array ---------------------------------------------------------------------------

TEST(loadcell_array_turns_chips_into_forces_and_announces_tare) {
  fakes::SimBoard board;
  fakes::Hx711Chip chips[3];
  const uint8_t dataPins[3] = {3, 4, 5};
  for (int i = 0; i < 3; ++i) {
    chips[i].noise = 20;
    board.attach(chips[i], dataPins[i], 2);
  }
  chips[2].connected = false;  // the third cell was never plugged in (as on the 2021 build)

  LoadCellArray<3> cells(board, 2, dataPins);
  DirectSculpture<3> sculpture;
  fakes::EventLog log;
  sculpture.structure().addListener(&log);
  sculpture.begin(0);
  cells.reportTo(&sculpture.structure());
  cells.begin(0);
  cells.setCalibrationAll(1000.0f);
  CHECK_EQ(cells.count(), 3);

  chips[0].value = 84000;   // large offsets, as real cells have
  chips[1].value = -12000;
  cells.tareAll();
  CHECK(cells.taring());
  for (uint32_t t = 0; t < 3000; ++t) {
    cells.poll(board.millis());
    board.advanceMs(1);
  }
  CHECK(!cells.taring());  // finished although cell 3 never answered
  CHECK_EQ(log.count(kEventTare), 1);

  float force = 99.0f;
  CHECK(cells.read(0, force));
  CHECK_NEAR(force, 0.0, 0.03);
  CHECK(cells.read(1, force));
  CHECK(!cells.read(2, force));  // no signal
  CHECK(!cells.read(7, force));  // no such cell
  CHECK_EQ(cells.cell(2).fault(), LoadCell::kFaultMissing);

  // 5 units of tension on cell 1, 2 of compression on cell 2.
  chips[0].value = 84000 + 5000;
  chips[1].value = -12000 - 2000;
  for (uint32_t t = 0; t < 1500; ++t) {
    cells.poll(board.millis());
    board.advanceMs(1);
  }
  cells.read(0, force);
  CHECK_NEAR(force, 5.0, 0.04);
  cells.read(1, force);
  CHECK_NEAR(force, -2.0, 0.04);

  CHECK(cells.calibrate(0, 10.0f, board.millis()));  // "that was really 10"
  CHECK_EQ(log.count(kEventCalibrated), 1);
  CHECK_NEAR(cells.cell(0).countsPerUnit(), 500.0, 5.0);
  CHECK(!cells.calibrate(2, 10.0f, board.millis()));  // dead cell
  CHECK(!cells.overloaded());
  cells.setRatedCapacityAll(10.0f);
  for (uint32_t t = 0; t < 300; ++t) {
    cells.poll(board.millis());
    board.advanceMs(1);
  }
  CHECK(cells.overloaded());  // cell 1 is at 100 % of that rating
}

// ---- settings ------------------------------------------------------------------------------

namespace {

struct SettingsRig {
  fakes::SimBoard board;
  const uint8_t pins[3] = {3, 4, 5};
  LoadCellArray<3> cells{board, 2, pins};
  Sculpture<3, 3, 2, 3> sculpture;

  SettingsTargets targets() {
    SettingsTargets t;
    t.structure = &sculpture.structure();
    t.lights = &sculpture.lights();
    t.sound = &sculpture.sound();
    t.cells = &cells;
    return t;
  }
};

}  // namespace

TEST(settings_round_trip) {
  fakes::MemoryStorage eeprom;
  {
    SettingsRig a;
    a.cells.cell(0).setCalibration(27470.5f, 123456);
    a.cells.cell(1).setCalibration(-19470.25f, -654321);
    a.cells.cell(2).setCalibration(1.0f, 0);
    a.sculpture.lights().setPalette((uint8_t)kPaletteNeon);
    a.sculpture.lights().config().brightness = 77;
    a.sculpture.lights().config().maxMilliamps = 2500;
    a.sculpture.lights().config().flow = false;
    a.sculpture.behavior().snapEnabled = false;
    a.sculpture.sound().config().enabled = false;
    a.sculpture.sound().config().creakDensity = 200;
    Settings settings(eeprom);
    settings.save(a.targets());
    CHECK_EQ(eeprom.commits, 1);
  }
  SettingsRig b;
  Settings settings(eeprom);
  CHECK(settings.load(b.targets()));
  CHECK_NEAR(b.cells.cell(0).countsPerUnit(), 27470.5, 1e-3);
  CHECK_EQ(b.cells.cell(0).zero(), 123456);
  CHECK_NEAR(b.cells.cell(1).countsPerUnit(), -19470.25, 1e-3);
  CHECK_EQ(b.cells.cell(1).zero(), -654321);
  CHECK_EQ(b.sculpture.lights().paletteId(), kPaletteNeon);
  CHECK_EQ(b.sculpture.lights().config().brightness, 77);
  CHECK_EQ(b.sculpture.lights().config().maxMilliamps, 2500);
  CHECK(!b.sculpture.lights().config().flow);
  CHECK(b.sculpture.lights().config().attract);
  CHECK(!b.sculpture.behavior().snapEnabled);
  CHECK(!b.sculpture.sound().config().enabled);
  CHECK_EQ(b.sculpture.sound().config().creakDensity, 200);
}

TEST(settings_refuse_blank_corrupt_or_foreign_data) {
  fakes::MemoryStorage eeprom;
  SettingsRig rig;
  Settings settings(eeprom);
  rig.cells.cell(0).setCalibration(555.0f, 5);

  CHECK(!settings.load(rig.targets()));  // factory-fresh EEPROM (all 0xFF)
  CHECK_NEAR(rig.cells.cell(0).countsPerUnit(), 555.0, 1e-6);  // nothing was touched

  settings.save(rig.targets());
  CHECK(settings.load(rig.targets()));

  // One flipped bit anywhere in the record is caught by the CRC.
  for (uint16_t address = 0; address < Settings::size(3); ++address) {
    eeprom.bytes[address] ^= 0x10;
    rig.cells.cell(0).setCalibration(555.0f, 5);
    CHECK(!settings.load(rig.targets()));
    CHECK_NEAR(rig.cells.cell(0).countsPerUnit(), 555.0, 1e-6);
    eeprom.bytes[address] ^= 0x10;
  }
  CHECK(settings.load(rig.targets()));

  // A record saved for a sculpture with a different number of cells is not applied.
  fakes::SimBoard board;
  const uint8_t pins[2] = {3, 4};
  LoadCellArray<2> twoCells(board, 2, pins);
  SettingsTargets other = rig.targets();
  other.cells = &twoCells;
  CHECK(!settings.load(other));

  settings.erase();
  CHECK(!settings.load(rig.targets()));
}

TEST(settings_spare_the_eeprom) {
  fakes::MemoryStorage eeprom;
  SettingsRig rig;
  Settings settings(eeprom, 100);  // somewhere in the middle of the EEPROM
  settings.save(rig.targets());
  const int first = eeprom.writes;
  // Every byte of the record, bar the odd one that already held the right value.
  CHECK(first <= (int)Settings::size(3) && first >= (int)Settings::size(3) - 3);
  CHECK_EQ(eeprom.bytes[99], 0xFF);                              // nothing before the base
  CHECK_EQ(eeprom.bytes[(size_t)(100 + Settings::size(3))], 0xFF);  // nothing after the record

  settings.save(rig.targets());
  CHECK_EQ(eeprom.writes, first);  // nothing changed, nothing written

  rig.sculpture.lights().config().brightness = 10;
  settings.save(rig.targets());
  CHECK_EQ(eeprom.writes, first + 3);  // the changed byte and the two CRC bytes
  CHECK(Settings(eeprom, 100).load(rig.targets()));
}

// ---- console ------------------------------------------------------------------------------

namespace {

struct ConsoleRig {
  fakes::SimBoard board;
  fakes::Hx711Chip chips[3];
  const uint8_t pins[3] = {3, 4, 5};
  LoadCellArray<3> cells{board, 2, pins};
  Sculpture<3, 3, 2, 3> sculpture;
  Demo<2> demo;
  fakes::MemoryStorage eeprom;
  Settings settings{eeprom};
  fakes::TextBuffer port;
  Console console;
  uint32_t now = 0;

  static ConsoleTargets makeTargets(ConsoleRig* self) {
    ConsoleTargets t;
    t.structure = &self->sculpture.structure();
    t.lights = &self->sculpture.lights();
    t.sound = &self->sculpture.sound();
    t.cells = &self->cells;
    t.demo = &self->demo;
    t.settings = &self->settings;
    return t;
  }

  ConsoleRig() : console(port, makeTargets(this)) {
    for (int i = 0; i < 3; ++i) {
      chips[i].noise = 10;
      board.attach(chips[i], pins[i], 2);
    }
    presets::equilateralTriangle(sculpture.truss(), 0.5f);
    sculpture.truss().setCapacityAll(20.0f, 10.0f);
    sculpture.addMemberSensor(0);
    sculpture.addMemberSensor(1);
    sculpture.addMemberSensor(2);
    sculpture.attachSensors(&cells);
    cells.begin(0);
    cells.setCalibrationAll(1000.0f);
    sculpture.begin(0);
    console.begin();
    run(1000);
    port.take();
  }
  void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; ++i) {
      demo.update(sculpture.structure(), board.millis());
      sculpture.update(board.millis());
      console.update(board.millis());
      board.advanceMs(1);
    }
  }
  std::string command(const std::string& line) {
    port.take();
    port.type(line + "\n");
    run(5);
    return port.take();
  }
};

}  // namespace

TEST(console_banner_help_and_unknown_commands) {
  ConsoleRig rig;
  rig.console.begin();
  const std::string banner = rig.port.take();
  CHECK(contains(banner, "Interactive Truss 3.0.0"));
  CHECK(contains(banner, "members 3"));
  CHECK(contains(banner, "ok"));

  const std::string help = rig.command("help");
  for (const char* word : {"status", "stream", "tare", "cal", "limit", "snap", "break", "heal",
                           "palette", "bright", "power", "sound", "demo", "save", "watch"}) {
    CHECK(contains(help, word));
  }
  CHECK(contains(rig.command("?"), "tare"));
  CHECK(contains(rig.command("frobnicate"), "unknown command"));
  CHECK(rig.command("").empty());  // an empty line is not a command
}

TEST(console_reports_configuration_errors_in_words) {
  Sculpture<3, 3, 2, 2> broken;
  presets::equilateralTriangle(broken.truss(), 0.5f);
  broken.truss().setFixity(0, kFree);
  broken.begin(0);
  fakes::TextBuffer port;
  ConsoleTargets targets;
  targets.structure = &broken.structure();
  Console console(port, targets);
  console.begin();
  CHECK(contains(port.out, "mechanism"));
}

TEST(console_tare_and_calibrate) {
  ConsoleRig rig;
  rig.chips[0].value = 50000;
  rig.run(600);
  CHECK(contains(rig.command("tare"), "taring"));
  rig.run(1500);
  CHECK_NEAR(rig.cells.cell(0).force(), 0.0, 0.05);

  rig.chips[1].value = -6000;  // the right rafter is squeezed by a known 3.0
  rig.run(1000);
  CHECK(contains(rig.command("cal 2 -3.0"), "cell 2 scale "));
  CHECK_NEAR(rig.cells.cell(1).countsPerUnit(), 2000.0, 20.0);  // 6000 counts / 3.0

  CHECK(contains(rig.command("cal 9 1"), "usage"));
  CHECK(contains(rig.command("cal 2"), "usage"));
  CHECK(contains(rig.command("cal 3 5"), "too close to zero"));  // nothing on cell 3

  CHECK(contains(rig.command("scale 3 1234.5"), "ok"));
  CHECK_NEAR(rig.cells.cell(2).countsPerUnit(), 1234.5, 0.01);
  CHECK(contains(rig.command("scale 3 0"), "usage"));  // zero would divide by zero
}

TEST(console_structure_commands) {
  ConsoleRig rig;
  CHECK(contains(rig.command("limit 30 12"), "ok"));
  CHECK_NEAR(rig.sculpture.truss().member(1).tensionCapacity, 30.0, 1e-6);
  CHECK_NEAR(rig.sculpture.truss().member(1).compressionCapacity, 12.0, 1e-6);
  rig.command("limit 25");
  CHECK_NEAR(rig.sculpture.truss().member(2).compressionCapacity, 25.0, 1e-6);
  CHECK(contains(rig.command("limit -1"), "usage"));

  CHECK(contains(rig.command("snap off"), "snap off"));
  CHECK(!rig.sculpture.behavior().snapEnabled);
  CHECK(contains(rig.command("snap"), "snap off"));  // no argument: just report
  CHECK(contains(rig.command("snap on"), "snap on"));

  CHECK(contains(rig.command("break 2"), "snap!"));
  rig.run(50);
  CHECK(rig.sculpture.structure().broken(1));  // console numbers are 1-based
  CHECK_EQ(rig.sculpture.structure().state(), kStateCollapsed);
  const std::string status = rig.command("status");
  CHECK(contains(status, "state collapsed"));
  CHECK(contains(status, "M2 RUPTURED") || contains(status, "M2 BUCKLED"));
  CHECK(contains(status, "cell 1 raw"));
  CHECK(contains(rig.command("break 99"), "usage"));

  rig.command("heal");
  rig.run(20);
  CHECK_EQ(rig.sculpture.structure().state(), kStateHealing);
}

TEST(console_light_and_sound_commands) {
  ConsoleRig rig;
  CHECK(contains(rig.command("palette 1"), "palette 1"));
  CHECK_EQ(rig.sculpture.lights().paletteId(), 1);
  CHECK(contains(rig.command("palette 9"), "palette 1"));  // out of range: unchanged
  CHECK(contains(rig.command("bright 100"), "bright 100"));
  CHECK_EQ(rig.sculpture.lights().config().brightness, 100);
  rig.command("bright 999");
  CHECK_EQ(rig.sculpture.lights().config().brightness, 100);
  CHECK(contains(rig.command("power 1500"), "power 1500 mA"));
  CHECK_EQ(rig.sculpture.lights().config().maxMilliamps, 1500);
  CHECK(contains(rig.command("sound off"), "sound off"));
  CHECK(!rig.sculpture.sound().config().enabled);
  CHECK(contains(rig.command("SOUND ON"), "sound on"));  // case does not matter
}

TEST(console_settings_and_demo_commands) {
  ConsoleRig rig;
  rig.command("bright 42");
  CHECK(contains(rig.command("save"), "saved"));
  rig.command("bright 200");
  CHECK(contains(rig.command("load"), "loaded"));
  CHECK_EQ(rig.sculpture.lights().config().brightness, 42);
  rig.command("wipe");
  CHECK(contains(rig.command("load"), "nothing valid"));

  CHECK(contains(rig.command("demo on"), "demo on"));
  CHECK(rig.demo.running());
  rig.run(3000);
  CHECK(rig.sculpture.structure().peakUtilization() > 0.2f);  // the script is pushing
  CHECK(contains(rig.command("demo off"), "demo off"));
  CHECK(!rig.demo.running());

  // Without a settings store the console says so instead of pretending.
  fakes::TextBuffer port;
  ConsoleTargets bare;
  bare.structure = &rig.sculpture.structure();
  Console console(port, bare);
  console.execute("save", 0);
  CHECK(contains(port.out, "no settings store"));
  port.take();
  console.execute("tare", 0);
  CHECK(contains(port.out, "no load cells"));
  port.take();
  console.execute("demo on", 0);
  CHECK(contains(port.out, "no demo player"));
}

TEST(console_telemetry_stream_is_one_json_object_per_line) {
  ConsoleRig rig;
  rig.chips[1].value = -4000;
  rig.chips[2].value = -4000;
  rig.chips[0].value = 2000;
  rig.run(1000);
  CHECK(contains(rig.command("stream 100"), "stream 100 ms"));
  rig.port.take();
  rig.run(1000);
  const std::string out = rig.port.take();
  int lines = 0;
  size_t start = 0;
  while (true) {
    const size_t end = out.find("\r\n", start);
    if (end == std::string::npos) break;
    const std::string line = out.substr(start, end - start);
    start = end + 2;
    if (line.empty()) continue;
    ++lines;
    CHECK(line.front() == '{' && line.back() == '}');
    if (contains(line, "\"e\":")) continue;  // an event line
    for (const char* key : {"\"t\":", "\"s\":", "\"a\":", "\"L\":[", "\"F\":[", "\"U\":[", "\"P\":["}) {
      CHECK(contains(line, key));
    }
    // Three members: two commas inside each member array.
    const size_t f = line.find("\"F\":[") + 5;
    const std::string forces = line.substr(f, line.find(']', f) - f);
    CHECK_EQ(std::count(forces.begin(), forces.end(), ','), 2);
    CHECK(contains(forces, "-"));  // the rafters are in compression
  }
  CHECK(lines >= 9 && lines <= 12);  // ten per second

  // Events are streamed as they happen.
  std::string events = rig.command("break 1");
  rig.run(50);
  events += rig.port.take();
  CHECK(contains(events, "\"e\":\"snap\",\"i\":0"));
  CHECK(contains(events, "\"e\":\"collapse\""));

  CHECK(contains(rig.command("stream 0"), "stream 0 ms"));
  rig.port.take();
  rig.run(500);
  CHECK(rig.port.take().empty());
  rig.command("stream 5");  // too fast for a serial line: limited to 50 Hz
  CHECK_EQ(rig.console.streamMs(), 20);
}

TEST(console_watch_prints_live_cell_readings) {
  ConsoleRig rig;
  rig.chips[0].value = 2500;
  rig.chips[2].connected = false;
  rig.run(1500);
  CHECK(contains(rig.command("watch on"), "watch on"));
  rig.port.take();
  rig.run(1000);
  const std::string out = rig.port.take();
  CHECK(contains(out, "1:+2.5"));
  CHECK(contains(out, "3:FAULT"));
  CHECK(contains(rig.command("watch"), "watch off"));  // toggles
}

TEST(console_input_editing_and_overlong_lines) {
  ConsoleRig rig;
  rig.port.take();
  rig.port.type("bright 5\b7\r\n");  // backspace corrects the 5 to a 7
  rig.run(5);
  CHECK_EQ(rig.sculpture.lights().config().brightness, 7);

  rig.port.type(std::string(500, 'x') + "\n");  // must not overflow the line buffer
  rig.run(600);
  CHECK(contains(rig.port.take(), "unknown command"));
  CHECK(contains(rig.command("bright 9"), "bright 9"));  // and the console still works
}

// ---- LCD ----------------------------------------------------------------------------------

TEST(lcd_shows_members_in_the_classic_format) {
  DirectSculpture<2> s;
  fakes::CharGrid grid;
  StatusDisplay display(grid, 16);
  s.setCapacityAll(20.0f, 12.0f);
  s.behavior().smoothingMs = 0;
  s.begin(0);

  display.update(s.structure(), 0);
  CHECK(grid.line(0) == "Truss sculpture ");
  CHECK(grid.line(1) == "push or pull me!");

  s.structure().setSensor(0, 12.34f);
  s.structure().setSensor(1, -5.5f);
  s.update(10);
  s.update(20);
  display.update(s.structure(), 300);
  CHECK(grid.line(0) == "M01 T 12.3lb 62%");
  CHECK(grid.line(1) == "M02 C  5.5lb 46%");

  display.setUnit('k', 'g');
  display.update(s.structure(), 600);
  CHECK(grid.line(0) == "M01 T 12.3kg 62%");
}

TEST(lcd_only_rewrites_what_changed_and_respects_its_refresh_rate) {
  DirectSculpture<2> s;
  fakes::CharGrid grid;
  StatusDisplay display(grid, 16);
  s.setCapacityAll(20.0f, 12.0f);
  s.behavior().smoothingMs = 0;
  s.begin(0);
  s.structure().setSensor(0, 12.34f);
  s.update(10);
  s.update(20);
  display.update(s.structure(), 0);
  CHECK_EQ(grid.writes, 32);  // first draw: every character

  display.update(s.structure(), 100);  // too soon
  CHECK_EQ(grid.writes, 32);
  display.update(s.structure(), 300);  // due, but nothing changed
  CHECK_EQ(grid.writes, 32);

  s.structure().setSensor(0, 12.44f);  // "12.3" becomes "12.4"
  s.update(310);
  display.update(s.structure(), 600);
  CHECK_EQ(grid.writes, 33);  // one character
  CHECK(grid.line(0) == "M01 T 12.4lb 62%");
}

TEST(lcd_states_and_the_two_busiest_members) {
  Sculpture<12, 23, 5, 5> s;
  fakes::CharGrid grid;
  StatusDisplay display(grid, 20);
  presets::pratt(s.truss(), 6, 1.0f, 1.0f, true);
  s.truss().setCapacityAll(100.0f, 100.0f);
  s.truss().setCapacity(18, 5.0f, 5.0f);
  s.truss().setCapacity(21, 100.0f, 8.0f);
  s.behavior().smoothingMs = 0;
  s.begin(0);

  const float gentle[5] = {0, 0, 6.0f, 0, 0};
  uint32_t now = 0;
  for (; now < 2000; now += 10) {
    s.structure().injectLoads(gentle);
    s.update(now);
    display.update(s.structure(), now);
  }
  // Members 19 and 22 (the two weak diagonals) are the busiest.
  CHECK(grid.line(0, 20).substr(0, 3) == "M19");
  CHECK(grid.line(1, 20).substr(0, 3) == "M22");
  CHECK(grid.line(0, 20).substr(4, 1) == "T");
  CHECK(grid.line(1, 20).substr(4, 1) == "C");

  const float heavy[5] = {0, 0, 14.0f, 0, 0};
  for (; now < 2200; now += 10) {
    s.structure().injectLoads(heavy);
    s.update(now);
  }
  for (; now < 3600; now += 10) {
    s.structure().injectLoads(gentle);  // back off before the partner goes too
    s.update(now);
    display.update(s.structure(), now);
  }
  CHECK(grid.line(0, 20) == "M19 * SNAPPED *     ");  // it was in tension

  for (; now < 4200; now += 10) {
    s.structure().injectLoads(heavy);
    s.update(now);
    display.update(s.structure(), now);
  }
  CHECK(grid.line(0, 20) == "** COLLAPSE **      ");
  CHECK(grid.line(1, 20) == "let go to reset     ");

  s.structure().setAlarm(true);
  s.update(now);
  display.update(s.structure(), now + 300);
  CHECK(grid.line(0, 20) == "!! TOO MUCH !!      ");
}

TEST(lcd_tells_a_buckled_member_from_a_snapped_one) {
  DirectSculpture<3> s;
  fakes::CharGrid grid;
  StatusDisplay display(grid, 16);
  s.setCapacityAll(10.0f, 10.0f);
  s.begin(0);
  uint32_t now = 0;
  for (; now < 1500; now += 10) {
    s.structure().setSensor(0, -11.5f);  // compression beyond its limit: it buckles
    s.structure().setSensor(1, 4.0f);
    s.structure().setSensor(2, 0.0f);
    s.update(now);
    display.update(s.structure(), now);
  }
  CHECK(s.structure().member(0).phase == kMemberSnapped);
  CHECK(grid.line(0) == "M01 * BUCKLED * ");
  CHECK(grid.line(1) == "M02 T  4.0lb 40%");
}

// ---- the whole chain ---------------------------------------------------------------------------

TEST(end_to_end_from_load_cells_to_light_and_sound) {
  // Three simulated HX711s behind one clock, the model-mode triangle, LEDs and audio.
  fakes::SimBoard board;
  fakes::Hx711Chip chips[3];
  const uint8_t dataPins[3] = {3, 4, 5};
  const int32_t offsets[3] = {51234, -20110, 300977};
  const float countsPerPound = 27470.0f;
  for (int i = 0; i < 3; ++i) {
    chips[i].noise = 40;
    chips[i].value = offsets[i];
    board.attach(chips[i], dataPins[i], 2);
  }

  LoadCellArray<3> cells(board, 2, dataPins);
  Sculpture<3, 3, 2, 3> sculpture;
  fakes::PixelBuffer pixels(36);
  fakes::AudioLog audio;
  fakes::EventLog log;
  sculpture.structure().addListener(&log);

  presets::equilateralTriangle(sculpture.truss(), 0.5f);
  sculpture.truss().setCapacityAll(20.0f, 12.0f);
  for (uint8_t m = 0; m < 3; ++m) sculpture.addMemberSensor(m);
  cells.begin(0);
  cells.setCalibrationAll(countsPerPound);
  cells.reportTo(&sculpture.structure());
  sculpture.attachSensors(&cells);
  sculpture.attachPixels(&pixels);
  sculpture.attachAudio(&audio);
  sculpture.lights().mapEvenly(3, 12);
  sculpture.lights().config().bootSweep = false;
  sculpture.lights().config().maxMilliamps = 1500;
  CHECK_EQ(sculpture.begin(0), kConfigOk);
  cells.tareAll();

  // What the three cells read when the apex is pushed down with `pounds`.
  const float influence[3] = {0.28868f, -0.57735f, -0.57735f};
  auto push = [&](float pounds) {
    for (int i = 0; i < 3; ++i) {
      chips[i].value = offsets[i] + (int32_t)(influence[i] * pounds * countsPerPound);
    }
  };
  uint32_t worstLoopUs = 0;
  auto run = [&](uint32_t ms) {
    for (uint32_t i = 0; i < ms; ++i) {
      const uint64_t before = board.nowUs;
      sculpture.update(board.millis());
      worstLoopUs = std::max(worstLoopUs, (uint32_t)(board.nowUs - before));
      board.advanceMs(1);
    }
  };

  run(2500);  // power-up: settle and tare
  CHECK_EQ(log.count(kEventTare), 1);
  CHECK_EQ(sculpture.structure().state(), kStateRest);
  // A clean start: the raw offsets of the cells (several pounds' worth of counts) must not
  // show up as load, and "no samples yet" must not be reported as a fault.
  CHECK_EQ(log.count(kEventTouch), 0);
  CHECK_EQ(log.count(kEventSensorLost), 0);
  CHECK_EQ(log.count(kEventFault), 0);
  CHECK_EQ(audio.count(kSoundFault), 0);
  CHECK_NEAR(sculpture.structure().member(1).force, 0.0, 0.05);

  push(12.0f);  // a firm push
  run(1500);
  CHECK_EQ(sculpture.structure().state(), kStateActive);
  CHECK_NEAR(sculpture.structure().load(0), 12.0, 0.1);   // the push is recovered
  CHECK_NEAR(sculpture.structure().load(1), 0.0, 0.1);    // and it is straight down
  CHECK_NEAR(sculpture.structure().member(1).force, -6.93, 0.08);
  CHECK_NEAR(sculpture.structure().member(1).utilization, 0.577, 0.01);
  CHECK(pixels.sumChannel(0, 12, 0) > 3 * pixels.sumChannel(0, 12, 2));    // tie glows red
  CHECK(pixels.sumChannel(12, 12, 2) > 3 * pixels.sumChannel(12, 12, 0));  // rafter glows blue
  CHECK_EQ(log.count(kEventSnap), 0);

  push(23.0f);  // 13.3 lb in the rafters: over their 12 lb buckling limit
  run(1500);
  CHECK_EQ(log.count(kEventSnap), 2);
  CHECK_EQ(sculpture.structure().state(), kStateCollapsed);
  CHECK_EQ(audio.count(kSoundBuckle), 2);
  CHECK_EQ(audio.count(kSoundCollapse), 1);
  CHECK(audio.count(kSoundCreak) > 0);

  push(0.0f);  // let go
  run(5000);
  CHECK_EQ(log.count(kEventHealed), 1);
  CHECK(sculpture.structure().state() == kStateRest || sculpture.structure().state() == kStateActive);
  CHECK_EQ(sculpture.structure().brokenCount(), 0);

  // The loop never blocks: the longest pass, HX711 transfers included, took under 2 ms of
  // simulated AVR time (the 2021 loop took more than a second per pass).
  CHECK(worstLoopUs < 2000);
  for (const auto& chip : chips) {
    CHECK_EQ(chip.clockedWhileBusy + chip.longPulses + chip.shortPulses, 0);
  }
  CHECK(sculpture.lights().lastMilliamps() <= 1500);
}
