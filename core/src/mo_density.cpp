// F3 density/validity model implementation (see mo_density.hpp).
#include "heddle/mo_density.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace heddle {
namespace mo {
namespace {

double l2(const std::vector<double>& a, const std::vector<double>& b) {
    double s = 0.0;
    for (size_t i = 0; i < a.size(); ++i) {
        const double d = a[i] - b[i];
        s += d * d;
    }
    return std::sqrt(s);
}

void validateQuery(const DensityModel& model, const std::vector<double>& q) {
    if (model.points.empty())
        throw std::invalid_argument("mo density: empty model");
    if (q.empty() || q.size() != model.points[0].size())
        throw std::invalid_argument("mo density: query dimension mismatch");
}

} // namespace

DensityModel buildDensityModel(const std::vector<std::vector<double>>& features,
                               int k) {
    if (features.empty())
        throw std::invalid_argument("mo::buildDensityModel: empty feature set");
    if (k < 1)
        throw std::invalid_argument("mo::buildDensityModel: k must be >= 1");
    const size_t dim = features[0].size();
    if (dim == 0)
        throw std::invalid_argument("mo::buildDensityModel: empty feature vector");
    for (const auto& f : features)
        if (f.size() != dim)
            throw std::invalid_argument("mo::buildDensityModel: ragged features");
    DensityModel m;
    m.points = features;
    m.k = k;
    return m;
}

DensityModel buildDensityModelZ(const std::vector<std::vector<double>>& features,
                                int k) {
    if (features.empty())
        throw std::invalid_argument("mo::buildDensityModelZ: empty feature set");
    if (k < 1)
        throw std::invalid_argument("mo::buildDensityModelZ: k must be >= 1");
    const size_t dim = features[0].size();
    if (dim == 0)
        throw std::invalid_argument("mo::buildDensityModelZ: empty feature vector");
    for (const auto& f : features)
        if (f.size() != dim)
            throw std::invalid_argument("mo::buildDensityModelZ: ragged features");
    const size_t n = features.size();
    DensityModel m;
    m.k = k;
    m.dimMean.assign(dim, 0.0);
    m.dimStd.assign(dim, 1.0);
    for (size_t d = 0; d < dim; ++d) {
        double s = 0.0;
        for (const auto& f : features) s += f[d];
        const double mean = s / double(n);
        double v = 0.0;
        for (const auto& f : features) { const double e = f[d] - mean; v += e * e; }
        const double sd = std::sqrt(v / double(n));
        m.dimMean[d] = mean;
        m.dimStd[d] = (sd > 1e-12) ? sd : 1.0;   // constant dim -> contributes 0
    }
    m.points.resize(n, std::vector<double>(dim, 0.0));
    for (size_t i = 0; i < n; ++i)
        for (size_t d = 0; d < dim; ++d)
            m.points[i][d] = (features[i][d] - m.dimMean[d]) / m.dimStd[d];
    return m;
}

double densityDistance(const DensityModel& model, const std::vector<double>& q) {
    validateQuery(model, q);
    if (model.dimMean.empty())
        return knnMeanDistance(model, q);   // raw v0 model
    std::vector<double> z(q.size());
    for (size_t i = 0; i < q.size(); ++i)
        z[i] = (q[i] - model.dimMean[i]) / model.dimStd[i];
    return knnMeanDistance(model, z);
}

double knnMeanDistance(const DensityModel& model, const std::vector<double>& q) {
    validateQuery(model, q);
    std::vector<double> dists;
    dists.reserve(model.points.size());
    for (const auto& p : model.points) dists.push_back(l2(p, q));
    int k = std::max(1, std::min(model.k, static_cast<int>(dists.size())));
    // partial sort: the k-1'th position gets its sorted slot, everything
    // before it is <= it (order within the prefix irrelevant for the sum)
    std::nth_element(dists.begin(), dists.begin() + (k - 1), dists.end());
    double s = 0.0;
    for (int i = 0; i < k; ++i) s += dists[static_cast<size_t>(i)];
    return s / static_cast<double>(k);
}

double nearestDistance(const DensityModel& model, const std::vector<double>& q) {
    validateQuery(model, q);
    double best = -1.0;
    for (const auto& p : model.points) {
        const double d = l2(p, q);
        if (best < 0.0 || d < best) best = d;
    }
    return best;
}

} // namespace mo
} // namespace heddle