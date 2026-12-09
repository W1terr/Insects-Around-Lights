"""Cuts the insect sounds out of two recordings (freesound_community on Pixabay):

  insect-wings-27859.mp3   -> Flutter01-03 (single flutters, away from its sharp clicks)
  buzzing-insect-26359.mp3 -> Buzz01-02 (the swells where it flies past the microphone)
Few files on purpose: the game varies their pitch a little every time anyway.

The wing recording is very quiet with a hiss under it, so the hiss is gated out (spectral gate, profile taken from its
quietest moments) before the gain goes up. Each cut gets a high pass, short fades and a fixed loudness.
Writes res/Sound/fx/InsectsAroundLights/*.wav (44.1 kHz 16 bit mono).
usage: python cut_sounds.py [wings.mp3] [buzz.mp3] [plot.png]   (numpy, miniaudio; matplotlib for the plot)
"""
import sys
import wave
from pathlib import Path

import miniaudio
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "res" / "Sound" / "fx" / "InsectsAroundLights"
RATE = 44100
WINGS = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("D:/freesound_community-insect-wings-27859.mp3")
BUZZ = Path(sys.argv[2]) if len(sys.argv) > 2 else Path("D:/freesound_community-buzzing-insect-26359.mp3")
PLOT = sys.argv[3] if len(sys.argv) > 3 else None


def load(path):
    d = miniaudio.decode_file(str(path), output_format=miniaudio.SampleFormat.FLOAT32, nchannels=1, sample_rate=RATE)
    return np.asarray(d.samples, dtype=np.float64)


def high_pass(a, cut):
    spec = np.fft.rfft(a)
    f = np.fft.rfftfreq(len(a), 1.0 / RATE)
    return np.fft.irfft(spec / np.sqrt(1.0 + (cut / np.maximum(f, 1e-3)) ** 8), len(a))


def stft(a, n=1024, hop=256):
    win = np.hanning(n)
    frames = np.lib.stride_tricks.sliding_window_view(np.pad(a, (n, n)), n)[::hop] * win
    return np.fft.rfft(frames, axis=1), win, hop, len(a)


def istft(spec, win, hop, length):
    frames = np.fft.irfft(spec, axis=1) * win
    n = frames.shape[1]
    out = np.zeros(hop * (len(frames) - 1) + n)
    norm = np.zeros_like(out)
    for i, fr in enumerate(frames):
        out[i * hop:i * hop + n] += fr
        norm[i * hop:i * hop + n] += win * win
    out /= np.maximum(norm, 1e-6)
    return out[n:n + length]


def denoise(a, strength=1.6, floor=0.06):
    """spectral gate: the hiss profile is the quietest fifth of the recording"""
    spec, win, hop, length = stft(a)
    mag = np.abs(spec)
    loud = mag.sum(1)
    noise = np.median(mag[loud <= np.percentile(loud, 20)], axis=0)
    gain = np.clip(1.0 - strength * noise / np.maximum(mag, 1e-12), floor, 1.0)
    # smoothed over time and frequency so it doesn't warble
    k = np.ones(3) / 3
    gain = np.apply_along_axis(lambda g: np.convolve(g, k, "same"), 0, gain)
    gain = np.apply_along_axis(lambda g: np.convolve(g, k, "same"), 1, gain)
    return istft(spec * gain, win, hop, length)


def envelope(a, ms=20):
    hop = int(RATE * ms / 1000)
    n = len(a) // hop
    return np.sqrt((a[:n * hop].reshape(n, hop) ** 2).mean(1)), hop


def best_windows(a, length, count, avoid=(), spread=1.0):
    """the loudest stretches of this length that don't overlap (nor touch the times in avoid)"""
    env, hop = envelope(a)
    w = max(1, int(length * RATE / hop))
    score = np.convolve(env, np.ones(w) / w, "valid")
    for t in avoid:
        i = int(t * RATE / hop)
        score[max(0, i - w):i + 1] = -1
    picks = []
    for _ in range(count):
        i = int(np.argmax(score))
        if score[i] <= 0:
            break
        picks.append(i * hop)
        score[max(0, i - int(w * spread)):i + int(w * spread)] = -1
    return sorted(picks)


def fades(a, fade_in, fade_out):
    a = a.copy()
    i, o = int(fade_in * RATE), int(fade_out * RATE)
    if i:
        a[:i] *= np.sin(np.linspace(0, np.pi / 2, i)) ** 2
    if o:
        a[-o:] *= np.cos(np.linspace(0, np.pi / 2, o)) ** 2
    return a


def trim(a, keep=0.08):
    """cut the quiet ends (below keep x the loudest moment)"""
    env, hop = envelope(a, 10)
    loud = np.where(env > env.max() * keep)[0]
    if len(loud) == 0:
        return a
    return a[max(0, (loud[0] - 2) * hop):min(len(a), (loud[-1] + 4) * hop)]


def level(a, rms, peak=0.9):
    a = a - a.mean()
    a *= rms / max(np.sqrt((a * a).mean()), 1e-12)
    p = np.abs(a).max()
    return a * (peak / p) if p > peak else a


def write(name, a):
    OUT.mkdir(parents=True, exist_ok=True)
    pcm = (np.clip(a, -1, 1) * 32767).astype("<i2")
    with wave.open(str(OUT / name), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(pcm.tobytes())
    print(f"{name}: {len(a) / RATE:.2f} s, peak {np.abs(a).max():.2f}, rms {np.sqrt((a * a).mean()):.3f}")


def main():
    wings = high_pass(load(WINGS), 150)
    buzz = high_pass(load(BUZZ), 90)

    # the clicks: the sharpest short spikes in the wing recording (the flutters keep away from them)
    spikes = []
    env, hop = envelope(wings, 5)
    for i in np.argsort(np.abs(wings))[::-1]:
        t = i / RATE
        if all(abs(t - s) > 0.15 for s in spikes):
            spikes.append(t)
        if len(spikes) == 2:
            break
    spikes.sort()

    clean = denoise(wings)
    sounds = {}
    # single flutters: the busiest half seconds away from the clicks
    for n, start in enumerate(best_windows(clean, 0.55, 3, avoid=spikes), 1):
        cut = trim(clean[start:start + int(0.7 * RATE)])
        sounds[f"Flutter{n:02}.wav"] = level(fades(cut, 0.02, 0.08), 0.06)
    # fly-bys: the swells of the buzz
    for n, start in enumerate(best_windows(buzz, 1.1, 2), 1):
        cut = buzz[max(0, start - int(0.15 * RATE)):start + int(1.25 * RATE)]
        sounds[f"Buzz{n:02}.wav"] = level(fades(cut, 0.15, 0.3), 0.028)

    print("clicks at", ", ".join(f"{t:.2f}" for t in spikes), "s")
    for name, a in sounds.items():
        write(name, a)

    if PLOT:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        fig, axes = plt.subplots(len(sounds), 1, figsize=(10, 1.0 * len(sounds)))
        for ax, (name, a) in zip(axes, sounds.items()):
            ax.plot(np.arange(len(a)) / RATE, a, lw=0.4)
            ax.set_xlim(0, 1.5)
            ax.set_ylim(-0.9, 0.9)
            ax.set_ylabel(name[:-4], rotation=0, ha="right", fontsize=7)
            ax.set_yticks([])
        fig.tight_layout()
        fig.savefig(PLOT, dpi=70)


if __name__ == "__main__":
    main()
