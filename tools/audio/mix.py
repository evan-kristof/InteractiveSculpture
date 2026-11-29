#!/usr/bin/env python3
"""Build the soundtrack of a rendered demo from the list of things that made a noise.

tools/render/render.mjs writes sounds.json: every sound the firmware asked for (SoundId,
intensity, where on the sculpture) and every impact in the mechanical model, with the time
it happened. This script lays the matching samples from extras/sounds/wav on a timeline.

    python3 tools/audio/mix.py build/film/sounds.json build/film/soundtrack.wav

What you hear is therefore what the sculpture would play, with two differences: a DFPlayer
Mini plays one sample at a time while this mix layers them, and the clank of a weight going
on its hook and the thud of steel on the floor are foley added for the film (a real sculpture
makes those by itself).

SPDX-License-Identifier: MIT
"""

import argparse
import json
import pathlib

import numpy as np

import sfx

SOUND_NAMES = ["none", "boot", "touch", "creak", "warning", "snap", "buckle", "collapse",
               "heal", "fault", "alarm", "tare"]
CREAK_VARIANTS = 6

# How loud each sound sits in the mix (1.0 = its master at full level).
GAIN = {"boot": 0.50, "touch": 0.42, "creak": 0.34, "warning": 0.50, "snap": 1.0, "buckle": 0.95,
        "collapse": 1.0, "heal": 0.62, "fault": 0.5, "alarm": 0.6, "tare": 0.4,
        "clank": 0.5, "thud": 0.8}
VARY_PITCH = {"creak", "clank", "thud"}   # repeats should not sound like a machine
CROWD_WINDOW = 0.5                        # seconds: creaks this close together share the level


def resample(stereo, rate):
    """Play `stereo` faster (rate > 1) or slower, by linear interpolation."""
    n = int(stereo.shape[1] / rate)
    position = np.arange(n) * rate
    return np.stack([np.interp(position, np.arange(stereo.shape[1]), channel) for channel in stereo])


def pan(stereo, where):
    """Equal-power pan: where = -1 (left) .. +1 (right). Keeps the sample's own width."""
    angle = (np.clip(where, -1, 1) + 1) * np.pi / 4
    left, right = np.cos(angle) * np.sqrt(2), np.sin(angle) * np.sqrt(2)
    return np.stack([stereo[0] * left, stereo[1] * right])


def room_tone(rng, n):
    """The sound of an empty gallery: very quiet, low, never quite still."""
    tone = np.stack([sfx.lowpass(rng.standard_normal(n), 420, 1) for _ in range(2)])
    tone += 0.6 * np.stack([sfx.bandpass(rng.standard_normal(n), 60, 140) for _ in range(2)])
    swell = 1 + 0.25 * np.sin(2 * np.pi * np.arange(n) / sfx.RATE / 7.3)
    tone *= swell
    return tone / np.sqrt(np.mean(tone ** 2)) * 10 ** (-54 / 20)


def limiter(stereo, ceiling=0.89, knee=0.66):
    """Soft-knee peak limiter: transparent below the knee, never above the ceiling."""
    peak = np.max(np.abs(stereo), axis=0)
    # Look ahead 5 ms and release over 120 ms, so the gain moves before the peak arrives.
    window = int(0.005 * sfx.RATE)
    ahead = np.maximum.reduce([np.roll(peak, -k) for k in range(0, window, max(1, window // 8))])
    over = np.maximum(ahead, 1e-9)
    wanted = np.where(over > knee, (knee + (ceiling - knee) * np.tanh((over - knee) / (ceiling - knee))) / over, 1.0)
    gain = np.empty_like(wanted)
    release = np.exp(-1 / (0.12 * sfx.RATE))
    g = 1.0
    for i, w in enumerate(wanted):   # one pass; a few million samples
        g = w if w < g else 1 - (1 - g) * release
        g = min(g, w)
        gain[i] = g
    return stereo * gain


def mix(events, duration, wav_dir, gain_db=0.0, seed=7):
    rng = np.random.default_rng(seed)
    samples = {path.stem: sfx.read_wav(path) for path in sorted(pathlib.Path(wav_dir).glob("*.wav"))}
    n = int((duration + 0.5) * sfx.RATE)
    track = room_tone(rng, n)
    creaks = 0
    recent = []   # start times of the last few creaks
    used = {}
    for event in sorted(events, key=lambda e: e["t"]):
        name = SOUND_NAMES[event["id"]] if event["kind"] == "firmware" else event["id"]
        key = name
        crowd = 1.0
        if name == "creak":
            key = f"creak{1 + creaks % CREAK_VARIANTS}"
            creaks += 1
            # A burst of creaks is one groan, not a dozen at full level on top of each other.
            recent = [t for t in recent if event["t"] - t < CROWD_WINDOW]
            crowd = 1 / np.sqrt(1 + len(recent))
            recent.append(event["t"])
        if key not in samples:
            continue
        sound = samples[key]
        if name in VARY_PITCH:
            sound = resample(sound, rng.uniform(0.86, 1.14))
        intensity = float(event.get("intensity", 1.0))
        gain = GAIN.get(name, 0.5) * (0.35 + 0.65 * intensity) * crowd
        sound = pan(sound, (float(event.get("place", 0.5)) - 0.5) * 1.5) * gain
        start = int(event["t"] * sfx.RATE)
        end = min(n, start + sound.shape[1])
        if end > start:
            track[:, start:end] += sound[:, : end - start]
        used[name] = used.get(name, 0) + 1
    # Fade the room in and out so the film does not start or stop with a click.
    edge = int(0.4 * sfx.RATE)
    track[:, :edge] *= np.linspace(0, 1, edge) ** 0.5
    track[:, -edge:] *= np.linspace(1, 0, edge)
    return limiter(track * 10 ** (gain_db / 20)), used


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("sounds", type=pathlib.Path, help="sounds.json written by tools/render/render.mjs")
    parser.add_argument("output", type=pathlib.Path, help="soundtrack to write (.wav)")
    parser.add_argument("--wav", type=pathlib.Path, default=sfx.REPO / "extras" / "sounds" / "wav")
    parser.add_argument("--gain", type=float, default=3.0,
                        help="dB of make-up gain into the limiter (default 3: about -16 LUFS for the demo)")
    args = parser.parse_args()

    log = json.loads(args.sounds.read_text())
    track, used = mix(log["sounds"], log["duration"], args.wav, args.gain)
    track = track[:, : int(log["duration"] * sfx.RATE)]
    sfx.write_wav(args.output, track)
    rms = 20 * np.log10(np.sqrt(np.mean(track ** 2)))
    print(f"{args.output}: {track.shape[1] / sfx.RATE:.1f} s, peak {np.max(np.abs(track)):.2f}, rms {rms:.1f} dBFS")
    print("  " + ", ".join(f"{count} x {name}" for name, count in sorted(used.items(), key=lambda item: -item[1])))


if __name__ == "__main__":
    main()
