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