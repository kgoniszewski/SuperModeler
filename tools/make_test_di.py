#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Synthesise a dry guitar-like DI track (Karplus-Strong plucks) for listening tests.

Not a real guitar recording: good enough to hear clean/crunch/drive behaviour without shipping
someone else's audio. Peaks around -6 dBFS, 48 kHz mono float WAV.

usage: make_test_di.py out.wav
"""
import struct
import sys

import numpy as np

FS = 48000
rng = np.random.default_rng(7)

# E standard, MIDI note numbers of open strings low to high.
OPEN = [40, 45, 50, 55, 59, 64]


def hz(midi):
    return 440.0 * 2 ** ((midi - 69) / 12)


def pluck(freq, seconds, brightness=0.5, decay=0.996):
    n = int(seconds * FS)
    period = int(round(FS / freq))
    buf = rng.uniform(-1, 1, period)
    # Soften the excitation (pick position / pick hardness).
    for _ in range(int(3 * (1 - brightness)) + 1):
        buf = 0.5 * (buf + np.roll(buf, 1))
    out = np.zeros(n)
    for i in range(n):
        j = i % period
        out[i] = buf[j]
        buf[j] = decay * 0.5 * (buf[j] + buf[(j + 1) % period])
    return out


def strum(frets, at, seconds, track, spread=0.012, gain=1.0):
    for s, fret in enumerate(frets):
        if fret is None:
            continue
        start = int((at + s * spread) * FS)
        note = pluck(hz(OPEN[s] + fret), seconds, brightness=0.6)
        end = min(len(track), start + len(note))
        track[start:end] += gain * note[: end - start] * (0.8 + 0.2 * rng.random())


def main():
    total = 10.0
    track = np.zeros(int(total * FS))
    t = 0.2
    # Open E, A, D chords, then a power-chord riff, then single notes.
    for frets in ([0, 2, 2, 1, 0, 0], [None, 0, 2, 2, 2, 0], [None, None, 0, 2, 3, 2]):
        strum(frets, t, 2.0, track)
        t += 1.6
    for i, frets in enumerate(([0, 2, 2, None, None, None], [3, 5, 5, None, None, None],
                               [5, 7, 7, None, None, None], [0, 2, 2, None, None, None])):
        strum(frets, t, 0.45, track, spread=0.004)
        t += 0.5
    for midi in (64, 67, 69, 71, 74, 76, 74, 71):
        track[int(t * FS): int(t * FS) + int(0.5 * FS)] += pluck(hz(midi), 0.5, brightness=0.7, decay=0.998)[: len(track) - int(t * FS)]
        t += 0.28

    track *= 0.5 / np.max(np.abs(track))  # -6 dBFS peak
    data = track.astype("<f4").tobytes()
    with open(sys.argv[1], "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " +
                struct.pack("<IHHIIHH", 16, 3, 1, FS, FS * 4, 4, 32) + b"data" + struct.pack("<I", len(data)) + data)


if __name__ == "__main__":
    main()
