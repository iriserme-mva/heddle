#include "heddle/mo_loudness.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <stdexcept>

// C++17 has no std::numbers; the core builds at gnu++17.
constexpr double kPi = 3.14159265358979323846;

namespace heddle {
namespace mo {
namespace {

// R128 K-weighting corner parameters (ITU-R BS.1770-4). The shelf uses a
// first-order bilinear-transform section derived from scratch (below) -
// exact 0 dB at DC, +G at Nyquist, monotone in between; the perceptual
// intent of the K-weighting curve for relative loudness of percussive
// material, without a memorized second-order coefficient topology.
constexpr double kShelfGainDb = 3.9998438034419917;
constexpr double kShelfF0    = 1681.9744509555319;
constexpr double kHpfF0      = 38.13547087613982;

struct Biquad {
    // a0-normalized direct form I; b2/a2 stay 0 for first-order sections.
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};

// First-order high shelf: analog H(s) = G*(s+wz)/(s+wp), wz = 2*pi*f0,
// wp = G*wz  =>  H(0) = 1, H(inf) = G. BLT s = c*(z-1)/(z+1) with c = 2*fs
// (f0 << fs/2, so tan compression is < 0.5% here):
//   num = G*((c+wz) z + (wz-c)) / (z+1);  den = ((c+wp) z + (wp-c)) / (z+1)
// Exact at DC and Nyquist by algebra (test-pinned).
Biquad shelfCoeffs(double fs, double gainDb, double f0) {
    const double G = std::pow(10.0, gainDb / 20.0);
    const double c = 2.0 * fs;
    const double wz = 2.0 * kPi * f0;
    const double wp = G * wz;
    const double a0 = c + wp;
    Biquad b;
    b.b0 = G * (c + wz) / a0;
    b.b1 = G * (wz - c) / a0;
    b.a1 = (wp - c) / a0;
    return b;
}

// Audio-EQ-Cookbook high-pass (Butterworth at Q = 1/sqrt(2)).
Biquad hpfCoeffs(double fs, double f0) {
    const double w0 = 2.0 * kPi * f0 / fs;
    const double cw = std::cos(w0), sw = std::sin(w0);
    const double alpha = sw / (2.0 * 0.7071067811865476);
    const double a0 = 1.0 + alpha;
    Biquad b;
    b.b0 = (1.0 + cw) / 2.0 / a0;
    b.b1 = -(1.0 + cw) / a0;
    b.b2 = (1.0 + cw) / 2.0 / a0;
    b.a1 = -2.0 * cw / a0;
    b.a2 = (1.0 - alpha) / a0;
    return b;
}

// |H(e^jw)| in dB for one biquad (a0-normalized coefficients).
double biquadResponseDb(const Biquad& b, double freqHz, double fs) {
    const double w = 2.0 * kPi * freqHz / fs;
    const std::complex<double> z = std::polar(1.0, w);
    const std::complex<double> num = b.b0 + b.b1 * z + b.b2 * z * z;
    const std::complex<double> den = 1.0 + b.a1 * z + b.a2 * z * z;
    return 20.0 * std::log10(std::abs(num) / std::abs(den));
}

std::vector<float> applyBiquad(const std::vector<float>& x, const Biquad& b) {
    std::vector<float> y(x.size(), 0.f);
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double v = static_cast<double>(x[i]);
        const double out = b.b0 * v + b.b1 * x1 + b.b2 * x2 - b.a1 * y1 - b.a2 * y2;
        x2 = x1; x1 = v; y2 = y1; y1 = out;
        y[i] = static_cast<float>(out);
    }
    return y;
}

} // namespace

double kWeightResponseDb(double freqHz, double sampleRate) {
    if (!(freqHz > 0.0) || !(sampleRate > 0.0))
        throw std::invalid_argument("kWeightResponseDb: freq/rate must be > 0");
    const Biquad shelf = shelfCoeffs(sampleRate, kShelfGainDb, kShelfF0);
    const Biquad hpf = hpfCoeffs(sampleRate, kHpfF0);
    return biquadResponseDb(shelf, freqHz, sampleRate)
         + biquadResponseDb(hpf, freqHz, sampleRate);
}

double kWeightedLoudness(const std::vector<float>& x, int sampleRate) {
    if (sampleRate <= 0)
        throw std::invalid_argument("kWeightedLoudness: sampleRate must be > 0");
    if (x.empty()) return -240.0;
    const Biquad shelf = shelfCoeffs(sampleRate, kShelfGainDb, kShelfF0);
    const Biquad hpf = hpfCoeffs(sampleRate, kHpfF0);
    const std::vector<float> w = applyBiquad(applyBiquad(x, shelf), hpf);
    double sum = 0.0;
    for (float v : w) sum += static_cast<double>(v) * v;
    const double mean = sum / static_cast<double>(w.size());
    if (mean <= 1e-12) return -240.0;   // digital silence floor
    return -0.691 + 10.0 * std::log10(mean);
}

std::vector<float> normalizeKWeighted(const std::vector<float>& x,
                                      double targetLKFS, int sampleRate) {
    const double cur = kWeightedLoudness(x, sampleRate);
    if (x.empty() || cur <= -239.0) return x;   // nothing to gain
    const double dbGain = targetLKFS - cur;
    const double lin = std::pow(10.0, dbGain / 20.0);
    std::vector<float> y(x.size());
    for (size_t i = 0; i < x.size(); ++i)
        y[i] = static_cast<float>(static_cast<double>(x[i]) * lin);
    return y;
}

namespace {

// LKFS from a mean square in the K-weighted domain (BS.1770 -0.691 offset).
double lufsOfMeanSq(double ms) {
    if (!(ms > 1e-12)) return -240.0;
    return -0.691 + 10.0 * std::log10(ms);
}

// Windowed-mean-square loudness curve (LUFS) over a per-sample power
// prefix-sum vector. Empty when the signal is shorter than one window.
std::vector<double> loudnessCurve(const std::vector<double>& ps, size_t n,
                                  size_t window, size_t hop) {
    std::vector<double> out;
    if (window == 0 || hop == 0 || n < window) return out;
    for (size_t s = 0; s + window <= n; s += hop) {
        const double mean =
            (ps[s + window] - ps[s]) / static_cast<double>(window);
        out.push_back(lufsOfMeanSq(mean));
    }
    return out;
}

// Percentile of a sorted-ascending vector, following the EBU Tech 3342 §5
// MATLAB reference (1-based round((n-1)*p/100 + 1) => 0-based lround below).
double percentileSorted(const std::vector<double>& sortedAsc, double p) {
    if (sortedAsc.empty()) return 0.0;
    const size_t n = sortedAsc.size();
    size_t idx = static_cast<size_t>(
        std::lround((static_cast<double>(n) - 1.0) * p / 100.0));
    if (idx >= n) idx = n - 1;
    return sortedAsc[idx];
}

// EBU Tech 3342 §3.1 LRA (LU) from a short-term (3 s) loudness curve:
// cascaded gating (absolute -70 LUFS; relative -20 LU below the abs-gated
// integrated level, computed as 10*log10(mean(10^(L/10)))), then P95 - P10.
double loudnessRange(const std::vector<double>& st) {
    if (st.empty()) return 0.0;
    std::vector<double> absGated;
    for (double v : st)
        if (v >= -70.0) absGated.push_back(v);
    if (absGated.empty()) return 0.0;
    double power = 0.0;
    for (double v : absGated) power += std::pow(10.0, v / 10.0);
    const double intAbs =
        10.0 * std::log10(power / static_cast<double>(absGated.size()));
    std::vector<double> relGated;
    for (double v : absGated)
        if (v >= intAbs - 20.0) relGated.push_back(v);
    if (relGated.size() < 2) return 0.0;   // one-value distribution -> no range
    std::sort(relGated.begin(), relGated.end());
    return percentileSorted(relGated, 95.0) - percentileSorted(relGated, 10.0);
}

// ITU-R BS.1770-4-style true peak (dB): 4x zero-stuff, then a 33-tap
// Hamming-windowed sinc interpolation kernel, cutoff fs_orig/2.
// Kernel: h[t] = win(t) * sinc((t - 16)/4) - the INTERPOLATING form
// (h[16] = 1, zeros at t = 16 +- 4k): y[4m+16] == x[m] exactly on the
// original grid, band-limited between. NO DC renormalization - the 4x
// zero-stuff/LP pair needs passband gain L = 4 (a DC-normalized kernel
// under-reads by exactly 20*log10(4) = -12.04 dB; that bug was caught by
// the full-scale-sine test). Simplified interpolator: for matching costs,
// not delivery compliance.
double truePeakDb(const std::vector<float>& channel) {
    if (channel.empty()) return -240.0;
    const int T = 33, C = 16;
    std::vector<double> h(static_cast<size_t>(T), 0.0);
    for (int t = 0; t < T; ++t) {
        const double x = t - C;
        const double arg = kPi * x / 4.0;
        const double s = (std::fabs(arg) < 1e-12) ? 1.0 : std::sin(arg) / arg;
        const double win = 0.54 - 0.46 * std::cos(2.0 * kPi * t / (T - 1));
        h[static_cast<size_t>(t)] = win * s;
    }
    const size_t n = channel.size();
    const size_t L = 4 * n + static_cast<size_t>(T) - 1;
    double maxAbs = 0.0;
    for (size_t i = 0; i < L; ++i) {
        double acc = 0.0;
        for (int t = 0; t < T; ++t) {
            const long long k = static_cast<long long>(i) - t;
            if (k >= 0 && (k & 3) == 0) {
                const size_t ki = static_cast<size_t>(static_cast<size_t>(k) >> 2);
                if (ki < n) acc += h[static_cast<size_t>(t)] * double(channel[ki]);
            }
        }
        const double a = std::fabs(acc);
        if (a > maxAbs) maxAbs = a;
    }
    if (maxAbs <= 1e-12) return -240.0;
    return 20.0 * std::log10(maxAbs);
}

} // namespace

LoudnessMeter measureLoudness(const std::vector<float>& planar, int ch,
                              int64_t frames, int sampleRate) {
    if (sampleRate <= 0)
        throw std::invalid_argument("measureLoudness: sampleRate must be > 0");
    if (ch < 1)
        throw std::invalid_argument("measureLoudness: ch must be >= 1");
    if (frames <= 0)
        throw std::invalid_argument("measureLoudness: frames must be > 0");
    if (planar.size() < static_cast<size_t>(ch) * static_cast<size_t>(frames))
        throw std::invalid_argument("measureLoudness: ragged planar input");
    LoudnessMeter m;
    const size_t n = static_cast<size_t>(frames);
    const Biquad shelf = shelfCoeffs(sampleRate, kShelfGainDb, kShelfF0);
    const Biquad hpf = hpfCoeffs(sampleRate, kHpfF0);
    // Per-sample summed K-weighted power across channels (G = 1.0 per ch)
    std::vector<double> pw(n, 0.0);
    std::vector<double> tpPerCh(static_cast<size_t>(ch), -240.0);
    for (int c = 0; c < ch; ++c) {
        const std::vector<float> chVec(
            planar.begin() + static_cast<long>(static_cast<size_t>(c) * n),
            planar.begin() + static_cast<long>(static_cast<size_t>(c + 1) * n));
        const std::vector<float> w = applyBiquad(applyBiquad(chVec, shelf), hpf);
        for (size_t i = 0; i < n; ++i) {
            const double v = double(w[i]);
            pw[i] += v * v;
        }
        tpPerCh[static_cast<size_t>(c)] = truePeakDb(chVec);
    }
    double tot = 0.0;
    for (double v : pw) tot += v;
    m.integratedLUFS = lufsOfMeanSq(tot / static_cast<double>(n));
    for (double tp : tpPerCh)
        if (tp > m.truePeakDbTP) m.truePeakDbTP = tp;
    m.crest = (m.truePeakDbTP <= -239.0 || m.integratedLUFS <= -239.0)
            ? -240.0
            : m.truePeakDbTP - m.integratedLUFS;
    // Loudness curves from the power prefix sum
    std::vector<double> ps(n + 1, 0.0);
    for (size_t i = 0; i < n; ++i) ps[i + 1] = ps[i] + pw[i];
    const size_t wm = std::max<size_t>(1, static_cast<size_t>(std::lround(0.4 * sampleRate)));
    const size_t hm = std::max<size_t>(1, static_cast<size_t>(std::lround(0.1 * sampleRate)));
    m.momentary = loudnessCurve(ps, n, wm, hm);
    const size_t ws = std::max<size_t>(1, static_cast<size_t>(std::lround(3.0 * sampleRate)));
    const size_t hs = std::max<size_t>(1, static_cast<size_t>(std::lround(1.0 * sampleRate)));
    m.shortTerm = loudnessCurve(ps, n, ws, hs);
    if (m.shortTerm.empty())
        m.shortTerm.push_back(m.integratedLUFS);   // short-file LRA fallback
    m.lra = loudnessRange(m.shortTerm);
    return m;
}

} // namespace mo
} // namespace heddle