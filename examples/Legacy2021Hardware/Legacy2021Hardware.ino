/*
 * Legacy2021Hardware - new firmware for the sculpture exactly as it was wired in 2021.
 *
 * Nothing needs to be re-soldered: this sketch uses the pin assignment of the 2021
 * config.h on an Arduino Mega 2560 and gives the original hardware the new behaviour
 * (smooth response, proper calibration, snap / collapse / heal effects, serial console).
 *
 *   Load cells (HX711)   cell 1: SCK 8,  DT 9       cell 2: SCK 10, DT 11
 *                        cell 3: SCK 13, DT 12
 *   LEDs                 member 1: red 30, green 31, blue 32
 *                        member 2: red 33, green 34, blue 35
 *                        member 3: red 36, green 37, blue 38
 *   LCD 16x2 (parallel)  RS 2, EN 3, D4 4, D5 5, D6 6, D7 7
 *   Calibration button   pin 52 (to +5 V, with a pull-down resistor)
 *   Buzzer (new, optional) pin 46
 *
 * Two things worth knowing about the old wiring:
 *
 *   1. Pins 30-38 of a Mega have no hardware PWM. analogWrite() on them, as the 2021
 *      sketch did, can only switch an LED fully on or off (and only above half scale), so
 *      the "brightness follows force" feature never worked on this hardware. This sketch
 *      dims those pins in software instead. For perfectly smooth dimming move the LEDs to
 *      pins 44-46 / 2-13, or better, replace them with an addressable strip and use the
 *      ClassicTriangle example.
 *   2. The 2021 sketch drove one shared pair of LEDs from all cells; the per-member pins
 *      of config.h were defined but never used. Here every member has its own LEDs.
 *
 * The button: short press = tare, long press = calibrate all cells against the known weight
 * hanging from the apex (kKnownWeight below), like the 2021 calibration routine but with
 * the correct force and sign for each member.
 */
#include <InteractiveTruss.h>
#include <LiquidCrystal.h>

#if !defined(ARDUINO_AVR_MEGA2560) && !defined(ARDUINO_AVR_MEGA)
#error "Legacy2021Hardware uses the pin numbers of an Arduino Mega 2560."
#endif

using namespace itruss;

// ---- pin assignment of the 2021 build (config.h) -------------------------------------------
const uint8_t kMembers = 3;
const uint8_t kHxClock[kMembers] = {8, 10, 13};
const uint8_t kHxData[kMembers] = {9, 11, 12};
const LedPins kLeds[kMembers] = {{30, 31, 32}, {33, 34, 35}, {36, 37, 38}};
const uint8_t kButtonPin = 52;
const uint8_t kBuzzerPin = 46;

// ---- calibration constants of the 2021 build ------------------------------------------------
const float kCountsPerPound = 27470.0f;  // small round cell; the larger S-type was about 19470
const float kKnownWeight = 0.2969f;      // pounds, hung from the apex for calibration

// ---- virtual limits (pounds) ------------------------------------------------------------------
const float kTensionLimit = 20.0f;
const float kBucklingLimit = 12.0f;

ArduinoHal hal;
LoadCellArray<kMembers> cells(hal, kHxClock, kHxData);  // one clock pin per amplifier

DiscreteLeds<kMembers> leds(kLeds);
BuzzerAudio buzzer(kBuzzerPin);
PushButton button(kButtonPin, false);  // pressed = HIGH

LiquidCrystal lcd(2, 3, 4, 5, 6, 7);
LcdDisplay<LiquidCrystal> lcdPort(lcd);
StatusDisplay statusDisplay(lcdPort, 16);

// Model mode with the triangle of the original sculpture: members 0 = bottom tie,
// 1 = right rafter, 2 = left rafter.
Sculpture<3, kMembers, 2, kMembers> sculpture;

StreamPort serialPort(Serial);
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
ConsoleTargets consoleTargets() {
  ConsoleTargets t;
  t.structure = &sculpture.structure();
  t.lights = &sculpture.lights();
  t.sound = &sculpture.sound();
  t.cells = &cells;
  t.settings = &settings;
  return t;
}
Console console(serialPort, consoleTargets());

/*
 * The 2021 routine divided the known weight by one "configuration factor" (1.73 for the
 * 60-60-60 triangle) and used the result for every cell. That is the right force for the
 * two rafters but twice the force in the tie, and it has the wrong sign for members in
 * compression, which flipped their colour after calibrating. The solver knows the force a
 * weight on the apex puts into each member, so use that.
 */
void calibrateAgainstKnownWeight(uint32_t now) {
  for (uint8_t cell = 0; cell < kMembers; ++cell) {
    const uint8_t member = sculpture.structure().sensor(cell).index;
    const float expected = kKnownWeight * sculpture.structure().solver().influence(member, 0);
    cells.calibrate(cell, expected, now);
  }
  settings.save(settingsTargets());
}

void setup() {
  Serial.begin(115200);
  lcd.begin(16, 2);
  leds.begin();
  button.begin();
  storage.begin();

  presets::equilateralTriangle(sculpture.truss(), 0.5f);
  sculpture.truss().setCapacityAll(kTensionLimit, kBucklingLimit);
  sculpture.addMemberSensor(0);  // cell 1 in the tie
  sculpture.addMemberSensor(1);  // cell 2 in the right rafter
  sculpture.addMemberSensor(2);  // cell 3 in the left rafter (unplugged? it is inferred)

  cells.begin(millis());
  cells.setCalibrationAll(kCountsPerPound);
  cells.setZeroTrackingAll(0.03f);
  cells.reportTo(&sculpture.structure());

  sculpture.attachSensors(&cells);
  sculpture.attachPixels(&leds);
  sculpture.attachAudio(&buzzer);
  sculpture.lights().mapEvenly(kMembers, 1);              // one "pixel" per member
  sculpture.lights().setPalette((uint8_t)kPaletteClassic);  // red = tension, green = compression
  sculpture.lights().config().restGlow = 0;               // plain LEDs: dark when unloaded
  sculpture.lights().config().attract = false;

  settings.load(settingsTargets());
  sculpture.begin(millis());
  console.begin();
  cells.tareAll();
}

void loop() {
  const uint32_t now = millis();
  sculpture.update(now);
  leds.service();  // software dimming for the pins without PWM
  console.update(now);
  statusDisplay.update(sculpture.structure(), now);

  switch (button.update(now)) {
    case PushButton::kShort:
      cells.tareAll();
      break;
    case PushButton::kLong:
      calibrateAgainstKnownWeight(now);
      break;
    default:
      break;
  }
}
