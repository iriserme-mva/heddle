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