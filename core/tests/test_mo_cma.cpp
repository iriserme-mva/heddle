// CMA-ES tests (family R7 tooling): synthetic objectives with known optima.
// Loose, honest tolerances - the point is correct behavior + determinism,
// not benchmark-chasing.
#include "heddle/mo_cma.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

namespace mo = heddle::mo;

namespace {

mo::CostFn sphere = [](const std::vector<double>& x) {
    double s = 0.0;
    for (double v : x) s += v * v;
    return s;
};

mo::CostFn shiftedSphere(const std::vector<double>& c) {
    return [c](const std::vector<double>& x) {
        double s = 0.0;
        for (size_t i = 0; i < x.size(); ++i) {
            const double d = x[i] - c[i];
            s += d * d;
        }
        return s;
    };
}

mo::CostFn ellipsoid = [](const std::vector<double>& x) {
    double s = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
        s += std::pow(1e6, double(i) / double(x.size())) * x[i] * x[i];
    return s;
};

mo::CostFn rosenbrock = [](const std::vector<double>& x) {
    double s = 0.0;
    for (size_t i = 0; i + 1 < x.size(); ++i) {
        const double a = x[i + 1] - x[i] * x[i];
        const double b = x[i] - 1.0;
        s += 100.0 * a * a + b * b;
    }
    return s;
};

} // namespace

TEST_CASE("mo::cma: empty theta -> trivially converged, zero evals") {
    const auto r = mo::cmaMinimize(sphere, {});
    CHECK(r.converged);
    CHECK(r.evals == 0);
}

TEST_CASE("mo::cma: sphere n=10 converges to the optimum") {
    std::vector<double> x0(10, 1.0);
    mo::CmaConfig cfg;
    cfg.maxEvals = 15000;
    cfg.sigma0 = 0.5;
    const auto r = mo::cmaMinimize(sphere, x0, cfg);
    CHECK(r.fx < 1e-6);
    CHECK(r.evals <= cfg.maxEvals);
    CHECK(r.converged);
}

TEST_CASE("mo::cma: shifted sphere finds the optimum") {
    const std::vector<double> c = {1.0, -2.0, 3.5, 0.25};
    mo::CmaConfig cfg;
    cfg.maxEvals = 15000;
    cfg.sigma0 = 0.5;
    const auto r = mo::cmaMinimize(shiftedSphere(c), {0.0, 0.0, 0.0, 0.0}, cfg);
    CHECK(r.fx < 1e-6);
    for (size_t i = 0; i < c.size(); ++i)
        CHECK(std::fabs(r.x[i] - c[i]) < 1e-3);
}

TEST_CASE("mo::cma: ellipsoid (ill-conditioned) makes big progress") {
    std::vector<double> x0(10, 1.0);
    mo::CmaConfig cfg;
    cfg.maxEvals = 30000;
    cfg.sigma0 = 0.5;
    const auto r = mo::cmaMinimize(ellipsoid, x0, cfg);
    // start cost ~3.4e5; the bar is >3 orders of magnitude of progress
    CHECK(r.fx < 100.0);
    CHECK(r.evals <= cfg.maxEvals);
}

TEST_CASE("mo::cma: Rosenbrock n=5 from the classic start") {
    std::vector<double> x0 = {-1.2, 1.0, -1.2, 1.0, -1.2}; // start cost ~795
    mo::CmaConfig cfg;
    cfg.maxEvals = 100000;
    cfg.sigma0 = 0.5;
    // useHSigma stays OFF (default): the noise guard misreads a genuinely
    // drifting path on this deterministic valley and freezes sigma (probe-
    // found 2026-12-15). With the guard off this converges well under the bar.
    const auto r = mo::cmaMinimize(rosenbrock, x0, cfg);
    CHECK(r.fx < 1.0);
    CHECK(r.converged);
}

TEST_CASE("mo::cma: deterministic per seed") {
    std::vector<double> x0(4, 0.7);
    mo::CmaConfig cfg;
    cfg.maxEvals = 2000;
    cfg.seed = 42;
    const auto a = mo::cmaMinimize(sphere, x0, cfg);
    const auto b = mo::cmaMinimize(sphere, x0, cfg);
    CHECK(a.fx == b.fx);
    CHECK(a.x == b.x);
    CHECK(a.evals == b.evals);
    CHECK(a.generations == b.generations);
}

TEST_CASE("mo::cma: different seeds -> different trajectories") {
    std::vector<double> x0(4, 0.7);
    mo::CmaConfig c1;
    c1.maxEvals = 800;
    c1.seed = 1;
    c1.sigma0 = 0.5;
    mo::CmaConfig c2 = c1;
    c2.seed = 2;
    const auto a = mo::cmaMinimize(sphere, x0, c1);
    const auto b = mo::cmaMinimize(sphere, x0, c2);
    CHECK(a.fx != b.fx); // practically certain within 800 evals
}

TEST_CASE("mo::cma: bounds repair lands at the constrained optimum") {
    // Optimum (5,5) outside [0,1]^2 -> best reachable is the (1,1) corner
    // (cost 32). Repair-clipping must pull the search to the corner.
    mo::CmaConfig cfg;
    cfg.maxEvals = 6000;
    cfg.sigma0 = 0.3;
    cfg.bounds = {{0.0, 1.0}, {0.0, 1.0}};
    const auto r = mo::cmaMinimize(shiftedSphere({5.0, 5.0}), {0.5, 0.5}, cfg);
    CHECK(r.x[0] > 0.8);
    CHECK(r.x[1] > 0.8);
    CHECK(r.fx < 32.5);
}

TEST_CASE("mo::cma: budget respected; converged=false when spent") {
    mo::CmaConfig cfg;
    cfg.maxEvals = 57;
    cfg.sigma0 = 0.5;
    const auto r = mo::cmaMinimize(sphere, {1.0, 2.0, 3.0}, cfg);
    CHECK(r.evals <= 57);
    CHECK_FALSE(r.converged);
}

TEST_CASE("mo::cma: stagnation stop on a flat landscape") {
    mo::CostFn flat = [](const std::vector<double>&) { return 5.0; };
    mo::CmaConfig cfg;
    cfg.maxEvals = 100000;
    cfg.stagnationLimit = 10;
    cfg.sigma0 = 0.5;
    const auto r = mo::cmaMinimize(flat, {0.0, 0.0}, cfg);
    CHECK(r.converged);
    CHECK(r.evals < 2000); // stops early, not at the budget
    CHECK(r.fx == 5.0);
}