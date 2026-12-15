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
    std::vector<std::vector<double>> points; // feature vectors (all same dim)
    int k = 5;                               // neighbours (clamped to n at query)
};

// Build a model. Throws std::invalid_argument on: empty feature set,
// empty/ragged vectors, k < 1.
DensityModel buildDensityModel(const std::vector<std::vector<double>>& features,
                               int k = 5);

// Mean L2 distance from q to its k nearest model points (k clamped to
// [1, points.size()]). Throws std::invalid_argument on an empty model or
// dimension mismatch.
double knnMeanDistance(const DensityModel& model, const std::vector<double>& q);

// Distance from q to its single nearest model point (<= knnMeanDistance
// always). Same throw contract.
double nearestDistance(const DensityModel& model, const std::vector<double>& q);

} // namespace mo
} // namespace heddle