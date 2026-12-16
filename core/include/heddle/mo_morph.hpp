// M2 three-state morph interpolation (tasks/00034 M2 plan, decision 2).
// Pure math on caller-supplied domains: the host converts normalized
// parameter values to the interpolation domain (native Hz for log-freq,
// native dB for gains) before calling and converts back after. No JUCE,
// no state - deterministic and unit-testable.
#pragma once

#include <stdexcept>
#include <string>
#include <vector>

namespace heddle {
namespace mo {

enum class MorphParamClass {
    Linear = 0,   // plain lerp (Q, ratios, ms times, mixes, ...)
    LogFreq,      // geometric interpolation - values are Hz (> 0;
                  // non-positive falls back to lerp, documented)
    DbGain,       // lerp in the parameter's native dB unit - EQ gains are
                  // already dB-native, so lerp(native) IS the dB-domain lerp
    Categorical,  // snap to an anchor third: A / B / C (no half-states)
};

// Name heuristic (00034 M2 plan): "freq" -> LogFreq, "gain" -> DbGain,
// else Linear (case-insensitive substring match).
MorphParamClass classifyMorphParam(const std::string& name);

// Three-anchor path interpolation at position p (clamped to [0,1]):
//   p <  0.5 -> lerp(a, b, 2p)
//   p >= 0.5 -> lerp(b, c, 2p-1)
// Per-parameter class decides the domain; Categorical snaps by thirds
// (p < 1/3 -> a, p < 2/3 -> b, else c). Inputs must be non-empty and
// equal length, else std::invalid_argument.
std::vector<double> morphInterp(const std::vector<double>& a,
                                const std::vector<double>& b,
                                const std::vector<double>& c,
                                double p,
                                const std::vector<MorphParamClass>& classes);

} // namespace mo
} // namespace heddle