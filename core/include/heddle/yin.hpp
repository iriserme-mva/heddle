#pragma once
// 00037 H1: YIN-class pitch tracker - the hum-to-sound family's only new
// algorithm. Deterministic, no deps, unit-testable on synthetic glides
// (tasks/00037_hum_to_sound.md, H1 spec).
//
// Algorithm (de Cheveigne & Kawahara 2002):
//   difference function d(tau) -> cumulative mean normalized (CMNDC) ->
//   absolute threshold (first dip below threshold, then descend to the
//   local min) -> parabolic interpolation -> f0 = sr / tau.
//   Unvoiced frames (no dip below threshold) report f0 = -1.
//
// The tracker works in RELATIVE terms per frame; hum reports must never
// expose absolute-spectrum claims (00037's scientific trap).

#include <cstddef>
#include <vector>

namespace heddle {
namespace yin {

struct Options {
    double sampleRate = 44100.0;
    int frameSize = 2048;          // analysis window (samples)
    int hopSize = 512;             // frame advance (samples)
    double fMin = 50.0;            // f0 search clamp (Hz)
    double fMax = 2000.0;
    double threshold = 0.1;        // CMNDC absolute threshold
};

struct Result {
    std::vector<double> times;     // frame start times (s)
    std::vector<double> f0;        // Hz per frame; -1.0 = unvoiced
    std::vector<double> clarity;   // 1 - CMNDC(tau*) per frame, 0..1
};

// Track f0 over `n` samples. Returns empty times/f0 when n < frameSize.
Result track(const float* samples, std::size_t n, const Options& opt = {});

// Single-frame convenience (used by tests and by frame-loop callers):
// returns f0 in Hz (or -1) and writes the CMNDC value at tau* into clarity.
double framePitch(const float* frame, std::size_t frameSize, double sampleRate,
                  double fMin, double fMax, double threshold, double& clarity);

} // namespace yin
} // namespace heddle