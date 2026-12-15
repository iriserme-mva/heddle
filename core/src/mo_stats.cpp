// Statistical significance primitives implementation (see mo_stats.hpp).
#include "heddle/mo_stats.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

namespace heddle {
namespace mo {
namespace {

double u01(std::mt19937& g) { return double(g() >> 8) * (1.0 / 16777216.0); }

// Percentile with linear interpolation (numpy 'linear' convention).
double percentile(std::vector<double> v, double q) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    const double pos = q * double(v.size() - 1);
    const size_t i = static_cast<size_t>(std::floor(pos));
    const double frac = pos - double(i);
    const size_t j = std::min(i + 1, v.size() - 1);
    return v[i] * (1.0 - frac) + v[j] * frac;
}

} // namespace

Interval bootstrapMeanCI(const std::vector<double>& samples, unsigned seed,
                         int B, double alpha) {
    Interval ci;
    if (samples.empty() || B < 2) return ci;
    std::mt19937 g(seed);
    const size_t n = samples.size();
    std::vector<double> means(static_cast<size_t>(B), 0.0);
    for (int b = 0; b < B; ++b) {
        double s = 0.0;
        for (size_t i = 0; i < n; ++i)
            s += samples[static_cast<size_t>(u01(g) * double(n)) % n];
        means[static_cast<size_t>(b)] = s / double(n);
    }
    ci.lo = percentile(means, alpha / 2.0);
    ci.hi = percentile(means, 1.0 - alpha / 2.0);
    return ci;
}

Interval wilsonInterval(int successes, int trials, double z) {
    Interval ci;
    if (trials <= 0) return ci;
    const double n = double(trials);
    const double p = double(successes) / n;
    const double z2 = z * z;
    const double denom = 1.0 + z2 / n;
    const double center = p + z2 / (2.0 * n);
    const double spread = z * std::sqrt(p * (1.0 - p) / n + z2 / (4.0 * n * n));
    ci.lo = std::max(0.0, (center - spread) / denom);
    ci.hi = std::min(1.0, (center + spread) / denom);
    return ci;
}

MultiStartSummary multiStartSummary(const std::vector<double>& costs,
                                    const std::vector<std::vector<double>>& thetas) {
    MultiStartSummary s;
    if (costs.empty()) return s;
    s.best = *std::min_element(costs.begin(), costs.end());
    s.worst = *std::max_element(costs.begin(), costs.end());
    s.median = percentile(costs, 0.5);
    s.iqr = percentile(costs, 0.75) - percentile(costs, 0.25);

    if (thetas.size() == costs.size() && !thetas.empty()) {
        const size_t k = thetas[0].size();
        s.thetaStd.assign(k, 0.0);
        for (size_t d = 0; d < k; ++d) {
            double mean = 0.0;
            for (const auto& t : thetas) mean += t[d];
            mean /= double(thetas.size());
            double var = 0.0;
            for (const auto& t : thetas) {
                const double dd = t[d] - mean;
                var += dd * dd;
            }
            s.thetaStd[d] = std::sqrt(var / double(thetas.size()));
        }
        double stdSum = 0.0;
        for (double v : s.thetaStd) stdSum += v;
        s.thetaStdMean = s.thetaStd.empty() ? 0.0 : stdSum / s.thetaStd.size();

        double sum = 0.0;
        int cnt = 0;
        for (size_t i = 0; i < thetas.size(); ++i)
            for (size_t j = i + 1; j < thetas.size(); ++j) {
                double acc = 0.0;
                for (size_t d = 0; d < k && d < thetas[i].size(); ++d) {
                    const double dd = thetas[i][d] - thetas[j][d];
                    acc += dd * dd;
                }
                sum += std::sqrt(acc);
                ++cnt;
            }
        s.meanPairwiseL2 = cnt ? sum / double(cnt) : 0.0;
    }
    return s;
}

} // namespace mo
} // namespace heddle