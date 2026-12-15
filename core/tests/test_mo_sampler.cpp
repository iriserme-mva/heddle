// Sampling primitives tests (family R7 tooling). Deterministic.
#include "heddle/mo_sampler.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <set>
#include <vector>

namespace mo = heddle::mo;

TEST_CASE("mo::latinHypercube: stratification - one point per stratum per dim") {
    const auto pts = mo::latinHypercube(50, 4, 1u);
    REQUIRE(pts.size() == 50u);
    for (int d = 0; d < 4; ++d) {
        std::set<int> strata;
        for (const auto& p : pts) {
            const double v = p[static_cast<size_t>(d)];
            CHECK(v >= 0.0);
            CHECK(v < 1.0);
            strata.insert(static_cast<int>(v * 50));
        }
        CHECK(strata.size() == 50u);
    }
}

TEST_CASE("mo::latinHypercube: deterministic per seed; different across seeds") {
    const auto a = mo::latinHypercube(20, 3, 7u);
    const auto b = mo::latinHypercube(20, 3, 7u);
    const auto c = mo::latinHypercube(20, 3, 8u);
    CHECK(a == b);
    CHECK(a != c);
}

TEST_CASE("mo::halton: known first values; deterministic") {
    const auto h = mo::halton(4, 2); // skip=0: series starts at i=1
    // base 2 (dim 0): 1/2, 1/4, 3/4, 1/8
    CHECK(std::fabs(h[0][0] - 0.5) < 1e-12);
    CHECK(std::fabs(h[1][0] - 0.25) < 1e-12);
    CHECK(std::fabs(h[2][0] - 0.75) < 1e-12);
    CHECK(std::fabs(h[3][0] - 0.125) < 1e-12);
    // base 3 (dim 1): 1/3, 2/3, 1/9, 4/9
    CHECK(std::fabs(h[0][1] - 1.0 / 3.0) < 1e-12);
    CHECK(std::fabs(h[1][1] - 2.0 / 3.0) < 1e-12);
    CHECK(std::fabs(h[2][1] - 1.0 / 9.0) < 1e-12);
    CHECK(std::fabs(h[3][1] - 4.0 / 9.0) < 1e-12);
    CHECK(mo::halton(4, 2) == h);
}

TEST_CASE("mo::scaleToBounds: maps the unit cube onto bounds") {
    std::vector<std::vector<double>> pts = {{0.0, 0.5, 1.0}, {0.25, 0.75, 0.0}};
    mo::scaleToBounds(pts, {{-1.0, 1.0}, {0.0, 10.0}, {5.0, 15.0}});
    CHECK(std::fabs(pts[0][0] - (-1.0)) < 1e-12);
    CHECK(std::fabs(pts[0][1] - 5.0) < 1e-12);
    CHECK(std::fabs(pts[0][2] - 15.0) < 1e-12);
    CHECK(std::fabs(pts[1][0] - (-0.5)) < 1e-12);
    CHECK(std::fabs(pts[1][2] - 5.0) < 1e-12);
}

TEST_CASE("mo::samplers: degenerate inputs are empty") {
    CHECK(mo::latinHypercube(0, 4, 1u).empty());
    CHECK(mo::latinHypercube(10, 0, 1u).empty());
    CHECK(mo::halton(0, 2).empty());
}