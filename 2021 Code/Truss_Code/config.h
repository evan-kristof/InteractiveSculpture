/**
 * Interactive Sculpture Truss Code - Configuration File
 * 
 * This file contains all pin definitions, calibration constants, and configuration
 * parameters for the interactive truss sculpture project.
 * 
 * Hardware Configuration:
 * - 3 HX711 load cell amplifiers
 * - LED indicators for visual feedback
 * - LCD display for real-time readings
 * - Calibration button for on-the-fly adjustments
 * 
 * @author Omar Waked (Original)
 * @version 2.0 (Optimized and Cleaned)
 * @date 2021
 * @license MIT License
 */

#ifndef CONFIG_H
#define CONFIG_H

// =============================================================================
// HX711 LOAD CELL PIN DEFINITIONS
// =============================================================================

// Load Cell 1
#define LOADCELL_SCK_PIN1 8    // Clock pin for load cell 1
#define LOADCELL_DT_PIN1  9    // Data pin for load cell 1

// Load Cell 2  
#define LOADCELL_SCK_PIN2 10   // Clock pin for load cell 2
#define LOADCELL_DT_PIN2  11   // Data pin for load cell 2

// Load Cell 3
#define LOADCELL_SCK_PIN3 13   // Clock pin for load cell 3
#define LOADCELL_DT_PIN3  12   // Data pin for load cell 3

// =============================================================================
// LOAD CELL CALIBRATION PARAMETERS
// =============================================================================

// Calibration scale factor (varies by load cell type)
// - Larger S-type load cell: ~19470
// - Smaller round load cell: ~27470
const float DEFAULT_SCALE = 27470.0f;

// Calibration constants
const float KNOWN_WEIGHT = 0.2969f;        // Known weight in pounds for calibration
const float CONFIG_FACTOR = 1.73f;          // Geometric configuration factor
                                           // - 60-60-60 triangle: 1.73
                                           // - 45-45-90 triangle: 1.41
                                           // - 30-60-90 triangle: 2.00

// =============================================================================
// FORCE THRESHOLDS AND LIMITS
// =============================================================================

// Expected load ranges (in pounds)
const float MIN_LB = -30.0f;               // Maximum expected compression load
const float MAX_LB = 30.0f;                // Maximum expected tension load

// Force detection thresholds
const float MAP_LOW = 0.0f;                // Minimum LED brightness value
const float NEGATIVE_FLOOR = -0.10f;       // Compression threshold (negative force)
const float POSITIVE_FLOOR = 0.10f;        // Tension threshold (positive force)

// =============================================================================
// LED PIN DEFINITIONS
// =============================================================================

// Load Cell 1 LEDs
#define RED_LED    30    // Tension indicator
#define GREEN_LED  31    // Compression indicator  
#define BLUE_LED   32    // Status indicator

// Load Cell 2 LEDs
#define RED_LED_2    33    // Tension indicator
#define GREEN_LED_2  34    // Compression indicator
#define BLUE_LED_2   35    // Status indicator

// Load Cell 3 LEDs
#define RED_LED_3    36    // Tension indicator
#define GREEN_LED_3  37    // Compression indicator
#define BLUE_LED_3   38    // Status indicator

// =============================================================================
// LCD AND USER INTERFACE
// =============================================================================

// LCD update timing
const long PASSIVE_DELAY_TIME = 0;          // LCD update delay in milliseconds

// Calibration button
#define BUTTON_PIN 52                       // Pushbutton pin for calibration

#endif /* CONFIG_H */
