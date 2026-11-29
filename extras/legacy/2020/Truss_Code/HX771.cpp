/**
 * HX711 Load Cell Amplifier Library Implementation
 * 
 * This file contains the implementation of the HX711 class for communicating
 * with HX711 24-bit analog-to-digital converter chips used with load cells.
 * 
 * @author Bogdan Necula (Original)
 * @version 1.0
 * @date 2018
 * @license MIT License
 */

#include <Arduino.h>
#include "HX771.h"

// =============================================================================
// CONSTRUCTOR AND DESTRUCTOR
// =============================================================================

/**
 * Constructor - initialize HX711 with specified pins and gain
 * @param dout Data output pin
 * @param pd_sck Power down and serial clock input pin
 * @param gain Gain factor (128, 64, or 32)
 */
HX711::HX711(byte dout, byte pd_sck, byte gain) {
  PD_SCK = pd_sck;
  DOUT = dout;
  
  // Configure pins
  pinMode(PD_SCK, OUTPUT);
  pinMode(DOUT, INPUT);
  
  // Set initial gain
  set_gain(gain);
}

/**
 * Destructor
 */
HX711::~HX711() {
  // Cleanup if needed
}

// =============================================================================
// PUBLIC METHODS
// =============================================================================

/**
 * Check if HX711 is ready for data retrieval
 * @return true if data is ready, false otherwise
 */
bool HX711::is_ready() {
  return digitalRead(DOUT) == LOW;
}

/**
 * Set the gain factor for the next reading
 * @param gain Gain factor: 128 or 64 for channel A, 32 for channel B
 */
void HX711::set_gain(byte gain) {
  switch (gain) {
    case 128:   // Channel A, gain factor 128
      GAIN = 1;
      break;
    case 64:    // Channel A, gain factor 64
      GAIN = 3;
      break;
    case 32:    // Channel B, gain factor 32
      GAIN = 2;
      break;
    default:    // Default to 128 if invalid gain specified
      GAIN = 1;
      break;
  }

  // Prepare for next reading
  digitalWrite(PD_SCK, LOW);
  read();
}

/**
 * Wait for chip to be ready and return a reading
 * @return Raw 24-bit ADC reading
 */
long HX711::read() {
  // Wait for the chip to become ready
  while (!is_ready());

  byte data[3];

  // Pulse the clock pin 24 times to read the data
  for (byte j = 3; j--;) {
    for (char i = 8; i--;) {
      digitalWrite(PD_SCK, HIGH);
      bitWrite(data[j], i, digitalRead(DOUT));
      digitalWrite(PD_SCK, LOW);
    }
  }

  // Set the channel and gain factor for the next reading
  for (int i = 0; i < GAIN; i++) {
    digitalWrite(PD_SCK, HIGH);
    digitalWrite(PD_SCK, LOW);
  }

  // Convert to signed 24-bit value
  data[2] ^= 0x80;

  return ((uint32_t) data[2] << 16) | ((uint32_t) data[1] << 8) | (uint32_t) data[0];
}

/**
 * Return average reading from multiple samples
 * @param times Number of readings to average
 * @return Average raw reading
 */
long HX711::read_average(byte times) {
  long sum = 0;
  for (byte i = 0; i < times; i++) {
    sum += read();
  }
  return sum / times;
}

/**
 * Return calibrated value (reading - offset)
 * @param times Number of readings to average
 * @return Calibrated value
 */
double HX711::get_value(byte times) {
  return read_average(times) - OFFSET;
}

/**
 * Return weight in calibrated units
 * @param times Number of readings to average
 * @return Weight in calibrated units
 */
float HX711::get_units(byte times) {
  return get_value(times) / SCALE;
}

/**
 * Set the offset value for tare weight
 * @param times Number of times to read tare value
 */
void HX711::tare(byte times) {
  double sum = read_average(times);
  set_offset(sum);
}

/**
 * Set the scale value for unit conversion
 * @param scale Scale factor obtained through calibration
 */
void HX711::set_scale(float scale) {
  SCALE = scale;
}

/**
 * Set the offset value
 * @param offset Offset value
 */
void HX711::set_offset(long offset) {
  OFFSET = offset;
}

/**
 * Put the chip into power down mode
 */
void HX711::power_down() {
  digitalWrite(PD_SCK, LOW);
  digitalWrite(PD_SCK, HIGH); 
}

/**
 * Wake up the chip from power down mode
 */
void HX711::power_up() {
  digitalWrite(PD_SCK, LOW);  
}
