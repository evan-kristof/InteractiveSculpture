# What the sculpture does

Everything a visitor can see and hear, what triggers it, and the settings that shape it. The numbers are the defaults in [`Structure.h`](../src/itruss/core/Structure.h), [`LightEngine.cpp`](../src/itruss/core/LightEngine.cpp) and [`SoundEngine.cpp`](../src/itruss/core/SoundEngine.cpp); [API.md](API.md) shows how to change them.

## At a glance

| A visitor... | The sculpture... |
|---|---|
| walks past | glows faintly; a slow wave of light drifts along it |
| touches it | chimes; every member lights up in its colour: one for tension, one for compression |
| pushes harder | gets brighter and hotter in colour; bands of light run along each member, outwards where it is being pulled apart, inwards where it is being squeezed; the structure starts to creak |
| pushes close to a member's limit | that member pulses, faster as the load grows, then turns white-hot, with a few glints; a groan warns |
| pushes past it | **snap**: a white flash, the light recoils from the break to both ends throwing sparks, a crack (tension) or a crunch (compression). The load moves to the neighbours, which light up accordingly |
| keeps pushing | a second member may go. When nothing is left to carry the load: **collapse**. One white flash, then the members glow red until a wave of darkness, spreading outwards from the failure, puts them out; a long crash |
| lets go | after a pause a weld seam runs along each broken member, with a rising chime, and the structure is whole again |

Nothing physical moves or breaks. See [THEORY.md](THEORY.md) for what "limit" means.

## States

```mermaid
stateDiagram-v2
    [*] --> Rest: power-up (boot sweep)
    Rest --> Active: load appears (Touch), or a member is broken by hand
    Rest --> Collapsed: a member broken by hand leaves a mechanism
    Active --> Rest: quiet for restTimeoutMs
    Active --> Active: a member snaps and the load redistributes
    Active --> Collapsed: a snap leaves a mechanism
    Active --> Healing: broken members, quiet for healDelayMs
    Collapsed --> Healing: quiet for healDelayMs
    Healing --> Rest: healAnimMs later (Healed)
    Healing --> Active: ... if somebody is already pushing again
    Active --> Fault: sensors can no longer determine the loads
    Rest --> Fault
    Collapsed --> Fault
    Healing --> Fault
    Fault --> Rest: sensors back, nothing broken
    Fault --> Active: sensors back, broken members, the rest stands
    Fault --> Collapsed: sensors back, what is left is a mechanism
```

A member broken by hand (the console's `break`, or `snapMember()`) while nobody touches the sculpture wakes it without the touch chime, and, if nobody pushes in the meantime, it heals `healDelayMs` after the break. A collapse stays on show for at least 2.5 s, however soon people let go.

When the sensors come back after a fault, the structure goes on from what is broken: a wreck is shown as a wreck again, without a second collapse flash or crash, and heals once people let go; a damaged structure that still stands carries on, and only a whole one goes to rest. A member that breaks in the very moment a sensor is lost does not hide the fault: the fault stays on view until the sensors are back. During a fault nothing snaps, `heal()` mends the members without the show, and the fault stays on view; `break` is refused.

When a heal ends, a member that is already under load goes straight to the phase its load calls for (a warning or critical member keeps its pulse or glints), without a new warning sound.

Each member has its own phase inside the `Active` state:

| Phase | Entered when | Light |
|---|---|---|
| Ok | utilization below `warnRatio` (0.70) | colour and brightness follow the force |
| Warning | above `warnRatio` | pulses, faster as it climbs |
| Critical | above `criticalRatio` (0.90) | near-white, with a few glints |
| Snapped | above 1.0 for `snapDwellMs` (150 ms), or above `instantSnapRatio` (1.30) at once | flash, recoil, embers, then a faint glow at the break |
| Healing | the structure heals | weld seam from both joints to the break |

The warning and critical thresholds have a little hysteresis, so a member sitting on a threshold does not flicker between phases.

## Light

### Colour and brightness

Hue says tension or compression. Brightness and "heat" say how much of the member's capacity is in use: each palette runs from a saturated colour at light load to near-white at the limit.

| Palette | Tension | Compression | Notes |
|---|---|---|---|
| `kPaletteEmberIce` (default) | red to orange to white-hot | deep blue to cyan to ice-white | red and blue stay distinct for most colour-blind viewers |
| `kPaletteClassic` | red | green | the colours of the 2020 and 2021 builds |
| `kPaletteAmberAzure` | amber | azure | the safest pair for colour-blind visitors |
| `kPaletteNeon` | magenta | lime | for dark rooms and parties |

A custom palette is four colours per ramp plus a rest tint and a weld colour (`LightEngine::setPalette(const Palette&)`).

Brightness is gamma-corrected, with a floor (`minLoadGlow`) so that the lightest detectable load is clearly visible, and the first few percent of load cross-fade from the resting glow so that nothing pops.

### Motion

| Effect | What it shows | Timing |
|---|---|---|
| Flow | Bands of light travel from the middle of a member to its ends in tension, and from the ends to the middle in compression. They speed up with the load. | one cycle in about 3.3 s with no load, 0.65 s at the limit |
| Attract | At rest, a slow wave drifts along the sculpture. | one pass in about 8 s |
| Warning pulse | The member breathes, deeper and faster the further it is into the warning band. One pulse per cycle of the flow bands. | a little over 1 pulse per second at `warnRatio`, about 1.5 at the limit |
| Critical glints | A few LEDs of a near-white member light up a little more, then fall back: at most one in each run of eight, more often as the member nears its limit (from 2 % to 8 % of its LEDs). A member of fewer than eight LEDs has none. | each held for a third of a second |
| Snap | Full-white flash on the member, then its light retreats from the break point to both joints, with soft edges and a white-hot end, throwing sparks. Embers at the break swell in and die down to a faint glow that marks the break until the member heals. Sparks are rationed like the glints. | 70 ms flash, 450 ms recoil; embers swell in over 250 ms and die down over 2.6 s |
| Collapse | Every member that has not snapped flashes white once. Then each of them glows a steady, slowly breathing red until a wave of darkness, spreading out from the failed member, reaches it, and fades out; there is no last flash. A few sparks die away above a dim red glow, which stays until the heal. Members that snapped keep their own snap effect. A sensor fault that comes and goes over the wreck does not start the show again. | 120 ms white flash; the wave sets off 320 ms after the collapse and takes up to 1.3 s to cross; 110 ms for each member to fade, 1.8 s of sparks |
| Heal | A bright seam runs from both joints to the break, cooling behind it. Its head is soft, at least one LED wide, so it glides from LED to LED instead of hopping, and the member ends exactly at its resting look. | `healAnimMs` (1.5 s) |
| Boot sweep | Red, green and blue wipe across the whole strip, then a white fade. Doubles as a wiring check: a pixel that shows the wrong colour has the wrong colour order. | 3 × 280 ms + 360 ms |
| Fault | Amber double-blink every two seconds on the members that have lost their sensor (in model mode: on everything, when the loads can no longer be determined). | 2 s cycle |
| Alarm | Everything alternates between red and white: a load cell is near its real rating, or the sketch has raised its own alarm (`setAlarm()`). It works whatever drives the show, a demo included. | 1.4 times per second, until the load comes off or the sketch clears its alarm |

Where a member breaks along its length is chosen at random at the moment it snaps (near the middle for a buckle, anywhere in the middle half for a rupture), and the same point is used by the recoil, the embers and the heal.

### Flashing

The sculpture stands in public, in the dark, at full LED brightness, and some visitors are photosensitive. No effect flashes more than three times in any second, neither on the sculpture as a whole nor on any one member: the general flash threshold of WCAG 2.3.1. A snap is a single flash on a single member, the collapse flashes white once, the alarm alternates 1.4 times a second, and a warning pulse comes at most about 1.5 times a second. The current limiter, one scale for the whole strip, cuts a frame down at once but lets go slowly, so that one member's white flash does not make every other member flash with it. Random sparkle, which on a short member is the whole member blinking, is rationed: at most one LED in eight, never on a member of fewer than eight LEDs, and held for several frames rather than redrawn every frame.

A unit test, `lights_never_flash_more_than_three_times_a_second` in [test_light_sound.cpp](../tests/test_light_sound.cpp), counts flashes the way the guideline defines them: a change of at least a tenth of full brightness where the darker state is below 80 %, and at most six such changes (three flashes) in any one second. It measures every member and the whole strip, from the values sent to the LEDs:

- on the triangle with 12 LEDs per member: the boot sweep, steady loads from 35 % to 99 % of capacity, the alarm, and a snap, collapse, wreck and heal; pushes that rise past the limit at four different rates, with four different shares of the load on the second member, without a current limit and with a 1.5 A one (32 pushes, each until the structure breaks); the alarm raised 0.2 to 0.5 s after a collapse;
- on members of 1, 3 and 8 LEDs: steady loads from the warning to the critical band;
- on members of 1, 2, 3, 5, 8, 12 and 30 LEDs, in all four palettes, with and without gamma correction: a snap, a buckle that brings the structure down, the wreck and the heal, four times over so that the breaks fall in different places;
- on the 23-member bridge with 10 LEDs per member: damage, a collapse from one end, and the heal, with a 1.5 A and a 6 A current limit, and loads that rise at three different rates at each load point until the first break.

A second test, `lights_that_travel_glide_from_led_to_led`, checks on members of 2 to 7 LEDs that the recoil of a snap only ever dims a member and that a heal brightens it once and dims it once: light that moves along a member does not flicker on the way.

That is a design rule, not a medical clearance. If your venue has its own requirements for flashing light, `Behavior::snapEnabled = false` stops members from snapping under load, which removes the snap and collapse effects (the console's `break` still works), and `LightConfig::bootSweep = false` removes the boot sweep. What is left changes colour and brightness gradually, apart from the glints of a member near its limit, the short flash of the whole strip that confirms a tare or a calibration, the fault blink and the alarm.

### Power

`LightConfig::maxMilliamps` is a budget for the whole strip. The engine estimates the current of every frame (`milliampsPerChannel`, 20 mA for WS2812B) and scales the frame down when it would exceed the budget, so a full-white flash cannot brown out the supply. The scale comes down at once, so no frame goes over the budget, and goes back up by at most 6/255 a frame, about 0.4 s from half to full brightness at 50 frames a second: a scale that followed one member's white flash frame by frame would make every other member on the strip flash with it. `brightness` is a separate master dimmer. The estimate for the last frame is available as `lastMilliamps()`, and the console's [`status`](SERIAL_CONSOLE.md#status) command prints it (`leds <n>mA`); the telemetry stream does not carry it.

Frames are produced at most every `frameMs` (20 ms, 50 per second).

## Sound

The sound engine decides *when* something should be heard and how loud; an audio sink decides how it is made.

| Sound | Id | When |
|---|---|---|
| Boot | 1 | power-up |
| Touch | 2 | a load appears after a rest (`touchChime`) |
| Creak | 3 | while loaded, at random; see below |
| Warning | 4 | a member enters the warning phase (at most every 1.2 s) |
| Snap | 5 | a member fails in tension |
| Buckle | 6 | a member fails in compression |
| Collapse | 7 | the structure becomes a mechanism |
| Heal | 8 | healing starts |
| Fault | 9 | a sensor is lost, or the loads can no longer be determined |
| Alarm | 10 | a load cell is near its real rating, or the sketch has raised its own alarm; repeats every 0.7 s |
| Tare | 11 | sensors were zeroed, or a cell was calibrated |

Every sound carries an intensity (0 to 255) and a place (0 to 255, left to right across the sculpture), so a stereo or multi-speaker sink can put a snap where it happened.

### Creaking

Real structures creak while the load is changing, not while it is steady. The engine draws creaks at random with a rate of

```text
  creaks per second = 5 × (u − 0.30) + 45 × |du/dt|        capped at 28, scaled by creakDensity
```

where *u* is the utilization of the busiest intact member and du/dt its smoothed rate of change. Below 30 % there is silence. A weight lowered gently gives a creak or two; one dropped on the hook gives a burst; a member held near its limit keeps muttering. Loudness follows the same two quantities.

### Sinks

| Sink | Hardware | Character |
|---|---|---|
| `Buzzer<pin>` (`ToneSequencer`) | a piezo or a small speaker on one pin | chiptune: clicks, sweeps and arpeggios. Costs almost nothing. On the classic AVR boards, on the board profile's buzzer pin, Timer 1 makes the tone by itself. |
| `DfPlayer` | DFPlayer Mini with a micro-SD card and a speaker | the synthesised sample pack in [`extras/sounds`](../extras/sounds). One sample at a time: a more important sound interrupts a less important one, and creaks are rationed. |
| Telemetry | a PC or browser reading the serial stream | can layer everything, as the [simulator](SIMULATOR.md) does. |

See [SOUND.md](SOUND.md) for the buzzer's timer, the sample pack and how it was made.

## On the LCD

With a 16 × 2 character display attached ([`StatusDisplay`](../src/itruss/app/StatusDisplay.h)):

```text
M19 T 14.1lb 88%        the two busiest members: number, T or C, force, utilization
M22 * BUCKLED *         a failed member: * SNAPPED * in tension, * BUCKLED * in compression

** COLLAPSE **          Truss sculpture         re-welding...          SENSOR FAULT
let go to reset         push or pull me!                               check wiring

!! TOO MUCH !!          a load cell is near its real rating
ease off
```

## Settings worth knowing

| Setting | Default | Turn it... |
|---|---|---|
| `Behavior::snapEnabled` | `true` | off for a sculpture that only ever shows forces |
| `Behavior::autoHeal` | `true` | off to keep it broken until `heal()` is called (a reset button, a docent) |
| `Behavior::warnRatio`, `criticalRatio` | 0.70, 0.90 | down for more drama at light loads |
| `Behavior::snapDwellMs` | 150 | up if knocks and bumps break things |
| `Behavior::healDelayMs` | 2500 | up to let people look at the wreckage |
| `Behavior::restTimeoutMs` | 8000 | time without load before the attract wave returns |
| `Behavior::directCollapseCount` | 0 | direct mode has no model to tell it when the structure is gone; set the number of snaps that counts as a collapse |
| `LightConfig::flow`, `attract`, `bootSweep` | on | off for a calmer piece |
| `SoundConfig::creakDensity` | 128 | 0 for no creaks, 255 for a ship in a storm |

The palette, brightness, power budget, sound and snapping can also be changed at run time from the [serial console](SERIAL_CONSOLE.md), and saved where the sketch keeps settings and the board can store them.
