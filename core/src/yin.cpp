// 00037 H1: YIN pitch tracker implementation (see yin.hpp for the spec).
#include "heddle/yin.hpp"

#include <algorithm>
#include <cmath>

namespace heddle {
namespace yin {

double framePitch(const float* frame, std::size_t frameSize, double sampleRate,
                  double fMin, double fMax, double threshold, double& clarity) {
    clarity = 0.0;
    if (frame == nullptr || frameSize < 16 || sampleRate <= 0.0) return -1.0;
    // Energy gate: silence/near-silence frames are unvoiced regardless of
    // CMNDC shape (spec: silence -> no detection).
    {
        double e = 0.0;
        for (std::size_t i = 0; i < frameSize; ++i) {
            const double v = frame[i];
            e += v * v;
        }
        if (std::sqrt(e / static_cast<double>(frameSize)) < 1e-4) return -1.0;
    }

    // tau search range from the f0 clamps.
    const int tauMaxF = static_cast<int>(sampleRate / std::max(1.0, fMin));
    const int tauMinF = static_cast<int>(sampleRate / std::max(1.0, fMax));
    const int W = static_cast<int>(frameSize);
    int tauMax = std::min(W / 2, std::max(tauMinF + 1, tauMaxF));
    if (tauMax < 2) return -1.0;

    // 1) Difference function d(tau) for ALL tau in [1, tauMax] - the CMNDC
    //    mean below must accumulate from tau=1 (de Cheveigne 2002), even
    //    though the dip search starts at tauMinF.
    std::vector<double> d(static_cast<size_t>(tauMax + 1), 0.0);
    for (int tau = 1; tau <= tauMax; ++tau) {
        double sum = 0.0;
        for (int i = 0; i + tau < W; ++i) {
            const double diff = static_cast<double>(frame[i]) -
                                static_cast<double>(frame[i + tau]);
            sum += diff * diff;
        }
        d[static_cast<size_t>(tau)] = sum;
    }

    // 2) Cumulative mean normalized difference (CMNDC), accumulating from 1.
    std::vector<double> c(static_cast<size_t>(tauMax + 1), 0.0);
    double running = 0.0;
    const int tauStart = std::max(1, tauMinF);   // dip-search start
    for (int tau = 1; tau <= tauMax; ++tau) {
        running += d[static_cast<size_t>(tau)];
        c[static_cast<size_t>(tau)] =
            (running > 1e-12) ? d[static_cast<size_t>(tau)] * tau / running : 1.0;
    }

    // 3) Absolute threshold: first dip below threshold, then local min.
    int tauStar = -1;
    for (int tau = tauStart; tau <= tauMax; ++tau) {
        if (c[static_cast<size_t>(tau)] < threshold) {
            while (tau + 1 <= tauMax &&
                   c[static_cast<size_t>(tau + 1)] < c[static_cast<size_t>(tau)])
                ++tau;
            tauStar = tau;
            break;
        }
    }
    // 4) No dip below the threshold: UNVOICED (classic YIN decision).
    //    Clarity is still reported from the global CMNDC minimum (diagnostic).
    if (tauStar < 0) {
        double best = c[static_cast<size_t>(tauStart)];
        for (int tau = tauStart + 1; tau <= tauMax; ++tau)
            best = std::min(best, c[static_cast<size_t>(tau)]);
        clarity = std::max(0.0, std::min(1.0, 1.0 - best));
        return -1.0;
    }

    const double cStar = c[static_cast<size_t>(tauStar)];
    clarity = std::max(0.0, std::min(1.0, 1.0 - cStar));

    // 5) Parabolic interpolation around tau*.
    double better = static_cast<double>(tauStar);
    if (tauStar > tauStart && tauStar < tauMax) {
        const double y1 = c[static_cast<size_t>(tauStar - 1)];
        const double y2 = cStar;
        const double y3 = c[static_cast<size_t>(tauStar + 1)];
        const double denom = (y1 + y3 - 2.0 * y2);
        if (std::fabs(denom) > 1e-12)
            better += 0.5 * (y1 - y3) / denom;
    }
    if (better <= 0.0) return -1.0;
    const double f0 = sampleRate / better;
    if (f0 < fMin * 0.98 || f0 > fMax * 1.02) return -1.0;
    return f0;
}

Result track(const float* samples, std::size_t n, const Options& opt) {
    Result r;
    if (samples == nullptr || n == 0 || opt.frameSize < 16 || opt.hopSize < 1)
        return r;
    const int W = opt.frameSize;
    if (n < static_cast<size_t>(W)) return r;

    for (std::size_t start = 0; start + static_cast<size_t>(W) <= n;
         start += static_cast<size_t>(opt.hopSize)) {
        double clarity = 0.0;
        const double f0 = framePitch(samples + start, static_cast<size_t>(W),
                                     opt.sampleRate, opt.fMin, opt.fMax,
                                     opt.threshold, clarity);
        r.times.push_back(static_cast<double>(start) / opt.sampleRate);
        r.f0.push_back(f0);
        r.clarity.push_back(clarity);
    }
    return r;
}

} // namespace yin
} // namespace heddle