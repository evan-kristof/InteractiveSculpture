/*
 * Minimal - the smallest complete sculpture: a triangle with a load cell in every member.
 *
 * This is the sketch shown in the README. Each member shows the force its own load cell
 * measures: colour for tension or compression, brightness for how close it is to the limits
 * set below, a creak as it strains and a "snap" - in light and sound only - when it goes
 * over. Let go, and it mends itself.
 *
 * ClassicTriangle is the same sculpture with everything a permanent installation needs
 * (stored calibration, a button, the serial console). Start here; move there.
 *
 * Wiring (pins come from the board profile, docs/BOARDS.md; on an Uno they are):
 *   HX711 SCK, all three -> D2          HX711 DOUT -> D3, D4, D5
 *   WS2812B data         -> D6          36 LEDs: 12 along each member
 *   piezo buzzer         -> D9
 */
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>

using namespace itruss;

const uint8_t kMembers = 3;
const uint8_t kPixelsPerMember = 12;
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
ITRUSS_REQUIRE_HX_PINS(kHxData, kMembers);

ArduinoHal hal;
LoadCellArray<kMembers> cells(hal, ITRUSS_PIN_HX_CLOCK, kHxData);
Adafruit_NeoPixel strip(kMembers * kPixelsPerMember, ITRUSS_PIN_PIXELS, NEO_GRB + NEO_KHZ800);
NeoPixelSink<Adafruit_NeoPixel> pixels(strip);
Buzzer<ITRUSS_PIN_BUZZER> buzzer;
DirectSculpture<kMembers> sculpture;

void setup() {
  strip.begin();
  strip.show();

  cells.begin(millis());
  cells.setCalibrationAll(27470.0f);             // counts per pound: see docs/CALIBRATION.md
  cells.reportTo(&sculpture.structure());

  sculpture.setCapacityAll(20.0f, 12.0f);        // "ruptures" at 20 lb, "buckles" at 12 lb
  sculpture.behavior().directCollapseCount = 1;  // a triangle has no spare member
  sculpture.attachSensors(&cells);
  sculpture.attachPixels(&pixels);
  sculpture.attachAudio(&buzzer);
  sculpture.lights().mapEvenly(kMembers, kPixelsPerMember);
  sculpture.lights().config().maxMilliamps = 1500;  // what the 5 V supply can spare for LEDs

  sculpture.begin(millis());
  cells.tareAll();                               // zero the cells: hands off for a second
}

void loop() {
  sculpture.update(millis());
}
