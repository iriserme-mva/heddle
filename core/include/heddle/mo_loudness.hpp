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

} // namespace mo
} // namespace heddle