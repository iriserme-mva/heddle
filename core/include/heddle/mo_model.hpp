#pragma once
// Joint likelihood modelling over the managed parameter subset (00035/00036
// substrate; user directive 2026-12-15: "reset params to middle and edges,
// sample a grid, potentially with non-uniform spacing according to required
// information gain in areas, to model the multi-D joint likelihood
// distribution in all used subsets of params").
//
// Pieces:
//   buildDesign       - deterministic anchors (centre + per-dim face edges
//                       at 0/1) + LHS space-filling draws.
//   likelihoodWeights - w_i ~ exp(-(c_i - c_min)/T), T from a cost quantile.
//   refineSamples     - SIRS refinement: systematic resampling by likelihood
//                       weights + Gaussian KDE smoothing (Silverman-ish
//                       bandwidth). Non-uniform spacing that concentrates
//                       where the likelihood mass (information) is.
//   fitJointModel     - weighted k-means (informative farthest-point seeding)
//                       + per-component shrunk Gaussian fit; components give
//                       means/covariances/eigenvalues (islands + effective
//                       local dims, feeding 00036) and the mixture density.
//
// Everything is deterministic for a given seed; no allocator-order or
// parallel-reduction dependence.

#include <cstdint>
#include <string>
#include <vector>

namespace heddle::mo {

struct ModelConfig {
    int    lhsDraws       = 48;    // space-filling LHS draws on top of anchors
    bool   addAnchors     = true;  // centre + face-edge anchors (2*dim + 1)
    int    refineRounds   = 2;     // SIRS refinement rounds
    int    refinePerRound = 24;    // new draws per round
    double tempQuantile   = 0.5;   // likelihood temperature = this cost quantile - c_min
    double kdeScale       = 1.0;   // bandwidth multiplier on the Silverman scale
    int    nClusters      = 3;     // mixture components (>=1)
    double covShrink      = 0.1;   // covariance shrinkage toward (tr/d)*I
    std::uint64_t rngSeed = 12345;
};

// Deterministic design in [0,1]^dim: anchors first (centre, then for each
// dimension the two face edges with all other dims at 0.5), then LHS draws.
std::vector<std::vector<double>> buildDesign(int dim, const ModelConfig& cfg);

// Likelihood weights; degenerate cost spread -> uniform weights.
std::vector<double> likelihoodWeights(const std::vector<double>& costs,
                                      const ModelConfig& cfg);

// One SIRS round: resample indices by weight (systematic), smooth with a
// per-dimension Gaussian of bandwidth kdeScale * weightedStd * n^(-1/(d+4)),
// clip to [0,1]. Deterministic via roundSeed.
std::vector<std::vector<double>> refineSamples(const std::vector<std::vector<double>>& theta,
                                               const std::vector<double>& costs,
                                               int nNew,
                                               const ModelConfig& cfg,
                                               std::uint64_t roundSeed);

struct ModelComponent {
    double weight = 0.0;  // likelihood-mass share in [0,1], sums to 1
    int    n = 0;         // assigned sample count
    std::vector<double> mean;              // weighted centroid (normalised theta)
    std::vector<std::vector<double>> cov;  // shrunk weighted covariance, d x d
    std::vector<double> eigenvalues;       // descending, of cov
    double costMin = 0.0, costMax = 0.0, costMean = 0.0;
};

struct JointLikelihoodModel {
    int dim = 0;
    std::vector<ModelComponent> comps;
    std::vector<std::vector<double>> thetas;  // every evaluated point
    std::vector<double> costs;                // matching costs

    // Internal: per-component eigenvector matrices (columns), used by
    // densityAt; not part of the JSON dump.
    std::vector<std::vector<std::vector<double>>> eigvecsStore;

    // Mixture density at theta (components weighted by likelihood mass).
    double densityAt(const std::vector<double>& theta) const;

    // Human/machine-readable dump. paramNames/slotIds interpret component
    // means per managed parameter (may be empty).
    std::string toJson(const std::vector<std::string>& slotIds,
                       const std::vector<std::string>& paramNames) const;
};

// Weighted k-means with informative farthest-point seeding (start at the
// max-weight sample; each new centroid maximises weight * min-distance),
// Lloyd iterations to convergence (bounded), shrunk per-component Gaussians.
JointLikelihoodModel fitJointModel(const std::vector<std::vector<double>>& theta,
                                   const std::vector<double>& costs,
                                   const ModelConfig& cfg);

}  // namespace heddle::mo