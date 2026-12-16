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

#include "heddle/mo_analysis.hpp"   // 00033 P2: SpectrumConfig/bandSpectrum/normalizeRms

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

// --- 00033 P2: correction curve from a dry/wet pair ------------------------
// Level-aware spectral correction: both sides normalized to a common RMS,
// per-band dB difference (ref - wet = what wet must GAIN), light smoothing.
// Feed correctionDb on the freqsHz grid into fitBellChain for the
// parametric-EQ fit. levelOffsetDb reports how much quieter/louder wet was
// than ref BEFORE normalization (the fit must not chase level - it is
// reported, not corrected per-band).
struct MatchCurve {
    double levelOffsetDb = 0.0;        // rmsDb(ref) - rmsDb(wet); >0 = wet quieter
    std::vector<double> correctionDb;  // per-band correction (dB), smoothed
    std::vector<double> freqsHz;       // band centers (geometric, cfg layout)
};

// ref/wet: mono float buffers, non-empty. smoothPasses: 3-tap
// [0.25,0.5,0.25] passes over the interior (endpoints stay raw - one-sided
// smoothing would bias the edges); 0 = raw difference.
MatchCurve matchCorrectionCurve(const std::vector<float>& ref,
                                const std::vector<float>& wet,
                                const SpectrumConfig& cfg,
                                double commonDbfs = -18.0,
                                int smoothPasses = 1);

// --- 00033 P3: fitted bells -> plugin band application ---------------------
// The apply path between the offline fit (--fit proof) and the live rack:
// a bell chain becomes concrete band targets, clamped into what the plugin
// can express. Plugin-agnostic: the host supplies the plugin's physical
// ranges (calibrated from the plugin's OWN value strings - a hosted VST3
// parameter surface carries no raw min/max) and converts targets to
// normalized values with solveNormForPhysical.

// Physical range one plugin band can express (frequency in Hz, gain in dB).
struct BandRange {
    double freqMinHz = 20.0;
    double freqMaxHz = 20000.0;
    double gainMinDb = -15.0;
    double gainMaxDb = 15.0;
};

struct BellAssign {
    int    band = 0;             // 1-based band number receiving the bell
    EqBand bell;                 // the requested bell (BEFORE clamping)
    double freqHzClamped = 0.0;  // target frequency after range clamping
    double gainDbClamped = 0.0;  // target gain after range clamping
    bool   freqClamped = false;  // requested frequency was outside the range
    bool   gainClamped = false;  // requested gain was outside the range
};

struct BellAssignResult {
    std::vector<BellAssign> assigned;  // ascending by band number
    int droppedBells = 0;              // bells beyond bandCount (weakest |gain|)
};

// Assign fitted bells to the plugin's bands: keep the bandCount strongest
// bells (largest |gain|, ties keep fit order), sort ascending by frequency,
// map to bands 1..bandCount. Targets are clamped into the band's physical
// range (flags reported per band; the original bells are never mutated).
// bandCount <= 0 or no bells -> empty result (all bells counted as dropped).
// Deterministic.
BellAssignResult assignBellsToBands(const std::vector<EqBand>& bells,
                                    int bandCount,
                                    const BandRange& range);

// Solve the normalized value realizing a physical target on the plugin's
// own monotone calibration curve: probeNorms (strictly increasing, within
// [0,1]) vs probePhysicals (the plugin's value strings at those points,
// parsed to physical units host-side). Piecewise-linear between probe
// points - handles linear AND log mappings without assuming either.
// Targets outside the probed physical range clamp to the endpoint
// (*outClamped = true; an exact endpoint hit is NOT clamped). Returns
// false on invalid input (< 2 points, non-finite, non-increasing norms,
// non-strictly-monotone physicals).
bool solveNormForPhysical(const std::vector<double>& probeNorms,
                          const std::vector<double>& probePhysicals,
                          double target, double* outNorm, bool* outClamped);

} // namespace mo
} // namespace heddle