#!/usr/bin/env python3
"""Generate the gong chimes as 16 kHz mono 16-bit WAV files (stdlib only).

Each note is a few sine partials with an exponential decay, like a struck
metal bar. chime1 = two-note "ding-dong", chime2 = three rising notes.

    python3 wgong/tools/make_chimes.py
"""
import math
import struct
import wave
from pathlib import Path

RATE = 16000
OUT = Path(__file__).resolve().parent.parent / "sounds"

# (ratio to fundamental, relative amplitude, decay time constant in s)
PARTIALS = [(1.0, 1.0, 0.9), (2.0, 0.35, 0.5), (3.0, 0.15, 0.3), (4.2, 0.08, 0.15)]


def render(notes, length):
    """notes: list of (start_s, freq_hz, gain). Returns a list of float samples."""
    buf = [0.0] * int(length * RATE)
    for start, freq, gain in notes:
        s0 = int(start * RATE)
        for i in range(len(buf) - s0):
            t = i / RATE
            attack = min(1.0, t / 0.004)  # 4 ms attack to avoid clicks
            v = 0.0
            for ratio, amp, tau in PARTIALS:
                v += amp * math.exp(-t / tau) * math.sin(2 * math.pi * freq * ratio * t)
            buf[s0 + i] += gain * attack * v
    # 30 ms fade-out at the end
    fade = int(0.03 * RATE)
    for i in range(fade):
        buf[-1 - i] *= i / fade
    return buf


def write(name, samples, peak=0.8):
    m = max(abs(s) for s in samples) or 1.0
    scale = peak * 32767 / m
    OUT.mkdir(parents=True, exist_ok=True)
    path = OUT / name
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(s * scale)) for s in samples))
    print(f"{path}: {len(samples) / RATE:.2f} s")


if __name__ == "__main__":
    # E5 -> C5 ding-dong
    write("chime1.wav", render([(0.0, 659.25, 1.0), (0.6, 523.25, 1.0)], 2.6))
    # G4 -> C5 -> E5 rising
    write("chime2.wav", render([(0.0, 392.0, 0.9), (0.35, 523.25, 0.9), (0.7, 659.25, 1.0)], 2.6))
