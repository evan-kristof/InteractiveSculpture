/*
 * SelfTest - check the wiring of a new build, one subsystem at a time.
 *
 * Open the serial monitor at 115200 baud and watch. The test repeats forever:
 *
 *   1. LEDs       every LED red, then green, then blue, then a moving white dot.
 *                 A wrong colour order (e.g. red and green swapped) shows up immediately.
 *   2. Sound      each effect in turn, with its name.
 *   3. Load cells five seconds of readings per cell: sample rate, average, noise, and a clear
 *                 message for a cell that is not answering.
 *   4. Button     reports presses for five seconds.
 *
 * Nothing here needs calibration, and missing parts are simply reported, so it is safe to run
 * on a half-finished build. docs/BRINGUP.md lists what "good" looks like for each step.
 */
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>

using namespace itruss;

const uint16_t kPixels = 36;  // number of LEDs on the strip
const uint8_t kCells = 3;     // number of HX711 amplifiers
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
ITRUSS_REQUIRE_HX_PINS(kHxData, kCells);

ArduinoHal hal;
LoadCellArray<kCells> cells(hal, ITRUSS_PIN_HX_CLOCK, kHxData);
Adafruit_NeoPixel strip(kPixels, ITRUSS_PIN_PIXELS, NEO_GRB + NEO_KHZ800);
Buzzer<ITRUSS_PIN_BUZZER> buzzer;
PushButton button(ITRUSS_PIN_BUTTON);

void fillStrip(uint8_t r, uint8_t g, uint8_t b) {
  for (uint16_t i = 0; i < kPixels; ++i) strip.setPixelColor(i, r, g, b);
  strip.show();
}

void testLeds() {
  Serial.println(F("\n[1/4] LEDs: red, green, blue, then a white dot running along the strip"));
  fillStrip(40, 0, 0);
  delay(700);
  fillStrip(0, 40, 0);
  delay(700);
  fillStrip(0, 0, 40);
  delay(700);
  for (uint16_t i = 0; i < kPixels; ++i) {
    strip.clear();
    strip.setPixelColor(i, 60, 60, 60);
    strip.show();
    delay(25);
  }
  strip.clear();
  strip.show();
  Serial.print(F("      "));
  Serial.print(kPixels);
  Serial.println(F(" LEDs driven. Colours in the wrong order? Change NEO_GRB in the sketch."));
}

void playAndWait(uint8_t sound, const __FlashStringHelper* name) {
  Serial.print(F("      "));
  Serial.println(name);
  buzzer.play(sound, 200, 128);
  const uint32_t start = millis();
  do {
    buzzer.update(millis());
    delay(1);
  } while (buzzer.busy() || millis() - start < 150);
  delay(350);
}

void testSound() {
  Serial.println(F("\n[2/4] Sound"));
  playAndWait(kSoundBoot, F("boot"));
  playAndWait(kSoundTouch, F("touch"));
  playAndWait(kSoundCreak, F("creak (a single tick)"));
  playAndWait(kSoundWarning, F("warning"));
  playAndWait(kSoundSnap, F("snap (tension)"));
  playAndWait(kSoundBuckle, F("buckle (compression)"));
  playAndWait(kSoundCollapse, F("collapse"));
  playAndWait(kSoundHeal, F("heal"));
  playAndWait(kSoundFault, F("fault"));
  playAndWait(kSoundTare, F("tare"));
}

void testCells() {
  Serial.println(F("\n[3/4] Load cells: 5 s of raw readings (leave the sculpture alone)"));
  uint16_t samples[kCells];
  int32_t lowest[kCells];
  int32_t highest[kCells];
  float sum[kCells];
  for (uint8_t i = 0; i < kCells; ++i) {
    samples[i] = 0;
    lowest[i] = 0x7FFFFFFFL;
    highest[i] = -0x7FFFFFFFL;
    sum[i] = 0.0f;
  }

  const uint32_t start = millis();
  while (millis() - start < 5000) {
    yield();  // an ESP8266 resets itself if loop() keeps it busy for seconds
    cells.bank().poll(millis());
    for (uint8_t i = 0; i < kCells; ++i) {
      if (!cells.bank().takeFresh(i)) continue;
      const int32_t raw = cells.bank().raw(i);
      ++samples[i];
      sum[i] += (float)raw;
      if (raw < lowest[i]) lowest[i] = raw;
      if (raw > highest[i]) highest[i] = raw;
    }
  }

  for (uint8_t i = 0; i < kCells; ++i) {
    Serial.print(F("      cell "));
    Serial.print(i + 1);
    if (samples[i] == 0) {
      Serial.println(F(": NO DATA - check power, the DOUT wire and the shared SCK wire"));
      continue;
    }
    Serial.print(F(": "));
    Serial.print(samples[i] / 5);
    Serial.print(F(" samples/s, average "));
    Serial.print((long)(sum[i] / (float)samples[i]));
    Serial.print(F(", noise "));
    Serial.print((long)(highest[i] - lowest[i]));
    Serial.print(F(" counts"));
    if (lowest[i] <= -8388607L || highest[i] >= 8388607L) {
      Serial.print(F("  <- railed: load cell wires open or swapped"));
    } else if (highest[i] == lowest[i]) {
      Serial.print(F("  <- frozen: the amplifier answers but sees no bridge"));
    }
    Serial.println();
  }
  Serial.println(F("      Expect 10 (or 80) samples/s and a few hundred counts of noise at most."));
}

void testButton() {
  Serial.println(F("\n[4/4] Button: press it now (5 s)"));
  const uint32_t start = millis();
  bool seen = false;
  while (millis() - start < 5000) {
    yield();
    const PushButton::Press press = button.update(millis());
    if (press == PushButton::kShort) Serial.println(F("      short press"));
    if (press == PushButton::kLong) Serial.println(F("      long press"));
    seen = seen || press != PushButton::kNone;
  }
  if (!seen) Serial.println(F("      no press seen"));
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) {
    // boards with native USB: give the serial monitor a moment to connect
  }
  strip.begin();
  strip.show();
  button.begin();
  cells.begin(millis());

  Serial.println(F("Interactive Truss self-test - board profile: " ITRUSS_BOARD_NAME));
  Serial.print(F("pixels on "));
  Serial.print(ITRUSS_PIN_PIXELS);
  Serial.print(F(", buzzer on "));
  Serial.print(ITRUSS_PIN_BUZZER);
  Serial.print(F(", button on "));
  Serial.print(ITRUSS_PIN_BUTTON);
  Serial.print(F(", HX711 clock on "));
  Serial.println(ITRUSS_PIN_HX_CLOCK);
}

void loop() {
  testLeds();
  testSound();
  testCells();
  testButton();
  Serial.println(F("\n--- done, starting over ---"));
  delay(1500);
}
