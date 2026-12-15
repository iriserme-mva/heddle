#include "heddle/mo_model.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>
#include <sstream>
#include <stdexcept>

namespace heddle::mo {
namespace {

constexpr double kEps = 1e-12;
constexpr double kPiLocal = 3.14159265358979323846;

double word01(std::mt19937_64& rng) { return (rng() >> 11) * (1.0 / 9007199254740992.0); }

double quantileSorted(std::vector<double> v, double q) {
    if (v.empty()) return 0.0;
    if (v.size() == 1) return v[0];
    const double pos = q * double(v.size() - 1);
    const std::size_t i = static_cast<std::size_t>(std::floor(pos));
    const double frac = pos - double(i);
    const std::size_t j = std::min(i + 1, v.size() - 1);
    return v[i] * (1.0 - frac) + v[j] * frac;
}

// Box-Muller over mt19937_64 raw words (same cross-platform pattern as
// mo_cma: never normal_distribution - implementation-defined across stdlibs).
double normal01(std::mt19937_64& rng) {
    auto word = [&rng]() { return (rng() >> 11) * (1.0 / 9007199254740992.0); };
    double u1 = word(), u2 = word();
    if (u1 < 1e-300) u1 = 1e-300;
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * kPiLocal * u2);
}

// Stratified LHS (one point per 1/n stratum per dim, shuffled by rng).
std::vector<std::vector<double>> lhsLocal(int n, int dim, std::uint64_t seed) {
    std::vector<std::vector<double>> out(static_cast<std::size_t>(n),
                                         std::vector<double>(static_cast<std::size_t>(dim)));
    std::mt19937_64 rng(seed);
    for (int d = 0; d < dim; ++d) {
        std::vector<int> perm(static_cast<std::size_t>(n));
        std::iota(perm.begin(), perm.end(), 0);
        for (int i = n - 1; i > 0; --i) {
            const std::uint64_t j = rng() % static_cast<std::uint64_t>(i + 1);
            std::swap(perm[static_cast<std::size_t>(i)], perm[static_cast<std::size_t>(j)]);
        }
        for (int k = 0; k < n; ++k) {
            const double u = (perm[static_cast<std::size_t>(k)] + word01(rng)) / double(n);
            out[static_cast<std::size_t>(k)][static_cast<std::size_t>(d)] = u;
        }
    }
    return out;
}

// Cyclic Jacobi eigendecomposition of a symmetric matrix (same validated
// pattern as mo_cma): eigenvalues descending, eigenvectors as columns.
void jacobiEigen(std::vector<std::vector<double>> a, std::vector<double>& evals,
                 std::vector<std::vector<double>>& evecs, int maxSweeps = 100) {
    const int n = static_cast<int>(a.size());
    evals.assign(static_cast<std::size_t>(n), 0.0);
    evecs.assign(static_cast<std::size_t>(n), std::vector<double>(static_cast<std::size_t>(n), 0.0));
    for (int i = 0; i < n; ++i) evecs[static_cast<std::size_t>(i)][static_cast<std::size_t>(i)] = 1.0;
    for (int sweep = 0; sweep < maxSweeps; ++sweep) {
        double off = 0.0;
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j)
                off += a[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] *
                       a[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
        if (off < 1e-28) break;
        for (int p = 0; p < n - 1; ++p) {
            for (int q = p + 1; q < n; ++q) {
                const double apq = a[static_cast<std::size_t>(p)][static_cast<std::size_t>(q)];
                if (std::fabs(apq) < 1e-18) continue;
                const double theta = (a[static_cast<std::size_t>(q)][static_cast<std::size_t>(q)] -
                                      a[static_cast<std::size_t>(p)][static_cast<std::size_t>(p)]) /
                                     (2.0 * apq);
                const double sign = theta >= 0.0 ? 1.0 : -1.0;
                const double t = sign / (std::fabs(theta) + std::sqrt(1.0 + theta * theta));
                const double c = 1.0 / std::sqrt(1.0 + t * t);
                const double s = t * c;
                for (int k = 0; k < n; ++k) {
                    const auto kp = static_cast<std::size_t>(k);
                    const double akp = a[kp][static_cast<std::size_t>(p)];
                    const double akq = a[kp][static_cast<std::size_t>(q)];
                    a[kp][static_cast<std::size_t>(p)] = c * akp - s * akq;
                    a[kp][static_cast<std::size_t>(q)] = s * akp + c * akq;
                }
                for (int k = 0; k < n; ++k) {
                    const auto kp = static_cast<std::size_t>(p), kq = static_cast<std::size_t>(q);
                    const double apk = a[kp][static_cast<std::size_t>(k)];
                    const double aqk = a[kq][static_cast<std::size_t>(k)];
                    a[kp][static_cast<std::size_t>(k)] = c * apk - s * aqk;
                    a[kq][static_cast<std::size_t>(k)] = s * apk + c * aqk;
                }
                for (int k = 0; k < n; ++k) {
                    const auto kp = static_cast<std::size_t>(k);
                    const double vkp = evecs[kp][static_cast<std::size_t>(p)];
                    const double vkq = evecs[kp][static_cast<std::size_t>(q)];
                    evecs[kp][static_cast<std::size_t>(p)] = c * vkp - s * vkq;
                    evecs[kp][static_cast<std::size_t>(q)] = s * vkp + c * vkq;
                }
            }
        }
    }
    // sort descending by eigenvalue, permute eigenvector columns
    std::vector<int> order(static_cast<std::size_t>(n));
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
                     [&a](int x, int y) { return a[x][x] > a[y][y]; });
    std::vector<double> sortedEval(static_cast<std::size_t>(n));
    std::vector<std::vector<double>> sortedVec(static_cast<std::size_t>(n),
                                               std::vector<double>(static_cast<std::size_t>(n), 0.0));
    for (int i = 0; i < n; ++i) {
        sortedEval[static_cast<std::size_t>(i)] = a[order[static_cast<std::size_t>(i)]]
                                                 [order[static_cast<std::size_t>(i)]];
        for (int r = 0; r < n; ++r)
            sortedVec[static_cast<std::size_t>(r)][static_cast<std::size_t>(i)] =
                evecs[static_cast<std::size_t>(r)][order[static_cast<std::size_t>(i)]];
    }
    evals = std::move(sortedEval);
    evecs = std::move(sortedVec);
}

std::string escJson(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (c == '\n') o += "\\n";
        else o += c;
    }
    return o;
}

std::string num(double v) {
    std::ostringstream os;
    os.precision(9);
    os << v;
    return os.str();
}

}  // namespace

// --- public API ----------------------------------------------------------------

std::vector<std::vector<double>> buildDesign(int dim, const ModelConfig& cfg) {
    if (dim <= 0) return {};
    std::vector<std::vector<double>> pts;
    const std::size_t d = static_cast<std::size_t>(dim);
    if (cfg.addAnchors) {
        pts.emplace_back(d, 0.5);  // centre
        for (int i = 0; i < dim; ++i) {
            for (double edge : {0.0, 1.0}) {
                std::vector<double> p(d, 0.5);
                p[static_cast<std::size_t>(i)] = edge;
                pts.push_back(std::move(p));
            }
        }
    }
    if (cfg.lhsDraws > 0) {
        auto lhs = lhsLocal(cfg.lhsDraws, dim, cfg.rngSeed);
        pts.insert(pts.end(), lhs.begin(), lhs.end());
    }
    return pts;
}

std::vector<double> likelihoodWeights(const std::vector<double>& costs, const ModelConfig& cfg) {
    std::vector<double> w(costs.size(), 0.0);
    if (costs.empty()) return w;
    const auto cmin = *std::min_element(costs.begin(), costs.end());
    std::vector<double> sorted = costs;
    std::sort(sorted.begin(), sorted.end());
    double T = quantileSorted(sorted, cfg.tempQuantile) - cmin;
    const double spread = sorted.back() - sorted.front();
    if (!(T > kEps) || !(spread > kEps)) {
        std::fill(w.begin(), w.end(), 1.0 / double(w.size()));  // degenerate -> uniform, sums to 1
        return w;
    }
    double sum = 0.0;
    for (std::size_t i = 0; i < costs.size(); ++i) {
        w[i] = std::exp(-(costs[i] - cmin) / T);
        sum += w[i];
    }
    if (sum > kEps) for (double& x : w) x /= sum;
    return w;
}

std::vector<std::vector<double>> refineSamples(const std::vector<std::vector<double>>& theta,
                                               const std::vector<double>& costs,
                                               int nNew, const ModelConfig& cfg,
                                               std::uint64_t roundSeed) {
    std::vector<std::vector<double>> out;
    const std::size_t n = theta.size();
    if (n == 0 || nNew <= 0 || theta[0].empty()) return out;
    const std::size_t d = theta[0].size();
    const auto w = likelihoodWeights(costs, cfg);

    // per-dimension weighted std (for the KDE bandwidth)
    std::vector<double> wmean(d, 0.0), wstd(d, 0.0);
    double wsum = 0.0;
    for (std::size_t i = 0; i < n; ++i) wsum += w[i];
    if (wsum <= kEps) return out;
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t k = 0; k < d; ++k) wmean[k] += w[i] * theta[i][k];
    for (std::size_t k = 0; k < d; ++k) wmean[k] /= wsum;
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t k = 0; k < d; ++k) wstd[k] += w[i] * (theta[i][k] - wmean[k]) * (theta[i][k] - wmean[k]);
    for (std::size_t k = 0; k < d; ++k) wstd[k] = std::sqrt(wstd[k] / wsum);

    const double silverman = std::pow(double(n), -1.0 / (double(d) + 4.0));
    std::vector<double> h(d, 0.0);
    for (std::size_t k = 0; k < d; ++k) h[k] = std::max(cfg.kdeScale * wstd[k] * silverman, 1e-6);

    // systematic resampling by weight
    std::mt19937_64 rng(cfg.rngSeed ^ (roundSeed * 0x9E3779B97F4A7C15ull));
    std::vector<double> cum(n, 0.0);
    double acc = 0.0;
    for (std::size_t i = 0; i < n; ++i) { acc += w[i]; cum[i] = acc; }
    if (cum.back() <= kEps) return out;
    const double u0 = word01(rng) / double(nNew);
    out.reserve(static_cast<std::size_t>(nNew));
    std::size_t ci = 0;
    for (int m = 0; m < nNew; ++m) {
        const double u = std::min(u0 + double(m) / double(nNew), cum.back() - 1e-15);
        while (ci + 1 < n && cum[ci] < u) ++ci;
        std::vector<double> p(d);
        for (std::size_t k = 0; k < d; ++k) {
            const double z = normal01(rng);
            p[k] = std::clamp(theta[ci][k] + h[k] * z, 0.0, 1.0);
        }
        out.push_back(std::move(p));
    }
    return out;
}

JointLikelihoodModel fitJointModel(const std::vector<std::vector<double>>& theta,
                                   const std::vector<double>& costs, const ModelConfig& cfg) {
    JointLikelihoodModel model;
    const std::size_t n = theta.size();
    if (n == 0) return model;
    const std::size_t d = theta[0].size();
    model.dim = static_cast<int>(d);
    model.thetas = theta;
    model.costs = costs;

    const auto w = likelihoodWeights(costs, cfg);
    const int k = std::max(1, cfg.nClusters);

    // informative farthest-point seeding among the upper-weight half
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
                     [&w](std::size_t a, std::size_t b) { return w[a] > w[b]; });
    const std::size_t half = std::max<std::size_t>(1, n / 2);
    std::vector<std::size_t> cand(order.begin(), order.begin() + std::min(half, n));
    std::vector<std::size_t> seeds;
    seeds.push_back(cand[0]);  // max-weight sample
    auto dist2 = [&](std::size_t a, std::size_t b) {
        double s = 0.0;
        for (std::size_t k2 = 0; k2 < d; ++k2) {
            const double df = theta[a][k2] - theta[b][k2];
            s += df * df;
        }
        return s;
    };
    while (seeds.size() < static_cast<std::size_t>(k)) {
        std::size_t best = cand[0];
        double bestScore = -1.0;
        for (std::size_t ci : cand) {
            double dmin = std::numeric_limits<double>::max();
            for (std::size_t s : seeds) dmin = std::min(dmin, dist2(ci, s));
            const double score = w[ci] * dmin;
            if (score > bestScore) { bestScore = score; best = ci; }
        }
        seeds.push_back(best);
    }

    // weighted Lloyd iterations
    std::vector<std::vector<double>> centroids = [&seeds, &theta]() {
        std::vector<std::vector<double>> c;
        c.reserve(seeds.size());
        for (std::size_t s : seeds) c.push_back(theta[s]);
        return c;
    }();
    std::vector<std::vector<std::vector<double>>> compsEigVec;
    std::vector<int> assign(n, 0);
    std::vector<double> compWeight(k, 0.0);
    std::vector<int> compN(k, 0);
    std::vector<double> compCMin(k, 0.0), compCMax(k, 0.0), compCSum(k, 0.0);

    for (int iter = 0; iter < 64; ++iter) {
        // assign
        for (std::size_t i = 0; i < n; ++i) {
            int best = 0;
            double bestD = std::numeric_limits<double>::max();
            for (int c2 = 0; c2 < k; ++c2) {
                double s = 0.0;
                for (std::size_t k2 = 0; k2 < d; ++k2) {
                    const double df = theta[i][k2] - centroids[static_cast<std::size_t>(c2)][k2];
                    s += df * df;
                }
                if (s < bestD) { bestD = s; best = c2; }
            }
            assign[i] = best;
        }
        // weighted stats per component
        std::vector<double> sw(k, 0.0);
        std::vector<std::vector<double>> smean(k, std::vector<double>(d, 0.0));
        std::fill(compWeight.begin(), compWeight.end(), 0.0);
        std::fill(compN.begin(), compN.end(), 0);
        std::fill(compCMin.begin(), compCMin.end(), std::numeric_limits<double>::max());
        std::fill(compCMax.begin(), compCMax.end(), -std::numeric_limits<double>::max());
        std::fill(compCSum.begin(), compCSum.end(), 0.0);
        for (std::size_t i = 0; i < n; ++i) {
            const int c2 = assign[i];
            sw[static_cast<std::size_t>(c2)] += w[i];
            for (std::size_t k2 = 0; k2 < d; ++k2)
                smean[static_cast<std::size_t>(c2)][k2] += w[i] * theta[i][k2];
            compWeight[static_cast<std::size_t>(c2)] += w[i];
            compN[static_cast<std::size_t>(c2)] += 1;
            compCMin[static_cast<std::size_t>(c2)] = std::min(compCMin[static_cast<std::size_t>(c2)], costs[i]);
            compCMax[static_cast<std::size_t>(c2)] = std::max(compCMax[static_cast<std::size_t>(c2)], costs[i]);
            compCSum[static_cast<std::size_t>(c2)] += costs[i];
        }
        double moved = 0.0;
        for (int c2 = 0; c2 < k; ++c2) {
            const auto cs = static_cast<std::size_t>(c2);
            if (sw[cs] <= kEps) {
                centroids[cs] = std::vector<double>(d, 0.5);
                continue;
            }
            std::vector<double> mu(d, 0.0);
            for (std::size_t k2 = 0; k2 < d; ++k2) mu[k2] = smean[cs][k2] / sw[cs];
            for (std::size_t k2 = 0; k2 < d; ++k2)
                moved = std::max(moved, std::fabs(mu[k2] - centroids[cs][k2]));
            centroids[cs] = mu;
        }
        if (moved < 1e-10) break;
    }

    // final weighted covariance + shrinkage + eigen decomposition per component
    model.comps.resize(static_cast<std::size_t>(k));
    for (int c2 = 0; c2 < k; ++c2) {
        const auto cs = static_cast<std::size_t>(c2);
        auto& comp = model.comps[cs];
        comp.weight = compWeight[cs];
        comp.n = compN[cs];
        comp.costMin = compN[cs] > 0 ? compCMin[cs] : 0.0;
        comp.costMax = compN[cs] > 0 ? compCMax[cs] : 0.0;
        comp.costMean = compN[cs] > 0 ? compCSum[cs] / compN[cs] : 0.0;
        comp.mean = centroids[cs];
        comp.cov.assign(d, std::vector<double>(d, 0.0));
        comp.eigenvalues.assign(d, 0.0);
        if (compN[cs] >= 2) {
            double sw2 = 0.0;
            for (std::size_t i = 0; i < n; ++i)
                if (assign[i] == c2) sw2 += w[i];
            if (sw2 > kEps) {
                std::vector<std::vector<double>> raw(d, std::vector<double>(d, 0.0));
                for (std::size_t i = 0; i < n; ++i) {
                    if (assign[i] != c2) continue;
                    for (std::size_t a = 0; a < d; ++a)
                        for (std::size_t b = 0; b < d; ++b)
                            raw[a][b] += w[i] * (theta[i][a] - comp.mean[a]) * (theta[i][b] - comp.mean[b]);
                }
                for (std::size_t a = 0; a < d; ++a)
                    for (std::size_t b = 0; b < d; ++b)
                        raw[a][b] /= sw2;
                double tr = 0.0;
                for (std::size_t a = 0; a < d; ++a) tr += raw[a][a];
                const double lam = std::clamp(cfg.covShrink, 0.0, 1.0);
                const double iso = (d > 0) ? tr / double(d) : 0.0;
                for (std::size_t a = 0; a < d; ++a)
                    for (std::size_t b = 0; b < d; ++b)
                        raw[a][b] = (1.0 - lam) * raw[a][b] + (a == b ? lam * iso : 0.0);
                comp.cov = raw;
            }
        }
        std::vector<double> evals;
        std::vector<std::vector<double>> evecs;
        jacobiEigen(comp.cov, evals, evecs);
        comp.eigenvalues = std::move(evals);
        compsEigVec.push_back(std::move(evecs));
    }
    // normalise component weights to sum 1
    double wtot = 0.0;
    for (const auto& c : model.comps) wtot += c.weight;
    if (wtot > kEps) for (auto& c : model.comps) c.weight /= wtot;

    // stash eigenvectors for densityAt (not part of the public struct; keep
    // inside the model via a side table keyed by component index)
    model.eigvecsStore = std::move(compsEigVec);
    return model;
}

double JointLikelihoodModel::densityAt(const std::vector<double>& theta) const {
    if (comps.empty() || theta.empty()) return 0.0;
    const std::size_t d = theta.size();
    double total = 0.0;
    const double norm = 1.0 / std::pow(2.0 * kPiLocal, double(d) / 2.0);
    for (std::size_t c = 0; c < comps.size(); ++c) {
        const auto& comp = comps[c];
        if (comp.weight <= 0.0 || comp.eigenvalues.empty()) continue;
        // z = V^T (x - mu); q = sum z_k^2 / lambda_k
        std::vector<double> diff(d);
        for (std::size_t k = 0; k < d; ++k) diff[k] = theta[k] - comp.mean[k];
        double q = 0.0, logDet = 0.0;
        bool ok = true;
        const auto& V = (c < eigvecsStore.size()) ? eigvecsStore[c] : std::vector<std::vector<double>>();
        for (std::size_t k = 0; k < d; ++k) {
            const double lam = comp.eigenvalues[k];
            if (!(lam > kEps)) { ok = false; break; }
            double z = 0.0;
            if (k < V.size())
                for (std::size_t r = 0; r < d; ++r) z += V[r][k] * diff[r];
            else
                ok = false;
            q += z * z / lam;
            logDet += std::log(lam);
        }
        if (!ok) continue;
        total += comp.weight * norm * std::exp(-0.5 * q - 0.5 * logDet);
    }
    return total;
}

std::string JointLikelihoodModel::toJson(const std::vector<std::string>& slotIds,
                                         const std::vector<std::string>& paramNames) const {
    std::ostringstream os;
    os.precision(9);
    os << "{\n  \"kind\": \"heddle.joint_likelihood\",\n  \"version\": 1,\n"
       << "  \"dim\": " << dim << ",\n";
    // slots/params interpretation
    auto strArray = [&os](const char* key, const std::vector<std::string>& v, bool comma) {
        os << "  \"" << key << "\": [";
        for (std::size_t i = 0; i < v.size(); ++i) os << (i ? ", " : "") << "\"" << escJson(v[i]) << "\"";
        os << "]" << (comma ? "," : "") << "\n";
    };
    if (!slotIds.empty()) strArray("slots", slotIds, true);
    if (!paramNames.empty()) strArray("params", paramNames, true);
    os << "  \"components\": [\n";
    for (std::size_t c = 0; c < comps.size(); ++c) {
        const auto& comp = comps[c];
        os << "    {\"weight\": " << num(comp.weight) << ", \"n\": " << comp.n
           << ", \"cost_min\": " << num(comp.costMin) << ", \"cost_max\": " << num(comp.costMax)
           << ", \"cost_mean\": " << num(comp.costMean)
           << ", \"mean\": [";
        for (std::size_t k = 0; k < comp.mean.size(); ++k) os << (k ? ", " : "") << num(comp.mean[k]);
        os << "], \"eigenvalues\": [";
        for (std::size_t k = 0; k < comp.eigenvalues.size(); ++k)
            os << (k ? ", " : "") << num(comp.eigenvalues[k]);
        os << "], \"cov\": [";
        for (std::size_t a = 0; a < comp.cov.size(); ++a) {
            os << (a ? ", " : "") << "[";
            for (std::size_t b = 0; b < comp.cov[a].size(); ++b)
                os << (b ? ", " : "") << num(comp.cov[a][b]);
            os << "]";
        }
        os << "]}\n" << (c + 1 < comps.size() ? ",\n" : "\n");
    }
    os << "  ],\n  \"samples\": [\n";
    for (std::size_t i = 0; i < thetas.size(); ++i) {
        os << "    {\"theta\": [";
        for (std::size_t k = 0; k < thetas[i].size(); ++k) os << (k ? ", " : "") << num(thetas[i][k]);
        os << "], \"cost\": " << (i < costs.size() ? num(costs[i]) : "0") << "}"
           << (i + 1 < thetas.size() ? ",\n" : "\n");
    }
    os << "  ]\n}\n";
    return os.str();
}

}  // namespace heddle::mo