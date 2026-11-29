/*
 * SimulatedDemo - the whole show with no load cells at all.
 *
 * Start here. All this sketch needs is a board, a strip of WS2812B LEDs and (optionally) a
 * buzzer. A built-in script pushes on an imaginary truss so you can watch and hear what the
 * library does: members colouring up, the flow of the bands, the warning pulse, the snap, the
 * collapse and the self-heal. It is also the quickest test of a new LED and sound installation
 * and makes a good unattended exhibition loop.
 *
 *   - classic Uno / Nano / Leonardo: three members, as in ClassicTriangle (36 LEDs at 12 per
 *                                    member)
 *   - anything bigger:               the 23-member cross-braced Pratt bridge (184 LEDs at 8
 *                                    per member; fewer LEDs simply show fewer members)
 *
 * Wiring
 *   LED strip data -> ITRUSS_PIN_PIXELS   (Uno: D6, ESP32: GPIO16, Pico: GP16; docs/BOARDS.md)
 *   buzzer         -> ITRUSS_PIN_BUZZER   (Uno: D9, ESP32: GPIO25, Pico: GP17)
 *   LED power      -> a 5 V supply sized for your strip; never from the board's 5 V pin for
 *                     more than a handful of LEDs. kLedBudgetMilliamps caps the draw.
 */
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>

using namespace itruss;

const uint16_t kLedBudgetMilliamps = 800;  // raise to what your supply can deliver

#if ITRUSS_BOARD_BIG

// ---- 6-panel Pratt truss with a cross-braced centre: 12 joints, 23 members, 5 load points --
const uint8_t kMembers = 23;
const uint8_t kLoadPoints = 5;
const uint8_t kPixelsPerMember = 8;
Sculpture<12, kMembers, kLoadPoints, kLoadPoints> sculpture;
Demo<kLoadPoints> demo;

void describeTruss() {
  presets::pratt(sculpture.truss(), 6, 0.30f, 0.30f, true);
  // Tension limit 40, buckling limit 30 for a panel-length member and less for longer ones.
  sculpture.truss().setCapacityBySlenderness(40.0f, 30.0f, 0.30f);
}

#else

// ---- small boards: three members in direct mode (no solver, so it fits in 32 KB) ------------
const uint8_t kMembers = 3;
const uint8_t kPixelsPerMember = 12;
DirectSculpture<kMembers> sculpture;
Demo<kMembers> demo;

void describeTruss() {
  sculpture.setCapacityAll(20.0f, 12.0f);
  sculpture.behavior().directCollapseCount = 1;  // a triangle has no spare members
}

#endif

Adafruit_NeoPixel strip(kMembers * kPixelsPerMember, ITRUSS_PIN_PIXELS, NEO_GRB + NEO_KHZ800);
NeoPixelSink<Adafruit_NeoPixel> pixels(strip);
BuzzerAudio buzzer(ITRUSS_PIN_BUZZER);

void setup() {
  strip.begin();
  strip.show();

  describeTruss();
  sculpture.attachPixels(&pixels);
  sculpture.attachAudio(&buzzer);
  sculpture.lights().mapEvenly(kMembers, kPixelsPerMember);
  sculpture.lights().config().maxMilliamps = kLedBudgetMilliamps;

  sculpture.begin(millis());
  demo.start(sculpture.structure(), millis());
}

void loop() {
  const uint32_t now = millis();
  demo.update(sculpture.structure(), now);  // imaginary hands
  sculpture.update(now);                    // structure, lights, sound
}
