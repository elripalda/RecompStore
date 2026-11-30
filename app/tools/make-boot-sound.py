#!/usr/bin/env python3
"""RecompStore 2.7: the boot's sound, made the way the design page plays it (Web Audio), offline.

A low warm hum fades in as the screen lights up and holds while the library loads; three soft
mallet notes land with the logo's three pieces (E5, B5, then F#6 over a low E/B swell); the hum
fades as the logo flies up to the header. A small room's reverb on all of it.

  0.06 s  the hum starts (up over 1.4 s)
  0.60    the arrow: E5
  0.85    the bowl:  B5
  1.10    the leg:   F#6 and F#5, and the swell
  3.50    the hum fades over 1.6 s

usage: tools/make-boot-sound.py <out.wav>   (48 kHz stereo, 16-bit)
"""
import sys
import wave
import numpy as np
from scipy.signal import lfilter, fftconvolve

SR = 48000
LEN = 5.8
N = int(SR * LEN)
t = np.arange(N) / SR
rng = np.random.default_rng(27)


def osc(kind, f, cents=0.0):
    f = f * 2 ** (cents / 1200)
    ph = (f * t) % 1.0
    if kind == 'sine':
        return np.sin(2 * np.pi * ph)
    if kind == 'triangle':
        return 4 * np.abs(ph - 0.5) - 1
    if kind == 'sawtooth':
        # band-limited a little: a few harmonics are all a 420 Hz low-pass lets through anyway
        out = np.zeros(N)
        for k in range(1, 24):
            out += np.sin(2 * np.pi * k * f * t) / k
        return out * (2 / np.pi)
    raise ValueError(kind)


def lowpass(x, cutoff, q=0.7071):
    """A biquad low-pass whose cutoff may move (an array): run in blocks of 64 samples."""
    cut = np.broadcast_to(np.asarray(cutoff, float), x.shape)
    y = np.zeros_like(x)
    zi = np.zeros(2)
    B = 64
    for s in range(0, len(x), B):
        fc = float(np.clip(cut[s], 20, SR * 0.45))
        w0 = 2 * np.pi * fc / SR
        al = np.sin(w0) / (2 * q)
        cw = np.cos(w0)
        b = np.array([(1 - cw) / 2, 1 - cw, (1 - cw) / 2])
        a = np.array([1 + al, -2 * cw, 1 - al])
        b, a = b / a[0], a / a[0]
        y[s:s + B], zi = lfilter(b, a, x[s:s + B], zi=zi)
    return y


def env_attack_decay(start, peak, attack, end_t, floor=0.0008):
    """0 -> peak over attack, then exponential down to floor at end_t (Web Audio's ramps)."""
    e = np.zeros(N)
    a0, a1 = int(start * SR), int((start + attack) * SR)
    e[a0:a1] = np.linspace(0, peak, a1 - a0, endpoint=False)
    d1 = min(N, int(end_t * SR))
    if d1 > a1:
        k = np.linspace(0, 1, d1 - a1)
        e[a1:d1] = peak * (floor / peak) ** k
    return e


def mallet(freq, at, gain=0.16, length=1.6):
    body = sum(osc('sine', freq * m) * amp for m, amp in ((1, 1), (2.756, 0.28), (4.0, 0.07)))
    body[: int(at * SR)] = 0
    # the filter closes from 7x to 1.6x the note over its length (exponentially)
    k = np.clip((t - at) / length, 0, 1)
    cutoff = freq * 7 * (1.6 / 7) ** k
    return lowpass(body, cutoff) * env_attack_decay(at, gain, 0.006, at + length)


def swell(freqs, at):
    x = np.zeros(N)
    for i, f in enumerate(freqs):
        for det in (-4, 4):
            x += osc('triangle', f, det + i)
    x = lowpass(x, 900)
    e = env_attack_decay(at, 0.06, 0.5, at + 3.2)
    e[int((at + 3.4) * SR):] = 0
    return x * e


def hum(on, off):
    lfo = np.sin(2 * np.pi * 0.18 * t) * 90
    x = (osc('sawtooth', 41.2, -6) + osc('sawtooth', 41.2, 6) + osc('triangle', 82.41) + osc('sine', 123.47, 3))
    x = lowpass(x, 420 + lfo, 0.7)
    g = np.zeros(N)
    i0, i1 = int(on * SR), int((on + 1.4) * SR)
    g[i0:i1] = np.linspace(0, 0.075, i1 - i0, endpoint=False)
    j0 = int(off * SR)
    g[i1:j0] = 0.075
    j1 = int((off + 1.6) * SR)
    g[j0:j1] = np.linspace(0.075, 0, j1 - j0, endpoint=False)
    return x * g


dry = hum(0.06, 3.5) * 0.6
dry += mallet(659.25, 0.60)
dry += mallet(987.77, 0.85, 0.14)
dry += mallet(1479.98, 1.10, 0.12, 2.2)
dry += mallet(739.99, 1.12, 0.06, 2.2)
dry += swell([82.41, 123.47, 164.81], 1.15)

# The room: 2.2 s of noise falling away, one per side, at 0.32 (normalised as Web Audio does).
L = int(SR * 2.2)
outs = []
for ch in range(2):
    ir = (rng.random(L) * 2 - 1) * (1 - np.arange(L) / L) ** 3.2
    ir *= 1.0 / np.sqrt(np.sum(ir ** 2) * 1.0) * 0.125  # about unit loudness, as the convolver does
    wet = fftconvolve(dry, ir)[:N]
    outs.append(dry + wet * 0.32)
st = np.stack(outs, 1)
# a short fade at the very end, and peaks at -7.5 dBFS, near the menus own sounds
st[-int(0.2 * SR):] *= np.linspace(1, 0, int(0.2 * SR))[:, None]
st *= 0.42 / np.max(np.abs(st))
pcm = (st * 32767).round().clip(-32768, 32767).astype('<i2')
with wave.open(sys.argv[1], 'wb') as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes(pcm.tobytes())
print('wrote', sys.argv[1], f'{LEN:.1f}s')
