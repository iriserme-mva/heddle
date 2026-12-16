// test_mo_morph - M2 three-state interpolation (00034 plan).
#include <doctest/doctest.h>
#include "heddle/mo_morph.hpp"

#include <cmath>
#include <stdexcept>
#include <vector>

namespace mo = heddle::mo;

TEST_CASE("morphInterp: linear path A->B->C") {
    const std::vector<double> a{0.0}, b{0.5}, c{1.0};
    const std::vector<mo::MorphParamClass> cls{mo::MorphParamClass::Linear};
    CHECK(mo::morphInterp(a, b, c, 0.0, cls)[0] == 0.0);
    CHECK(mo::morphInterp(a, b, c, 0.25, cls)[0] == 0.25);
    CHECK(mo::morphInterp(a, b, c, 0.5, cls)[0] == 0.5);
    CHECK(mo::morphInterp(a, b, c, 0.75, cls)[0] == 0.75);
    CHECK(mo::morphInterp(a, b, c, 1.0, cls)[0] == 1.0);
    CHECK(mo::morphInterp(a, b, c, -1.0, cls)[0] == 0.0);   // clamped
    CHECK(mo::morphInterp(a, b, c, 2.0, cls)[0] == 1.0);    // clamped
}

TEST_CASE("morphInterp: log-freq geometric, dB-gain linear in dB") {
    const std::vector<double> a{100.0}, b{1000.0}, c{10000.0};
    const std::vector<mo::MorphParamClass> lf{mo::MorphParamClass::LogFreq};
    const auto m1 = mo::morphInterp(a, b, c, 0.25, lf);
    const double geo = std::sqrt(100.0 * 1000.0);
    CHECK(std::fabs(m1[0] - geo) < 1e-6);          // geometric midpoint
    const auto m2 = mo::morphInterp(a, b, c, 0.75, lf);
    const double geo2 = std::sqrt(1000.0 * 10000.0);
    CHECK(std::fabs(m2[0] - geo2) < 1e-6);

    // non-positive LogFreq values fall back to lerp (documented)
    const std::vector<double> za{0.0, 100.0}, zb{25.0, 150.0}, zc{50.0, 200.0};
    const std::vector<mo::MorphParamClass> zcls{mo::MorphParamClass::LogFreq,
                                                mo::MorphParamClass::LogFreq};
    const auto fz = mo::morphInterp(za, zb, zc, 0.25, zcls);
    CHECK(fz[0] == 12.5);                          // lerp fallback
    CHECK(std::fabs(fz[1] - std::sqrt(100.0 * 150.0)) < 1e-6);

    // DbGain: lerp in native dB units
    const std::vector<double> g1{-12.0}, g2{0.0}, g3{6.0};
    const std::vector<mo::MorphParamClass> db{mo::MorphParamClass::DbGain};
    CHECK(mo::morphInterp(g1, g2, g3, 0.25, db)[0] == -6.0);
}

TEST_CASE("morphInterp: categorical snaps to thirds") {
    const std::vector<double> a{0.0}, b{1.0}, c{2.0};
    const std::vector<mo::MorphParamClass> cl{mo::MorphParamClass::Categorical};
    CHECK(mo::morphInterp(a, b, c, 0.0, cl)[0] == 0.0);
    CHECK(mo::morphInterp(a, b, c, 0.32, cl)[0] == 0.0);
    CHECK(mo::morphInterp(a, b, c, 0.34, cl)[0] == 1.0);
    CHECK(mo::morphInterp(a, b, c, 0.66, cl)[0] == 1.0);
    CHECK(mo::morphInterp(a, b, c, 0.67, cl)[0] == 2.0);
    CHECK(mo::morphInterp(a, b, c, 1.0, cl)[0] == 2.0);
}

TEST_CASE("classifyMorphParam: name heuristic") {
    CHECK(mo::classifyMorphParam("Band 1 Frequency") == mo::MorphParamClass::LogFreq);
    CHECK(mo::classifyMorphParam("SC HP Freq") == mo::MorphParamClass::LogFreq);
    CHECK(mo::classifyMorphParam("Band 1 Gain") == mo::MorphParamClass::DbGain);
    CHECK(mo::classifyMorphParam("Makeup") == mo::MorphParamClass::Linear);
    CHECK(mo::classifyMorphParam("Ratio") == mo::MorphParamClass::Linear);
    CHECK(mo::classifyMorphParam("Dry Mix") == mo::MorphParamClass::Linear);
    CHECK(mo::classifyMorphParam("Release RMS") == mo::MorphParamClass::Linear);
}

TEST_CASE("morphInterp: contracts") {
    const std::vector<double> one{0.0}, two{0.0, 1.0};
    const std::vector<mo::MorphParamClass> cls{mo::MorphParamClass::Linear};
    CHECK_THROWS_AS(mo::morphInterp(one, {}, one, 0.5, cls), std::invalid_argument);
    CHECK_THROWS_AS(mo::morphInterp({}, {}, {}, 0.5, cls), std::invalid_argument);
    CHECK_THROWS_AS(mo::morphInterp(one, one, one, 0.5, {}), std::invalid_argument);
    CHECK_THROWS_AS(mo::morphInterp(two, one, one, 0.5, cls), std::invalid_argument);
    // empty classes with empty vectors -> throw (empty check first)
    CHECK_THROWS_AS(mo::morphInterp({}, {}, {}, 0.5, {}), std::invalid_argument);
}