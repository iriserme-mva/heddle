// F1 - analysis core implementation (see mo_analysis.hpp for the contract).
#include "heddle/mo_analysis.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace heddle {
namespace mo {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kPowerFloor = 1e-24; // -> -240 dB floor
constexpr double kDbFloor = -240.0;

void validateCfg(const SpectrumConfig& cfg) {
    if (cfg.sampleRate <= 0)
        throw std::invalid_argument("mo: sampleRate must be > 0");
    if (cfg.fftSize < 2 || (cfg.fftSize & (cfg.fftSize - 1)) != 0)
        throw std::invalid_argument("mo: fftSize must be a power of two >= 2");
    if (cfg.bands < 1)
        throw std::invalid_argument("mo: bands must be >= 1");
    if (cfg.fMin <= 0.0 || !(cfg.fMax > cfg.fMin))
        throw std::invalid_argument("mo: require 0 < fMin < fMax");
}

int bandIndexOf(double f, const SpectrumConfig& cfg) {
    if (f <= cfg.fMin) return 0;
    if (f >= cfg.fMax) return cfg.bands - 1;
    const double t = std::log(f / cfg.fMin) / std::log(cfg.fMax / cfg.fMin);
    long k = static_cast<long>(t * cfg.bands);
    if (k < 0) k = 0;
    if (k >= cfg.bands) k = cfg.bands - 1;
    return static_cast<int>(k);
}

double dbOf(double power) {
    return power > kPowerFloor ? 10.0 * std::log10(power) : kDbFloor;
}

// Framing: starts at 0, hop = fftSize/2; the tail frame is zero-padded.
// rawRmsDb (optional) = raw (pre-window) RMS of each frame's source slice.
void makeFramesWithRms(const std::vector<float>& x, const SpectrumConfig& cfg,
                       std::vector<std::vector<double>>* frames,
                       std::vector<double>* rawRmsDb) {
    const int n = cfg.fftSize;
    const int hop = n / 2;
    const std::vector<double> window = hannWindow(n);
    for (size_t start = 0; start < x.size(); start += static_cast<size_t>(hop)) {
        std::vector<double> frame(static_cast<size_t>(n), 0.0);
        size_t copied = 0;
        double sumsq = 0.0;
        for (; copied < static_cast<size_t>(n) && start + copied < x.size(); ++copied) {
            const double v = x[start + copied];
            sumsq += v * v;
            frame[copied] = v * window[copied];
        }
        frames->push_back(std::move(frame));
        if (rawRmsDb) {
            const double rms = copied ? std::sqrt(sumsq / static_cast<double>(copied)) : 0.0;
            rawRmsDb->push_back(rms > 1e-9 ? 20.0 * std::log10(rms) : kDbFloor);
        }
        if (start + static_cast<size_t>(n) >= x.size()) break;
    }
}

// Per-band average amplitude^2 (single-sided, linear) of one windowed
// frame + per-band FFT-bin counts (0 = band empty for this frame).
void frameBandAmpSq(const std::vector<double>& frame, const SpectrumConfig& cfg,
                    std::vector<double>* bandAmpSq, std::vector<int>* bandBins) {
    const int n = cfg.fftSize;
    std::vector<std::complex<double>> buf(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) buf[static_cast<size_t>(i)] = std::complex<double>(frame[static_cast<size_t>(i)], 0.0);
    const auto X = fft(std::move(buf));
    bandAmpSq->assign(static_cast<size_t>(cfg.bands), 0.0);
    bandBins->assign(static_cast<size_t>(cfg.bands), 0);
    const int half = n / 2;
    for (int k = 1; k < half; ++k) { // single-sided, DC excluded
        const double f = double(k) * cfg.sampleRate / n;
        if (f < cfg.fMin || f >= cfg.fMax) continue;
        const double mag = 2.0 * std::abs(X[static_cast<size_t>(k)]) / n;
        const int b = bandIndexOf(f, cfg);
        (*bandAmpSq)[static_cast<size_t>(b)] += mag * mag;
        ++(*bandBins)[static_cast<size_t>(b)];
    }
    for (int b = 0; b < cfg.bands; ++b) {
        const int c = (*bandBins)[static_cast<size_t>(b)];
        if (c > 0) (*bandAmpSq)[static_cast<size_t>(b)] /= double(c);
    }
}

// Per-frame COMPLEX band sums were prototyped here for inter-band coherence
// (F1-v2), but frame-averaged cross-band coherence cancels for
// frequency-distinct content (phase rotates 2*pi*df*hop/sr per frame) - the
// transient phase-vs-frequency content lives in the per-band ATTACK times
// (envelopeSummary) instead. See tasks/00035 F1-v2 scope item 3.

// Empty bands (bin mask == 0) take the nearest non-empty neighbor's value;
// a fully empty row floors at kDbFloor.
void fillEmptyBands(std::vector<double>& row, const std::vector<int>& bins) {
    bool any = false;
    for (size_t b = 0; b < row.size(); ++b)
        if (bins[b] > 0) { any = true; break; }
    if (!any) { std::fill(row.begin(), row.end(), kDbFloor); return; }
    int last = -1;
    for (size_t b = 0; b < row.size(); ++b) {
        if (bins[b] > 0) last = static_cast<int>(b);
        else if (last >= 0) row[b] = row[static_cast<size_t>(last)];
    }
    last = -1;
    for (size_t b = row.size(); b-- > 0;) {
        if (bins[b] > 0) last = static_cast<int>(b);
        else if (last >= 0) row[b] = row[static_cast<size_t>(last)];
    }
}

std::vector<double> resampleLinear(const std::vector<double>& v, size_t m) {
    if (v.empty()) return {};
    if (m <= 1) return std::vector<double>(m, v.front());
    std::vector<double> out(m);
    const double scale = double(v.size() - 1) / double(m - 1);
    for (size_t i = 0; i < m; ++i) {
        const double t = double(i) * scale;
        const size_t i0 = static_cast<size_t>(t);
        const double frac = t - double(i0);
        const size_t i1 = (i0 + 1 < v.size()) ? i0 + 1 : v.size() - 1;
        out[i] = v[i0] * (1.0 - frac) + v[i1] * frac;
    }
    return out;
}

} // namespace

// --- DSP utilities ------------------------------------------------------------

std::vector<std::complex<double>> fft(std::vector<std::complex<double>> x) {
    const size_t n = x.size();
    if (n == 0) return x;
    if ((n & (n - 1)) != 0)
        throw std::invalid_argument("mo::fft: length must be a power of two");
    if (n == 1) return x;
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * kPi / double(len);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        const size_t half = len / 2;
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (size_t k = 0; k < half; ++k) {
                const auto u = x[i + k];
                const auto v = x[i + k + half] * w;
                x[i + k] = u + v;
                x[i + k + half] = u - v;
                w *= wl;
            }
        }
    }
    return x;
}

std::vector<double> hannWindow(int n) {
    std::vector<double> w(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
        w[static_cast<size_t>(i)] = 0.5 * (1.0 - std::cos(2.0 * kPi * i / n));
    return w;
}

// --- analysis -------------------------------------------------------------------

std::vector<float> normalizeRms(const std::vector<float>& x, double targetDbfs) {
    std::vector<float> y(x.size());
    if (x.empty()) return y;
    double s = 0.0;
    for (float v : x) s += double(v) * v;
    const double rms = std::sqrt(s / x.size());
    const double target = std::pow(10.0, targetDbfs / 20.0);
    const double scale = (rms > 1e-12) ? target / rms : 0.0;
    for (size_t i = 0; i < x.size(); ++i) y[i] = float(x[i] * scale);
    return y;
}

std::vector<double> bandSpectrum(const std::vector<float>& x, const SpectrumConfig& cfg) {
    validateCfg(cfg);
    std::vector<std::vector<double>> frames;
    makeFramesWithRms(x, cfg, &frames, nullptr);
    std::vector<double> total(static_cast<size_t>(cfg.bands), 0.0);
    std::vector<int> count(static_cast<size_t>(cfg.bands), 0);
    std::vector<double> ba(static_cast<size_t>(cfg.bands));
    std::vector<int> bb(static_cast<size_t>(cfg.bands));
    for (const auto& fr : frames) {
        frameBandAmpSq(fr, cfg, &ba, &bb);
        for (int b = 0; b < cfg.bands; ++b) {
            total[static_cast<size_t>(b)] += ba[static_cast<size_t>(b)];
            count[static_cast<size_t>(b)] += bb[static_cast<size_t>(b)];
        }
    }
    std::vector<double> out(static_cast<size_t>(cfg.bands), kDbFloor);
    // ba[b] is ALREADY the per-frame per-bin average (frameBandAmpSq
    // divides by the band's bin count); average those across frames.
    // Dividing by `count` here too would divide by the bin count TWICE
    // (a 1211-bin band would read ~31 dB low vs a 5-bin band - caught
    // by the white-noise flatness test as a 24 dB tilt).
    const size_t nf = frames.size();
    for (int b = 0; b < cfg.bands; ++b) {
        const int c = count[static_cast<size_t>(b)];
        if (c > 0 && nf > 0)
            out[static_cast<size_t>(b)] = dbOf(total[static_cast<size_t>(b)] / double(nf));
    }
    fillEmptyBands(out, count);
    return out;
}

std::vector<std::vector<double>> bandEnvelopes(const std::vector<float>& x,
                                               const SpectrumConfig& cfg) {
    validateCfg(cfg);
    std::vector<std::vector<double>> frames;
    makeFramesWithRms(x, cfg, &frames, nullptr);
    std::vector<std::vector<double>> out;
    out.reserve(frames.size());
    std::vector<double> ba(static_cast<size_t>(cfg.bands));
    std::vector<int> bb(static_cast<size_t>(cfg.bands));
    for (const auto& fr : frames) {
        frameBandAmpSq(fr, cfg, &ba, &bb);
        std::vector<double> row(static_cast<size_t>(cfg.bands), kDbFloor);
        for (int b = 0; b < cfg.bands; ++b) {
            if (bb[static_cast<size_t>(b)] > 0)
                row[static_cast<size_t>(b)] = dbOf(ba[static_cast<size_t>(b)]);
        }
        fillEmptyBands(row, bb);
        out.push_back(std::move(row));
    }
    return out;
}

// --- F1-v2 features ----------------------------------------------------------

int detectOnsetFrame(const std::vector<std::vector<double>>& env, double riseDb) {
    if (env.empty()) return 0;
    // Per-frame level = mean of the non-floor bands (dB mean; floor values
    // only occur for empty rows, which fillEmptyBands already repaired).
    std::vector<double> lvl(env.size());
    for (size_t f = 0; f < env.size(); ++f) {
        double s = 0.0;
        int c = 0;
        for (double v : env[f])
            if (v > -200.0) { s += v; ++c; }
        lvl[f] = (c > 0) ? s / double(c) : -240.0;
    }
    std::vector<double> sorted = lvl;
    std::sort(sorted.begin(), sorted.end());
    const double q = sorted[sorted.size() / 5];   // 20th percentile
    const double thr = q + riseDb;
    for (size_t f = 0; f < lvl.size(); ++f)
        if (lvl[f] >= thr && lvl[f] > -200.0)
            return static_cast<int>(f);
    return 0;   // nothing exceeded the threshold (near-silent)
}

void alignedSlicePair(const std::vector<float>& a, const std::vector<float>& b,
                      const std::vector<std::vector<double>>& env, int fftSize,
                      std::vector<float>* outA, std::vector<float>* outB) {
    if (outA == nullptr) return;
    outA->clear();
    if (outB != nullptr) outB->clear();
    if (a.empty() || fftSize <= 0) return;
    const int o = detectOnsetFrame(env);
    const int64_t hop = fftSize / 2;
    const int64_t base = std::max<int64_t>(0, int64_t(o) * hop);
    // Loudest sample within the detected frame's extent (+ a hop/4 margin
    // before it): the transient's attack point, sample-accurate.
    const int64_t lo = std::max<int64_t>(0, base - hop / 4);
    const int64_t hi = std::min<int64_t>(int64_t(a.size()), base + fftSize);
    int64_t onset = base;
    double bv = -1.0;
    for (int64_t i = lo; i < hi; ++i) {
        const double v = std::fabs(double(a[static_cast<size_t>(i)]));
        if (v > bv) { bv = v; onset = i; }
    }
    // Slice so the onset lands fftSize/4 into the output (zero-padded front
    // when the onset sits earlier): the transient always lands at the same
    // relative position in the first analysis frame (Hann weight ~0.5).
    const int64_t pad = fftSize / 4;
    const int64_t start = std::max<int64_t>(0, onset - pad);
    const int64_t front = pad - (onset - start);   // 0 when onset >= pad
    const int64_t take = int64_t(a.size()) - start;
    outA->assign(static_cast<size_t>(front + take), 0.0f);
    for (int64_t i = 0; i < take; ++i)
        outA->at(static_cast<size_t>(front + i)) = a[static_cast<size_t>(start + i)];
    if (outB != nullptr && b.size() == a.size()) {
        outB->assign(static_cast<size_t>(front + take), 0.0f);
        for (int64_t i = 0; i < take; ++i)
            outB->at(static_cast<size_t>(front + i)) = b[static_cast<size_t>(start + i)];
    }
}

std::vector<float> onsetAlignedSlice(const std::vector<float>& x,
                                     const std::vector<std::vector<double>>& env,
                                     int fftSize) {
    std::vector<float> out;
    alignedSlicePair(x, x, env, fftSize, &out, nullptr);
    return out;
}

std::vector<float> channelBalance(const std::vector<float>& planar, int ch,
                                  int64_t frames) {
    std::vector<float> y = planar;
    if (ch <= 1 || frames <= 0) return y;
    const size_t n = static_cast<size_t>(frames);
    if (planar.size() < static_cast<size_t>(ch) * n) return y;   // ragged: unchanged
    std::vector<double> rms(static_cast<size_t>(ch), 0.0);
    double sum = 0.0;
    for (int c = 0; c < ch; ++c) {
        double s = 0.0;
        for (int64_t f = 0; f < frames; ++f) {
            const double v = double(planar[static_cast<size_t>(c) * n
                                        + static_cast<size_t>(f)]);
            s += v * v;
        }
        rms[static_cast<size_t>(c)] = std::sqrt(s / double(frames));
        sum += rms[static_cast<size_t>(c)];
    }
    const double target = sum / double(ch);
    for (int c = 0; c < ch; ++c) {
        if (rms[static_cast<size_t>(c)] < 1e-9) continue;   // near-silent: as-is
        const double g = target / rms[static_cast<size_t>(c)];
        for (int64_t f = 0; f < frames; ++f) {
            auto& v = y[static_cast<size_t>(c) * n + static_cast<size_t>(f)];
            v = static_cast<float>(double(v) * g);
        }
    }
    return y;
}

void midSide(const std::vector<float>& planar, int ch, int64_t frames,
             std::vector<float>* mid, std::vector<float>* side) {
    if (mid == nullptr || side == nullptr) return;
    mid->clear();
    side->clear();
    if (frames <= 0 || ch <= 0) return;
    const size_t n = static_cast<size_t>(frames);
    if (planar.size() < static_cast<size_t>(ch) * n) return;   // ragged: empty
    if (ch == 1) {
        mid->assign(planar.begin(), planar.begin() + static_cast<long>(n));
        side->assign(n, 0.0f);
        return;
    }
    mid->assign(n, 0.0f);
    side->assign(n, 0.0f);
    if (ch == 2) {
        for (size_t f = 0; f < n; ++f) {
            const double l = double(planar[f]);
            const double r = double(planar[n + f]);
            (*mid)[f] = static_cast<float>(0.5 * (l + r));
            (*side)[f] = static_cast<float>(0.5 * (l - r));
        }
        return;
    }
    // ch > 2: mid = channel mean, side = zeros (documented simplification)
    for (int c = 0; c < ch; ++c)
        for (size_t f = 0; f < n; ++f)
            (*mid)[f] = static_cast<float>(double((*mid)[f])
                     + double(planar[static_cast<size_t>(c) * n + f]));
    for (size_t f = 0; f < n; ++f)
        (*mid)[f] = static_cast<float>(double((*mid)[f]) / double(ch));
}

std::vector<double> envelopeCoherence(
        const std::vector<std::vector<double>>& envA,
        const std::vector<std::vector<double>>& envB) {
    if (envA.empty() || envB.empty() || envA.size() != envB.size()) return {};
    const size_t frames = envA.size();
    const size_t bands = envA[0].size();
    if (bands == 0 || envB[0].size() != bands) return {};
    std::vector<double> out(bands, 0.0);
    for (size_t b = 0; b < bands; ++b) {
        // Linear energies from dB (floor -240 dB -> ~1e-24, harmless).
        std::vector<double> a(frames), c(frames);
        double sa = 0.0, sc = 0.0;
        for (size_t t = 0; t < frames; ++t) {
            a[t] = std::pow(10.0, envA[t][b] / 10.0);
            c[t] = std::pow(10.0, envB[t][b] / 10.0);
            sa += a[t];
            sc += c[t];
        }
        const double ma = sa / double(frames), mc = sc / double(frames);
        double va = 0.0, vc = 0.0, cov = 0.0;
        for (size_t t = 0; t < frames; ++t) {
            const double da = a[t] - ma, dc = c[t] - mc;
            va += da * da;
            vc += dc * dc;
            cov += da * dc;
        }
        if (va <= 1e-24 || vc <= 1e-24) { out[b] = 0.0; continue; }
        const double r = cov / std::sqrt(va * vc);
        out[b] = std::max(-1.0, std::min(1.0, r));
    }
    return out;
}

std::vector<double> msBalanceTrajectory(const std::vector<float>& mid,
                                        const std::vector<float>& side,
                                        int sampleRate, int windowMs) {
    if (sampleRate <= 0 || windowMs <= 0 || mid.empty() || side.empty()
        || mid.size() != side.size())
        return {0.0, 0.0};
    const int64_t W = static_cast<int64_t>(
        std::lround(double(windowMs) * double(sampleRate) / 1000.0));
    if (W <= 0) return {0.0, 0.0};
    const int64_t H = std::max<int64_t>(1, W / 4);
    const int64_t n = static_cast<int64_t>(mid.size());
    if (n < W) return {0.0, 0.0};
    std::vector<double> ratios;
    for (int64_t s = 0; s + W <= n; s += H) {
        double sm = 0.0, ss = 0.0;
        for (int64_t i = s; i < s + W; ++i) {
            const double m = double(mid[static_cast<size_t>(i)]);
            const double d = double(side[static_cast<size_t>(i)]);
            sm += m * m;
            ss += d * d;
        }
        if (sm <= 1e-12) continue;   // silent-mid window: ratio undefined
        ratios.push_back(std::sqrt(ss / double(W)) / std::sqrt(sm / double(W)));
    }
    if (ratios.empty()) return {0.0, 0.0};
    double sum = 0.0;
    for (double r : ratios) sum += r;
    const double mean = sum / double(ratios.size());
    double v = 0.0;
    for (double r : ratios) v += (r - mean) * (r - mean);
    return {mean, std::sqrt(v / double(ratios.size()))};
}

std::vector<double> fluxAndCentroidStats(const std::vector<std::vector<double>>& envDb,
                                         const SpectrumConfig& cfg) {
    if (envDb.empty() || envDb[0].empty()) return {};
    const size_t frames = envDb.size(), bands = envDb[0].size();
    for (const auto& row : envDb)
        if (row.size() != bands) return {};
    // Geometric band centers (same log-spacing convention as the spectra)
    std::vector<double> centers(bands, 0.0);
    const double lo = cfg.fMin > 0.0 ? cfg.fMin : 20.0;
    const double hi = cfg.fMax > lo ? cfg.fMax : lo * 100.0;
    for (size_t b = 0; b < bands; ++b) {
        const double e0 = lo * std::pow(hi / lo, double(b) / double(bands));
        const double e1 = lo * std::pow(hi / lo, double(b + 1) / double(bands));
        centers[b] = std::sqrt(e0 * e1);
    }
    // Linear energies (dB envelope -> power)
    std::vector<std::vector<double>> e(frames, std::vector<double>(bands, 0.0));
    for (size_t t = 0; t < frames; ++t)
        for (size_t b = 0; b < bands; ++b)
            e[t][b] = std::pow(10.0, envDb[t][b] / 10.0);
    std::vector<double> out;
    // Flux trajectory stats
    std::vector<double> flux;
    if (frames >= 2) {
        for (size_t t = 1; t < frames; ++t) {
            double num = 0.0, tot = 0.0;
            for (size_t b = 0; b < bands; ++b) {
                num += std::fabs(e[t][b] - e[t - 1][b]);
                tot += 0.5 * (e[t][b] + e[t - 1][b]);
            }
            flux.push_back(num / (tot + 1e-12));
        }
    }
    if (!flux.empty()) {
        double s = 0.0;
        for (double v : flux) s += v;
        const double m = s / double(flux.size());
        double va = 0.0;
        for (double v : flux) va += (v - m) * (v - m);
        out.push_back(m);
        out.push_back(std::sqrt(va / double(flux.size())));
    } else {
        out.push_back(0.0);
        out.push_back(0.0);
    }
    // Centroid trajectory stats
    std::vector<double> cent;
    for (size_t t = 0; t < frames; ++t) {
        double num = 0.0, den = 0.0;
        for (size_t b = 0; b < bands; ++b) {
            num += centers[b] * e[t][b];
            den += e[t][b];
        }
        if (den <= 1e-18) continue;   // silent frame: no centroid
        cent.push_back(num / den);
    }
    if (cent.size() >= 2) {
        double s = 0.0;
        for (double v : cent) s += v;
        const double m = s / double(cent.size());
        double m2 = 0.0, m3 = 0.0, m4 = 0.0;
        for (double v : cent) {
            const double d = v - m;
            m2 += d * d; m3 += d * d * d; m4 += d * d * d * d;
        }
        const double n = double(cent.size());
        const double sd = std::sqrt(m2 / n);
        out.push_back(m);
        out.push_back(sd);
        out.push_back(sd > 1e-9 ? (m3 / n) / (sd * sd * sd) : 0.0);
        out.push_back(sd > 1e-9 ? (m4 / n) / (sd * sd * sd * sd) : 0.0);
    } else {
        out.push_back(cent.empty() ? 0.0 : cent[0]);
        out.push_back(0.0);
        out.push_back(0.0);
        out.push_back(0.0);
    }
    return out;
}

std::vector<double> modulationSpectrum(const std::vector<std::vector<double>>& envDb,
                                       double frameMs) {
    if (envDb.empty() || envDb[0].empty() || !(frameMs > 0.0)) return {};
    const size_t frames = envDb.size(), bands = envDb[0].size();
    for (const auto& row : envDb)
        if (row.size() != bands) return {};
    // Short files (< 4 frames) have no measurable modulation: return the
    // neutral ZEROS, never {} - a ragged feature vector would poison the
    // whole family model (real_kick_11.wav is 0.08 s = 1-2 frames; this
    // exact mismatch crashed an early v3 smoke as an uncaught ragged throw).
    if (frames < 4) return std::vector<double>(5, 0.0);
    // Total linear energy envelope, mean-detrended
    std::vector<double> e(frames, 0.0);
    for (size_t t = 0; t < frames; ++t) {
        double s = 0.0;
        for (size_t b = 0; b < bands; ++b)
            s += std::pow(10.0, envDb[t][b] / 10.0);
        e[t] = s;
    }
    double mean = 0.0;
    for (double v : e) mean += v;
    mean /= double(frames);
    for (double& v : e) v -= mean;
    // Periodic Hann window: a detrended envelope generally does NOT start
    // and end at the same value, and a rectangular-window DFT leaks hard
    // from that edge discontinuity (measured: a coherent 5-cycle wobble
    // spread to only 47% in-band). Windowing concentrates the modulation
    // energy as modulation-spectrum analysis standardizes.
    for (size_t t = 0; t < frames; ++t)
        e[t] *= 0.5 * (1.0 - std::cos(2.0 * kPi * double(t) / double(frames)));
    // Direct DFT (frames are few; O(N^2) is fine), ONE-SIDED: k = 1..N/2.
    // A real envelope's bins k > N/2 mirror the negative frequencies
    // (X[N-k] = conj(X[k)]); counting them as high modulation frequencies
    // double-counts and splits every band ~50/50 (measured: a coherent
    // in-band sine read exactly 0.5000 because its mirror landed in the
    // >16 Hz band). Bands above the envelope Nyquist (rate/2) therefore
    // stay empty unless frameMs is small - physically honest.
    const double rateHz = 1000.0 / frameMs;          // envelope sample rate
    const double binHz = rateHz / double(frames);    // DFT bin spacing
    const double edges[6] = {0.0, 0.5, 2.0, 6.0, 16.0, 1e9};
    std::vector<double> bandPow(5, 0.0);
    const size_t kmax = frames / 2;
    for (size_t k = 1; k <= kmax; ++k) {             // k=0 is DC (excluded)
        std::complex<double> acc(0.0, 0.0);
        for (size_t t = 0; t < frames; ++t) {
            const double w = 2.0 * kPi * double(k) * double(t) / double(frames);
            acc += e[t] * std::polar(1.0, -w);
        }
        const double pwr = std::norm(acc) / double(frames);   // scaled power
        const double f = double(k) * binHz;
        for (int b = 0; b < 5; ++b)
            if (f >= edges[b] && f < edges[b + 1]) { bandPow[static_cast<size_t>(b)] += pwr; break; }
    }
    // Normalize to fractions of total modulation power
    double total = 0.0;
    for (double p : bandPow) total += p;
    if (total <= 1e-24) return std::vector<double>(5, 0.0);   // constant envelope
    for (double& p : bandPow) p /= total;
    return bandPow;
}

namespace {
// Shared window clamp for the envelope-matrix features: [lo, hi) frame range.
void clampWindow(size_t nFrames, int startFrame, int windowFrames, int* lo, int* hi) {
    *lo = std::max(0, startFrame);
    int h = (windowFrames > 0) ? std::min(*lo + windowFrames, (int)nFrames)
                               : (int)nFrames;
    *hi = std::max(*lo, std::min(h, (int)nFrames));
}
} // namespace

std::vector<double> pooledSpectrum(const std::vector<std::vector<double>>& env,
                                   int startFrame, int windowFrames) {
    const size_t n = env.empty() ? 0u : env[0].size();
    std::vector<double> out(2 * n, kDbFloor);
    if (env.empty()) return out;
    int lo = 0, hi = 0;
    clampWindow(env.size(), startFrame, windowFrames, &lo, &hi);
    if (lo >= (int)env.size()) return out;
    std::vector<std::vector<double>> col(n);
    for (int f = lo; f < hi; ++f)
        for (size_t b = 0; b < n; ++b)
            col[b].push_back(env[static_cast<size_t>(f)][b]);
    for (size_t b = 0; b < n; ++b) {
        auto& v = col[b];
        if (v.empty()) continue;
        const size_t m = v.size() / 2;
        std::nth_element(v.begin(), v.begin() + static_cast<long>(m), v.end());
        double med = v[m];
        if (v.size() % 2 == 0)
            med = 0.5 * (v[m] + *std::max_element(v.begin(), v.begin() + static_cast<long>(m)));
        out[b] = med;
        out[n + b] = *std::max_element(v.begin(), v.end());
    }
    return out;
}

std::vector<double> envelopeSummary(const std::vector<std::vector<double>>& env,
                                    int startFrame, int windowFrames, double frameMs) {
    const size_t n = env.empty() ? 0u : env[0].size();
    std::vector<double> out(3 * n, 0.0);
    if (env.empty() || !(frameMs > 0.0)) return out;
    int lo = 0, hi = 0;
    clampWindow(env.size(), startFrame, windowFrames, &lo, &hi);
    if (lo >= (int)env.size()) return out;
    const double nf = double(hi - lo);
    for (size_t b = 0; b < n; ++b) {
        int peak = lo;
        double pk = env[static_cast<size_t>(lo)][b];
        double sum = 0.0;
        for (int f = lo; f < hi; ++f) {
            const double v = env[static_cast<size_t>(f)][b];
            sum += v;
            if (v > pk) { pk = v; peak = f; }
        }
        int decayEnd = hi;   // censored at the window end
        for (int f = peak + 1; f < hi; ++f)
            if (env[static_cast<size_t>(f)][b] < pk - 20.0) { decayEnd = f; break; }
        out[b]         = double(peak - lo) * frameMs / 100.0;
        out[n + b]     = double(decayEnd - peak) * frameMs / 100.0;
        out[2 * n + b] = (pk - sum / nf) / 10.0;
    }
    return out;
}

// bandCoherence was removed before shipping: frame-averaged cross-band
// coherence cancels for frequency-distinct content (the phase rotates
// 2*pi*df*hop/sr per frame, so |mean cross-spectrum| -> ~1/sqrt(N)). The
// transient phase-vs-frequency content is captured by the per-band ATTACK
// times in envelopeSummary instead. See tasks/00035 F1-v2 item 3.

LevelProfile gainProfiles(const std::vector<float>& in, const std::vector<float>& out,
                          const SpectrumConfig& cfg, int bins) {
    if (in.size() != out.size())
        throw std::invalid_argument("mo::gainProfiles: in/out length mismatch");
    if (bins < 1)
        throw std::invalid_argument("mo::gainProfiles: bins must be >= 1");
    validateCfg(cfg);
    LevelProfile prof;
    std::vector<std::vector<double>> fin, fout;
    std::vector<double> rin;
    makeFramesWithRms(in, cfg, &fin, &rin);
    makeFramesWithRms(out, cfg, &fout, nullptr);
    if (fin.empty()) return prof;
    const size_t nf = fin.size();
    const int nb = std::min(bins, static_cast<int>(nf));
    std::vector<int> order(nf);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return rin[static_cast<size_t>(a)] < rin[static_cast<size_t>(b)]; });
    std::vector<double> bin(static_cast<size_t>(cfg.bands)), bout(static_cast<size_t>(cfg.bands));
    std::vector<int> cin_(static_cast<size_t>(cfg.bands)), cout_(static_cast<size_t>(cfg.bands));
    for (int g = 0; g < nb; ++g) {
        const size_t lo = nf * static_cast<size_t>(g) / static_cast<size_t>(nb);
        const size_t hi = nf * static_cast<size_t>(g + 1) / static_cast<size_t>(nb);
        double sumLevel = 0.0;
        std::vector<double> sumGain(static_cast<size_t>(cfg.bands), 0.0);
        for (size_t f = lo; f < hi; ++f) {
            sumLevel += rin[f];
            frameBandAmpSq(fin[f], cfg, &bin, &cin_);
            frameBandAmpSq(fout[f], cfg, &bout, &cout_);
            for (int b = 0; b < cfg.bands; ++b) {
                const int cb = cin_[static_cast<size_t>(b)];
                const int co = cout_[static_cast<size_t>(b)];
                const double ib = (cb > 0) ? dbOf(bin[static_cast<size_t>(b)]) : kDbFloor;
                const double ob = (co > 0) ? dbOf(bout[static_cast<size_t>(b)]) : kDbFloor;
                sumGain[static_cast<size_t>(b)] += ob - ib;
            }
        }
        prof.levelCentersDb.push_back(sumLevel / double(hi - lo));
        std::vector<double> row(static_cast<size_t>(cfg.bands));
        for (int b = 0; b < cfg.bands; ++b)
            row[static_cast<size_t>(b)] = sumGain[static_cast<size_t>(b)] / double(hi - lo);
        prof.gainsDb.push_back(std::move(row));
    }
    return prof;
}

// --- distances -------------------------------------------------------------------

double spectralDistance(const std::vector<double>& a, const std::vector<double>& b) {
    if (a.size() != b.size())
        throw std::invalid_argument("mo::spectralDistance: length mismatch");
    if (a.empty()) return 0.0;
    double s = 0.0;
    for (size_t i = 0; i < a.size(); ++i) {
        const double d = a[i] - b[i];
        s += d * d;
    }
    return std::sqrt(s / a.size());
}

double envelopeDistance(const std::vector<std::vector<double>>& a,
                        const std::vector<std::vector<double>>& b) {
    if (a.empty() != b.empty())
        throw std::invalid_argument("mo::envelopeDistance: one matrix empty, other not");
    if (a.empty()) return 0.0;
    if (a[0].size() != b[0].size())
        throw std::invalid_argument("mo::envelopeDistance: band count mismatch");
    for (const auto& row : a)
        if (row.size() != a[0].size())
            throw std::invalid_argument("mo::envelopeDistance: ragged matrix a");
    for (const auto& row : b)
        if (row.size() != b[0].size())
            throw std::invalid_argument("mo::envelopeDistance: ragged matrix b");
    const size_t nA = a.size(), nB = b.size();
    const size_t n = (nA < nB) ? nA : nB; // resample both to the shorter (symmetric)
    const size_t bands = a[0].size();
    double s = 0.0;
    size_t cnt = 0;
    for (size_t band = 0; band < bands; ++band) {
        std::vector<double> colA(nA), colB(nB);
        for (size_t f = 0; f < nA; ++f) colA[f] = a[f][band];
        for (size_t f = 0; f < nB; ++f) colB[f] = b[f][band];
        const auto ra = resampleLinear(colA, n);
        const auto rb = resampleLinear(colB, n);
        for (size_t f = 0; f < n; ++f) {
            const double d = ra[f] - rb[f];
            s += d * d;
            ++cnt;
        }
    }
    return cnt ? std::sqrt(s / cnt) : 0.0;
}

double profileDistance(const LevelProfile& a, const LevelProfile& b) {
    if (a.levelCentersDb.size() != b.levelCentersDb.size())
        throw std::invalid_argument("mo::profileDistance: bin count mismatch");
    if (a.gainsDb.size() != b.gainsDb.size())
        throw std::invalid_argument("mo::profileDistance: bin count mismatch (gains)");
    double maxDc = 0.0;
    for (size_t i = 0; i < a.levelCentersDb.size(); ++i)
        maxDc = std::max(maxDc, std::fabs(a.levelCentersDb[i] - b.levelCentersDb[i]));
    if (maxDc > 1e-9)
        throw std::invalid_argument("mo::profileDistance: level centers differ");
    double s = 0.0;
    size_t cnt = 0;
    for (size_t i = 0; i < a.gainsDb.size(); ++i) {
        if (a.gainsDb[i].size() != b.gainsDb[i].size())
            throw std::invalid_argument("mo::profileDistance: band count mismatch");
        for (size_t j = 0; j < a.gainsDb[i].size(); ++j) {
            const double d = a.gainsDb[i][j] - b.gainsDb[i][j];
            s += d * d;
            ++cnt;
        }
    }
    return cnt ? std::sqrt(s / cnt) : 0.0;
}

} // namespace mo
} // namespace heddle