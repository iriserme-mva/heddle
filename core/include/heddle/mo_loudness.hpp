// K-weighted (BS.1770-style) loudness for the match family - F1-v2 item 5
// (tasks/00035: "the target kick is way louder and boxy" - plain RMS treats
// boxy midrange energy equal to dark sub energy; the ear reads boxy louder).
//
// Topology (ITU-R BS.1770 K-weighting, R128 corner parameters):
//   1. high shelf, G = 3.9998438034419917 dB, f0 = 1681.9744509555319 Hz
//   2. high-pass (Butterworth), f0 = 38.13547087613982 Hz, Q = 0.70710678
//   LKFS = -0.691 + 10*log10(mean(x_w^2))
// The shelf is a first-order bilinear-transform section derived from
// scratch (exact 0 dB at DC, +G at Nyquist, monotone between) rather than
// the spec's annex second-order topology - the perceptual intent of the
// K-weighting curve for relative loudness of percussive material is
// preserved; response-shape tests pin the curve (kWeightResponseDb).
//
// Simplification (documented): full-signal mean square, NO 400 ms block
// gating. Every consumer here is one-shots / short files where gating is
// inert; near-silence floors at -240 LKFS instead of the gated -inf.
//
// Pure C++17, deterministic, no dependencies. Mono in; mixdown is the
// caller's job (same contract as mo_analysis).
#pragma once

#include <cstdint>
#include <vector>

namespace heddle {
namespace mo {

// Frequency response (dB) of the K-weighting chain (shelf then HPF) at
// freqHz for the given sample rate. Exposed for tests and documentation.
double kWeightResponseDb(double freqHz, double sampleRate);

// K-weighted loudness in LKFS of a mono signal. Empty input or digital
// silence -> -240.0 (the family's floor convention).
double kWeightedLoudness(const std::vector<float>& x, int sampleRate);

// Copy of x scaled so its kWeightedLoudness == targetLKFS. Empty/silent
// input -> returned unchanged (a gain on silence is meaningless).
std::vector<float> normalizeKWeighted(const std::vector<float>& x,
                                      double targetLKFS, int sampleRate);

// --- F1-v3 metering (EBU Tech 3341/3342 + ITU-R BS.1770-4; tasks/00035
// F1-v3 spec: LRA, true peak, crest, momentary/short-term curves) ---------

struct LoudnessMeter {
    // K-weighted integrated loudness (BS.1770 mean-square sum over channels,
    // G = 1.0 per channel; full-signal, NO gating - consistent with
    // kWeightedLoudness). -240.0 = digital silence floor.
    double integratedLUFS = -240.0;
    // EBU Tech 3342 LRA (LU): P95 - P10 of the 3 s short-term loudness
    // distribution after cascaded gating (absolute -70 LUFS, then relative
    // -20 LU below the abs-gated integrated level). Files shorter than one
    // full 3 s window fall back to a single whole-file window -> LRA = 0
    // (a one-shot kick simply has no macro dynamics; documented).
    double lra = 0.0;
    // ITU-R BS.1770-4 true peak (dBTP): band-limited 4x oversampled max |x|
    // over all channels. Simplified interpolator: 32-tap Hamming-windowed
    // sinc lowpass at fs_orig/2, DC-gain normalized - accuracy ~0.1 dB,
    // suitable for matching costs, NOT delivery compliance.
    double truePeakDbTP = -240.0;
    // Crest factor = truePeakDbTP - integratedLUFS (industry metering
    // convention); -240.0 when either side is silent.
    double crest = -240.0;
    // Momentary (400 ms window / 100 ms hop) and short-term (3 s / 1 s hop)
    // loudness curves in LUFS. Empty when the file is shorter than one full
    // window (short-term has the single-window LRA fallback instead).
    std::vector<double> momentary, shortTerm;
};

// Full meter over a planar channel-major signal (x[c*frames + f]; ch == 1
// is a plain mono vector). Throws std::invalid_argument on sampleRate <= 0,
// ch < 1 or ragged input; empty/silent input returns the -240 defaults.
LoudnessMeter measureLoudness(const std::vector<float>& planar, int ch,
                              int64_t frames, int sampleRate);

} // namespace mo
} // namespace heddle