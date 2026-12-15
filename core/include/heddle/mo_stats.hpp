// Statistical significance primitives for the match family (docs/MATCH_FAMILY.md
// R7 tooling): bootstrap CIs, Wilson intervals, multi-start summaries.
// Deterministic given seeds; pure C++17, no dependencies.
#pragma once

#include <vector>

namespace heddle {
namespace mo {

struct Interval {
    double lo = 0.0;
    double hi = 0.0;
};

// Percentile bootstrap CI (1-alpha) for the MEAN of `samples`. B resamples
// of size n, seeded -> deterministic. Empty input / B<2 -> zero interval.
Interval bootstrapMeanCI(const std::vector<double>& samples, unsigned seed,
                         int B = 2000, double alpha = 0.05);

// Wilson score interval for a binomial proportion (successes/trials).
// trials<=0 -> zero interval. z=1.96 default (95%).
Interval wilsonInterval(int successes, int trials, double z = 1.959963985);

struct MultiStartSummary {
    double best = 0.0;
    double median = 0.0;
    double worst = 0.0;
    double iqr = 0.0;              // 75th - 25th percentile of costs
    double thetaStdMean = 0.0;     // mean per-dim population std across starts
    std::vector<double> thetaStd;  // per-dim population std
    double meanPairwiseL2 = 0.0;   // theta-space spread between starts
};

// Summary across optimizer restarts: cost distribution + theta-space spread.
// thetas must match costs.size() (each entry the run's final theta);
// mismatched/empty -> cost stats only.
MultiStartSummary multiStartSummary(const std::vector<double>& costs,
                                    const std::vector<std::vector<double>>& thetas);

} // namespace mo
} // namespace heddle