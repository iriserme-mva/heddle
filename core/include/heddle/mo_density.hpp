// F3 density/validity model for the match family (docs/MATCH_FAMILY.md
// R6: "match the FAMILY, not the average"; folder mode: ANY sounds).
//
// v0 = k-nearest-neighbour mean L2 distance over normalized feature
// vectors: the "plausible member of the family" score. Lower = more
// family-like. Features are per-file vectors (folder mode v0: 24
// log-band spectra in dB, each file RMS-normalized to -18 dBFS before
// extraction, so sample rate / channel count / length / level are all
// normalized away - a quiet field recording and a loud master are
// comparable). Pure C++17, deterministic, no dependencies.
#pragma once

#include <vector>

namespace heddle {
namespace mo {

struct DensityModel {
    std::vector<std::vector<double>> points; // feature vectors (all same dim);
                                             // Z-SCORED when dimMean is set
    std::vector<double> dimMean;             // F1-v2: per-dim family means
    std::vector<double> dimStd;              // F1-v2: per-dim family stds
                                             // (>=1e-12; both empty = raw v0 mode)
    int k = 5;                               // neighbours (clamped to n at query)
};

// Build a model. Throws std::invalid_argument on: empty feature set,
// empty/ragged vectors, k < 1.
DensityModel buildDensityModel(const std::vector<std::vector<double>>& features,
                               int k = 5);

// F1-v2: z-scored model - every dimension standardized across the family
// (constant dims -> std 1.0, contributing 0), so heterogeneous feature
// blocks (dB spectra, ms-scale envelope stats, bounded side/energy dims)
// contribute comparably to the kNN L2. Stats are stored for the query
// transform. Same throw contract as buildDensityModel.
DensityModel buildDensityModelZ(const std::vector<std::vector<double>>& features,
                                int k = 5);

// Mean L2 distance from q to its k nearest model points (k clamped to
// [1, points.size()]). Throws std::invalid_argument on an empty model or
// dimension mismatch.
double knnMeanDistance(const DensityModel& model, const std::vector<double>& q);

// F1-v2: z-aware query - transforms q with the model's stats (raw query
// when stats are empty, i.e. a v0 model) and scores it against the model.
// Same throw contract.
double densityDistance(const DensityModel& model, const std::vector<double>& q);

// Distance from q to its single nearest model point (<= knnMeanDistance
// always). Same throw contract.
double nearestDistance(const DensityModel& model, const std::vector<double>& q);

} // namespace mo
} // namespace heddle