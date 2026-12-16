// F2 - fitting core implementation (see mo_fitting.hpp for the contract).
#include "heddle/mo_fitting.hpp"

#include "heddle/mo_analysis.hpp"   // 00033 P2: bandSpectrum/normalizeRms
#include <algorithm>
#include <cmath>
#include <numeric>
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

MatchCurve matchCorrectionCurve(const std::vector<float>& ref,
                                const std::vector<float>& wet,
                                const SpectrumConfig& cfg,
                                double commonDbfs, int smoothPasses) {
    if (ref.empty() || wet.empty())
        throw std::invalid_argument(
            "mo::matchCorrectionCurve: empty ref or wet input");
    MatchCurve out;
    // Level offset BEFORE normalization (the fit must not chase level).
    auto rmsDb = [](const std::vector<float>& x) {
        double s = 0.0;
        for (float v : x) s += (double) v * (double) v;
        return s > 0.0 ? 10.0 * std::log10(s / (double) x.size()) : -200.0;
    };
    out.levelOffsetDb = rmsDb(ref) - rmsDb(wet);
    const std::vector<float> refN = normalizeRms(ref, commonDbfs);
    const std::vector<float> wetN = normalizeRms(wet, commonDbfs);
    const std::vector<double> sr = bandSpectrum(refN, cfg);
    const std::vector<double> sw = bandSpectrum(wetN, cfg);
    if (sr.empty() || sw.empty() || sr.size() != sw.size())
        throw std::invalid_argument(
            "mo::matchCorrectionCurve: spectrum size mismatch");
    out.correctionDb.resize(sr.size());
    for (size_t i = 0; i < sr.size(); ++i)
        out.correctionDb[i] = sr[i] - sw[i];
    for (int pass = 0; pass < smoothPasses; ++pass) {
        std::vector<double> sm(out.correctionDb);
        for (size_t i = 1; i + 1 < sm.size(); ++i)
            sm[i] = 0.25 * out.correctionDb[i - 1]
                  + 0.5 * out.correctionDb[i]
                  + 0.25 * out.correctionDb[i + 1];
        out.correctionDb.swap(sm);   // endpoints stay raw (documented)
    }
    // Band centers: geometric midpoints of the log-spaced edges (the
    // bandSpectrum layout: edges = fMin * (fMax/fMin)^(i/bands)).
    const size_t nb = out.correctionDb.size();
    out.freqsHz.resize(nb);
    for (size_t i = 0; i < nb; ++i) {
        const double e0 = cfg.fMin * std::pow(cfg.fMax / cfg.fMin,
                                              (double) i / (double) nb);
        const double e1 = cfg.fMin * std::pow(cfg.fMax / cfg.fMin,
                                              (double) (i + 1) / (double) nb);
        out.freqsHz[i] = std::sqrt(e0 * e1);
    }
    return out;
}

// --- 00033 P3: bells -> plugin band application ----------------------------

BellAssignResult assignBellsToBands(const std::vector<EqBand>& bells,
                                    int bandCount,
                                    const BandRange& range) {
    BellAssignResult res;
    if (bandCount <= 0 || bells.empty()) {
        res.droppedBells = (int) bells.size();
        return res;
    }
    // Keep the bandCount strongest bells (largest |gain|; stable sort keeps
    // fit order for ties -> deterministic selection).
    std::vector<size_t> idx(bells.size());
    std::iota(idx.begin(), idx.end(), size_t{0});
    std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) {
        return std::fabs(bells[a].gainDb) > std::fabs(bells[b].gainDb);
    });
    const int keep = std::min<int>(bandCount, (int) bells.size());
    std::vector<size_t> kept(idx.begin(), idx.begin() + keep);
    res.droppedBells = (int) bells.size() - keep;
    // Ascending frequency -> bands 1..keep (stable: equal frequencies keep
    // selection order, so the result never depends on sort internals).
    std::stable_sort(kept.begin(), kept.end(), [&](size_t a, size_t b) {
        return bells[a].freqHz < bells[b].freqHz;
    });
    res.assigned.reserve(kept.size());
    for (int i = 0; i < keep; ++i) {
        const EqBand& b = bells[kept[(size_t) i]];
        BellAssign ba;
        ba.band = i + 1;
        ba.bell = b;
        if (b.freqHz < range.freqMinHz) {
            ba.freqHzClamped = range.freqMinHz;
            ba.freqClamped = true;
        } else if (b.freqHz > range.freqMaxHz) {
            ba.freqHzClamped = range.freqMaxHz;
            ba.freqClamped = true;
        } else {
            ba.freqHzClamped = b.freqHz;
        }
        if (b.gainDb < range.gainMinDb) {
            ba.gainDbClamped = range.gainMinDb;
            ba.gainClamped = true;
        } else if (b.gainDb > range.gainMaxDb) {
            ba.gainDbClamped = range.gainMaxDb;
            ba.gainClamped = true;
        } else {
            ba.gainDbClamped = b.gainDb;
        }
        res.assigned.push_back(ba);
    }
    return res;
}

bool solveNormForPhysical(const std::vector<double>& probeNorms,
                          const std::vector<double>& probePhysicals,
                          double target, double* outNorm, bool* outClamped) {
    const size_t n = probeNorms.size();
    if (n < 2 || n != probePhysicals.size() || !std::isfinite(target))
        return false;
    for (size_t i = 0; i < n; ++i) {
        if (!std::isfinite(probeNorms[i]) || !std::isfinite(probePhysicals[i]))
            return false;
        if (probeNorms[i] < 0.0 || probeNorms[i] > 1.0) return false;
        if (i > 0 && probeNorms[i] <= probeNorms[i - 1]) return false;
    }
    // Strictly monotone physical curve (either direction).
    bool inc = true, dec = true;
    for (size_t i = 1; i < n; ++i) {
        const double d = probePhysicals[i] - probePhysicals[i - 1];
        if (d <= 0.0) inc = false;
        if (d >= 0.0) dec = false;
        if (!inc && !dec) return false;
    }
    if (outClamped != nullptr) *outClamped = false;
    // Endpoint targets clamp to the end probe (exact hit = not clamped).
    const double p0 = probePhysicals[0];
    const double pE = probePhysicals[n - 1];
    if (inc) {
        if (target < p0) {
            *outNorm = probeNorms[0];
            if (outClamped != nullptr) *outClamped = true;
            return true;
        }
        if (target > pE) {
            *outNorm = probeNorms[n - 1];
            if (outClamped != nullptr) *outClamped = true;
            return true;
        }
    } else {
        if (target > p0) {
            *outNorm = probeNorms[0];
            if (outClamped != nullptr) *outClamped = true;
            return true;
        }
        if (target < pE) {
            *outNorm = probeNorms[n - 1];
            if (outClamped != nullptr) *outClamped = true;
            return true;
        }
    }
    // Piecewise-linear interpolation inside the probed span.
    for (size_t i = 1; i < n; ++i) {
        const double a = probePhysicals[i - 1];
        const double b = probePhysicals[i];
        const bool between = (a <= b) ? (target >= a && target <= b)
                                      : (target <= a && target >= b);
        if (between) {
            const double t = (target - a) / (b - a);
            *outNorm = probeNorms[i - 1]
                     + t * (probeNorms[i] - probeNorms[i - 1]);
            return true;
        }
    }
    return false;  // unreachable: endpoint checks above cover every target
}

} // namespace mo
} // namespace heddle