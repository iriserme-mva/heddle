// heddle-match — offline spectrum+dynamics matcher (task 00035, family F2/O3).
//
//   heddle-match --source s.wav (--ref r.wav | --folder dir | both) --chain chain.json
//                [--params slot:Name,slot:Name2]
//                [--w-spectrum 1.0] [--w-dynamics 1.0] [--w-density 1.0]
//                [--max-evals 400] [--start-step 0.05] [--min-step 0.001]
//                [--warmup-sec 1.0]
//                [--optimizer compass|cma] [--seeds 1] [--rng-seed 20261215]
//                [--rank-samples 0] [--cma-sigma 0.25] [--density-k 5]
//                [--features v0|v2|v3]
//                [--explore N] [--explore-chains dir] [--explore-top 3]
//                [--joint-model] [--model-draws 48] [--model-rounds 2]
//                [--model-per-round 24] [--model-clusters 3]
//                [--out matched.wav] [--json matched.json] [--report report.md]
//                [--version]
//
// Renders the source through the chain for a candidate theta (normalized
// parameter vector over the managed set), measures the result against the
// reference with the F1 analysis core (level-normalized band spectra +
// per-band envelopes), and searches theta with the F2 compass optimizer.
// Outputs:
//   matched.wav   - the final render at the best theta (32-bit float)
//   matched.json  - the chain config with the managed params set to the best
//                   theta (loads directly into the live rack chain)
//   report.md     - starts/finals, cost breakdown, per-band table, caveats
//
// Design decisions (docs/MATCH_FAMILY.md R6/R7, tasks/00035):
//  - The render loop IS the tap: the chain is loaded ONCE; each theta
//    evaluation re-pushes params (backend.setParams) and re-renders the
//    source into memory - no plugin reloads per evaluation.
//  - Level is normalized OUT of the cost (the render is scaled to the
//    reference's RMS before measuring): constant volume is the trim's job
//    (family R5), the match targets timbre. Consequence: parameters that
//    only change level (a plain gain) are invisible to the cost - by design.
//  - A warmup of silence (default 1 s) precedes every measured render so
//    plugin state at the window start depends only on theta (deterministic
//    cost for state that decays under silence; plugins with long memories -
//    reverbs - may still show evaluation-to-evaluation noise; documented).
//  - v0 matches STATIC params only (curve params in the managed set are
//    rejected); curves elsewhere in the chain follow the render.cpp
//    timeline path unchanged.
//  - Targets: --ref (one file; spectra + envelopes) and/or --folder (a sound
//    FAMILY via the F3 density core: kNN mean distance of the render's
//    -18 dBFS-normalized 24-band spectrum to the family's per-file features;
//    "any folder of any sounds" spec in tasks/00035 - WAV/AIFF/FLAC native,
//    per-file rate/channel/length/level handled, junk skipped with a warning,
//    small folders OK). Both may combine.
//  - --explore N [--explore-chains dir] [--explore-top K]: EXPLORATION mode
//    (00035 addendum R1): N LHS parameter draws per chain across --chain plus
//    every *.json in dir (different plugin setups), the same source rendered
//    through each, ranked by cost; top-K saved as params+WAV artifacts next
//    to --out; ranked table in report.md. Chains re-load per variant group
//    (Chain::load replaces state); costs stay comparable across chains
//    (same source, same target, same features).
//  - Analysis is a stereo-downmix (mean of all channels) at the source
//    rate; 24 log bands, 20 Hz..min(20 kHz, 0.49*rate), 4096 FFT.
//
// Headless: same module set + pattern as heddle-render (no audio devices,
// no GUI; the JUCE message thread hosts the plugins).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <string>
#include <vector>

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include "JuceBackend.hpp"
#include "heddle/chain.hpp"
#include "heddle/config.hpp"
#include "heddle/mo_analysis.hpp"
#include "heddle/mo_cma.hpp"
#include "heddle/mo_density.hpp"
#include "heddle/mo_fitting.hpp"
#include "heddle/mo_loudness.hpp"
#include "heddle/mo_model.hpp"
#include "heddle/mo_sampler.hpp"
#include "heddle/mo_stats.hpp"
#include "nlohmann/json.hpp"   // F1-v2: pre-gain contract fields in matched.json

#include "heddle_version.hpp"
#ifndef HEDDLE_VERSION_STRING
#define HEDDLE_VERSION_STRING "unknown"
#endif

namespace {

int fail(const std::string& msg) {
    std::fprintf(stderr, "heddle-match: %s\n", msg.c_str());
    return 1;
}

void usage() {
    std::fprintf(stderr,
        "usage: heddle-match --source s.wav (--ref r.wav | --folder dir | both) --chain chain.json\n"
        "         [--params slot:Name,slot:Name2]  (default: all static params of enabled slots)\n"
        "         [--w-spectrum 1.0] [--w-dynamics 1.0] [--w-density 1.0] [--max-evals 400]\n"
        "         [--start-step 0.05] [--min-step 0.001] [--warmup-sec 1.0] [--avg-renders 1] [--eval-gap-sec 0]\n"
        "         [--optimizer compass|cma] [--seeds 1] [--rng-seed 20261215]\n"
        "         [--rank-samples 0] [--cma-sigma 0.25] [--density-k 5] [--features v0|v2|v3]\n"
        "         [--explore N] [--explore-chains dir] [--explore-top 3]\n"
        "         [--joint-model] [--model-draws 48] [--model-rounds 2] [--model-per-round 24] [--model-clusters 3]\n"
        "         [--out matched.wav] [--json matched.json] [--report report.md]\n"
        "         [--version]\n");
}

// A failed render must never look attractive: cost 0 would make the
// optimizer DIVE into broken evaluations. Failures cost kBadCost.
constexpr double kBadCost = 1e9;

struct Args {
    std::string source, ref, chain, folder;
    std::string paramsSpec; // "" = default managed set
    std::string out = "matched.wav", json = "matched.json", report = "report.md";
    double wSpectrum = 1.0, wDynamics = 1.0, wDensity = 1.0;
    int maxEvals = 400;
    double startStep = 0.05, minStep = 0.001, warmupSec = 1.0;
    int avgRenders = 1;   // 00042: R renders per eval; cost components averaged
    double evalGapSec = 0.0;  // 00043: silence processed AFTER noteOff so release
                              // tails decay before the next eval's trigger (0 = legacy)
    std::string optimizer = "compass"; // compass | cma
    bool jointModel = false; // --joint-model: design + SIRS + joint-likelihood fit
    int modelDraws = 48;
    int modelRounds = 2;
    int modelPerRound = 24;
    int modelClusters = 3;
    int stagnationLimit = 40; // CMA gens without a new best -> stop; 0 = off (budget studies)
    // 00033 P2 fit mode: --fit dry.wav wet.wav ref.wav -> correction curve ->
    // bell chain (offline proof of the capture-mode matcher; no chain needed).
    bool fitMode = false;
    std::string fitDry, fitWet, fitRef;
    double fitGainLimit = 18.0;   // plugin-surface clamp (dB); <=0 disables
    int seeds = 1;
    unsigned rngSeed = 20261215u;
    int rankSamples = 0;
    double cmaSigma0 = 0.25;
    std::string dumpFeatures;  // 00036 D1: --dump-features <out.json> (folder feature dump, diagnostic)
    int densityK = 5;
    int featureMode = 0;       // --features: 0 = v0 (24-band mean spectrum),
                               // 2 = v2 (onset-aligned pooled + envelope +
                               // mid/side), 3 = v3 (v2 + inter-channel
                               // coherence + M/S trajectory + flux/centroid)
    int exploreN = 0;
    std::string exploreChains;
    int exploreTop = 3;
};

struct Managed {
    int slotIdx = -1;
    std::string slotId, name;
    float theta0 = 0.5f;
};

// Read an audio file fully into a planar [ch][frames] buffer (WAV/AIFF/FLAC
// via the JUCE format manager; mono is duplicated like heddle-render's reader).
bool readWavPlanar(const std::string& path, int width, std::vector<float>* out,
                   double* outRate, int* outCh, int64_t* outFrames, std::string* err) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    auto reader = std::unique_ptr<juce::AudioFormatReader>(
        formats.createReaderFor(juce::File(path.c_str())));
    if (reader == nullptr) { *err = "cannot read audio file: " + path; return false; }
    const double rate = reader->sampleRate;
    const int numCh = (int)reader->numChannels;
    const int64_t total = reader->lengthInSamples;
    if (rate <= 0.0 || numCh < 1) { *err = "file has invalid rate/channels: " + path; return false; }
    // Keep ALL channels: the analysis downmixes later, and the caller's
    // row indexing uses the true channel counts (truncating here would
    // read out of bounds for >2ch sources once width > 2).
    const int useCh = numCh;
    (void)width;
    out->assign(static_cast<size_t>(useCh) * static_cast<size_t>(total), 0.0f);
    juce::AudioBuffer<float> buf(useCh, 1024);
    int64_t pos = 0;
    while (pos < total) {
        const int n = (int)std::min<int64_t>(1024, total - pos);
        buf.clear();
        if (!reader->read(&buf, 0, n, pos, true, true)) {
            *err = "read failed at sample " + std::to_string(pos) + " of " + path;
            return false;
        }
        for (int c = 0; c < useCh; ++c)
            std::memcpy(out->data() + static_cast<size_t>(c) * static_cast<size_t>(total) + pos,
                        buf.getReadPointer(c), sizeof(float) * (size_t)n);
        pos += n;
    }
    *outRate = rate; *outCh = numCh; *outFrames = total;
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0 || std::strcmp(argv[i], "-V") == 0) {
            std::printf("heddle-match %s\n", HEDDLE_VERSION_STRING);
            return 0;
        }
    }

    Args a;
    bool haveSource = false, haveRef = false, haveFolder = false, haveChain = false;
    for (int i = 1; i < argc; ++i) {
        auto next = [&](const char* flag) -> const char* {
            if (i + 1 >= argc) { std::fprintf(stderr, "heddle-match: %s needs a value\n", flag); std::exit(2); }
            return argv[++i];
        };
        if (!std::strcmp(argv[i], "--source"))      { a.source = next("--source"); haveSource = true; }
        else if (!std::strcmp(argv[i], "--ref"))    { a.ref = next("--ref"); haveRef = true; }
        else if (!std::strcmp(argv[i], "--folder")) { a.folder = next("--folder"); haveFolder = true; }
        else if (!std::strcmp(argv[i], "--chain"))  { a.chain = next("--chain"); haveChain = true; }
        else if (!std::strcmp(argv[i], "--params")) a.paramsSpec = next("--params");
        else if (!std::strcmp(argv[i], "--w-spectrum")) a.wSpectrum = std::atof(next("--w-spectrum"));
        else if (!std::strcmp(argv[i], "--w-dynamics")) a.wDynamics = std::atof(next("--w-dynamics"));
        else if (!std::strcmp(argv[i], "--w-density"))  a.wDensity = std::atof(next("--w-density"));
        else if (!std::strcmp(argv[i], "--max-evals"))  a.maxEvals = std::atoi(next("--max-evals"));
        else if (!std::strcmp(argv[i], "--avg-renders")) {
            a.avgRenders = std::atoi(next("--avg-renders"));
            if (a.avgRenders < 1) a.avgRenders = 1;
        }
        else if (!std::strcmp(argv[i], "--eval-gap-sec")) a.evalGapSec = std::atof(next("--eval-gap-sec"));
        else if (!std::strcmp(argv[i], "--start-step")) a.startStep = std::atof(next("--start-step"));
        else if (!std::strcmp(argv[i], "--min-step"))   a.minStep = std::atof(next("--min-step"));
        else if (!std::strcmp(argv[i], "--warmup-sec")) a.warmupSec = std::atof(next("--warmup-sec"));
        else if (!std::strcmp(argv[i], "--optimizer")) a.optimizer = next("--optimizer");
        else if (!std::strcmp(argv[i], "--seeds")) a.seeds = std::atoi(next("--seeds"));
        else if (!std::strcmp(argv[i], "--rng-seed"))
            a.rngSeed = (unsigned)std::strtoul(next("--rng-seed"), nullptr, 10);
        else if (!std::strcmp(argv[i], "--rank-samples")) a.rankSamples = std::atoi(next("--rank-samples"));
        else if (!std::strcmp(argv[i], "--cma-sigma")) a.cmaSigma0 = std::atof(next("--cma-sigma"));
        else if (!std::strcmp(argv[i], "--density-k")) a.densityK = std::atoi(next("--density-k"));
        else if (!std::strcmp(argv[i], "--features")) {
            const std::string fv = next("--features");
            if (fv == "v0") a.featureMode = 0;
            else if (fv == "v2") a.featureMode = 2;
            else if (fv == "v3") a.featureMode = 3;
            else { std::fprintf(stderr, "heddle-match: --features must be 'v0', 'v2' or 'v3'\n"); return 2; }
        }
        else if (!std::strcmp(argv[i], "--dump-features")) a.dumpFeatures = next("--dump-features");
        else if (!std::strcmp(argv[i], "--explore")) a.exploreN = std::atoi(next("--explore"));
        else if (!std::strcmp(argv[i], "--explore-chains")) a.exploreChains = next("--explore-chains");
        else if (!std::strcmp(argv[i], "--explore-top")) a.exploreTop = std::atoi(next("--explore-top"));
        else if (!std::strcmp(argv[i], "--joint-model")) a.jointModel = true;
        else if (!std::strcmp(argv[i], "--model-draws")) a.modelDraws = std::atoi(next("--model-draws"));
        else if (!std::strcmp(argv[i], "--model-rounds")) a.modelRounds = std::atoi(next("--model-rounds"));
        else if (!std::strcmp(argv[i], "--model-per-round")) a.modelPerRound = std::atoi(next("--model-per-round"));
        else if (!std::strcmp(argv[i], "--model-clusters")) a.modelClusters = std::atoi(next("--model-clusters"));
        else if (!std::strcmp(argv[i], "--stagnation-limit")) a.stagnationLimit = std::atoi(next("--stagnation-limit"));
        else if (!std::strcmp(argv[i], "--out"))    a.out = next("--out");
        else if (!std::strcmp(argv[i], "--json"))   a.json = next("--json");
        else if (!std::strcmp(argv[i], "--report")) a.report = next("--report");
        else if (!std::strcmp(argv[i], "--fit")) {
            a.fitMode = true;
            if (i + 3 < argc) {
                a.fitDry = argv[i + 1]; a.fitWet = argv[i + 2]; a.fitRef = argv[i + 3];
                i += 3;
            }
        }
        else if (!std::strcmp(argv[i], "--fit-gain-limit")) a.fitGainLimit = std::atof(next("--fit-gain-limit"));
        else { std::fprintf(stderr, "heddle-match: unknown option '%s'\n", argv[i]); usage(); return 2; }
    }
    // ---- 00033 P2 fit mode: dry/wet/ref -> correction curve -> bell chain ----
    if (a.fitMode) {
        if (a.fitDry.empty() || a.fitWet.empty() || a.fitRef.empty()) {
            std::fprintf(stderr, "heddle-match: --fit needs dry.wav wet.wav ref.wav\n");
            return 2;
        }
        std::vector<float> dryD, wetD, refD;
        double dryR = 0, wetR = 0, refR = 0;
        int dryC = 0, wetC = 0, refC = 0;
        int64_t dryN = 0, wetN = 0, refN = 0;
        std::string e;
        if (!readWavPlanar(a.fitDry, 2, &dryD, &dryR, &dryC, &dryN, &e)) return fail(e);
        if (!readWavPlanar(a.fitWet, 2, &wetD, &wetR, &wetC, &wetN, &e)) return fail(e);
        if (!readWavPlanar(a.fitRef, 2, &refD, &refR, &refC, &refN, &e)) return fail(e);
        if (std::fabs(dryR - wetR) > 1e-6 || std::fabs(dryR - refR) > 1e-6)
            return fail("--fit: all three WAVs must share the sample rate");
        auto mono = [](const std::vector<float>& d, int ch, int64_t n) {
            std::vector<float> m((size_t) n, 0.f);
            for (int c = 0; c < ch; ++c)
                for (int64_t f = 0; f < n; ++f)
                    m[(size_t) f] += d[(size_t) c * n + f];
            if (ch > 0) for (auto& v : m) v /= (float) ch;
            return m;
        };
        const std::vector<float> refM = mono(refD, refC, refN);
        const std::vector<float> wetM = mono(wetD, wetC, wetN);
        heddle::mo::SpectrumConfig scfg;
        scfg.sampleRate = (int) dryR;
        scfg.bands = 24;      // design: 24-32 log bands; v1 = 24, full range
        scfg.fMin = 20.0;
        scfg.fMax = 20000.0;
        const auto mc = heddle::mo::matchCorrectionCurve(refM, wetM, scfg);
        heddle::mo::BellFitConfig bcfg;   // defaults: 8 bands, 0.5 dB floor, 0.25 RMS stop
        const auto fit = heddle::mo::fitBellChain(mc.correctionDb, mc.freqsHz, bcfg);
        std::printf("heddle-match fit: levelOffsetDb=%.2f residualRmsDb=%.3f bands=%d\n",
                    mc.levelOffsetDb, fit.residualRmsDb, (int) fit.bands.size());
        for (const auto& b : fit.bands)
            std::printf("  bell %8.1f Hz %+6.2f dB q=%.2f\n", b.freqHz, b.gainDb, b.q);
        // Plugin-surface clamp: real plugins bound gain (P3 apply uses the
        // target's true VST3 min/max; offline v1 takes --fit-gain-limit,
        // default 18 dB). Report the post-clamp residual through the core
        // bell model so the quality number matches what the plugin can do.
        double limit = a.fitGainLimit;
        if (limit > 0.0) {
            std::vector<heddle::mo::EqBand> clamped;
            for (const auto& b : fit.bands) {
                heddle::mo::EqBand c = b;
                if (c.gainDb > limit) c.gainDb = limit;
                if (c.gainDb < -limit) c.gainDb = -limit;
                clamped.push_back(c);
            }
            const auto resp = heddle::mo::bellChainResponse(clamped, mc.freqsHz);
            double se = 0.0;
            for (size_t i = 0; i < resp.size() && i < mc.correctionDb.size(); ++i) {
                const double d = resp[i] - mc.correctionDb[i];
                se += d * d;
            }
            const double rms = resp.empty() ? 0.0
                : std::sqrt(se / (double) std::min(resp.size(), mc.correctionDb.size()));
            std::printf("fit: clamped to +/-%.1f dB -> residualRmsDb=%.3f (%d bands)\n",
                        limit, rms, (int) clamped.size());
            for (const auto& c : clamped)
                std::printf("  bell %8.1f Hz %+6.2f dB q=%.2f\n", c.freqHz, c.gainDb, c.q);
        }
        return 0;
    }
    // 00036 D1: dump mode (--dump-features) needs only --folder; source/chain
    // are optional there (the dump exits before any chain/render machinery).
    if (a.dumpFeatures.empty() && (!haveSource || !haveChain)) { usage(); return 2; }
    if (!haveRef && !haveFolder) {
        std::fprintf(stderr, "heddle-match: a target is required: --ref r.wav and/or --folder dir\n");
        return 2;
    }
    if (a.maxEvals < 1 || a.startStep <= 0.0 || a.minStep <= 0.0 || a.warmupSec < 0.0
        || a.wDensity < 0.0 || a.densityK < 1 || a.exploreN < 0 || a.exploreTop < 1) {
        return fail("numeric options out of range");
    }
    if (a.jointModel && (a.modelDraws < 1 || a.modelRounds < 0 || a.modelPerRound < 1
                         || a.modelClusters < 1))
        return fail("model options out of range");

    juce::initialiseJuce_GUI();

    // ---- read source (+ optional reference) ---------------------------------
    std::vector<float> srcData, refData;
    double srcRate = 0, refRate = 0;
    int srcCh = 0, refCh = 0;
    int64_t srcTotal = 0, refTotal = 0;
    std::string err;
    if (!a.dumpFeatures.empty() && !haveSource) {
        // 00036 D1: folder-only dump - the density/feature config needs a
        // sample rate (scfgDens.sampleRate); 44.1 kHz is every corpus so
        // far. Folder rates are still reported min-max by the scan.
        srcRate = 44100.0;
    } else {
        if (!readWavPlanar(a.source, 2, &srcData, &srcRate, &srcCh, &srcTotal, &err)) return fail(err);
        if (srcTotal <= 0) return fail("source is empty: " + a.source);
    }
    if (haveRef) {
        if (!readWavPlanar(a.ref, 2, &refData, &refRate, &refCh, &refTotal, &err)) return fail(err);
        if (refTotal <= 0) return fail("reference is empty: " + a.ref);
        if (std::fabs(srcRate - refRate) > 1e-6)
            return fail("--ref must be at the source's sample rate (" +
                        std::to_string(srcRate) + " vs " + std::to_string(refRate) + ")");
    }

    // ---- analysis helpers (shared by the folder scan and the evaluate loop) --
    auto mixdown = [](const std::vector<float>& planar, int ch, int64_t frames) {
        std::vector<float> mix((size_t)frames, 0.0f);
        const double inv = 1.0 / (double)ch;
        for (int64_t f = 0; f < frames; ++f) {
            double s = 0.0;
            for (int c = 0; c < ch; ++c) s += planar[static_cast<size_t>(c) * (size_t)frames + f];
            mix[(size_t)f] = float(s * inv);
        }
        return mix;
    };
    auto rmsOf = [](const std::vector<float>& v) {
        if (v.empty()) return 0.0;
        double s = 0.0;
        for (float x : v) s += double(x) * x;
        return std::sqrt(s / v.size());
    };

    // ---- F1-v2: standardized chain operating point (user, 2026-12-16) -------
    // "the overall normalisations should be applied before tuning the eq etc":
    // the source used to enter the plugins at its NATIVE level, so the
    // optimizer tuned Threshold/Makeup/Ratio around a level mismatch instead
    // of timbre, and theta did not transfer across sources. Pre-gain the
    // planar source ONCE (all channels, stereo balance preserved) so its
    // mixdown RMS == kSourcePreGainDbfs before any render. Measurement was
    // already level-invariant (per-file normalization); this standardizes
    // the INPUT operating point. matched.json + report record the applied
    // gain: the theta contract is "level source to -18 dBFS RMS, apply
    // theta". Anchored at RMS (not K-weighted) because the chain's level
    // detectors are RMS-type (Kotelnikov); K-weighting (mo_loudness) governs
    // the COMPARISON side.
    constexpr double kSourcePreGainDbfs = -18.0;
    double srcPreGainDb = 0.0, srcRmsDbBefore = -240.0;
    bool srcPreGainApplied = false;
    {
        const double rms0 = rmsOf(mixdown(srcData, srcCh, srcTotal));
        srcRmsDbBefore = (rms0 > 1e-9) ? 20.0 * std::log10(rms0) : -240.0;
        if (srcRmsDbBefore > -239.0
            && std::fabs(srcRmsDbBefore - kSourcePreGainDbfs) > 0.01) {
            srcPreGainDb = kSourcePreGainDbfs - srcRmsDbBefore;
            const float g = static_cast<float>(std::pow(10.0, srcPreGainDb / 20.0));
            for (float& v : srcData) v *= g;
            srcPreGainApplied = true;
            std::printf("heddle-match: source pre-gain %+.2f dB (%.1f -> %.1f dBFS RMS) "
                        "before the chain [F1-v2 operating point]\n",
                        srcPreGainDb, srcRmsDbBefore, kSourcePreGainDbfs);
        }
    }

    // ---- F1-v2 feature pipeline (--features v2; user 2026-12-16) -------------
    // "levels - ensure similar on all channels by default if not mono, for
    // stereo match mid+side": channel balance -> mid/side -> mid RMS-
    // normalized to -18 dBFS (side inherits the same gain) -> onset-align
    // both channels at ONE offset -> [pooled mid spectrum (2*bands) | mid
    // envelope summary attack/decay/crest (3*bands) | pooled side spectrum
    // (2*bands)] = 7*bands dims. Stereo width becomes matchable instead of
    // mixed away to mono; the envelope summary carries the dynamics and the
    // per-band attack times carry the transient phase-vs-frequency content.
    auto featuresRun = [&](const std::vector<float>& planar, int ch, int64_t frames,
                           double rate, const heddle::mo::SpectrumConfig& fc, bool v3) {
        const auto bal = heddle::mo::channelBalance(planar, ch, frames);
        std::vector<float> mid, side;
        heddle::mo::midSide(bal, ch, frames, &mid, &side);
        double s = 0.0;
        for (float v : mid) s += double(v) * v;
        const double rms = mid.empty() ? 0.0 : std::sqrt(s / double(mid.size()));
        const double g = (rms > 1e-12) ? std::pow(10.0, -18.0 / 20.0) / rms : 0.0;
        for (float& v : mid) v *= float(g);
        for (float& v : side) v *= float(g);
        const auto envMid0 = heddle::mo::bandEnvelopes(mid, fc);
        std::vector<float> midA, sideA;
        heddle::mo::alignedSlicePair(mid, side, envMid0, fc.fftSize, &midA, &sideA);
        const auto envMid = heddle::mo::bandEnvelopes(midA, fc);
        const auto envSide = heddle::mo::bandEnvelopes(sideA, fc);
        std::vector<double> f = heddle::mo::pooledSpectrum(envMid, 0, 0);
        const double frameMs = 500.0 * double(fc.fftSize) / rate;
        const auto env = heddle::mo::envelopeSummary(envMid, 0, 0, frameMs);
        f.insert(f.end(), env.begin(), env.end());
        const auto sp = heddle::mo::pooledSpectrum(envSide, 0, 0);
        f.insert(f.end(), sp.begin(), sp.end());
        if (v3) {
            // F1-v3 dims (tasks/00035 F1-v3 items 4-6; wiki
            // concepts/stereo-width-metering + timbre-descriptors):
            // per-band inter-channel envelope coherence (L vs R on the
            // balanced raw channels; mono -> all-zero, z-score-neutral),
            // M/S balance trajectory {mean, std}, flux + centroid stats (6).
            std::vector<double> coh;
            if (ch == 2 && frames > 0) {
                const std::vector<float> L(bal.begin(),
                                           bal.begin() + static_cast<long>(frames));
                const std::vector<float> R(bal.begin() + static_cast<long>(frames),
                                           bal.end());
                coh = heddle::mo::envelopeCoherence(heddle::mo::bandEnvelopes(L, fc),
                                                    heddle::mo::bandEnvelopes(R, fc));
            } else {
                coh.assign(static_cast<size_t>(fc.bands), 0.0);
            }
            f.insert(f.end(), coh.begin(), coh.end());
            const auto ms = heddle::mo::msBalanceTrajectory(midA, sideA, (int)rate);
            f.insert(f.end(), ms.begin(), ms.end());
            const auto dsc = heddle::mo::fluxAndCentroidStats(envMid, fc);
            f.insert(f.end(), dsc.begin(), dsc.end());
            // Loudness-meter dims (F1-v3 step 1, tasks/00035 item 1; wiki
            // concepts/loudness-metering): LRA + crest + true peak of the
            // CHANNEL-BALANCED signal - the dynamics character the v0
            // spectrum was blind to (the 100x best render squashed crest
            // 12.9 -> 3.6 while the user heard it as "way louder"). LRA is
            // family-constant for one-shot material -> z-score neutral by
            // construction; crest/dBTP carry the transient headroom shape.
            const auto lm = heddle::mo::measureLoudness(bal, ch, frames, (int)rate);
            f.push_back(lm.lra);
            f.push_back(lm.crest);
            f.push_back(lm.truePeakDbTP);
            // Modulation spectrum of the aligned mid envelope (F1-v3 step 4,
            // tasks/00035 item 7): 5 normalized modulation-band fractions
            // (<0.5/0.5-2/2-6/6-16/>16 Hz) - the "movement" character and
            // its within-sample smoothness.
            const auto mod = heddle::mo::modulationSpectrum(envMid, frameMs);
            f.insert(f.end(), mod.begin(), mod.end());
        }
        return f;
    };

    // ---- optional folder: sound-family density model --------------------------
    // (family R6 + 00035 folder-mode spec: "any folder of any sounds".
    // Two passes: collect mixes first so a COMMON fMax can be chosen across
    // folder + source (band edges must match for comparable features), then
    // extract per-file features with each file's OWN rate for the bin->Hz
    // mapping. v0 holds all mixes in RAM; corpora are small by design.)
    heddle::mo::DensityModel densityModel;
    heddle::mo::SpectrumConfig scfgDens; // meaningful only when haveFolder
    std::vector<std::string> folderUsed, folderSkipped;
    double folderRateMin = 0.0, folderRateMax = 0.0, folderSeconds = 0.0;
    // Family-spread calibration: pairwise feature distances make raw costs
    // self-interpreting (a final cost of 38.8 only means something against
    // how far apart the family members are from each other).
    std::vector<double> famPairDist;
    double famPairMin = 0.0, famPairMed = 0.0, famPairMean = 0.0, famPairMax = 0.0;
    if (haveFolder) {
        const juce::File dir(a.folder.c_str());
        if (!dir.exists() || !dir.isDirectory())
            return fail("--folder is not a directory: " + a.folder);
        std::vector<juce::File> files;
        for (const auto& f : dir.findChildFiles(juce::File::findFiles, false))
            files.push_back(f);
        // deterministic order (filesystem order is not stable across machines)
        std::sort(files.begin(), files.end(), [](const juce::File& x, const juce::File& y) {
            return x.getFileName().toStdString() < y.getFileName().toStdString();
        });
        struct FolderFile { std::string name; std::vector<float> mix; std::vector<float> planar; int ch; double rate; int64_t frames; };
        std::vector<FolderFile> collected;
        for (const auto& f : files) {
            const std::string name = f.getFileName().toStdString();
            const juce::String ext = f.getFileExtension().toLowerCase();
            // NOTE: JUCE's getFileExtension() returns the dot (".wav") - compared WITH it
            if (ext != ".wav" && ext != ".aif" && ext != ".aiff" && ext != ".flac") {
                folderSkipped.push_back(name + " (unsupported extension '" + ext.toStdString() + "')");
                continue;
            }
            std::vector<float> d; double r = 0; int ch = 0; int64_t tot = 0; std::string e2;
            if (!readWavPlanar(f.getFullPathName().toStdString(), 2, &d, &r, &ch, &tot, &e2)) {
                folderSkipped.push_back(name + " (" + e2 + ")");
                continue;
            }
            if (tot <= 0) { folderSkipped.push_back(name + " (empty)"); continue; }
            auto mix = mixdown(d, ch, tot);
            if (rmsOf(mix) < 1e-4) { folderSkipped.push_back(name + " (silent < -80 dBFS)"); continue; }
            collected.push_back({name, std::move(mix), std::move(d), ch, r, tot});
        }
        for (const auto& s : folderSkipped)
            std::printf("heddle-match: folder skip: %s\n", s.c_str());
        if (collected.empty())
            return fail("--folder yielded no usable audio files (skipped " +
                        std::to_string(folderSkipped.size()) + "): " + a.folder);
        // common fMax across folder + source: band edges must be identical
        double minRate = srcRate;
        for (const auto& ff : collected) minRate = std::min(minRate, ff.rate);
        const double densFMax = std::min(20000.0, minRate * 0.49);
        if (densFMax <= 20.0)
            return fail("folder sample rates too low for the analysis bands (min " +
                        std::to_string(minRate) + " Hz)");
        scfgDens.sampleRate = (int)srcRate; // render-side features
        scfgDens.fMax = densFMax;
        std::vector<std::vector<double>> feats;
        feats.reserve(collected.size());
        for (const auto& ff : collected) {
            heddle::mo::SpectrumConfig fc;
            fc.sampleRate = (int)ff.rate; // own rate for the bin->Hz mapping
            fc.fMax = densFMax;           // common band edges
            if (fc.fMax <= fc.fMin) { folderSkipped.push_back(ff.name + " (rate too low for bands)"); continue; }
            if (a.featureMode >= 2) {
                feats.push_back(featuresRun(ff.planar, ff.ch, ff.frames, ff.rate, fc,
                                            a.featureMode == 3));
            } else {
                const auto norm = heddle::mo::normalizeRms(ff.mix, -18.0);
                feats.push_back(heddle::mo::bandSpectrum(norm, fc));
            }
            folderUsed.push_back(ff.name);
            folderRateMin = folderRateMin == 0.0 ? ff.rate : std::min(folderRateMin, ff.rate);
            folderRateMax = std::max(folderRateMax, ff.rate);
            folderSeconds += double(ff.frames) / ff.rate;
        }
        if (feats.empty())
            return fail("--folder yielded no usable audio files after band setup (skipped " +
                        std::to_string(folderSkipped.size()) + "): " + a.folder);
        densityModel = a.featureMode >= 2
                ? heddle::mo::buildDensityModelZ(feats, a.densityK)
                : heddle::mo::buildDensityModel(feats, a.densityK);
        if (feats.size() >= 2) {
            // v2/v3: family-spread calibration in the SAME z-space the cost lives in
            const auto& cal = a.featureMode >= 2 ? densityModel.points : feats;
            for (size_t i = 0; i < cal.size(); ++i)
                for (size_t j = i + 1; j < cal.size(); ++j) {
                    double s = 0.0;
                    for (size_t b = 0; b < cal[i].size(); ++b) {
                        const double d = cal[i][b] - cal[j][b];
                        s += d * d;
                    }
                    famPairDist.push_back(std::sqrt(s));
                }
            std::sort(famPairDist.begin(), famPairDist.end());
            double sum = 0.0;
            for (double d : famPairDist) sum += d;
            famPairMin = famPairDist.front();
            famPairMax = famPairDist.back();
            famPairMed = famPairDist[famPairDist.size() / 2];
            famPairMean = sum / double(famPairDist.size());
        }
        std::printf("heddle-match: folder '%s': %d file(s) used, %d skipped, rates %.0f-%.0f Hz, "
                    "%.1f s total, k=%d (effective %d)\n",
                    a.folder.c_str(), (int)folderUsed.size(), (int)folderSkipped.size(),
                    folderRateMin, folderRateMax, folderSeconds, densityModel.k,
                    std::min(densityModel.k, (int)folderUsed.size()));

        // 00036 D1: --dump-features - write the folder's feature matrix as
        // JSON for scripts/manifold_viewer.py (diagnostic-only; no chain or
        // renders needed). Points are PARALLEL to folderUsed (the skip
        // continue happens before both pushes).
        if (!a.dumpFeatures.empty()) {
            std::ofstream df(a.dumpFeatures);
            if (!df) {
                std::fprintf(stderr, "heddle-match: cannot write '%s'\n", a.dumpFeatures.c_str());
                return 2;
            }
            df << "{\n  \"featureMode\": " << a.featureMode
               << ",\n  \"k\": " << densityModel.k
               << ",\n  \"sourceFolder\": \"" << a.folder << "\",\n  \"points\": [\n";
            for (size_t i = 0; i < folderUsed.size(); ++i) {
                std::string nm;
                for (char ch : folderUsed[i]) {           // JSON-escape backslashes/quotes
                    if (ch == '\\' || ch == '"') nm += '\\';
                    nm += ch;
                }
                df << "    {\"name\": \"" << nm << "\", \"features\": [";
                for (size_t j = 0; j < feats[i].size(); ++j) {
                    if (j) df << ", ";
                    df << feats[i][j];
                }
                df << "]}" << (i + 1 < folderUsed.size() ? "," : "") << "\n";
            }
            df << "  ]\n}\n";
            df.close();
            std::printf("heddle-match: dumped %d feature vectors -> %s\n",
                        (int)folderUsed.size(), a.dumpFeatures.c_str());
            return 0;
        }
    }

    // ---- chain setup (re-loadable: --explore swaps chain files) ---------------
    // Chain::load REPLACES state, so explore variants re-load different configs
    // through the same Chain/backend objects. Old plugin instances stay in the
    // backend (harmless for a batch CLI); v0 does not unload them explicitly.
    heddle::ChainConfig cfg;
    heddle::JuceBackend backend;
    heddle::Chain chain(backend);
    std::vector<int> activeSlots;   // indices into cfg.slots
    int blockSize = 512;
    int width = 2;
    std::vector<Managed> managed;
    std::vector<float> srcBuf;      // staged source [width][srcTotal]
    std::vector<int> curveSlots;
    bool hasCurves = false;
    juce::AudioBuffer<float> inBuf, bufA, bufB;
    std::vector<float> renderOut;   // planar [width][srcTotal]

    // Managed parameter set (two paths: config scan, or --params spec).
    auto buildManaged = [&](std::string* errOut) -> bool {
        managed.clear();
        if (a.paramsSpec.empty()) {
            for (int si : activeSlots) {
                const auto& slot = cfg.slots[si];
                if (!slot.params.empty()) {
                    for (const auto& kv : slot.params) {
                        if (kv.second.isCurve()) continue; // static-only in v0
                        Managed m;
                        m.slotIdx = si; m.slotId = slot.id; m.name = kv.first;
                        m.theta0 = heddle::Param::clamp01(kv.second.atStart());
                        managed.push_back(m);
                    }
                } else if (const heddle::ParamSet* ps = chain.slot(si)) {
                    // Real plugins: nothing declared in the config - manage the
                    // plugin's model surface (continuous + automatable only;
                    // Bool/Enum/Chord and read-only params are skipped).
                    for (const auto& pm : ps->params) {
                        if (pm.kind != heddle::ParamKind::Float || !pm.automatable) continue;
                        Managed m;
                        m.slotIdx = si; m.slotId = slot.id; m.name = pm.title;
                        m.theta0 = heddle::Param::clamp01(pm.value);
                        managed.push_back(m);
                    }
                }
            }
            if (managed.empty()) {
                *errOut = "no static params to manage (config declares no static params "
                          "in enabled slots and the plugins expose no automatable "
                          "continuous params; --params cannot add absent params)";
                return false;
            }
        } else {
            // comma-separated "slot:Name" entries; Name = everything after the
            // first colon (names with commas are not supported in v0).
            size_t start = 0;
            while (start <= a.paramsSpec.size()) {
                size_t comma = a.paramsSpec.find(',', start);
                const std::string entry = a.paramsSpec.substr(
                    start, comma == std::string::npos ? std::string::npos : comma - start);
                if (!entry.empty()) {
                    const size_t colon = entry.find(':');
                    if (colon == std::string::npos) {
                        *errOut = "--params entry needs 'slot:Name' form: '" + entry + "'";
                        return false;
                    }
                    const std::string slotId = entry.substr(0, colon);
                    const std::string name = entry.substr(colon + 1);
                    int si = -1;
                    for (size_t k = 0; k < activeSlots.size(); ++k)
                        if (cfg.slots[activeSlots[k]].id == slotId) { si = activeSlots[k]; break; }
                    if (si < 0) {
                        *errOut = "--params: unknown or disabled slot '" + slotId + "'";
                        return false;
                    }
                    const heddle::ParamSpec* spec = cfg.slots[si].paramSpec(name);
                    if (spec != nullptr) {
                        if (spec->isCurve()) {
                            *errOut = "--params: '" + slotId + ":" + name +
                                      "' is a curve; v0 matches static params only";
                            return false;
                        }
                        Managed m;
                        m.slotIdx = si; m.slotId = slotId; m.name = name;
                        m.theta0 = heddle::Param::clamp01(spec->atStart());
                        managed.push_back(m);
                    } else if (const heddle::ParamSet* ps = chain.slot(si)) {
                        // Not declared in the config: resolve against the
                        // plugin's model surface (real plugins; names = titles).
                        const heddle::Param* pp = nullptr;
                        for (const auto& pm : ps->params)
                            if (pm.title == name) { pp = &pm; break; }
                        if (pp == nullptr) {
                            std::string avail;
                            for (const auto& kv : cfg.slots[si].params) {
                                if (!avail.empty()) avail += ", ";
                                avail += kv.first;
                            }
                            for (const auto& pm : ps->params) {
                                if (!avail.empty()) avail += ", ";
                                avail += pm.title;
                            }
                            *errOut = "--params: slot '" + slotId + "' has no param '" + name +
                                      "' (available: " + (avail.empty() ? std::string("<none>") : avail) + ")";
                            return false;
                        }
                        Managed m;
                        m.slotIdx = si; m.slotId = slotId; m.name = name;
                        m.theta0 = heddle::Param::clamp01(pp->value);
                        managed.push_back(m);
                    } else {
                        *errOut = "--params: slot '" + slotId + "' has no param '" + name + "'";
                        return false;
                    }
                }
                if (comma == std::string::npos) break;
                start = comma + 1;
            }
            if (managed.empty()) { *errOut = "--params parsed to an empty set"; return false; }
        }
        return true;
    };

    auto resizeBuffers = [&]() {
        inBuf.setSize(width, blockSize, false);
        bufA.setSize(width, blockSize, false);
        bufB.setSize(width, blockSize, false);
        renderOut.assign(static_cast<size_t>(width) * static_cast<size_t>(srcTotal), 0.0f);
    };

    auto setupChain = [&](const std::string& path) -> std::string {
        heddle::ChainConfig c2;
        std::string e;
        if (!heddle::config::parseFile(path, c2, &e)) return "bad config: " + e;
        if (c2.slots.empty()) return "config has no chain slots: " + path;
        if (!chain.load(c2, &e)) return "chain load failed: " + e;
        cfg = c2;
        activeSlots.clear();
        for (int i = 0; i < (int)cfg.slots.size(); ++i)
            if (cfg.slots[i].enabled) activeSlots.push_back(i);
        if (activeSlots.empty()) return "config has no enabled slots";
        blockSize = cfg.blockSize > 0 ? cfg.blockSize : 512;
        width = std::max(std::max(srcCh, refCh), std::max(2, backend.busWidth()));
        backend.setProcessSpec(srcRate, blockSize);
        if (!buildManaged(&e)) return e;
        // source staged into a width-wide planar buffer (rows >= srcCh stay
        // zero; mono sources are duplicated to ch 1 like heddle-render's reader)
        srcBuf.assign(static_cast<size_t>(width) * static_cast<size_t>(srcTotal), 0.0f);
        for (int c = 0; c < std::min(srcCh, width); ++c)
            std::memcpy(srcBuf.data() + static_cast<size_t>(c) * static_cast<size_t>(srcTotal),
                        srcData.data() + static_cast<size_t>(c) * static_cast<size_t>(srcTotal),
                        sizeof(float) * static_cast<size_t>(srcTotal));
        if (srcCh == 1 && width >= 2)
            std::memcpy(srcBuf.data() + static_cast<size_t>(srcTotal), srcBuf.data(),
                        sizeof(float) * static_cast<size_t>(srcTotal));
        // curve slots (unmanaged; the timeline path mirrors heddle-render)
        curveSlots.clear();
        for (int si : activeSlots)
            for (const auto& kv : cfg.slots[si].params)
                if (kv.second.isCurve()) { curveSlots.push_back(si); break; }
        hasCurves = !curveSlots.empty();
        resizeBuffers();
        return {};
    };

    if (const std::string e = setupChain(a.chain); !e.empty()) return fail(e);

    heddle::mo::SpectrumConfig scfg;
    scfg.sampleRate = (int)srcRate;
    scfg.fMax = std::min(20000.0, srcRate * 0.49);
    if (scfg.fMax <= scfg.fMin) return fail("sample rate too low for the analysis bands");

    // (mixdown/rmsOf are defined near the top - shared with the folder scan)
    std::vector<float> refMix;
    if (haveRef) refMix = mixdown(refData, refCh, refTotal);
    const double refRms = haveRef ? rmsOf(refMix) : 0.0;

    struct EvalOut {
        double cost = 0.0, cSpectral = 0.0, cDynamics = 0.0, cDensity = 0.0;
        std::vector<double> specRender, specRef;
        int evals = 0;
    };

    auto evaluateOnce = [&](const std::vector<double>& theta) -> EvalOut {
        EvalOut out;
        // push theta (static slots once; curve slots per block below)
        for (int si : activeSlots) {
            auto pairs = heddle::evalParams(cfg.slots[si].params, 0);
            for (size_t mi = 0; mi < managed.size(); ++mi) {
                if (managed[mi].slotIdx != si) continue;
                const float v = heddle::Param::clamp01((float)theta[mi]);
                bool found = false;
                for (auto& kv : pairs)
                    if (kv.first == managed[mi].name) { kv.second = v; found = true; break; }
                if (!found) pairs.emplace_back(managed[mi].name, v); // plugin-model managed param
            }
            backend.setParams(cfg.slots[si].id, pairs);
        }
        // 00041: render-side note feed - trigger per evaluation (latch or
        // one-shot trig); released after the measured render so the next
        // eval starts from a clean plugin state.
        bool latchedNote = false;
        for (int si : activeSlots) {
            const auto& sc = cfg.slots[si];
            if (sc.noteKey < 0) continue;
            if (sc.noteDurMs > 0) {
                backend.noteTrig(sc.id, sc.noteKey, sc.noteVel, sc.noteDurMs);
            } else {
                backend.noteOn(sc.id, sc.noteKey, sc.noteVel);
                latchedNote = true;
            }
        }
        // warmup: silence, so plugin state at the window start depends only on theta
        const int64_t warmFrames = (int64_t)(a.warmupSec * srcRate);
        if (warmFrames > 0) {
            for (int64_t pos = 0; pos < warmFrames; pos += blockSize) {
                const int n = (int)std::min<int64_t>(blockSize, warmFrames - pos);
                inBuf.clear();
                juce::AudioBuffer<float>* cur = &inBuf;
                for (int si : activeSlots) {
                    juce::AudioBuffer<float>* next = (cur == &bufA) ? &bufB : &bufA;
                    next->clear();
                    if (backend.process(cfg.slots[si].id, cur->getWritePointer(0, 0),
                                        next->getWritePointer(0, 0), width, blockSize) != blockSize) {
                        out.cost = kBadCost;
                        return out;
                    }
                    cur = next;
                }
                (void)n;
            }
        }
        // measured render
        int64_t pos = 0;
        while (pos < srcTotal) {
            const int n = (int)std::min<int64_t>(blockSize, srcTotal - pos);
            inBuf.clear();
            for (int c = 0; c < width; ++c)
                std::memcpy(inBuf.getWritePointer(c, 0),
                            srcBuf.data() + static_cast<size_t>(c) * (size_t)srcTotal + pos,
                            sizeof(float) * (size_t)n);
            if (hasCurves) {
                const int64_t frame = pos;
                for (int si : curveSlots) {
                    auto pairs = heddle::evalParams(cfg.slots[si].params, frame);
                    for (size_t mi = 0; mi < managed.size(); ++mi) {
                        if (managed[mi].slotIdx != si) continue;
                        const float v = heddle::Param::clamp01((float)theta[mi]);
                        bool found = false;
                        for (auto& kv : pairs)
                            if (kv.first == managed[mi].name) { kv.second = v; found = true; break; }
                        if (!found) pairs.emplace_back(managed[mi].name, v); // plugin-model managed param
                    }
                    backend.setParams(cfg.slots[si].id, pairs);
                }
            }
            juce::AudioBuffer<float>* cur = &inBuf;
            for (int si : activeSlots) {
                juce::AudioBuffer<float>* next = (cur == &bufA) ? &bufB : &bufA;
                next->clear();
                if (backend.process(cfg.slots[si].id, cur->getWritePointer(0, 0),
                                    next->getWritePointer(0, 0), width, blockSize) != blockSize) {
                    out.cost = kBadCost;
                    return out;
                }
                cur = next;
            }
            for (int c = 0; c < width; ++c)
                std::memcpy(renderOut.data() + static_cast<size_t>(c) * (size_t)srcTotal + pos,
                            cur->getReadPointer(c, 0), sizeof(float) * (size_t)n);
            pos += n;
        }
        if (latchedNote)
            for (int si : activeSlots)
                if (cfg.slots[si].noteKey >= 0 && cfg.slots[si].noteDurMs <= 0)
                    backend.noteOff(cfg.slots[si].id, -1);
        // 00043: inter-eval gap - process silence with the note RELEASED so
        // the previous eval's release tail fully decays before the next
        // trigger. Evidence: post-loop theta0 re-eval scored 132.24 vs 24.69
        // fresh (deterministic, keysync-pinned); warmup 0.5->4.0 moved it to
        // 86.03 = state dependence via tails, but warmup also shifts the
        // envelope-in-window, so the gap (not warmup) is the clean fix.
        // Default 0 = legacy behavior byte-identical.
        if (a.evalGapSec > 0.0) {
            const int64_t gapFrames = (int64_t)(a.evalGapSec * srcRate);
            inBuf.clear();
            juce::AudioBuffer<float>* gcur = &inBuf;
            for (int64_t gpos = 0; gpos < gapFrames; gpos += blockSize) {
                for (int si : activeSlots) {
                    juce::AudioBuffer<float>* gnext = (gcur == &bufA) ? &bufB : &bufA;
                    gnext->clear();
                    backend.process(cfg.slots[si].id, gcur->getWritePointer(0, 0),
                                    gnext->getWritePointer(0, 0), width, blockSize);
                    gcur = gnext;
                }
            }
        }
        // measure
        std::vector<float> rMix = mixdown(renderOut, width, srcTotal);
        // density term FIRST, on the UNSCALED render (level-invariant by
        // construction: both sides are -18 dBFS-normalized 24-band spectra)
        if (haveFolder) {
            if (a.featureMode >= 2) {
                const auto f = featuresRun(renderOut, width, srcTotal, srcRate, scfgDens,
                                           a.featureMode == 3);
                out.cDensity = heddle::mo::densityDistance(densityModel, f);
            } else {
                const auto densNorm = heddle::mo::normalizeRms(rMix, -18.0);
                const auto specDens = heddle::mo::bandSpectrum(densNorm, scfgDens);
                out.cDensity = heddle::mo::knnMeanDistance(densityModel, specDens);
            }
        }
        if (haveRef) {
            // level-normalize the render to the reference's RMS (timbre-only cost)
            const double rmsR = rmsOf(rMix);
            if (rmsR > 1e-9 && refRms > 1e-9) {
                const double scale = refRms / rmsR;
                for (auto& x : rMix) x = float(double(x) * scale);
            }
            const auto specR = heddle::mo::bandSpectrum(rMix, scfg);
            const auto specF = heddle::mo::bandSpectrum(refMix, scfg);
            const auto envR = heddle::mo::bandEnvelopes(rMix, scfg);
            const auto envF = heddle::mo::bandEnvelopes(refMix, scfg);
            out.cSpectral = heddle::mo::spectralDistance(specR, specF);
            out.cDynamics = heddle::mo::envelopeDistance(envR, envF);
            out.specRender = specR;
            out.specRef = specF;
        } else {
            out.specRender = heddle::mo::bandSpectrum(rMix, scfg); // display-only
        }
        out.cost = a.wSpectrum * out.cSpectral + a.wDynamics * out.cDynamics
                 + a.wDensity * out.cDensity;
        return out;
    };

    // 00042: averaged-cost evaluation (--avg-renders R, default 1 = the
    // legacy single-render path itself, behavior untouched). For stochastic
    // plugins (Surge's per-note randomness) a single draw's cost is noise:
    // each iteration re-triggers the note inside evaluateOnce (fresh onset =
    // independent random state) and the cost COMPONENTS average over R
    // iterations, so the optimizer sees E[cost] instead of one noisy draw.
    // specRender/specRef keep iteration 0's (display only).
    auto evaluate = [&](const std::vector<double>& theta) -> EvalOut {
        if (a.avgRenders <= 1) return evaluateOnce(theta);
        EvalOut acc = evaluateOnce(theta);
        if (acc.cost == kBadCost) return acc;
        double d = acc.cDensity, s = acc.cSpectral, y = acc.cDynamics;
        for (int r = 1; r < a.avgRenders; ++r) {
            EvalOut o = evaluateOnce(theta);
            if (o.cost == kBadCost) { acc.cost = kBadCost; return acc; }
            d += o.cDensity; s += o.cSpectral; y += o.cDynamics;
        }
        acc.cDensity = d / a.avgRenders;
        acc.cSpectral = s / a.avgRenders;
        acc.cDynamics = y / a.avgRenders;
        acc.cost = a.wSpectrum * acc.cSpectral + a.wDynamics * acc.cDynamics
                 + a.wDensity * acc.cDensity;
        return acc;
    };

    // ---- artifact writers (shared: matched.* + explore top-K) ------------------
    auto writeRenderWav = [&](const std::string& path) -> std::string {
        auto fileOut = juce::File(path.c_str()).createOutputStream();
        if (fileOut == nullptr) return "cannot open output for writing: " + path;
        juce::WavAudioFormat wav;
        auto writer = std::unique_ptr<juce::AudioFormatWriter>(
            wav.createWriterFor(fileOut.get(), srcRate, (unsigned int)width, 32, {}, 0));
        if (writer == nullptr) return "cannot create output WAV: " + path;
        fileOut.release();
        juce::AudioBuffer<float> outBuf(width, (int)srcTotal);
        for (int c = 0; c < width; ++c)
            std::memcpy(outBuf.getWritePointer(c, 0),
                        renderOut.data() + static_cast<size_t>(c) * (size_t)srcTotal,
                        sizeof(float) * (size_t)srcTotal);
        // renderOut must hold the render of the theta being written: the
        // caller evaluates immediately before calling.
        if (!writer->writeFromAudioSampleBuffer(outBuf, 0, (int)srcTotal))
            return "failed writing WAV: " + path;
        writer->flush();
        return {};
    };
    auto writeThetaJson = [&](const std::string& path, const std::vector<double>& theta) -> std::string {
        heddle::ChainConfig outCfg = cfg;
        for (size_t i = 0; i < managed.size(); ++i) {
            const float v = heddle::Param::clamp01((float)theta[i]);
            bool found = false;
            for (auto& kv : outCfg.slots[managed[i].slotIdx].params)
                if (kv.first == managed[i].name) {
                    kv.second.value = v;
                    kv.second.curve = heddle::Curve{}; // static (managed are static by contract)
                    found = true;
                    break;
                }
            if (!found)
                // Plugin-model managed param: declare it in the output config so
                // the JSON stays rack-loadable.
                outCfg.slots[managed[i].slotIdx].params.emplace_back(managed[i].name, heddle::ParamSpec(v));
        }
        std::ofstream f(path, std::ios::trunc);
        if (!f) return "cannot write " + path;
        const std::string dumped = heddle::config::dump(outCfg);
        f << dumped;
        f.close();
        // F1-v2: record the pre-gain contract next to the theta so the
        // artifact is self-describing. Best-effort: a parse failure leaves
        // the plain chain JSON (still rack-loadable).
        if (srcPreGainApplied) {
            try {
                nlohmann::json j = nlohmann::json::parse(dumped);
                j["sourcePreGainDb"] = srcPreGainDb;
                j["sourceRmsDbfsBefore"] = srcRmsDbBefore;
                std::ofstream out(path, std::ios::trunc);
                out << j.dump(2);
            } catch (const std::exception&) {}
        }
        return {};
    };

    // ---- initial evaluation + search -----------------------------------------
    std::vector<double> theta0(managed.size());
    for (size_t i = 0; i < managed.size(); ++i) theta0[i] = managed[i].theta0;

    int evalCount = 0;
    auto costFn = [&](const std::vector<double>& theta) {
        ++evalCount;
        return evaluate(theta).cost;
    };
    EvalOut initial = evaluate(theta0);

    if (a.jointModel)
        std::printf("heddle-match: %d managed param(s), JOINT-MODEL (design + SIRS refinement), "
                    "initial cost %.4f",
                    (int)managed.size(), initial.cost);
    else if (a.exploreN > 0)
        std::printf("heddle-match: %d managed param(s), explore=%d draws/chain, initial cost %.4f",
                    (int)managed.size(), a.exploreN, initial.cost);
    else
        std::printf("heddle-match: %d managed param(s), optimizer=%s seeds=%d, initial cost %.4f",
                    (int)managed.size(), a.optimizer.c_str(), a.seeds, initial.cost);
    if (haveRef) std::printf(" (spectral %.4f, dynamics %.4f)", initial.cSpectral, initial.cDynamics);
    if (haveFolder) std::printf(" (density %.4f)", initial.cDensity);
    std::printf("\n");

    // 00044: optimizer policy - source (instrument) slots carry the
    // determinism traps (release tails, per-note randomness); warn when
    // neither apparatus is enabled (evidence: tasks/00043).
    {
        bool anySource = false;
        for (const auto& sc : cfg.slots)
            if (sc.isSourceSlot()) { anySource = true; break; }
        if (anySource && a.evalGapSec <= 0.0 && a.avgRenders <= 1)
            std::fprintf(stderr,
                "heddle-match: WARNING: chain has source (instrument) "
                "slot(s) but neither --eval-gap-sec nor --avg-renders is "
                "set - release tails / stochastic voices can poison the "
                "cost (see tasks/00043).\n");
    }

    if (a.optimizer != "compass" && a.optimizer != "cma")
        return fail("--optimizer must be 'compass' or 'cma'");
    if (a.seeds < 1)
        return fail("--seeds must be >= 1");

    heddle::mo::OptimizerConfig ocfg;
    ocfg.maxEvals = std::max(100, a.maxEvals / std::max(1, a.seeds));
    ocfg.startStep = a.startStep;
    ocfg.minStep = a.minStep;
    ocfg.bounds.assign(managed.size(), {0.0, 1.0});

    // ---- exploration (batch variants) or multi-seed search --------------------
    struct RunResult { std::vector<double> theta; double cost; bool converged;
                       std::vector<std::pair<int, double>> history; };
    std::vector<RunResult> runs;
    struct Variant { std::string chainFile; std::vector<double> theta; EvalOut ev; };
    std::vector<Variant> variants;
    std::vector<size_t> exploreOrder;
    std::vector<std::string> exploreArtifacts, exploreChainList;
    int exploreChainsUsed = 0;
    size_t bestIdx = 0;
    std::vector<double> bestTheta;
    // joint-model mode state (filled by the model branch below)
    heddle::mo::JointLikelihoodModel jointModel;
    std::vector<std::vector<double>> modelTheta;
    std::vector<double> modelCosts;
    std::string modelJsonPath;
    std::string bestChainFile = a.chain;
    const int kDims = (int)managed.size();
    if (a.exploreN > 0) {
        // variant chain list: primary --chain first, then every *.json in
        // --explore-chains (sorted for determinism). Each chain gets
        // --explore N LHS draws; costs are comparable across chains (same
        // source, same target, same features).
        exploreChainList.push_back(a.chain);
        if (!a.exploreChains.empty()) {
            const juce::File edir(a.exploreChains.c_str());
            if (!edir.exists() || !edir.isDirectory())
                return fail("--explore-chains is not a directory: " + a.exploreChains);
            std::vector<juce::File> cf;
            for (const auto& f : edir.findChildFiles(juce::File::findFiles, false))
                if (f.getFileExtension().toLowerCase() == ".json") cf.push_back(f);
            std::sort(cf.begin(), cf.end(), [](const juce::File& x, const juce::File& y) {
                return x.getFileName().toStdString() < y.getFileName().toStdString(); });
            if (cf.empty())
                return fail("--explore-chains has no .json files: " + a.exploreChains);
            for (const auto& f : cf)
                exploreChainList.push_back(f.getFullPathName().toStdString());
        }
        std::string curChainFile = a.chain; // already loaded by setupChain above
        unsigned drawSeed = a.rngSeed + 4242u;
        for (const auto& cf : exploreChainList) {
            if (cf != curChainFile) {
                if (const std::string e = setupChain(cf); !e.empty())
                    return fail("explore chain '" + cf + "': " + e);
            curChainFile = cf;
            }
            const int kd = (int)managed.size();
            const auto pts = heddle::mo::latinHypercube(a.exploreN, kd, drawSeed);
            drawSeed += 1000u;
            for (int i = 0; i < a.exploreN; ++i) {
                ++evalCount;
                Variant v;
                v.chainFile = cf;
                v.theta = pts[i];
                v.ev = evaluate(v.theta);
                variants.push_back(v);
            }
            ++exploreChainsUsed;
        }
        if (variants.empty()) return fail("explore produced no variants");
        // rank ascending by cost (stable: ties keep draw order)
        exploreOrder.resize(variants.size());
        for (size_t i = 0; i < variants.size(); ++i) exploreOrder[i] = i;
        std::stable_sort(exploreOrder.begin(), exploreOrder.end(),
                         [&](size_t x, size_t y) { return variants[x].ev.cost < variants[y].ev.cost; });
        bestIdx = exploreOrder[0];
        bestTheta = variants[bestIdx].theta;
        bestChainFile = variants[bestIdx].chainFile;
        const int kTop = std::min(a.exploreTop, (int)variants.size());
        std::printf("heddle-match: explore: %d variant(s) over %d chain(s); saving top %d\n",
                    (int)variants.size(), exploreChainsUsed, kTop);
        // save top-K artifacts: re-render each (renderOut must hold it), write
        // WAV + rack-loadable JSON next to --out
        const juce::File outF(a.out.c_str());
        const std::string stem = outF.getFileNameWithoutExtension().toStdString();
        const std::string dirp = outF.getParentDirectory().getFullPathName().toStdString();
        std::string curArtChain = curChainFile;
        for (int r = 0; r < kTop; ++r) {
            const Variant& v = variants[exploreOrder[(size_t)r]];
            if (v.chainFile != curArtChain) {
                if (const std::string e = setupChain(v.chainFile); !e.empty())
                    return fail("explore artifact chain '" + v.chainFile + "': " + e);
                curArtChain = v.chainFile;
            }
            ++evalCount;
            const EvalOut artEv = evaluate(v.theta);
            if (artEv.cost >= kBadCost * 0.5)
                return fail("explore artifact rank " + std::to_string(r) + ": render failed");
            const std::string base =
                juce::File(v.chainFile.c_str()).getFileNameWithoutExtension().toStdString();
            const std::string stemDir = dirp.empty() ? std::string() : dirp + "/";
            const std::string wavPath =
                stemDir + stem + "_rank" + std::to_string(r) + "_" + base + ".wav";
            const std::string jsonPath =
                stemDir + stem + "_rank" + std::to_string(r) + "_" + base + ".json";
            if (const std::string e = writeRenderWav(wavPath); !e.empty()) return fail(e);
            if (const std::string e = writeThetaJson(jsonPath, v.theta); !e.empty()) return fail(e);
            exploreArtifacts.push_back(juce::File(wavPath.c_str()).getFileName().toStdString());
            std::printf("  rank %d: %s cost %.4f theta [", r, base.c_str(), artEv.cost);
            for (size_t i = 0; i < v.theta.size(); ++i)
                std::printf("%s%.4f", i ? ", " : "", v.theta[i]);
            std::printf("]\n");
        }
        // leave the state on the BEST variant's chain for the shared tail
        if (bestChainFile != curArtChain) {
            if (const std::string e = setupChain(bestChainFile); !e.empty())
                return fail("explore best-variant chain '" + bestChainFile + "': " + e);
        }
    } else if (a.jointModel) {
        // ---- joint-likelihood model mode (user directive 2026-12-15) --------
        // Design: centre + face-edge anchors + LHS draws; refinement: SIRS
        // (likelihood-weighted systematic resampling + Gaussian KDE smoothing)
        // -> non-uniform spacing where the likelihood mass (information) is.
        heddle::mo::ModelConfig mcfg;
        mcfg.lhsDraws = a.modelDraws;
        mcfg.refineRounds = a.modelRounds;
        mcfg.refinePerRound = a.modelPerRound;
        mcfg.nClusters = a.modelClusters;
        mcfg.rngSeed = (std::uint64_t)a.rngSeed;
        const auto design = heddle::mo::buildDesign(kDims, mcfg);
        for (const auto& p : design) {
            ++evalCount;
            modelTheta.push_back(p);
            modelCosts.push_back(evaluate(p).cost);
        }
        for (int r = 0; r < mcfg.refineRounds; ++r) {
            const auto fresh = heddle::mo::refineSamples(
                modelTheta, modelCosts, mcfg.refinePerRound, mcfg,
                (std::uint64_t)(a.rngSeed + 7777u * (unsigned)(r + 1)));
            for (const auto& p : fresh) {
                ++evalCount;
                modelTheta.push_back(p);
                modelCosts.push_back(evaluate(p).cost);
            }
        }
        jointModel = heddle::mo::fitJointModel(modelTheta, modelCosts, mcfg);
        size_t bIdx = 0;
        for (size_t i = 1; i < modelCosts.size(); ++i)
            if (modelCosts[i] < modelCosts[bIdx]) bIdx = i;
        bestTheta = modelTheta[bIdx];
        std::printf("heddle-match: joint model: %d design + %d refined eval(s), %d component(s)\n",
                    (int)design.size(), (int)(modelTheta.size() - design.size()),
                    (int)jointModel.comps.size());
    } else {
        for (int s = 0; s < a.seeds; ++s) {
            std::vector<double> start = theta0;
            if (a.optimizer == "compass" && s > 0) {
                // alternate deterministic starts: LHS draws in [0,1]^k (= bounds)
                const auto pts = heddle::mo::latinHypercube(1, kDims, a.rngSeed + 1000u + (unsigned)s);
                start = pts[0];
            }
            RunResult rr;
            // Per-seed progress pulse (long runs need visible life) - the
            // history itself comes from CmaResult.history below.
            int seedEvals = 0;
            double seedBest = 1e18;
            auto progressFn = [&](const std::vector<double>& th) {
                const double c = costFn(th);
                seedBest = std::min(seedBest, c);
                if (++seedEvals % 1000 == 0) {
                    std::printf("  [seed %d] eval %d: %.4f (best %.4f)\n",
                                s, seedEvals, c, seedBest);
                    std::fflush(stdout);
                }
                return c;
            };
            if (a.optimizer == "cma") {
                heddle::mo::CmaConfig cc;
                cc.maxEvals = ocfg.maxEvals;
                cc.sigma0 = a.cmaSigma0;
                cc.seed = a.rngSeed + (unsigned)s;
                cc.bounds = ocfg.bounds;
                cc.stagnationLimit = a.stagnationLimit;
                const auto r = heddle::mo::cmaMinimize(progressFn, start, cc);
                rr.theta = r.x; rr.cost = r.fx; rr.converged = r.converged;
                rr.history = r.history;
            } else {
                const auto r = heddle::mo::optimize(progressFn, start, ocfg);
                rr.theta = r.theta; rr.cost = r.cost; rr.converged = r.converged;
            }
            runs.push_back(rr);
            std::printf("  seed %d: cost %.4f (%s)\n", s, rr.cost,
                        rr.converged ? "converged" : "budget");
        }
        // cost-vs-iteration history CSV (per seed): the budget-study plot feed
        {
            const juce::File of(a.out.c_str());
            const std::string hStem = of.getFileNameWithoutExtension().toStdString();
            const std::string hDir = of.getParentDirectory().getFullPathName().toStdString();
            const std::string histPath =
                (hDir.empty() ? std::string() : hDir + "/") + hStem + "_history.csv";
            std::ofstream hf(histPath, std::ios::trunc);
            if (hf) {
                hf << "seed,evals,best_cost\n";
                for (size_t s2 = 0; s2 < runs.size(); ++s2)
                    for (const auto& ev : runs[s2].history)
                        hf << s2 << "," << ev.first << "," << ev.second << "\n";
                std::printf("heddle-match: history -> %s\n", histPath.c_str());
            }
        }
        for (size_t i = 1; i < runs.size(); ++i)
            if (runs[i].cost < runs[bestIdx].cost) bestIdx = i;
        // The initial theta0 evaluation is a candidate too. CMA's internal
        // best only tracks population samples (theta0 + sigma*z); with a
        // wide sigma ALL samples can be worse than the untouched start
        // (observed 2026-12-17: initial 24.69 vs best sample 84.36 - the run
        // then "converged" to a patch worse than where it began, because
        // theta0 itself was never re-scored inside the loop). Comparing the
        // runs only against each other lost that start silently.
        if (initial.cost < runs[bestIdx].cost) {
            bestTheta = theta0;
            std::printf("heddle-match: initial theta0 (%.4f) beats best run "
                        "(%.4f) - keeping theta0\n", initial.cost, runs[bestIdx].cost);
        } else {
            bestTheta = runs[bestIdx].theta;
        }
    }

    EvalOut finalEv = evaluate(bestTheta);
    if (finalEv.cost >= kBadCost * 0.5)
        return fail("render failed for the final theta - chain/plugin error");

    // ---- sampling-rank significance (optional) --------------------------------
    double rankFrac = -1.0, rankLo = 0.0, rankHi = 0.0;
    bool rankSignificant = false;
    // explore mode draws LHS variants itself; rank-samples applies to
    // optimizer runs only (kDims is the primary chain's dimensionality)
    if (a.rankSamples > 0 && a.exploreN == 0 && !a.jointModel) {
        const auto pts = heddle::mo::latinHypercube(a.rankSamples, kDims, a.rngSeed + 777u);
        int worse = 0;
        for (const auto& p : pts)
            if (evaluate(p).cost >= finalEv.cost) ++worse;
        rankFrac = double(worse) / double(a.rankSamples);
        const auto ci = heddle::mo::wilsonInterval(worse, a.rankSamples);
        rankLo = ci.lo;
        rankHi = ci.hi;
        rankSignificant = rankFrac >= 0.95;
        std::printf("heddle-match: sampling rank: best beats %.1f%% of %d LHS draws "
                    "(Wilson 95%% CI [%.1f, %.1f]) -> %s\n",
                    rankFrac * 100.0, a.rankSamples, rankLo * 100.0, rankHi * 100.0,
                    rankSignificant ? "SIGNIFICANT" : "not significant");
    }

    if (a.jointModel) {
        std::printf("heddle-match: best sampled theta cost %.4f after %d eval(s); %d island(s) modelled\n",
                    finalEv.cost, evalCount, (int)jointModel.comps.size());
        for (size_t i = 0; i < managed.size(); ++i)
            std::printf("  %s:%s  %.4f\n", managed[i].slotId.c_str(),
                        managed[i].name.c_str(), bestTheta[i]);
    } else if (a.exploreN > 0) {
        std::printf("heddle-match: explore best: cost %.4f (%s) after %d eval(s)\n",
                    finalEv.cost, bestChainFile.c_str(), evalCount);
        for (size_t i = 0; i < managed.size(); ++i)
            std::printf("  %s:%s  %.4f\n", managed[i].slotId.c_str(),
                        managed[i].name.c_str(), bestTheta[i]);
    } else {
        std::printf("heddle-match: final cost %.4f after %d eval(s) (best seed %d, %s)\n",
                    finalEv.cost, evalCount, (int)bestIdx,
                    runs[bestIdx].converged ? "converged" : "budget spent");
        for (size_t i = 0; i < managed.size(); ++i)
            std::printf("  %s:%s  %.4f -> %.4f\n", managed[i].slotId.c_str(),
                        managed[i].name.c_str(), theta0[i], bestTheta[i]);
    }

    // ---- nearest family member (the standing audio-compare rule needs the
    // true nearest for the 4th section; renderOut holds the best render here)
    std::string nearestName;
    double nearestDist = 0.0;
    if (haveFolder && a.featureMode >= 2 && !folderUsed.empty()
        && !densityModel.points.empty() && !densityModel.dimMean.empty()) {
        const auto q = featuresRun(renderOut, width, srcTotal, srcRate, scfgDens,
                                   a.featureMode == 3);
        if (q.size() == densityModel.points[0].size()) {
            std::vector<double> z(q.size());
            for (size_t i = 0; i < q.size(); ++i)
                z[i] = (q[i] - densityModel.dimMean[i]) / densityModel.dimStd[i];
            nearestDist = 1e300;
            for (size_t i = 0; i < densityModel.points.size(); ++i) {
                double s = 0.0;
                for (size_t d = 0; d < z.size(); ++d) {
                    const double e = z[d] - densityModel.points[i][d];
                    s += e * e;
                }
                if (s < nearestDist) { nearestDist = std::sqrt(s); nearestName = folderUsed[i]; }
            }
            std::printf("heddle-match: nearest family member: %s (z-L2 %.4f)\n",
                        nearestName.c_str(), nearestDist);
        }
    }

    // ---- matched.wav / matched.json (the best variant; renderOut holds the
    // finalEv render by construction - finalEv was evaluated after the search) --
    if (const std::string e = writeRenderWav(a.out); !e.empty()) return fail(e);
    if (const std::string e = writeThetaJson(a.json, bestTheta); !e.empty()) return fail(e);
    if (a.jointModel) {
        std::vector<std::string> slotIds, paramNames;
        for (const auto& m : managed) { slotIds.push_back(m.slotId); paramNames.push_back(m.name); }
        const juce::File jf(a.json.c_str());
        const std::string mStem = jf.getFileNameWithoutExtension().toStdString();
        const std::string mDir = jf.getParentDirectory().getFullPathName().toStdString();
        modelJsonPath = (mDir.empty() ? std::string() : mDir + "/") + mStem + "_model.json";
        std::ofstream mf(modelJsonPath, std::ios::trunc);
        if (!mf) return fail("cannot write " + modelJsonPath);
        mf << jointModel.toJson(slotIds, paramNames);
        mf.close();
    }

    // ---- report.md -------------------------------------------------------------
    {
        std::ofstream f(a.report, std::ios::trunc);
        if (!f) return fail("cannot write " + a.report);
        std::time_t now = std::time(nullptr);
        char stamp[64];
        std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
        // cost formula line (only the active terms)
        std::string formula = "- cost = ";
        bool firstTerm = false;
        if (haveRef) {
            formula += std::to_string(a.wSpectrum) + " * spectral + " +
                       std::to_string(a.wDynamics) + " * dynamics";
            firstTerm = true;
        }
        if (haveFolder) {
            if (firstTerm) formula += " + ";
            formula += std::to_string(a.wDensity) + " * density (kNN family membership)";
        }
        f << "# heddle-match report\n\n"
          << "- generated: " << stamp << " (heddle-match " << HEDDLE_VERSION_STRING << ")\n"
          << "- source: " << a.source << " (" << srcRate << " Hz, " << srcCh << " ch, "
          << srcTotal << " frames)\n"
          << (haveRef
                  ? ("- reference: " + a.ref + " (" + std::to_string(refCh) + " ch, " +
                     std::to_string(refTotal) + " frames)\n")
                  : std::string("- reference: (none - density-only cost)\n"))
          << "- chain: " << (a.exploreN > 0 ? bestChainFile : a.chain) << " ("
          << activeSlots.size() << " enabled slot(s)"
          << (a.exploreN > 0 ? "; best variant's chain - full ranking below" : "") << ")\n"
          << formula << "\n"
          << (haveRef
                  ? std::string("- level policy: render RMS-normalized to the reference "
                                "(timbre-only cost; level is the trim's job - family R5)\n")
                  : std::string("- level policy: no reference; the density cost is "
                                "level-invariant by construction (-18 dBFS both sides)\n"))
          << (srcPreGainApplied
                  ? ("- source pre-gain: " + std::to_string(srcPreGainDb) + " dB applied "
                     "(source was " + std::to_string(srcRmsDbBefore) + " dBFS RMS -> "
                     + std::to_string(kSourcePreGainDbfs) + " dBFS before the chain - "
                     "standardized operating point, F1-v2; theta contract: level source "
                     "to -18 dBFS RMS, apply theta)\n")
                  : std::string("- source pre-gain: none (source silent or already at "
                                "-18.0 dBFS RMS)\n"))
          << "- warmup: " << a.warmupSec << " s of silence per evaluation (state determinism "
             "caveat: plugins with long memories may show evaluation noise)\n\n";
        if (haveFolder) {
            const int effK = std::min(densityModel.k, (int)folderUsed.size());
            f << "## Sound family (folder mode)\n\n"
              << "- folder: " << a.folder << "\n"
              << "- files used: " << folderUsed.size() << ", skipped: " << folderSkipped.size()
              << ", k requested: " << densityModel.k << ", k effective: " << effK << "\n"
              << "- sample rates: ";
            if (folderRateMin > 0.0 && std::fabs(folderRateMin - folderRateMax) > 1e-6)
                f << folderRateMin << " - " << folderRateMax;
            else
                f << folderRateMin;
            f << " Hz, " << folderSeconds << " s total\n"
              << (a.featureMode == 3
                    ? "- features (F1-v3): v2 space (" + std::to_string(7 * scfgDens.bands) + " dims) + per-band inter-channel envelope coherence (" + std::to_string(scfgDens.bands) + ") + M/S balance trajectory mean/std (2) + flux/centroid descriptor stats (6) + loudness meter LRA/crest/dBTP (3) + modulation spectrum (5) = " + std::to_string(8 * scfgDens.bands + 16) + " dims, per-dim z-scored across the family\n"
                    : a.featureMode == 2
                    ? "- features (F1-v2): channel-balanced mid/side; mid RMS-normalized to -18 dBFS; onset-aligned pooled mid spectrum (" + std::to_string(2 * scfgDens.bands) + ") + mid envelope summary attack/decay/crest (" + std::to_string(3 * scfgDens.bands) + ") + pooled side spectrum (" + std::to_string(2 * scfgDens.bands) + ") = " + std::to_string(7 * scfgDens.bands) + " dims, per-dim z-scored across the family\n"
                    : "- features: 24 log bands, 20 - " + std::to_string(scfgDens.fMax) + " Hz (common fMax = min(20 kHz, 0.49 x lowest rate)); each file RMS-normalized to -18 dBFS\n");
            for (size_t i = 0; i < folderUsed.size(); ++i) f << "  - used: " << folderUsed[i] << "\n";
            for (size_t i = 0; i < folderSkipped.size(); ++i) f << "  - skipped: " << folderSkipped[i] << "\n";
            f << "\n";
        }
        f << "## Managed parameters\n\n"
          << "| slot | param | theta0 | theta_best |\n|---|---|---|---|\n";
        for (size_t i = 0; i < managed.size(); ++i)
            f << "| " << managed[i].slotId << " | " << managed[i].name << " | "
              << managed[i].theta0 << " | " << bestTheta[i] << " |\n";
        f << "\n## Cost\n\n";
        if (haveRef && haveFolder)
            f << "| | spectral | dynamics | density | total |\n|---|---|---|---|---|\n"
              << "| initial | " << initial.cSpectral << " | " << initial.cDynamics << " | "
              << initial.cDensity << " | " << initial.cost << " |\n"
              << "| final | " << finalEv.cSpectral << " | " << finalEv.cDynamics << " | "
              << finalEv.cDensity << " | " << finalEv.cost << " |\n\n";
        else if (haveFolder)
            f << "| | density | total |\n|---|---|---|\n"
              << "| initial | " << initial.cDensity << " | " << initial.cost << " |\n"
              << "| final | " << finalEv.cDensity << " | " << finalEv.cost << " |\n\n";
        else
            f << "| | spectral | dynamics | total |\n|---|---|---|---|\n"
              << "| initial | " << initial.cSpectral << " | " << initial.cDynamics << " | "
              << initial.cost << " |\n"
              << "| final | " << finalEv.cSpectral << " | " << finalEv.cDynamics << " | "
              << finalEv.cost << " |\n\n";
        if (haveFolder && famPairDist.size() >= 3) {
            auto pctOf = [&famPairDist](double cost) {
                size_t below = 0;
                for (double d : famPairDist) if (d < cost) ++below;
                return 100.0 * double(below) / double(famPairDist.size());
            };
            f << "family calibration: " << famPairDist.size() << " pairwise spectrum distances"
              << " min " << famPairMin << " / median " << famPairMed << " / mean " << famPairMean
              << " / max " << famPairMax
              << "; initial cost = " << pctOf(initial.cost) << "th percentile, final cost = "
              << pctOf(finalEv.cost) << "th percentile of that spread"
              << " (a final cost near/below the median means the render sits inside the"
              << " family's own variation; far above it means the match missed)\n\n";
        }
        if (a.jointModel) {
            f << "evaluations: " << evalCount << " (joint-model: design + SIRS refinement)\n\n"
              << "## Joint likelihood model\n\n"
              << "- mode: SAMPLING + joint-likelihood modelling (no local search); design = "
              << "centre + face-edge anchors + LHS draws, refined by likelihood-weighted "
              << "resampling (SIRS) with Gaussian KDE smoothing - non-uniform spacing where "
              << "the likelihood mass (information) is\n"
              << "- components: " << jointModel.comps.size()
              << " (weighted k-means on likelihood weights; shrunk Gaussians; eigenvalues = "
              << "effective local dims per island, feeding 00036)\n"
              << "- model JSON: " << modelJsonPath << "\n\n"
              << "| # | weight | n | cost min | cost mean | cost max | eff dims | mean theta |\n"
              << "|---|---|---|---|---|---|---|---|\n";
            for (size_t c = 0; c < jointModel.comps.size(); ++c) {
                const auto& comp = jointModel.comps[c];
                int eff = 0;
                if (!comp.eigenvalues.empty() && comp.eigenvalues[0] > 0.0) {
                    for (double e : comp.eigenvalues)
                        if (e > 0.01 * comp.eigenvalues[0]) ++eff;
                }
                f << "| " << c << " | " << comp.weight << " | " << comp.n << " | " << comp.costMin
                  << " | " << comp.costMean << " | " << comp.costMax << " | " << eff << " | ";
                for (size_t i = 0; i < comp.mean.size(); ++i)
                    f << (i ? ", " : "") << comp.mean[i];
                f << " |\n";
            }
            f << "\n- parameter order (mean-theta columns):";
            for (const auto& m : managed) f << " " << m.slotId << ":" << m.name << ";";
            f << "\n- best sampled theta -> matched.wav/json (cost " << finalEv.cost << ")\n\n";
        } else if (a.exploreN > 0) {
            f << "evaluations: " << evalCount << " (explore: " << a.exploreN
              << " LHS draw(s) per chain x " << exploreChainsUsed << " chain(s), plus "
              << "top-artifact re-renders)\n\n"
              << "## Optimization\n\n"
              << "- mode: EXPLORATION (batch variants ranked by cost; no local search)\n"
              << "- chains explored:";
            for (const auto& cf : exploreChainList)
                f << " " << juce::File(cf.c_str()).getFileName().toStdString();
            f << "\n\n## Exploration ranking\n\n"
              << "| rank | chain | cost | spectral | dynamics | density | theta |\n"
              << "|---|---|---|---|---|---|---|\n";
            const size_t shown = std::min<size_t>(variants.size(), 50);
            for (size_t r = 0; r < shown; ++r) {
                const Variant& v = variants[exploreOrder[r]];
                f << "| " << r << " | "
                  << juce::File(v.chainFile.c_str()).getFileName().toStdString()
                  << " | " << v.ev.cost << " | " << v.ev.cSpectral << " | " << v.ev.cDynamics
                  << " | " << v.ev.cDensity << " | ";
                for (size_t i = 0; i < v.theta.size(); ++i) f << (i ? ", " : "") << v.theta[i];
                f << " |\n";
            }
            if (variants.size() > shown)
                f << "\n(" << (variants.size() - shown) << " more variant(s) not shown)\n";
            f << "\nSaved top-" << std::min(a.exploreTop, (int)variants.size()) << " artifacts:";
            for (const auto& s : exploreArtifacts) f << " " << s;
            f << "\n\n## Statistical significance\n\n"
              << "- not computed (exploration mode; --rank-samples applies to optimizer runs)\n";
        } else {
            f << "evaluations: " << evalCount << " (budget " << a.maxEvals << " total, "
              << ocfg.maxEvals << " per seed)\n"
              << "startStep " << a.startStep << ", minStep " << a.minStep << "\n\n"
              << "## Optimization\n\n"
              << "- optimizer: " << a.optimizer << ", seeds: " << a.seeds
              << ", rng-seed: " << a.rngSeed << ", cma-sigma0: " << a.cmaSigma0 << "\n"
              << "- per-seed final costs:";
            for (const auto& r : runs) f << " " << r.cost;
            f << "\n- best seed: " << bestIdx << " ("
              << (runs[bestIdx].converged ? "converged" : "BUDGET SPENT - not necessarily optimal")
              << ")\n"
              << (nearestName.empty() ? std::string()
                  : "- nearest family member: " + nearestName + " (z-L2 "
                    + std::to_string(nearestDist) + ")\n")
              << "\n"
              << "## Statistical significance\n\n";
            if (a.rankSamples > 0) {
                f << "- sampling rank: the best theta beats " << (rankFrac * 100.0) << "% of "
                  << a.rankSamples << " Latin-hypercube draws in [0,1]^" << kDims
                  << " (Wilson 95% CI [" << (rankLo * 100.0) << ", " << (rankHi * 100.0) << "])\n"
                  << "- verdict: "
                  << (rankSignificant
                          ? "IMPROVEMENT SIGNIFICANT vs the random-draw baseline (>= 95%)"
                          : "NOT significant vs the random-draw baseline (< 95%) - the landscape may be flat or the budget too small")
                  << "\n- multi-start spread: per-seed costs above; a near-zero spread means a stable optimum\n";
            } else {
                f << "- not computed (--rank-samples 0); the per-seed costs above are the only spread evidence\n";
            }
        }
        f << "\n## Per-band spectrum (dB, 24 log bands)\n\n";
        if (haveRef) {
            f << "| band | reference | rendered | delta |\n|---|---|---|---|\n";
            for (size_t b = 0; b < finalEv.specRef.size(); ++b)
                f << "| " << b << " | " << finalEv.specRef[b] << " | " << finalEv.specRender[b]
                  << " | " << (finalEv.specRender[b] - finalEv.specRef[b]) << " |\n";
        } else {
            f << "(no reference - rendered spectrum shown; levels are the render's own)\n\n"
              << "| band | rendered |\n|---|---|\n";
            for (size_t b = 0; b < finalEv.specRender.size(); ++b)
                f << "| " << b << " | " << finalEv.specRender[b] << " |\n";
        }
        f << "\n## Caveats\n\n"
          << "- Feature-space validity is a PROXY: spectra + envelopes miss saturation, "
             "stereo width and transient character (family risk register).\n"
          << "- The search is LOCAL (compass descent / CMA-ES): the report states starts and "
             "convergence, never a global optimum.\n"
          << "- v0: static params only, stereo-downmix analysis.\n";
        if (a.exploreN > 0)
            f << "- exploration RANKS LHS draws; it is a sampler, not an optimizer - "
                 "follow a promising rank with a search run (--optimizer) when a local "
                 "optimum is wanted.\n";
        if (haveFolder)
            f << "- family membership is a kNN PROXY on 24-band spectra (F3 v0): folder "
                 "envelopes/dynamics are not yet in the cost; MP3/AAC/OGG need conversion "
                 "(no decoder in the product path).\n";
    }

    std::printf("heddle-match: wrote %s, %s, %s\n", a.out.c_str(), a.json.c_str(), a.report.c_str());
    return 0;
}