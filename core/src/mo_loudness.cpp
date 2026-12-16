#include "heddle/mo_loudness.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <stdexcept>

// C++17 has no std::numbers; the core builds at gnu++17.
constexpr double kPi = 3.14159265358979323846;

namespace heddle {
namespace mo {
namespace {

// R128 K-weighting corner parameters (ITU-R BS.1770-4). The shelf uses a
// first-order bilinear-transform section derived from scratch (below) -
// exact 0 dB at DC, +G at Nyquist, monotone in between; the perceptual
// intent of the K-weighting curve for relative loudness of percussive
// material, without a memorized second-order coefficient topology.
constexpr double kShelfGainDb = 3.9998438034419917;
constexpr double kShelfF0    = 1681.9744509555319;
constexpr double kHpfF0      = 38.13547087613982;

struct Biquad {
    // a0-normalized direct form I; b2/a2 stay 0 for first-order sections.
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};

// First-order high shelf: analog H(s) = G*(s+wz)/(s+wp), wz = 2*pi*f0,
// wp = G*wz  =>  H(0) = 1, H(inf) = G. BLT s = c*(z-1)/(z+1) with c = 2*fs
// (f0 << fs/2, so tan compression is < 0.5% here):
//   num = G*((c+wz) z + (wz-c)) / (z+1);  den = ((c+wp) z + (wp-c)) / (z+1)
// Exact at DC and Nyquist by algebra (test-pinned).
Biquad shelfCoeffs(double fs, double gainDb, double f0) {
    const double G = std::pow(10.0, gainDb / 20.0);
    const double c = 2.0 * fs;
    const double wz = 2.0 * kPi * f0;
    const double wp = G * wz;
    const double a0 = c + wp;
    Biquad b;
    b.b0 = G * (c + wz) / a0;
    b.b1 = G * (wz - c) / a0;
    b.a1 = (wp - c) / a0;
    return b;
}

// Audio-EQ-Cookbook high-pass (Butterworth at Q = 1/sqrt(2)).
Biquad hpfCoeffs(double fs, double f0) {
    const double w0 = 2.0 * kPi * f0 / fs;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * 0.7071067811865476);
    const double a0 = 1.0 + alpha;
    Biquad b;
    b.b0 = (1.0 + cw) / 2.0 / a0;
    b.b1 = -(1.0 + cw) / a0;
    b.b2 = (1.0 + cw) / 2.0 / a0;
    b.a1 = -2.0 * cw / a0;
    b.a2 = (1.0 - alpha) / a0;
    return b;
}

// |H(e^jw)| in dB for one biquad (a0-normalized coefficients).
double biquadResponseDb(const Biquad& b, double freqHz, double fs) {
    const double w = 2.0 * kPi * freqHz / fs;
    const std::complex<double> z = std::polar(1.0, w);
    const std::complex<double> num = b.b0 + b.b1 * z + b.b2 * z * z;
    const std::complex<double> den = 1.0 + b.a1 * z + b.a2 * z * z;
    return 20.0 * std::log10(std::abs(num) / std::abs(den));
}

std::vector<float> applyBiquad(const std::vector<float>& x, const Biquad& b) {
    std::vector<float> y(x.size(), 0.f);
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double v = static_cast<double>(x[i]);
        const double out = b.b0 * v + b.b1 * x1 + b.b2 * x2 - b.a1 * y1 - b.a2 * y2;
        x2 = x1; x1 = v; y2 = y1; y1 = out;
        y[i] = static_cast<float>(out);
    }
    return y;
}

} // namespace

double kWeightResponseDb(double freqHz, double sampleRate) {
    if (!(freqHz > 0.0) || !(sampleRate > 0.0))
        throw std::invalid_argument("kWeightResponseDb: freq/rate must be > 0");
    const Biquad shelf = shelfCoeffs(sampleRate, kShelfGainDb, kShelfF0);
    const Biquad hpf = hpfCoeffs(sampleRate, kHpfF0);
    return biquadResponseDb(shelf, freqHz, sampleRate)
         + biquadResponseDb(hpf, freqHz, sampleRate);
}

double kWeightedLoudness(const std::vector<float>& x, int sampleRate) {
    if (sampleRate <= 0)
        throw std::invalid_argument("kWeightedLoudness: sampleRate must be > 0");
    if (x.empty()) return -240.0;
    const Biquad shelf = shelfCoeffs(sampleRate, kShelfGainDb, kShelfF0);
    const Biquad hpf = hpfCoeffs(sampleRate, kHpfF0);
    const std::vector<float> w = applyBiquad(applyBiquad(x, shelf), hpf);
    double sum = 0.0;
    for (float v : w) sum += static_cast<double>(v) * v;
    const double mean = sum / static_cast<double>(w.size());
    if (mean <= 1e-12) return -240.0;   // digital silence floor
    return -0.691 + 10.0 * std::log10(mean);
}

std::vector<float> normalizeKWeighted(const std::vector<float>& x,
                                      double targetLKFS, int sampleRate) {
    const double cur = kWeightedLoudness(x, sampleRate);
    if (x.empty() || cur <= -239.0) return x;   // nothing to gain
    const double dbGain = targetLKFS - cur;
    const double lin = std::pow(10.0, dbGain / 20.0);
    std::vector<float> y(x.size());
    for (size_t i = 0; i < x.size(); ++i)
        y[i] = static_cast<float>(static_cast<double>(x[i]) * lin);
    return y;
}

} // namespace mo
} // namespace heddle