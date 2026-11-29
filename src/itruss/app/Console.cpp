/**
 * @file Console.cpp
 * SPDX-License-Identifier: MIT
 */
#include "Console.h"

namespace itruss {

namespace {

FlashString stateName(uint8_t state) {
  switch (state) {
    case kStateRest:      return ITRUSS_STR("rest");
    case kStateActive:    return ITRUSS_STR("active");
    case kStateCollapsed: return ITRUSS_STR("collapsed");
    case kStateHealing:   return ITRUSS_STR("healing");
    case kStateFault:     return ITRUSS_STR("fault");
    default:              return ITRUSS_STR("?");
  }
}

FlashString eventName(uint8_t type) {
  switch (type) {
    case kEventBoot:         return ITRUSS_STR("boot");
    case kEventTouch:        return ITRUSS_STR("touch");
    case kEventRest:         return ITRUSS_STR("rest");
    case kEventWarning:      return ITRUSS_STR("warning");
    case kEventSnap:         return ITRUSS_STR("snap");
    case kEventCollapse:     return ITRUSS_STR("collapse");
    case kEventHealStart:    return ITRUSS_STR("heal");
    case kEventHealed:       return ITRUSS_STR("healed");
    case kEventFault:        return ITRUSS_STR("fault");
    case kEventFaultCleared: return ITRUSS_STR("fault_cleared");
    case kEventSensorLost:   return ITRUSS_STR("sensor_lost");
    case kEventSensorBack:   return ITRUSS_STR("sensor_back");
    case kEventAlarm:        return ITRUSS_STR("alarm");
    case kEventAlarmCleared: return ITRUSS_STR("alarm_cleared");
    case kEventTare:         return ITRUSS_STR("tare");
    case kEventCalibrated:   return ITRUSS_STR("calibrated");
    default:                 return ITRUSS_STR("?");
  }
}

FlashString configErrorName(uint8_t error) {
  switch (error) {
    case kConfigOk:           return ITRUSS_STR("ok");
    case kConfigEmpty:        return ITRUSS_STR("nothing to solve: no members, or no free joint");
    case kConfigUnstable:     return ITRUSS_STR("truss is a mechanism: check supports and bracing");
    case kConfigUnobservable: return ITRUSS_STR("sensors cannot resolve the load points");
    case kConfigNoMemory:     return ITRUSS_STR("Sculpture<> sizes too small for this truss");
    case kConfigBadSensor:
      return ITRUSS_STR("a sensor names a member or load point that does not exist");
    default:                  return ITRUSS_STR("begin() has not been called");
  }
}

const uint16_t kWatchPeriodMs = 400;

/// Parse a whole number in 0..limit. @return false if missing, fractional or out of range.
bool parseCount(const char*& cursor, uint16_t limit, uint16_t& out) {
  float value;
  if (!text::parseFloat(cursor, value)) return false;
  if (!(value >= 0.0f) || value > (float)limit) return false;
  out = (uint16_t)value;
  return (float)out == value;  // "1.5" is not a number of anything
}

/// Parse a 1-based index. @return false if missing, fractional or out of range.
bool parseIndex(const char*& cursor, uint8_t count, uint8_t& index) {
  uint16_t value;
  if (!parseCount(cursor, count, value) || value == 0) return false;
  index = (uint8_t)(value - 1u);
  return true;
}

/// JSON has no NaN or infinity: a value that is not a number is sent as null.
void jsonNumber(TextWriter& out, float value, uint8_t decimals) {
  if (value != value || value > 4.0e9f || value < -4.0e9f) {
    out.text(ITRUSS_STR("null"));
  } else {
    out.fixed(value, decimals);
  }
}

/// Milliseconds since power-up, as the unsigned number they are (they wrap after 49.7 days).
void timestamp(TextWriter& out, uint32_t nowMs) {
  char buffer[10];
  const uint8_t length = text::formatUnsigned(nowMs, buffer, sizeof(buffer));
  for (uint8_t i = 0; i < length; ++i) out.ch(buffer[i]);
}

/// Parse "on" / "off" / "1" / "0".
bool parseSwitch(const char*& cursor, bool& on) {
  if (text::matchWord(cursor, ITRUSS_STR("on")) || text::matchWord(cursor, ITRUSS_STR("1"))) {
    on = true;
    return true;
  }
  if (text::matchWord(cursor, ITRUSS_STR("off")) || text::matchWord(cursor, ITRUSS_STR("0"))) {
    on = false;
    return true;
  }
  return false;
}

}  // namespace

Console::Console(TextPort& port, const ConsoleTargets& targets)
    : out_(port),
      port_(port),
      targets_(targets),
      lastStream_(0),
      lastWatch_(0),
      lineAt_(0),
      streamMs_(0),
      length_(0),
      part_(0),
      item_(0),
      watch_(false) {
  line_[0] = '\0';
}

void Console::begin() {
  out_.newline().text(ITRUSS_STR("Interactive Truss ")).text(ITRUSS_STR(ITRUSS_VERSION_STRING));
  if (targets_.structure != nullptr) {
    Structure& s = *targets_.structure;
    s.addListener(this);
    out_.text(ITRUSS_STR(" | members ")).number(s.memberCount());
    out_.text(ITRUSS_STR(" sensors ")).number(s.sensorCount());
    out_.text(ITRUSS_STR(" | ")).text(configErrorName((uint8_t)s.error()));
  }
  out_.newline().text(ITRUSS_STR("type 'help'")).newline();
}

void Console::reply(FlashString message) { out_.text(message).newline(); }

SettingsTargets Console::settingsTargets() const {
  SettingsTargets t;
  t.structure = targets_.structure;
  t.lights = targets_.lights;
  t.sound = targets_.sound;
  t.cells = targets_.cells;
  return t;
}

void Console::printHelp() {
  reply(ITRUSS_STR("status              state and every member"));
  reply(ITRUSS_STR("stream <ms>         telemetry every <ms>, 0 = off"));
  reply(ITRUSS_STR("watch               live load cell readings on / off"));
  reply(ITRUSS_STR("tare                zero all load cells (hands off first)"));
  reply(ITRUSS_STR("cal <n> <force>     calibrate cell n: signed force acting on it now"));
  reply(ITRUSS_STR("scale <n> <counts>  set counts-per-unit of cell n"));
  reply(ITRUSS_STR("limit <t> [c]       capacity of all members: tension [compression]"));
  reply(ITRUSS_STR("snap on|off         virtual failure on / off"));
  reply(ITRUSS_STR("break <n>           snap member n now"));
  reply(ITRUSS_STR("heal                mend everything"));
  reply(ITRUSS_STR("palette <0-3>       colours"));
  reply(ITRUSS_STR("bright <0-255>      LED brightness"));
  reply(ITRUSS_STR("power <mA>          LED current budget, 0 = none"));
  reply(ITRUSS_STR("sound on|off"));
  reply(ITRUSS_STR("demo on|off         scripted loads instead of sensors"));
  reply(ITRUSS_STR("save | load | wipe  settings in EEPROM"));
}

void Console::printStructure() {
  const Structure& s = *targets_.structure;
  out_.text(ITRUSS_STR("state ")).text(stateName((uint8_t)s.state()));
  if (s.alarm()) out_.text(ITRUSS_STR(" ALARM"));
  out_.text(ITRUSS_STR("  broken ")).number(s.brokenCount());
  out_.text(ITRUSS_STR("  peak ")).number((int32_t)(s.peakUtilization() * 100.0f + 0.5f)).ch('%');
  if (targets_.lights != nullptr) {
    out_.text(ITRUSS_STR("  leds ")).number(targets_.lights->lastMilliamps()).text(ITRUSS_STR("mA"));
  }
  out_.newline();

  for (uint8_t k = 0; k < s.loadCount(); ++k) {
    out_.text(ITRUSS_STR("  load ")).number((int32_t)k + 1).ch(' ').fixed(s.load(k), 2).newline();
  }
  for (uint8_t m = 0; m < s.memberCount(); ++m) {
    const MemberState& member = s.member(m);
    out_.text(ITRUSS_STR("  M")).number((int32_t)m + 1).ch(' ');
    if (member.phase == kMemberSnapped) {
      out_.text(member.failure == kFailBuckle ? ITRUSS_STR("BUCKLED") : ITRUSS_STR("RUPTURED"));
    } else {
      out_.ch(member.force >= 0.0f ? 'T' : 'C').ch(' ').fixed(member.force, 2);
      out_.text(ITRUSS_STR("  ")).number((int32_t)(member.utilization * 100.0f + 0.5f)).ch('%');
    }
    if (member.faulted) out_.text(ITRUSS_STR("  SENSOR FAULT"));
    out_.newline();
  }
}

void Console::printWatch() {
  // One compact line: "1:+0.123  2:-0.045  3:FAULT"
  for (uint8_t i = 0; i < targets_.cells->count(); ++i) {
    const LoadCell& cell = targets_.cells->cell(i);
    out_.number((int32_t)i + 1).ch(':');
    if (cell.valid()) {
      if (cell.force() >= 0.0f) out_.ch('+');
      out_.fixed(cell.force(), 3);
    } else {
      out_.text(ITRUSS_STR("FAULT"));
    }
    out_.text(ITRUSS_STR("  "));
  }
  out_.newline();
}

void Console::printStatus() {
  if (targets_.structure != nullptr) printStructure();
  if (targets_.cells != nullptr) {
    for (uint8_t i = 0; i < targets_.cells->count(); ++i) {
      const LoadCell& cell = targets_.cells->cell(i);
      out_.text(ITRUSS_STR("  cell ")).number((int32_t)i + 1);
      out_.text(ITRUSS_STR(" raw ")).number(cell.lastRaw());
      out_.text(ITRUSS_STR(" zero ")).number(cell.zero());
      out_.text(ITRUSS_STR(" scale ")).fixed(cell.countsPerUnit(), 2);
      out_.text(ITRUSS_STR(" force ")).fixed(cell.force(), 3);
      if (!cell.valid()) out_.text(ITRUSS_STR(" FAULT ")).number(cell.fault());
      out_.newline();
    }
  }
}

namespace {

// The longest piece of a telemetry line: the opening with its time stamp ({"t":4294967295,
// 15 bytes), the state and alarm (,"s":4,"a":1,"L":[ 18 bytes), or a number of up to 4e9
// with two decimals and its comma (15 bytes). A piece is only started when the port has
// room for this much, so writing it never waits.
const uint8_t kLongestPiece = 20;

}  // namespace

/**
 * Writes the telemetry line that update() started, one piece (a key, a number) at a time,
 * while the port has room. @return true when the line is complete. With `all`, writes the
 * rest of it now, waiting for the port if need be.
 *
 *   {"t":12345,"s":1,"a":0,"L":[1.20,0.00],"F":[...],"U":[...],"P":[...]}
 */
bool Console::sendTelemetry(bool all) {
  const Structure& s = *targets_.structure;
  for (;;) {
    if (!all) {
      const int room = port_.writeRoom();
      if (room >= 0 && room < (int)kLongestPiece) return false;
    }
    // Parts 2 to 5 are the four arrays, item_ counting through each.
    const uint8_t count = part_ == 2 ? s.loadCount() : s.memberCount();
    switch (part_) {
      case 1:
        out_.text(ITRUSS_STR("{\"t\":"));
        timestamp(out_, lineAt_);
        part_ = 6;
        continue;
      case 6:
        out_.text(ITRUSS_STR(",\"s\":")).number((int32_t)s.state());
        out_.text(ITRUSS_STR(",\"a\":")).number(s.alarm() ? 1 : 0);
        out_.text(ITRUSS_STR(",\"L\":["));
        part_ = 2;
        item_ = 0;
        continue;
      case 2:
      case 3:
      case 4:
      case 5:
        if (item_ < count) {
          if (item_ != 0) out_.ch(',');
          const MemberState& m = s.member(item_ < s.memberCount() ? item_ : (uint8_t)0);
          if (part_ == 2) {
            jsonNumber(out_, s.load(item_), 2);
          } else if (part_ == 3) {
            jsonNumber(out_, m.force, 2);
          } else if (part_ == 4) {
            jsonNumber(out_, m.utilization * 100.0f, 0);
          } else {
            out_.number((int32_t)m.phase);
          }
          ++item_;
          continue;
        }
        if (part_ == 2) out_.text(ITRUSS_STR("],\"F\":["));
        if (part_ == 3) out_.text(ITRUSS_STR("],\"U\":["));
        if (part_ == 4) out_.text(ITRUSS_STR("],\"P\":["));
        if (part_ == 5) {
          out_.text(ITRUSS_STR("]}")).newline();
          part_ = 0;
          return true;
        }
        ++part_;
        item_ = 0;
        continue;
      default:
        part_ = 0;
        return true;
    }
  }
}

void Console::onEvent(const Event& event, uint32_t nowMs) {
  if (streamMs_ == 0) return;
  finishTelemetry();  // one JSON object per line: never inside another
  out_.text(ITRUSS_STR("{\"t\":"));
  timestamp(out_, nowMs);
  out_.text(ITRUSS_STR(",\"e\":\"")).text(eventName(event.type));
  out_.text(ITRUSS_STR("\",\"i\":")).number((int32_t)event.index);
  out_.text(ITRUSS_STR(",\"v\":")).number((int32_t)event.value).ch('}').newline();
}

void Console::update(uint32_t nowMs) {
  for (uint8_t budget = 0; budget < 32; ++budget) {  // bounded: never starve the main loop
    const int byte = port_.readByte();
    if (byte < 0) break;
    if (byte == '\r' || byte == '\n') {
      if (length_ > 0) {
        line_[length_] = '\0';
        length_ = 0;
        execute(line_, nowMs);
      }
    } else if (byte == 8 || byte == 127) {
      if (length_ > 0) --length_;
    } else if (length_ < sizeof(line_) - 1u && byte >= 32) {
      line_[length_++] = (char)byte;
    }
  }

  if (part_ == 0 && streamMs_ != 0 && targets_.structure != nullptr &&
      (uint32_t)(nowMs - lastStream_) >= streamMs_) {
    lastStream_ = nowMs;
    lineAt_ = nowMs;
    part_ = 1;
  }
  if (part_ != 0) sendTelemetry(false);
  if (watch_ && targets_.cells != nullptr && (uint32_t)(nowMs - lastWatch_) >= kWatchPeriodMs) {
    lastWatch_ = nowMs;
    finishTelemetry();
    printWatch();
  }
}

void Console::execute(const char* line, uint32_t nowMs) {
  finishTelemetry();  // a reply must not land in the middle of a telemetry line
  const char* cursor = line;
  Structure* structure = targets_.structure;
  float a = 0.0f;
  float b = 0.0f;
  uint16_t count = 0;
  uint8_t index = 0;
  bool on = false;

  if (text::matchWord(cursor, ITRUSS_STR("help")) || text::matchWord(cursor, ITRUSS_STR("?"))) {
    printHelp();
  } else if (text::matchWord(cursor, ITRUSS_STR("status"))) {
    printStatus();
  } else if (text::matchWord(cursor, ITRUSS_STR("stream"))) {
    if (parseCount(cursor, 60000, count)) {
      setStreamMs(count);
      lastStream_ = nowMs;
    }
    out_.text(ITRUSS_STR("stream ")).number(streamMs_).text(ITRUSS_STR(" ms")).newline();
  } else if (text::matchWord(cursor, ITRUSS_STR("watch"))) {
    if (!parseSwitch(cursor, on)) on = !watch_;
    watch_ = on;
    reply(watch_ ? ITRUSS_STR("watch on") : ITRUSS_STR("watch off"));
  } else if (text::matchWord(cursor, ITRUSS_STR("tare"))) {
    if (targets_.cells == nullptr) {
      reply(ITRUSS_STR("no load cells attached"));
    } else {
      targets_.cells->tareAll();
      reply(ITRUSS_STR("taring - keep hands off"));
    }
  } else if (text::matchWord(cursor, ITRUSS_STR("cal"))) {
    if (targets_.cells == nullptr) {
      reply(ITRUSS_STR("no load cells attached"));
    } else if (!parseIndex(cursor, targets_.cells->count(), index) ||
               !text::parseFloat(cursor, a)) {
      reply(ITRUSS_STR("usage: cal <cell> <force>   e.g. cal 1 -0.17"));
    } else if (!targets_.cells->calibrate(index, a, nowMs)) {
      reply(ITRUSS_STR("reading too close to zero - apply the load first"));
    } else {
      out_.text(ITRUSS_STR("cell ")).number((int32_t)index + 1).text(ITRUSS_STR(" scale "));
      out_.fixed(targets_.cells->cell(index).countsPerUnit(), 2);
      out_.text(ITRUSS_STR("  ('save' to keep)")).newline();
    }
  } else if (text::matchWord(cursor, ITRUSS_STR("scale"))) {
    if (targets_.cells == nullptr) {
      reply(ITRUSS_STR("no load cells attached"));
    } else if (!parseIndex(cursor, targets_.cells->count(), index) ||
               !text::parseFloat(cursor, a) || (a < 1.0e-3f && a > -1.0e-3f)) {
      reply(ITRUSS_STR("usage: scale <cell> <counts per unit>"));
    } else {
      targets_.cells->cell(index).setCalibration(a, targets_.cells->cell(index).zero());
      reply(ITRUSS_STR("ok"));
    }
  } else if (text::matchWord(cursor, ITRUSS_STR("limit"))) {
    if (structure == nullptr || !text::parseFloat(cursor, a) || !(a > 0.0f)) {
      reply(ITRUSS_STR("usage: limit <tension> [compression]"));
    } else {
      if (!text::parseFloat(cursor, b) || !(b > 0.0f)) b = a;
      for (uint8_t m = 0; m < structure->memberCount(); ++m) {
        if (structure->directMode()) {
          structure->setDirectCapacity(m, a, b);
        } else {
          structure->truss().setCapacity(m, a, b);
        }
      }
      structure->capacitiesChanged();  // the "hands off" threshold follows the weakest member
      reply(ITRUSS_STR("ok"));
    }
  } else if (text::matchWord(cursor, ITRUSS_STR("snap"))) {
    if (structure != nullptr && parseSwitch(cursor, on)) structure->behavior().snapEnabled = on;
    reply(structure != nullptr && structure->behavior().snapEnabled ? ITRUSS_STR("snap on")
                                                                     : ITRUSS_STR("snap off"));
  } else if (text::matchWord(cursor, ITRUSS_STR("break"))) {
    if (structure == nullptr || !parseIndex(cursor, structure->memberCount(), index)) {
      reply(ITRUSS_STR("usage: break <member>"));
    } else if (!structure->snapMember(index, structure->member(index).force < 0.0f ? kFailBuckle
                                                                                    : kFailRupture,
                                      nowMs)) {
      reply(ITRUSS_STR("not now: already broken, or the structure is down or healing"));
    } else {
      reply(ITRUSS_STR("snap!"));
    }
  } else if (text::matchWord(cursor, ITRUSS_STR("heal"))) {
    if (structure != nullptr) structure->heal(nowMs);
    reply(ITRUSS_STR("ok"));
  } else if (text::matchWord(cursor, ITRUSS_STR("palette"))) {
    if (targets_.lights != nullptr && parseCount(cursor, kPaletteCount - 1, count)) {
      targets_.lights->setPalette((uint8_t)count);
    }
    out_.text(ITRUSS_STR("palette "));
    out_.number(targets_.lights != nullptr ? targets_.lights->paletteId() : 0).newline();
  } else if (text::matchWord(cursor, ITRUSS_STR("bright"))) {
    if (targets_.lights != nullptr && parseCount(cursor, 255, count)) {
      targets_.lights->config().brightness = (uint8_t)count;
    }
    out_.text(ITRUSS_STR("bright "));
    out_.number(targets_.lights != nullptr ? targets_.lights->config().brightness : 0).newline();
  } else if (text::matchWord(cursor, ITRUSS_STR("power"))) {
    if (targets_.lights != nullptr && parseCount(cursor, 65000, count)) {
      targets_.lights->config().maxMilliamps = count;
    }
    out_.text(ITRUSS_STR("power "));
    out_.number(targets_.lights != nullptr ? targets_.lights->config().maxMilliamps : 0);
    out_.text(ITRUSS_STR(" mA")).newline();
  } else if (text::matchWord(cursor, ITRUSS_STR("sound"))) {
    if (targets_.sound != nullptr && parseSwitch(cursor, on)) targets_.sound->config().enabled = on;
    reply(targets_.sound != nullptr && targets_.sound->config().enabled ? ITRUSS_STR("sound on")
                                                                        : ITRUSS_STR("sound off"));
  } else if (text::matchWord(cursor, ITRUSS_STR("demo"))) {
    if (targets_.demo == nullptr || structure == nullptr) {
      reply(ITRUSS_STR("no demo player"));
    } else {
      if (parseSwitch(cursor, on)) {
        if (on) {
          targets_.demo->start(*structure, nowMs);
        } else {
          targets_.demo->stop(*structure);
        }
      }
      reply(targets_.demo->running() ? ITRUSS_STR("demo on") : ITRUSS_STR("demo off"));
    }
  } else if (targets_.settings == nullptr && (text::matchWord(cursor, ITRUSS_STR("save")) ||
                                              text::matchWord(cursor, ITRUSS_STR("load")) ||
                                              text::matchWord(cursor, ITRUSS_STR("wipe")))) {
    reply(ITRUSS_STR("this sketch keeps no settings"));
  } else if (text::matchWord(cursor, ITRUSS_STR("save"))) {
    // save() reads the record back: on a board without EEPROM nothing was kept.
    if (targets_.cells != nullptr && targets_.cells->count() > Settings::kMaxCells) {
      reply(ITRUSS_STR("NOT saved: a record holds 30 load cells at most"));
    } else {
      reply(targets_.settings->save(settingsTargets())
                ? ITRUSS_STR("saved")
                : ITRUSS_STR("NOT saved: no working storage on this board"));
    }
  } else if (text::matchWord(cursor, ITRUSS_STR("load"))) {
    reply(targets_.settings->load(settingsTargets()) ? ITRUSS_STR("loaded")
                                                     : ITRUSS_STR("nothing valid stored"));
  } else if (text::matchWord(cursor, ITRUSS_STR("wipe"))) {
    reply(targets_.settings->erase() ? ITRUSS_STR("stored settings erased")
                                     : ITRUSS_STR("NOT erased: no working storage on this board"));
  } else {
    reply(ITRUSS_STR("unknown command - type 'help'"));
  }
}

}  // namespace itruss
