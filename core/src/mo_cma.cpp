// CMA-ES implementation (see mo_cma.hpp for the contract).
#include "heddle/mo_cma.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

namespace heddle {
namespace mo {
namespace {

constexpr double kPi = 3.14159265358979323846;

// Cross-platform deterministic uniform [0,1) from mt19937 raw output.
double u01(std::mt19937& g) { return double(g() >> 8) * (1.0 / 16777216.0); }

// Box-Muller normals from the same deterministic stream.
struct NormalGen {
    std::mt19937 g;
    bool hasSpare = false;
    double spare = 0.0;
    explicit NormalGen(unsigned seed) : g(seed) {}
    double next() {
        if (hasSpare) { hasSpare = false; return spare; }
        double u1 = u01(g);
        while (u1 <= 1e-300) u1 = u01(g);
        const double u2 = u01(g);
        const double r = std::sqrt(-2.0 * std::log(u1));
        const double th = 2.0 * kPi * u2;
        spare = r * std::sin(th);
        hasSpare = true;
        return r * std::cos(th);
    }
};

// Jacobi eigendecomposition of a symmetric matrix (cyclic sweeps).
// w ascending; columns of v are the matching eigenvectors.
void jacobiEigen(std::vector<std::vector<double>> a,
                 std::vector<double>* wOut,
                 std::vector<std::vector<double>>* vOut) {
    const int n = static_cast<int>(a.size());
    wOut->clear();
    vOut->clear();
    if (n == 0) return;
    std::vector<std::vector<double>> v(static_cast<size_t>(n),
                                       std::vector<double>(static_cast<size_t>(n), 0.0));
    for (int i = 0; i < n; ++i) v[static_cast<size_t>(i)][static_cast<size_t>(i)] = 1.0;
    double scale = 0.0;
    for (int i = 0; i < n; ++i)
        scale = std::max(scale, std::fabs(a[static_cast<size_t>(i)][static_cast<size_t>(i)]));
    if (scale <= 0.0) scale = 1.0;
    for (int sweep = 0; sweep < 100; ++sweep) {
        double off = 0.0;
        for (int i = 0; i + 1 < n; ++i)
            for (int j = i + 1; j < n; ++j)
                off = std::max(off, std::fabs(a[static_cast<size_t>(i)][static_cast<size_t>(j)]));
        if (off <= 1e-14 * scale) break;
        for (int p = 0; p + 1 < n; ++p) {
            for (int q = p + 1; q < n; ++q) {
                const auto& apq = a[static_cast<size_t>(p)][static_cast<size_t>(q)];
                if (std::fabs(apq) <= 1e-300) continue;
                const double tau = (a[static_cast<size_t>(q)][static_cast<size_t>(q)] -
                                    a[static_cast<size_t>(p)][static_cast<size_t>(p)]) / (2.0 * apq);
                const double t = (tau >= 0.0 ? 1.0 : -1.0) /
                                 (std::fabs(tau) + std::sqrt(tau * tau + 1.0));
                const double c = 1.0 / std::sqrt(t * t + 1.0);
                const double s = t * c;
                for (int k = 0; k < n; ++k) {
                    const double akp = a[static_cast<size_t>(k)][static_cast<size_t>(p)];
                    const double akq = a[static_cast<size_t>(k)][static_cast<size_t>(q)];
                    a[static_cast<size_t>(k)][static_cast<size_t>(p)] = c * akp - s * akq;
                    a[static_cast<size_t>(k)][static_cast<size_t>(q)] = s * akp + c * akq;
                }
                for (int k = 0; k < n; ++k) {
                    const double apk = a[static_cast<size_t>(p)][static_cast<size_t>(k)];
                    const double aqk = a[static_cast<size_t>(q)][static_cast<size_t>(k)];
                    a[static_cast<size_t>(p)][static_cast<size_t>(k)] = c * apk - s * aqk;
                    a[static_cast<size_t>(q)][static_cast<size_t>(k)] = s * apk + c * aqk;
                }
                for (int k = 0; k < n; ++k) {
                    const double vkp = v[static_cast<size_t>(k)][static_cast<size_t>(p)];
                    const double vkq = v[static_cast<size_t>(k)][static_cast<size_t>(q)];
                    v[static_cast<size_t>(k)][static_cast<size_t>(p)] = c * vkp - s * vkq;
                    v[static_cast<size_t>(k)][static_cast<size_t>(q)] = s * vkp + c * vkq;
                }
            }
        }
    }
    wOut->assign(static_cast<size_t>(n), 0.0);
    for (int i = 0; i < n; ++i) (*wOut)[static_cast<size_t>(i)] = a[static_cast<size_t>(i)][static_cast<size_t>(i)];
    std::vector<int> idx(static_cast<size_t>(n));
    std::iota(idx.begin(), idx.end(), 0);
    std::sort(idx.begin(), idx.end(), [&](int x, int y) { return (*wOut)[static_cast<size_t>(x)] < (*wOut)[static_cast<size_t>(y)]; });
    std::vector<double> w2(static_cast<size_t>(n));
    std::vector<std::vector<double>> v2(static_cast<size_t>(n),
                                        std::vector<double>(static_cast<size_t>(n), 0.0));
    for (int j = 0; j < n; ++j) {
        w2[static_cast<size_t>(j)] = (*wOut)[static_cast<size_t>(idx[static_cast<size_t>(j)])];
        for (int i = 0; i < n; ++i)
            v2[static_cast<size_t>(i)][static_cast<size_t>(j)] =
                v[static_cast<size_t>(i)][static_cast<size_t>(idx[static_cast<size_t>(j)])];
    }
    *wOut = w2;
    *vOut = v2;
}

} // namespace

CmaResult cmaMinimize(const CostFn& f, const std::vector<double>& x0, const CmaConfig& cfg) {
    CmaResult res;
    const int n = static_cast<int>(x0.size());
    if (n == 0) { res.converged = true; return res; }

    auto clip = [&](std::vector<double>& x) {
        const int nb = static_cast<int>(cfg.bounds.size());
        for (int i = 0; i < n && i < nb; ++i) {
            if (x[static_cast<size_t>(i)] < cfg.bounds[static_cast<size_t>(i)].first)
                x[static_cast<size_t>(i)] = cfg.bounds[static_cast<size_t>(i)].first;
            else if (x[static_cast<size_t>(i)] > cfg.bounds[static_cast<size_t>(i)].second)
                x[static_cast<size_t>(i)] = cfg.bounds[static_cast<size_t>(i)].second;
        }
    };

    std::vector<double> bestX = x0;
    clip(bestX);
    double bestFx = f(bestX);
    ++res.evals;
    res.history.push_back({res.evals, bestFx});

    // --- tutorial defaults ---------------------------------------------------
    const int lambda = std::max(4, 4 + static_cast<int>(std::floor(3.0 * std::log(double(n)))));
    const int mu = lambda / 2;
    std::vector<double> w(static_cast<size_t>(mu), 0.0);
    double wsum = 0.0;
    for (int i = 0; i < mu; ++i) {
        w[static_cast<size_t>(i)] = std::log(mu + 0.5) - std::log(double(i + 1));
        wsum += w[static_cast<size_t>(i)];
    }
    for (double& wi : w) wi /= wsum;
    double mueff = 0.0;
    for (double wi : w) mueff += wi * wi;
    mueff = 1.0 / mueff;

    const double cc = (4.0 + mueff / n) / (n + 4.0 + 2.0 * mueff / n);
    const double cs = (mueff + 2.0) / ((n + 2.0) * (n + 2.0) + mueff);
    const double ds = 1.0 + cs + 2.0 * std::max(0.0, std::sqrt((mueff - 1.0) / (n + 1.0)) - 1.0);
    const double c1 = 2.0 / ((n + 1.3) * (n + 1.3) + mueff);
    const double cmu = std::min(1.0 - c1,
        2.0 * (mueff - 2.0 + 1.0 / mueff) / ((n + 2.0) * (n + 2.0) + mueff));
    const double chiN = std::sqrt(double(n)) * (1.0 - 1.0 / (4.0 * n) + 1.0 / (21.0 * n * n));
    const double pathScale = std::sqrt(cs * (2.0 - cs) * mueff);
    const double pcScale = std::sqrt(cc * (2.0 - cc) * mueff);
    const double hThreshBase = 1.0 + 2.0 * std::max(0.0, std::sqrt((mueff - 1.0) / (n + 1.0)) - 1.0);

    std::vector<double> m = bestX;
    std::vector<double> pc(static_cast<size_t>(n), 0.0), ps(static_cast<size_t>(n), 0.0);
    std::vector<std::vector<double>> C(static_cast<size_t>(n),
                                       std::vector<double>(static_cast<size_t>(n), 0.0));
    for (int i = 0; i < n; ++i) C[static_cast<size_t>(i)][static_cast<size_t>(i)] = 1.0;
    double sigma = cfg.sigma0;

    NormalGen rng(cfg.seed);
    int gens = 0;
    int lastImproveGen = 0;
    bool converged = false;

    while (res.evals < cfg.maxEvals) {
        const long long roomLL = std::min<long long>(lambda, cfg.maxEvals - res.evals);
        const int room = static_cast<int>(roomLL);

        // --- eigendecomposition of C, then sample + evaluate the generation --
        std::vector<double> eigVals;
        std::vector<std::vector<double>> B;
        jacobiEigen(C, &eigVals, &B);
        std::vector<double> D(static_cast<size_t>(n));
        for (int j = 0; j < n; ++j)
            D[static_cast<size_t>(j)] = std::sqrt(std::max(eigVals[static_cast<size_t>(j)], 1e-20));

        std::vector<std::vector<double>> pop(static_cast<size_t>(room),
                                             std::vector<double>(static_cast<size_t>(n)));
        std::vector<double> fxs(static_cast<size_t>(room), 0.0);
        for (int i = 0; i < room; ++i) {
            std::vector<double> z(static_cast<size_t>(n));
            for (int j = 0; j < n; ++j) z[static_cast<size_t>(j)] = rng.next();
            for (int k = 0; k < n; ++k) {
                double acc = 0.0;
                for (int j = 0; j < n; ++j)
                    acc += B[static_cast<size_t>(k)][static_cast<size_t>(j)] *
                           D[static_cast<size_t>(j)] * z[static_cast<size_t>(j)];
                pop[static_cast<size_t>(i)][static_cast<size_t>(k)] = m[static_cast<size_t>(k)] + sigma * acc;
            }
            clip(pop[static_cast<size_t>(i)]);
            fxs[static_cast<size_t>(i)] = f(pop[static_cast<size_t>(i)]);
            ++res.evals;
            if (fxs[static_cast<size_t>(i)] < bestFx) {
                bestFx = fxs[static_cast<size_t>(i)];
                bestX = pop[static_cast<size_t>(i)];
                lastImproveGen = gens;
            }
        }
        const bool partial = (room < lambda);
        if (partial) break; // budget cut mid-generation: no distribution update

        // --- sort; elites -----------------------------------------------------
        std::vector<int> ord(static_cast<size_t>(lambda));
        std::iota(ord.begin(), ord.end(), 0);
        std::sort(ord.begin(), ord.end(),
                  [&](int a, int b) { return fxs[static_cast<size_t>(a)] < fxs[static_cast<size_t>(b)]; });

        std::vector<double> mNew(static_cast<size_t>(n), 0.0);
        for (int i = 0; i < mu; ++i) {
            const auto& xp = pop[static_cast<size_t>(ord[static_cast<size_t>(i)])];
            for (int k = 0; k < n; ++k)
                mNew[static_cast<size_t>(k)] += w[static_cast<size_t>(i)] * xp[static_cast<size_t>(k)];
        }
        std::vector<double> y(static_cast<size_t>(n));
        for (int k = 0; k < n; ++k)
            y[static_cast<size_t>(k)] = (mNew[static_cast<size_t>(k)] - m[static_cast<size_t>(k)]) / sigma;

        // --- evolution path (C^{-1/2} y = B (B^T y / D)) + h_sigma ------------
        std::vector<double> psNew(static_cast<size_t>(n));
        for (int k = 0; k < n; ++k) {
            double s = 0.0;
            for (int j = 0; j < n; ++j) {
                double bt = 0.0;
                for (int kk = 0; kk < n; ++kk)
                    bt += B[static_cast<size_t>(kk)][static_cast<size_t>(j)] * y[static_cast<size_t>(kk)];
                s += B[static_cast<size_t>(k)][static_cast<size_t>(j)] * (bt / D[static_cast<size_t>(j)]);
            }
            psNew[static_cast<size_t>(k)] = (1.0 - cs) * ps[static_cast<size_t>(k)] + pathScale * s;
        }
        double psNorm = 0.0;
        for (double v : psNew) psNorm += v * v;
        psNorm = std::sqrt(psNorm);
        const double denom = std::sqrt(1.0 - std::pow(1.0 - cs, 2.0 * double(gens + 1)));
        // h_sigma gates BOTH the sigma and the pc updates (tutorial). OFF
        // by default: deterministic objectives must never lock out (see
        // CmaConfig::useHSigma for the probe-found failure mode).
        const double hSigma = cfg.useHSigma
            ? ((psNorm / denom < chiN * hThreshBase) ? 1.0 : 0.0)
            : 1.0;
        ps = psNew;

        // Elite shifts for the rank-mu covariance update, with the
        // PRE-update sigma (all sampling-time quantities stay consistent).
        std::vector<std::vector<double>> ys(static_cast<size_t>(mu),
                                            std::vector<double>(static_cast<size_t>(n)));
        for (int t = 0; t < mu; ++t) {
            const auto& xp = pop[static_cast<size_t>(ord[static_cast<size_t>(t)])];
            for (int k = 0; k < n; ++k)
                ys[static_cast<size_t>(t)][static_cast<size_t>(k)] =
                    (xp[static_cast<size_t>(k)] - m[static_cast<size_t>(k)]) / sigma;
        }

        // --- step-size + path updates ------------------------------------------
        if (hSigma > 0.5)
            sigma *= std::exp((cs / ds) * (psNorm / chiN - 1.0));
        for (int k = 0; k < n; ++k)
            pc[static_cast<size_t>(k)] = (1.0 - cc) * pc[static_cast<size_t>(k)] +
                                         hSigma * pcScale * y[static_cast<size_t>(k)];

        // --- covariance update --------------------------------------------------
        const double deltaH = hSigma * cs * (2.0 - cs);
        const double cTot = std::max(0.0, 1.0 - c1 - cmu + c1 * deltaH);
        for (int i = 0; i < n; ++i) {
            for (int j = 0; j < n; ++j) {
                double sum = cTot * C[static_cast<size_t>(i)][static_cast<size_t>(j)] +
                             c1 * pc[static_cast<size_t>(i)] * pc[static_cast<size_t>(j)];
                for (int t = 0; t < mu; ++t)
                    sum += cmu * w[static_cast<size_t>(t)] *
                           ys[static_cast<size_t>(t)][static_cast<size_t>(i)] *
                           ys[static_cast<size_t>(t)][static_cast<size_t>(j)];
                C[static_cast<size_t>(i)][static_cast<size_t>(j)] = sum;
            }
        }
        m = mNew;
        ++gens;
        res.history.push_back({res.evals, bestFx});

        // --- stopping conditions ------------------------------------------------
        double maxEig = 0.0;
        for (double e : eigVals) maxEig = std::max(maxEig, e);
        if (sigma * std::sqrt(std::max(maxEig, 0.0)) < cfg.tol) { converged = true; break; }
        if (cfg.stagnationLimit > 0 && gens - lastImproveGen >= cfg.stagnationLimit) {
            converged = true;
            break;
        }
    }

    res.x = bestX;
    res.fx = bestFx;
    res.generations = gens;
    res.converged = converged;
    return res;
}

} // namespace mo
} // namespace heddle