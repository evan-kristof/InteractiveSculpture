/*
 * Calibration - find the scale of each load cell and store it in the board's EEPROM.
 *
 * Open the serial monitor at 115200 baud (line ending: Newline) and follow the steps it
 * prints. ClassicTriangle (except on a Leonardo or Micro), PrattBridge and
 * Legacy2021Hardware read the stored values at start-up (so does TwoCellTriangle where it
 * has its console), so this only has to be done once per sculpture. `save` here stores the
 * calibration and nothing else: preferences that the sculpture's own sketch has saved
 * (palette, LED current budget ...) are left alone.
 * For a sketch that does not read the store (Minimal, TwoCellTriangle on an Uno,
 * ClassicTriangle on a Leonardo or Micro), and on boards without EEPROM (Zero, MKR,
 * Nano 33): note the scales that `status` prints and put them into your sketch with
 * cells.cell(i).setCalibration(scale, 0).
 *
 * The force you type is SIGNED: positive if the member holding that cell is being stretched,
 * negative if it is being squeezed. For a weight W hanging from the apex of the 60-60-60
 * triangle that is  -0.577 x W  in each rafter and  +0.289 x W  in the bottom tie (the 2021
 * sketch used 0.577 x W for all three, which is why its tie read double).
 * docs/CALIBRATION.md shows how to get these factors for any truss.
 *
 * Wiring: as in the example you are going to run afterwards, with all amplifiers on one
 * clock pin (every example except Legacy2021Hardware, which calibrates itself with its
 * button). Set kCells to your number of load cells; the board profile has six data pins on
 * most boards, five on an ESP32-C3 and three on an ESP8266.
 */
#include <InteractiveTruss.h>

using namespace itruss;

const uint8_t kCells = 3;
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
ITRUSS_REQUIRE_HX_PINS(kHxData, kCells);
const float kStartingScale = 27470.0f;  // counts per pound; anything plausible will do

ArduinoHal hal;
LoadCellArray<kCells> cells(hal, ITRUSS_PIN_HX_CLOCK, kHxData);

StreamPort serialPort(Serial);
BoardStorage storage;
Settings settings(storage);

ConsoleTargets consoleTargets() {
  ConsoleTargets t;
  t.cells = &cells;
  t.settings = &settings;
  return t;
}
Console console(serialPort, consoleTargets());

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) {
    // boards with native USB: give the serial monitor a moment to connect
  }
  storage.begin();

  cells.begin(millis());
  cells.setCalibrationAll(kStartingScale);

  SettingsTargets stored;
  stored.structure = nullptr;
  stored.lights = nullptr;
  stored.sound = nullptr;
  stored.cells = &cells;
  const bool restored = settings.load(stored);

  console.begin();
  Serial.println(restored ? F("Stored calibration loaded.") : F("No stored calibration yet."));
  Serial.println(F("1. Hands off the sculpture, then type:   tare"));
  Serial.println(F("2. Load ONE member with a known force:   cal <cell> <force>"));
  Serial.println(F("     e.g. cal 2 -0.171   (cell 2 squeezed with 0.171 lb)"));
  Serial.println(F("3. Repeat for the other cells, check:    status"));
  Serial.println(F("4. Keep it:                              save"));
  if (!BoardStorage::persistent()) {
    Serial.println(F("   (this board has no EEPROM: copy the scales from `status` into your sketch)"));
  }
  Serial.println(F("Live readings below; type  watch  to switch them off."));
  console.setWatch(true);
}

void loop() {
  const uint32_t now = millis();
  cells.poll(now);
  console.update(now);
}
