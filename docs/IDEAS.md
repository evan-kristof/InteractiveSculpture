# Ideas

Where this could go next. Each idea says what it would add for a visitor, what it needs, and how far the current code already goes. Sizes are honest guesses: **S** = an evening, **M** = a weekend, **L** = a project.

Nothing on this page is implemented unless it says so.

## Make it more physical

### A member that really lets go (M)

One member of the sculpture is held together by magnets, or by a small solenoid latch. When the firmware snaps that member virtually, the latch releases and the member drops out of line with a clack. The audience sees a real gap; a docent pushes it back.

*Needs:* an `EventListener` that fires a pin on `kEventSnap` for that member index (ten lines, the hook exists), `Behavior::autoHeal = false`, a reset button calling `heal()`, and a mechanical design in which the released member carries no real load (a decorative brace in a redundant panel).

### Creaks you can feel (S)

A vibration motor or a solenoid tapper bolted to the frame, driven as a second audio sink: a tick for every creak, a hard knock for a snap. Hands on the frame feel the structure complain before they hear it.

*Needs:* a 20-line `AudioSink` that turns `kSoundCreak`, `kSoundSnap` and `kSoundBuckle` into pulses on a transistor and passes every call on to the real sink, so the speaker keeps working.

### Weigh the visitor, not the member (M)

Put the load cells under the two supports instead of inside members. Two reactions give the total load and where along the span it sits: *P* = *R*₁ + *R*₂ and *x* = *L* · *R*₂ / *P*. A visitor can then press anywhere on the deck and the whole truss responds, with no cells cut into members at all, and a bridge of any size needs two or four cells.

*Needs:* a new sensor kind for support reactions (their influence rows follow from the member forces at the supports, which the solver already has) and a "moving load" that is shared between the two nearest load points. This is the single most valuable extension: it removes the hardest part of building a large sculpture.

### Strain gauges on real members (L)

Bond strain gauges to the members themselves and use the HX711 as the bridge amplifier. The members no longer need to be cut. Calibration becomes per-member (`scale` per cell already is).

## Make it a better teacher

### Challenges (M)

The firmware knows every member force, so it can set tasks and judge them:

- "Make member 7 go into tension." (It lights the target member in white until you manage.)
- "Find the zero-force member."
- "Carry 10 lb without any member passing 50 %." (Where on the bridge is that possible?)
- "Break it with the least load." (Which hanger is the weak spot, and why?)
- "Predict, then test": the LCD asks which member fails first; a button picks; the sculpture shows the answer.

*Needs:* a small game layer on the events and `member(m)` API, and a way to choose a mode (button, console, or a rotary encoder).

### Determinate versus redundant, at a switch (S)

A toggle that removes the cross-braces from the *model* (they stay dark). The same push that the braced bridge shrugged off now brings it down at the first snap. This is the difference between a determinate and a redundant structure, shown in ten seconds.

*Needs:* a console command or button that marks members as absent and re-solves. `snapMember()` nearly does this already.

### The digital twin on a big screen (M)

The simulator page, fed by the real sculpture. The firmware already streams its state as JSON over serial ([SERIAL_CONSOLE.md](SERIAL_CONSOLE.md)); Chrome's Web Serial API can read that in a browser tab. Members on screen show numbers, the load path, and deflection, exaggerated, while people push the real thing next to it.

*Needs:* a "live" input mode in [`simulator/js/main.js`](../simulator/js/main.js) that takes member forces from the stream instead of from the WebAssembly module. The rendering is done.

### Slow motion replay (M)

After a collapse, the screen (or the sculpture itself, at reduced brightness) replays the last five seconds at one-tenth speed: which member went first, where the load went, which went next.

*Needs:* a ring buffer of loads (a few hundred bytes), re-run through the solver. The `Demo` player shows the way.

### Lesson cards

A set of printable cards to go with a classroom sculpture: predict the sign of each member, method of joints by hand for the triangle, then check against the lights. The unit tests already contain the worked answers.

## Make it sound and look better

### Polyphonic, spatial sound (M)

An ESP32 with two I2S amplifiers (MAX98357A) can mix several samples at once and pan them. Every sound the engine emits already carries a place along the sculpture, so a snap on the left would come from the left speaker, and creaks would wander with the load.

*Needs:* an `AudioSink` that mixes a few voices from flash. The sample pack is small enough to embed (about 350 KB as mono MP3; less as 22 kHz ADPCM).

### Material packs (S)

The same events with other voices: a timber bridge (deep creaks, a splintering snap), a cable-stayed bridge (twangs), glass. A console command switches packs. Field recordings of real steel would beat the synthesised pack; see [SOUND.md](SOUND.md).

### More LED hardware (S each)

- APA102 / SK9822 (SPI) strips for long runs and flicker-free video.
- RGBW strips, using the white channel for the white-hot end of the palette.
- A FastLED adapter, for the many strip types that library supports.

All three are one `PixelSink` each (five functions).

### A sculpture that remembers (S)

Count pushes, snaps and collapses in EEPROM and show them at rest: "broken 12,431 times". Good for exhibit reports, and people like a number.

### Attract mode that performs (S)

At rest, every few minutes, the sculpture plays a scripted load on itself: a ghost walks across the bridge. The `Demo` player already does this for bench testing.

## Make it easier to live with

### Hosted simulator (S)

Publish [`simulator/`](../simulator) with GitHub Pages so that the README can link to a live page. The repository contains a workflow for it ([`.github/workflows/pages.yml`](../.github/workflows/pages.yml)) that runs when started by hand; Pages has to be enabled in the repository settings first.

### Wireless (M)

On an ESP32: serve the dashboard from the board, stream telemetry over a WebSocket, update the firmware over the air. A phone becomes the sculpture's display and its service panel.

### Health reporting (S)

The firmware already knows when a load cell is missing, railed (stuck at the end of its range) or frozen. Send that somewhere a technician will see it (a daily line over serial to a logging computer, an MQTT message from an ESP32) before a visitor reports a dark member.

*Needs:* a reporter on the existing events. Drift is not reported yet: where zero tracking is on (ClassicTriangle, PrattBridge and Legacy2021Hardware switch it on), it follows drift, within four windows of the last tare, without saying how far it has gone. A health line could show how far each cell's zero has moved since the last tare.

### A third dimension (L)

Space trusses: three degrees of freedom per joint. The solver's structure carries over, but there are half as many degrees of freedom again, and its packed stiffness factor grows with their square: about twice the memory for the same joints. The light mapping needs to cope with members that hide each other.

## Not worth doing

- **Higher sample rates.** The HX711 can run at 80 samples per second, at the cost of noise. The display is smoothed over 70 ms anyway; 10 samples per second with good filtering feels immediate.
- **Real physical overload protection in software.** The alarm protects the load cells. The safety of people is a matter for the frame design and the anchoring, not for a microcontroller.
- **A bigger microcontroller as the default.** The classic triangle fits an Uno with room to spare, and that is the board schools have.
