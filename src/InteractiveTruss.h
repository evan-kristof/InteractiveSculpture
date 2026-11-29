/**
 * @file InteractiveTruss.h
 * @brief Interactive Sculpture Truss - the one header a sketch needs.
 *
 * A truss you can push on. Load cells feel the forces, a small structural
 * solver works out what every member is carrying, and light and sound show
 * it: red-hot for tension, ice-blue for compression, brighter and more
 * agitated towards the limit, and a snap when a member "fails".
 *
 *   Sensors          Structure                 Output
 *   -------------    ----------------------    ---------------------------
 *   HX711 cells  ->  loads -> member forces -> LightEngine -> LED strip
 *                    limits, snap, collapse,   SoundEngine -> buzzer / MP3
 *                    heal                      Console     -> serial / LCD
 *
 * Getting started: File > Examples > InteractiveTruss > SimulatedDemo runs on
 * a bare board with an LED strip and nothing else.
 *
 * https://github.com/evan-kristof/InteractiveSculpture
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2020-2026 Chris Larson, Omar Waked, Evan Snow and contributors
 */
#ifndef INTERACTIVE_TRUSS_H
#define INTERACTIVE_TRUSS_H

// Core: plain C++, no hardware.
#include "itruss/core/DemoPlayer.h"
#include "itruss/core/ForceEstimator.h"
#include "itruss/core/LightEngine.h"
#include "itruss/core/Math8.h"
#include "itruss/core/Platform.h"
#include "itruss/core/Presets.h"
#include "itruss/core/Sculpture.h"
#include "itruss/core/SensorArray.h"
#include "itruss/core/SoundEngine.h"
#include "itruss/core/Structure.h"
#include "itruss/core/TrussModel.h"
#include "itruss/core/TrussSolver.h"

// Drivers: hardware protocols behind small interfaces.
#include "itruss/drivers/DfPlayer.h"
#include "itruss/drivers/Hal.h"
#include "itruss/drivers/Hx711Bank.h"
#include "itruss/drivers/LoadCell.h"
#include "itruss/drivers/LoadCellArray.h"
#include "itruss/drivers/ToneSequencer.h"

// Application helpers: console, settings, LCD.
#include "itruss/app/Console.h"
#include "itruss/app/Settings.h"
#include "itruss/app/StatusDisplay.h"
#include "itruss/app/Text.h"

// Arduino glue (compiled only for boards).
#if defined(ARDUINO)
#include "itruss/arduino/ArduinoHal.h"
#include "itruss/arduino/Peripherals.h"
#include "itruss/arduino/Pixels.h"
#include "itruss/boards/BoardProfile.h"
#endif

#endif  // INTERACTIVE_TRUSS_H
