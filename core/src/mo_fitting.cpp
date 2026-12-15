// F2 - fitting core implementation (see mo_fitting.hpp for the contract).
#include "heddle/mo_fitting.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace heddle {
namespace mo {
namespace {

double rmsOf(const std::vector<double>& v) {
    if (v.empty()) return 0.0;
    double s = 0.0;
    for (double d : v) s += d * d;
    return std::sqrt(s / v.size());
}

} // namespace

std::vector<double> bellChainResponse(const std::vector<EqBand>& bands,
                                      const std::vector<double>& freqs) {
    std::vector<double> out(freqs.size(), 0.0);
    for (const auto& bd : bands) {
        if (!(bd.freqHz > 0.0) || !(bd.q > 0.0))
            throw std::invalid_argument("mo::bellChainResponse: freqHz and q must be > 0");
        const double sigmaOct = 1.0 / (2.0 * bd.q);
        for (size_t i = 0; i < freqs.size(); ++i) {
            if (!(freqs[i] > 0.0)) continue;
            const double d = std::log2(freqs[i] / bd.freqHz);
            const double t = d / sigmaOct;
            out[i] += bd.gainDb * std::exp(-0.5 * t * t);
        }
    }
    return out;
}

BellFitResult fitBellChain(const std::vector<double>& targetDb,
                           const std::vector<double>& freqs,
                           const BellFitConfig& cfg) {
    if (targetDb.empty() || freqs.empty() || targetDb.size() != freqs.size())
        throw std::invalid_argument("mo::fitBellChain: target/freqs must be non-empty and equal size");
    if (cfg.maxBands <= 0 || cfg.qChoices.empty())
        throw std::invalid_argument("mo::fitBellChain: maxBands >= 1 and non-empty qChoices required");

    BellFitResult res;
    std::vector<EqBand> placed;
    std::vector<double> residual(targetDb.size(), 0.0);
    double curRms = 0.0;
    auto recompute = [&]() {
        const auto resp = bellChainResponse(placed, freqs);
        for (size_t i = 0; i < targetDb.size(); ++i) residual[i] = targetDb[i] - resp[i];
        curRms = rmsOf(residual);
    };
    recompute();

    while (res.bands.size() < static_cast<size_t>(cfg.maxBands) && curRms > cfg.stopResidualRmsDb) {
        // largest |residual| point -> next bell candidate
        size_t k = 0;
        double bestAbs = std::fabs(residual[0]);
        for (size_t i = 1; i < residual.size(); ++i) {
            const double av = std::fabs(residual[i]);
            if (av > bestAbs) { bestAbs = av; k = i; }
        }
        if (bestAbs < cfg.minGainDb) break; // nothing worth placing

        // best Q by whole-curve residual after subtracting the candidate
        double bestRms = curRms;
        double bestQ = cfg.qChoices.front();
        for (double q : cfg.qChoices) {
            std::vector<EqBand> probe = placed;
            probe.push_back(EqBand{freqs[k], residual[k], q});
            const auto resp = bellChainResponse(probe, freqs);
            std::vector<double> r2(targetDb.size());
            for (size_t i = 0; i < targetDb.size(); ++i) r2[i] = targetDb[i] - resp[i];
            const double rr = rmsOf(r2);
            if (rr < bestRms) { bestRms = rr; bestQ = q; }
        }
        if (bestRms >= curRms - 1e-12) break; // no bell can improve: stop (monotone)

        placed.push_back(EqBand{freqs[k], residual[k], bestQ});
        res.bands = placed;
        recompute();
    }
    res.residualRmsDb = curRms;
    return res;
}

OptimizerResult optimize(const CostFn& cost,
                         const std::vector<double>& theta0,
                         const OptimizerConfig& cfg) {
    OptimizerResult r;
    r.theta = theta0;
    if (theta0.empty()) { r.converged = true; return r; }
    r.cost = cost(theta0);
    ++r.evals;

    std::vector<double> step(theta0.size(), cfg.startStep);
    while (r.evals < cfg.maxEvals) {
        bool allSmall = true;
        for (double s : step)
            if (s > cfg.minStep) { allSmall = false; break; }
        if (allSmall) { r.converged = true; break; }

        std::vector<double> bestTheta = r.theta;
        double bestCost = r.cost;
        bool improved = false;
        for (size_t i = 0; i < r.theta.size() && r.evals < cfg.maxEvals; ++i) {
            for (int side = 0; side < 2; ++side) {
                const double sgn = (side == 0) ? 1.0 : -1.0;
                std::vector<double> cand = r.theta;
                const double raw = cand[i] + sgn * step[i];
                cand[i] = (i < cfg.bounds.size())
                    ? std::min(std::max(raw, cfg.bounds[i].first), cfg.bounds[i].second)
                    : raw;
                const double c = cost(cand);
                ++r.evals;
                if (c < bestCost - 1e-15) { bestCost = c; bestTheta = cand; improved = true; }
                if (r.evals >= cfg.maxEvals) break;
            }
        }
        if (improved) {
            r.theta = bestTheta;
            r.cost = bestCost;
        } else {
            for (double& s : step) s *= cfg.shrink;
        }
    }
    return r;
}

} // namespace mo
} // namespace heddle