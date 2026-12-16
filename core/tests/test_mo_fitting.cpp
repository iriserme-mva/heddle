// F2 fitting core tests (match-family foundation; docs/MATCH_FAMILY.md R7).
// Deterministic: synthetic bell-chain targets, exact-model costs.
#include "heddle/mo_fitting.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace mo = heddle::mo;

namespace {

// Log-spaced frequency grid, n points from fMin to fMax.
std::vector<double> logGrid(int n, double fMin = 20.0, double fMax = 20000.0) {
    std::vector<double> f(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double t = double(i) / double(n - 1);
        f[static_cast<size_t>(i)] = fMin * std::pow(fMax / fMin, t);
    }
    return f;
}

double octErr(double fFit, double fTrue) {
    return std::fabs(2.0 * std::log2(fFit / fTrue)); // in octaves
}

} // namespace

TEST_CASE("mo::bellChainResponse: gain at center, silent far away") {
    const std::vector<mo::EqBand> bands = {mo::EqBand{1000.0, 6.0, 1.41}};
    const auto resp = mo::bellChainResponse(bands, {100.0, 1000.0, 100000.0});
    CHECK(std::fabs(resp[1] - 6.0) < 1e-9);
    CHECK(resp[0] < 0.5);   // one octave below: tail
    CHECK(resp[2] < 0.01);  // two octaves above: negligible
}

TEST_CASE("mo::bellChainResponse: invalid band throws") {
    const std::vector<mo::EqBand> bad = {mo::EqBand{0.0, 3.0, 1.0}};
    CHECK_THROWS_AS(mo::bellChainResponse(bad, {1000.0}), std::invalid_argument);
    const std::vector<mo::EqBand> bad2 = {mo::EqBand{1000.0, 3.0, 0.0}};
    CHECK_THROWS_AS(mo::bellChainResponse(bad2, {1000.0}), std::invalid_argument);
}

TEST_CASE("mo::fitBellChain: recovers three known bells") {
    const std::vector<mo::EqBand> truth = {
        mo::EqBand{100.0, 6.0, 1.41},
        mo::EqBand{1000.0, -4.0, 2.0},
        mo::EqBand{8000.0, 3.0, 1.0},
    };
    const auto freqs = logGrid(256);
    const auto target = mo::bellChainResponse(truth, freqs);
    const auto res = mo::fitBellChain(target, freqs);
    REQUIRE(res.bands.size() == 3u);
    auto sorted = res.bands;
    std::sort(sorted.begin(), sorted.end(),
              [](const mo::EqBand& a, const mo::EqBand& b) { return a.freqHz < b.freqHz; });
    for (size_t i = 0; i < sorted.size(); ++i) {
        CHECK(octErr(sorted[i].freqHz, truth[i].freqHz) < 1.0 / 6.0);
        CHECK(std::fabs(sorted[i].gainDb - truth[i].gainDb) < 1.0);
    }
    CHECK(res.residualRmsDb < 0.5);
}

TEST_CASE("mo::fitBellChain: single bell recovered") {
    const std::vector<mo::EqBand> truth = {mo::EqBand{440.0, -5.0, 1.41}};
    const auto freqs = logGrid(256);
    const auto target = mo::bellChainResponse(truth, freqs);
    const auto res = mo::fitBellChain(target, freqs);
    REQUIRE(res.bands.size() == 1u);
    CHECK(octErr(res.bands[0].freqHz, 440.0) < 1.0 / 6.0);
    CHECK(std::fabs(res.bands[0].gainDb + 5.0) < 0.5);
    CHECK(res.residualRmsDb < 0.3);
}

TEST_CASE("mo::fitBellChain: flat target yields no bands") {
    const auto freqs = logGrid(256);
    const std::vector<double> zeros(freqs.size(), 0.0);
    const auto res = mo::fitBellChain(zeros, freqs);
    CHECK(res.bands.empty());
    CHECK(res.residualRmsDb < 1e-9);
}

TEST_CASE("mo::fitBellChain: contract throws") {
    const auto freqs = logGrid(64);
    CHECK_THROWS_AS(mo::fitBellChain({1.0, 2.0}, {1.0, 2.0, 3.0}), std::invalid_argument);
    CHECK_THROWS_AS(mo::fitBellChain({}, {}), std::invalid_argument);
    mo::BellFitConfig bad;
    bad.qChoices.clear();
    CHECK_THROWS_AS(mo::fitBellChain(freqs, freqs, bad), std::invalid_argument);
}

TEST_CASE("mo::optimize: quadratic bowl converges to the minimum") {
    const std::vector<double> c = {1.0, -2.0, 3.5};
    const std::vector<double> theta0 = {-4.0, 5.0, 0.0};
    mo::CostFn cost = [&](const std::vector<double>& x) {
        double s = 0;
        for (size_t i = 0; i < x.size(); ++i) {
            const double d = x[i] - c[i];
            s += d * d;
        }
        return s;
    };
    mo::OptimizerConfig cfg;
    cfg.maxEvals = 50000;
    cfg.startStep = 0.5;
    cfg.minStep = 1e-6;
    const auto r = mo::optimize(cost, theta0, cfg);
    CHECK(r.cost < 1e-10);
    for (size_t i = 0; i < c.size(); ++i)
        CHECK(std::fabs(r.theta[i] - c[i]) < 1e-3);
    CHECK(r.converged);
    CHECK(r.evals < cfg.maxEvals);
}

TEST_CASE("mo::optimize: respects bounds") {
    mo::CostFn cost = [](const std::vector<double>& x) {
        const double d = x[0] - 5.0;
        return d * d;
    };
    mo::OptimizerConfig cfg;
    cfg.maxEvals = 5000;
    cfg.bounds = {{0.0, 1.0}};
    const auto r = mo::optimize(cost, {0.5}, cfg);
    CHECK(r.theta[0] <= 1.0 + 1e-12);
    CHECK(std::fabs(r.cost - 16.0) < 1e-9); // best bounded point: x=1
    CHECK(r.converged);
}

TEST_CASE("mo::optimize: deterministic (bitwise)") {
    mo::CostFn cost = [](const std::vector<double>& x) {
        double s = 0;
        for (size_t i = 0; i < x.size(); ++i) s += (x[i] - 1.0) * (x[i] - 1.0);
        return s;
    };
    const std::vector<double> theta0 = {0.0, 0.0};
    const auto r1 = mo::optimize(cost, theta0);
    const auto r2 = mo::optimize(cost, theta0);
    CHECK(r1.cost == r2.cost);
    CHECK(r1.theta == r2.theta);
    CHECK(r1.evals == r2.evals);
}

TEST_CASE("mo::optimize: recovers bell-chain parameters (feature-space fit)") {
    // The family's core loop in miniature: forward model = bell response on
    // a grid; theta = [log2 f1, g1, log2 f2, g2]; cost = squared error vs
    // a known two-bell target.
    const std::vector<mo::EqBand> truth = {
        mo::EqBand{150.0, 5.0, 1.41},
        mo::EqBand{2000.0, -3.0, 2.0},
    };
    const auto freqs = logGrid(128);
    const auto target = mo::bellChainResponse(truth, freqs);
    mo::CostFn cost = [&](const std::vector<double>& th) {
        const std::vector<mo::EqBand> bands = {
            mo::EqBand{std::pow(2.0, th[0]), th[1], 1.41},
            mo::EqBand{std::pow(2.0, th[2]), th[3], 2.0},
        };
        const auto resp = mo::bellChainResponse(bands, freqs);
        double s = 0;
        for (size_t i = 0; i < resp.size(); ++i) {
            const double d = resp[i] - target[i];
            s += d * d;
        }
        return s;
    };
    const std::vector<double> theta0 = {std::log2(150.0) + 0.1, 5.5,
                                        std::log2(2000.0) - 0.1, -3.5};
    mo::OptimizerConfig cfg;
    cfg.maxEvals = 50000;
    cfg.startStep = 0.05;
    const auto r = mo::optimize(cost, theta0, cfg);
    CHECK(r.cost < 1e-6);
    CHECK(octErr(std::pow(2.0, r.theta[0]), 150.0) < 0.25);
    CHECK(std::fabs(r.theta[1] - 5.0) < 1.0);
    CHECK(octErr(std::pow(2.0, r.theta[2]), 2000.0) < 0.25);
    CHECK(std::fabs(r.theta[3] + 3.0) < 1.0);
}

TEST_CASE("mo::optimize: flat cost respects the evaluation budget") {
    mo::CostFn cost = [](const std::vector<double>&) { return 1.0; };
    mo::OptimizerConfig cfg;
    cfg.maxEvals = 100;
    const auto r = mo::optimize(cost, {0.0, 0.0, 0.0}, cfg);
    CHECK(r.evals <= cfg.maxEvals);
    CHECK(r.cost == 1.0);
}

// ---- 00033 P2: matchCorrectionCurve (dry/wet -> correction curve) ----------
namespace {
std::vector<float> sineAt(double freqHz, int sr, double amp, int secs = 1) {
    std::vector<float> x((size_t) sr * secs);
    const double w = 2.0 * 3.14159265358979323846 * freqHz / sr;
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = (float) (amp * std::sin(w * (double) i));
    return x;
}
}  // namespace

TEST_CASE("matchCorrectionCurve: identical signals -> ~zero everywhere") {
    heddle::mo::SpectrumConfig cfg;
    cfg.sampleRate = 44100;
    const auto x = sineAt(1000.0, 44100, 0.3);
    const auto mc = heddle::mo::matchCorrectionCurve(x, x, cfg);
    REQUIRE(mc.correctionDb.size() == 24);
    REQUIRE(mc.freqsHz.size() == 24);
    for (double v : mc.correctionDb) { CHECK(v < 0.5); CHECK(v > -0.5); }
    CHECK(mc.levelOffsetDb < 0.01);
    CHECK(mc.levelOffsetDb > -0.01);
    CHECK(mc.freqsHz[0] > 20.0);
    CHECK(mc.freqsHz[23] < 20000.0);
}

TEST_CASE("matchCorrectionCurve: level offset measured, tone untouched") {
    heddle::mo::SpectrumConfig cfg;
    cfg.sampleRate = 44100;
    const auto ref = sineAt(1000.0, 44100, 0.3);
    std::vector<float> wet = ref;
    for (auto& v : wet) v *= 0.5f;   // exactly -6.02 dB
    const auto mc = heddle::mo::matchCorrectionCurve(ref, wet, cfg);
    CHECK(mc.levelOffsetDb > 5.9);
    CHECK(mc.levelOffsetDb < 6.2);
    for (double v : mc.correctionDb) { CHECK(v < 0.5); CHECK(v > -0.5); }
}

TEST_CASE("matchCorrectionCurve: tone difference lands in the right bands") {
    heddle::mo::SpectrumConfig cfg;
    cfg.sampleRate = 44100;
    const auto ref = sineAt(1000.0, 44100, 0.3);
    const auto wet = sineAt(100.0, 44100, 0.3);
    const auto mc = heddle::mo::matchCorrectionCurve(ref, wet, cfg);
    REQUIRE(mc.correctionDb.size() == 24);
    // Find the band whose center is nearest 1 kHz / 100 Hz.
    auto nearBand = [&](double f) {
        size_t bi = 0;
        double bd = 1e300;
        for (size_t i = 0; i < mc.freqsHz.size(); ++i) {
            const double d = std::fabs(mc.freqsHz[i] - f);
            if (d < bd) { bd = d; bi = i; }
        }
        return bi;
    };
    const size_t b1k = nearBand(1000.0), b100 = nearBand(100.0);
    REQUIRE(b1k != b100);
    CHECK(mc.correctionDb[b1k] > 10.0);    // ref has 1 kHz, wet does not
    CHECK(mc.correctionDb[b100] < -10.0);  // wet has 100 Hz, ref does not
}

// --- 00033 P3: bells -> plugin band application ----------------------------

TEST_CASE("assignBellsToBands: keeps strongest bells, freq-ordered") {
    // Six bells, four bands -> the two weakest |gain| are dropped.
    std::vector<mo::EqBand> bells = {
        {100.0, 2.0, 1.0},    // kept
        {1000.0, 9.0, 1.0},   // kept (strongest)
        {50.0, -1.0, 1.0},    // dropped (weakest)
        {4000.0, 5.0, 1.0},   // kept
        {200.0, -0.5, 1.0},   // dropped
        {8000.0, 3.0, 1.0},   // kept
    };
    mo::BandRange r;  // 20..20000 Hz, -15..+15 dB
    const auto res = mo::assignBellsToBands(bells, 4, r);
    CHECK(res.droppedBells == 2);
    REQUIRE(res.assigned.size() == 4);
    // Bands ascend by frequency: 100, 1000, 4000, 8000 Hz.
    const double expectHz[4] = {100.0, 1000.0, 4000.0, 8000.0};
    for (int i = 0; i < 4; ++i) {
        CHECK(res.assigned[i].band == i + 1);
        CHECK(res.assigned[i].bell.freqHz == expectHz[i]);
        CHECK_FALSE(res.assigned[i].freqClamped);
        CHECK_FALSE(res.assigned[i].gainClamped);
        CHECK(res.assigned[i].freqHzClamped == expectHz[i]);
    }
    CHECK(res.assigned[1].bell.gainDb == 9.0);  // strongest landed in band 2
}

TEST_CASE("assignBellsToBands: clamps freq and gain into the range") {
    std::vector<mo::EqBand> bells = {{5.0, 20.0, 1.0}};  // 5 Hz < 20; +20 > +15
    mo::BandRange r;
    const auto res = mo::assignBellsToBands(bells, 1, r);
    REQUIRE(res.assigned.size() == 1);
    CHECK(res.assigned[0].freqClamped);
    CHECK(res.assigned[0].freqHzClamped == 20.0);
    CHECK(res.assigned[0].gainClamped);
    CHECK(res.assigned[0].gainDbClamped == 15.0);
    // The original bell is never mutated.
    CHECK(res.assigned[0].bell.freqHz == 5.0);
    CHECK(res.assigned[0].bell.gainDb == 20.0);
}

TEST_CASE("assignBellsToBands: degenerate inputs") {
    mo::BandRange r;
    std::vector<mo::EqBand> bells = {{100.0, 3.0, 1.0}};
    const auto a = mo::assignBellsToBands(bells, 0, r);
    CHECK(a.assigned.empty());
    CHECK(a.droppedBells == 1);
    const auto b = mo::assignBellsToBands({}, 4, r);
    CHECK(b.assigned.empty());
    CHECK(b.droppedBells == 0);
    // Fewer bells than bands: all kept, no drops.
    const auto c = mo::assignBellsToBands(bells, 4, r);
    CHECK(c.assigned.size() == 1);
    CHECK(c.droppedBells == 0);
}

TEST_CASE("solveNormForPhysical: linear curve exact, endpoints clamp") {
    // Linear gain mapping: norm 0..1 -> -15..+15 dB.
    const std::vector<double> ns = {0.0, 0.5, 1.0};
    const std::vector<double> gs = {-15.0, 0.0, 15.0};
    double n = 0.0;
    bool cl = true;
    REQUIRE(mo::solveNormForPhysical(ns, gs, 6.0, &n, &cl));
    CHECK_FALSE(cl);
    CHECK(std::fabs(n - 0.7) < 1e-12);
    REQUIRE(mo::solveNormForPhysical(ns, gs, 0.0, &n, &cl));  // exact interior
    CHECK_FALSE(cl);
    CHECK(std::fabs(n - 0.5) < 1e-12);
    REQUIRE(mo::solveNormForPhysical(ns, gs, 20.0, &n, &cl));
    CHECK(cl);
    CHECK(n == 1.0);
    REQUIRE(mo::solveNormForPhysical(ns, gs, -40.0, &n, &cl));
    CHECK(cl);
    CHECK(n == 0.0);
    // Exact endpoint hit is NOT a clamp.
    REQUIRE(mo::solveNormForPhysical(ns, gs, 15.0, &n, &cl));
    CHECK_FALSE(cl);
    CHECK(n == 1.0);
}

TEST_CASE("solveNormForPhysical: log curve + descending mappings") {
    // Geometric frequency mapping 20..20000 Hz (x3 decades over 0..1).
    const std::vector<double> fs = {0.0, 0.25, 0.5, 0.75, 1.0};
    std::vector<double> hz;
    for (double x : fs) hz.push_back(20.0 * std::pow(1000.0, x));
    double n = 0.0;
    bool cl = true;
    // Exact probe point recovers its norm.
    REQUIRE(mo::solveNormForPhysical(fs, hz, hz[1], &n, &cl));
    CHECK_FALSE(cl);
    CHECK(std::fabs(n - 0.25) < 1e-12);
    // Interior target interpolates between the bracketing probes.
    REQUIRE(mo::solveNormForPhysical(fs, hz, (hz[1] + hz[2]) / 2.0, &n, &cl));
    CHECK_FALSE(cl);
    CHECK(n > 0.25);
    CHECK(n < 0.5);
    // Out-of-band targets clamp.
    REQUIRE(mo::solveNormForPhysical(fs, hz, 5.0, &n, &cl));
    CHECK(cl);
    CHECK(n == 0.0);
    REQUIRE(mo::solveNormForPhysical(fs, hz, 30000.0, &n, &cl));
    CHECK(cl);
    CHECK(n == 1.0);
    // Descending physical curve (same increasing norms) works symmetrically.
    std::vector<double> hzDesc(hz.rbegin(), hz.rend());
    REQUIRE(mo::solveNormForPhysical(fs, hzDesc, hz[1], &n, &cl));
    CHECK(std::fabs(n - 0.75) < 1e-12);
}

TEST_CASE("solveNormForPhysical: invalid inputs rejected") {
    const std::vector<double> ns = {0.0, 0.5, 1.0};
    const std::vector<double> gs = {-15.0, 0.0, 15.0};
    double n = 0.0;
    bool cl = false;
    // Non-strictly-monotone physicals.
    const std::vector<double> bad = {-15.0, 5.0, -3.0};
    CHECK_FALSE(mo::solveNormForPhysical(ns, bad, 0.0, &n, &cl));
    // Flat physicals (unsupported parameter text).
    const std::vector<double> flat = {2.0, 2.0, 2.0};
    CHECK_FALSE(mo::solveNormForPhysical(ns, flat, 2.0, &n, &cl));
    // Too few points.
    CHECK_FALSE(mo::solveNormForPhysical({0.0}, {1.0}, 0.5, &n, &cl));
    // Non-increasing norms.
    const std::vector<double> badNs = {0.5, 0.25, 1.0};
    CHECK_FALSE(mo::solveNormForPhysical(badNs, gs, 0.0, &n, &cl));
    // Norms outside [0,1].
    const std::vector<double> oobNs = {-0.1, 0.5, 1.0};
    CHECK_FALSE(mo::solveNormForPhysical(oobNs, gs, 0.0, &n, &cl));
    // NaN in the curve or the target.
    const std::vector<double> nanG = {0.0, std::nan(""), 15.0};
    CHECK_FALSE(mo::solveNormForPhysical(ns, nanG, 0.0, &n, &cl));
    CHECK_FALSE(mo::solveNormForPhysical(ns, gs, std::nan(""), &n, &cl));
}