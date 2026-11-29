/**
 * HX711 Load Cell Amplifier Library Header
 * 
 * This library provides an interface for the HX711 24-bit analog-to-digital converter
 * used with load cell sensors. It handles the communication protocol and provides
 * methods for reading weight data and calibration.
 * 
 * Features:
 * - 24-bit ADC reading
 * - Configurable gain settings (128, 64, 32)
 * - Tare functionality for zero calibration
 * - Scale calibration for weight conversion
 * - Power management functions
 * 
 * @author Bogdan Necula (Original)
 * @version 1.0
 * @date 2018
 * @license MIT License
 */

#ifndef HX771_H
#define HX771_H

#if ARDUINO >= 100
#include "Arduino.h"
#else
#include "WProgram.h"
#endif

/**
 * HX711 class for load cell amplifier communication
 */
class HX711
{
  private:
    byte PD_SCK;  // Power Down and Serial Clock Input Pin
    byte DOUT;    // Serial Data Output Pin
    byte GAIN;    // Amplification factor
    long OFFSET;  // Used for tare weight
    float SCALE;  // Used to return weight in desired units

  public:
    /**
     * Constructor - define clock and data pin, channel, and gain factor
     * @param dout Data output pin
     * @param pd_sck Power down and serial clock input pin
     * @param gain Gain factor: 128 or 64 for channel A, 32 for channel B
     */
    HX711(byte dout, byte pd_sck, byte gain = 128);

    /**
     * Destructor
     */
    virtual ~HX711();

    /**
     * Check if HX711 is ready for data retrieval
     * @return true if data is ready, false otherwise
     */
    bool is_ready();

    /**
     * Set the gain factor (takes effect after next read())
     * @param gain Gain factor: 128 or 64 for channel A, 32 for channel B
     */
    void set_gain(byte gain = 128);

    /**
     * Wait for chip to be ready and return a reading
     * @return Raw ADC reading
     */
    long read();

    /**
     * Return average reading from multiple samples
     * @param times Number of readings to average
     * @return Average raw reading
     */
    long read_average(byte times = 10);

    /**
     * Return calibrated value (reading - offset)
     * @param times Number of readings to average
     * @return Calibrated value
     */
    double get_value(byte times = 1);

    /**
     * Return weight in calibrated units
     * @param times Number of readings to average
     * @return Weight in calibrated units
     */
    float get_units(byte times = 1);

    /**
     * Set the offset value for tare weight
     * @param times Number of times to read tare value
     */
    void tare(byte times = 10);

    /**
     * Set the scale value for unit conversion
     * @param scale Scale factor obtained through calibration
     */
    void set_scale(float scale = 1.0f);

    /**
     * Set the offset value
     * @param offset Offset value
     */
    void set_offset(long offset = 0);

    /**
     * Put the chip into power down mode
     */
    void power_down();

    /**
     * Wake up the chip from power down mode
     */
    void power_up();
};

#endif /* HX771_H */
