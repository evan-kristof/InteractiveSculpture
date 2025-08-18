/**
 * Interactive Sculpture Truss Code - 2020 Version
 * 
 * This Arduino sketch controls an interactive truss sculpture using HX711 load cell sensors.
 * The system detects tension and compression forces and provides visual feedback through LEDs.
 * 
 * Hardware Requirements:
 * - Arduino board (Uno, Nano, or similar)
 * - HX711 load cell amplifier
 * - Load cell sensor(s)
 * - LED indicators for visual feedback
 * 
 * Pin Connections:
 * - Load Cell 1: SCK -> Pin 2, DOUT -> Pin 3
 * - LED 1 (Compression): Pin 6
 * - LED 2 (Tension): Pin 7
 * 
 * @author Chris Larson (Original)
 * @version 2.0 (Optimized and Cleaned)
 * @date 2020
 */

#include "HX771.h"

// =============================================================================
// CONFIGURATION CONSTANTS
// =============================================================================

// Load cell calibration and mapping parameters
const float CALIBRATION_FACTOR = -7050.0f;  // Calibration factor for load cell
const int MAP_LOW = 150;                    // Minimum LED brightness value
const float MIN_LB = -150.0f;               // Maximum expected tension load (lbs)
const float MAX_LB = 100.0f;                // Maximum expected compression load (lbs)
const float NEGATIVE_FLOOR = -5.0f;         // Minimum force threshold for tension detection
const float POSITIVE_FLOOR = 5.0f;          // Minimum force threshold for compression detection
const int LOOP_DELAY = 30;                  // Delay between loop iterations (ms)

// Pin definitions
const int LOADCELL_SCK_PIN1 = 2;            // Clock pin for load cell 1
const int LOADCELL_DOUT_PIN1 = 3;           // Data pin for load cell 1
const int COMPRESSION_LED_PIN = 6;          // LED pin for compression indication
const int TENSION_LED_PIN = 7;              // LED pin for tension indication

// =============================================================================
// GLOBAL VARIABLES
// =============================================================================

HX711 loadCell1(LOADCELL_DOUT_PIN1, LOADCELL_SCK_PIN1);

// =============================================================================
// SETUP FUNCTION
// =============================================================================

void setup() {
  // Initialize serial communication for debugging
  Serial.begin(9600);
  Serial.println("Interactive Sculpture Truss - Initializing...");
  
  // Allow system to stabilize
  delay(50);
  
  // Configure LED pins as outputs
  pinMode(COMPRESSION_LED_PIN, OUTPUT);
  pinMode(TENSION_LED_PIN, OUTPUT);
  
  // Initialize load cell
  initializeLoadCell();
  
  Serial.println("Initialization complete. Starting main loop...");
  delay(1000);
}

// =============================================================================
// MAIN LOOP FUNCTION
// =============================================================================

void loop() {
  // Update load cell calibration
  loadCell1.set_scale(CALIBRATION_FACTOR);
  
  // Read and display sensor data
  displaySensorReadings();
  
  // Process force readings and control LEDs
  processForceReadings();
  
  // Delay before next iteration
  delay(1000);
}

// =============================================================================
// HELPER FUNCTIONS
// =============================================================================

/**
 * Initialize the load cell sensor
 */
void initializeLoadCell() {
  Serial.println("Initializing load cell...");
  
  // Display initial readings
  Serial.print("Raw reading: ");
  Serial.println(loadCell1.read());
  
  Serial.print("Average reading (20 samples): ");
  Serial.println(loadCell1.read_average(20));
  
  Serial.print("Calibrated value (5 samples): ");
  Serial.println(loadCell1.get_value(5));
  
  Serial.print("Weight in units (5 samples): ");
  Serial.println(loadCell1.get_units(5), 1);
  
  // Set initial scale and tare
  loadCell1.set_scale(2280.0f);
  loadCell1.tare();
  
  Serial.println("Load cell initialization complete.");
  Serial.println("----------------------------------------");
}

/**
 * Display current sensor readings
 */
void displaySensorReadings() {
  Serial.print("Sensor reading: ");
  Serial.print(loadCell1.get_units(), 1);
  Serial.print(" lbs | Average (10 samples): ");
  Serial.println(loadCell1.get_units(10), 1);
  Serial.println();
}

/**
 * Process force readings and control LED indicators
 */
void processForceReadings() {
  float currentForce = loadCell1.get_units();
  int ledBrightness;
  
  if (currentForce < NEGATIVE_FLOOR) {
    // Compression detected (negative force)
    ledBrightness = constrain(
      map(abs(currentForce), 0, abs(MIN_LB), MAP_LOW, 255), 
      0, 255
    );
    
    analogWrite(COMPRESSION_LED_PIN, ledBrightness);
    analogWrite(TENSION_LED_PIN, 0);
    
    Serial.print("COMPRESSION detected: ");
    Serial.print(currentForce, 1);
    Serial.print(" lbs | LED brightness: ");
    Serial.println(ledBrightness);
    
  } else if (currentForce > POSITIVE_FLOOR) {
    // Tension detected (positive force)
    ledBrightness = constrain(
      map(currentForce, 0, MAX_LB, MAP_LOW, 255), 
      0, 255
    );
    
    analogWrite(COMPRESSION_LED_PIN, 0);
    analogWrite(TENSION_LED_PIN, ledBrightness);
    
    Serial.print("TENSION detected: ");
    Serial.print(currentForce, 1);
    Serial.print(" lbs | LED brightness: ");
    Serial.println(ledBrightness);
    
  } else {
    // No significant force detected
    analogWrite(COMPRESSION_LED_PIN, 0);
    analogWrite(TENSION_LED_PIN, 0);
    
    Serial.println("No significant load detected");
  }
  
  delay(LOOP_DELAY);
}
