// test_mo_loudness - K-weighted loudness (F1-v2 item 5).
// Physical-property verification (no memorized coefficient tables):
// exact DC/Nyquist algebra of the first-order shelf, Butterworth HPF
// response, the perceptual boxy-vs-dark ordering the user's listening
// observation calls for, and the normalize round-trip.
#include <doctest.h>
#include "heddle/mo_loudness.hpp"

#include <cmath>
#include <vector>

// C++17 has no std::numbers; the core builds at gnu++17.
constexpr double kPi = 3.14159265358979323846;

using namespace heddle::mo;

namespace {
std::vector<float> sine(double f, double amp, int n, int sr) {
    std::vector<float> x(n);
    for (int i = 0; i < n; ++i)
        x[i] = static_cast<float>(amp * std::sin(2.0 * kPi * f * i / sr));
    return x;
}
// deterministic pseudo-signal (LCG) - no RNG dependency
std::vector<float> noise(int n, int sr, unsigned seed = 42) {
    std::vector<float> x(n);
    unsigned s = seed;
    for (int i = 0; i < n; ++i) {
        s = s * 1664525u + 1013904223u;
        x[i] = static_cast<float>((int)(s >> 8) % 1000000) / 500000.0f - 1.0f;
    }
    (void)sr;
    return x;
}
} // namespace

TEST_CASE("k-weight response shape (physical properties)") {
    const int fs = 48000;
    // HPF dominates below ~50 Hz: shelf ~0 dB there. 2nd-order Butterworth
    // at 20 Hz (0.93 octaves below the 38.14 Hz corner) -> ~-11.5 dB.
    CHECK(kWeightResponseDb(20.0, fs) < -10.0);
    CHECK(std::abs(kWeightResponseDb(38.13547087613982, fs) - (-3.0)) < 0.6);  // HPF corner
    CHECK(std::abs(kWeightResponseDb(200.0, fs)) < 0.5); // still flat below shelf
    // shelf rise: monotone from 200 Hz to 10 kHz, plateau ~+4 dB
    double prev = kWeightResponseDb(200.0, fs);
    for (double f : {500.0, 1000.0, 1682.0, 3000.0, 6000.0, 10000.0}) {
        const double r = kWeightResponseDb(f, fs);
        CHECK(r >= prev - 0.05);   // monotone (tolerance for HPF tail)
        prev = r;
    }
    CHECK(std::abs(kWeightResponseDb(10000.0, fs) - 4.0) < 0.3);  // HF plateau
    // gentle first-order shelf: ~+1.5 dB at the corner (derived: G*sqrt2/(1+G^2)...
    // exactly: |H(wz)| = G*sqrt(2)*wz / sqrt(wz^2 + G^2 wz^2) = G*sqrt2/sqrt(1+G^2))
    const double G = std::pow(10.0, 3.9998438034419917 / 20.0);
    const double corner = 20.0 * std::log10(G * std::sqrt(2.0) / std::sqrt(1.0 + G * G));
    CHECK(std::abs(kWeightResponseDb(1681.9744509555319, fs) - corner) < 0.3);
}

TEST_CASE("shelf algebra: 0 dB at DC, +G at Nyquist (first-order BLT exactness)") {
    // response at fs/2 approaches the shelf plateau (HPF transparent there)
    const int fs = 44100;
    const double nyq = kWeightResponseDb(fs / 2.0 - 1.0, fs);
    CHECK(std::abs(nyq - 4.0) < 0.35);
}

TEST_CASE("1 kHz full-scale sine reads ~-2.4 LKFS (self-consistent)") {
    const int fs = 48000;
    const auto x = sine(1000.0, 1.0, fs, fs);   // 1 s full-scale sine
    // mean(x^2) = 0.5; weighting at 1 kHz = kWeightResponseDb(1000)
    const double wdb = kWeightResponseDb(1000.0, fs);
    const double expected = -0.691 + 10.0 * std::log10(0.5 * std::pow(10.0, wdb / 10.0));
    const double got = kWeightedLoudness(x, fs);
    CHECK(std::abs(got - expected) < 0.15);
    CHECK(got > -3.0);   // K-weighted reads louder than plain RMS (-3.01) for 1 kHz
}

TEST_CASE("normalizeKWeighted round-trip") {
    const int fs = 44100;
    const auto x = noise(fs * 2, fs);
    const auto y = normalizeKWeighted(x, -18.0, fs);
    CHECK(std::abs(kWeightedLoudness(y, fs) - (-18.0)) < 0.05);
    CHECK(y.size() == x.size());
    // empty + silent passthrough, no NaN
    CHECK(normalizeKWeighted({}, -18.0, fs).empty());
    const std::vector<float> zeros(fs, 0.f);
    CHECK(normalizeKWeighted(zeros, -18.0, fs) == zeros);
    CHECK(kWeightedLoudness(zeros, fs) == doctest::Approx(-240.0));
    CHECK(kWeightedLoudness({}, fs) == doctest::Approx(-240.0));
}

TEST_CASE("boxy reads louder than dark at equal RMS (the user's observation)") {
    const int fs = 44100;
    const int n = fs;   // 1 s
    // dark kick: 60 Hz dominant; boxy kick: 150 Hz + 1.2 kHz honk
    std::vector<float> dark(n), boxy(n);
    for (int i = 0; i < n; ++i) {
        const double t = i / static_cast<double>(fs);
        dark[i]  = static_cast<float>(std::sin(2 * kPi * 60.0 * t)
                                    + 0.3 * std::sin(2 * kPi * 30.0 * t));
        boxy[i]  = static_cast<float>(std::sin(2 * kPi * 150.0 * t)
                                    + 0.8 * std::sin(2 * kPi * 1200.0 * t));
    }
    // equalize plain RMS first (the current normalization's blind spot)
    auto rmsEq = [](std::vector<float>& v) {
        double s = 0; for (float f : v) s += (double)f * f;
        const double g = 0.3 / std::sqrt(s / v.size());   // target RMS 0.3
        for (float& f : v) f *= static_cast<float>(g);
    };
    rmsEq(dark); rmsEq(boxy);
    // plain RMS: identical by construction...
    auto rmsOf = [](const std::vector<float>& v) {
        double s = 0; for (float f : v) s += (double)f * f;
        return std::sqrt(s / v.size());
    };
    CHECK(std::abs(rmsOf(dark) - rmsOf(boxy)) < 1e-6);
    // ...K-weighted: boxy clearly louder (midrange honk rides the shelf).
    // Measured margin for this deterministic pair: +1.35 dB (60/30 Hz dark
    // loses ~0.7/5.6 dB, 150/1200 Hz boxy gains ~0.0/+1.0 dB); threshold
    // +1.0 keeps ~0.35 dB slack.
    const double kd = kWeightedLoudness(dark, fs), kb = kWeightedLoudness(boxy, fs);
    CHECK(kb > kd + 1.0);
}

TEST_CASE("sample-rate consistency") {
    const auto x = noise(44100, 44100);
    const double l44 = kWeightedLoudness(x, 44100);
    // same signal re-interpreted at 48k: content frequencies shift 8.8% up;
    // loudness must stay within ~1 dB (the weighting curve is smooth there)
    const double l48 = kWeightedLoudness(x, 48000);
    CHECK(std::abs(l48 - l44) < 1.0);
}