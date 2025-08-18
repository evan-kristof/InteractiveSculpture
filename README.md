# Interactive Sculpture Truss Project

## Overview

The Interactive Sculpture Truss is a CEE Capstone Project that demonstrates structural engineering principles through an interactive, Arduino-controlled truss system. The project uses load cell sensors to detect tension and compression forces in truss members and provides real-time visual feedback through LEDs and an LCD display.

## Project Structure

```
InteractiveSculpture/
├── 2020 Code/                    # Original 2020 implementation
│   └── Truss_Code/
│       ├── Truss_Code.ino        # Main Arduino sketch (single load cell)
│       ├── HX771.h               # HX711 library header
│       └── HX771.cpp             # HX711 library implementation
├── 2021 Code/                    # Enhanced 2021 implementation
│   └── Truss_Code/
│       ├── Truss_Code.ino        # Main Arduino sketch (multi-load cell)
│       ├── config.h               # Configuration and pin definitions
│       ├── HX711.h               # HX711 library header
│       └── HX771.cpp             # HX711 library implementation
└── README.md                      # This documentation file
```

## Hardware Requirements

### Core Components
- **Arduino Board**: Uno, Nano, Mega, or similar
- **HX711 Load Cell Amplifier**: 24-bit ADC for load cell signal processing
- **Load Cell Sensors**: Strain gauge-based force sensors
- **Power Supply**: 5V DC power for Arduino and sensors

### 2020 Version (Basic)
- 1 HX711 load cell amplifier
- 1 load cell sensor
- 2 LEDs (red for tension, green for compression)

### 2021 Version (Advanced)
- 3 HX711 load cell amplifiers
- 3 load cell sensors
- 6 LEDs (2 per load cell: red for tension, green for compression)
- 16x2 LCD display
- Pushbutton for calibration

## Pin Connections

### 2020 Version
| Component | Pin | Description |
|-----------|-----|-------------|
| Load Cell 1 SCK | 2 | Clock signal |
| Load Cell 1 DOUT | 3 | Data output |
| Compression LED | 6 | Green LED for compression |
| Tension LED | 7 | Red LED for tension |

### 2021 Version
| Component | Pin | Description |
|-----------|-----|-------------|
| Load Cell 1 SCK | 8 | Clock signal |
| Load Cell 1 DT | 9 | Data output |
| Load Cell 2 SCK | 10 | Clock signal |
| Load Cell 2 DT | 11 | Data output |
| Load Cell 3 SCK | 13 | Clock signal |
| Load Cell 3 DT | 12 | Data output |
| LCD RS | 2 | Register select |
| LCD EN | 3 | Enable |
| LCD D4-D7 | 4-7 | Data pins |
| Red LED 1 | 30 | Tension indicator |
| Green LED 1 | 31 | Compression indicator |
| Blue LED 1 | 32 | Status indicator |
| Calibration Button | 52 | Pushbutton input |

## Software Features

### 2020 Version
- Single load cell support
- Basic force detection (tension/compression)
- LED brightness proportional to force magnitude
- Serial monitor output for debugging
- Simple calibration system

### 2021 Version
- Multi-load cell support (up to 3 sensors)
- Advanced force detection with configurable thresholds
- Real-time LCD display of force readings
- On-the-fly calibration capability
- Configurable force thresholds and limits
- Enhanced error handling and validation

## Installation and Setup

### Prerequisites
1. Arduino IDE (version 1.8.x or later)
2. Required libraries:
   - `HX711` (included in project)
   - `LiquidCrystal` (built-in Arduino library)

### Setup Instructions
1. **Clone or download** the project files
2. **Open Arduino IDE** and navigate to the desired version folder
3. **Open the main sketch** (`Truss_Code.ino`)
4. **Connect hardware** according to pin connection tables
5. **Upload the sketch** to your Arduino board
6. **Open Serial Monitor** (9600 baud) to view debug output

### Calibration
The system requires calibration to accurately measure forces:

1. **Initial Calibration**: Use known weights to determine the scale factor
2. **Tare Function**: Zero the sensors when no load is applied
3. **Runtime Calibration**: Use the calibration button (2021 version) for adjustments

## Configuration

### Force Thresholds
- `NEGATIVE_FLOOR`: Minimum compression force to activate LEDs
- `POSITIVE_FLOOR`: Minimum tension force to activate LEDs
- `MIN_LB`/`MAX_LB`: Expected force range for LED brightness mapping

### Load Cell Parameters
- `DEFAULT_SCALE`: Calibration scale factor (varies by load cell type)
- `KNOWN_WEIGHT`: Reference weight for calibration
- `CONFIG_FACTOR`: Geometric configuration factor for truss setup

## Usage

### Basic Operation
1. **Power on** the Arduino system
2. **Wait for initialization** (check Serial Monitor)
3. **Apply forces** to the truss members
4. **Observe LED feedback**:
   - Red LED: Tension detected
   - Green LED: Compression detected
   - Brightness: Proportional to force magnitude

### Advanced Features (2021 Version)
- **LCD Display**: Real-time force readings for each load cell
- **Calibration Button**: Press to recalibrate all sensors
- **Multi-Sensor Support**: Monitor up to 3 truss members simultaneously

## Troubleshooting

### Common Issues
1. **No Serial Output**: Check baud rate (9600) and USB connection
2. **Incorrect Readings**: Verify calibration and tare settings
3. **LEDs Not Working**: Check pin connections and power supply
4. **Load Cell Errors**: Verify wiring and sensor connections

### Debug Information
- Serial Monitor provides detailed initialization and runtime information
- Check pin definitions in `config.h` (2021 version)
- Verify hardware connections against pin tables

## Technical Details

### HX711 Library
The project includes a custom HX711 library implementation with:
- 24-bit ADC reading capability
- Configurable gain settings (128, 64, 32)
- Power management functions
- Tare and calibration support

### Force Detection Algorithm
1. **Raw Reading**: Get ADC value from HX711
2. **Calibration**: Apply scale factor and offset
3. **Threshold Check**: Compare against force thresholds
4. **LED Control**: Map force to LED brightness
5. **Display Update**: Update LCD and Serial output

## Development History

- **2020**: Initial implementation with single load cell
- **2021**: Enhanced multi-sensor system with LCD display
- **2024**: Code optimization, documentation, and cleanup

## Contributing

To contribute to this project:
1. Fork the repository
2. Create a feature branch
3. Make your changes
4. Test thoroughly
5. Submit a pull request

## License

This project is licensed under the MIT License - see the LICENSE file for details.

## Acknowledgments

- **Original Authors**: Chris Larson (2020), Omar Waked (2021)
- **Contributors**: Evan Snow
- **Libraries**: HX711 Arduino Library by Bogdan Necula

## Support

For questions or support:
- Check the troubleshooting section
- Review Serial Monitor output
- Verify hardware connections
- Consult Arduino and HX711 documentation

---


