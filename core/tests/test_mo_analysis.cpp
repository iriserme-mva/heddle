// F1 analysis core tests (match-family foundation; docs/MATCH_FAMILY.md R7).
// Deterministic: seeded RNG + synthetic signals; tolerance-based assertions.
#include "heddle/mo_analysis.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numeric>
#include <random>
#include <stdexcept>
#include <vector>

namespace mo = heddle::mo;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kFs = 44100.0;

std::vector<float> sine(double freqHz, size_t n, double amp = 0.5) {
    std::vector<float> x(n);
    for (size_t i = 0; i < n; ++i)
        x[i] = static_cast<float>(amp * std::sin(2.0 * kPi * freqHz * double(i) / kFs));
    return x;
}

std::vector<float> noise(size_t n, unsigned seed = 42) {
    std::mt19937 g(seed);
    std::uniform_real_distribution<float> d(-1.0f, 1.0f);
    std::vector<float> x(n);
    for (auto& v : x) v = d(g);
    return x;
}

double rmsDbOf(const std::vector<float>& x) {
    if (x.empty()) return -240.0;
    double s = 0;
    for (float v : x) s += double(v) * v;
    const double rms = std::sqrt(s / x.size());
    return rms > 1e-9 ? 20.0 * std::log10(rms) : -240.0;
}

int bandContaining(double f, const mo::SpectrumConfig& cfg) {
    if (f <= cfg.fMin) return 0;
    const double t = std::log(f / cfg.fMin) / std::log(cfg.fMax / cfg.fMin);
    const long k = static_cast<long>(t * cfg.bands);
    return static_cast<int>(std::min(std::max(k, 0L), static_cast<long>(cfg.bands - 1)));
}

} // namespace

TEST_CASE("mo::fft: Parseval energy conservation") {
    const auto x = noise(1024, 1);
    double e1 = 0;
    for (float v : x) e1 += double(v) * v;
    std::vector<std::complex<double>> buf(x.begin(), x.end());
    const auto X = mo::fft(std::move(buf));
    double e2 = 0;
    for (const auto& c : X) e2 += std::norm(c);
    e2 /= 1024.0;
    REQUIRE(e1 > 0);
    CHECK(std::fabs(e2 - e1) / e1 < 1e-9);
}

TEST_CASE("mo::fft: integer-cycle sine peaks at its bin") {
    constexpr int n = 4096;
    constexpr int k0 = 93;
    const double f = k0 * kFs / n; // exactly k0 cycles per window
    const auto x = sine(f, n, 1.0);
    std::vector<std::complex<double>> buf(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) buf[static_cast<size_t>(i)] = {double(x[static_cast<size_t>(i)]), 0.0};
    const auto X = mo::fft(std::move(buf));
    int argmax = 0;
    double best = -1.0;
    for (int k = 0; k <= n / 2; ++k) {
        const double m = std::abs(X[static_cast<size_t>(k)]);
        if (m > best) { best = m; argmax = k; }
    }
    CHECK(argmax == k0);
    CHECK(best > 1000.0 * std::abs(X[5]));
}

TEST_CASE("mo::hannWindow: zero at edges, one at center") {
    const auto w = mo::hannWindow(8);
    REQUIRE(w.size() == 8u);
    CHECK(w[0] < 1e-12);
    CHECK(std::fabs(w[4] - 1.0) < 1e-12);
    CHECK(w[7] > 0.0);
    CHECK(w[7] < 0.15);
}

TEST_CASE("mo::bandSpectrum: white noise is ~flat across log bands") {
    mo::SpectrumConfig cfg;
    cfg.fftSize = 8192;
    cfg.bands = 12;
    cfg.fMin = 30.0;
    cfg.fMax = 16000.0;
    const auto x = noise(32 * 8192, 7);
    const auto sp = mo::bandSpectrum(x, cfg);
    REQUIRE(sp.size() == 12u);
    const double mn = *std::min_element(sp.begin(), sp.end());
    const double mx = *std::max_element(sp.begin(), sp.end());
    CHECK(mx - mn < 2.5);
}

TEST_CASE("mo::bandSpectrum: a tone lands in its band; far bands attenuated") {
    mo::SpectrumConfig cfg; // default: 4096, 24 bands, 20..20k
    const auto x = sine(1000.0, 8192 * 4, 0.5);
    const auto sp = mo::bandSpectrum(x, cfg);
    REQUIRE(sp.size() == 24u);
    const int pk = bandContaining(1000.0, cfg);
    REQUIRE(pk == 13);
    int argmax = 0;
    double best = -1e300;
    for (size_t i = 0; i < sp.size(); ++i)
        if (sp[i] > best) { best = sp[i]; argmax = static_cast<int>(i); }
    CHECK(argmax == pk);
    const int low = bandContaining(100.0, cfg);
    const int high = bandContaining(8000.0, cfg);
    CHECK(sp[static_cast<size_t>(pk)] - sp[static_cast<size_t>(low)] > 20.0);
    CHECK(sp[static_cast<size_t>(pk)] - sp[static_cast<size_t>(high)] > 20.0);
}

TEST_CASE("mo::bandSpectrum: invalid config throws") {
    mo::SpectrumConfig bad;
    bad.fftSize = 1000; // not a power of two
    CHECK_THROWS_AS(mo::bandSpectrum(sine(1000.0, 4096), bad), std::invalid_argument);
    mo::SpectrumConfig bad2;
    bad2.fMin = 20000.0;
    bad2.fMax = 100.0; // fMax <= fMin
    CHECK_THROWS_AS(mo::bandSpectrum(sine(1000.0, 4096), bad2), std::invalid_argument);
}

TEST_CASE("mo::normalizeRms: hits target, preserves shape") {
    const auto x = noise(4096, 3);
    const auto y = mo::normalizeRms(x, -20.0);
    REQUIRE(y.size() == x.size());
    CHECK(rmsDbOf(y) > -20.05);
    CHECK(rmsDbOf(y) < -19.95);
    size_t m = 0;
    double bv = -2.0;
    for (size_t i = 0; i < x.size(); ++i)
        if (double(x[i]) > bv) { bv = double(x[i]); m = i; }
    size_t my = 0;
    double bvy = -2.0;
    for (size_t i = 0; i < y.size(); ++i)
        if (double(y[i]) > bvy) { bvy = double(y[i]); my = i; }
    CHECK(m == my);
    const double scale = double(y[m]) / double(x[m]);
    CHECK(std::fabs(scale) > 0.0);
    for (size_t i = 0; i < x.size(); i += 97)
        CHECK(std::fabs(double(y[i]) - double(x[i]) * scale) < 1e-4);
    CHECK(mo::normalizeRms({}, -20.0).empty());
}

TEST_CASE("mo::spectralDistance: metric properties") {
    std::mt19937 g(5);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    auto rnd = [&]() {
        std::vector<double> v(24);
        for (auto& d : v) d = u(g);
        return v;
    };
    const auto a = rnd(), b = rnd(), c = rnd();
    CHECK(mo::spectralDistance(a, a) < 1e-12);
    CHECK(mo::spectralDistance(a, b) == mo::spectralDistance(b, a));
    CHECK(mo::spectralDistance(a, c) <= mo::spectralDistance(a, b) + mo::spectralDistance(b, c) + 1e-12);
    CHECK_THROWS_AS(mo::spectralDistance(a, std::vector<double>(5)), std::invalid_argument);
}

TEST_CASE("mo::envelopeDistance / profileDistance: identities and contracts") {
    const std::vector<std::vector<double>> e1 = {{-10.0, -20.0}, {-12.0, -18.0}, {-11.0, -19.0}};
    CHECK(mo::envelopeDistance(e1, e1) < 1e-12);
    // different frame counts: symmetric resample path, finite result
    const std::vector<std::vector<double>> e2 = {{-10.0, -20.0}, {-11.0, -19.0}};
    const double d = mo::envelopeDistance(e1, e2);
    CHECK(std::isfinite(d));
    CHECK(d >= 0.0);
    CHECK(mo::envelopeDistance(e1, e2) == mo::envelopeDistance(e2, e1));
    CHECK(mo::envelopeDistance({}, {}) < 1e-12);
    CHECK_THROWS_AS(mo::envelopeDistance(e1, std::vector<std::vector<double>>{{1.0}}), std::invalid_argument);

    mo::LevelProfile pa;
    pa.levelCentersDb = {-20.0, -10.0};
    pa.gainsDb = {{1.0, 2.0}, {3.0, 4.0}};
    const mo::LevelProfile pb = pa;
    CHECK(mo::profileDistance(pa, pb) < 1e-12);
    mo::LevelProfile pc;
    pc.levelCentersDb = {-19.0, -10.0}; // centers differ -> invalid
    pc.gainsDb = {{1.0, 2.0}, {3.0, 4.0}};
    CHECK_THROWS_AS(mo::profileDistance(pa, pc), std::invalid_argument);
}

TEST_CASE("mo::bandEnvelopes: constant tone flat; AM tone follows the modulation") {
    mo::SpectrumConfig cfg; // default 4096
    const auto flat = sine(1000.0, static_cast<size_t>(kFs), 0.5);
    const auto env = mo::bandEnvelopes(flat, cfg);
    REQUIRE(!env.empty());
    REQUIRE(env[0].size() == 24u);
    const int pk = bandContaining(1000.0, cfg);
    double mn = 1e300, mx = -1e300;
    for (size_t f = 2; f + 2 < env.size(); ++f) { // skip zero-padded edge frames
        mn = std::min(mn, env[f][static_cast<size_t>(pk)]);
        mx = std::max(mx, env[f][static_cast<size_t>(pk)]);
    }
    CHECK(mx - mn < 0.5);

    // 100%-depth 5 Hz AM on the same tone
    const size_t n = static_cast<size_t>(kFs);
    std::vector<float> am(n);
    for (size_t i = 0; i < n; ++i) {
        const double t = double(i) / kFs;
        am[i] = static_cast<float>(0.5 * (1.0 + std::sin(2.0 * kPi * 5.0 * t)) *
                                   std::sin(2.0 * kPi * 1000.0 * t));
    }
    const auto env2 = mo::bandEnvelopes(am, cfg);
    REQUIRE(env2.size() == env.size()); // same framing
    std::vector<double> vals;
    for (size_t f = 2; f + 2 < env2.size(); ++f)
        vals.push_back(env2[f][static_cast<size_t>(pk)]);
    REQUIRE(vals.size() >= 10u);
    std::sort(vals.begin(), vals.end());
    const size_t k = vals.size() / 5;
    double bot = 0, top = 0;
    for (size_t i = 0; i < k; ++i) { bot += vals[i]; top += vals[vals.size() - 1 - i]; }
    bot /= double(k);
    top /= double(k);
    CHECK(top - bot > 6.0);
}

TEST_CASE("mo::gainProfiles: uniform 2x gain reads +6 dB everywhere") {
    mo::SpectrumConfig cfg;
    const auto in = noise(44100, 11);
    std::vector<float> out(in.size());
    for (size_t i = 0; i < in.size(); ++i) out[i] = in[i] * 2.0f;
    const auto p = mo::gainProfiles(in, out, cfg, 4);
    REQUIRE(p.levelCentersDb.size() == 4u);
    REQUIRE(p.gainsDb.size() == 4u);
    REQUIRE(p.gainsDb[0].size() == 24u);
    for (int g = 0; g < 4; ++g)
        for (int b = 0; b < 24; ++b)
            CHECK(std::fabs(p.gainsDb[static_cast<size_t>(g)][static_cast<size_t>(b)] - 6.0206) < 0.5);
}

TEST_CASE("mo::gainProfiles: a band-specific boost stays in its band") {
    mo::SpectrumConfig cfg;
    const size_t n = static_cast<size_t>(kFs);
    std::vector<float> in(n), out(n);
    for (size_t i = 0; i < n; ++i) {
        const double t = double(i) / kFs;
        const double lo = std::sin(2.0 * kPi * 100.0 * t);
        const double hi = std::sin(2.0 * kPi * 5000.0 * t);
        in[i] = static_cast<float>(0.25 * lo + 0.25 * hi);
        out[i] = static_cast<float>(0.5 * lo + 0.25 * hi); // only the 100 Hz part doubled
    }
    const auto p = mo::gainProfiles(in, out, cfg, 2);
    REQUIRE(p.gainsDb.size() == 2u);
    const int lo = bandContaining(100.0, cfg);
    const int hi = bandContaining(5000.0, cfg);
    for (int g = 0; g < 2; ++g) {
        CHECK(std::fabs(p.gainsDb[static_cast<size_t>(g)][static_cast<size_t>(lo)] - 6.0206) < 1.0);
        CHECK(std::fabs(p.gainsDb[static_cast<size_t>(g)][static_cast<size_t>(hi)]) < 1.0);
    }
    CHECK_THROWS_AS(mo::gainProfiles(std::vector<float>(100), std::vector<float>(101), cfg, 4),
                    std::invalid_argument);
}

// --- F1-v2 features (tasks/00035: onset-aligned pooled spectrum, envelope
// summary, inter-band coherence - the position-artifact + dynamics-blindness
// + phase-blindness fixes) ------------------------------------------------------

namespace {
// Deterministic kick surrogate: 100 Hz sine, exponential decay (tau),
// 250 ms long, starting at startMs inside a mostly-silent file.
std::vector<float> kickLike(double startMs, double tauMs = 60.0, int totalMs = 600) {
    const int n = static_cast<int>(kFs * totalMs / 1000.0);
    std::vector<float> x(static_cast<size_t>(n), 0.0f);
    const int s0 = static_cast<int>(kFs * startMs / 1000.0);
    const int len = static_cast<int>(kFs * 250.0 / 1000.0);
    for (int i = 0; i < len && s0 + i < n; ++i) {
        const double t = static_cast<double>(i) / kFs;
        x[static_cast<size_t>(s0 + i)] = static_cast<float>(
            std::exp(-t / (tauMs / 1000.0)) * std::sin(2.0 * kPi * 100.0 * t));
    }
    return x;
}
// The v2 assembly path (what match.cpp will do per file): onset-align the
// slice (transient at a fixed relative position, zero-padded front), then
// re-frame.
std::vector<std::vector<double>> onsetAlignedEnvelopes(const std::vector<float>& x,
                                                       const mo::SpectrumConfig& cfg) {
    const auto env0 = mo::bandEnvelopes(x, cfg);
    return mo::bandEnvelopes(mo::onsetAlignedSlice(x, env0, cfg.fftSize), cfg);
}
} // namespace

TEST_CASE("F1-v2: onset detection + aligned slice") {
    mo::SpectrumConfig cfg; cfg.sampleRate = kFs;
    const auto x = kickLike(100.0);
    const auto env = mo::bandEnvelopes(x, cfg);
    const int o = mo::detectOnsetFrame(env);
    const int expected = static_cast<int>(kFs * 100.0 / 1000.0) / (cfg.fftSize / 2);
    CHECK(std::abs(o - expected) <= 2);   // frames overlap: +/-1 frame ok
    // The aligned slice puts the loudest sample (the transient attack) at
    // exactly fftSize/4 into the output.
    auto argmaxOf = [](const std::vector<float>& v, size_t limit) {
        int64_t am = 0; double bv = -1.0;
        for (size_t i = 0; i < std::min(limit, v.size()); ++i) {
            const double a = std::fabs(double(v[i]));
            if (a > bv) { bv = a; am = static_cast<int64_t>(i); }
        }
        return am;
    };
    const auto xs = mo::onsetAlignedSlice(x, env, cfg.fftSize);
    CHECK(std::abs(argmaxOf(xs, 2 * cfg.fftSize) - cfg.fftSize / 4) <= 4);
    // Alignment position-invariance: bursts at 100 vs 125 ms land at the
    // same relative position.
    const auto x2 = kickLike(125.0);
    const auto xs2 = mo::onsetAlignedSlice(x2, mo::bandEnvelopes(x2, cfg), cfg.fftSize);
    CHECK(std::abs(argmaxOf(xs2, 2 * cfg.fftSize) - argmaxOf(xs, 2 * cfg.fftSize)) <= 3);
    CHECK(mo::detectOnsetFrame({}) == 0);
    const std::vector<float> zeros(static_cast<size_t>(kFs / 2), 0.0f);
    CHECK(mo::detectOnsetFrame(mo::bandEnvelopes(zeros, cfg)) == 0);
    CHECK(mo::onsetAlignedSlice({}, env, cfg.fftSize).empty());
}

TEST_CASE("F1-v2: pooled spectrum position-invariant where the v0 mean is not") {
    mo::SpectrumConfig cfg; cfg.sampleRate = kFs;
    // Click-like 8 ms burst near the file head: 2 ms vs 27 ms offset. The
    // v0 whole-window mean sees the Hann-taper difference (edge frame);
    // onset-aligned + sliced pooling sees the same relative event.
    const auto makeClick = [&](double startMs) {
        const int n = static_cast<int>(kFs * 600 / 1000.0);
        std::vector<float> x(static_cast<size_t>(n), 0.0f);
        const int s0 = static_cast<int>(kFs * startMs / 1000.0);
        const int len = static_cast<int>(kFs * 8.0 / 1000.0);
        for (int i = 0; i < len && s0 + i < n; ++i) {
            const double t = static_cast<double>(i) / kFs;
            x[static_cast<size_t>(s0 + i)] = static_cast<float>(
                std::exp(-t / 0.004) * std::sin(2.0 * kPi * 800.0 * t));
        }
        return x;
    };
    const auto x1 = makeClick(2.0), x2 = makeClick(27.0);
    const double v0 = mo::spectralDistance(mo::bandSpectrum(x1, cfg),
                                           mo::bandSpectrum(x2, cfg));
    const auto p1 = mo::pooledSpectrum(onsetAlignedEnvelopes(x1, cfg), 0, 0);
    const auto p2 = mo::pooledSpectrum(onsetAlignedEnvelopes(x2, cfg), 0, 0);
    REQUIRE(p1.size() == p2.size());
    double worst = 0.0;
    for (size_t i = 0; i < p1.size(); ++i)
        worst = std::max(worst, std::fabs(p1[i] - p2[i]));
    INFO("v0 whole-window mean distance: " << v0 << " | v2 pooled worst dim: " << worst);
    CHECK(v0 > 3.0);        // the artifact is real for the v0 mean
    CHECK(worst < v0);      // v2 strictly more position-robust
    CHECK(worst < 6.0);     // and within a few dB
}

TEST_CASE("F1-v2: envelopeSummary recovers a known attack/decay") {
    mo::SpectrumConfig cfg; cfg.sampleRate = kFs;
    // Burst at 100 ms (leading silence -> clean onset): 150 ms linear rise,
    // then exponential decay tau = 80 ms. 440 Hz carrier.
    const int n = static_cast<int>(kFs * 800 / 1000.0);
    std::vector<float> x(static_cast<size_t>(n), 0.0f);
    for (int i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kFs;
        if (t < 0.1) continue;
        const double u = t - 0.1;
        const double a = (u < 0.15) ? u / 0.15 : std::exp(-(u - 0.15) / 0.080);
        x[static_cast<size_t>(i)] = static_cast<float>(
            0.5 * a * std::sin(2.0 * kPi * 440.0 * t));
    }
    const auto env = mo::bandEnvelopes(x, cfg);
    const double frameMs = 500.0 * cfg.fftSize / kFs;   // ~46.4 ms
    const int onset = mo::detectOnsetFrame(env);
    const auto s = mo::envelopeSummary(env, onset, 0, frameMs);
    REQUIRE(s.size() == 3u * cfg.bands);
    const int b = bandContaining(440.0, cfg);
    INFO("onset frame " << onset << " | attack " << s[static_cast<size_t>(b)] * 100
                        << " ms | decay " << s[static_cast<size_t>(cfg.bands) + b] * 100
                        << " ms | crest " << s[static_cast<size_t>(2 * cfg.bands) + b] * 10
                        << " dB");
    // Attack: 150 ms rise, frame-quantized (~+/-46 ms)
    CHECK(s[static_cast<size_t>(b)] > 0.5);
    CHECK(s[static_cast<size_t>(b)] < 2.2);
    // Decay: 20 dB = 2.3*tau = 184 ms after the peak, frame-quantized
    CHECK(s[static_cast<size_t>(cfg.bands) + b] > 1.0);
    CHECK(s[static_cast<size_t>(cfg.bands) + b] < 3.4);
    CHECK(s[static_cast<size_t>(2 * cfg.bands) + b] > 0.3);   // crest positive
}

TEST_CASE("F1-v2: feature edge cases") {
    mo::SpectrumConfig cfg; cfg.sampleRate = kFs;
    CHECK(mo::pooledSpectrum({}, 0, 0).empty());
    CHECK(mo::envelopeSummary({}, 0, 0, 46.0).empty());
    const auto x = kickLike(100.0);
    const auto env = mo::bandEnvelopes(x, cfg);
    const auto p = mo::pooledSpectrum(env, static_cast<int>(env.size()) + 5, 0);
    CHECK(p.size() == 2 * cfg.bands);             // clamped window -> floor dims
    const auto e = mo::envelopeSummary(env, static_cast<int>(env.size()) + 5, 0, 46.0);
    CHECK(e.size() == 3 * cfg.bands);
    // Steady tone: median ~= max across frames in the tone's band
    std::vector<float> tone(static_cast<size_t>(kFs), 0.0f);
    for (size_t i = 0; i < tone.size(); ++i)
        tone[i] = static_cast<float>(0.2 * std::sin(2.0 * kPi * 440.0
                                                    * static_cast<double>(i) / kFs));
    const auto te = mo::bandEnvelopes(tone, cfg);
    const auto tp = mo::pooledSpectrum(te, 0, 0);
    REQUIRE(tp.size() == 2 * cfg.bands);
    const int bTone = bandContaining(440.0, cfg);
    INFO("tone band " << bTone << ": median " << tp[static_cast<size_t>(bTone)]
                      << " max " << tp[static_cast<size_t>(cfg.bands) + bTone]);
    CHECK(std::fabs(tp[static_cast<size_t>(bTone)]
                  - tp[static_cast<size_t>(cfg.bands) + bTone]) < 6.0);
    // diagnostic: which band (if any) shows the largest median/max gap
    double worst = 0.0;
    int worstB = -1;
    for (size_t b = 0; b < cfg.bands; ++b) {
        const double dd = std::fabs(tp[b] - tp[cfg.bands + b]);
        if (dd > worst) { worst = dd; worstB = static_cast<int>(b); }
    }
    INFO("worst band " << worstB << " median/max gap " << worst);
}

TEST_CASE("F1-v2 stereo: channelBalance equalizes, midSide decomposes") {
    const int64_t n = 1000;
    // stereo: L at ~0.4 RMS-amplitude, R at ~0.1 (imbalanced)
    std::vector<float> x(static_cast<size_t>(2 * n), 0.0f);
    for (int64_t i = 0; i < n; ++i) {
        x[static_cast<size_t>(i)] =
            static_cast<float>(0.4 * std::sin(2.0 * kPi * 440.0 * i / kFs));
        x[static_cast<size_t>(n + i)] =
            static_cast<float>(0.1 * std::sin(2.0 * kPi * 440.0 * i / kFs));
    }
    auto rmsCh = [&](const std::vector<float>& v, int c) {
        double s = 0.0;
        for (int64_t i = 0; i < n; ++i) {
            const double d = double(v[static_cast<size_t>(c * n + i)]);
            s += d * d;
        }
        return std::sqrt(s / double(n));
    };
    const auto y = mo::channelBalance(x, 2, n);
    CHECK(std::fabs(rmsCh(y, 0) - rmsCh(y, 1)) < 1e-4);   // equalized
    CHECK(std::fabs(rmsCh(y, 0)
                  - 0.5 * (rmsCh(x, 0) + rmsCh(x, 1))) < 1e-3);  // = the mean
    CHECK(mo::channelBalance(std::vector<float>(x.begin(), x.begin() + n), 1, n)
          == std::vector<float>(x.begin(), x.begin() + n));      // mono passthrough

    std::vector<float> mid, side;
    mo::midSide(x, 2, n, &mid, &side);
    REQUIRE(mid.size() == static_cast<size_t>(n));
    // L = 0.4s, R = 0.1s (same phase): mid = 0.25s, side = 0.15s
    double rm = 0.0, rs = 0.0;
    for (int64_t i = 0; i < n; ++i) {
        rm += double(mid[static_cast<size_t>(i)]) * mid[static_cast<size_t>(i)];
        rs += double(side[static_cast<size_t>(i)]) * side[static_cast<size_t>(i)];
    }
    rm = std::sqrt(rm / double(n));
    rs = std::sqrt(rs / double(n));
    CHECK(std::fabs(rs / rm - 0.15 / 0.25) < 0.02);
    // mono: mid = x, side = zeros
    const std::vector<float> mono(x.begin(), x.begin() + n);
    std::vector<float> m2, s2;
    mo::midSide(mono, 1, n, &m2, &s2);
    CHECK(m2 == mono);
    bool allZero = true;
    for (float v : s2) if (v != 0.0f) allZero = false;
    CHECK(allZero);
}

TEST_CASE("F1-v2 stereo: alignedSlicePair slices both channels at one offset") {
    mo::SpectrumConfig cfg; cfg.sampleRate = kFs;
    const int64_t n = kFs;   // 1 s
    // mid: burst at 200 ms; side: same burst 5 ms later (correlated content)
    std::vector<float> a(static_cast<size_t>(n), 0.0f), b(static_cast<size_t>(n), 0.0f);
    for (int64_t i = 0; i < n; ++i) {
        const double t = double(i) / kFs;
        const double ea = (t >= 0.2 && t < 0.4) ? std::exp(-(t - 0.2) / 0.05) : 0.0;
        const double eb = (t >= 0.205 && t < 0.4) ? std::exp(-(t - 0.205) / 0.05) : 0.0;
        a[static_cast<size_t>(i)] = float(ea * std::sin(2.0 * kPi * 300.0 * t));
        b[static_cast<size_t>(i)] = float(eb * std::sin(2.0 * kPi * 300.0 * t));
    }
    const auto envA = mo::bandEnvelopes(a, cfg);
    std::vector<float> oa, ob;
    mo::alignedSlicePair(a, b, envA, cfg.fftSize, &oa, &ob);
    REQUIRE(oa.size() == ob.size());
    auto argmax = [](const std::vector<float>& v) {
        int64_t am = 0; double bv = -1.0;
        for (size_t i = 0; i < v.size(); ++i) {
            const double d = std::fabs(double(v[i]));
            if (d > bv) { bv = d; am = static_cast<int64_t>(i); }
        }
        return am;
    };
    // mid's loudest lands at fftSize/4 by construction; the side burst starts
    // 5 ms later -> its loudest is ~220 samples after mid's
    CHECK(std::abs(argmax(oa) - cfg.fftSize / 4) <= 4);
    CHECK(std::abs(argmax(ob) - argmax(oa) - 220) <= 30);
    // outB null / size-mismatch handled
    std::vector<float> oc;
    mo::alignedSlicePair(a, std::vector<float>(), envA, cfg.fftSize, &oc, nullptr);
    CHECK(!oc.empty());
}

TEST_CASE("F1-v3: envelopeCoherence - same-band L vs R correlation") {
    const int frames = 40, bands = 4;
    auto toDb = [](double e) {
        return 10.0 * std::log10(std::max(e, 1e-24));   // no floor offset (bandEnvelopes domain)
    };
    std::vector<std::vector<double>> a(frames, std::vector<double>(bands, 0.0));
    std::vector<std::vector<double>> b(frames, std::vector<double>(bands, 0.0));
    for (int t = 0; t < frames; ++t) {
        // shared fluctuating energy in linear domain, ~1e-2 scale
        const double e = 0.01 * (1.0 + std::sin(2.0 * kPi * t / 10.0));
        a[t][0] = toDb(e);  b[t][0] = toDb(e);                 // identical -> +1
        const double eMirror = 2.0 * 0.01 - e;                 // linear mirror -> -1
        a[t][1] = toDb(e);  b[t][1] = toDb(eMirror);
        a[t][2] = toDb(e);  b[t][2] = toDb(0.01);              // constant -> 0
        a[t][3] = toDb(e);                                     // pseudo-noise B
        b[t][3] = toDb(0.005 + 0.001 * ((t * 7919) % 13));
    }
    const auto c = mo::envelopeCoherence(a, b);
    REQUIRE(c.size() == 4u);
    CHECK(std::fabs(c[0] - 1.0) < 1e-6);
    CHECK(std::fabs(c[1] + 1.0) < 1e-6);
    CHECK(std::fabs(c[2]) < 1e-12);
    CHECK(std::fabs(c[3]) < 0.5);   // near-uncorrelated
    // shape contracts
    CHECK(mo::envelopeCoherence(a, {}).empty());
    CHECK(mo::envelopeCoherence({}, a).empty());
    std::vector<std::vector<double>> ragged = {{0.0, 1.0}, {0.0}};
    CHECK(mo::envelopeCoherence(ragged, a).empty());
}

TEST_CASE("F1-v3: msBalanceTrajectory - width level + consistency") {
    const int fs = 48000;
    const int n = fs;   // 1 s
    std::vector<float> mid(static_cast<size_t>(n), 0.0f), side(static_cast<size_t>(n), 0.0f);
    for (int i = 0; i < n; ++i) {
        mid[static_cast<size_t>(i)] = float(0.3 * std::sin(2.0 * kPi * 440.0 * i / fs));
        side[static_cast<size_t>(i)] = float(0.15 * std::sin(2.0 * kPi * 440.0 * i / fs));
    }
    // constant ratio 0.5 -> mean 0.5, std ~ 0
    const auto t1 = mo::msBalanceTrajectory(mid, side, fs);
    REQUIRE(t1.size() == 2u);
    CHECK(std::fabs(t1[0] - 0.5) < 0.02);
    CHECK(t1[1] < 0.02);
    // ramping width: side = mid * (0.1 + 0.8*t) -> low consistency
    std::vector<float> side2(static_cast<size_t>(n), 0.0f);
    for (int i = 0; i < n; ++i)
        side2[static_cast<size_t>(i)] =
            float(mid[static_cast<size_t>(i)] * (0.1 + 0.8 * double(i) / n));
    const auto t2 = mo::msBalanceTrajectory(mid, side2, fs);
    CHECK(t2[1] > 0.1);
    CHECK(t2[0] > 0.3);
    // degenerate: too short / mismatch -> {0,0}
    const auto t3 = mo::msBalanceTrajectory(std::vector<float>(100, 0.0f),
                                            std::vector<float>(100, 0.0f), fs);
    CHECK(t3[0] == 0.0);
    CHECK(t3[1] == 0.0);
    const auto t4 = mo::msBalanceTrajectory(mid, std::vector<float>(n, 0.0f), fs, 400);
    CHECK(t4[0] == 0.0);   // silent side -> mean 0 is still a valid ratio 0
}

TEST_CASE("F1-v3: fluxAndCentroidStats - spectral change + centroid moments") {
    mo::SpectrumConfig cfg; cfg.sampleRate = 44100; cfg.bands = 8;
    cfg.fMin = 100.0; cfg.fMax = 8000.0;
    // (a) steady flat envelope -> zero flux, zero-spread centroid
    std::vector<std::vector<double>> flat(20, std::vector<double>(8, -30.0));
    const auto s1 = mo::fluxAndCentroidStats(flat, cfg);
    REQUIRE(s1.size() == 6u);
    CHECK(std::fabs(s1[0]) < 1e-9);   // flux mean
    CHECK(std::fabs(s1[1]) < 1e-9);   // flux std
    CHECK(s1[3] < 1e-6);              // centroid std ~ 0
    CHECK(s1[4] == 0.0);              // skew degenerate
    CHECK(s1[5] == 0.0);              // kurtosis degenerate
    CHECK(s1[2] > 100.0);             // centroid inside [fMin, fMax]
    CHECK(s1[2] < 8000.0);
    // (b) a hot band migrating low->high: strong flux, wide centroid spread
    std::vector<std::vector<double>> bright(20, std::vector<double>(8, -60.0));
    for (int t = 0; t < 20; ++t) {
        const int shift = t * 7 / 19;   // 0..7
        bright[static_cast<size_t>(t)][static_cast<size_t>(std::min(7, shift))] = -10.0;
    }
    const auto s2 = mo::fluxAndCentroidStats(bright, cfg);
    CHECK(s2[0] > 0.1);                // large frame-to-frame change
    CHECK(s2[3] > 500.0);              // centroid migrated across bands
    CHECK(s2[5] > 1.0);                // beta2 of a near-uniform walk
    CHECK(std::isfinite(s2[4]));
    // (c) degenerate shapes
    CHECK(mo::fluxAndCentroidStats({}, cfg).empty());
    std::vector<std::vector<double>> ragged = {{-30.0, -30.0}, {-30.0}};
    CHECK(mo::fluxAndCentroidStats(ragged, cfg).empty());
}

TEST_CASE("F1-v3: modulationSpectrum - movement bands") {
    const double frameMs = 50.0;   // envelope rate 20 Hz
    // (a) constant envelope -> all zeros (z-score neutral)
    const std::vector<std::vector<double>> flat(32, std::vector<double>(4, -30.0));
    const auto m0 = mo::modulationSpectrum(flat, frameMs);
    REQUIRE(m0.size() == 5u);
    for (double v : m0) CHECK(v == 0.0);
    // (b) coherent 5-cycle wobble at 3.125 Hz (bin-exact at 32 frames /
    // 50 ms) -> the 2-6 Hz band dominates. NOTE: the wobble is built in the
    // LINEAR energy domain - oscillating the dB level would make the linear
    // energy exponential (harmonic-rich), bleeding power into 6-16 Hz
    // (measured: only 46% in-band for the dB-domain variant).
    std::vector<std::vector<double>> wob(32, std::vector<double>(4, -240.0));
    for (int t = 0; t < 32; ++t) {
        const double lin = 1.0 + 0.5 * std::sin(2.0 * kPi * 3.125 * t * frameMs / 1000.0);
        wob[static_cast<size_t>(t)][0] = 10.0 * std::log10(lin);
    }
    const auto m1 = mo::modulationSpectrum(wob, frameMs);
    CHECK(m1[2] > 0.8);
    double sum = 0.0;
    for (double v : m1) sum += v;
    CHECK(std::fabs(sum - 1.0) < 1e-9);
    // (c) slow LINEAR-energy drift, 128 frames = 6.4 s -> <0.5 Hz band wins
    std::vector<std::vector<double>> ramp(128, std::vector<double>(2, -240.0));
    for (int t = 0; t < 128; ++t)
        ramp[static_cast<size_t>(t)][0] = 10.0 * std::log10(1.0 + 0.02 * t);
    const auto m2 = mo::modulationSpectrum(ramp, frameMs);
    CHECK(m2[0] > 0.6);
    // (d) degenerate shapes: empty/ragged/bad-frameMs -> {}; SHORT files
    // (1-3 frames) -> neutral zeros, never {} (ragged-vector crash guard)
    CHECK(mo::modulationSpectrum({}, frameMs).empty());
    CHECK(mo::modulationSpectrum(flat, 0.0).empty());
    const std::vector<std::vector<double>> few(3, std::vector<double>(2, -30.0));
    const auto mf = mo::modulationSpectrum(few, frameMs);
    REQUIRE(mf.size() == 5u);
    for (double v : mf) CHECK(v == 0.0);
    const std::vector<std::vector<double>> ragged = {{-30.0, -30.0}, {-30.0}};
    CHECK(mo::modulationSpectrum(ragged, frameMs).empty());
}