/*
 * TwoCellTriangle - two load cells, three glowing members.
 *
 *            C                 Only the two rafters carry a load cell. From those two readings
 *           / \                the library works out how hard and in which direction the apex
 *      [2] /   \ [1]           is being pushed, and from that the force in the bottom tie [0],
 *         /     \              which has no sensor at all.
 *        A--[0]--B
 *       pin    roller          This is "model" mode: you describe the truss, say where the
 *                              sensors are, and a small structural solver does the rest. The
 * same few lines scale to a bridge with 23 members and 5 sensors (see PrattBridge).
 *
 * Why it works: every sensor reads a linear combination of the loads on the truss. Stack
 * those equations, solve them by least squares, and you know the loads; one matrix product
 * later you know every member force. docs/THEORY.md walks through it for this triangle.
 *
 * Hardware (pins from the board profile, see docs/BOARDS.md)
 *   - 2 load cells with HX711 amplifiers
 *       both HX711 SCK pins -> ITRUSS_PIN_HX_CLOCK
 *       HX711 DOUT, cell 1  -> ITRUSS_PIN_HX_DATA[0]   left rafter  [2]
 *       HX711 DOUT, cell 2  -> ITRUSS_PIN_HX_DATA[1]   right rafter [1]
 *   - WS2812B LED strip     -> ITRUSS_PIN_PIXELS, laid A->B (tie), B->C, C->A
 *   - piezo buzzer          -> ITRUSS_PIN_BUZZER
 *   - push button to GND    -> ITRUSS_PIN_BUTTON       press = tare
 *
 * Calibration: where there is room for the serial console (anything bigger than an Uno) it is
 * built in, `save` keeps the result and it is read back at power-up. An Uno has no room for
 * either next to the solver: run the Calibration example with kCells = 2, read the two scales
 * off its `status`, and put them in below (kCountsPerPound, or one setCalibration() per cell).
 */
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>

// The serial console needs about 13 KB of flash: on wherever there is room for it.
#ifndef USE_CONSOLE
#define USE_CONSOLE ITRUSS_BOARD_BIG
#endif

using namespace itruss;

const uint8_t kCells = 2;
const uint8_t kPixelsPerMember = 12;
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
ITRUSS_REQUIRE_HX_PINS(kHxData, kCells);

const float kCountsPerPound = 27470.0f;  // see docs/CALIBRATION.md
const float kTensionLimit = 20.0f;       // pounds
const float kBucklingLimit = 12.0f;      // pounds

ArduinoHal hal;
LoadCellArray<kCells> cells(hal, ITRUSS_PIN_HX_CLOCK, kHxData);

Adafruit_NeoPixel strip(3 * kPixelsPerMember, ITRUSS_PIN_PIXELS, NEO_GRB + NEO_KHZ800);
NeoPixelSink<Adafruit_NeoPixel> pixels(strip);
Buzzer<ITRUSS_PIN_BUZZER> buzzer;
PushButton button(ITRUSS_PIN_BUTTON);

Sculpture<3, 3, 2, kCells> sculpture;  // joints, members, load points, sensors

#if USE_CONSOLE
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
#endif

void setup() {
#if USE_CONSOLE
  Serial.begin(115200);
#endif
  strip.begin();
  strip.show();
  button.begin();
#if USE_CONSOLE
  storage.begin();
#endif

  // 1. Describe the truss: a 60-60-60 triangle on a pin and a roller, with two possible
  //    loads on the apex (straight down, and sideways). Only proportions matter.
  presets::equilateralTriangle(sculpture.truss(), 0.5f);
  sculpture.truss().setCapacityAll(kTensionLimit, kBucklingLimit);

  // 2. Say where the sensors are. Cell 1 is in member 2, cell 2 is in member 1.
  sculpture.addMemberSensor(2);
  sculpture.addMemberSensor(1);

  // 3. Hardware.
  cells.begin(millis());
  cells.setCalibrationAll(kCountsPerPound);
  cells.reportTo(&sculpture.structure());
  sculpture.attachSensors(&cells);
  sculpture.attachPixels(&pixels);
  sculpture.attachAudio(&buzzer);
  // The strip runs A->B (member 0), B->C (member 1), then C->A: member 2 is defined from A to
  // C, so its pixels are mapped in reverse.
  sculpture.lights().mapMember(0, 0 * kPixelsPerMember, kPixelsPerMember);
  sculpture.lights().mapMember(1, 1 * kPixelsPerMember, kPixelsPerMember);
  sculpture.lights().mapMember(2, 2 * kPixelsPerMember, kPixelsPerMember, true);
  sculpture.lights().config().maxMilliamps = 1500;
#if USE_CONSOLE
  settings.load(settingsTargets());  // calibration and preferences kept by the console's `save`
#endif

  // 4. Solve. begin() returns an error if the truss is unstable or if the sensors cannot
  //    tell the load points apart; the console prints it in words.
  sculpture.begin(millis());
#if USE_CONSOLE
  console.begin();
#endif
  cells.tareAll();
}

void loop() {
  const uint32_t now = millis();
  sculpture.update(now);
#if USE_CONSOLE
  console.update(now);
#endif
  if (button.update(now) == PushButton::kShort) cells.tareAll();
}
