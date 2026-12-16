#!/usr/bin/env python3
"""
IRONWAVE - procedural audio generator.

Synthesizes all 23 SFX (mono) and 3 looping music tracks (stereo) from scratch
using only Python's standard library + numpy, and writes PCM16 WAV files at
32 kHz into assets/audio/.  Also writes manifest.txt and runs a verification
pass over every generated file.

Everything is deterministic (fixed seeds) and self-contained:
  python3 tools/gen_audio.py            # generate + verify
  python3 tools/gen_audio.py --verify   # verify existing files only
"""

import math
import os
import sys
import time
import wave

import numpy as np

SR = 32000
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT_DIR = os.path.join(ROOT, "assets", "audio")
TWO_PI = 2.0 * math.pi

# ---------------------------------------------------------------------------
# Generic helpers
# ---------------------------------------------------------------------------


def db2lin(db):
    return 10.0 ** (db / 20.0)


def lin2db(v):
    return 20.0 * math.log10(max(float(v), 1e-12))


def tgrid(n):
    return np.arange(n, dtype=np.float64) / SR


def midi_hz(m):
    return 440.0 * 2.0 ** ((m - 69) / 12.0)


def smooth_attack(x, sec):
    """Raised-cosine fade in over `sec` seconds (in place safe copy)."""
    y = x.copy()
    a = min(int(sec * SR), len(y))
    if a > 1:
        y[:a] *= 0.5 - 0.5 * np.cos(np.linspace(0.0, math.pi, a))
    return y


def fade(x, fi=0.002, fo=0.005):
    """Raised-cosine fade-in / fade-out (seconds)."""
    y = np.array(x, dtype=np.float64, copy=True)
    n = len(y)
    a = min(int(fi * SR), n // 2)
    b = min(int(fo * SR), n // 2)
    if a > 1:
        w = 0.5 - 0.5 * np.cos(np.linspace(0.0, math.pi, a))
        if y.ndim == 1:
            y[:a] *= w
        else:
            y[:a] *= w[:, None]
    if b > 1:
        w = 0.5 + 0.5 * np.cos(np.linspace(0.0, math.pi, b))
        if y.ndim == 1:
            y[-b:] *= w
        else:
            y[-b:] *= w[:, None]
    return y


def normalize_peak(x, peak_db):
    m = float(np.max(np.abs(x)))
    if m < 1e-12:
        return x
    return x * (db2lin(peak_db) / m)


def to_len(x, n):
    """Crop or zero-pad to exactly n samples."""
    if len(x) == n:
        return x
    if len(x) > n:
        return x[:n]
    pad = np.zeros((n - len(x),) + x.shape[1:], dtype=x.dtype)
    return np.concatenate([x, pad], axis=0)


def softclip(x, drive=1.5):
    """Symmetric tanh saturation, unity-ish small signal gain."""
    return np.tanh(x * drive) / math.tanh(drive)


def _next_fast_len(n):
    """Smallest power of two >= n (fast for numpy FFT)."""
    return 1 << (max(1, int(n)) - 1).bit_length()


def filt(x, lo=None, hi=None, order=2, circular=False):
    """Zero-phase Butterworth-magnitude FFT filter (low/high/band)."""
    x = np.asarray(x, dtype=np.float64)
    n0 = x.shape[0]
    if circular:
        n = n0
        xin = x
    else:
        n = _next_fast_len(n0 + 256)
        pad_shape = (n - n0,) + x.shape[1:]
        xin = np.concatenate([x, np.zeros(pad_shape)], axis=0)
    f = np.fft.rfftfreq(n, 1.0 / SR)
    f[0] = 1e-9
    H = np.ones_like(f)
    if lo is not None:
        H *= 1.0 / np.sqrt(1.0 + (lo / f) ** (2 * order))
    if hi is not None:
        H *= 1.0 / np.sqrt(1.0 + (f / hi) ** (2 * order))
    if x.ndim == 2:
        H = H[:, None]
    y = np.fft.irfft(np.fft.rfft(xin, n=n, axis=0) * H, n=n, axis=0)
    return y[:n0] if not circular else y


def saw_from_t(freq, t, cutoff=None, max_h=48, rolloff=1.0, phase=0.0, detune=1.0):
    """Band-limited additive sawtooth. t is a time array in seconds."""
    f = freq * detune
    K = int(min(max_h, 0.45 * SR / f))
    if cutoff is not None:
        K = max(1, min(K, int(2.0 * cutoff / f + 2)))
    x = np.zeros(len(t))
    for k in range(1, K + 1):
        g = ((-1.0) ** (k + 1)) / (k ** rolloff)
        if cutoff is not None:
            g /= math.sqrt(1.0 + (k * f / cutoff) ** 4)
        x += g * np.sin(TWO_PI * k * f * t + k * phase)
    return x * (2.0 / math.pi)


def saw2_from_t(freq, t, cut_a, cut_b, max_h=48, rolloff=1.0, phase=0.0, detune=1.0):
    """Two band-limited saws sharing harmonic phases (bright & dark cutoff)."""
    f = freq * detune
    K = int(min(max_h, 0.45 * SR / f, max(2.5 * max(cut_a, cut_b) / f + 2, 1)))
    xa = np.zeros(len(t))
    xb = np.zeros(len(t))
    for k in range(1, K + 1):
        kf = k * f
        s = (((-1.0) ** (k + 1)) / (k ** rolloff)) * np.sin(TWO_PI * kf * t + k * phase)
        ga = 1.0 / math.sqrt(1.0 + (kf / cut_a) ** 4)
        gb = 1.0 / math.sqrt(1.0 + (kf / cut_b) ** 4)
        xa += s * ga
        xb += s * gb
    return xa * (2.0 / math.pi), xb * (2.0 / math.pi)


def pulse_from_t(freq, t, duty=0.5, cutoff=None, max_h=32, rolloff=1.0, phase=0.0, detune=1.0):
    """Band-limited additive pulse wave (duty=0.5 -> square)."""
    f = freq * detune
    K = int(min(max_h, 0.45 * SR / f))
    if cutoff is not None:
        K = max(1, min(K, int(2.5 * cutoff / f + 2)))
    x = np.zeros(len(t))
    for k in range(1, K + 1):
        g = math.sin(math.pi * k * duty) / (k ** rolloff)
        if cutoff is not None:
            g /= math.sqrt(1.0 + (k * f / cutoff) ** 4)
        x += g * np.sin(TWO_PI * k * f * t + k * phase)
    return x * (4.0 / math.pi)


def adsr(n, a, d, s, r, curve=1.0):
    """Simple ADSR envelope, n samples; a/d/r in seconds, s sustain 0..1."""
    e = np.full(n, float(s))
    na = min(int(a * SR), n)
    if na > 0:
        e[:na] = np.linspace(0.0, 1.0, na, endpoint=False) ** curve
    rem = n - na
    nd = min(int(d * SR), rem)
    if nd > 0:
        e[na:na + nd] = 1.0 + (s - 1.0) * np.linspace(0.0, 1.0, nd, endpoint=False)
    nr = min(int(r * SR), n)
    if nr > 1:
        e[n - nr:] *= 0.5 + 0.5 * np.cos(np.linspace(0.0, math.pi, nr))
    return e


def exp_env(n, tau, attack=0.001):
    t = tgrid(n)
    e = np.exp(-t / tau)
    a = min(int(attack * SR), n)
    if a > 1:
        e[:a] *= np.linspace(0.0, 1.0, a) ** 0.7
    return e


def thump(n, f0, f1, tau_pitch, tau_amp, attack=0.001, phase=0.0):
    """Pitch-dropping sine thump."""
    t = tgrid(n)
    f = f1 + (f0 - f1) * np.exp(-t / tau_pitch)
    ph = TWO_PI * np.cumsum(f) / SR + phase
    e = np.exp(-t / tau_amp)
    a = max(1, min(int(attack * SR), n))
    e[:a] *= np.linspace(0.0, 1.0, a)
    return np.sin(ph) * e


def reverb_oneshot(x, decay=0.5, wet=0.2, seed=1, hi=4500.0, lo=180.0, pre=0.012):
    """Mono reverb tail mixed into a one-shot (linear convolution, cropped)."""
    n = len(x)
    rng = np.random.default_rng(seed)
    L = int(decay * 1.6 * SR)
    tt = np.arange(L) / SR
    ir = rng.standard_normal(L) * np.exp(-6.9 * tt / decay)
    ir = filt(ir, lo=lo, hi=hi, order=2)
    ir /= max(1e-12, math.sqrt(float(np.sum(ir ** 2))))
    p = int(pre * SR)
    ir = np.concatenate([np.zeros(p), ir])
    wet_sig = np.convolve(x, ir)[:n]
    return x + wet * wet_sig


def finish_sfx(x, dur, peak_db, fi=0.001, fo=0.01, drive=None):
    n = int(round(dur * SR))
    y = to_len(np.asarray(x, dtype=np.float64), n)
    y = y - np.mean(y)
    if drive is not None:
        y = softclip(y / max(1e-9, np.max(np.abs(y))), drive)
    # DC removal above is followed by fades, peak normalisation and a final
    # sub-millisecond edge fade so the first/last samples are exactly zero.
    y = fade(y, fi, fo)
    y = normalize_peak(y, peak_db)
    y = fade(y, min(fi, 0.0005), min(fo, 0.002))
    return normalize_peak(y, peak_db)


# ---------------------------------------------------------------------------
# SFX synthesis
# ---------------------------------------------------------------------------


def sfx_shoot_pistol():
    dur = 0.13
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(101)
    body = thump(n, 190.0, 68.0, 0.014, 0.030)
    mid = pulse_from_t(140.0, t, duty=0.35, cutoff=1000.0, max_h=8) * np.exp(-t / 0.018)
    click = filt(rng.standard_normal(n), lo=1500.0, hi=7000.0, order=2) * np.exp(-t / 0.012)
    crack = filt(rng.standard_normal(n), lo=3000.0, order=2) * np.exp(-t / 0.005)
    click /= max(1e-9, np.max(np.abs(click)))
    crack /= max(1e-9, np.max(np.abs(crack)))
    x = 0.78 * body + 0.45 * mid + 1.05 * click + 0.55 * crack
    x = softclip(x * 0.80, 1.7)
    return finish_sfx(x, dur, -1.5, fi=0.0004, fo=0.012)


def sfx_shoot_shotgun():
    dur = 0.32
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(102)
    body = thump(n, 140.0, 42.0, 0.030, 0.085) + 0.5 * thump(n, 80.0, 50.0, 0.05, 0.12, phase=0.4)
    nz = rng.standard_normal(n)
    bright = filt(nz, lo=350.0, hi=5500.0, order=2)
    dark = filt(nz, lo=120.0, hi=750.0, order=2)
    mid = filt(nz, lo=800.0, hi=2600.0, order=2)
    bright /= max(1e-9, np.max(np.abs(bright)))
    dark /= max(1e-9, np.max(np.abs(dark)))
    mid /= max(1e-9, np.max(np.abs(mid)))
    # rough scatter: amplitude modulation + slightly delayed second burst
    scatter = 1.0 + 0.30 * np.sin(TWO_PI * 43.0 * t) * np.exp(-t / 0.1)
    blast = (bright * np.exp(-t / 0.030) * 0.85 + dark * np.exp(-t / 0.105) * 0.95 + mid * np.exp(-t / 0.055) * 0.45) * scatter
    blast *= smooth_attack(np.ones(n), 0.002)
    blast2 = np.concatenate([np.zeros(int(0.011 * SR)), blast])[:n] * 0.35
    x = 1.05 * body + 1.15 * blast + blast2
    x = softclip(x * 0.8, 1.8)
    return finish_sfx(x, dur, -1.2, fi=0.0004, fo=0.03)


def sfx_shoot_smg():
    dur = 0.08
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(103)
    pop = thump(n, 320.0, 155.0, 0.008, 0.018)
    body = pulse_from_t(170.0, t, duty=0.4, cutoff=850.0, max_h=6) * np.exp(-t / 0.014)
    tick = filt(rng.standard_normal(n), lo=800.0, hi=3800.0, order=2) * np.exp(-t / 0.010)
    tick /= max(1e-9, np.max(np.abs(tick)))
    x = 0.80 * pop + 0.20 * body + 0.80 * tick
    x = filt(x, hi=5000.0, order=2)  # keep it tight and non-harsh
    x = softclip(x * 0.9, 1.3)
    return finish_sfx(x, dur, -3.0, fi=0.0004, fo=0.012)


def sfx_shoot_rail():
    dur = 0.45
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(104)
    # descending zap with FM sizzle
    f = 170.0 + 3600.0 * np.exp(-t / 0.085)
    ph = TWO_PI * np.cumsum(f) / SR + 0.45 * np.sin(TWO_PI * 58.0 * t) * np.exp(-t / 0.15)
    zap = (np.sin(ph) + 0.35 * np.sin(2.0 * ph + 0.3) + 0.18 * np.sin(3.0 * ph)) * np.exp(-t / 0.105)
    zap *= smooth_attack(np.ones(n), 0.0015)
    f2 = 95.0 + 1800.0 * np.exp(-t / 0.06)
    ph2 = TWO_PI * np.cumsum(f2) / SR
    zap2 = np.sin(ph2) * np.exp(-t / 0.07) * 0.45
    # electric sizzle
    siz = filt(rng.standard_normal(n), lo=2600.0, hi=9000.0, order=2)
    siz /= max(1e-9, np.max(np.abs(siz)))
    gate = 0.35 + 0.65 * np.abs(np.sin(TWO_PI * 31.0 * t + 0.8 * np.sin(TWO_PI * 7.0 * t)))
    siz = siz * gate * np.exp(-t / 0.17) * smooth_attack(np.ones(n), 0.004)
    low = thump(n, 125.0, 46.0, 0.025, 0.055)
    x = 0.95 * zap + zap2 + 0.55 * siz + 0.95 * low
    x = softclip(x * 0.75, 1.5)
    return finish_sfx(x, dur, -1.2, fi=0.0005, fo=0.035)


def sfx_shoot_cannon():
    dur = 0.38
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(105)
    # hollow thoomp: filtered low thump + resonant puff
    th = thump(n, 175.0, 58.0, 0.035, 0.105)
    hollow = th + 0.25 * np.sin(2.0 * TWO_PI * np.cumsum(58.0 + 117.0 * np.exp(-t / 0.035)) / SR) * np.exp(-t / 0.07)
    hollow = filt(hollow, lo=42.0, hi=420.0, order=2)
    puff = filt(rng.standard_normal(n), lo=220.0, hi=1000.0, order=2) * np.exp(-t / 0.050)
    puff /= max(1e-9, np.max(np.abs(puff)))
    # mechanical clunk
    clunk = filter_metal_click(rng, n, [410.0, 630.0, 980.0, 1510.0], [0.030, 0.024, 0.018, 0.012], t)
    clack_n = filt(rng.standard_normal(n), lo=900.0, hi=3800.0, order=2) * np.exp(-t / 0.010)
    clack_n /= max(1e-9, np.max(np.abs(clack_n)))
    x = 1.0 * hollow + 0.50 * puff + 0.62 * clunk + 0.48 * clack_n * smooth_attack(np.ones(n), 0.0005)
    x = softclip(x * 0.8, 1.6)
    return finish_sfx(x, dur, -1.2, fi=0.0004, fo=0.03)


def filter_metal_click(rng, n, freqs, taus, t, amps=None):
    if amps is None:
        amps = [1.0 - 0.15 * i for i in range(len(freqs))]
    y = np.zeros(n)
    for f, tau, a in zip(freqs, taus, amps):
        y += a * np.sin(TWO_PI * f * t + rng.uniform(0, 0.5)) * np.exp(-t / tau)
    return y


def sfx_hit():
    dur = 0.05
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(106)
    metal = filter_metal_click(rng, n, [2150.0, 3180.0, 4420.0, 5850.0, 7350.0],
                               [0.013, 0.010, 0.008, 0.006, 0.004], t, [1.0, 0.75, 0.55, 0.4, 0.25])
    tick = filt(rng.standard_normal(n), lo=2400.0, hi=8000.0, order=2) * np.exp(-t / 0.004)
    tick /= max(1e-9, np.max(np.abs(tick)))
    body = thump(n, 240.0, 150.0, 0.006, 0.014)
    x = metal * 0.55 + tick * 0.55 + body * 0.5
    x = softclip(x, 1.2)
    return finish_sfx(x, dur, -2.5, fi=0.0003, fo=0.008)


def sfx_enemy_die():
    dur = 0.20
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(107)
    # descending crunchy mechanical pop
    f = 78.0 + 330.0 * np.exp(-t / 0.045)
    ph = TWO_PI * np.cumsum(f) / SR
    pop = (0.65 * pulse_from_t(1.0, ph / TWO_PI, duty=0.35, max_h=24, rolloff=0.9) +
           0.5 * np.sin(ph * 2.0 + 0.2))
    pop = pop * np.exp(-t / 0.075)
    crunch = 1.0 + 0.55 * np.sin(TWO_PI * 92.0 * t + 1.2 * np.sin(TWO_PI * 33.0 * t))
    pop = np.tanh(pop * crunch * 2.2)
    # squelchy filtered noise
    nz = rng.standard_normal(n)
    sq = filt(nz, lo=250.0, hi=1600.0, order=2) * np.exp(-t / 0.06)
    sq2 = filt(nz, lo=1600.0, hi=4500.0, order=2) * np.exp(-t / 0.028)
    sq /= max(1e-9, np.max(np.abs(sq)))
    sq2 /= max(1e-9, np.max(np.abs(sq2)))
    low = thump(n, 150.0, 65.0, 0.02, 0.06)
    x = 0.95 * pop + 0.4 * sq + 0.3 * sq2 * smooth_attack(np.ones(n), 0.001) + 0.5 * low
    x = softclip(x * 0.7, 1.6)
    return finish_sfx(x, dur, -1.8, fi=0.0005, fo=0.02)


def explosion_layer(rng, n, f0=110.0, f1=34.0, tau_amp=0.16, tau_lo=0.2, bright=1.0, crackle=0.5):
    t = tgrid(n)
    boom = thump(n, f0, f1, 0.06, tau_amp) + 0.45 * thump(n, f0 * 0.6, f1 * 0.8, 0.09, tau_amp * 1.4, phase=0.7)
    nz = rng.standard_normal(n)
    n_hi = filt(nz, lo=500.0, hi=6500.0, order=2)
    n_mid = filt(nz, lo=150.0, hi=1100.0, order=2)
    n_lo = filt(nz, lo=35.0, hi=280.0, order=2)
    for a in (n_hi, n_mid, n_lo):
        a /= max(1e-9, np.max(np.abs(a)))
    blast = (0.85 * bright * n_hi * np.exp(-t / 0.032) + 0.8 * n_mid * np.exp(-t / 0.10) +
             0.95 * n_lo * np.exp(-t / tau_lo))
    blast *= smooth_attack(np.ones(n), 0.002)
    # crackle: sparse impulses shaped by bandpass
    imp = (rng.random(n) < 0.006) * rng.standard_normal(n) * 4.0
    cr = filt(imp, lo=700.0, hi=4800.0, order=2) * np.exp(-t / 0.17) * smooth_attack(np.ones(n), 0.015)
    cr /= max(1e-9, np.max(np.abs(cr)))
    x = 1.0 * boom + 0.95 * blast + crackle * cr
    return softclip(x * 0.75, 1.7)


def sfx_explosion():
    dur = 0.55
    n = int(dur * SR)
    rng = np.random.default_rng(108)
    x = explosion_layer(rng, n, f0=110.0, f1=33.0, tau_amp=0.16, tau_lo=0.21, bright=1.2, crackle=0.65)
    return finish_sfx(x, dur, -1.5, fi=0.0005, fo=0.06)


def sfx_player_hurt():
    dur = 0.28
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(109)
    # dissonant pitched buzz (minor second + tritone) with falling pitch
    bend = 1.0 - 0.11 * (t / dur)
    ph1 = TWO_PI * np.cumsum(132.0 * bend) / SR
    ph2 = TWO_PI * np.cumsum(139.5 * bend) / SR
    ph3 = TWO_PI * np.cumsum(186.5 * bend) / SR
    buzz = (0.6 * pulse_from_t(1.0, ph1 / TWO_PI, duty=0.28, max_h=30, rolloff=0.9) +
            0.55 * pulse_from_t(1.0, ph2 / TWO_PI, duty=0.45, max_h=30, rolloff=0.9) +
            0.45 * np.sin(ph3 * 2.0) + 0.25 * np.sin(ph3 * 3.0))
    buzz = np.tanh(buzz * 3.2)
    buzz = filt(buzz, lo=90.0, hi=2300.0, order=2)
    env = adsr(n, 0.003, 0.05, 0.55, 0.08)
    buzz *= env
    thud = thump(n, 115.0, 46.0, 0.03, 0.07)
    grit = filt(rng.standard_normal(n), lo=800.0, hi=3200.0, order=2) * np.exp(-t / 0.035)
    grit /= max(1e-9, np.max(np.abs(grit)))
    x = buzz + 0.95 * thud + 0.3 * grit
    x = softclip(x * 0.65, 1.5)
    return finish_sfx(x, dur, -2.0, fi=0.0006, fo=0.035)


def sfx_dash():
    dur = 0.20
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(110)
    nz = rng.standard_normal(n)
    # band bank crossfaded by moving center frequency: swell up then fall away
    bands = [(220.0, 560.0), (500.0, 1150.0), (1000.0, 2200.0), (1900.0, 3800.0), (3200.0, 6800.0)]
    centers = [350.0, 760.0, 1500.0, 2700.0, 4600.0]
    tp = 0.055
    fc_t = 430.0 + 1900.0 * np.sin(math.pi * np.clip(t / 0.16, 0.0, 1.0)) ** 1.2
    x = np.zeros(n)
    for (lo, hi), c in zip(bands, centers):
        b = filt(nz, lo=lo, hi=hi, order=2)
        b /= max(1e-9, np.max(np.abs(b)))
        w = np.exp(-0.5 * ((np.log2(fc_t) - math.log2(c)) / 0.55) ** 2)
        x += b * w
    amp = (t / tp) * np.exp(1.0 - t / tp)
    amp[t > 3.5 * tp] = 0.0
    # keep a soft tail instead of hard-zeroing
    amp = np.where(t > 3.5 * tp, np.exp(-(t - 3.5 * tp) / 0.03) * amp[int(3.5 * tp * SR)], amp)
    x = x * amp
    x = filt(x, lo=150.0, hi=6000.0, order=2)
    x = softclip(x / max(1e-9, np.max(np.abs(x))), 1.1)
    return finish_sfx(x, dur, -3.0, fi=0.003, fo=0.04)


def sfx_pickup_weapon():
    dur = 0.26
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(111)
    t_start = 0.068
    x = np.zeros(n)
    # mechanical clack (two-part: latch then release)
    for k, (ts, g) in enumerate([(0.0, 1.0), (0.036, 0.6)]):
        ni = n - int(ts * SR)
        ti = tgrid(ni)
        clack = filt(rng.standard_normal(ni), lo=950.0, hi=4200.0, order=2) * np.exp(-ti / 0.009)
        clack /= max(1e-9, np.max(np.abs(clack)))
        clunk = thump(ni, 420.0, 260.0, 0.012, 0.022)
        metal = filter_metal_click(rng, ni, [760.0, 1140.0, 1720.0], [0.018, 0.014, 0.010], ti)
        seg = 0.55 * clack + 0.65 * clunk + 0.28 * metal
        x[int(ts * SR):] += g * seg
    # rising 3-note confirm (C5 E5 G5)
    for i, (ts, m, dlen) in enumerate([(t_start, 72, 0.070), (t_start + 0.052, 76, 0.070), (t_start + 0.104, 79, 0.086)]):
        ni = n - int(ts * SR)
        ti = tgrid(ni)
        f = midi_hz(m)
        tri = (np.sin(TWO_PI * f * ti) + (1.0 / 9.0) * np.sin(3 * TWO_PI * f * ti) + (1.0 / 25.0) * np.sin(5 * TWO_PI * f * ti))
        sq = pulse_from_t(f, ti, duty=0.5, cutoff=2800.0, max_h=10, rolloff=1.2) * 0.35
        env = adsr(ni, 0.003, 0.04, 0.55, 0.03)
        # gate notes to their slot (except the last one)
        if i < 2:
            env *= np.clip(1.0 - (ti - dlen + 0.012) / 0.025, 0.0, 1.0)
        x[int(ts * SR):] += 0.42 * (tri * 0.7 + sq) * env
    x = softclip(x * 0.9, 1.15)
    return finish_sfx(x, dur, -2.0, fi=0.0005, fo=0.02)


def sfx_pickup_scrap():
    dur = 0.07
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(112)
    # soft bright bolt/coin blip: two inharmonic partials with smooth envelope
    f1, f2, f3 = 1568.0, 2093.0, 2637.0
    x = (np.sin(TWO_PI * f1 * t) * np.exp(-t / 0.021) +
         0.42 * np.sin(TWO_PI * f2 * t) * np.exp(-t / 0.015) +
         0.16 * np.sin(TWO_PI * f3 * t) * np.exp(-t / 0.009))
    x = smooth_attack(x, 0.0025)
    spark = filt(rng.standard_normal(n), lo=3500.0, hi=7000.0, order=2) * np.exp(-t / 0.006) * 0.10
    spark /= max(1e-9, np.max(np.abs(spark)))
    x = x + spark
    x = filt(x, hi=6500.0, order=2)
    return finish_sfx(x, dur, -3.0, fi=0.0015, fo=0.018)


def sfx_pickup_health():
    dur = 0.30
    n = int(dur * SR)
    t = tgrid(n)
    x = np.zeros(n)

    def chime_note(f, ni, tau, attack=0.012):
        ti = tgrid(ni)
        w = (np.sin(TWO_PI * f * ti) + 0.30 * np.sin(TWO_PI * 2 * f * ti + 0.4) * np.exp(-ti / (tau * 0.6)) +
             0.22 * np.sin(TWO_PI * 3 * f * ti) * np.exp(-ti / (tau * 0.4)) +
             0.25 * np.sin(TWO_PI * 1.5 * f * ti) * np.exp(-ti / (tau * 0.7)))
        w += 0.35 * (np.sin(TWO_PI * f * 1.003 * ti) + 0.2 * np.sin(TWO_PI * 2 * f * 1.002 * ti))
        e = np.exp(-ti / tau)
        e *= 0.5 - 0.5 * np.cos(np.clip(ti / attack, 0.0, 1.0) * math.pi)
        return w * e

    # C5 then G5 (a warm fifth), overlapping crossfade
    n1 = int(0.185 * SR)
    n2 = n - int(0.108 * SR)
    x[:n1] += 0.95 * chime_note(midi_hz(72), n1, 0.085, attack=0.010)
    x[int(0.108 * SR):] += 1.0 * chime_note(midi_hz(79), n2, 0.085, attack=0.010)
    # gentle fade of first note's tail before second peaks
    x = filt(x, lo=120.0, hi=4500.0, order=2)
    x = reverb_oneshot(x, decay=0.28, wet=0.10, seed=212, hi=3500.0)
    return finish_sfx(x, dur, -2.5, fi=0.002, fo=0.035)


def sfx_upgrade_pick():
    dur = 0.42
    n = int(dur * SR)
    x = np.zeros(n)
    notes = [(0.000, 72, 0.60), (0.062, 76, 0.60), (0.124, 79, 0.62), (0.186, 84, 0.80), (0.252, 88, 0.30)]
    for ts, m, vel in notes:
        st = int(ts * SR)
        ni = n - st
        ti = tgrid(ni)
        f = midi_hz(m)
        tri = (np.sin(TWO_PI * f * ti) + (1.0 / 9.0) * np.sin(3 * TWO_PI * f * ti) +
               (1.0 / 25.0) * np.sin(5 * TWO_PI * f * ti))
        saw = saw_from_t(f, ti, cutoff=3200.0, max_h=16, rolloff=1.3) * 0.35
        det = np.sin(TWO_PI * f * 1.004 * ti) * 0.35
        w = 0.55 * tri + saw + det
        if m >= 84:
            w += 0.22 * np.sin(TWO_PI * 2 * f * ti) * np.exp(-ti / 0.09)
        tau = 0.14 if m < 84 else 0.12
        e = np.exp(-ti / tau) * adsr(ni, 0.004, 0.02, 0.9, 0.02)
        x[st:] += vel * w * e
    x = filt(x, lo=180.0, hi=6500.0, order=2)
    # simple echo + reverb sparkle
    x = reverb_oneshot(x, decay=0.36, wet=0.20, seed=214, hi=4500.0)
    d = int(0.085 * SR)
    x[d:] += 0.22 * x[:-d].copy()
    return finish_sfx(x, dur, -2.0, fi=0.0005, fo=0.05)


def horn_tone(f, ni, scoop=0.03, attack=0.012, release=0.018):
    ti = tgrid(ni)
    bend = 1.0 - scoop * np.exp(-ti / 0.022)
    ph = TWO_PI * np.cumsum(f * bend) / SR
    ff = ph / TWO_PI
    w = 0.55 * pulse_from_t(1.0, ff, duty=0.38, max_h=22, rolloff=1.0) + \
        0.40 * saw_from_t(1.0, ff, max_h=22, rolloff=1.05, phase=0.6, detune=1.004) + \
        0.42 * np.sin(ph * 0.5)
    w = np.tanh(w * 2.0) / math.tanh(2.0)
    env = np.ones(ni)
    a = int(attack * SR)
    env[:a] = np.linspace(0.0, 1.0, a) ** 0.7
    r = int(release * SR)
    env[-r:] *= 0.5 + 0.5 * np.cos(np.linspace(0.0, math.pi, r))
    # slight swell
    env *= 0.86 + 0.14 * np.sin(math.pi * np.clip(ti / (ni / SR), 0.0, 1.0))
    return w * env


def sfx_wave_start():
    dur = 0.85
    n = int(dur * SR)
    x = np.zeros(n)
    # two-tone industrial alarm: high (Ab4) / low (Eb4) alternating
    segs = [(0.00, 415.30), (0.21, 311.13), (0.42, 415.30), (0.63, 311.13)]
    for ts, f in segs:
        st = int(round(ts * SR))
        ni = int(0.195 * SR)
        seg = horn_tone(f, ni)
        x[st:st + ni] += seg
    # opening punch
    pn = int(0.25 * SR)
    tp = tgrid(pn)
    punch = thump(pn, 150.0, 52.0, 0.035, 0.085) * 0.8
    hitn = filt(np.random.default_rng(115).standard_normal(pn), lo=180.0, hi=1800.0, order=2) * np.exp(-tp / 0.035)
    hitn /= max(1e-9, np.max(np.abs(hitn)))
    x[:pn] += punch + 0.35 * hitn
    x = filt(x, lo=55.0, hi=3000.0, order=2)
    x = reverb_oneshot(softclip(x * 0.75, 1.8), decay=0.42, wet=0.14, seed=215, hi=3000.0, lo=150.0)
    return finish_sfx(x, dur, -2.5, fi=0.0008, fo=0.045)


def sfx_wave_clear():
    dur = 0.95
    n = int(dur * SR)
    x = np.zeros(n)

    def fanfare_note(f, ni, hold=True):
        ti = tgrid(ni)
        vib = 1.0 + 0.0045 * np.sin(TWO_PI * 5.4 * ti) * np.clip((ti - 0.08) / 0.12, 0.0, 1.0)
        ph = TWO_PI * np.cumsum(f * vib) / SR
        ff = ph / TWO_PI
        w = 0.55 * saw_from_t(1.0, ff, cutoff=3300.0, max_h=22, rolloff=1.0) + \
            0.45 * pulse_from_t(1.0, ff, duty=0.42, cutoff=3300.0, max_h=22, rolloff=1.0, phase=0.3) + \
            0.25 * np.sin(ph * 2.0 + 0.2)
        w = filt(w, lo=140.0, hi=5500.0, order=2)
        if hold:
            env = adsr(ni, 0.008, 0.10, 0.72, 0.09)
        else:
            env = adsr(ni, 0.006, 0.09, 0.55, 0.05) * np.exp(-ti / 0.20)
        return w * env

    # Ab4 -> C5 -> Eb5 -> Ab5 (triumphant Ab major), then final chord with C5+Eb5
    step = 0.132
    for i, m in enumerate([68, 72, 75]):
        st = int(round(i * step * SR))
        ni = int(round(step * SR + 0.06 * SR))
        seg = fanfare_note(midi_hz(m), ni, hold=False)
        x[st:st + ni] += 0.86 * seg
    last_st = int(round(3 * step * SR))
    ni = n - last_st
    x[last_st:] += 0.80 * fanfare_note(midi_hz(80), ni, hold=True)
    x[last_st:] += 0.36 * fanfare_note(midi_hz(68), ni, hold=True)
    x[last_st:] += 0.30 * fanfare_note(midi_hz(75), ni, hold=True)
    # sparkle top
    ts = tgrid(ni)
    x[last_st:] += 0.10 * np.sin(TWO_PI * midi_hz(92) * ts) * np.exp(-ts / 0.16)
    x = reverb_oneshot(x, decay=0.5, wet=0.18, seed=216, hi=4200.0)
    d = int(round(step * 0.85 * SR))
    echo = np.zeros(n)
    echo[d:] += 0.22 * x[:-d].copy()
    echo[2 * d:] += 0.10 * x[:-2 * d].copy()
    x = filt(x + echo, lo=80.0, hi=6000.0, order=2)
    return finish_sfx(softclip(x * 0.8, 1.2), dur, -2.0, fi=0.0006, fo=0.08)


def sfx_boss_roar():
    dur = 1.20
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(117)
    # low mechanical growl: wobbling saw + sub, heavy drive, formant banding
    wob = 2.6 * np.sin(TWO_PI * 6.3 * t) + 1.4 * np.sin(TWO_PI * 16.7 * t + 0.5)
    f = 50.0 - 7.0 * (t / dur) + wob
    ph = TWO_PI * np.cumsum(f) / SR
    ff = ph / TWO_PI
    growl = saw_from_t(1.0, ff, max_h=34, rolloff=0.95) + 0.55 * saw_from_t(1.0, ff, max_h=34, rolloff=0.95, phase=0.5, detune=1.5)
    growl += 0.7 * np.sin(ph) + 0.35 * np.sin(2 * ph + 0.3)
    growl = np.tanh(growl * 3.6)
    voice = 0.75 * filt(growl, lo=70.0, hi=650.0, order=2) + 0.5 * filt(growl, lo=650.0, hi=1700.0, order=2) + \
        0.25 * filt(growl, lo=1700.0, hi=3200.0, order=2)
    voice /= max(1e-9, np.max(np.abs(voice)))
    # rattling metal noise, AM at ~24 Hz with irregular phase
    nz = rng.standard_normal(n)
    rattle_n = filt(nz, lo=280.0, hi=3200.0, order=2)
    rattle_n /= max(1e-9, np.max(np.abs(rattle_n)))
    rat_am = 0.25 + 0.75 * (0.5 + 0.5 * np.sin(TWO_PI * 24.0 * t + 1.6 * np.sin(TWO_PI * 3.3 * t))) ** 2
    rattle = rattle_n * rat_am
    # mechanical clank onsets inside the roar
    clank = filter_metal_click(rng, n, [312.0, 487.0, 733.0, 1102.0], [0.10, 0.07, 0.05, 0.035], t, [0.7, 0.5, 0.45, 0.3])
    clank *= (0.6 + 0.4 * np.sin(TWO_PI * 24.0 * t) ** 2)
    env = adsr(n, 0.055, 0.15, 0.85, 0.16)
    env *= 0.88 + 0.12 * np.sin(TWO_PI * 2.2 * t - 0.5)
    x = (1.0 * voice + 0.34 * rattle + 0.25 * clank) * env
    x = filt(x, lo=32.0, hi=3600.0, order=2)
    x = reverb_oneshot(softclip(x * 0.85, 1.6), decay=0.45, wet=0.12, seed=217, hi=2500.0, lo=120.0)
    return finish_sfx(x, dur, -1.8, fi=0.002, fo=0.09)


def sfx_boss_die():
    dur = 1.60
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(118)
    x = np.zeros(n)
    # cascading explosions, each a bit smaller/higher than the last
    events = [(0.00, 120.0, 36.0, 0.15, 0.20, 1.0),
              (0.16, 135.0, 44.0, 0.11, 0.14, 0.85),
              (0.34, 110.0, 34.0, 0.14, 0.19, 1.0),
              (0.55, 150.0, 50.0, 0.09, 0.12, 0.75),
              (0.76, 125.0, 40.0, 0.12, 0.16, 0.9),
              (0.98, 170.0, 60.0, 0.07, 0.10, 0.65)]
    for ts, f0, f1, ta, tl, g in events:
        st = int(ts * SR)
        L = min(n - st, int(0.48 * SR))
        seg = explosion_layer(rng, L, f0=f0, f1=f1, tau_amp=ta, tau_lo=tl, bright=0.8, crackle=0.35)
        x[st:st + L] += g * seg * fade(np.ones(L), 0.001, 0.08)
    # descending power-down sweep
    t0 = 0.50
    st = int(t0 * SR)
    L = n - st
    ts = tgrid(L)
    prog = ts / (L / SR)
    f = 34.0 + 560.0 * np.exp(-ts / 0.26)
    f *= 1.0 + 0.012 * np.sin(TWO_PI * 9.0 * ts) * np.clip((prog - 0.35) / 0.3, 0.0, 1.0)
    ph = TWO_PI * np.cumsum(f) / SR
    ff = ph / TWO_PI
    sweep = 0.6 * saw_from_t(1.0, ff, max_h=22, rolloff=1.0) + 0.45 * pulse_from_t(1.0, ff, duty=0.4, max_h=22, rolloff=1.0) + 0.5 * np.sin(ph)
    sweep = np.tanh(sweep * 2.2)
    sweep = filt(sweep, lo=28.0, hi=2400.0, order=2)
    s_env = np.exp(-ts / 0.42) * np.clip(ts / 0.06, 0.0, 1.0)
    s_env *= 0.75 + 0.25 * (0.5 + 0.5 * np.sin(TWO_PI * 13.0 * ts))
    x[st:] += 0.8 * sweep * s_env
    # residual crackle
    imp = (rng.random(n) < 0.003) * rng.standard_normal(n) * 4.0
    cr = filt(imp, lo=600.0, hi=5000.0, order=2) * np.exp(-t / 0.55) * smooth_attack(np.ones(n), 0.03)
    cr /= max(1e-9, np.max(np.abs(cr)))
    x += 0.25 * cr
    x = softclip(x * 0.7, 1.6)
    x = reverb_oneshot(x, decay=0.5, wet=0.12, seed=218, hi=3200.0, lo=90.0)
    return finish_sfx(x, dur, -1.5, fi=0.0005, fo=0.12)


def sfx_ui_click():
    dur = 0.07
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(119)
    click = thump(n, 1050.0, 620.0, 0.006, 0.012)
    tick = filt(rng.standard_normal(n), lo=1800.0, hi=5500.0, order=2) * np.exp(-t / 0.004)
    tick /= max(1e-9, np.max(np.abs(tick)))
    ts = max(0, int(0.012 * SR))
    conf = np.zeros(n)
    tt = tgrid(n - ts)
    conf[ts:] = np.sin(TWO_PI * 310.0 * tt) * np.exp(-tt / 0.013)
    x = 0.78 * click + 0.88 * tick + 0.24 * conf
    x = softclip(x * 0.9, 1.2)
    return finish_sfx(x, dur, -2.5, fi=0.0003, fo=0.012)


def sfx_ui_hover():
    dur = 0.04
    n = int(dur * SR)
    t = tgrid(n)
    x = np.sin(TWO_PI * 1250.0 * t) * np.exp(-t / 0.010) + 0.3 * np.sin(TWO_PI * 1875.0 * t) * np.exp(-t / 0.006)
    x = smooth_attack(x, 0.002)
    x = filt(x, hi=5000.0, order=2)
    return finish_sfx(x, dur, -3.0, fi=0.0015, fo=0.012)


def sfx_empty():
    dur = 0.08
    n = int(dur * SR)
    t = tgrid(n)
    rng = np.random.default_rng(121)
    x = np.zeros(n)
    for ts, f, d in [(0.0, 175.0, 0.026), (0.030, 128.0, 0.040)]:
        st = int(ts * SR)
        ni = n - st
        ti = tgrid(ni)
        w = pulse_from_t(f, ti, duty=0.45, cutoff=850.0, max_h=12, rolloff=1.1) * np.exp(-ti / d)
        w *= smooth_attack(np.ones(ni), 0.0015) * np.clip(1.0 - (ti - d * 1.8) / 0.01, 0.0, 1.0)
        x[st:] += w
    tick = filt(rng.standard_normal(n), lo=700.0, hi=2800.0, order=2) * np.exp(-t / 0.003)
    tick /= max(1e-9, np.max(np.abs(tick)))
    x = x + 0.25 * tick
    x = filt(x, lo=110.0, hi=2200.0, order=2)
    return finish_sfx(x, dur, -2.5, fi=0.0004, fo=0.012)


def sfx_game_over():
    dur = 1.30
    n = int(dur * SR)
    x = np.zeros(n)
    # descending dark phrase: F4 -> Db4 -> Bb3 -> F3
    notes = [(0.00, 65, 0.28), (0.21, 61, 0.28), (0.42, 58, 0.30), (0.63, 53, 0.62)]
    for ts, m, nd in notes:
        st = int(ts * SR)
        L = min(n - st, int((nd + 0.22) * SR))
        ti = tgrid(L)
        prog = ti / (L / SR)
        f = midi_hz(m)
        w = (0.55 * saw_from_t(f, ti, cutoff=1900.0, max_h=24, rolloff=1.05) +
             0.45 * saw_from_t(f, ti, cutoff=1900.0, max_h=24, rolloff=1.05, phase=0.9, detune=1.006) +
             0.45 * np.sin(TWO_PI * f * ti) +
             0.25 * pulse_from_t(f * 0.5, ti, duty=0.5, cutoff=1100.0, max_h=14))
        # closing filter: crossfade dark saw copy
        dark = 0.55 * saw_from_t(f, ti, cutoff=520.0, max_h=24, rolloff=1.05) + 0.45 * np.sin(TWO_PI * f * ti)
        cl = np.clip(prog * 1.15, 0.0, 1.0)
        w = w * (1.0 - cl) + dark * cl
        env = adsr(L, 0.014, 0.08, 0.70, 0.09)
        x[st:st + L] += 0.52 * w * env
    # low drone F1/F2
    t = tgrid(n)
    drone = (np.sin(TWO_PI * 43.65 * t) + 0.5 * np.sin(TWO_PI * 87.31 * t + 0.4) + 0.25 * np.sin(TWO_PI * 130.8 * t)) * np.exp(-t / 0.75) * smooth_attack(np.ones(n), 0.04)
    x += 0.45 * drone
    # power-down sweep at the very end
    ts0 = 0.92
    st = int(ts0 * SR)
    L = n - st
    ts = tgrid(L)
    f = 30.0 + 190.0 * np.exp(-ts / 0.11)
    ph = TWO_PI * np.cumsum(f) / SR
    sweep = (np.sin(ph) + 0.4 * np.sin(2 * ph)) * np.exp(-ts / 0.16) * smooth_attack(np.ones(L), 0.03)
    x[st:] += 0.35 * sweep
    x = filt(x, lo=30.0, hi=4200.0, order=2)
    x = reverb_oneshot(x, decay=0.85, wet=0.22, seed=222, hi=3200.0, lo=140.0)
    return finish_sfx(softclip(x * 0.75, 1.25), dur, -1.5, fi=0.001, fo=0.12)


def sfx_dash_ready():
    dur = 0.10
    n = int(dur * SR)
    t = tgrid(n)
    x = np.zeros(n)
    for ts, f, d in [(0.0, 880.0, 0.026), (0.042, 1318.5, 0.046)]:
        st = int(ts * SR)
        ni = n - st
        ti = tgrid(ni)
        w = (np.sin(TWO_PI * f * ti) + 0.22 * np.sin(TWO_PI * 2 * f * ti) * np.exp(-ti / (d * 0.5)) +
             0.18 * np.sin(TWO_PI * 3 * f * ti) * np.exp(-ti / (d * 0.35)))
        w *= np.exp(-ti / d) * smooth_attack(np.ones(ni), 0.004)
        x[st:] += w
    x = filt(x, lo=300.0, hi=5200.0, order=2)
    return finish_sfx(x, dur, -3.0, fi=0.002, fo=0.02)


SFX_LIST = [
    ("shoot_pistol.wav", 0.13, sfx_shoot_pistol),
    ("shoot_shotgun.wav", 0.32, sfx_shoot_shotgun),
    ("shoot_smg.wav", 0.08, sfx_shoot_smg),
    ("shoot_rail.wav", 0.45, sfx_shoot_rail),
    ("shoot_cannon.wav", 0.38, sfx_shoot_cannon),
    ("hit.wav", 0.05, sfx_hit),
    ("enemy_die.wav", 0.20, sfx_enemy_die),
    ("explosion.wav", 0.55, sfx_explosion),
    ("player_hurt.wav", 0.28, sfx_player_hurt),
    ("dash.wav", 0.20, sfx_dash),
    ("pickup_weapon.wav", 0.26, sfx_pickup_weapon),
    ("pickup_scrap.wav", 0.07, sfx_pickup_scrap),
    ("pickup_health.wav", 0.30, sfx_pickup_health),
    ("upgrade_pick.wav", 0.42, sfx_upgrade_pick),
    ("wave_start.wav", 0.85, sfx_wave_start),
    ("wave_clear.wav", 0.95, sfx_wave_clear),
    ("boss_roar.wav", 1.20, sfx_boss_roar),
    ("boss_die.wav", 1.60, sfx_boss_die),
    ("ui_click.wav", 0.07, sfx_ui_click),
    ("ui_hover.wav", 0.04, sfx_ui_hover),
    ("empty.wav", 0.08, sfx_empty),
    ("game_over.wav", 1.30, sfx_game_over),
    ("dash_ready.wav", 0.10, sfx_dash_ready),
]


# ---------------------------------------------------------------------------
# Music engine helpers
# ---------------------------------------------------------------------------


def place(buf, start, x, gain=1.0, pan=0.0):
    """Add x into buf at sample `start` with wrap-around (loop-safe).

    buf: (N,) mono or (N,2) stereo. x: (L,) mono or (L,2) stereo.
    Mono x placed into stereo buf is equal-power panned (pan in [-1, 1]).
    """
    N = buf.shape[0]
    L = len(x)
    start = int(round(start)) % N
    if buf.ndim == 2:
        if x.ndim == 1:
            th = (pan + 1.0) * math.pi / 4.0
            xs = np.empty((L, 2), dtype=np.float64)
            xs[:, 0] = x * (math.cos(th) * gain)
            xs[:, 1] = x * (math.sin(th) * gain)
        else:
            xs = x * gain
    else:
        xs = x * gain
    pos = 0
    while pos < L:
        k = min(L - pos, N - start)
        buf[start:start + k] += xs[pos:pos + k]
        pos += k
        start = 0


def duck_curve(N, beat_samples, depth=0.35, tau=0.09, length=0.28):
    """Sidechain-style ducking curve, one dip per beat (float beat spacing)."""
    d = np.zeros(N)
    L = int(length * SR)
    tt = np.arange(L) / SR
    env = np.exp(-tt / tau)
    # smooth end of the dip so overlaps stay click-free
    rel = int(0.04 * SR)
    env[-rel:] *= 0.5 + 0.5 * np.cos(np.linspace(0.0, math.pi, rel))
    nb = int(math.ceil(N / beat_samples))
    for k in range(nb):
        p = int(round(k * beat_samples))
        if p >= N:
            break
        idx = (p + np.arange(L)) % N
        d[idx] += env
    return 1.0 - depth * np.clip(d, 0.0, 1.0)


def duck_offsets(N, offsets_samp, depth=0.30, tau=0.09, length=0.28):
    """Ducking curve from explicit onset sample positions."""
    d = np.zeros(N)
    L = int(length * SR)
    tt = np.arange(L) / SR
    env = np.exp(-tt / tau)
    rel = int(0.04 * SR)
    env[-rel:] *= 0.5 + 0.5 * np.cos(np.linspace(0.0, math.pi, rel))
    for p in offsets_samp:
        p = int(round(p)) % N
        idx = (p + np.arange(L)) % N
        d[idx] += env
    return 1.0 - depth * np.clip(d, 0.0, 1.0)


def pingpong_wet(x, delay_s, fb=0.42, taps=5, hi=3200.0, lo=None, first_side=1):
    """Circular ping-pong delay wet signal (stereo) from mono input x."""
    N = len(x)
    d = int(round(delay_s * SR))
    # Filter the mono source once (circular), then shift/pan the taps.  This is
    # identical to filtering the summed stereo taps because circular delay and
    # LTI filtering commute, but needs a single mono FFT instead of stereo ones.
    cur = filt(np.asarray(x, dtype=np.float64), lo=lo, hi=hi, order=2, circular=True)
    outL = np.zeros(N)
    outR = np.zeros(N)
    tap = cur
    g = 1.0
    for i in range(1, taps + 1):
        tap = np.roll(tap, d)
        if (i + first_side) % 2 == 0:
            outL += tap * (0.85 * g)
            outR += tap * (0.30 * g)
        else:
            outL += tap * (0.30 * g)
            outR += tap * (0.85 * g)
        g *= fb
    return np.stack([outL, outR], axis=1)


def circ_reverb(x, decay=2.0, wet=0.25, seed=1, predelay=0.02, lo=180.0, hi=4500.0):
    """Loop-exact (circular convolution) stereo reverb send from mono/stereo x."""
    N = x.shape[0]
    xm = x.mean(axis=1) if x.ndim == 2 else x
    rng = np.random.default_rng(seed)
    L = int(decay * 1.4 * SR)
    tt = np.arange(L) / SR
    ir = rng.standard_normal((L, 2)) * np.exp(-6.9 * tt / decay)[:, None]
    ir = filt(ir, lo=lo, hi=hi, order=2)
    ir /= np.sqrt(np.sum(ir ** 2, axis=0, keepdims=True))
    p = int(predelay * SR)
    irp = np.zeros((p + L, 2))
    irp[p:] = ir
    buf = np.zeros((N, 2))
    if len(irp) <= N:
        buf[:len(irp)] = irp
    else:
        idx = np.arange(len(irp)) % N
        for c in range(2):
            np.add.at(buf[:, c], idx, irp[:, c])
    X = np.fft.rfft(xm)
    Y = X[:, None] * np.fft.rfft(buf, axis=0)
    wetsig = np.fft.irfft(Y, n=N, axis=0)
    return wetsig * wet


# ---------------------------------------------------------------------------
# Drum / synth voices
# ---------------------------------------------------------------------------


def make_kick(f0=155.0, f1=48.0, tp=0.028, ta=0.115, click=0.35, drive=1.7,
              dur=0.34, h2=0.18, seed=1, lp=None, hp=28.0, click_lo=1800.0,
              click_hi=6000.0, click_tau=0.004, attack=0.0015):
    n = int(dur * SR)
    t = tgrid(n)
    f = f1 + (f0 - f1) * np.exp(-t / tp)
    ph = TWO_PI * np.cumsum(f) / SR
    body = np.sin(ph) * np.exp(-t / ta) + h2 * np.sin(2.0 * ph) * np.exp(-t / (ta * 0.55))
    body *= smooth_attack(np.ones(n), attack)
    rng = np.random.default_rng(seed)
    ck = filt(rng.standard_normal(n), lo=click_lo, hi=click_hi, order=2) * np.exp(-t / click_tau)
    ck /= max(1e-9, float(np.max(np.abs(ck))))
    x = body + click * ck
    x = softclip(x, drive)
    x = filt(x, lo=hp, hi=lp, order=2)
    x = fade(x, 0.0004, 0.03)
    return normalize_peak(x, 0.0)


def make_clap(rng, dur=0.24, lo=750.0, hi=3400.0):
    n = int(dur * SR)
    t = tgrid(n)
    env = np.zeros(n)
    for off, amp in [(0.0, 0.7), (0.011, 0.85), (0.022, 1.0)]:
        k = int(off * SR)
        env[k:] += amp * np.exp(-t[:n - k] / 0.007)
    k0 = int(0.031 * SR)
    env[k0:] += 0.85 * np.exp(-t[:n - k0] / 0.060)
    nz = rng.standard_normal(n)
    c = filt(nz, lo=lo, hi=hi, order=2) * env
    return normalize_peak(c, 0.0)


def make_snare(seed=1, tone=185.0, noise_tau=0.115, tone_tau=0.075, lo=900.0, hi=5200.0,
               clap_mix=0.55, dur=0.28, drive=1.3, noise_mix=0.80):
    rng = np.random.default_rng(seed)
    n = int(dur * SR)
    t = tgrid(n)
    nz = rng.standard_normal(n)
    npart = filt(nz, lo=lo, hi=hi, order=2) * np.exp(-t / noise_tau)
    npart /= max(1e-9, float(np.max(np.abs(npart))))
    f = tone * (1.0 + 0.45 * np.exp(-t / 0.012))
    ph = TWO_PI * np.cumsum(f) / SR
    tpart = (np.sin(ph) + 0.5 * np.sin(2.0 * ph + 0.3)) * np.exp(-t / tone_tau)
    tpart *= smooth_attack(np.ones(n), 0.001)
    tpart /= max(1e-9, float(np.max(np.abs(tpart))))
    x = noise_mix * npart + 0.55 * tpart
    if clap_mix:
        x = x + clap_mix * make_clap(rng, dur=dur)
    x = softclip(x, drive)
    x = fade(x, 0.0004, 0.03)
    return normalize_peak(x, 0.0)


def make_hat(seed=1, tau=0.022, dur=0.12, lo=6500.0, hi=11000.0, attack=0.0008):
    rng = np.random.default_rng(seed)
    n = int(dur * SR)
    t = tgrid(n)
    h = filt(rng.standard_normal(n), lo=lo, hi=hi, order=2)
    h /= max(1e-9, float(np.max(np.abs(h))))
    e = np.exp(-t / tau)
    a = max(1, int(attack * SR))
    e[:a] *= np.linspace(0.0, 1.0, a)
    return normalize_peak(fade(h * e, 0.0003, 0.012), 0.0)


def make_tom(f0=165.0, f1=92.0, ta=0.15, seed=5, dur=0.34, drive=1.4):
    rng = np.random.default_rng(seed)
    n = int(dur * SR)
    t = tgrid(n)
    f = f1 + (f0 - f1) * np.exp(-t / 0.035)
    ph = TWO_PI * np.cumsum(f) / SR
    x = np.sin(ph) * np.exp(-t / ta) + 0.25 * np.sin(2.0 * ph) * np.exp(-t / (ta * 0.5))
    click = filt(rng.standard_normal(n), lo=500.0, hi=3000.0, order=2) * np.exp(-t / 0.008)
    click /= max(1e-9, float(np.max(np.abs(click))))
    x = x * smooth_attack(np.ones(n), 0.001) + 0.22 * click
    x = softclip(x, drive)
    x = filt(x, lo=34.0, hi=3500.0, order=2)
    return normalize_peak(fade(x, 0.0004, 0.03), 0.0)


def make_crash(seed, tau=0.55, dur=1.6, lo=2800.0, hi=9500.0):
    rng = np.random.default_rng(seed)
    n = int(dur * SR)
    t = tgrid(n)
    x = filt(rng.standard_normal(n), lo=lo, hi=hi, order=2)
    x /= max(1e-9, float(np.max(np.abs(x))))
    e = np.exp(-t / tau) * smooth_attack(np.ones(n), 0.002)
    return normalize_peak(fade(x * e, 0.0005, 0.05), 0.0)


def make_riser(dur, seed=7, f_lo=150.0, f_hi=900.0, rate=3.0, hf=0.8):
    n = int(round(dur * SR))
    t = tgrid(n)
    rng = np.random.default_rng(seed)
    prog = t / dur
    nz = rng.standard_normal(n)
    lowb = filt(nz, lo=300.0, hi=1800.0, order=2)
    highb = filt(nz, lo=2000.0, hi=7500.0, order=2)
    lowb /= max(1e-9, float(np.max(np.abs(lowb))))
    highb /= max(1e-9, float(np.max(np.abs(highb))))
    w = prog ** 1.6
    noise = lowb * (1.0 - w) * 0.8 + highb * w * hf * 1.4
    f = f_lo * (f_hi / f_lo) ** (prog ** 1.2)
    ph = TWO_PI * np.cumsum(f) / SR
    tone = (np.sin(ph) + 0.35 * np.sin(2.0 * ph)) * 0.50
    amp = prog ** rate
    x = (noise * 0.9 + tone) * amp
    x = fade(x, 0.03, 0.010)
    return normalize_peak(x, 0.0)


def bass_note(freq, dur, drive=2.2, cut_a=1200.0, cut_b=420.0, env_tau=0.06, sub=0.55,
              attack=0.004, release=0.02, sustain=0.70, post_lp=2800.0, detune=1.005,
              h2_sub=0.0, sub_oct=0.0):
    n = int(round(dur * SR))
    t = tgrid(n)
    a1, b1 = saw2_from_t(freq, t, cut_a, cut_b, max_h=48, rolloff=1.0, phase=0.0, detune=1.0)
    a2, b2 = saw2_from_t(freq, t, cut_a, cut_b, max_h=48, rolloff=1.0, phase=0.6, detune=detune)
    br = a1 + 0.5 * a2
    dk = b1 + 0.5 * b2
    fe = np.exp(-t / env_tau)
    x = dk + (br - dk) * fe
    x = x / 1.25 + sub * np.sin(TWO_PI * freq * t)
    if h2_sub:
        x += h2_sub * np.sin(TWO_PI * 2.0 * freq * t + 0.3)
    if sub_oct and freq * 0.5 > 24.0:
        x += sub_oct * np.sin(TWO_PI * freq * 0.5 * t + 0.2)
    x = softclip(x * 0.9, drive)
    x = filt(x, hi=post_lp, order=2)
    e = adsr(n, attack, 0.05, sustain, release)
    return x * e


def arp_note(freq, dur=0.11, cutoff=2000.0, decay=0.085, attack=0.002, duty=0.30, saw_mix=0.5):
    n = int(round(dur * SR))
    t = tgrid(n)
    w_b = (1.0 - saw_mix) * pulse_from_t(freq, t, duty=duty, cutoff=cutoff, max_h=22, rolloff=1.0) + \
        saw_mix * saw_from_t(freq, t, cutoff=cutoff, max_h=22, rolloff=1.0, phase=0.4, detune=1.003)
    dk_cut = cutoff * 0.42
    w_d = (1.0 - saw_mix) * pulse_from_t(freq, t, duty=duty, cutoff=dk_cut, max_h=22, rolloff=1.0) + \
        saw_mix * saw_from_t(freq, t, cutoff=dk_cut, max_h=22, rolloff=1.0, phase=0.4, detune=1.003)
    fe = np.exp(-t / (decay * 0.8))
    w = w_d + (w_b - w_d) * fe
    e = np.exp(-t / decay) * smooth_attack(np.ones(n), attack) * fade(np.ones(n), 0.0, 0.004)
    return w * e


def pad_chord(freqs, dur, cutoff=1500.0, attack=0.3, release=0.5, detune=0.006,
              rolloff=1.25, lfo_rate=0.25, lfo_depth=0.10, seed=0, sub=0.0,
              sustain=0.85, decay=0.6, spread=1.0):
    """Detuned additive-saw chord, notes spread across the stereo field."""
    n = int(round(dur * SR))
    t = tgrid(n)
    rng = np.random.default_rng(seed)
    outL = np.zeros(n)
    outR = np.zeros(n)
    k = len(freqs)
    # deterministic pan positions: alternate left/right, outer notes wider
    for i, f in enumerate(freqs):
        if spread > 0:
            base = -0.55 if i % 2 == 0 else 0.55
            mag = 0.55 - 0.20 * (i // 2) / max(1, (k + 1) // 2)
            pan = base * (mag / 0.55) * spread
        else:
            pan = 0.0
        th = (pan + 1.0) * math.pi / 4.0
        gl = math.cos(th) * 1.15
        gr = math.sin(th) * 1.15
        phL = rng.uniform(0.0, TWO_PI)
        phR = rng.uniform(0.0, TWO_PI)
        sL = saw_from_t(f, t, cutoff=cutoff, max_h=28, rolloff=rolloff, phase=phL, detune=1.0 + detune)
        sR = saw_from_t(f, t, cutoff=cutoff, max_h=28, rolloff=rolloff, phase=phR, detune=1.0 - detune)
        outL += gl * sL
        outR += gr * sR
        if sub:
            s = np.sin(TWO_PI * f * 0.5 * t)
            outL += 0.5 * sub * s
            outR += 0.5 * sub * s
    c = 0.22
    L = outL + c * outR
    R = outR + c * outL
    env = adsr(n, attack, decay, sustain, release)
    lfo = 1.0 - lfo_depth + lfo_depth * np.sin(TWO_PI * lfo_rate * t + rng.uniform(0.0, TWO_PI))
    g = env * lfo / max(1.0, math.sqrt(k))
    return np.stack([L * g, R * g], axis=1)


def lead_note(freq, dur, cutoff=2600.0, vibrato=0.0055, drive=1.4, sustain=0.78,
              attack=0.008, release=0.05):
    n = int(round(dur * SR))
    t = tgrid(n)
    vib_depth = vibrato * np.clip((t - 0.10) / 0.15, 0.0, 1.0)
    vib = 1.0 + vib_depth * np.sin(TWO_PI * 5.5 * t + 0.5)
    ph = TWO_PI * np.cumsum(freq * vib) / SR
    ff = ph / TWO_PI
    w = 0.55 * saw_from_t(1.0, ff, cutoff=cutoff, max_h=22, rolloff=1.0) + \
        0.45 * pulse_from_t(1.0, ff, duty=0.35, cutoff=cutoff, max_h=22, rolloff=1.0, phase=0.3) + \
        0.25 * saw_from_t(1.006, ff, cutoff=cutoff, max_h=22, rolloff=1.0, phase=1.1)
    w = softclip(w * 0.8, drive)
    w = filt(w, lo=150.0, hi=cutoff * 1.7, order=2)
    env = adsr(n, attack, 0.08, sustain, min(release, n / SR * 0.4))
    return w * env


def bell_note(freq, dur=1.9, ratio=3.01, index=2.2, decay=0.58, hi=5200.0):
    n = int(round(dur * SR))
    t = tgrid(n)
    mod = index * np.exp(-t / (decay * 0.35)) * np.sin(TWO_PI * freq * ratio * t)
    car = np.sin(TWO_PI * freq * t + mod)
    tine = 0.28 * np.sin(TWO_PI * 2.0 * freq * t + 0.5 * mod) * np.exp(-t / (decay * 0.5))
    x = (car + tine) * np.exp(-t / decay)
    x *= smooth_attack(np.ones(n), 0.005)
    x = filt(x, hi=hi, order=2)
    return fade(x, 0.0, 0.08)


def clank_hit(seed, freqs=(310.0, 487.0, 734.0, 1102.0, 1570.0), taus=(0.30, 0.22, 0.16, 0.11, 0.07), dur=1.6):
    rng = np.random.default_rng(seed)
    n = int(dur * SR)
    t = tgrid(n)
    x = np.zeros(n)
    for i, (f, tau) in enumerate(zip(freqs, taus)):
        x += (1.0 / (1.0 + 0.35 * i)) * np.sin(TWO_PI * f * (1.0 + rng.uniform(-0.004, 0.004)) * t + rng.uniform(0, 6)) * np.exp(-t / tau)
    nz = filt(rng.standard_normal(n), lo=900.0, hi=4200.0, order=2) * np.exp(-t / 0.018)
    nz /= max(1e-9, float(np.max(np.abs(nz))))
    x = x / max(1e-9, float(np.max(np.abs(x)))) + 0.35 * smooth_attack(nz, 0.0005)
    x = filt(x, lo=180.0, hi=5000.0, order=2)
    return normalize_peak(fade(x, 0.001, 0.15), 0.0)


def add_wrap_mono(buf, start, x, gain=1.0):
    place(buf, start, x, gain=gain)


def bus_rms(x):
    return lin2db(float(np.sqrt(np.mean(np.asarray(x, dtype=np.float64) ** 2))))


def soft_limiter(x, k):
    """Gentle memoryless soft-knee bus limiter/glue.

    Normalizes by peak first, then maps P -> P*sqrt(1+k^2)/sqrt(1+(kP)^2):
    peaks are preserved at P=1 while lower-level material is lifted, reducing
    crest factor by roughly 20*log10(sqrt(1+k^2)) dB with no hard clipping.
    """
    m = float(np.max(np.abs(x)))
    if m < 1e-12 or k <= 0.0:
        return x
    p = x / m
    y = p * math.sqrt(1.0 + k * k) / np.sqrt(1.0 + (k * p) ** 2)
    return y * m


def finalize_music(mix, peak_db=-3.0, hp=26.0, lp=None, glue=0.0):
    x = filt(mix, lo=hp, hi=lp, order=2, circular=True)
    x = x - x.mean(axis=0, keepdims=True)
    if glue > 0.0:
        x = soft_limiter(x, glue)
    x = normalize_peak(x, peak_db)
    return x


# ---------------------------------------------------------------------------
# MUSIC: menu (92 BPM, 9 bars, F minor) - moody dark industrial synthwave
# ---------------------------------------------------------------------------


def gen_music_menu():
    bpm = 92.0
    beat = 60.0 / bpm
    bars = 9
    bar = 4.0 * beat
    N = int(round(bars * bar * SR))
    step = beat / 4.0
    e8 = beat / 2.0
    sp = lambda b, s: (b * 16 + s) * step * SR
    rng = np.random.default_rng(3001)

    chords = {
        "Fm": dict(pad=[41, 53, 56, 60, 63], root=41, arp=[65, 68, 72, 75]),
        "Db": dict(pad=[37, 49, 53, 56, 60], root=49, arp=[61, 65, 68, 73]),
        "Bbm": dict(pad=[46, 49, 53, 58, 61], root=46, arp=[58, 61, 65, 70]),
        "Ab": dict(pad=[44, 51, 56, 60, 63], root=44, arp=[63, 68, 72, 75]),
        "Eb": dict(pad=[39, 51, 55, 58, 63], root=51, arp=[63, 67, 70, 75]),
    }
    prog = ["Fm", "Fm", "Db", "Db", "Bbm", "Bbm", "Ab", "Eb", "Fm"]

    # ---- pads (dark, slow, wide) ----
    pad = np.zeros((N, 2))
    for b in range(bars):
        ch = chords[prog[b]]
        cutoff = 1000.0 if b < 4 else (1120.0 if b < 8 else 1050.0)
        seg = pad_chord(ch["pad"], bar + 0.9, cutoff=cutoff, attack=0.80 if b != 8 else 0.55,
                        release=1.10, detune=0.0075, rolloff=1.30, lfo_rate=0.18, lfo_depth=0.10,
                        seed=700 + b, sub=0.0, sustain=0.88, decay=0.8, spread=1.0)
        place(pad, sp(b, 0), seg, gain=0.335)

    # ---- brooding bass pulse ----
    bass = np.zeros(N)
    pat8 = [0, None, 0, 0, None, 0, 0, 12]
    vel8 = [1.0, 0.0, 0.72, 0.82, 0.0, 0.72, 0.78, 0.86]
    for b in range(bars):
        root = chords[prog[b]]["root"]
        for s in range(8):
            off = pat8[s]
            if off is None:
                continue
            dur = e8 * (0.95 if s != 7 else 0.80)
            note = bass_note(midi_hz(root + off), dur, drive=1.55, cut_a=560.0, cut_b=230.0,
                             env_tau=0.09, sub=0.65, attack=0.006, release=0.05, sustain=0.55,
                             post_lp=1550.0, detune=1.004, h2_sub=0.10, sub_oct=0.28)
            place(bass, sp(b, s * 2), note, gain=vel8[s])
    bass *= 0.44

    # ---- soft heartbeat drums ----
    kick = make_kick(f0=105.0, f1=44.0, tp=0.04, ta=0.17, click=0.0, drive=1.15, dur=0.52,
                     h2=0.12, seed=61, hp=26.0, lp=420.0, attack=0.004)
    soft_snare = make_snare(seed=62, tone=165.0, noise_tau=0.070, tone_tau=0.045, lo=650.0,
                            hi=2800.0, clap_mix=0.15, dur=0.26, drive=1.05, noise_mix=0.55)
    ticks = [make_hat(seed=70 + i, tau=0.030 + i * 0.004, dur=0.16, lo=4600.0, hi=10000.0) for i in range(4)]
    drums = np.zeros((N, 2))
    drev = np.zeros(N)
    kick_pos = []
    for b in range(bars):
        for q, g in enumerate([1.0, 0.62, 0.84, 0.62]):
            pos = sp(b, q * 4)
            place(drums, pos, kick, gain=0.54 * g)
            kick_pos.append(pos)
        if b >= 2:
            for q in (1, 3):
                pos = sp(b, q * 4)
                place(drums, pos, soft_snare, gain=0.31, pan=0.05)
                add_wrap_mono(drev, pos, soft_snare, gain=0.31 * 0.9)
            for j, s16 in enumerate((2, 6, 10, 14)):
                place(drums, sp(b, s16), ticks[(b * 4 + j) % len(ticks)], gain=0.19,
                      pan=(-0.38 if j % 2 == 0 else 0.36))

    # ---- sparse bell motif ----
    bell_motif = [
        (0, 0, 72), (0, 3, 68),
        (1, 4, 75), (1, 6, 72),
        (2, 0, 73), (2, 2, 72), (2, 5, 68),
        (3, 2, 65), (3, 4, 68), (3, 6, 72),
        (4, 0, 70), (4, 3, 73), (4, 4, 70),
        (5, 5, 68), (5, 6, 65),
        (6, 0, 72), (6, 2, 75), (6, 5, 72),
        (7, 0, 70), (7, 2, 67), (7, 5, 70),
        (8, 0, 65), (8, 3, 68), (8, 5, 72),
    ]
    bell = np.zeros((N, 2))
    bell_mono = np.zeros(N)
    for i, (b, s8, m) in enumerate(bell_motif):
        note = bell_note(midi_hz(m), dur=1.55, ratio=3.01, index=2.3, decay=0.44, hi=6000.0)
        pos = (b * 8 + s8) * e8 * SR
        pan = 0.42 if i % 2 == 0 else -0.42
        g = 0.35 * (1.0 if i % 3 != 2 else 0.82)
        place(bell, pos, note, gain=g, pan=pan)
        add_wrap_mono(bell_mono, pos, note, gain=g)

    # ---- soft dark arp (enters bar 2, builds slightly) ----
    arp_motif = [0, 1, 2, 3, 2, 1, 2, 3]
    arp = np.zeros((N, 2))
    arp_mono = np.zeros(N)
    for b in range(2, bars):
        ch = chords[prog[b]]
        tones = ch["arp"] + [ch["arp"][0] + 12]
        for i, idx in enumerate(arp_motif):
            if b == 8 and i >= 5:
                continue
            note = arp_note(midi_hz(tones[idx]), dur=step * 1.9, cutoff=900.0 + (b - 2) * 50.0,
                            decay=0.17, duty=0.35, saw_mix=0.4)
            pos = sp(b, i * 2)
            g = 0.40 * (1.0 if i % 4 == 0 else 0.8)
            pan = -0.46 if i % 2 == 0 else 0.46
            place(arp, pos, note, gain=g, pan=pan)
            add_wrap_mono(arp_mono, pos, note, gain=g)

    # ---- foundry atmosphere ----
    fx = np.zeros((N, 2))
    tN = np.arange(N, dtype=np.float64) / SR
    rum = filt(rng.standard_normal(N), lo=28.0, hi=130.0, order=2, circular=True)
    rum *= 0.70 + 0.30 * np.sin(TWO_PI * 0.17 * tN + 0.4)
    rum /= max(1e-9, float(np.sqrt(np.mean(rum ** 2))))
    place(fx, 0, rum, gain=0.058, pan=0.0)
    hum = (np.sin(TWO_PI * 55.0 * tN) + 0.5 * np.sin(TWO_PI * 82.5 * tN + 0.7) +
           0.3 * np.sin(TWO_PI * 110.2 * tN)) * (0.55 + 0.45 * np.sin(TWO_PI * 0.33 * tN))
    place(fx, 0, hum, gain=0.018, pan=0.0)
    airL = filt(rng.standard_normal(N), lo=320.0, hi=1200.0, order=2, circular=True)
    airR = filt(rng.standard_normal(N), lo=320.0, hi=1200.0, order=2, circular=True)
    for a in (airL, airR):
        a /= max(1e-9, float(np.sqrt(np.mean(a ** 2))))
    lfo_air = 0.55 + 0.45 * np.sin(TWO_PI * 0.11 * tN + 1.3)
    air = np.stack([airL * lfo_air, airR * lfo_air], axis=1)
    place(fx, 0, air, gain=0.034, pan=0.0)
    # distant steam / pressure releases building towards the downbeat
    for k, (end_pos, length, g, pan) in enumerate([(sp(4, 0), 2.4, 0.080, 0.40), (sp(8, 0), 3.0, 0.095, -0.36),
                                                   (sp(0, 0), 0.0, 0.0, 0.0)]):
        if length <= 0:
            continue
        nlen = int(length * SR)
        th = tgrid(nlen)
        prog = th / length
        hs = filt(rng.standard_normal(nlen), lo=2800.0, hi=7500.0, order=2)
        hs /= max(1e-9, float(np.max(np.abs(hs))))
        env = (prog ** 2.2) * (0.75 + 0.25 * np.sin(TWO_PI * 3.3 * th + k))
        hs *= env * fade(np.ones(nlen), 0.05, 0.06)
        place(fx, end_pos - nlen, hs, gain=g, pan=pan)

    rev_in = np.zeros(N)
    clanks = [(1, 10, 0.125, 0.35, 801), (2, 14, 0.090, -0.42, 808), (3, 7, 0.110, -0.40, 802),
              (4, 14, 0.100, 0.38, 803), (5, 11, 0.120, -0.30, 804), (6, 6, 0.105, 0.44, 805),
              (7, 13, 0.115, -0.38, 806), (8, 9, 0.125, 0.28, 807)]
    for b, s16, g, pan, seed in clanks:
        c = clank_hit(seed, dur=1.9)
        pos = sp(b, s16)
        place(fx, pos, c, gain=g, pan=pan)
        add_wrap_mono(rev_in, pos, c, gain=g * 2.2)

    # ---- riser into the loop point (last bar) ----
    ris = make_riser(bar, seed=91, f_lo=110.0, f_hi=520.0, rate=2.8, hf=0.55)
    place(fx, sp(8, 0), ris, gain=0.14, pan=0.0)

    # ---- sidechain ----
    duck1 = duck_offsets(N, kick_pos, depth=1.0, tau=0.15, length=0.52)
    pad *= (1.0 - 0.26 * (1.0 - duck1))[:, None]
    bass *= (1.0 - 0.18 * (1.0 - duck1))

    # ---- delays ----
    bell_dly = pingpong_wet(bell_mono, e8 * 1.5, fb=0.46, taps=5, hi=2800.0, first_side=1) * 0.70
    arp_dly = pingpong_wet(arp_mono, e8 * 1.5, fb=0.42, taps=4, hi=2400.0, first_side=0) * 0.52

    # ---- reverb sends ----
    rev_in += pad.mean(axis=1) * 0.20
    rev_in += bell_mono * 0.52
    rev_in += arp_mono * 0.36
    rev_in += drev * 0.85
    wet = circ_reverb(rev_in, decay=3.2, wet=0.46, seed=301, predelay=0.028, lo=180.0, hi=3600.0)

    bass_st = np.stack([bass, bass], axis=1) * 0.72
    mix = drums * 1.00 + bass_st + pad * 1.0 + bell + bell_dly + arp + arp_dly + fx + wet

    print("    [menu bus rms dB] drums %.1f bass %.1f pad %.1f bell %.1f arp %.1f fx %.1f wet %.1f pre-mix %.1f" % (
        bus_rms(drums), bus_rms(bass_st), bus_rms(pad), bus_rms(bell), bus_rms(arp), bus_rms(fx),
        bus_rms(wet), bus_rms(mix)))
    out = finalize_music(mix, peak_db=-3.0, hp=26.0, glue=0.24)
    return dict(audio=out, bpm=bpm, bars=bars, duration=N / SR)


# ---------------------------------------------------------------------------
# MUSIC: battle (120 BPM, 19 bars, F minor) - driving synthwave / industrial
# ---------------------------------------------------------------------------


def gen_music_battle():
    bpm = 120.0
    beat = 60.0 / bpm
    bars = 19
    bar = 4.0 * beat
    N = int(round(bars * bar * SR))
    step = beat / 4.0
    sp = lambda b, s: (b * 16 + s) * step * SR

    chords = {
        "Fm": dict(pad=[53, 56, 60, 63], root=41, arp=[65, 68, 72, 75, 77]),
        "Db": dict(pad=[49, 53, 56, 60], root=49, arp=[61, 65, 68, 73, 77]),
        "Ab": dict(pad=[51, 56, 60, 63], root=44, arp=[63, 68, 72, 75, 80]),
        "Eb": dict(pad=[51, 55, 58, 63], root=51, arp=[63, 67, 70, 75, 79]),
    }
    prog = (["Fm", "Fm"] +
            ["Fm", "Db", "Ab", "Eb", "Fm", "Db", "Ab", "Eb"] +
            ["Db", "Db", "Eb", "Eb", "Fm", "Fm", "Ab", "Eb"] +
            ["Fm"])
    assert len(prog) == bars

    # ---------------- drums ----------------
    kick = make_kick(f0=155.0, f1=48.0, tp=0.030, ta=0.112, click=0.30, drive=1.7, dur=0.34, h2=0.16, seed=1)
    kick_soft = make_kick(f0=140.0, f1=50.0, tp=0.030, ta=0.10, click=0.16, drive=1.4, dur=0.30, h2=0.12, seed=2)
    snare = make_snare(seed=3, tone=188.0, noise_tau=0.115, tone_tau=0.07, clap_mix=0.60, dur=0.28, drive=1.35)
    hats = [make_hat(seed=10 + i, tau=tau, dur=0.11, lo=6200.0, hi=10600.0)
            for i, tau in enumerate([0.020, 0.026, 0.018, 0.024, 0.022, 0.028])]
    ohat = make_hat(seed=31, tau=0.085, dur=0.24, lo=6000.0, hi=10400.0)
    toms = [make_tom(f0=180.0, f1=105.0, ta=0.14, seed=41),
            make_tom(f0=140.0, f1=82.0, ta=0.16, seed=42),
            make_tom(f0=108.0, f1=62.0, ta=0.19, seed=43)]
    crash = make_crash(seed=51, tau=0.55, dur=1.7)
    drums = np.zeros((N, 2))
    drev = np.zeros(N)
    kick_pos = []

    def add_snare(pos, gain=0.70, pan=0.0, rev=0.55, buf=None):
        s = snare if buf is None else buf
        place(drums, pos, s, gain=gain, pan=pan)
        add_wrap_mono(drev, pos, s, gain=gain * rev)

    def add_tom(pos, which, gain=0.6, pan=0.0, rev=0.35):
        t = toms[which]
        place(drums, pos, t, gain=gain, pan=pan)
        add_wrap_mono(drev, pos, t, gain=gain * rev)

    # kicks
    for b in range(18):
        for q, g in enumerate([1.0, 0.92, 0.96, 0.92]):
            pos = sp(b, q * 4)
            place(drums, pos, kick, gain=0.88 * g)
            kick_pos.append(pos)
    for q in (0, 2):
        pos = sp(18, q * 4)
        place(drums, pos, kick, gain=0.84)
        kick_pos.append(pos)

    # snares / claps (beats 2 & 4) from bar 2
    for b in range(2, 18):
        if b == 17:
            continue
        for q in (1, 3):
            add_snare(sp(b, q * 4), gain=0.70, pan=0.03)
    # intro fill (bar 1 last beat)
    for s, g in zip((13, 14, 15), (0.22, 0.30, 0.40)):
        add_snare(sp(1, s), gain=g)
    # bar 9 small fill
    for s, g in zip((13, 14, 15), (0.30, 0.42, 0.55)):
        add_snare(sp(9, s), gain=g)
    add_tom(sp(9, 15), 2, gain=0.45, pan=0.15)
    # bar 17 tom fill
    fill17 = [(8, 's', 0.24), (9, 's', 0.26), (10, 0, 0.50), (11, 0, 0.56),
              (12, 1, 0.62), (13, 1, 0.66), (14, 2, 0.72), (15, 2, 0.78)]
    for s, kind, g in fill17:
        if kind == 's':
            add_snare(sp(17, s), gain=g, pan=-0.05)
        else:
            pan = [-0.30, 0.0, 0.30][kind]
            add_tom(sp(17, s), kind, gain=g, pan=pan)
    # bar 18 turnaround: snare roll build
    for i, s in enumerate(range(8, 16)):
        g = 0.18 + 0.52 * (i / 7.0) ** 1.4
        add_snare(sp(18, s), gain=g, pan=0.0, rev=0.7)

    # hats
    for b in range(18):
        if b < 2:
            for j, s in enumerate(range(0, 16, 2)):
                place(drums, sp(b, s), hats[(b * 8 + j) % 6], gain=0.18 + (0.03 if s % 4 == 2 else 0.0),
                      pan=-0.34 if j % 2 == 0 else 0.26)
            if b == 1:
                for s in (2, 6, 10, 14):
                    place(drums, sp(b, s), ohat, gain=0.20, pan=0.36)
            continue
        inB = b >= 10
        for j, s in enumerate(range(0, 16, 2)):
            g = 0.24 if s % 4 == 0 else 0.34
            place(drums, sp(b, s), hats[(b * 8 + j) % 6], gain=g, pan=-0.34)
        for j, s in enumerate((2, 6, 10, 14)):
            place(drums, sp(b, s), ohat, gain=0.42 if inB else 0.36, pan=0.36)
        if inB:
            for j, s in enumerate(range(1, 16, 2)):
                place(drums, sp(b, s), hats[(b * 3 + j) % 6], gain=0.13,
                      pan=0.30 if j % 2 == 0 else -0.10)
    # bar 18 hats
    for j, s in enumerate(range(0, 8, 2)):
        place(drums, sp(18, s), hats[j % 6], gain=0.25, pan=-0.34)
    for j, s in enumerate(range(8, 16)):
        place(drums, sp(18, s), hats[(j + 2) % 6], gain=0.18, pan=-0.30 if j % 2 == 0 else 0.30)

    # crashes
    for b, g in [(2, 0.40), (10, 0.44), (18, 0.24)]:
        place(drums, sp(b, 0), crash, gain=g, pan=0.30)
        add_wrap_mono(drev, sp(b, 0), crash, gain=g * 0.45)

    # ---------------- bass ----------------
    bass = np.zeros((N, 2))
    pat = [0, 0, 12, 0, 0, 0, 12, 0, 0, 0, 12, 0, 0, 7, 12, 7]
    vel_acc = [1.0, 0.72, 0.88, 0.72, 0.96, 0.72, 0.88, 0.72, 0.98, 0.72, 0.88, 0.72, 0.94, 0.80, 0.92, 0.80]
    for b in range(bars):
        root = chords[prog[b]]["root"]
        for s in range(16):
            if b < 2 and (s % 2 == 1):
                continue
            off = pat[s]
            f = midi_hz(root + off)
            dur = step * (0.94 if b != 18 else 0.9)
            if b < 2:
                cut_a, cut_b, drive = 760.0, 300.0, 1.8
            elif b == 18:
                cut_a, cut_b, drive = 950.0 + 320.0 * (s / 16.0), 380.0, 2.2
            elif b >= 10:
                cut_a, cut_b, drive = 1350.0, 460.0, 2.4
            else:
                cut_a, cut_b, drive = 1150.0, 420.0, 2.2
            note = bass_note(f, dur, drive=drive, cut_a=cut_a, cut_b=cut_b, env_tau=0.055, sub=0.55,
                             attack=0.004, release=0.018, sustain=0.72, post_lp=2800.0, sub_oct=0.22)
            place(bass, sp(b, s), note, gain=vel_acc[s] * 0.44, pan=0.0)

    # ---------------- pads ----------------
    pad = np.zeros((N, 2))
    for b in range(bars):
        ch = chords[prog[b]]
        cutoff = 1400.0 if b < 2 else (1750.0 if b < 10 else 2050.0)
        if b == 18:
            cutoff = 1550.0
        seg = pad_chord(ch["pad"], bar + 0.28, cutoff=cutoff, attack=0.24 if b not in (0, 18) else 0.36,
                        release=0.48, detune=0.006, rolloff=1.26, lfo_rate=0.35, lfo_depth=0.08,
                        seed=500 + b, sub=0.0, sustain=0.85, decay=0.6)
        place(pad, sp(b, 0), seg, gain=0.34)

    # ---------------- arp ----------------
    A_ARP = [0, 1, 2, 3, 2, 1, 2, 3, 0, 1, 2, 3, 2, 3, 2, 1]
    B_ARP = [4, 3, 2, 3, 4, 3, 2, 1, 4, 3, 2, 3, 2, 3, 2, 1]
    arp = np.zeros((N, 2))
    arp_mono = np.zeros(N)
    for b in range(2, bars):
        ch = chords[prog[b]]
        tones = ch["arp"]
        pattern = A_ARP if b < 10 else B_ARP
        if b == 18:
            pattern = [0, 1, 2, 3, 4, 3, 2, 1, None, None, None, None, None, None, None, None]
        for s in range(16):
            idx = pattern[s]
            if idx is None:
                continue
            if b < 10:
                cutoff, decay = 1800.0 + (b - 2) * 65.0, 0.085
            elif b < 18:
                cutoff, decay = 2700.0, 0.075
            else:
                cutoff, decay = 2000.0, 0.10
            note = arp_note(midi_hz(tones[idx]), dur=step * 0.92, cutoff=cutoff, decay=decay)
            acc = 1.0 if s % 4 == 0 else 0.74
            pan = -0.46 if (s % 2 == 0) else 0.46
            pos = sp(b, s)
            g = 0.62 * acc
            place(arp, pos, note, gain=g, pan=pan)
            add_wrap_mono(arp_mono, pos, note, gain=g * 0.707)

    # ---------------- lead (B section) ----------------
    lead_mel = [
        (10, 0, 4, 68), (10, 4, 2, 72), (10, 6, 2, 73), (10, 8, 4, 75), (10, 12, 2, 73), (10, 14, 2, 72),
        (11, 0, 6, 70), (11, 6, 2, 72), (11, 8, 4, 75), (11, 12, 4, 72),
        (12, 0, 4, 72), (12, 4, 2, 75), (12, 6, 2, 77), (12, 8, 6, 75), (12, 14, 2, 72),
        (13, 0, 4, 73), (13, 4, 4, 72), (13, 8, 2, 68), (13, 10, 2, 72), (13, 12, 4, 68),
        (14, 0, 4, 68), (14, 4, 2, 72), (14, 6, 2, 73), (14, 8, 4, 75), (14, 12, 2, 77), (14, 14, 2, 75),
        (15, 0, 4, 75), (15, 4, 2, 72), (15, 6, 2, 70), (15, 8, 4, 67), (15, 12, 2, 70), (15, 14, 2, 72),
        (16, 0, 6, 72), (16, 6, 2, 75), (16, 8, 4, 72), (16, 12, 2, 70), (16, 14, 2, 72),
        (17, 0, 4, 70), (17, 4, 4, 72), (17, 8, 4, 75), (17, 12, 4, 70),
    ]
    lead = np.zeros((N, 2))
    lead_mono = np.zeros(N)
    for b, s, ln, m in lead_mel:
        dur = ln * step * 0.92
        note = lead_note(midi_hz(m), dur, cutoff=2900.0, vibrato=0.005, drive=1.3)
        pos = sp(b, s)
        g = 0.62
        place(lead, pos, note, gain=g, pan=0.08)
        add_wrap_mono(lead_mono, pos, note, gain=g * 0.707)

    # ---------------- fx (risers) ----------------
    fx = np.zeros((N, 2))
    ris_big = make_riser(bar, seed=92, f_lo=160.0, f_hi=950.0, rate=3.2, hf=0.8)
    place(fx, sp(18, 0), ris_big, gain=0.40, pan=0.0)
    ris_small = make_riser(beat * 2, seed=93, f_lo=180.0, f_hi=900.0, rate=2.8, hf=0.8)
    place(fx, sp(9, 8), ris_small, gain=0.20, pan=0.0)
    ris_b = make_riser(beat, seed=94, f_lo=200.0, f_hi=900.0, rate=2.6, hf=0.7)
    place(fx, sp(1, 12), ris_b, gain=0.12, pan=0.0)

    # ---------------- sidechain ----------------
    beat_samp = beat * SR
    duck_pad = duck_curve(N, beat_samp, depth=0.42, tau=0.085, length=0.26)
    duck_bass = duck_curve(N, beat_samp, depth=0.26, tau=0.085, length=0.24)
    duck_arp = duck_curve(N, beat_samp, depth=0.16, tau=0.08, length=0.22)
    pad *= duck_pad[:, None]
    bass *= duck_bass[:, None]
    arp *= duck_arp[:, None]
    arp_mono *= duck_arp

    # ---------------- delays ----------------
    e8 = beat / 2.0
    arp_dly = pingpong_wet(arp_mono, e8 * 1.5, fb=0.40, taps=4, hi=3000.0, first_side=1) * 0.46
    lead_dly = pingpong_wet(lead_mono, e8 * 1.5, fb=0.42, taps=5, hi=3000.0, first_side=0) * 0.36

    # ---------------- reverb ----------------
    rev_in = np.zeros(N)
    rev_in += pad.mean(axis=1) * 0.15
    rev_in += arp_mono * 0.42
    rev_in += lead_mono * 0.60
    rev_in += drev * 0.90
    wet = circ_reverb(rev_in, decay=2.0, wet=0.44, seed=201, predelay=0.018, lo=210.0, hi=4600.0)

    mix = drums * 1.00 + bass + pad + arp + arp_dly + lead + lead_dly + fx + wet
    print("    [battle bus rms dB] drums %.1f bass %.1f pad %.1f arp %.1f lead %.1f fx %.1f wet %.1f premix %.1f" % (
        bus_rms(drums), bus_rms(bass), bus_rms(pad), bus_rms(arp + arp_dly), bus_rms(lead + lead_dly),
        bus_rms(fx), bus_rms(wet), bus_rms(mix)))
    out = finalize_music(mix, peak_db=-3.0, hp=28.0, glue=0.68)
    return dict(audio=out, bpm=bpm, bars=bars, duration=N / SR)


# ---------------------------------------------------------------------------
# MUSIC: boss (136 BPM, 18 bars, F minor / harmonic minor) - heavier, urgent
# ---------------------------------------------------------------------------


def gen_music_boss():
    bpm = 136.0
    beat = 60.0 / bpm
    bars = 18
    bar = 4.0 * beat
    N = int(round(bars * bar * SR))
    step = beat / 4.0
    e8 = beat / 2.0
    sp = lambda b, s: (b * 16 + s) * step * SR

    chords = {
        "Fm": dict(pad=[53, 56, 60, 63], root=41, arp=[65, 68, 72, 75, 77]),
        "Db": dict(pad=[49, 53, 56, 60], root=49, arp=[61, 65, 68, 73, 77]),
        "Bbm": dict(pad=[49, 53, 58, 61], root=46, arp=[58, 61, 65, 70, 73]),
        "C": dict(pad=[48, 52, 55, 60], root=48, arp=[60, 64, 67, 72, 76]),
        "Ab": dict(pad=[51, 56, 60, 63], root=44, arp=[63, 68, 72, 75, 80]),
        "Eb": dict(pad=[51, 55, 58, 63], root=51, arp=[63, 67, 70, 75, 79]),
    }
    prog = (["Fm", "Fm"] +
            ["Fm", "Db", "Fm", "Db", "Bbm", "Ab", "Db", "C"] +
            ["Bbm", "Bbm", "C", "C", "Fm", "Fm", "Db", "C"])
    assert len(prog) == bars

    # ---------------- drums ----------------
    kick = make_kick(f0=172.0, f1=44.0, tp=0.030, ta=0.125, click=0.42, drive=2.1, dur=0.36, h2=0.20, seed=101)
    snare = make_snare(seed=103, tone=176.0, noise_tau=0.125, tone_tau=0.08, clap_mix=0.65, dur=0.29, lo=850.0,
                       hi=5200.0, drive=1.55)
    hats = [make_hat(seed=110 + i, tau=tau, dur=0.10, lo=6400.0, hi=10600.0)
            for i, tau in enumerate([0.018, 0.023, 0.016, 0.021, 0.020, 0.025])]
    ride = make_hat(seed=131, tau=0.070, dur=0.20, lo=5600.0, hi=9600.0)
    toms = [make_tom(f0=190.0, f1=110.0, ta=0.13, seed=141, drive=1.6),
            make_tom(f0=148.0, f1=86.0, ta=0.15, seed=142, drive=1.6),
            make_tom(f0=114.0, f1=64.0, ta=0.18, seed=143, drive=1.6),
            make_tom(f0=88.0, f1=50.0, ta=0.22, seed=144, drive=1.7)]
    crash = make_crash(seed=151, tau=0.50, dur=1.6, lo=2800.0, hi=9200.0)
    drums = np.zeros((N, 2))
    drev = np.zeros(N)
    kick_pos = []

    def add_snare(pos, gain=0.70, pan=0.0, rev=0.55):
        place(drums, pos, snare, gain=gain, pan=pan)
        add_wrap_mono(drev, pos, snare, gain=gain * rev)

    def add_tom(pos, which, gain=0.6, pan=0.0, rev=0.35):
        t = toms[which]
        place(drums, pos, t, gain=gain, pan=pan)
        add_wrap_mono(drev, pos, t, gain=gain * rev)

    # kicks: 4-on-floor throughout, extra pickup kick in B
    for b in range(bars):
        for q, g in enumerate([1.0, 0.93, 0.97, 0.93]):
            pos = sp(b, q * 4)
            place(drums, pos, kick, gain=0.85 * g)
            kick_pos.append(pos)
        if 10 <= b <= 17 and b % 2 == 1:
            pos = sp(b, 14)
            place(drums, pos, kick, gain=0.58)
            kick_pos.append(pos)

    # snares on 2 & 4 from bar 2
    for b in range(2, bars):
        if b == 17:
            continue
        for q in (1, 3):
            add_snare(sp(b, q * 4), gain=0.70, pan=0.03)
        # ghost snares in B
        if b >= 10:
            add_snare(sp(b, 7), gain=0.17, pan=-0.08, rev=0.4)
            add_snare(sp(b, 15), gain=0.20, pan=0.08, rev=0.4)
    # intro fill bar 1
    for i, s in enumerate(range(12, 16)):
        add_snare(sp(1, s), gain=0.20 + 0.10 * i)
    # bar 5 & 13 tom fills (last beat)
    for bf in (5, 13):
        for s, w, g in zip((12, 13, 14, 15), (0, 1, 2, 3), (0.50, 0.55, 0.62, 0.68)):
            add_tom(sp(bf, s), w, gain=g, pan=[-0.3, -0.12, 0.12, 0.3][w])
    # bar 9 fill: snare roll + toms
    for i, s in enumerate(range(12, 16)):
        add_snare(sp(9, s), gain=0.32 + 0.10 * i, pan=0.0, rev=0.6)
    for s, w, g in zip((14, 15), (2, 3), (0.5, 0.6)):
        add_tom(sp(9, s), w, gain=g, pan=[0.2, 0.3][w - 2])
    # bar 17 big fill: 8 steps alternating snare + toms
    fill17 = [(8, 's', 0.28), (9, 0, 0.50), (10, 's', 0.34), (11, 1, 0.58),
              (12, 's', 0.42), (13, 2, 0.66), (14, 's', 0.52), (15, 3, 0.74)]
    for s, kind, g in fill17:
        if kind == 's':
            add_snare(sp(17, s), gain=g, pan=0.0, rev=0.65)
        else:
            add_tom(sp(17, s), kind, gain=g, pan=[-0.3, -0.12, 0.12, 0.3][kind])

    # hats: 16ths
    for b in range(bars):
        for j, s in enumerate(range(16)):
            if s % 4 == 0:
                g = 0.25
            elif s % 4 == 2:
                g = 0.31
            else:
                g = 0.12 if b >= 2 else 0.0
            if g <= 0:
                continue
            place(drums, sp(b, s), hats[(b * 5 + j) % 6], gain=g * 1.12,
                  pan=-0.34 if s % 2 == 0 else 0.22)
        if 2 <= b < 10:
            for s in (2, 6, 10, 14):
                place(drums, sp(b, s), ride, gain=0.30, pan=0.38)
        elif b >= 10:
            for s in (2, 6, 10, 14):
                place(drums, sp(b, s), ride, gain=0.38, pan=0.38)
        elif b < 2:
            for s in (2, 6, 10, 14):
                place(drums, sp(b, s), ride, gain=0.22, pan=0.38)

    # crashes
    for b, g in [(2, 0.40), (10, 0.44), (14, 0.32)]:
        place(drums, sp(b, 0), crash, gain=g, pan=0.30)
        add_wrap_mono(drev, sp(b, 0), crash, gain=g * 0.45)

    # ---------------- distorted bass (gallop) ----------------
    bass = np.zeros((N, 2))
    gallop = [0, None, 0, 12, 0, None, 0, 12, 0, None, 0, 12, 0, None, 12, 7]
    gvel = [1.0, 0.0, 0.80, 0.90, 0.98, 0.0, 0.80, 0.90, 0.98, 0.0, 0.80, 0.90, 0.96, 0.0, 0.90, 0.82]
    for b in range(bars):
        root = chords[prog[b]]["root"]
        for s in range(16):
            off = gallop[s]
            if off is None:
                continue
            inB = b >= 10
            cut_a = 1500.0 if inB else 1200.0
            drive = 3.4 if inB else 3.0
            if b < 2:
                cut_a, drive = 900.0 + 150.0 * (s / 16.0), 2.6
            dur = step * 0.86
            note = bass_note(midi_hz(root + off), dur, drive=drive, cut_a=cut_a, cut_b=390.0, env_tau=0.042,
                             sub=0.60, attack=0.004, release=0.015, sustain=0.76, post_lp=3000.0, h2_sub=0.12,
                             sub_oct=0.22)
            place(bass, sp(b, s), note, gain=gvel[s] * 0.52, pan=0.0)

    # ---------------- pads ----------------
    pad = np.zeros((N, 2))
    for b in range(bars):
        ch = chords[prog[b]]
        cutoff = 1350.0 if b < 2 else (1600.0 if b < 10 else 1850.0)
        seg = pad_chord(ch["pad"], bar + 0.22, cutoff=cutoff, attack=0.16 if b >= 2 else 0.30, release=0.40,
                        detune=0.0065, rolloff=1.22, lfo_rate=0.5, lfo_depth=0.07, seed=600 + b,
                        sub=0.0, sustain=0.86, decay=0.5)
        place(pad, sp(b, 0), seg, gain=0.33)

    # ---------------- urgent 16th arp ----------------
    A_ARP = [0, 1, 2, 3, 2, 3, 2, 1, 0, 1, 2, 3, 4, 3, 2, 1]
    B_ARP = [4, 2, 3, 2, 4, 2, 3, 1, 4, 2, 3, 2, 4, 3, 2, 4]
    arp = np.zeros((N, 2))
    arp_mono = np.zeros(N)
    for b in range(1, bars):
        ch = chords[prog[b]]
        tones = ch["arp"]
        pattern = A_ARP if b < 10 else B_ARP
        for s in range(16):
            if b == 1 and s < 8:
                continue
            idx = pattern[s]
            if b < 10:
                cutoff, decay = 2250.0 + (b - 1) * 60.0, 0.068
            else:
                cutoff, decay = 2900.0, 0.062
            note = arp_note(midi_hz(tones[idx]), dur=step * 0.90, cutoff=cutoff, decay=decay, duty=0.26, saw_mix=0.55)
            acc = 1.0 if s % 4 == 0 else 0.72
            pan = -0.46 if (s % 2 == 0) else 0.46
            pos = sp(b, s)
            g = 0.64 * acc
            place(arp, pos, note, gain=g, pan=pan)
            add_wrap_mono(arp_mono, pos, note, gain=g * 0.707)

    # ---------------- lead (B section, urgent) ----------------
    lead_mel = [
        (10, 0, 4, 70), (10, 4, 4, 73), (10, 8, 2, 70), (10, 10, 2, 68), (10, 12, 4, 65),
        (11, 0, 4, 70), (11, 4, 2, 73), (11, 6, 2, 75), (11, 8, 4, 73), (11, 12, 4, 70),
        (12, 0, 4, 72), (12, 4, 2, 76), (12, 6, 2, 72), (12, 8, 4, 67), (12, 12, 4, 64),
        (13, 0, 2, 64), (13, 2, 2, 67), (13, 4, 4, 72), (13, 8, 6, 76), (13, 14, 2, 72),
        (14, 0, 4, 77), (14, 4, 2, 75), (14, 6, 2, 72), (14, 8, 4, 75), (14, 12, 4, 72),
        (15, 0, 4, 68), (15, 4, 2, 72), (15, 6, 2, 75), (15, 8, 4, 77), (15, 12, 4, 75),
        (16, 0, 4, 73), (16, 4, 2, 72), (16, 6, 2, 70), (16, 8, 4, 68), (16, 12, 4, 65),
        (17, 0, 4, 67), (17, 4, 4, 72), (17, 8, 4, 76), (17, 12, 4, 72),
    ]
    lead = np.zeros((N, 2))
    lead_mono = np.zeros(N)
    for b, s, ln, m in lead_mel:
        dur = ln * step * 0.90
        note = lead_note(midi_hz(m), dur, cutoff=3000.0, vibrato=0.0055, drive=1.7)
        pos = sp(b, s)
        g = 0.58
        place(lead, pos, note, gain=g, pan=0.06)
        add_wrap_mono(lead_mono, pos, note, gain=g * 0.707)

    # ---------------- fx (risers) ----------------
    fx = np.zeros((N, 2))
    place(fx, sp(1, 0), make_riser(bar, seed=192, f_lo=150.0, f_hi=900.0, rate=3.0, hf=0.75), gain=0.28, pan=0.0)
    place(fx, sp(9, 0), make_riser(bar, seed=193, f_lo=160.0, f_hi=1000.0, rate=3.2, hf=0.8), gain=0.34, pan=0.0)
    place(fx, sp(17, 8), make_riser(beat * 2, seed=194, f_lo=180.0, f_hi=1000.0, rate=2.8, hf=0.8), gain=0.28, pan=0.0)

    # ---------------- sidechain ----------------
    beat_samp = beat * SR
    duck_pad = duck_curve(N, beat_samp, depth=0.42, tau=0.075, length=0.23)
    duck_bass = duck_curve(N, beat_samp, depth=0.30, tau=0.075, length=0.21)
    duck_arp = duck_curve(N, beat_samp, depth=0.18, tau=0.07, length=0.20)
    pad *= duck_pad[:, None]
    bass *= duck_bass[:, None]
    arp *= duck_arp[:, None]
    arp_mono *= duck_arp

    # ---------------- delays ----------------
    arp_dly = pingpong_wet(arp_mono, e8 * 1.5, fb=0.36, taps=3, hi=3000.0, first_side=1) * 0.40
    lead_dly = pingpong_wet(lead_mono, e8 * 1.5, fb=0.40, taps=4, hi=3000.0, first_side=0) * 0.34

    # ---------------- reverb ----------------
    rev_in = np.zeros(N)
    rev_in += pad.mean(axis=1) * 0.15
    rev_in += arp_mono * 0.40
    rev_in += lead_mono * 0.58
    rev_in += drev * 0.92
    wet = circ_reverb(rev_in, decay=1.8, wet=0.44, seed=102, predelay=0.016, lo=220.0, hi=4400.0)

    mix = drums * 1.00 + bass + pad + arp + arp_dly + lead + lead_dly + fx + wet
    print("    [boss bus rms dB] drums %.1f bass %.1f pad %.1f arp %.1f lead %.1f fx %.1f wet %.1f premix %.1f" % (
        bus_rms(drums), bus_rms(bass), bus_rms(pad), bus_rms(arp + arp_dly), bus_rms(lead + lead_dly),
        bus_rms(fx), bus_rms(wet), bus_rms(mix)))
    out = finalize_music(mix, peak_db=-3.0, hp=28.0, glue=0.80)
    return dict(audio=out, bpm=bpm, bars=bars, duration=N / SR)


MUSIC_LIST = [
    ("music_menu.wav", 24.0, gen_music_menu, "92 BPM, 9 bars (4/4), F minor"),
    ("music_battle.wav", 38.0, gen_music_battle, "120 BPM, 19 bars (4/4), F minor"),
    ("music_boss.wav", 32.0, gen_music_boss, "136 BPM, 18 bars (4/4), F minor / harmonic minor"),
]


# ---------------------------------------------------------------------------
# WAV I/O, manifest and verification
# ---------------------------------------------------------------------------


def write_wav(path, data):
    x = np.asarray(data, dtype=np.float64)
    if x.ndim == 1:
        ch = 1
        pcm = np.round(np.clip(x, -1.0, 1.0) * 32767.0).astype("<i2").reshape(-1)
    elif x.ndim == 2 and x.shape[1] == 2:
        ch = 2
        pcm = np.round(np.clip(x, -1.0, 1.0) * 32767.0).astype("<i2").reshape(-1)
    else:
        raise ValueError("unsupported audio shape %r" % (x.shape,))
    with wave.open(path, "wb") as w:
        w.setnchannels(ch)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(pcm.tobytes())


def read_wav(path):
    with wave.open(path, "rb") as w:
        ch = w.getnchannels()
        sw = w.getsampwidth()
        sr = w.getframerate()
        nf = w.getnframes()
        raw = w.readframes(nf)
    pcm = np.frombuffer(raw, dtype="<i2").reshape(-1, ch)
    return pcm, sr, ch, sw


def expected_music_duration(bpm, bars):
    return round(bars * 4.0 * 60.0 / bpm * SR) / SR


def verify_all(write_manifest=True):
    ok_all = True
    rows = []
    print("\nVerification:")
    print("  %-19s %-5s %8s %8s %8s %8s %5s  %s" % ("file", "type", "dur_s", "peak_dB", "rms_dB", "seam", "clip", "status"))

    def fail(fails, msg):
        fails.append(msg)

    # ---- SFX ----
    for fname, target, fn in SFX_LIST:
        path = os.path.join(OUT_DIR, fname)
        fails = []
        if not os.path.isfile(path):
            print("  %-19s MISSING" % fname)
            ok_all = False
            continue
        pcm, sr, ch, sw = read_wav(path)
        x = pcm.astype(np.float64) / 32768.0
        n = pcm.shape[0]
        dur = n / sr
        peak = float(np.max(np.abs(x)))
        peak_db = lin2db(peak)
        rms_db = lin2db(float(np.sqrt(np.mean(x ** 2))))
        clip = int(np.sum(np.abs(pcm) >= 32767))
        if sr != SR:
            fail(fails, "sr=%d" % sr)
        if sw != 2:
            fail(fails, "sampwidth=%d" % sw)
        if ch != 1:
            fail(fails, "channels=%d" % ch)
        if abs(dur - target) > 0.006:
            fail(fails, "duration %.3f != %.3f" % (dur, target))
        if not np.all(np.isfinite(x)):
            fail(fails, "non-finite samples")
        if rms_db < -45.0:
            fail(fails, "silent/near-silent rms %.1f" % rms_db)
        if clip > 0 or peak >= 1.0:
            fail(fails, "clipping (%d samples)" % clip)
        if not (-3.4 <= peak_db <= -0.8):
            fail(fails, "peak %.2f dBFS outside -1..-3 target" % peak_db)
        if abs(float(x[0, 0])) > 2.0 / 32768.0 or abs(float(x[-1, 0])) > 2.0 / 32768.0:
            fail(fails, "clicky edges first=%.5f last=%.5f" % (x[0, 0], x[-1, 0]))
        # envelope sanity: must have a clear onset (peak occurs within the first 60% of the clip)
        pk_idx = int(np.argmax(np.abs(x[:, 0]))) / max(1, n - 1)
        if pk_idx > 0.7 and target > 0.12:
            fail(fails, "peak late at %.2f of clip" % pk_idx)
        status = "OK" if not fails else "FAIL: " + "; ".join(fails)
        if fails:
            ok_all = False
        rows.append((fname, "sfx", dur, sr, ch, peak_db, rms_db))
        print("  %-19s %-5s %8.3f %8.2f %8.2f %8s %5d  %s" % (fname, "sfx", dur, peak_db, rms_db, "-", clip, status))

    # ---- Music ----
    for fname, target, fn, desc in MUSIC_LIST:
        path = os.path.join(OUT_DIR, fname)
        fails = []
        if not os.path.isfile(path):
            print("  %-19s MISSING" % fname)
            ok_all = False
            continue
        pcm, sr, ch, sw = read_wav(path)
        x = pcm.astype(np.float64) / 32768.0
        n = pcm.shape[0]
        dur = n / sr
        peak = float(np.max(np.abs(x)))
        peak_db = lin2db(peak)
        rms_db = lin2db(float(np.sqrt(np.mean(x ** 2))))
        clip = int(np.sum(np.abs(pcm) >= 32767))
        # expected length from the "-" comment "(NN BPM, NN bars" in desc
        parts = desc.split(",")
        exp_bpm = float(parts[0].split()[0])
        exp_bars = int(parts[1].split()[0])
        exp_dur = expected_music_duration(exp_bpm, exp_bars)
        # loop seam metrics
        seam_vals = []
        seam_ok = True
        seam_info = []
        for c in range(x.shape[1]):
            xc = x[:, c]
            d = np.abs(np.diff(xc))
            p999 = float(np.percentile(d, 99.9))
            seam = abs(float(xc[0] - xc[-1]))
            d2_seam = abs(float((xc[1] - xc[0]) - (xc[0] - xc[-1])))
            d2 = np.abs(np.diff(xc, n=2))
            p999_2 = float(np.percentile(d2, 99.9))
            seam_vals.append(seam)
            seam_info.append("%.4f(lim %.4f)" % (seam, max(1.5 * p999, 0.02)))
            if seam > max(1.5 * p999, 0.02) or d2_seam > max(1.5 * p999_2, 0.04):
                seam_ok = False
        if sr != SR:
            fail(fails, "sr=%d" % sr)
        if sw != 2:
            fail(fails, "sampwidth=%d" % sw)
        if ch != 2:
            fail(fails, "channels=%d" % ch)
        if abs(dur - exp_dur) > 0.01:
            fail(fails, "duration %.3f != expected %.3f" % (dur, exp_dur))
        if abs(dur - target) > 1.0:
            fail(fails, "duration %.3f far from ~%.1f" % (dur, target))
        if not np.all(np.isfinite(x)):
            fail(fails, "non-finite samples")
        if clip > 0 or peak >= 1.0:
            fail(fails, "clipping (%d samples)" % clip)
        if not (-3.5 <= peak_db <= -2.5):
            fail(fails, "peak %.2f dBFS outside ~-3 target" % peak_db)
        if not (-26.0 <= rms_db <= -13.0):
            fail(fails, "rms %.1f dBFS unusual" % rms_db)
        if rms_db < -40.0:
            fail(fails, "silent")
        dc = np.max(np.abs(x.mean(axis=0)))
        if dc > 0.002:
            fail(fails, "DC offset %.4f" % dc)
        if not seam_ok:
            fail(fails, "loop seam discontinuity %s" % " ".join(seam_info))
        # stereo width: channels must differ meaningfully but be balanced
        lr = np.sqrt(np.mean((x[:, 0] - x[:, 1]) ** 2))
        side_db = lin2db(float(lr))
        if side_db < -30.0:
            fail(fails, "no stereo width (side %.1f dB)" % side_db)
        l_rms = lin2db(float(np.sqrt(np.mean(x[:, 0] ** 2))))
        r_rms = lin2db(float(np.sqrt(np.mean(x[:, 1] ** 2))))
        if abs(l_rms - r_rms) > 1.5:
            fail(fails, "L/R imbalance %.2f dB" % (l_rms - r_rms))
        # edges must carry music (no dead silence at loop ends)
        n50 = int(0.05 * SR)
        n100 = int(0.1 * SR)
        head = lin2db(float(np.sqrt(np.mean(x[:n100] ** 2))))
        tail = lin2db(float(np.sqrt(np.mean(x[-n100:] ** 2))))
        if head < rms_db - 12.0:
            fail(fails, "first 100ms too quiet (%.1f vs %.1f)" % (head, rms_db))
        if tail < rms_db - 12.0:
            fail(fails, "last 100ms too quiet (%.1f vs %.1f)" % (tail, rms_db))
        status = "OK" if not fails else "FAIL: " + "; ".join(fails)
        if fails:
            ok_all = False
        rows.append((fname, "music", dur, sr, ch, peak_db, rms_db))
        print("  %-19s %-5s %8.3f %8.2f %8.2f %8.4f %5d  %s" % (
            fname, "music", dur, peak_db, rms_db, max(seam_vals), clip, status))
        # extra diagnostics for music
        sc = filt(x.mean(axis=1), lo=40.0, hi=None, order=2, circular=True)
        spec = np.abs(np.fft.rfft(sc)) ** 2
        fr = np.fft.rfftfreq(len(sc), 1.0 / SR)
        cent = float(np.sum(fr * spec) / np.sum(spec))
        print("      loop seam per ch: %s | d2 seam ok=%s | side %.1f dB | L/R %.2f/%.2f dB | head %.1f tail %.1f | centroid %.0f Hz" % (
            ", ".join("%.4f" % v for v in seam_vals), seam_ok, side_db, l_rms, r_rms, head, tail, cent))

    # ---- manifest ----
    if write_manifest:
        mpath = os.path.join(OUT_DIR, "manifest.txt")
        lines = []
        lines.append("IRONWAVE audio manifest")
        lines.append("Format: 16-bit PCM WAV, 32000 Hz. SFX are mono, music is stereo (seamless loops).")
        lines.append("Synthesized from scratch by tools/gen_audio.py (numpy only, deterministic).")
        lines.append("")
        lines.append("%-20s %-6s %10s %11s %8s %10s %9s" % ("file", "type", "duration_s", "sample_rate", "channels", "peak_dbfs", "rms_dbfs"))
        for fname, kind, dur, sr, ch, pdb, rdb in rows:
            lines.append("%-20s %-6s %10.3f %11d %8d %10.2f %9.2f" % (fname, kind, dur, sr, ch, pdb, rdb))
        lines.append("")
        lines.append("Music tracks (composed on exact bar boundaries; loops are sample-exact periodic via wrap-around")
        lines.append("placement + circular FFT filters, circular ping-pong delay and circular-convolution reverb):")
        extra = {
            "music_menu.wav": "23.478 s (target ~24 s); 92 BPM, 9 bars (4/4); F minor; Fm Fm Db Db Bbm Bbm Ab Eb Fm; moody pads, brooding bass pulse, sparse FM bell motif + dark arp, foundry clanks/rumble/steam, soft heartbeat kick",
            "music_battle.wav": "38.000 s (target ~38 s); 120 BPM, 19 bars (4/4); F minor; 2-bar intro + 8-bar A (Fm Db Ab Eb x2) + 8-bar B (Db Db Eb Eb Fm Fm Ab Eb) + 1-bar turnaround; four-on-floor kick, snare/clap, hats, rolling 16th bass, 16th arp, pads, lead in B, risers",
            "music_boss.wav": "31.765 s (target ~32 s); 136 BPM, 18 bars (4/4); F minor / harmonic minor; 2-bar intro + 8-bar A (Fm Db Fm Db Bbm Ab Db C) + 8-bar B (Bbm Bbm C C Fm Fm Db C); distorted gallop bass, urgent arp, tom fills, lead in B, risers",
        }
        for fname, target, fn, desc in MUSIC_LIST:
            lines.append("  %-18s %s" % (fname, extra[fname]))
        lines.append("")
        lines.append("SFX peaks are normalized to between -3.0 and -1.0 dBFS; music peaks are -3.0 dBFS.")
        lines.append("ui_hover.wav and pickup_scrap.wav are deliberately soft in timbre/envelope but share the -3 dBFS peak ceiling.")
        with open(mpath, "w") as f:
            f.write("\n".join(lines) + "\n")
        print("\nWrote manifest: %s" % mpath)

    total_bytes = 0
    for fname, *_ in [(s[0],) for s in SFX_LIST] + [(m[0],) for m in MUSIC_LIST]:
        p = os.path.join(OUT_DIR, fname)
        if os.path.isfile(p):
            total_bytes += os.path.getsize(p)
    print("\nTotal WAV size: %.2f MB (%d bytes) across %d files" % (total_bytes / (1024.0 * 1024.0), total_bytes, len(SFX_LIST) + len(MUSIC_LIST)))
    if ok_all:
        print("RESULT: ALL CHECKS PASSED")
    else:
        print("RESULT: SOME CHECKS FAILED")
    return ok_all


def main():
    t0 = time.time()
    os.makedirs(OUT_DIR, exist_ok=True)
    verify_only = "--verify" in sys.argv
    if not verify_only:
        print("Generating SFX...")
        ts = time.time()
        for fname, dur, fn in SFX_LIST:
            x = fn()
            write_wav(os.path.join(OUT_DIR, fname), x)
        print("  23 SFX written in %.2fs" % (time.time() - ts))
        print("Generating music...")
        for fname, target, fn, desc in MUSIC_LIST:
            ts = time.time()
            res = fn()
            write_wav(os.path.join(OUT_DIR, fname), res["audio"])
            print("  %-18s %.3fs  bpm=%.0f bars=%d  peak=%.2f dBFS rms=%.2f dBFS  (%.2fs)" % (
                fname, len(res["audio"]) / SR, res["bpm"], res["bars"],
                lin2db(float(np.max(np.abs(res["audio"])))),
                lin2db(float(np.sqrt(np.mean(res["audio"] ** 2)))), time.time() - ts))
    ok = verify_all(write_manifest=not verify_only)
    print("Total elapsed: %.1fs" % (time.time() - t0))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
