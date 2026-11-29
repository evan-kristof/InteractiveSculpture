# Sample pack

The sculpture's sounds, synthesised by [`tools/audio/sfx.py`](../../tools/audio/sfx.py). MIT licence, no third-party material.

```text
wav/            48 kHz stereo masters (also the source for the demo film's soundtrack)
sdcard/mp3/     0001.mp3 ... 0011.mp3 for a DFPlayer Mini: copy the mp3 folder to the root of the card
```

Track number = `SoundId` in the firmware: 1 boot, 2 touch, 3 creak, 4 warning, 5 snap, 6 buckle, 7 collapse, 8 heal, 9 fault, 10 alarm, 11 tare.

`wav/` also holds six creak variants, of which the first is track 3 on the card, and two foley sounds (`clank`, `thud`). The other five creaks and the foley are used only by the simulator and the film.

Everything else, including how to use your own recordings: [docs/SOUND.md](../../docs/SOUND.md).
