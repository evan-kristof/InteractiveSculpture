# The simulator

A browser page that runs the sculpture's firmware and shows what it would do: a 3D truss you can push, pull and hang weights on, with the lights, the sounds and the LCD. It is how the demo video was made, and the quickest way to try a setting before touching hardware.

![The simulator showing a loaded bridge](media/still-loaded.jpg)

## What is real and what is illustration

The page does not imitate the firmware. It *runs* it: the sources in [`src/`](../src) are compiled to a WebAssembly module of about 46 KB (45808 bytes, [`simulator/wasm`](../simulator/wasm)), the same code that goes onto a board.

| You see or hear | Where it comes from |
|---|---|
| Colour and brightness of every LED | The firmware's light engine, pixel for pixel, as it would be clocked out to the strip |
| Member forces, utilization, the state, snaps, collapse, healing | The firmware's estimator, solver and failure state machine |
| Which sound plays when, how loud and where | The firmware's sound engine |
| The two lines of the LCD | The firmware's `StatusDisplay` |
| Load-cell readings | Simulated: for the loads you apply, the page works out what each cell would read, adds noise, samples at the HX711's rate, and feeds that to the firmware's `LoadCell` filter |
| The frame bending, weights swinging, members falling in a collapse, sparks | Illustration. A small mechanics model (the "twin", [`twin.js`](../simulator/js/twin.js)) turns the firmware's state into motion. Deflection is exaggerated so it can be seen at all. On a real sculpture nothing moves. |
| The clank of a weight on its hook, the thud of steel on the floor | Foley for the film. A real sculpture makes those by itself. |

The sound samples are the ones in [`extras/sounds`](../extras/sounds). A DFPlayer plays one at a time; the browser layers them.

## Running it

Browsers do not load modules or WebAssembly from `file://`, so serve the repository over HTTP:

```bash
python3 -m http.server 8000
```

Then open <http://localhost:8000/simulator/>. No build step and no network access are needed: the WebAssembly module and three.js are in the repository.

| Do this | To |
|---|---|
| Drag a joint that has a hanger | push or pull on it (200 pixels is about the load that takes the structure to its limit) |
| Click a hanger | hang a 4 lb weight on it; shift-click takes one off |
| Drag anywhere else, scroll | orbit and zoom |
| **Play demo** | run the scripted sequence of the video |
| The menus | choose a sculpture and a palette, turn failure or sound off |

Sound starts after the first click, as browsers require.

Sculptures on offer: the cross-braced Pratt bridge (23 members, 5 hanger cells), the classic triangle with a cell in each member, the two-cell triangle where the third member is inferred, a Warren truss and a cross-braced Howe bridge.

URL parameters: `preset=0..4`, `quality=low` for slow graphics hardware, `tone=agx|aces|neutral`, `exposure=1.0`.

## The scripted demo

[`scenario.js`](../simulator/js/scenario.js) is a list of cues. The only inputs are the ones a visitor has: weights go on hangers and come off again. Everything that follows is the firmware reacting.

| Time | Cue | What the firmware does |
|---|---|---|
| 0 s | power-up | boot sweep, then the attract wave |
| 5 s | 12 lb at mid-span | touch chime; chords and braces light up; the busiest braces reach 59 % |
| 11 to 19 s | the same weight moved left, right, and back | the centre diagonals swap tension for compression |
| 20 s | 4 lb more | 79 %: the braces enter the warning phase and pulse |
| 27 s | 6 lb on the next hanger | a slender brace buckles; its partner jumps to 88 % |
| 34 s | 4 lb more | the partner ruptures; nothing is left to carry the shear: collapse |
| 39 s | all weights off | 2.5 s later it heals itself |
| 47 s | 5 lb | ready for the next visitor |

For this story the demo sets its own capacities (`applyDemoCapacities`): strong chords, and thin braces in the two centre panels that are much weaker in compression than in tension. They were chosen with the influence matrix so that the failures arrive one at a time. The page sets them through `sim_set_capacity`, which also calls the firmware's `capacitiesChanged()`, so the automatic "hands off" threshold follows the weakest member, as it does on a board after the console's `limit`.

## Rebuilding the firmware module

After a change in `src/` or in [`sim_api.cpp`](../simulator/wasm/sim_api.cpp):

```bash
simulator/wasm/build.sh
```

This needs clang with the wasm32 target, lld and wasi-libc (on Debian or Ubuntu: `sudo apt install clang lld wasi-libc libclang-rt-18-dev-wasm32`). It compiles as C++11, like the boards, so that nothing builds only in the browser. The module has no imports: it is the firmware and nothing else, and the page drives it through the functions exported by `sim_api.cpp` (`sim_init`, `sim_step`, `sim_set_load`, `sim_pixels`, ...).

## Rendering the film

The page has an offline mode with no clock of its own. A script steps it frame by frame and saves each frame once it is complete, so the result does not depend on how fast the machine is.

```bash
tools/render/film.sh
```

does all of it (about half an hour on four cores without a GPU):

1. [`tools/render/render.mjs`](../tools/render/render.mjs) renders 1620 frames at 1920 × 1080 with headless Chromium, and writes the list of everything that made a sound.
2. [`tools/audio/mix.py`](../tools/audio/mix.py) lays the samples on a timeline from that list.
3. `ffmpeg` joins them into `docs/media/demo.mp4`, and cuts the preview and the stills.

It needs Node 18 or later with Playwright and Chromium, Python 3 with numpy, and ffmpeg.

## Files

```text
simulator/
  index.html, style.css
  js/firmware.js     thin wrapper around the WebAssembly module
  js/twin.js         mechanics for show: deflection, swinging weights, the collapse
  js/scene.js        three.js scene: members, gussets, bolts, load cells, floor, lights, bloom
  js/hud.js          the overlay: status panel, LCD copy, legend, tags, captions
  js/scenario.js     the scripted demo
  js/audio.js        sample playback
  js/main.js         glue, pointer handling, the offline API
  wasm/              sim_api.cpp, build.sh and the built module
  sounds/            the sample pack as MP3
  vendor/three/      three.js r187 and the add-ons used (MIT licence)
```

## Limits

- The simulated load cells are ideal apart from noise: no creep, no temperature drift, no cross-talk.
- The twin is drawn to look right, not calculated to be right. Do not read deflections off it.
- The 3D view needs WebGL 2. On machines without a GPU it runs, slowly; try `?quality=low`.
