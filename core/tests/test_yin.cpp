// 00037 H1: YIN pitch-tracker tests - synthetic signals per the task spec:
// steady sine within 1%, glide 100->400 monotone with max err < 2%,
// +-3% vibrato tracked, silence -> no detection.
#include "doctest.h"

#include "heddle/yin.hpp"

#include <cmath>
#include <vector>

using namespace heddle;

namespace {

const double kPi = 3.14159265358979323846;

std::vector<float> sine(double sr, double f, double seconds, double amp = 0.5) {
    size_t n = (size_t)(sr * seconds);
    std::vector<float> v(n);
    for (size_t i = 0; i < n; ++i)
        v[i] = (float)(amp * std::sin(2.0 * kPi * f * (double)i / sr));
    return v;
}

std::vector<float> glide(double sr, double f0, double f1, double seconds,
                         double amp = 0.5) {
    size_t n = (size_t)(sr * seconds);
    std::vector<float> v(n);
    double phase = 0.0;
    for (size_t i = 0; i < n; ++i) {
        double f = f0 + (f1 - f0) * (double)i / (double)(n - 1);
        phase += 2.0 * kPi * f / sr;
        v[i] = (float)(amp * std::sin(phase));
    }
    return v;
}

std::vector<float> vibrato(double sr, double f, double depth, double rate,
                           double seconds, double amp = 0.5) {
    size_t n = (size_t)(sr * seconds);
    std::vector<float> v(n);
    double phase = 0.0;
    for (size_t i = 0; i < n; ++i) {
        double t = (double)i / sr;
        double fi = f * (1.0 + depth * std::sin(2.0 * kPi * rate * t));
        phase += 2.0 * kPi * fi / sr;
        v[i] = (float)(amp * std::sin(phase));
    }
    return v;
}

} // namespace

TEST_CASE("00037 H1: YIN steady tone within 1%") {
    const double sr = 22050.0;
    auto x = sine(sr, 220.0, 1.0);
    yin::Options o;
    o.sampleRate = sr;
    auto r = yin::track(x.data(), x.size(), o);
    REQUIRE(!r.f0.empty());
    int voiced = 0;
    double sum = 0.0;
    for (double f : r.f0)
        if (f > 0.0) { ++voiced; sum += f; }
    REQUIRE(voiced > (int)r.f0.size() / 2);
    CHECK(std::fabs(sum / voiced - 220.0) / 220.0 < 0.01);
    // a clean sine dips deep: clarity should be high on voiced frames
    double csum = 0.0; int cn = 0;
    for (size_t i = 0; i < r.f0.size(); ++i)
        if (r.f0[i] > 0.0) { csum += r.clarity[i]; ++cn; }
    CHECK(csum / cn > 0.5);
}

TEST_CASE("00037 H1: YIN glide 100->400 monotone, max err < 2%") {
    const double sr = 22050.0;
    auto x = glide(sr, 100.0, 400.0, 1.0);
    yin::Options o;
    o.sampleRate = sr;
    auto r = yin::track(x.data(), x.size(), o);
    int voiced = 0;
    double maxErr = 0.0;
    int nonMono = 0;
    double prev = -1.0;
    for (size_t i = 0; i < r.f0.size(); ++i) {
        if (r.f0[i] <= 0.0) continue;
        ++voiced;
        // ground truth at the frame's centre
        double t = r.times[i] + (o.frameSize * 0.5) / sr;
        double gt = 100.0 + 300.0 * t;
        gt = std::min(400.0, std::max(100.0, gt));
        maxErr = std::max(maxErr, std::fabs(r.f0[i] - gt) / gt);
        if (prev > 0.0 && r.f0[i] < prev * 0.99) ++nonMono;
        prev = r.f0[i];
    }
    REQUIRE(voiced > (int)r.f0.size() * 3 / 4);
    CHECK(maxErr < 0.02);
    CHECK(nonMono == 0);
}

TEST_CASE("00037 H1: YIN +-3% vibrato tracked") {
    const double sr = 22050.0;
    auto x = vibrato(sr, 220.0, 0.03, 5.0, 1.0);
    yin::Options o;
    o.sampleRate = sr;
    auto r = yin::track(x.data(), x.size(), o);
    int voiced = 0;
    double lo = 1e9, hi = 0.0, sum = 0.0;
    for (double f : r.f0)
        if (f > 0.0) { ++voiced; lo = std::min(lo, f); hi = std::max(hi, f); sum += f; }
    REQUIRE(voiced > (int)r.f0.size() * 9 / 10);
    CHECK(std::fabs(sum / voiced - 220.0) / 220.0 < 0.015);
    CHECK(lo > 220.0 * 0.955);   // vibrato trough captured
    CHECK(hi < 220.0 * 1.045);   // vibrato peak captured
}

TEST_CASE("00037 H1: YIN silence -> no detection") {
    const double sr = 22050.0;
    std::vector<float> x((size_t)(sr * 0.5), 0.0f);
    yin::Options o;
    o.sampleRate = sr;
    auto r = yin::track(x.data(), x.size(), o);
    REQUIRE(!r.f0.empty());
    for (double f : r.f0) CHECK(f == doctest::Approx(-1.0));
}