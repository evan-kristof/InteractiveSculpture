/*
 * ClassicTriangle - the original sculpture, rebuilt on the InteractiveTruss library.
 *
 *            C                 A triangular truss with a load cell in each member.
 *           / \                Push or pull on it: every member lights up in the colour of
 *      [3] /   \ [2]           the force it carries (red-hot = tension, ice-blue =
 *         /     \              compression), creaks as it strains, and SNAPS - in light and
 *        A--[1]--B             sound only - when you exceed the limits set below.
 *                              Let go and it welds itself back together.
 *
 * This is "direct" mode: member N simply shows load cell N, exactly like the 2020 and 2021
 * sketches did, so it fits on a classic Uno or Nano. For a sculpture where a few cells drive
 * many members, see the TwoCellTriangle and PrattBridge examples.
 *
 * Hardware (pin numbers come from the board profile, see docs/BOARDS.md, or change them here)
 *   - 3 load cells, each with an HX711 amplifier
 *       all HX711 SCK pins -> ITRUSS_PIN_HX_CLOCK      (Uno: D2)
 *       HX711 DOUT, cell 1 -> ITRUSS_PIN_HX_DATA[0]    (Uno: D3)   member 1, the bottom tie
 *       HX711 DOUT, cell 2 -> ITRUSS_PIN_HX_DATA[1]    (Uno: D4)   member 2, right rafter
 *       HX711 DOUT, cell 3 -> ITRUSS_PIN_HX_DATA[2]    (Uno: D5)   member 3, left rafter
 *   - WS2812B LED strip, data -> ITRUSS_PIN_PIXELS     (Uno: D6), laid A->B, B->C, C->A
 *   - piezo buzzer           -> ITRUSS_PIN_BUZZER      (Uno: D9)
 *   - push button to GND     -> ITRUSS_PIN_BUTTON      (Uno: D7)   short = tare, long = palette
 *
 * Calibration: on boards with more flash than an Uno the serial console is built in (115200
 * baud, type `help`). On an Uno or Nano, run the Calibration example once; its `save` stores
 * the result in EEPROM and this sketch picks it up from there. A Leonardo or Micro has 28 KB
 * for sketches, of which its USB code takes 2 to 3 KB, and no room left to read it back:
 * there, copy the scale that the Calibration example's `status` shows into kCountsPerPound
 * below. See docs/CALIBRATION.md.
 */
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>

// The serial console needs about 12 KB of flash: on wherever there is room for it.
#ifndef USE_CONSOLE
#define USE_CONSOLE ITRUSS_BOARD_BIG
#endif
// Calibration and preferences stored by `save` (here or in the Calibration example) and read
// back at power-up: about 670 bytes, which a Leonardo or Micro does not have to spare.
#ifndef USE_SETTINGS
#if defined(__AVR_ATmega32U4__) && !USE_CONSOLE
#define USE_SETTINGS 0
#else
#define USE_SETTINGS 1
#endif
#endif

using namespace itruss;

// ---- what is connected ---------------------------------------------------------------------
const uint8_t kMembers = 3;
const uint8_t kPixelsPerMember = 12;  // LEDs along each member
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
ITRUSS_REQUIRE_HX_PINS(kHxData, kMembers);

// ---- calibration defaults (replaced by whatever `save` stored in EEPROM) -------------------
const float kCountsPerPound = 27470.0f;  // found for the small round cells of the 2021 build
const float kCellRatingPounds = 0.0f;    // real rating of your cells; 0 = unknown (no alarm)

// ---- how strong is the virtual truss? ------------------------------------------------------
const float kTensionLimit = 20.0f;   // pounds: above this a member "ruptures"
const float kBucklingLimit = 12.0f;  // pounds: above this a member "buckles"

// ---- objects ---------------------------------------------------------------------------------
ArduinoHal hal;
LoadCellArray<kMembers> cells(hal, ITRUSS_PIN_HX_CLOCK, kHxData);

Adafruit_NeoPixel strip(kMembers * kPixelsPerMember, ITRUSS_PIN_PIXELS, NEO_GRB + NEO_KHZ800);
NeoPixelSink<Adafruit_NeoPixel> pixels(strip);
Buzzer<ITRUSS_PIN_BUZZER> buzzer;
PushButton button(ITRUSS_PIN_BUTTON);

DirectSculpture<kMembers> sculpture;

#if USE_SETTINGS
BoardStorage storage;
Settings settings(storage);

SettingsTargets settingsTargets() {
  SettingsTargets t;
  t.structure = &sculpture.structure();
  t.lights = &sculpture.lights();
  t.sound = &sculpture.sound();
  t.cells = &cells;
  return t;
}
#endif

#if USE_CONSOLE
StreamPort serialPort(Serial);
ConsoleTargets consoleTargets() {
  ConsoleTargets t;
  t.structure = &sculpture.structure();
  t.lights = &sculpture.lights();
  t.sound = &sculpture.sound();
  t.cells = &cells;
#if USE_SETTINGS
  t.settings = &settings;
#endif
  return t;
}
Console console(serialPort, consoleTargets());
#endif

void setup() {
#if USE_CONSOLE
  Serial.begin(115200);
#endif
  strip.begin();
  strip.show();
  button.begin();
#if USE_SETTINGS
  storage.begin();
#endif

  // Load cells.
  cells.begin(millis());
  cells.setCalibrationAll(kCountsPerPound);
  cells.setRatedCapacityAll(kCellRatingPounds);
  cells.setZeroTrackingAll(0.05f);  // forget drift smaller than 0.05 lb
  cells.reportTo(&sculpture.structure());

  // The virtual structure. A triangle has no spare members, so one snap brings it down.
  sculpture.setCapacityAll(kTensionLimit, kBucklingLimit);
  sculpture.behavior().directCollapseCount = 1;

  // Lights and sound. The strip runs A->B, B->C, C->A: kPixelsPerMember LEDs per member.
  sculpture.attachSensors(&cells);
  sculpture.attachPixels(&pixels);
  sculpture.attachAudio(&buzzer);
  sculpture.lights().mapEvenly(kMembers, kPixelsPerMember);
  sculpture.lights().config().maxMilliamps = 1500;  // what your 5 V supply can spare for LEDs

#if USE_SETTINGS
  // Stored calibration and preferences, if any, replace the defaults above.
  settings.load(settingsTargets());
#endif

  sculpture.begin(millis());
#if USE_CONSOLE
  console.begin();
#endif
  cells.tareAll();  // zero the cells at power-up: keep hands off for the first second
}

void loop() {
  const uint32_t now = millis();
  sculpture.update(now);
#if USE_CONSOLE
  console.update(now);
#endif

  switch (button.update(now)) {
    case PushButton::kShort:
      cells.tareAll();
      break;
    case PushButton::kLong:
      sculpture.lights().setPalette((uint8_t)((sculpture.lights().paletteId() + 1) % kPaletteCount));
      break;
    default:
      break;
  }
}
