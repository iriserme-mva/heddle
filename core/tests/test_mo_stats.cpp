// Statistical primitives tests (family R7 tooling). Seeded/deterministic.
#include "heddle/mo_stats.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <random>
#include <vector>

namespace mo = heddle::mo;

TEST_CASE("mo::bootstrapMeanCI: covers the truth; zero-width for constants") {
    std::mt19937 g(9);
    std::uniform_real_distribution<double> ud(0.0, 1.0); // mean 0.5, sd ~0.289
    std::vector<double> samples;
    for (int i = 0; i < 400; ++i) samples.push_back(ud(g));
    const auto ci = mo::bootstrapMeanCI(samples, 42u, 2000);
    CHECK(ci.lo < 0.5);
    CHECK(ci.hi > 0.5);
    CHECK(ci.hi - ci.lo < 0.25); // SE ~ 0.014 -> width ~ 0.06, margin for tails

    const std::vector<double> flat(100, 5.0);
    const auto ci2 = mo::bootstrapMeanCI(flat, 1u, 500);
    CHECK(std::fabs(ci2.lo - 5.0) < 1e-12);
    CHECK(std::fabs(ci2.hi - 5.0) < 1e-12);
    CHECK(mo::bootstrapMeanCI({}, 1u).lo == 0.0);
}

TEST_CASE("mo::bootstrapMeanCI: deterministic for a fixed seed") {
    std::vector<double> s(50);
    for (int i = 0; i < 50; ++i) s[static_cast<size_t>(i)] = double(i % 7);
    const auto a = mo::bootstrapMeanCI(s, 123u, 800);
    const auto b = mo::bootstrapMeanCI(s, 123u, 800);
    CHECK(a.lo == b.lo);
    CHECK(a.hi == b.hi);
}

TEST_CASE("mo::wilsonInterval: known proportions") {
    const auto all = mo::wilsonInterval(100, 100);
    CHECK(all.lo > 0.95);
    CHECK(all.hi <= 1.0);
    const auto half = mo::wilsonInterval(50, 100);
    CHECK(half.lo < 0.5);
    CHECK(half.hi > 0.5);
    CHECK(half.lo > 0.38);
    CHECK(half.hi < 0.62);
    const auto zero = mo::wilsonInterval(0, 100);
    CHECK(zero.lo == 0.0);
    CHECK(zero.hi < 0.05);
    CHECK(mo::wilsonInterval(5, 0).lo == 0.0);
}

TEST_CASE("mo::multiStartSummary: cost stats and theta spread") {
    const std::vector<double> costs = {3.0, 1.0, 2.0};
    const std::vector<std::vector<double>> thetas = {{0.0, 0.0}, {1.0, 0.0}, {0.0, 1.0}};
    const auto s = mo::multiStartSummary(costs, thetas);
    CHECK(s.best == 1.0);
    CHECK(s.worst == 3.0);
    CHECK(s.median == 2.0);
    // IQR of [1,2,3] (linear interpolation): q75 - q25 = 2.5 - 1.5
    CHECK(std::fabs(s.iqr - 1.0) < 1e-12);
    // per-dim population std of [0,1,0]: mean 1/3, var 2/9
    for (double v : s.thetaStd) CHECK(std::fabs(v - std::sqrt(2.0 / 9.0)) < 1e-9);
    CHECK(std::fabs(s.thetaStdMean - std::sqrt(2.0 / 9.0)) < 1e-9);
    // mean pairwise L2 of {(0,0),(1,0),(0,1)}: (1 + 1 + sqrt2)/3
    CHECK(std::fabs(s.meanPairwiseL2 - (2.0 + std::sqrt(2.0)) / 3.0) < 1e-9);
    const mo::MultiStartSummary empty = mo::multiStartSummary({}, {});
    CHECK(empty.best == 0.0);
}