# Tools

Scripts that make the things in this repository that are not source code. None of them is needed to use the library.

| Script | Makes | Needs |
|---|---|---|
| `audio/sfx.py` | the sample pack: `extras/sounds/wav`, `extras/sounds/sdcard`, `simulator/sounds` | Python 3, numpy, ffmpeg |
| `render/render.mjs` | numbered frames of the simulator's scripted demo, and the list of sounds heard in it | Node 18+, Playwright with Chromium |
| `audio/mix.py` | the film's soundtrack, from that list | Python 3, numpy |
| `render/film.sh` | all of the above in order, then `docs/media/demo.mp4`, the preview and the stills | the above, ffmpeg |

```bash
tools/render/film.sh
```

takes about half an hour on four cores without a GPU. See [docs/SIMULATOR.md](../docs/SIMULATOR.md#rendering-the-film) and [docs/SOUND.md](../docs/SOUND.md).
