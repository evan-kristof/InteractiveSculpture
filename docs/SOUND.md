# Sound

The sculpture's voice: which sounds exist, how to put them on a DFPlayer, and how the sample pack is made.

When each sound plays is described in [BEHAVIOUR.md](BEHAVIOUR.md#sound). Wiring is in [WIRING.md](WIRING.md).

## Two ways to make sound

| | Buzzer | DFPlayer Mini |
|---|---|---|
| Hardware | a piezo or small speaker on one pin | MP3 module, micro-SD card, speaker (the module drives 3 W into 4 or 8 ohms) |
| Sounds | synthesised on the fly: clicks, sweeps, arpeggios | the sample pack below |
| Flash cost | small | small, plus a serial port |
| Use it when | you want feedback and have a spare pin | the sculpture should sound like metal |

Both are `AudioSink`s and can be swapped without touching the rest of a sketch. See the `USE_DFPLAYER` switch in [`examples/PrattBridge`](../examples/PrattBridge/PrattBridge.ino).

## The sample pack

[`extras/sounds`](../extras/sounds) holds the pack in three forms:

```text
extras/sounds/
  wav/                48 kHz stereo masters
  sdcard/mp3/         0001.mp3 ... 0011.mp3, mono, for the DFPlayer
simulator/sounds/     the same as MP3 for the browser simulator, with six creak variants and foley
```

| Track | Sound | Length | Character |
|---|---|---|---|
| 0001 | boot | 1.8 s | four rising bell notes |
| 0002 | touch | 1.3 s | a soft two-note chime |
| 0003 | creak | 1.4 s | stick-slip: a run of small slips, each ringing the metal |
| 0004 | warning | 2.3 s | a low groan that climbs, with a tremble and two pings |
| 0005 | snap | 2.0 s | crack, whip, and the two halves left ringing |
| 0006 | buckle | 1.8 s | a crunch, a boom and a falling groan |
| 0007 | collapse | 4.6 s | a boom, a cascade of clangs thinning out, rumble underneath |
| 0008 | heal | 3.0 s | a rising run of bells over a swell of bright air |
| 0009 | fault | 1.3 s | three low buzzes |
| 0010 | alarm | 1.1 s | a siren sweep |
| 0011 | tare | 0.8 s | two short beeps |

The track number is the firmware's `SoundId`, so the table in [`SoundEngine.h`](../src/itruss/core/SoundEngine.h) and the card always agree.

### Putting it on a DFPlayer

1. Format a micro-SD card (32 GB or smaller) as FAT32.
2. Copy the folder `extras/sounds/sdcard/mp3` to the root of the card, so that the card contains `/mp3/0001.mp3` and so on.
3. Insert it, and set the volume in the sketch (`DfPlayer::setVolume`, 0 to 30).

The files carry no ID3 tags or cover art; some DFPlayer clones stumble over those.

The module plays one file at a time. The driver therefore gives every sound a priority (alarm, then collapse, then snap and buckle, then the chimes, then warning and touch, then creaks): a more important sound interrupts a less important one, never the reverse, and creaks are spaced at least `creakGapMs` (1.1 s) apart.

### Using your own sounds

Replace any file, keeping its number. Keep events short (the driver's busy times are in [`DfPlayer.cpp`](../src/itruss/drivers/DfPlayer.cpp)), keep them peak-normalised, and trim silence from the start: a snap that arrives 200 ms after the flash looks wrong.

## How the pack is made

Every sound is synthesised by [`tools/audio/sfx.py`](../tools/audio/sfx.py) from a handful of building blocks, with numpy and nothing else:

- **Struck metal** is a sum of decaying sine partials at the frequency ratios of a free bar (1, 2.76, 5.40, 8.93, ...). Being inharmonic is what makes it sound like metal and not like a note.
- **Creaks** are stick-slip: a train of tiny slips whose rate glides up or down, each slip exciting a burst of band-limited noise and a short ring.
- **Impacts** are a noise burst for the contact and a falling low sine for the body.
- **The room** is a synthetic impulse response: decaying noise, different for each ear.

```bash
python3 tools/audio/sfx.py        # needs numpy, and ffmpeg for the MP3 files
```

Nothing is sampled from a recording, so the pack carries no third-party rights and is under the repository's MIT licence. The script is seeded: the same command gives the same files.

> [!NOTE]
> These are synthetic sounds, tuned by measurement and by reading spectrograms. Recordings of real steel will sound better, and the pack is built to be replaced: record a few bolts, bars and a dropped wrench, number the files, and the sculpture has your sound.

## The film's soundtrack

[`tools/audio/mix.py`](../tools/audio/mix.py) builds the soundtrack of the demo video from the list of sound events that the renderer logs: each firmware sound at its intensity, panned to where it happened on the sculpture, plus the foley and a very quiet room tone. See [SIMULATOR.md](SIMULATOR.md#rendering-the-film).
