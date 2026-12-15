#include "heddle/mo_model.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace heddle::mo;

TEST_CASE("buildDesign: anchors = centre + face edges, in-box, deterministic") {
    ModelConfig cfg;
    cfg.lhsDraws = 0;
    const auto d1 = buildDesign(3, cfg);
    REQUIRE(d1.size() == 7u);

    bool hasCentre = false;
    for (const auto& p : d1)
        if (p[0] == 0.5 && p[1] == 0.5 && p[2] == 0.5) hasCentre = true;
    CHECK(hasCentre);

    for (int i = 0; i < 3; ++i) {
        bool lo = false, hi = false;
        for (const auto& p : d1) {
            const bool othersHalf = [&]() {
                for (int k = 0; k < 3; ++k)
                    if (k != i && p[k] != 0.5) return false;
                return true;
            }();
            if (!othersHalf) continue;
            if (p[i] == 0.0) lo = true;
            if (p[i] == 1.0) hi = true;
        }
        CHECK(lo);
        CHECK(hi);
    }

    const auto d2 = buildDesign(3, cfg);
    CHECK(d1 == d2);  // deterministic

    for (const auto& p : d1)
        for (const double v : p) {
            CHECK(v >= 0.0);
            CHECK(v <= 1.0);
        }
    CHECK(buildDesign(0, cfg).empty());
}

TEST_CASE("buildDesign: LHS stratification (one point per stratum per dim)") {
    ModelConfig cfg;
    cfg.addAnchors = false;
    cfg.lhsDraws = 20;
    const auto pts = buildDesign(4, cfg);
    REQUIRE(pts.size() == 20u);
    for (int d = 0; d < 4; ++d) {
        std::set<int> strata;
        for (const auto& p : pts) strata.insert(static_cast<int>(p[d] * 20));
        CHECK(strata.size() == 20u);
    }
}

TEST_CASE("likelihoodWeights: ordering, normalisation, degenerate uniform") {
    ModelConfig cfg;
    const auto w = likelihoodWeights({0.1, 5.0, 9.0}, cfg);
    REQUIRE(w.size() == 3u);
    CHECK(w[0] > w[1]);
    CHECK(w[1] > w[2]);
    CHECK(std::fabs(w[0] + w[1] + w[2] - 1.0) < 1e-9);

    const auto u = likelihoodWeights({2.0, 2.0, 2.0}, cfg);
    CHECK(u[0] == doctest::Approx(1.0 / 3.0));
    CHECK(likelihoodWeights({}, cfg).empty());
}

TEST_CASE("refineSamples: concentrates on high-likelihood region, in-box, deterministic") {
    ModelConfig cfg;
    cfg.rngSeed = 7;
    std::mt19937 rng(1);
    std::uniform_real_distribution<double> ud(0.0, 1.0);
    std::vector<std::vector<double>> theta;
    std::vector<double> costs;
    for (int i = 0; i < 120; ++i) {
        std::vector<double> p{ud(rng), ud(rng)};
        theta.push_back(p);
        costs.push_back(std::pow(p[0] - 0.7, 2) + std::pow(p[1] - 0.7, 2) + 1e-3 * ud(rng));
    }
    const auto r1 = refineSamples(theta, costs, 40, cfg, 1);
    const auto r2 = refineSamples(theta, costs, 40, cfg, 1);
    CHECK(r1 == r2);  // deterministic per round seed
    REQUIRE(r1.size() == 40u);
    for (const auto& p : r1) {
        CHECK(p[0] >= 0.0);
        CHECK(p[0] <= 1.0);
        CHECK(p[1] >= 0.0);
        CHECK(p[1] <= 1.0);
    }
    double dx = 0.0, dy = 0.0;
    for (const auto& p : theta) { dx += p[0]; dy += p[1]; }
    dx /= static_cast<double>(theta.size());
    dy /= static_cast<double>(theta.size());
    double rx = 0.0, ry = 0.0;
    for (const auto& p : r1) { rx += p[0]; ry += p[1]; }
    rx /= static_cast<double>(r1.size());
    ry /= static_cast<double>(r1.size());
    const double dDesign = std::hypot(dx - 0.7, dy - 0.7);
    const double dRef = std::hypot(rx - 0.7, ry - 0.7);
    CHECK(dRef < dDesign);  // SIRS moved the mass toward the likelihood peak
    CHECK(refineSamples({}, costs, 5, cfg, 1).empty());
}

TEST_CASE("fitJointModel: recovers bimodal structure, weights, spectra, density") {
    std::mt19937 rng(42);
    std::normal_distribution<double> nd(0.0, 0.05);
    std::vector<std::vector<double>> theta;
    std::vector<double> costs;
    auto clamped = [](double v) { return std::clamp(v, 0.0, 1.0); };
    for (int i = 0; i < 100; ++i) {  // cluster A at (0.2, 0.2), low cost
        theta.push_back({clamped(0.2 + nd(rng)), clamped(0.2 + nd(rng))});
        costs.push_back(0.1 + 0.01 * std::fabs(nd(rng)));
    }
    for (int i = 0; i < 100; ++i) {  // cluster B at (0.8, 0.8), higher cost
        theta.push_back({clamped(0.8 + nd(rng)), clamped(0.8 + nd(rng))});
        costs.push_back(0.5 + 0.02 * std::fabs(nd(rng)));
    }
    for (int i = 0; i < 20; ++i) {  // middle outliers, worst cost
        theta.push_back({clamped(0.5 + 0.05 * nd(rng)), clamped(0.5 + 0.05 * nd(rng))});
        costs.push_back(2.0 + 0.1 * std::fabs(nd(rng)));
    }

    ModelConfig cfg;
    cfg.nClusters = 2;
    cfg.rngSeed = 99;
    const auto m = fitJointModel(theta, costs, cfg);
    REQUIRE(m.comps.size() == 2u);
    REQUIRE(m.dim == 2);
    REQUIRE(m.thetas.size() == 220u);

    const auto near = [](const std::vector<double>& mu, double tx, double ty) {
        return std::fabs(mu[0] - tx) < 0.06 && std::fabs(mu[1] - ty) < 0.06;
    };
    const bool ok = (near(m.comps[0].mean, 0.2, 0.2) && near(m.comps[1].mean, 0.8, 0.8)) ||
                    (near(m.comps[0].mean, 0.8, 0.8) && near(m.comps[1].mean, 0.2, 0.2));
    CHECK(ok);

    CHECK(std::fabs(m.comps[0].weight + m.comps[1].weight - 1.0) < 1e-9);
    const ModelComponent& lo = (m.comps[0].costMean < m.comps[1].costMean) ? m.comps[0] : m.comps[1];
    const ModelComponent& hi = (m.comps[0].costMean < m.comps[1].costMean) ? m.comps[1] : m.comps[0];
    CHECK(lo.weight > hi.weight);  // likelihood mass favours the low-cost cluster

    for (const auto& c : m.comps) {
        for (const double e : c.eigenvalues) CHECK(e > 0.0);
        REQUIRE(c.cov.size() == 2u);
        CHECK(std::fabs(c.cov[0][1] - c.cov[1][0]) < 1e-12);
        CHECK(c.n >= 1);
        CHECK(c.costMin <= c.costMean);
        CHECK(c.costMean <= c.costMax);
    }

    const double dA = m.densityAt(m.comps[0].mean);
    const double dMid = m.densityAt({0.5, 0.5});
    CHECK(dA > dMid);  // density peaks on the islands, not between them

    const auto m2 = fitJointModel(theta, costs, cfg);
    CHECK(m2.toJson({}, {}) == m.toJson({}, {}));  // deterministic
    CHECK(fitJointModel({}, {}, cfg).comps.empty());
}

TEST_CASE("toJson: structure, counts, slot/param interpretation") {
    const std::vector<std::vector<double>> theta{{0.25, 0.75}, {0.3, 0.7}, {0.9, 0.1}};
    const std::vector<double> costs{1.0, 2.0, 3.0};
    ModelConfig cfg;
    cfg.nClusters = 1;
    const auto m = fitJointModel(theta, costs, cfg);
    const std::string j = m.toJson({"comp", "eq"}, {"Ratio", "Frequency"});
    CHECK(j.find("heddle.joint_likelihood") != std::string::npos);
    CHECK(j.find("\"dim\": 2") != std::string::npos);
    CHECK(j.find("\"slots\": [\"comp\", \"eq\"]") != std::string::npos);
    CHECK(j.find("\"params\": [\"Ratio\", \"Frequency\"]") != std::string::npos);
    size_t cnt = 0, pos = 0;
    while ((pos = j.find("\"theta\":", pos)) != std::string::npos) { ++cnt; pos += 7; }
    CHECK(cnt == 3u);  // every evaluated point is in the dump
    CHECK(j.find("\"weight\"") != std::string::npos);
    CHECK(j.find("\"eigenvalues\"") != std::string::npos);
    CHECK(j.find("\"cov\"") != std::string::npos);
}