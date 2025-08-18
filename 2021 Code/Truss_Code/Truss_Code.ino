/**
 * Interactive Sculpture Truss Code - 2021 Version
 * 
 * This Arduino sketch controls an interactive truss sculpture using multiple HX711 
 * load cell sensors. The system detects tension and compression forces and provides
 * visual feedback through LEDs and an LCD display.
 * 
 * Features:
 * - Multi-load cell support (up to 3 sensors)
 * - Real-time force visualization with LEDs
 * - LCD display for force readings
 * - On-the-fly calibration capability
 * - Configurable force thresholds
 * 
 * Hardware Requirements:
 * - Arduino board (Uno, Mega, or similar)
 * - HX711 load cell amplifiers (up to 3)
 * - Load cell sensors
 * - LED indicators for visual feedback
 * - 16x2 LCD display
 * - Pushbutton for calibration
 * 
 * Pin Connections:
 * - Load Cell 1: SCK -> Pin 8, DT -> Pin 9
 * - Load Cell 2: SCK -> Pin 10, DT -> Pin 11
 * - Load Cell 3: SCK -> Pin 13, DT -> Pin 12
 * - LCD: RS->2, EN->3, D4->4, D5->5, D6->6, D7->7
 * - LEDs: Red->30, Green->31, Blue->32
 * - Button: Pin 52
 * 
 * @author Omar Waked (Original), Evan Snow (Modified)
 * @version 2.0 (Optimized and Cleaned)
 * @date 2021
 * @license MIT License
 */

#include "HX771.h"
#include "config.h"
#include <LiquidCrystal.h>

// =============================================================================
// GLOBAL VARIABLES
// =============================================================================

// Load cell instances
HX711 loadCell1(LOADCELL_DT_PIN1, LOADCELL_SCK_PIN1);
HX711 loadCell2(LOADCELL_DT_PIN2, LOADCELL_SCK_PIN2);
HX711 loadCell3(LOADCELL_DT_PIN3, LOADCELL_SCK_PIN3);

// System variables
float currentScale = DEFAULT_SCALE;           // Current calibration scale factor
unsigned long lastUpdate = 0;                 // Timer for LCD updates
int buttonState = 0;                          // Button state tracking

// LCD configuration
const int LCD_RS = 2, LCD_EN = 3, LCD_D4 = 4, LCD_D5 = 5, LCD_D6 = 6, LCD_D7 = 7;
LiquidCrystal lcd(LCD_RS, LCD_EN, LCD_D4, LCD_D5, LCD_D6, LCD_D7);

// =============================================================================
// SETUP FUNCTION
// =============================================================================

void setup() {
  // Initialize serial communication
  Serial.begin(9600);
  Serial.println("Interactive Sculpture Truss - Initializing...");
  
  // Configure LED pins
  pinMode(RED_LED, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);
  pinMode(BLUE_LED, OUTPUT);
  
  // Allow system to stabilize
  delay(1000);
  
  // Initialize load cells
  initializeLoadCells();
  
  // Initialize LCD display
  initializeLCD();
  
  Serial.println("Initialization complete. Starting main loop...");
}

// =============================================================================
// MAIN LOOP FUNCTION
// =============================================================================

void loop() {
  // Process each load cell
  processLoadCell(loadCell1, "CELL1");
  processLoadCell(loadCell2, "CELL2");
  // processLoadCell(loadCell3, "CELL3");  // Uncomment when using 3rd load cell
  
  // Check for calibration button press
  if (digitalRead(BUTTON_PIN) == HIGH) {
    performCalibration();
  }
}

// =============================================================================
// INITIALIZATION FUNCTIONS
// =============================================================================

/**
 * Initialize all load cell sensors
 */
void initializeLoadCells() {
  Serial.println("Initializing load cells...");
  
  setupLoadCell(loadCell1, "CELL1");
  loadCell1.tare();
  
  setupLoadCell(loadCell2, "CELL2");
  loadCell2.tare();
  
  // setupLoadCell(loadCell3, "CELL3");  // Uncomment when using 3rd load cell
  // loadCell3.tare();
  
  Serial.println("Load cell initialization complete.");
  Serial.println("----------------------------------------");
}

/**
 * Initialize a single load cell
 * @param loadCell HX711 instance to initialize
 * @param cellID String identifier for the load cell
 */
void setupLoadCell(HX711& loadCell, String cellID) {
  Serial.print("Setting up load cell: ");
  Serial.println(cellID);
  
  loadCell.set_scale(currentScale);
  
  // Display initial readings for verification
  Serial.print("Raw reading: ");
  Serial.println(loadCell.read());
  
  Serial.print("Average reading (20 samples): ");
  Serial.println(loadCell.read_average(20));
  
  Serial.print("Calibrated value (5 samples): ");
  Serial.println(loadCell.get_value(5));
  
  Serial.print("Weight in units (5 samples): ");
  Serial.println(loadCell.get_units(5));
  
  Serial.print("Finished setting up load cell: ");
  Serial.println(cellID);
  Serial.println("----------------------------------------");
}

/**
 * Initialize the LCD display
 */
void initializeLCD() {
  lcd.begin(16, 2);
  lcd.print("Interactive Truss");
  lcd.setCursor(0, 1);
  lcd.print("Initializing...");
  delay(4000);
  
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("SG1");
  lcd.setCursor(0, 1);
  lcd.print("SG2");
}

// =============================================================================
// MAIN PROCESSING FUNCTIONS
// =============================================================================

/**
 * Process a single load cell - read data, control LEDs, update LCD
 * @param loadCell HX711 instance to process
 * @param cellID String identifier for the load cell
 */
void processLoadCell(HX711& loadCell, String cellID) {
  loadCell.set_scale(currentScale);
  
  float currentForce = loadCell.get_units();
  int ledBrightness;
  
  if (currentForce < NEGATIVE_FLOOR) {
    // Compression detected (negative force)
    ledBrightness = constrain(
      map(abs(currentForce), 0, abs(MIN_LB), MAP_LOW, 255), 
      0, 255
    );
    
    analogWrite(GREEN_LED, ledBrightness);
    analogWrite(RED_LED, 0);
    
    Serial.print("COMPRESSION: ");
    Serial.print(currentForce, 2);
    Serial.print(" lbs in ");
    Serial.println(cellID);
    
  } else if (currentForce > POSITIVE_FLOOR) {
    // Tension detected (positive force)
    ledBrightness = constrain(
      map(currentForce, 0, MAX_LB, MAP_LOW, 255), 
      0, 255
    );
    
    analogWrite(RED_LED, ledBrightness);
    analogWrite(GREEN_LED, 0);
    
    Serial.print("TENSION: ");
    Serial.print(currentForce, 2);
    Serial.print(" lbs in ");
    Serial.println(cellID);
    
  } else {
    // No significant force detected
    analogWrite(GREEN_LED, 0);
    analogWrite(RED_LED, 0);
    
    Serial.print("No load detected in ");
    Serial.println(cellID);
  }
  
  // Update LCD display
  updateLCD(loadCell, cellID);
}

// =============================================================================
// CALIBRATION FUNCTIONS
// =============================================================================

/**
 * Perform calibration for all load cells
 */
void performCalibration() {
  Serial.println("Calibration button pressed. Starting calibration...");
  
  calibrateLoadCell(loadCell1, "CELL1");
  calibrateLoadCell(loadCell2, "CELL2");
  // calibrateLoadCell(loadCell3, "CELL3");  // Uncomment when using 3rd load cell
  
  Serial.println("Calibration complete.");
}

/**
 * Calibrate a single load cell
 * @param loadCell HX711 instance to calibrate
 * @param cellID String identifier for the load cell
 */
void calibrateLoadCell(HX711& loadCell, String cellID) {
  float massReading;
  float expectedForce;
  
  loadCell.set_scale(currentScale);
  massReading = loadCell.get_units();
  expectedForce = KNOWN_WEIGHT / CONFIG_FACTOR;
  
  Serial.print("Calibrating ");
  Serial.print(cellID);
  Serial.print(" - Current reading: ");
  Serial.println(massReading);
  
  String message;
  
  // Check if calibration is needed
  if (abs(massReading - expectedForce) <= 0.05 || abs(massReading) <= 0.05) {
    message = "No calibration needed";
    Serial.println(message);
    lcd.print(message);
  } else {
    // Perform calibration
    currentScale = loadCell.get_value() / expectedForce;
    message = "Calibration completed";
    Serial.println(message);
    lcd.print(message);
  }
}

// =============================================================================
// LCD DISPLAY FUNCTIONS
// =============================================================================

/**
 * Update the LCD display with load cell data
 * @param loadCell HX711 instance to display
 * @param cellID String identifier for the load cell
 */
void updateLCD(HX711& loadCell, String cellID) {
  if (millis() - lastUpdate >= PASSIVE_DELAY_TIME) {
    lastUpdate = millis();
    
    float currentForce = loadCell.get_units();
    int row = (cellID == "CELL1") ? 0 : 1;
    
    if (currentForce < NEGATIVE_FLOOR) {
      // Compression
      displayLCDText(row, 4, "|C|", 8, currentForce, 14, "lb");
    } else if (currentForce > POSITIVE_FLOOR) {
      // Tension
      displayLCDText(row, 4, "|T|", 8, currentForce, 14, "lb");
    } else {
      // No load
      displayLCDText(row, 4, "|NO LOAD|", 8, 0.0, 14, "");
    }
    
    delay(500);
    
    // Clear old data
    lcd.setCursor(4, 0);
    lcd.print("        ");
    lcd.setCursor(4, 1);
    lcd.print("        ");
  }
}

/**
 * Display formatted text on the LCD
 * @param row LCD row (0 or 1)
 * @param col1 First column position
 * @param forceText Force type text (|C|, |T|, |NO LOAD|)
 * @param col2 Second column position
 * @param load Force value
 * @param col3 Third column position
 * @param units Units text
 */
void displayLCDText(int row, int col1, String forceText, int col2, double load, int col3, String units) {
  if (load == 0.0) {
    lcd.setCursor(col1, row);
    lcd.print(forceText);
    lcd.setCursor(col2, row);
    lcd.print("        ");
    lcd.setCursor(col3, row);
    lcd.print(units);
  } else {
    lcd.setCursor(col1, row);
    lcd.print(forceText);
    lcd.setCursor(col2, row);
    lcd.print(load, 2);
    lcd.setCursor(col3, row);
    lcd.print(units);
  }
}
