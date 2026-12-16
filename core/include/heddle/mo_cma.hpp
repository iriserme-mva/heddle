// CMA-ES (compact, deterministic) for the match family's high-dimensional
// searches (10-100 dims: explore mode, manifold sampler, folder likelihood -
// docs/MATCH_FAMILY.md R6/R7; the compass optimizer stays the default for
// small managed sets and the producer surface).
//
// Real-valued coding, Hansen-tutorial parameter defaults, Box-Muller normals
// from a seeded mt19937 via raw-word mapping (cross-platform deterministic).
// Box bounds are handled by REPAIR (clip) - a documented heuristic; the
// tutorial's full box-constrained variant is a later refinement. h_sigma
// (step-size damping) IS implemented per tutorial. Jacobi eigendecomposition
// per generation (n <= ~100: negligible vs render-dominated objectives).
#pragma once

#include <utility>
#include <vector>

#include "heddle/mo_fitting.hpp" // CostFn

namespace heddle {
namespace mo {

struct CmaConfig {
    int    maxEvals = 5000;
    double sigma0   = 0.25;      // initial step (normalized units)
    double tol      = 1e-9;      // stop when sigma * sqrt(lambda_max) < tol
    unsigned seed   = 1;
    int    stagnationLimit = 0;  // 0 = off; else stop after N generations
                                 // without a new best
    // h_sigma: the tutorial's noise-damping step-size guard. OFF by
    // default - our objectives are deterministic renders, and the guard
    // misreads a genuinely drifting path (sigma too small, progress real)
    // as noise: sigma freezes, the mean orbits, the search dies (found
    // via the instrumented Rosenbrock probe, 2026-12-15). Enable ONLY
    // for stochastic objectives, where it is the documented safety.
    bool   useHSigma = false;
    // Optional per-dimension repair bounds; empty = unbounded.
    std::vector<std::pair<double, double>> bounds;
};

struct CmaResult {
    std::vector<double> x;       // best point ever evaluated
    double fx = 0.0;             // its cost
    int    evals = 0;            // total cost evaluations (incl. the initial x0)
    int    generations = 0;
    bool   converged = false;    // true = tol/stagnation stop; false = budget spent
    // Per-generation (cumulative evals, best fx) - the cost-vs-iteration
    // curve (00035 budget-study instrumentation, 2026-12-16).
    std::vector<std::pair<int, double>> history;
};

CmaResult cmaMinimize(const CostFn& f, const std::vector<double>& x0,
                      const CmaConfig& cfg = {});

} // namespace mo
} // namespace heddle