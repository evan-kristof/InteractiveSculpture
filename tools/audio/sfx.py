#!/usr/bin/env python3
"""Synthesise the sculpture's sound effects.

Every sound is built from first principles with numpy: struck-metal modes, stick-slip pulse
trains, filtered noise and a synthetic room. Nothing is sampled from a recording, so the
pack is free of third-party rights and can be regenerated bit for bit.

    python3 tools/audio/sfx.py            # writes extras/sounds and simulator/sounds

Outputs
    extras/sounds/wav/<name>.wav          48 kHz stereo masters
    extras/sounds/sdcard/mp3/00NN.mp3     the same, numbered for a DFPlayer Mini (NN = SoundId)
    simulator/sounds/<name>.mp3           for the browser simulator

Needs numpy, and ffmpeg for the MP3 files.

SPDX-License-Identifier: MIT
"""

import argparse
import pathlib
import shutil
import subprocess
import wave

import numpy as np

RATE = 48000
REPO = pathlib.Path(__file__).resolve().parents[2]

# SoundId numbers of the firmware (src/itruss/core/SoundEngine.h).
SOUND_IDS = {"boot": 1, "touch": 2, "creak": 3, "warning": 4, "snap": 5, "buckle": 6,
             "collapse": 7, "heal": 8, "fault": 9, "alarm": 10, "tare": 11}


# ---- building blocks ------------------------------------------------------------------------

def seconds(duration):
    return np.arange(int(duration * RATE)) / RATE


def silence(duration):
    return np.zeros(int(duration * RATE))


def spectrum_filter(signal, gain):
    """Filter by multiplying the spectrum with gain(frequency).

    A filter made this way has no delay, so it rings before a sharp onset as well as after it.
    The signal is padded with silence while it is filtered: without that the ringing ahead of
    an onset at the start of the buffer wraps round and comes out at the end as a faint echo.
    """
    pad = int(0.25 * RATE)
    padded = np.concatenate([np.zeros(pad), signal, np.zeros(pad)])
    frequency = np.fft.rfftfreq(len(padded), 1 / RATE)
    return np.fft.irfft(np.fft.rfft(padded) * gain(frequency), len(padded))[pad:pad + len(signal)]


def lowpass(signal, cutoff, order=2):
    return spectrum_filter(signal, lambda f: 1 / np.sqrt(1 + (f / cutoff) ** (2 * order)))


def highpass(signal, cutoff, order=2):
    return spectrum_filter(signal, lambda f: 1 / np.sqrt(1 + (cutoff / np.maximum(f, 1e-6)) ** (2 * order)))


def bandpass(signal, low, high, order=2):
    return highpass(lowpass(signal, high, order), low, order)


def noise(rng, duration):
    return rng.standard_normal(int(duration * RATE))


def decay(duration, tau, attack=0.0008):
    t = seconds(duration)
    return np.minimum(1, t / attack) * np.exp(-t / tau)


def modes(rng, duration, partials):
    """Struck metal: a sum of decaying sine partials [(frequency, amplitude, decay time)]."""
    t = seconds(duration)
    out = np.zeros_like(t)
    for frequency, amplitude, tau in partials:
        out += amplitude * np.sin(2 * np.pi * frequency * t + rng.uniform(0, 2 * np.pi)) * np.exp(-t / tau)
    # Ease in over a fraction of a millisecond, and out over the last third: a partial that is
    # still ringing when the buffer ends must not stop dead.
    return out * np.minimum(1, t / 0.0006) * np.clip((duration - t) / (0.33 * duration), 0, 1) ** 2


def bar_partials(fundamental, brightness=1.0, ring=1.0, count=6):
    """Partials of a free metal bar: strongly inharmonic, the upper ones die first."""
    ratios = [1.0, 2.756, 5.404, 8.933, 13.34, 18.64][:count]
    return [(fundamental * r, brightness ** k / (1 + 0.35 * k), ring * 0.9 / (1 + 0.9 * k))
            for k, r in enumerate(ratios)]


def chirp(duration, start, end):
    t = seconds(duration)
    frequency = start * (end / start) ** (t / duration)
    return np.sin(2 * np.pi * np.cumsum(frequency) / RATE)


def place(target, signal, at, gain=1.0):
    """Add `signal` into `target` starting at `at` seconds."""
    start = int(at * RATE)
    end = min(len(target), start + len(signal))
    if end > start:
        target[start:end] += signal[:end - start] * gain


def room(rng, signal, wet=0.22, rt60=1.3, tail=1.6):
    """Put a mono sound in a hard-walled gallery; returns stereo (2, n)."""
    length = int(tail * RATE)
    t = np.arange(length) / RATE
    out = []
    signal = signal.copy()
    edge = min(len(signal), int(0.04 * RATE))
    signal[-edge:] *= np.linspace(1, 0, edge)  # whatever is left at the end of the dry sound
    padded = np.concatenate([signal, np.zeros(length)])
    for _ in range(2):  # a different impulse response per ear
        impulse = rng.standard_normal(length) * np.exp(-6.91 * t / rt60)
        impulse = lowpass(highpass(impulse, 180), 5200)
        impulse[: int(0.012 * RATE)] *= np.linspace(0, 1, int(0.012 * RATE))  # pre-delay
        impulse[-length // 8:] *= np.linspace(1, 0, length // 8) ** 2          # die away, do not stop
        impulse /= np.sqrt(np.sum(impulse ** 2))
        size = len(padded) + length
        wet_signal = np.fft.irfft(np.fft.rfft(padded, size) * np.fft.rfft(impulse, size), size)[: len(padded)]
        out.append(padded + wet * wet_signal)
    return np.stack(out)


def finish(stereo, peak=0.89, fade=0.03):
    """Trim the tail, fade the end and normalise."""
    level = np.max(np.abs(stereo), axis=0)
    loud = np.nonzero(level > np.max(level) * 0.0025)[0]
    stereo = stereo[:, : min(stereo.shape[1], loud[-1] + int(0.05 * RATE))]
    n = int(fade * RATE)
    stereo[:, -n:] *= np.linspace(1, 0, n)
    return stereo * (peak / np.max(np.abs(stereo)))


# ---- the sounds -------------------------------------------------------------------------------

def bell(rng, frequency, duration, brightness=1.0):
    """A soft glassy bell: a few slightly inharmonic partials."""
    return modes(rng, duration, [(frequency, 1.0, 0.55), (frequency * 2.01, 0.42 * brightness, 0.32),
                                 (frequency * 3.02, 0.2 * brightness, 0.2), (frequency * 4.23, 0.1 * brightness, 0.12)])


def make_boot(rng):
    out = silence(1.3)
    for i, frequency in enumerate([523.25, 659.25, 783.99, 1046.5]):
        place(out, bell(rng, frequency, 0.9), 0.02 + i * 0.11, 0.5 + 0.12 * i)
    air = bandpass(noise(rng, 1.3), 3000, 9000) * np.sin(np.pi * np.linspace(0, 1, int(1.3 * RATE))) ** 2
    return room(rng, out + air * 0.02, wet=0.3)


def make_touch(rng):
    out = bell(rng, 880.0, 0.6, 0.6) * 0.8
    place(out, bell(rng, 1318.5, 0.5, 0.5), 0.045, 0.35)
    return room(rng, out, wet=0.28, tail=1.0)


def make_tare(rng):
    out = silence(0.42)
    for at, frequency, length in [(0.0, 1318.5, 0.07), (0.11, 1760.0, 0.12)]:
        t = seconds(length)
        place(out, np.sin(2 * np.pi * frequency * t) * np.sin(np.pi * t / length) ** 0.5, at, 0.7)
    return room(rng, out, wet=0.12, tail=0.6)


def make_creak(rng, variant):
    """Stick-slip: a train of tiny slips, each one ringing the metal, speeding up or slowing down."""
    styles = [  # duration, slip rate from -> to (Hz), resonance centre (Hz), ping?
        (0.55, 22, 60, 950, False), (0.80, 48, 16, 620, False), (0.38, 30, 85, 1400, False),
        (1.05, 14, 44, 480, False), (0.30, 0, 0, 1900, True), (0.62, 60, 24, 1150, False)]
    duration, rate_from, rate_to, centre, ping = styles[variant % len(styles)]
    if ping:
        # A single "tink" as the metal lets go.
        out = modes(rng, duration, bar_partials(centre, 0.8, 0.07)) * 0.7
        out += bandpass(noise(rng, duration), 2500, 9000) * decay(duration, 0.004) * 0.6
        return room(rng, out, wet=0.25, tail=0.9)
    n = int(duration * RATE)
    t = np.arange(n) / RATE
    rate = rate_from * (rate_to / rate_from) ** (t / duration)
    phase = np.cumsum(rate) / RATE
    slips = np.nonzero(np.diff(np.floor(phase)) > 0)[0]
    excitation = np.zeros(n)
    for index in slips:
        excitation[index] = rng.uniform(0.5, 1.0)
    grain = bandpass(noise(rng, 0.03), centre * 0.6, centre * 3.2) * decay(0.03, 0.006)
    body = np.convolve(excitation, grain)[:n]
    ring = np.convolve(excitation, modes(rng, 0.09, bar_partials(centre, 0.7, 0.05, 4)))[:n]
    envelope = np.sin(np.pi * np.clip(t / duration, 0, 1)) ** 0.6
    out = (body * 0.9 + ring * 0.45) * envelope
    out += lowpass(body, 220) * 1.8 * envelope  # the weight of the structure behind it
    return room(rng, out, wet=0.22, tail=1.0)


def make_warning(rng):
    """Metal under too much strain: a low groan that climbs, with a tremble."""
    duration = 1.5
    t = seconds(duration)
    glide = 96 * (1.32 ** (t / duration))
    phase = 2 * np.pi * np.cumsum(glide) / RATE
    groan = sum(np.sin(phase * r + rng.uniform(0, 6.28)) * a for r, a in [(1, 1.0), (2.76, 0.5), (4.1, 0.3), (5.4, 0.22), (7.3, 0.12)])
    tremble = 0.6 + 0.4 * np.sin(2 * np.pi * (7 + 9 * t / duration) * t)
    grit = bandpass(noise(rng, duration), 400, 2600) * (0.25 + 0.75 * (t / duration)) * 0.35
    out = (groan * tremble * 0.55 + grit * tremble) * np.sin(np.pi * t / duration) ** 0.5
    place(out, modes(rng, 0.5, bar_partials(1250, 0.8, 0.3)), 0.55, 0.35)
    place(out, modes(rng, 0.5, bar_partials(1730, 0.8, 0.25)), 1.02, 0.3)
    return room(rng, out, wet=0.3)


def make_snap(rng):
    """A member parting in tension: crack, whip, and the bar left ringing."""
    out = silence(2.0)
    crack = highpass(noise(rng, 0.12), 1800) * decay(0.12, 0.016, 0.0002)
    place(out, crack, 0.0, 1.3)
    place(out, chirp(0.11, 4200, 320) * decay(0.11, 0.035), 0.004, 0.55)        # the whip of the release
    place(out, modes(rng, 1.9, bar_partials(410, 0.9, 1.1)), 0.006, 0.6)         # one half ringing
    place(out, modes(rng, 1.6, bar_partials(545, 0.85, 0.8)), 0.021, 0.42)       # and the other
    t = seconds(0.3)
    place(out, np.sin(2 * np.pi * (95 * np.exp(-t * 9) + 48) * t) * decay(0.3, 0.07), 0.0, 1.1)  # body
    for _ in range(5):  # rattle of the loose ends
        place(out, modes(rng, 0.18, bar_partials(rng.uniform(900, 2600), 0.7, 0.12, 3)), rng.uniform(0.09, 0.5), rng.uniform(0.08, 0.2))
    return room(rng, out, wet=0.34, rt60=1.5, tail=1.9)


def make_buckle(rng):
    """A member folding in compression: a crunch, a boom and a groan as it gives."""
    out = silence(2.2)
    for k in range(6):  # the crunch: a quick run of crackles
        at = 0.0 + k * rng.uniform(0.016, 0.045)
        place(out, bandpass(noise(rng, 0.06), 350, 3400) * decay(0.06, 0.012, 0.0003), at, rng.uniform(0.6, 1.1))
    t = seconds(0.5)
    place(out, np.sin(2 * np.pi * (70 * np.exp(-t * 5) + 40) * t) * decay(0.5, 0.13), 0.01, 1.25)
    t = seconds(0.75)
    glide = 310 * (0.36 ** (t / 0.75))
    groan = np.sin(2 * np.pi * np.cumsum(glide) / RATE) + 0.5 * np.sin(2 * np.pi * np.cumsum(glide * 2.76) / RATE)
    place(out, groan * np.sin(np.pi * t / 0.75) ** 0.7 * (0.7 + 0.3 * np.sin(2 * np.pi * 23 * t)), 0.05, 0.42)
    place(out, modes(rng, 1.4, bar_partials(265, 0.75, 0.8)), 0.03, 0.4)
    for _ in range(4):
        place(out, modes(rng, 0.2, bar_partials(rng.uniform(500, 1500), 0.7, 0.15, 3)), rng.uniform(0.2, 0.7), rng.uniform(0.07, 0.16))
    return room(rng, out, wet=0.34, rt60=1.5, tail=1.9)


def make_collapse(rng):
    """Everything coming down: a boom, a cascade of clangs thinning out, a rumble underneath."""
    duration = 4.2
    out = silence(duration)
    t = seconds(0.9)
    place(out, np.sin(2 * np.pi * (62 * np.exp(-t * 3) + 34) * t) * decay(0.9, 0.3), 0.0, 1.3)
    place(out, lowpass(noise(rng, 0.5), 700) * decay(0.5, 0.07, 0.0005), 0.0, 1.0)
    time = 0.06
    for k in range(16):
        fundamental = rng.uniform(180, 760)
        level = (0.75 - 0.036 * k) * rng.uniform(0.6, 1.0)
        place(out, modes(rng, 1.3, bar_partials(fundamental, 0.85, rng.uniform(0.45, 1.0))), time, level * 0.6)
        place(out, bandpass(noise(rng, 0.05), 600, 5000) * decay(0.05, 0.009, 0.0002), time, level * 0.7)
        time += rng.uniform(0.05, 0.11) * (1 + k * 0.22)
    rumble = lowpass(noise(rng, duration), 95)
    tt = seconds(duration)
    out += rumble / np.max(np.abs(rumble)) * np.exp(-tt / 1.1) * 0.75
    for _ in range(7):  # the last bits settling
        place(out, modes(rng, 0.25, bar_partials(rng.uniform(900, 2400), 0.7, 0.12, 3)), rng.uniform(2.1, 3.4), rng.uniform(0.04, 0.1))
    return room(rng, out, wet=0.4, rt60=1.8, tail=2.2)


def make_heal(rng):
    """Welding itself back together: a rising run of bells over a swell of bright air."""
    duration = 2.3
    out = silence(duration)
    scale = [392.0, 523.25, 587.33, 783.99, 880.0, 1174.7, 1568.0]
    for i, frequency in enumerate(scale):
        place(out, bell(rng, frequency, 1.2, 0.8), 0.05 + i * 0.16, 0.3 + 0.05 * i)
    t = seconds(duration)
    shimmer = highpass(noise(rng, duration), 5200) * (t / duration) ** 2 * np.exp(-np.maximum(0, t - 1.5) / 0.25) * 0.11
    hum = np.sin(2 * np.pi * np.cumsum(110 * (2 ** (t / duration))) / RATE) * np.sin(np.pi * t / duration) ** 2 * 0.16
    place(out, bell(rng, 1568.0, 1.0) + bell(rng, 2093.0, 1.0) * 0.6, 1.25, 0.34)
    return room(rng, out + shimmer + hum, wet=0.38, rt60=1.7, tail=2.0)


def make_fault(rng):
    out = silence(0.95)
    for i in range(3):
        t = seconds(0.14)
        buzz = sum(np.sin(2 * np.pi * 147 * h * t) / h for h in range(1, 9, 2))
        place(out, buzz * np.sin(np.pi * t / 0.14) ** 0.3, i * 0.24, 0.5)
    return room(rng, lowpass(out, 2400), wet=0.12, tail=0.7)


def make_alarm(rng):
    t = seconds(0.66)
    frequency = 900 + 900 * (0.5 - 0.5 * np.cos(2 * np.pi * t / 0.66))
    phase = 2 * np.pi * np.cumsum(frequency) / RATE
    out = (np.sin(phase) + 0.3 * np.sin(2 * phase)) * np.minimum(1, np.minimum(t, 0.66 - t) / 0.01)
    return room(rng, out * 0.8, wet=0.1, tail=0.5)


def make_clank(rng):
    """A weight settling on its hook."""
    out = modes(rng, 0.6, [(338, 1.0, 0.11), (902, 0.6, 0.07), (1540, 0.35, 0.05), (2710, 0.2, 0.03)])
    out += bandpass(noise(rng, 0.6), 700, 5200) * decay(0.6, 0.006, 0.0002) * 0.8
    t = seconds(0.6)
    out += np.sin(2 * np.pi * 88 * t) * decay(0.6, 0.05) * 0.9
    place(out, modes(rng, 0.3, [(2950, 0.3, 0.06), (4410, 0.2, 0.04)]), 0.07, 0.6)  # the chain
    return room(rng, out, wet=0.2, tail=0.9)


def make_thud(rng):
    """Something heavy meeting the floor."""
    t = seconds(0.7)
    out = np.sin(2 * np.pi * (78 * np.exp(-t * 6) + 42) * t) * decay(0.7, 0.14) * 1.2
    out += lowpass(noise(rng, 0.7), 900) * decay(0.7, 0.03, 0.0003) * 0.9
    out += modes(rng, 0.7, bar_partials(rng.uniform(260, 420), 0.7, 0.35, 4)) * 0.3
    return room(rng, out, wet=0.3, tail=1.2)


def build_all(seed=2026):
    """name -> stereo array. One generator per sound, so editing one leaves the others alone."""
    makers = {"boot": make_boot, "touch": make_touch, "warning": make_warning, "snap": make_snap,
              "buckle": make_buckle, "collapse": make_collapse, "heal": make_heal, "fault": make_fault,
              "alarm": make_alarm, "tare": make_tare, "clank": make_clank, "thud": make_thud}
    sounds = {}
    for index, (name, maker) in enumerate(makers.items()):
        sounds[name] = finish(maker(np.random.default_rng(seed + 101 * index)))
    for variant in range(6):
        sounds[f"creak{variant + 1}"] = finish(make_creak(np.random.default_rng(seed + 7000 + variant), variant), peak=0.8)
    return sounds


# ---- files ------------------------------------------------------------------------------------

def write_wav(path, stereo):
    path.parent.mkdir(parents=True, exist_ok=True)
    data = (np.clip(stereo.T, -1, 1) * 32767).astype("<i2")
    with wave.open(str(path), "wb") as handle:
        handle.setnchannels(2)
        handle.setsampwidth(2)
        handle.setframerate(RATE)
        handle.writeframes(data.tobytes())


def read_wav(path):
    with wave.open(str(path), "rb") as handle:
        frames = np.frombuffer(handle.readframes(handle.getnframes()), dtype="<i2")
        return frames.reshape(-1, handle.getnchannels()).T.astype(np.float64) / 32767


def encode_mp3(source, target, mono=False, bitrate="128k", rate=None):
    target.parent.mkdir(parents=True, exist_ok=True)
    command = ["ffmpeg", "-loglevel", "error", "-y", "-i", str(source), "-codec:a", "libmp3lame", "-b:a", bitrate]
    if mono:
        command += ["-ac", "1"]
    if rate:
        command += ["-ar", str(rate)]
    # No tags and no cover art: the DFPlayer chokes on some ID3 blocks.
    command += ["-map_metadata", "-1", "-id3v2_version", "0", "-write_xing", "0", str(target)]
    subprocess.run(command, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--seed", type=int, default=2026)
    parser.add_argument("--wav-only", action="store_true", help="skip the MP3 packs")
    args = parser.parse_args()

    sounds = build_all(args.seed)
    wav_dir = REPO / "extras" / "sounds" / "wav"
    for name, stereo in sounds.items():
        write_wav(wav_dir / f"{name}.wav", stereo)
        print(f"{name:10s} {stereo.shape[1] / RATE:5.2f} s")
    if args.wav_only:
        return
    if shutil.which("ffmpeg") is None:
        raise SystemExit("ffmpeg not found: WAV masters written, MP3 packs skipped")

    web = REPO / "simulator" / "sounds"
    card = REPO / "extras" / "sounds" / "sdcard" / "mp3"
    for name in sounds:
        encode_mp3(wav_dir / f"{name}.wav", web / f"{name}.mp3", bitrate="112k")
    for name, number in SOUND_IDS.items():
        # The DFPlayer plays one file per SoundId; the creak it gets is the most typical one.
        source = wav_dir / ("creak1.wav" if name == "creak" else f"{name}.wav")
        encode_mp3(source, card / f"{number:04d}.mp3", mono=True, bitrate="128k", rate=44100)
    print(f"wrote {len(sounds)} sounds to {web.relative_to(REPO)} and {len(SOUND_IDS)} tracks to {card.relative_to(REPO)}")


if __name__ == "__main__":
    main()
