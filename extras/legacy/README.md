# The 2020 and 2021 sketches

The original capstone code, kept as it was written. Only the folder names changed (`2020 Code/` and `2021 Code/` became `2020/` and `2021/`).

| Folder | Author | Hardware |
|---|---|---|
| `2020/Truss_Code` | Chris Larson | Arduino Uno, one load cell (HX711 on D2 and D3), two LEDs (D6, D7) |
| `2021/Truss_Code` | Omar Waked, modified by Evan Snow | Arduino Mega, three load cells (HX711 on D8/D9, D10/D11, D13/D12), LCD on D2 to D7, LEDs on D30 to D38, button on D52 |

`HX771.h` and `HX771.cpp` in both folders are a copy of the HX711 library by Bogdan Necula, MIT licence (the file name is a typo of the time; the class inside is `HX711`).

## Should you use them?

No. They are here for the record and for comparison. Known problems, with the reasoning, are in [docs/REVIEW.md](../../docs/REVIEW.md); the short version is that the LEDs do not follow the force at the loads the sculpture sees, a missing sensor hangs the sketch, and calibration is shared between cells and lost at power-off.

To run the 2021 hardware, upload [`examples/Legacy2021Hardware`](../../examples/Legacy2021Hardware) instead: the new firmware on the old wiring, nothing to re-solder.

These folders are not compiled by CI and are not part of the Arduino library (the IDE ignores `extras/`).
