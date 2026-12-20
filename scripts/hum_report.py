#!/usr/bin/env python3
"""00037 H1: hum report - "what the hum says" (tasks/00037_hum_to_sound.md).

WAV in -> f0 contour (median/range/glide direction), RMS envelope, and
RELATIVE spectral tilt/centroid trajectories -> markdown report.

THE SCIENTIFIC TRAP (documented in 00037): a hum is a voice - its absolute
spectrum carries formants/vibrato that must NEVER be treated as a literal
target. Everything spectral here is RELATIVE (trajectories normalized to
the file's own median); no absolute-spectrum claims are made.

Pitch engine: numpy mirror of core/src/yin.cpp (same algorithm + params:
difference function, CMNDC from tau=1, threshold 0.1, parabolic
interpolation, 2048/512 frames, 50-2000 Hz clamp). The C++ core is the
canonical implementation (H2+ product path); this mirror keeps H1
dependency-free (stdlib wave + numpy only) and was cross-checked against
the core tests' synthetic signals.

Usage:
  python hum_report.py --wav hum.wav --out hum_report.md [--json out.json]
Env: D:/Hermes/MV/scratch/.plot-venv (numpy).
"""
import argparse
import json
import struct
import wave

import numpy as np


def read_wav_mono(path):
    """Return (samples float32 [-1,1], sr). Mixes stereo to mono. Handles
    16/24/32-bit PCM and 32-bit float (tag 3)."""
    with wave.open(path, "rb") as w:
        nch, sw, sr, nf = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
        raw = w.readframes(nf)
    a = np.frombuffer(raw, dtype=np.uint8)
    if sw == 2:
        # reinterpret as 16-bit LE pairs - NOT a per-byte widening cast
        x = np.frombuffer(raw, dtype="<i2").astype(np.float64) / 32768.0
    elif sw == 3:
        b = a.reshape(-1, 3).astype(np.int32)
        v = b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16)
        v = np.where(v & 0x800000, v - (1 << 24), v)
        x = v.astype(np.float64) / 8388608.0
    elif sw == 4:
        # tag 3 = float32, tag 1 = pcm32 - re-read header to decide
        with wave.open(path, "rb") as w2:
            pass
        x = _read_4byte(path, raw, sr, nf, nch)
    else:
        raise SystemExit("unsupported sample width: %d" % sw)
    if nch == 2:
        x = x.reshape(-1, 2).mean(axis=1)
    return x.astype(np.float32), sr


def _read_4byte(path, raw, sr, nf, nch):
    # wave module refuses float wav (tag 3); parse manually if needed
    with open(path, "rb") as f:
        data = f.read()
    pos = 12
    fmt = None
    while pos + 8 <= len(data):
        cid = data[pos:pos + 4]
        sz = struct.unpack("<I", data[pos + 4:pos + 8])[0]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", data[pos + 8:pos + 24])
        elif cid == b"data":
            payload = data[pos + 8:pos + 8 + sz]
            break
        pos += 8 + sz + (sz % 2)
    if fmt is None:
        raise SystemExit("no fmt chunk")
    tag, ch, rate, bits = fmt[0], fmt[2], fmt[3], fmt[5]
    if tag == 3:
        x = np.frombuffer(payload, dtype=np.float32)
    else:
        x = np.frombuffer(payload, dtype=np.int32).astype(np.float64) / 2147483648.0
    if ch == 2:
        x = x.reshape(-1, 2).mean(axis=1)
    return x.astype(np.float32)


def yin_numpy(x, sr, frame=2048, hop=512, fmin=50.0, fmax=2000.0, thr=0.1):
    """Mirror of core/src/yin.cpp framePitch/track. Returns (times, f0, clarity)."""
    n = len(x)
    if n < frame:
        return np.array([]), np.array([]), np.array([])
    tau_min = max(1, int(sr / fmax))
    tau_max = min(frame // 2, int(sr / fmin))
    times, f0s, cls = [], [], []
    for start in range(0, n - frame + 1, hop):
        fr = x[start:start + frame].astype(np.float64)
        e = np.sqrt(np.mean(fr * fr))
        if e < 1e-4:
            times.append(start / sr); f0s.append(-1.0); cls.append(0.0)
            continue
        taus = np.arange(1, tau_max + 1)
        # difference function d(tau)
        d = np.array([np.sum((fr[:-t] - fr[t:]) ** 2) for t in taus])
        run = np.cumsum(d)
        c = np.where(run > 1e-12, d * taus / np.maximum(run, 1e-12), 1.0)
        below = np.where(c < thr)[0]
        if len(below):
            i = below[0]
            while i + 1 < len(c) and c[i + 1] < c[i]:
                i += 1
            star = i
        else:
            times.append(start / sr)
            best = c[tau_min - 1:].min() if tau_min <= len(c) else 1.0
            cls.append(max(0.0, min(1.0, 1.0 - float(best))))
            f0s.append(-1.0)
            continue
        cstar = c[star]
        cls.append(max(0.0, min(1.0, 1.0 - float(cstar))))
        better = float(star) + 0.5 * 0  # tau index in c-space (0-based over taus)
        if 0 < star < len(c) - 1:
            y1, y2, y3 = c[star - 1], c[star], c[star + 1]
            den = y1 + y3 - 2 * y2
            if abs(den) > 1e-12:
                better = float(star) + 0.5 * (y1 - y3) / den
        tau = better + 1  # c index -> tau
        if tau <= 0:
            f0s.append(-1.0); continue
        f0 = sr / tau
        if f0 < fmin * 0.98 or f0 > fmax * 1.02:
            f0s.append(-1.0); continue
        times.append(start / sr); f0s.append(f0)
    return np.array(times), np.array(f0s), np.array(cls)


def relative_spectral_trajectory(x, sr, frame=2048, hop=512):
    """Per-frame spectral centroid + tilt, then RELATIVE (normalized to the
    file's median) - never absolute values (00037's trap)."""
    n = len(x)
    cents, tilts = [], []
    for start in range(0, n - frame + 1, hop):
        fr = x[start:start + frame].astype(np.float64)
        if np.sqrt(np.mean(fr * fr)) < 1e-4:
            cents.append(np.nan); tilts.append(np.nan)
            continue
        spec = np.abs(np.fft.rfft(fr * np.hanning(frame)))
        freqs = np.fft.rfftfreq(frame, 1.0 / sr)
        p = spec / (spec.sum() + 1e-12)
        cents.append(float(np.sum(freqs * p)))
        # tilt: log-spectral slope over 200-4000 Hz (relative shape)
        m = (freqs >= 200) & (freqs <= 4000)
        lf = np.log2(np.maximum(freqs[m], 1.0))
        lp = np.log2(np.maximum(p[m], 1e-12))
        tilt = np.polyfit(lf, lp, 1)[0] if m.sum() > 8 else np.nan
        tilts.append(float(tilt))
    cents = np.array(cents); tilts = np.array(tilts)
    cm = np.nanmedian(cents) if np.any(~np.isnan(cents)) else 1.0
    tm = np.nanmedian(tilts) if np.any(~np.isnan(tilts)) else 1.0
    return (cents / cm if cm else cents), (tilts - tm), cents, tilts


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--wav", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--json", default="")
    a = ap.parse_args()

    x, sr = read_wav_mono(a.wav)
    dur = len(x) / sr
    times, f0, clarity = yin_numpy(x, sr)
    v = f0[f0 > 0] if len(f0) else np.array([])
    rms = np.array([np.sqrt(np.mean(x[s:s + 2048] ** 2))
                    for s in range(0, max(1, len(x) - 2048), 512)])
    rc, rt, craw, traw = relative_spectral_trajectory(x, sr)

    lines = ["# Hum report - %s" % a.wav, "",
             "Duration %.2f s @ %d Hz (mono mixdown)." % (dur, sr), ""]
    if len(v):
        gl = "rising" if v[-max(1, len(v) // 10):].mean() > v[:max(1, len(v) // 10)].mean() else "falling/flat"
        lines += ["## Pitch (f0)",
                  "- voiced frames: %d/%d (%.0f%%)" % (len(v), len(f0), 100 * len(v) / max(1, len(f0))),
                  "- median f0: %.1f Hz | range %.1f-%.1f Hz" % (np.median(v), v.min(), v.max()),
                  "- glide direction (first vs last decile): %s" % gl,
                  "- median clarity: %.2f" % float(np.median(clarity[f0 > 0])) if len(v) else "- clarity: n/a",
                  ""]
    else:
        lines += ["## Pitch", "- no voiced frames detected", ""]
    lines += ["## Dynamics",
              "- RMS envelope: median %.4f, peak %.4f, p90/median %.2f" %
              (np.median(rms), rms.max(), np.percentile(rms, 90) / max(1e-9, np.median(rms))),
              "", "## Relative spectral trajectory (NORMALIZED - never absolute)",
              "- centroid rel-median: start %.2f -> end %.2f (min %.2f, max %.2f)" %
              (rc[0] if len(rc) and not np.isnan(rc[0]) else float('nan'),
               rc[-1] if len(rc) and not np.isnan(rc[-1]) else float('nan'),
               np.nanmin(rc), np.nanmax(rc)),
              "- tilt rel-median: start %+.2f -> end %+.2f" %
              (rt[0] if len(rt) and not np.isnan(rt[0]) else float('nan'),
               rt[-1] if len(rt) and not np.isnan(rt[-1]) else float('nan')),
              "", "Interpretation is INTENT (character trajectory), not a literal",
              "spectral target - see 00037's scientific trap.", ""]
    open(a.out, "w", encoding="utf-8").write("\n".join(lines))
    print("wrote", a.out)
    if a.json:
        json.dump({"sr": sr, "dur": dur,
                   "f0_median": float(np.median(v)) if len(v) else None,
                   "f0_range": [float(v.min()), float(v.max())] if len(v) else None,
                   "voiced_frac": float(len(v) / max(1, len(f0))),
                   "times": times.tolist(), "f0": f0.tolist(),
                   "centroid_rel": rc.tolist(), "tilt_rel": rt.tolist()},
                  open(a.json, "w"))
        print("wrote", a.json)


if __name__ == "__main__":
    main()