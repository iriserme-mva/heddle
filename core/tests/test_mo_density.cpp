// F3 density model tests (family R6 folder mode; "any sounds" spec).
#include "heddle/mo_density.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <stdexcept>
#include <vector>

namespace mo = heddle::mo;

TEST_CASE("mo::density: cluster members score far below outliers") {
    const auto model = mo::buildDensityModel(
        {{0.0, 0.0}, {0.1, 0.0}, {-0.1, 0.0}, {0.0, 0.1}}, 2);
    const double inD = mo::knnMeanDistance(model, {0.05, 0.05});
    const double outD = mo::knnMeanDistance(model, {10.0, 10.0});
    CHECK(inD < outD / 50.0);
    CHECK(outD > 13.0);
}

TEST_CASE("mo::density: k clamps to the available points") {
    const auto m5 = mo::buildDensityModel({{0.0}, {1.0}, {2.0}}, 5);
    const auto m3 = mo::buildDensityModel({{0.0}, {1.0}, {2.0}}, 3);
    // k=5 with n=3 -> clamp to 3 -> mean of all distances to q=1.0: (1+0+1)/3
    CHECK(std::fabs(mo::knnMeanDistance(m5, {1.0}) - 2.0 / 3.0) < 1e-12);
    CHECK(mo::knnMeanDistance(m5, {1.0}) == mo::knnMeanDistance(m3, {1.0}));
}

TEST_CASE("mo::density: nearest <= mean-kNN; exact at a model point") {
    const auto model = mo::buildDensityModel({{0.0, 0.0}, {1.0, 1.0}, {5.0, 5.0}}, 2);
    const std::vector<double> q = {0.0, 0.0};
    CHECK(mo::nearestDistance(model, q) < 1e-12);
    CHECK(mo::knnMeanDistance(model, q) > 0.0); // mean includes farther pts
    CHECK(mo::nearestDistance(model, q) <= mo::knnMeanDistance(model, q));
}

TEST_CASE("mo::density: deterministic") {
    const auto model = mo::buildDensityModel({{0.0}, {0.5}, {1.0}, {2.0}}, 3);
    const double a = mo::knnMeanDistance(model, {0.6});
    const double b = mo::knnMeanDistance(model, {0.6});
    CHECK(a == b);
}

TEST_CASE("mo::density: contract throws") {
    CHECK_THROWS_AS(mo::buildDensityModel({}, 3), std::invalid_argument);
    CHECK_THROWS_AS(mo::buildDensityModel({{1.0}, {2.0}}, 0), std::invalid_argument);
    CHECK_THROWS_AS(mo::buildDensityModel({{1.0}, {2.0, 3.0}}, 2), std::invalid_argument);
    CHECK_THROWS_AS(mo::buildDensityModel({{}}, 2), std::invalid_argument);
    const auto model = mo::buildDensityModel({{1.0, 2.0}, {3.0, 4.0}}, 1);
    CHECK_THROWS_AS(mo::knnMeanDistance(model, {1.0}), std::invalid_argument); // dim
    CHECK_THROWS_AS(mo::nearestDistance(model, {}), std::invalid_argument);    // empty
    const mo::DensityModel empty;
    CHECK_THROWS_AS(mo::knnMeanDistance(empty, {1.0}), std::invalid_argument);
}

TEST_CASE("mo::density Z: per-dim standardization balances heterogeneous blocks") {
    // dim0 spread 0..10 (dB-like), dim1 spread 0..0.001 (tiny-scale block):
    // raw L2 would be dominated by dim0; z-scoring equalizes contributions.
    const std::vector<std::vector<double>> feats = {
        {0.0, 0.0}, {10.0, 0.001}, {0.0, 0.001}, {10.0, 0.0}
    };
    const auto mz = mo::buildDensityModelZ(feats, 2);
    REQUIRE(mz.dimMean.size() == 2);
    CHECK(std::fabs(mz.dimMean[0] - 5.0) < 1e-9);
    CHECK(mz.dimStd[0] > 4.9);
    CHECK(mz.dimStd[0] < 5.1);
    CHECK(std::fabs(mz.dimMean[1] - 0.0005) < 1e-9);
    for (size_t d = 0; d < 2; ++d) {           // z-scored points: zero mean
        double s = 0.0;
        for (const auto& p : mz.points) s += p[d];
        CHECK(std::fabs(s) < 1e-9);
    }
    const std::vector<double> q0 = feats[0];
    // NOTE: k=2 here, so the kNN MEAN includes the second-nearest (corner
    // at distance 2) -> mean 1.0 for a family point; the zero-distance
    // identity holds at k=1.
    CHECK(std::fabs(mo::densityDistance(mz, q0) - 1.0) < 1e-9);
    const auto mz1 = mo::buildDensityModelZ(feats, 1);
    CHECK(mo::densityDistance(mz1, q0) < 1e-9);   // family point -> 0 at k=1
    // constant dim contributes nothing (std clamped to 1.0)
    const std::vector<std::vector<double>> f2 = {{0.0, 7.0}, {0.0, 7.0}, {4.0, 7.0}};
    const auto mz2 = mo::buildDensityModelZ(f2, 2);
    CHECK(mz2.dimStd[1] > 0.999);
    const std::vector<double> qa = {0.0, 7.0};
    const std::vector<double> qb = {4.0, 7.0};
    CHECK(mo::densityDistance(mz2, qa) < 1e-9);
    CHECK(mo::densityDistance(mz2, qb) > 0.5);  // dim0 drives it
    // v0 model: densityDistance == knnMeanDistance (raw passthrough)
    const auto mr = mo::buildDensityModel({{1.0, 2.0}, {3.0, 4.0}}, 1);
    const std::vector<double> qr = {3.0, 4.0};
    const double d1 = mo::densityDistance(mr, qr);
    const double d2 = mo::knnMeanDistance(mr, qr);
    CHECK(std::fabs(d1 - d2) < 1e-12);
    CHECK_THROWS_AS(mo::densityDistance(mz, {1.0, 2.0, 3.0}), std::invalid_argument);
    CHECK_THROWS_AS(mo::buildDensityModelZ({}, 2), std::invalid_argument);
    CHECK_THROWS_AS(mo::buildDensityModelZ({{1.0}, {2.0}}, 0), std::invalid_argument);
    CHECK_THROWS_AS(mo::buildDensityModelZ({{1.0}, {2.0, 3.0}}, 2), std::invalid_argument);
}