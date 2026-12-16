// F1 - analysis core for the match family (docs/MATCH_FAMILY.md, tasks
// 00033-00037). Pure C++17, no plugins, no JUCE: log-band spectra,
// per-band short-time envelopes, gain-vs-level profiles, level
// normalization and the family's distance functions. Deterministic; the
// foundation every surface stands on (matcher costs, validity sampler,
// axis calibration, hum trajectories).
//
// Conventions:
//  - Frequencies in Hz; levels in dB (dBFS where a reference is implied;
//    0 dBFS = full scale).
//  - Band edges are geometric (log) spaced between fMin and fMax.
//  - A "spectrum" here is the per-band average power level in dB, length
//    == SpectrumConfig::bands. Band level = average power per FFT bin
//    within the band (PSD-like): white noise reads flat; a narrow tone's
//    band level is diluted by the band's bin count (consistent for
//    matching - target and measurement share the definition).
//  - Empty bands (no FFT bins fall inside; possible when a band is
//    narrower than one FFT bin) are filled from the nearest non-empty
//    neighbor band; a fully empty result floors at -240 dB.
#pragma once

#include <complex>
#include <cstdint>
#include <vector>

namespace heddle {
namespace mo {

struct SpectrumConfig {
    int sampleRate = 44100;
    int fftSize    = 4096;    // power of two
    int bands      = 24;      // log-spaced analysis bands
    double fMin    = 20.0;
    double fMax    = 20000.0;
};

// --- small DSP utilities (exposed for testing/reuse) -----------------------

// In-place iterative radix-2 FFT. Length must be a power of two
// (std::invalid_argument otherwise).
std::vector<std::complex<double>> fft(std::vector<std::complex<double>> x);

// Periodic Hann window of length n.
std::vector<double> hannWindow(int n);

// --- analysis ---------------------------------------------------------------

// Level-normalize x so its RMS equals targetDbfs (dBFS). Returns a copy;
// empty input -> empty output.
std::vector<float> normalizeRms(const std::vector<float>& x, double targetDbfs);

// Per-band average spectrum (dB) over the whole signal: frames of
// fftSize (hop = fftSize/2, Hann-windowed, zero-padded tail), per-band
// average power -> dB. Frequencies outside [fMin, fMax) are ignored.
std::vector<double> bandSpectrum(const std::vector<float>& x,
                                 const SpectrumConfig& cfg);

// Per-frame band envelopes: [frame][band] in dB (same framing as
// bandSpectrum). Empty signal -> empty matrix. Rectangular output
// (every row has cfg.bands entries).
std::vector<std::vector<double>> bandEnvelopes(const std::vector<float>& x,
                                               const SpectrumConfig& cfg);

// --- F1-v2 features (tasks/00035: onset-aligned, pooled, envelope-aware,
// coherence; the position-artifact + dynamics-blindness fixes) ---------------
// All windowed features share the bandEnvelopes framing (fftSize Hann,
// hop = fftSize/2, frame duration frameMs = 500*fftSize/sampleRate).

// Onset frame: the first frame whose mean non-floor band level rises above
// the file's quiet reference (20th percentile of per-frame levels) + riseDb.
// One-shots with leading silence -> first audible frame; this is what makes
// the pooled features position-invariant. Returns 0 when nothing exceeds
// the threshold (near-silent input) or env is empty.
int detectOnsetFrame(const std::vector<std::vector<double>>& env,
                     double riseDb = 6.0);

// Onset-aligned slice (F1-v2 assembly entry point): detect the onset frame
// in env, refine to the loudest sample within that frame's extent, then
// return the signal starting fftSize/4 samples BEFORE the onset (zero-
// padded front when the onset is earlier). The transient always lands at
// the same relative position in the first analysis frame (Hann weight
// ~0.5 there) - the edge taper that made v0 position-sensitive (+192.5 for
// a 25 ms delay) cannot occur. Returns {} for empty input.
std::vector<float> onsetAlignedSlice(const std::vector<float>& x,
                                     const std::vector<std::vector<double>>& env,
                                     int fftSize);

// --- F1-v2 stereo + channel levels (user 2026-12-16: "levels - ensure
// similar on all channels by default if not mono, for stereo match mid+side")

// Per-channel RMS equalization: every channel scaled so its RMS equals the
// arithmetic mean of the per-channel RMSes (channel imbalance is an artifact
// for matching, not content). ch <= 1 -> copy unchanged. Near-silent
// channels (RMS < 1e-9) stay as-is. Planar layout: channel-major
// (x[c*frames + f]), the host's readWavPlanar convention.
std::vector<float> channelBalance(const std::vector<float>& planar, int ch,
                                  int64_t frames);

// Mid/side decomposition into fresh vectors: ch == 2 -> mid = (L+R)/2,
// side = (L-R)/2; ch == 1 -> mid = x, side = zeros; ch > 2 -> mid = channel
// mean, side = zeros (v2 is stereo-only; documented simplification).
// frames <= 0 or ragged input -> both outputs empty.
void midSide(const std::vector<float>& planar, int ch, int64_t frames,
             std::vector<float>* mid, std::vector<float>* side);

// onsetAlignedSlice for a PAIR: the onset is detected from envA (the mid
// channel) and BOTH channels are sliced at the SAME sample offset with the
// same zero-padded front. outB is skipped when null or size-mismatched.
// onsetAlignedSlice is a thin wrapper over this.
void alignedSlicePair(const std::vector<float>& a, const std::vector<float>& b,
                      const std::vector<std::vector<double>>& envA, int fftSize,
                      std::vector<float>* outA, std::vector<float>* outB);

// --- F1-v3 stereo dynamics (tasks/00035 F1-v3 items 4-5; wiki
// concepts/stereo-width-metering) ---------------------------------------

// Per-band INTER-CHANNEL envelope coherence: Pearson correlation of the
// LINEAR band energies (converted from the dB envelopes) across frames.
// gamma in [-1,1]; a band that is constant (zero variance) in either
// channel carries no information -> 0. Same-band L-vs-R - the legitimate
// cousin of the removed cross-band bandCoherence (see match-feature-space
// wiki page for why cross-band averaging cancels). Mismatched shapes -> {}.
std::vector<double> envelopeCoherence(const std::vector<std::vector<double>>& envA,
                                      const std::vector<std::vector<double>>& envB);

// Side/mid RMS-ratio trajectory: per window (default 400 ms, hop =
// window/4), ratio = rms(side)/rms(mid); windows with a near-silent mid
// are skipped. Returns {mean, std} of the trajectory - the width LEVEL
// and width CONSISTENCY (a within-sample smoothness feature in the
// two-axes sense). Degenerate input (too short, size mismatch, no valid
// window) -> {0, 0}.
std::vector<double> msBalanceTrajectory(const std::vector<float>& mid,
                                        const std::vector<float>& side,
                                        int sampleRate, int windowMs = 400);

// F1-v3 descriptor stats over band-energy envelopes (tasks/00035 F1-v3
// item 6; wiki concepts/timbre-descriptors - the Timbre Toolbox pattern of
// distribution stats over time-varying descriptors):
// - Relative spectral flux on the LINEAR band energies:
//     flux_t = sum_b |e_t(b) - e_{t-1}(b)| / (0.5*(sum_b e_t(b) +
//     sum_b e_{t-1}(b)) + 1e-12)
//   -> {mean, std}: rate of spectral change + its stability.
// - Per-frame spectral centroid (geometric band centers weighted by linear
//   energy; near-silent frames skipped) -> {mean, std, skew, kurtosis}
//   (kurtosis = plain beta2, not excess; degenerate spread -> 0).
// Returns 6 dims: [fluxMean, fluxStd, centMean, centStd, centSkew,
// centKurt]. Empty/ragged envelope -> {}.
std::vector<double> fluxAndCentroidStats(const std::vector<std::vector<double>>& envDb,
                                         const SpectrumConfig& cfg);

// F1-v3 modulation spectrum (tasks/00035 F1-v3 item 7; wiki
// concepts/timbre-descriptors): the "movement" character. Total linear
// band-energy envelope e_t = sum_b 10^(envDb[t][b]/10), mean-detrended,
// DFT'd at the envelope rate (1000/frameMs Hz), energy assigned to the
// modulation bands <0.5 / 0.5-2 / 2-6 / 6-16 / >16 Hz and normalized by
// the total modulation power -> 5 fractions summing to 1. This is the
// within-sample smoothness axis: slow drift vs pump vs rhythmic motion.
// REDUCTION (documented): the total envelope, not per-band - per-band x
// 5 modulation bands would add 120 dims without a clear payoff at this
// stage. Constant envelope (zero modulation power) -> all zeros. Fewer
// than 4 frames or frameMs <= 0 -> {}.
std::vector<double> modulationSpectrum(const std::vector<std::vector<double>>& envDb,
                                       double frameMs);

// Pooled per-band spectrum over frames [start, start+window) (window <= 0
// -> to the end): [median_b | max_b], 2*bands dims, dB scale. The median
// kills the position/silence artifact of the v0 whole-window mean (measured:
// 25 ms delay -> +192.5); the max keeps transient peak content.
std::vector<double> pooledSpectrum(const std::vector<std::vector<double>>& env,
                                   int startFrame, int windowFrames);

// Per-band envelope summary over the window: [attack_ms/100, decay_ms/100,
// crest_db/10] per band, 3*bands dims (bounded scales for kNN balance).
// attack = (peak frame - start)*frameMs; decay = peak -> 20 dB below peak
// (censored at window end); crest = peak - window mean. frameMs = frame
// duration in ms. The per-band attack IS the transient arrival time per
// frequency band - the phase-vs-frequency content of a local transient
// (inter-band coherence, by contrast, cancels under frame averaging for
// frequency-distinct content: the phase rotates 2*pi*df*hop/sr per frame).
std::vector<double> envelopeSummary(const std::vector<std::vector<double>>& env,
                                    int startFrame, int windowFrames,
                                    double frameMs);

// Gain-vs-level profiles: bin frames by their INPUT level into equal-count
// quantile bins, then average (output band level - input band level) per
// bin per band. gainsDb[bin][band]; levelCentersDb[bin] = mean raw input
// RMS (dBFS) of the bin's frames. Requires in.size() == out.size().
// Assumes both signals are non-silent within [fMin, fMax) - profiles of
// silent passages are meaningless.
struct LevelProfile {
    std::vector<double> levelCentersDb;
    std::vector<std::vector<double>> gainsDb; // [bin][band]
};
LevelProfile gainProfiles(const std::vector<float>& in,
                          const std::vector<float>& out,
                          const SpectrumConfig& cfg,
                          int bins = 8);

// --- distances (the family's cost vocabulary) -------------------------------

// RMS difference in dB between two band spectra. Same length required
// (std::invalid_argument otherwise); 0 iff identical.
double spectralDistance(const std::vector<double>& a,
                        const std::vector<double>& b);

// Envelope distance: per band, both trajectories are linearly resampled
// to the SHORTER frame count (symmetric), then the RMS of the difference
// (dB) over bands and frames. Both empty -> 0. Ragged or band-count
// mismatch -> std::invalid_argument.
double envelopeDistance(const std::vector<std::vector<double>>& a,
                        const std::vector<std::vector<double>>& b);

// Profile distance: RMS difference over [bin][band]. Level centers must
// match within 1e-9 dB (bins come from quantiles of the inputs; a
// mismatch means incompatible inputs) -> std::invalid_argument.
double profileDistance(const LevelProfile& a, const LevelProfile& b);

} // namespace mo
} // namespace heddle