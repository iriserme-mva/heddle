// Sampling primitives implementation (see mo_sampler.hpp).
#include "heddle/mo_sampler.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

namespace heddle {
namespace mo {
namespace {

// Cross-platform deterministic uniform in [0,1) from mt19937 raw output:
// the engine's word sequence is fully specified by the standard, and the
// >>8 / 2^24 mapping avoids distribution-implementation differences.
double u01(std::mt19937& g) { return double(g() >> 8) * (1.0 / 16777216.0); }

double radicalInverse(int i, int base) {
    double r = 0.0, f = 1.0;
    while (i > 0) {
        f /= double(base);
        r += f * double(i % base);
        i /= base;
    }
    return r;
}

const int kHaltonBases[25] = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41,
                              43, 47, 53, 59, 61, 67, 71, 73, 79, 83, 89, 97};

} // namespace

std::vector<std::vector<double>> latinHypercube(int n, int dims, unsigned seed) {
    std::vector<std::vector<double>> pts;
    if (n <= 0 || dims <= 0) return pts;
    std::mt19937 g(seed);
    pts.assign(static_cast<size_t>(n), std::vector<double>(static_cast<size_t>(dims), 0.0));
    for (int d = 0; d < dims; ++d) {
        std::vector<int> perm(static_cast<size_t>(n));
        std::iota(perm.begin(), perm.end(), 0);
        for (int i = n - 1; i > 0; --i) {
            int j = static_cast<int>(u01(g) * double(i + 1));
            if (j > i) j = i; // guard against rounding at the boundary
            std::swap(perm[static_cast<size_t>(i)], perm[static_cast<size_t>(j)]);
        }
        for (int i = 0; i < n; ++i)
            pts[static_cast<size_t>(i)][static_cast<size_t>(d)] =
                (double(perm[static_cast<size_t>(i)]) + u01(g)) / double(n);
    }
    return pts;
}

std::vector<std::vector<double>> halton(int n, int dims, int skip) {
    std::vector<std::vector<double>> pts;
    if (n <= 0 || dims <= 0) return pts;
    pts.assign(static_cast<size_t>(n), std::vector<double>(static_cast<size_t>(dims), 0.0));
    for (int d = 0; d < dims; ++d) {
        const int base = kHaltonBases[std::min(d, 24)];
        for (int i = 0; i < n; ++i)
            pts[static_cast<size_t>(i)][static_cast<size_t>(d)] =
                radicalInverse(i + 1 + std::max(0, skip), base);
    }
    return pts;
}

void scaleToBounds(std::vector<std::vector<double>>& pts,
                   const std::vector<std::pair<double, double>>& bounds) {
    for (auto& p : pts) {
        for (size_t d = 0; d < p.size() && d < bounds.size(); ++d) {
            const double lo = bounds[d].first, hi = bounds[d].second;
            p[d] = lo + p[d] * (hi - lo);
        }
    }
}

} // namespace mo
} // namespace heddle