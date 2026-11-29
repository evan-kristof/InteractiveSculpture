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

### The buzzer

`Buzzer<pin>` plays each sound as a short sequence of tones on one pin, fixed when the sketch is compiled. Every example with a buzzer uses `Buzzer<ITRUSS_PIN_BUZZER>`, except Legacy2021Hardware, which keeps the 2021 build's pin 46 and so plays through `tone()`.

| Board | Buzzer pin in the board profile | The tone is made by |
|---|---|---|
| ATmega328P or 168 (Uno, Nano, Pro Mini), ATmega32U4 (Leonardo, Micro; not a Teensy 2.0, whose pins are numbered differently) | 9 | Timer 1, in hardware |
| ATmega2560 or 1280 (Mega) | 11 | Timer 1, in hardware |
| any other board or pin, or with `ITRUSS_BUZZER_USE_TONE` defined | see [Board families](BOARDS.md#board-families) | `tone()`; on the AVR boards above that is Timer 2, or Timer 3 on a Leonardo or Micro |

On Timer 1's own output pin the timer makes the square wave by itself, and no interrupt routine is involved. The tone therefore stays clean while the LED strip is being written, which on an AVR holds interrupts off for 30 µs per LED, and the sketch is smaller than with `tone()`: by 1044 bytes for ClassicTriangle on an Uno and 1534 bytes for PrattBridge on a Mega (avr-gcc 7.3.0 with the Arduino IDE's flags).

The timer is borrowed only while a tone sounds. It is put back as it was found, with its counter at 0, whenever the buzzer falls silent: in the rests within a sound, and when the sound ends. While it is borrowed, it does nothing else:

| Board | While a tone sounds, `analogWrite()` stops on | The Servo library |
|---|---|---|
| Uno, Nano, Pro Mini | pin 10 | uses Timer 1: not in the same sketch as `Buzzer<9>` |
| Leonardo, Micro | pin 10 | uses Timer 1: not in the same sketch as `Buzzer<9>` |
| Mega | pin 12 | uses Timer 5 for its first 12 servos and Timer 1 only from the 13th: up to 12 servos leave Timer 1 to `Buzzer<11>` |

Pin 13 of a Mega is an output of Timer 1 as well, but the Mega's core drives `analogWrite(13)` from Timer 0, which the buzzer leaves alone. To keep Timer 1 free, `#define ITRUSS_BUZZER_USE_TONE` before including the library: the buzzer then plays through `tone()` (Timer 2, or Timer 3 on a Leonardo or Micro) and leaves Timer 1 to the Servo library and `analogWrite()`. `BuzzerAudio buzzer(pin)` takes its pin at run time and always uses `tone()`. [API.md](API.md#audio-sinks) has both.

The pitch, and that the timer is given back as it was found, are checked in the simavr simulator by the [AVR timer check](../tests/README.md#avr-timer-check). The buzzer has not yet been heard on a board.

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
| 0005 | snap | 1.9 s | crack, whip, and the two halves left ringing |
| 0006 | buckle | 1.8 s | a crunch, a boom and a falling groan |
| 0007 | collapse | 4.6 s | a boom, a cascade of clangs thinning out, rumble underneath |
| 0008 | heal | 2.9 s | a rising run of bells over a swell of bright air |
| 0009 | fault | 1.3 s | three low buzzes |
| 0010 | alarm | 1.1 s | a siren sweep |
| 0011 | tare | 0.8 s | two short beeps |

The track number is the firmware's `SoundId`, so the table in [`SoundEngine.h`](../src/itruss/core/SoundEngine.h) and the card always agree.

### Putting it on a DFPlayer

1. Format a micro-SD card (32 GB or smaller) as FAT32.
2. Copy the folder `extras/sounds/sdcard/mp3` to the root of the card, so that the card contains `/mp3/0001.mp3` and so on.
3. Insert it, and set the volume in the sketch (`DfPlayer::begin(volume, millis())` or `DfPlayer::setVolume`, 0 to 30). On the ESP32 family, open `Serial1` on the board profile's pins, as PrattBridge does: `Serial1.begin(9600, SERIAL_8N1, ITRUSS_PIN_DF_RX, ITRUSS_PIN_DF_TX)`.

The files carry no ID3 tags or cover art; some DFPlayer clones stumble over those.

The module plays one file at a time, so the driver ranks the sounds:

| Rank | Sounds |
|---|---|
| 5 | alarm |
| 4 | collapse |
| 3 | snap, buckle, fault |
| 2 | boot, heal |
| 1 | touch, warning, tare |
| 0 | creak |

A sound interrupts one of the same or a lower rank at once, and is dropped while one of a higher rank plays. A sound that is still playing is not started again: the alarm, which the sculpture asks for every 0.7 s, plays to its end each time. A creak plays only when nothing else does, and at most every `creakGapMs` (1.1 s). How long each sound keeps the player busy is counted from the moment its command goes out.

The two commands that set the module up (play from the card, and the volume) are kept apart from the sounds and always go out first, however many sounds are asked for while the module starts; it is given 1.5 s to read the card. After them there is one slot for the next sound. Commands go out at least 60 ms apart, because the module drops commands that come closer together.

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
