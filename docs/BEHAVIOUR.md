# What the sculpture does

Everything a visitor can see and hear, what triggers it, and the settings that shape it. The numbers are the defaults in [`Structure.h`](../src/itruss/core/Structure.h), [`LightEngine.cpp`](../src/itruss/core/LightEngine.cpp) and [`SoundEngine.cpp`](../src/itruss/core/SoundEngine.cpp); [API.md](API.md) shows how to change them.

## At a glance

| A visitor... | The sculpture... |
|---|---|
| walks past | glows faintly; a slow wave of light drifts along it |
| touches it | chimes; every member lights up in its colour: one for tension, one for compression |
| pushes harder | gets brighter and hotter in colour; bands of light run along each member, outwards where it is being pulled apart, inwards where it is being squeezed; the structure starts to creak |
| pushes close to a member's limit | that member pulses, faster and faster, then turns white-hot and crackles; a groan warns |
| pushes past it | **snap**: a white flash, the light recoils from the break to both ends throwing sparks, a crack (tension) or a crunch (compression). The load moves to the neighbours, which light up accordingly |
| keeps pushing | a second member may go. When nothing is left to carry the load: **collapse**. Two white flickers, then darkness sweeps outwards from the failure with a long crash |
| lets go | after a pause a weld seam runs along each broken member, with a rising chime, and the structure is whole again |

Nothing physical moves or breaks. See [THEORY.md](THEORY.md) for what "limit" means.

## States

```mermaid
stateDiagram-v2
    [*] --> Rest: power-up (boot sweep)
    Rest --> Active: load appears (Touch)
    Active --> Rest: quiet for restTimeoutMs
    Active --> Active: a member snaps and the load redistributes
    Active --> Collapsed: a snap leaves a mechanism
    Active --> Healing: broken members, quiet for healDelayMs
    Collapsed --> Healing: quiet for healDelayMs
    Healing --> Rest: healAnimMs later (Healed)
    Healing --> Active: ... if somebody is already pushing again
    Active --> Fault: sensors can no longer determine the loads
    Rest --> Fault
    Fault --> Rest: sensors back
```

Each member has its own phase inside the `Active` state:

| Phase | Entered when | Light |
|---|---|---|
| Ok | utilization below `warnRatio` (0.70) | colour and brightness follow the force |
| Warning | above `warnRatio` | pulses, faster as it climbs |
| Critical | above `criticalRatio` (0.90) | near-white with sparkles |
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
| Flow | Bands of light travel from the middle of a member to its ends in tension, and from the ends to the middle in compression. They speed up with the load. | continuous |
| Attract | At rest, a slow wave drifts along the sculpture. | one pass in about 8 s |
| Warning pulse | The member breathes, deeper and faster the further it is into the warning band. | 1.5 pulses per second at `warnRatio`, 2 at the limit |
| Critical sparkle | Random white pixels over a near-white member. | every frame |
| Snap | Full-white flash on the member, then its light retreats from the break point to both joints, leaving sparks and embers. | 70 ms flash, 450 ms recoil, 2.6 s embers |
| Collapse | Everything flickers red and white, twice; then each member gives a last flash and goes dark, in order of distance from the failure, with sparks after. | 320 ms of flicker, then up to 1.3 s for the wave to cross, 1.8 s of sparks |
| Heal | A bright seam runs from both joints to the break, cooling behind it. | `healAnimMs` (1.5 s) |
| Boot sweep | Red, green and blue wipe across the whole strip, then a white fade. Doubles as a wiring check: a pixel that shows the wrong colour has the wrong colour order. | 3 × 280 ms + 360 ms |
| Fault | Amber double-blink every two seconds on the members that have lost their sensor (in model mode: on everything, when the loads can no longer be determined). | 2 s cycle |
| Alarm | Everything alternates between red and white: a load cell is near its real rating. | 1.4 times per second, until the load comes off |

Where a member breaks along its length is chosen at random at the moment it snaps, and the same point is used by the recoil, the embers and the heal.

### Flashing

The sculpture stands in public, in the dark, at full LED brightness, and some visitors are photosensitive. No effect flashes a large part of the sculpture more than three times in any second, the general flash threshold of WCAG 2.3.1: the collapse flickers white twice, the alarm alternates 1.4 times a second, a warning pulse stays at or below 2 Hz, and a snap is a single flash on a single member. A unit test counts the flashes of each effect, so a later change cannot quietly break this.

That is a design rule, not a medical clearance. If your venue has its own requirements for flashing light, `Behavior::snapEnabled = false` removes the snap and collapse effects altogether; what is left changes colour and brightness smoothly.

### Power

`LightConfig::maxMilliamps` is a budget for the whole strip. The engine estimates the current of every frame (`milliampsPerChannel`, 20 mA for WS2812B) and scales the frame down when it would exceed the budget, so a full-white flash cannot brown out the supply. `brightness` is a separate master dimmer. The estimate for the last frame is available as `lastMilliamps()` and in the telemetry.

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
| Alarm | 10 | a load cell is near its real rating; repeats every 0.7 s |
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
| `BuzzerAudio` (`ToneSequencer`) | a piezo or a small speaker on one pin | chiptune: clicks, sweeps and arpeggios. Costs almost nothing. |
| `DfPlayer` | DFPlayer Mini with a micro-SD card and a speaker | the recorded sample pack in [`extras/sounds`](../extras/sounds). One sample at a time: louder events interrupt quieter ones, and creaks are rationed. |
| Telemetry | a PC or browser reading the serial stream | can layer everything, as the [simulator](SIMULATOR.md) does. |

See [SOUND.md](SOUND.md) for the sample pack and how it was made.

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

The palette, brightness, power budget, sound and snapping can also be changed at run time from the [serial console](SERIAL_CONSOLE.md), and saved.
