/*
 * PrattBridge - five load cells drive a 23-member bridge.
 *
 *        7 ------- 8 ------- 9 ------ 10 ------ 11          top chord
 *       /|  \      |  \   /  |  \   /  |      / | \
 *      / |    \    |    X    |    X    |    /   |  \         X = cross-braced centre panels
 *     /  |      \  |  /   \  |  /   \  |  /     |   \
 *    0 - 1 ------- 2 ------- 3 ------- 4 ------- 5 - 6       bottom chord
 *   pin  ^         ^         ^         ^         ^  roller
 *        L1        L2        L3        L4        L5          hangers / push pads with a load cell
 *
 * Each of the five interior bottom joints has a hanger (or a push pad) on an S-type load cell.
 * The cells measure what people apply; the solver turns that into the force in all 23 members
 * and the LEDs show it. The two centre panels are cross-braced, which makes the truss
 * redundant: when one diagonal snaps the load visibly re-routes through its partner, until
 * that goes too.
 *
 * Needs more memory than a classic Uno has: Mega 2560, Uno R4, Nano Every, any ESP32, a Pico,
 * a Teensy, ...
 *
 * Wiring (pins from the board profile, see docs/BOARDS.md)
 *   all HX711 SCK    -> ITRUSS_PIN_HX_CLOCK
 *   HX711 DOUT 1..5  -> ITRUSS_PIN_HX_DATA[0..4]      hanger L1 .. L5
 *   WS2812B data     -> ITRUSS_PIN_PIXELS             strip laid in member order, see
 *                                                     docs/WIRING.md for the routing
 *   buzzer           -> ITRUSS_PIN_BUZZER             or a DFPlayer Mini: set USE_DFPLAYER
 *   button to GND    -> ITRUSS_PIN_BUTTON             short = tare, long = heal now
 *
 * Serial console at 115200 baud: type `help`.
 */
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>

#if !ITRUSS_BOARD_BIG
#error "PrattBridge needs more RAM than an Uno/Nano has. Try ClassicTriangle on this board."
#endif

// Recorded sound effects from a DFPlayer Mini instead of the buzzer. Connect the module's RX
// (through 1 kOhm) to the TX pin of DFPLAYER_PORT (on the ESP32 family: ITRUSS_PIN_DF_TX)
// and copy the folder extras/sounds/sdcard/mp3 to the root of the card.
#ifndef USE_DFPLAYER
#define USE_DFPLAYER 0
#endif
#ifndef DFPLAYER_PORT
#define DFPLAYER_PORT Serial1
#endif

using namespace itruss;

// ---- what is connected ---------------------------------------------------------------------
const uint8_t kPanels = 6;
const uint8_t kJoints = 12;
const uint8_t kMembers = 23;
const uint8_t kCells = 5;
const uint8_t kPixelsPerMember = 10;
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
ITRUSS_REQUIRE_HX_PINS(kHxData, kCells);

// ---- calibration and limits (pounds) -------------------------------------------------------
const float kCountsPerPound = 19470.0f;  // S-type cell of the 2021 build; see docs/CALIBRATION.md
const float kCellRatingPounds = 110.0f;  // 50 kg cells: the alarm sounds at 90 % of this
const float kTensionLimit = 40.0f;       // every member "ruptures" at this force
const float kBucklingLimit = 30.0f;      // a panel-length member "buckles" at this force;
                                         // longer members buckle earlier (Euler: 1 / L^2)
const uint16_t kLedBudgetMilliamps = 6000;

// ---- objects ---------------------------------------------------------------------------------
ArduinoHal hal;
LoadCellArray<kCells> cells(hal, ITRUSS_PIN_HX_CLOCK, kHxData);

Adafruit_NeoPixel strip(kMembers * kPixelsPerMember, ITRUSS_PIN_PIXELS, NEO_GRB + NEO_KHZ800);
NeoPixelSink<Adafruit_NeoPixel> pixels(strip);
PushButton button(ITRUSS_PIN_BUTTON);

#if USE_DFPLAYER
StreamPort dfPort(DFPLAYER_PORT);
DfPlayer audio(dfPort);
#else
Buzzer<ITRUSS_PIN_BUZZER> audio;
#endif

Sculpture<kJoints, kMembers, kCells, kCells> sculpture;
Demo<kCells> demo;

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
  t.demo = &demo;
  t.settings = &settings;
  return t;
}
Console console(serialPort, consoleTargets());

void setup() {
  Serial.begin(115200);
  strip.begin();
  strip.show();
  button.begin();
  storage.begin();
#if USE_DFPLAYER
#if defined(ARDUINO_ARCH_ESP32)
  DFPLAYER_PORT.begin(9600, SERIAL_8N1, ITRUSS_PIN_DF_RX, ITRUSS_PIN_DF_TX);
#else
  DFPLAYER_PORT.begin(9600);
#endif
  audio.begin(24, millis());  // volume 0..30
#endif

  // 1. The truss: six 0.30 m panels, 0.30 m high, centre panels cross-braced.
  presets::pratt(sculpture.truss(), kPanels, 0.30f, 0.30f, true);
  sculpture.truss().setCapacityBySlenderness(kTensionLimit, kBucklingLimit, 0.30f);

  // 2. One load cell under each of the five load points the preset created.
  for (uint8_t i = 0; i < kCells; ++i) sculpture.addLoadSensor(i);

  // 3. Load cells. Hangers pull down on the joints, which the preset counts as positive.
  cells.begin(millis());
  cells.setCalibrationAll(kCountsPerPound);
  cells.setRatedCapacityAll(kCellRatingPounds);
  cells.setZeroTrackingAll(0.1f);
  cells.reportTo(&sculpture.structure());

  // 4. Lights and sound.
  sculpture.attachSensors(&cells);
  sculpture.attachPixels(&pixels);
  sculpture.attachAudio(&audio);
  sculpture.lights().mapEvenly(kMembers, kPixelsPerMember);
  sculpture.lights().config().maxMilliamps = kLedBudgetMilliamps;

  settings.load(settingsTargets());
  sculpture.begin(millis());
  console.begin();
  cells.tareAll();
}

void loop() {
  const uint32_t now = millis();
  demo.update(sculpture.structure(), now);  // only active after `demo on` on the console
  sculpture.update(now);
  console.update(now);

  switch (button.update(now)) {
    case PushButton::kShort:
      cells.tareAll();
      break;
    case PushButton::kLong:
      sculpture.structure().heal(now);
      break;
    default:
      break;
  }
}
