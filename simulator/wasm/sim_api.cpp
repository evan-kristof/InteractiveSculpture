/**
 * @file sim_api.cpp
 * @brief The firmware, compiled to WebAssembly, behind a small C interface.
 *
 * The browser simulator does not re-implement anything: it links the very sources in src/
 * that run on the boards. This file adds what a board has and a browser lacks:
 *
 *   - "load cells": for the loads the page applies, work out what each cell would read,
 *     add noise, sample at the HX711's rate and feed the samples to the LoadCell channels
 *   - an LED "strip": a plain RGB buffer the page reads back
 *   - a "speaker": a log of the sounds the firmware asked for
 *   - an "LCD": two rows of 16 characters
 *
 * Everything else (estimator, solver, failure state machine, light and sound engines) is
 * the library, untouched. Build with simulator/wasm/build.sh.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdint.h>

#include "itruss/app/StatusDisplay.h"
#include "itruss/core/Presets.h"
#include "itruss/core/Sculpture.h"
#include "itruss/drivers/LoadCell.h"

using namespace itruss;

#define EXPORT(name) __attribute__((export_name(#name))) name

// The library has pure virtual interfaces; without the C++ runtime this hook must exist.
extern "C" void __cxa_pure_virtual() { __builtin_trap(); }

namespace {

const uint8_t kJoints = 24;
const uint8_t kMembers = 48;
const uint8_t kLoads = 12;
const uint8_t kSensors = 12;
const uint16_t kPixels = 2048;
const uint8_t kEventLog = 64;
const uint16_t kSoundLog = 512;

const float kCountsPerUnit = 27470.0f;  // the scale of the 2021 build's load cells

// ---- the "hardware" ---------------------------------------------------------------------------

struct Strip : PixelSink {
  uint8_t rgb[kPixels * 3];
  uint16_t count;
  uint32_t frames;

  uint16_t pixelCount() const { return count; }
  void setPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b) {
    if (index >= count) return;
    rgb[index * 3u] = r;
    rgb[index * 3u + 1u] = g;
    rgb[index * 3u + 2u] = b;
  }
  void clear() {
    for (uint32_t i = 0; i < (uint32_t)count * 3u; ++i) rgb[i] = 0;
  }
  void scaleAll(uint8_t scale) {
    for (uint32_t i = 0; i < (uint32_t)count * 3u; ++i) {
      rgb[i] = (uint8_t)(((uint16_t)rgb[i] * (uint16_t)scale) >> 8);
    }
  }
  void show() { ++frames; }
};

struct LoggedEvent {
  uint32_t time;
  uint8_t type, index, value;
};

struct EventLogger : EventListener {
  LoggedEvent entries[kEventLog];
  uint16_t count;
  void onEvent(const Event& event, uint32_t nowMs) {
    if (count >= kEventLog) return;
    entries[count].time = nowMs;
    entries[count].type = event.type;
    entries[count].index = event.index;
    entries[count].value = event.value;
    ++count;
  }
};

struct LoggedSound {
  uint32_t time;
  uint8_t sound, intensity, place;
};

struct Speaker : AudioSink {
  LoggedSound entries[kSoundLog];
  uint16_t count;
  uint32_t now;
  void play(uint8_t sound, uint8_t intensity, uint8_t place) {
    if (count >= kSoundLog) return;
    entries[count].time = now;
    entries[count].sound = sound;
    entries[count].intensity = intensity;
    entries[count].place = place;
    ++count;
  }
  void update(uint32_t nowMs) { now = nowMs; }
};

struct Lcd : CharDisplay {
  char cells[2][20];
  uint8_t column, row;
  void setCursor(uint8_t c, uint8_t r) {
    column = c;
    row = r;
  }
  void writeChar(char c) {
    if (row < 2 && column < 20) cells[row][column] = c;
    ++column;
  }
};

/// Load cells that read whatever the page says is acting on the truss.
struct Cells : SensorArray {
  LoadCell cell[kSensors];
  float truth[kSensors];     // force each cell is really subjected to
  int32_t offset[kSensors];  // each cell's own zero, as real ones have
  bool unplugged[kSensors];
  uint32_t silentSince[kSensors];
  uint32_t lastSample;
  float noise;               // counts, peak
  uint16_t periodMs;         // 12 = 80 samples/s, 100 = 10 samples/s
  uint8_t used;
  Rng rng;

  uint8_t count() const { return used; }
  void poll(uint32_t nowMs) {
    while ((uint32_t)(nowMs - lastSample) >= periodMs) {
      lastSample += periodMs;
      for (uint8_t i = 0; i < used; ++i) {
        if (unplugged[i]) {
          if ((uint32_t)(lastSample - silentSince[i]) >= 600u && cell[i].fault() == LoadCell::kFaultNone) {
            cell[i].markMissing();
          }
          continue;
        }
        silentSince[i] = lastSample;
        // Two uniform numbers make a triangular distribution: close enough to sensor noise.
        const float jitter = ((float)rng.next16() + (float)rng.next16()) * (1.0f / 65535.0f) - 1.0f;
        const float counts = (float)offset[i] + truth[i] * kCountsPerUnit + jitter * noise;
        cell[i].addSample((int32_t)counts, lastSample);
      }
    }
  }
  bool read(uint8_t index, float& force) const {
    if (index >= used) return false;
    force = cell[index].force();
    return cell[index].valid();
  }
  bool overloaded() const {
    for (uint8_t i = 0; i < used; ++i) {
      if (cell[i].overloaded()) return true;
    }
    return false;
  }
};

// ---- the sculpture ----------------------------------------------------------------------------

Sculpture<kJoints, kMembers, kLoads, kSensors, true> sculpture;
Strip strip;
EventLogger events;
Speaker speaker;
Lcd lcd;
Cells cells;
StatusDisplay status(lcd, 16);

float appliedLoads[kLoads];                   // what the page applies
float truthInfluence[kMembers * kLoads];      // member force per unit load, intact truss
float displacement[kJoints * 2];
float ledsPerUnitLength = 60.0f;
uint32_t now = 0;
uint8_t preset = 0;
bool started = false;
bool wired = false;

void wire() {
  if (wired) return;
  wired = true;
  sculpture.attachPixels(&strip);
  sculpture.attachAudio(&speaker);
  sculpture.attachSensors(&cells);
  sculpture.structure().addListener(&events);
}

void describe(uint8_t which) {
  TrussModel& truss = sculpture.truss();
  Structure& structure = sculpture.structure();
  structure.clearSensors();
  switch (which) {
    case 0:  // the classic triangle, a cell in every member
      presets::equilateralTriangle(truss, 0.5f);
      truss.setCapacityAll(20.0f, 12.0f);
      for (uint8_t m = 0; m < 3; ++m) structure.addMemberSensor(m);
      break;
    case 1:  // two cells, third member inferred
      presets::equilateralTriangle(truss, 0.5f);
      truss.setCapacityAll(20.0f, 12.0f);
      structure.addMemberSensor(2);
      structure.addMemberSensor(1);
      break;
    case 2:  // Warren truss, a hanger cell at each interior bottom joint
      presets::warren(truss, 5, 0.36f, 0.31f);
      truss.setCapacityBySlenderness(40.0f, 30.0f, 0.36f);
      for (uint8_t k = 0; k < truss.loadCount(); ++k) structure.addLoadSensor(k);
      break;
    case 4:  // Howe truss
      presets::howe(truss, 6, 0.30f, 0.30f, true);
      truss.setCapacityBySlenderness(40.0f, 30.0f, 0.30f);
      for (uint8_t k = 0; k < truss.loadCount(); ++k) structure.addLoadSensor(k);
      break;
    default:  // 3: the cross-braced Pratt bridge of the PrattBridge example and the demo video
      presets::pratt(truss, 6, 0.30f, 0.30f, true);
      truss.setCapacityBySlenderness(40.0f, 30.0f, 0.30f);
      for (uint8_t k = 0; k < truss.loadCount(); ++k) structure.addLoadSensor(k);
      break;
  }
}

void mapPixels() {
  const TrussModel& truss = sculpture.truss();
  uint16_t next = 0;
  for (uint8_t m = 0; m < truss.memberCount(); ++m) {
    uint16_t count = (uint16_t)(truss.memberLength(m) * ledsPerUnitLength + 0.5f);
    if (count < 4) count = 4;
    if ((uint32_t)next + count > kPixels) count = (uint16_t)(kPixels - next);
    sculpture.lights().mapMember(m, next, count);
    next = (uint16_t)(next + count);
  }
  strip.count = next;
}

void refreshTruth() {
  const Structure& structure = sculpture.structure();
  const uint8_t loads = structure.loadCount();
  for (uint8_t i = 0; i < cells.used; ++i) {
    const SensorDef& def = structure.sensor(i);
    float value = 0.0f;
    if (def.kind == kSensorLoad) {
      value = appliedLoads[def.index];
    } else {
      for (uint8_t k = 0; k < loads; ++k) {
        value += truthInfluence[(uint16_t)def.index * kLoads + k] * appliedLoads[k];
      }
    }
    cells.truth[i] = value;
  }
}

}  // namespace

extern "C" {

// ---- lifecycle ----------------------------------------------------------------------------------

/** Describe a sculpture and start it. @return ConfigError (0 = ok). */
int EXPORT(sim_init)(int presetId, float ledsPerMetre, int seed) {
  wire();
  preset = (uint8_t)presetId;
  ledsPerUnitLength = ledsPerMetre > 0.0f ? ledsPerMetre : 60.0f;
  now = 0;
  events.count = 0;
  speaker.count = 0;
  speaker.now = 0;
  strip.frames = 0;
  for (uint8_t r = 0; r < 2; ++r) {
    for (uint8_t c = 0; c < 20; ++c) lcd.cells[r][c] = ' ';
  }
  for (uint8_t k = 0; k < kLoads; ++k) appliedLoads[k] = 0.0f;
  for (uint8_t i = 0; i < kJoints * 2; ++i) displacement[i] = 0.0f;

  describe(preset);
  mapPixels();

  cells.used = sculpture.structure().sensorCount();
  cells.rng.seed((uint32_t)seed * 2654435761u + 1u);
  cells.lastSample = 0;
  cells.noise = 30.0f;
  cells.periodMs = 12;
  for (uint8_t i = 0; i < kSensors; ++i) {
    cells.cell[i] = LoadCell();
    cells.offset[i] = (int32_t)cells.rng.below(60000) - 30000 + (int32_t)i * 7919;
    cells.cell[i].setCalibration(kCountsPerUnit, cells.offset[i]);
    cells.truth[i] = 0.0f;
    cells.unplugged[i] = false;
    cells.silentSince[i] = 0;
  }
  sculpture.sound().seed((uint32_t)seed + 77u);

  const int error = (int)sculpture.begin(0);
  started = error == kConfigOk;
  if (started) {
    // Remember how the real, intact truss responds: the virtual one may get damaged.
    const TrussSolver& solver = sculpture.structure().solver();
    for (uint8_t m = 0; m < solver.memberCount(); ++m) {
      for (uint8_t k = 0; k < solver.loadCount(); ++k) {
        truthInfluence[(uint16_t)m * kLoads + k] = solver.influence(m, k);
      }
    }
  }
  return error;
}

/** Advance time. The firmware's loop() runs once per simulated millisecond. */
void EXPORT(sim_step)(int milliseconds) {
  if (!started) return;
  for (int i = 0; i < milliseconds; ++i) {
    ++now;
    refreshTruth();
    sculpture.update(now);
  }
  status.update(sculpture.structure(), now);
  if (sculpture.structure().state() != kStateCollapsed) {
    sculpture.structure().displacements(displacement);
  }
}

uint32_t EXPORT(sim_time)() { return now; }

// ---- geometry ---------------------------------------------------------------------------------

int EXPORT(sim_joint_count)() { return sculpture.truss().jointCount(); }
int EXPORT(sim_member_count)() { return sculpture.truss().memberCount(); }
int EXPORT(sim_load_count)() { return sculpture.truss().loadCount(); }
int EXPORT(sim_sensor_count)() { return sculpture.structure().sensorCount(); }
int EXPORT(sim_pixel_count)() { return strip.count; }
float EXPORT(sim_joint_x)(int j) { return sculpture.truss().joint((uint8_t)j).x; }
float EXPORT(sim_joint_y)(int j) { return sculpture.truss().joint((uint8_t)j).y; }
int EXPORT(sim_joint_fixity)(int j) { return sculpture.truss().joint((uint8_t)j).fixity; }
int EXPORT(sim_member_a)(int m) { return sculpture.truss().member((uint8_t)m).a; }
int EXPORT(sim_member_b)(int m) { return sculpture.truss().member((uint8_t)m).b; }
int EXPORT(sim_member_first_pixel)(int m) { return sculpture.lights().segment((uint8_t)m).first; }
int EXPORT(sim_member_pixels)(int m) { return sculpture.lights().segment((uint8_t)m).count; }
float EXPORT(sim_member_capacity)(int m, int tension) {
  return sculpture.structure().capacity((uint8_t)m, tension != 0);
}
int EXPORT(sim_load_joint)(int k) { return sculpture.truss().load((uint8_t)k).joint; }
float EXPORT(sim_load_dx)(int k) { return sculpture.truss().load((uint8_t)k).dx; }
float EXPORT(sim_load_dy)(int k) { return sculpture.truss().load((uint8_t)k).dy; }
int EXPORT(sim_sensor_kind)(int i) { return sculpture.structure().sensor((uint8_t)i).kind; }
int EXPORT(sim_sensor_index)(int i) { return sculpture.structure().sensor((uint8_t)i).index; }
/** Force in a member per unit of load at a load point, for the intact truss. */
float EXPORT(sim_influence)(int m, int k) { return truthInfluence[(uint16_t)m * kLoads + (uint16_t)k]; }

// ---- inputs -----------------------------------------------------------------------------------

/** The force really acting at a load point right now. */
void EXPORT(sim_set_load)(int k, float value) {
  if (k >= 0 && k < kLoads) appliedLoads[k] = value;
}
void EXPORT(sim_set_capacity)(int m, float tension, float compression) {
  sculpture.truss().setCapacity((uint8_t)m, tension, compression);
  // The "hands off" threshold follows the weakest member.
  sculpture.structure().capacitiesChanged();
}
void EXPORT(sim_set_sensor_noise)(float counts) { cells.noise = counts; }
void EXPORT(sim_set_sample_rate)(int perSecond) {
  cells.periodMs = perSecond >= 80 ? (uint16_t)12 : (uint16_t)100;
}
void EXPORT(sim_unplug_sensor)(int i, int unplugged) {
  if (i >= 0 && i < kSensors) cells.unplugged[i] = unplugged != 0;
}
void EXPORT(sim_set_palette)(int id) { sculpture.lights().setPalette((uint8_t)id); }
void EXPORT(sim_set_brightness)(int value) { sculpture.lights().config().brightness = (uint8_t)value; }
void EXPORT(sim_set_led_budget)(int milliamps) {
  sculpture.lights().config().maxMilliamps = (uint16_t)milliamps;
}
void EXPORT(sim_set_snap)(int enabled) { sculpture.behavior().snapEnabled = enabled != 0; }
void EXPORT(sim_set_boot_sweep)(int enabled) { sculpture.lights().config().bootSweep = enabled != 0; }
void EXPORT(sim_heal)() { sculpture.structure().heal(now); }
int EXPORT(sim_break)(int m, int failure) {
  return sculpture.structure().snapMember((uint8_t)m, (uint8_t)failure, now) ? 1 : 0;
}

// ---- outputs ----------------------------------------------------------------------------------

const uint8_t* EXPORT(sim_pixels)() { return strip.rgb; }
uint32_t EXPORT(sim_frames)() { return strip.frames; }
int EXPORT(sim_led_milliamps)() { return sculpture.lights().lastMilliamps(); }

int EXPORT(sim_state)() { return (int)sculpture.structure().state(); }
int EXPORT(sim_alarm)() { return sculpture.structure().alarm() ? 1 : 0; }
int EXPORT(sim_broken_count)() { return sculpture.structure().brokenCount(); }
float EXPORT(sim_peak_utilization)() { return sculpture.structure().peakUtilization(); }
float EXPORT(sim_load_estimate)(int k) { return sculpture.structure().load((uint8_t)k); }
float EXPORT(sim_member_force)(int m) { return sculpture.structure().member((uint8_t)m).force; }
float EXPORT(sim_member_utilization)(int m) {
  return sculpture.structure().member((uint8_t)m).utilization;
}
int EXPORT(sim_member_phase)(int m) { return sculpture.structure().member((uint8_t)m).phase; }
int EXPORT(sim_member_failure)(int m) { return sculpture.structure().member((uint8_t)m).failure; }
int EXPORT(sim_member_break_at)(int m) { return sculpture.structure().member((uint8_t)m).breakAt; }
uint32_t EXPORT(sim_member_phase_since)(int m) {
  return sculpture.structure().member((uint8_t)m).phaseSince;
}
float EXPORT(sim_sensor_force)(int i) { return cells.cell[i].force(); }

/** Joint displacement (dof = 2 * joint for x, + 1 for y) of the virtual structure. */
float EXPORT(sim_displacement)(int dof) { return displacement[dof]; }

int EXPORT(sim_event_count)() { return events.count; }
int EXPORT(sim_event_type)(int i) { return events.entries[i].type; }
int EXPORT(sim_event_index)(int i) { return events.entries[i].index; }
int EXPORT(sim_event_value)(int i) { return events.entries[i].value; }
uint32_t EXPORT(sim_event_time)(int i) { return events.entries[i].time; }
void EXPORT(sim_events_clear)() { events.count = 0; }

int EXPORT(sim_sound_count)() { return speaker.count; }
int EXPORT(sim_sound_id)(int i) { return speaker.entries[i].sound; }
int EXPORT(sim_sound_intensity)(int i) { return speaker.entries[i].intensity; }
int EXPORT(sim_sound_place)(int i) { return speaker.entries[i].place; }
uint32_t EXPORT(sim_sound_time)(int i) { return speaker.entries[i].time; }
void EXPORT(sim_sounds_clear)() { speaker.count = 0; }

int EXPORT(sim_lcd_char)(int row, int column) { return lcd.cells[row][column]; }

}  // extern "C"
