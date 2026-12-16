#include "heddle/mo_morph.hpp"

#include <algorithm>
#include <cmath>
#include <cctype>

namespace heddle {
namespace mo {
namespace {

double lerp(double a, double b, double t) { return a + (b - a) * t; }

} // namespace

MorphParamClass classifyMorphParam(const std::string& name) {
    std::string n;
    n.reserve(name.size());
    for (char c : name)
        n.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if (n.find("freq") != std::string::npos) return MorphParamClass::LogFreq;
    if (n.find("gain") != std::string::npos) return MorphParamClass::DbGain;
    return MorphParamClass::Linear;
}

std::vector<double> morphInterp(const std::vector<double>& a,
                                const std::vector<double>& b,
                                const std::vector<double>& c,
                                double p,
                                const std::vector<MorphParamClass>& classes) {
    if (a.empty() || a.size() != b.size() || a.size() != c.size()
        || a.size() != classes.size())
        throw std::invalid_argument("mo::morphInterp: empty or mismatched inputs");
    const double t = std::min(1.0, std::max(0.0, p));
    const bool firstHalf = (t < 0.5);
    const double u = firstHalf ? 2.0 * t : 2.0 * t - 1.0;
    std::vector<double> out(a.size(), 0.0);
    for (size_t i = 0; i < a.size(); ++i) {
        switch (classes[i]) {
        case MorphParamClass::Categorical:
            out[i] = (t < 1.0 / 3.0) ? a[i] : (t < 2.0 / 3.0) ? b[i] : c[i];
            break;
        case MorphParamClass::LogFreq: {
            const double from = firstHalf ? a[i] : b[i];
            const double to = firstHalf ? b[i] : c[i];
            if (from > 0.0 && to > 0.0) {
                // Geometric (equal-ratio) move - perceptually linear in Hz.
                out[i] = std::exp(std::log(from) + u * (std::log(to) - std::log(from)));
            } else {
                out[i] = lerp(from, to, u);   // documented fallback
            }
            break;
        }
        case MorphParamClass::Linear:
        case MorphParamClass::DbGain: {
            // DbGain lerps in the native unit, which IS dB for EQ gains -
            // identical math to Linear once the host supplies native values.
            const double from = firstHalf ? a[i] : b[i];
            const double to = firstHalf ? b[i] : c[i];
            out[i] = lerp(from, to, u);
            break;
        }
        }
    }
    return out;
}

} // namespace mo
} // namespace heddle