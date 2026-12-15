// F2 - fitting core for the match family (docs/MATCH_FAMILY.md).
//
// Pure C++17, deterministic, no plugins:
//  1. Bell-chain fitting: a target correction curve (dB vs log-frequency
//     grid) -> a chain of peaking bells (freq, gain, Q). The greedy
//     sequential fitter is the v1 correction-curve -> parametric-EQ step
//     (00033/00035); plugin-specific band mapping happens later through
//     the render loop - this is the mathematical core only.
//  2. Generic forward-model optimization: compass/pattern search over a
//     bounded box - the family's search engine (00035-O3 optimizer,
//     00036 sampler's guided sibling, 00037 proposals). Deterministic:
//     same inputs -> bitwise-same result; never exceeds maxEvals cost
//     evaluations (the initial theta0 evaluation counts).
#pragma once

#include <functional>
#include <utility>
#include <vector>

namespace heddle {
namespace mo {

struct EqBand {
    double freqHz = 0.0;
    double gainDb = 0.0;
    double q      = 1.0;
};

// Forward model: additive peaking bells as log2-frequency Gaussians.
//   bellDb(f) = gainDb * exp(-0.5 * (log2(f/freqHz) / sigmaOct)^2),
//   sigmaOct  = 1 / (2*q)          (higher Q -> narrower bell).
// The chain response is the SUM of bells in dB (additive approximation -
// exact for small gains, consistent between fitter and tests; the real
// plugin response is validated later through the render loop).
std::vector<double> bellChainResponse(const std::vector<EqBand>& bands,
                                      const std::vector<double>& freqs);

struct BellFitConfig {
    int    maxBands          = 8;
    double minGainDb         = 0.5;    // ignore bells smaller than this
    double stopResidualRmsDb = 0.25;   // stop when residual RMS is below this
    std::vector<double> qChoices = {0.71, 1.0, 1.41, 2.0, 2.88};
};

struct BellFitResult {
    std::vector<EqBand> bands;     // in placement order
    double residualRmsDb = 0.0;    // fit quality vs the target
};

// Greedy sequential fit: find the largest |residual| point, place the
// best bell there (frequency = that point, gain = the residual, Q = best
// of qChoices by whole-curve residual), subtract, repeat until a stop
// condition (maxBands / residual floor / minGainDb / no improving bell).
// Monotone: the residual RMS never increases. Deterministic.
BellFitResult fitBellChain(const std::vector<double>& targetDb,
                           const std::vector<double>& freqs,
                           const BellFitConfig& cfg = {});

// --- generic optimization (the family's search engine) ----------------------

using CostFn = std::function<double(const std::vector<double>&)>;

struct OptimizerConfig {
    int    maxEvals  = 2000;
    double startStep = 0.1;    // initial per-dimension step
    double shrink    = 0.5;    // step multiplier on a fruitless sweep
    double minStep   = 1e-7;   // stop when every step shrinks below this
    // Optional per-dimension bounds; empty = unbounded. A dimension index
    // beyond bounds.size() is unbounded. Probes are clamped into bounds.
    std::vector<std::pair<double, double>> bounds;
};

struct OptimizerResult {
    std::vector<double> theta;
    double cost  = 0.0;
    int    evals = 0;
    // true = stopped at a local optimum (all steps below minStep) or
    // trivially optimal (empty theta); false = evaluation budget spent.
    bool   converged = false;
};

// Compass (pattern) search: probe theta +/- step along each axis, move to
// the best improving probe of the sweep, shrink every step after a
// fruitless sweep. Deterministic; bounds-clamped; respects maxEvals.
OptimizerResult optimize(const CostFn& cost,
                         const std::vector<double>& theta0,
                         const OptimizerConfig& cfg = {});

} // namespace mo
} // namespace heddle