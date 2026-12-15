// heddle-match — offline spectrum+dynamics matcher (task 00035, family F2/O3).
//
//   heddle-match --source s.wav (--ref r.wav | --folder dir | both) --chain chain.json
//                [--params slot:Name,slot:Name2]
//                [--w-spectrum 1.0] [--w-dynamics 1.0] [--w-density 1.0]
//                [--max-evals 400] [--start-step 0.05] [--min-step 0.001]
//                [--warmup-sec 1.0]
//                [--optimizer compass|cma] [--seeds 1] [--rng-seed 20261215]
//                [--rank-samples 0] [--cma-sigma 0.25] [--density-k 5]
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
#include "heddle/mo_sampler.hpp"
#include "heddle/mo_stats.hpp"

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
        "         [--start-step 0.05] [--min-step 0.001] [--warmup-sec 1.0]\n"
        "         [--optimizer compass|cma] [--seeds 1] [--rng-seed 20261215]\n"
        "         [--rank-samples 0] [--cma-sigma 0.25] [--density-k 5]\n"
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
    std::string optimizer = "compass"; // compass | cma
    int seeds = 1;
    unsigned rngSeed = 20261215u;
    int rankSamples = 0;
    double cmaSigma0 = 0.25;
    int densityK = 5;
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
        else if (!std::strcmp(argv[i], "--out"))    a.out = next("--out");
        else if (!std::strcmp(argv[i], "--json"))   a.json = next("--json");
        else if (!std::strcmp(argv[i], "--report")) a.report = next("--report");
        else { std::fprintf(stderr, "heddle-match: unknown option '%s'\n", argv[i]); usage(); return 2; }
    }
    if (!haveSource || !haveChain) { usage(); return 2; }
    if (!haveRef && !haveFolder) {
        std::fprintf(stderr, "heddle-match: a target is required: --ref r.wav and/or --folder dir\n");
        return 2;
    }
    if (a.maxEvals < 1 || a.startStep <= 0.0 || a.minStep <= 0.0 || a.warmupSec < 0.0
        || a.wDensity < 0.0 || a.densityK < 1) {
        return fail("numeric options out of range");
    }

    juce::initialiseJuce_GUI();

    // ---- read source (+ optional reference) ---------------------------------
    std::vector<float> srcData, refData;
    double srcRate = 0, refRate = 0;
    int srcCh = 0, refCh = 0;
    int64_t srcTotal = 0, refTotal = 0;
    std::string err;
    if (!readWavPlanar(a.source, 2, &srcData, &srcRate, &srcCh, &srcTotal, &err)) return fail(err);
    if (srcTotal <= 0) return fail("source is empty: " + a.source);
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
        struct FolderFile { std::string name; std::vector<float> mix; double rate; int64_t frames; };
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
            collected.push_back({name, std::move(mix), r, tot});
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
            const auto norm = heddle::mo::normalizeRms(ff.mix, -18.0);
            feats.push_back(heddle::mo::bandSpectrum(norm, fc));
            folderUsed.push_back(ff.name);
            folderRateMin = folderRateMin == 0.0 ? ff.rate : std::min(folderRateMin, ff.rate);
            folderRateMax = std::max(folderRateMax, ff.rate);
            folderSeconds += double(ff.frames) / ff.rate;
        }
        if (feats.empty())
            return fail("--folder yielded no usable audio files after band setup (skipped " +
                        std::to_string(folderSkipped.size()) + "): " + a.folder);
        densityModel = heddle::mo::buildDensityModel(feats, a.densityK);
        std::printf("heddle-match: folder '%s': %d file(s) used, %d skipped, rates %.0f-%.0f Hz, "
                    "%.1f s total, k=%d (effective %d)\n",
                    a.folder.c_str(), (int)folderUsed.size(), (int)folderSkipped.size(),
                    folderRateMin, folderRateMax, folderSeconds, densityModel.k,
                    std::min(densityModel.k, (int)folderUsed.size()));
    }

    // ---- load the chain (once) ---------------------------------------------
    heddle::ChainConfig cfg;
    if (!heddle::config::parseFile(a.chain, cfg, &err)) return fail("bad config: " + err);
    if (cfg.slots.empty()) return fail("config has no chain slots: " + a.chain);

    heddle::JuceBackend backend;
    heddle::Chain chain(backend);
    if (!chain.load(cfg, &err)) return fail("chain load failed: " + err);

    std::vector<int> activeSlots; // indices into cfg.slots
    for (int i = 0; i < (int)cfg.slots.size(); ++i)
        if (cfg.slots[i].enabled) activeSlots.push_back(i);
    if (activeSlots.empty()) return fail("config has no enabled slots");

    const int blockSize = cfg.blockSize > 0 ? cfg.blockSize : 512;
    const int width = std::max(std::max(srcCh, refCh), std::max(2, backend.busWidth()));
    backend.setProcessSpec(srcRate, blockSize);

    // ---- managed parameter set ----------------------------------------------
    std::vector<Managed> managed;
    if (a.paramsSpec.empty()) {
        for (int si : activeSlots) {
            const auto& slot = cfg.slots[si];
            for (const auto& kv : slot.params) {
                if (kv.second.isCurve()) continue; // static-only in v0
                Managed m;
                m.slotIdx = si; m.slotId = slot.id; m.name = kv.first;
                m.theta0 = heddle::Param::clamp01(kv.second.atStart());
                managed.push_back(m);
            }
        }
        if (managed.empty())
            return fail("no static params to manage (config declares no static params "
                        "in enabled slots; --params cannot add params absent from the config in v0)");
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
                if (colon == std::string::npos)
                    return fail("--params entry needs 'slot:Name' form: '" + entry + "'");
                const std::string slotId = entry.substr(0, colon);
                const std::string name = entry.substr(colon + 1);
                int si = -1;
                for (size_t k = 0; k < activeSlots.size(); ++k)
                    if (cfg.slots[activeSlots[k]].id == slotId) { si = activeSlots[k]; break; }
                if (si < 0) return fail("--params: unknown or disabled slot '" + slotId + "'");
                const heddle::ParamSpec* spec = cfg.slots[si].paramSpec(name);
                if (spec == nullptr) {
                    std::string avail;
                    for (const auto& kv : cfg.slots[si].params) {
                        if (!avail.empty()) avail += ", ";
                        avail += kv.first;
                    }
                    return fail("--params: slot '" + slotId + "' has no config param '" + name +
                                "' (available: " + (avail.empty() ? std::string("<none>") : avail) + ")");
                }
                if (spec->isCurve())
                    return fail("--params: '" + slotId + ":" + name + "' is a curve; v0 matches static params only");
                Managed m;
                m.slotIdx = si; m.slotId = slotId; m.name = name;
                m.theta0 = heddle::Param::clamp01(spec->atStart());
                managed.push_back(m);
            }
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        if (managed.empty()) return fail("--params parsed to an empty set");
    }

    // ---- source staged into a width-wide planar buffer ----------------------
    // (rows >= srcCh stay zero; mono sources are duplicated to ch 1 like the
    //  reader's upmix in heddle-render.)
    std::vector<float> srcBuf(static_cast<size_t>(width) * static_cast<size_t>(srcTotal), 0.0f);
    for (int c = 0; c < std::min(srcCh, width); ++c)
        std::memcpy(srcBuf.data() + static_cast<size_t>(c) * static_cast<size_t>(srcTotal),
                    srcData.data() + static_cast<size_t>(c) * static_cast<size_t>(srcTotal),
                    sizeof(float) * static_cast<size_t>(srcTotal));
    if (srcCh == 1 && width >= 2)
        std::memcpy(srcBuf.data() + static_cast<size_t>(srcTotal), srcBuf.data(),
                    sizeof(float) * static_cast<size_t>(srcTotal));

    // Curve slots (unmanaged; the timeline path mirrors heddle-render).
    std::vector<int> curveSlots;
    for (int si : activeSlots)
        for (const auto& kv : cfg.slots[si].params)
            if (kv.second.isCurve()) { curveSlots.push_back(si); break; }
    const bool hasCurves = !curveSlots.empty();

    // ---- render + measure ----------------------------------------------------
    juce::AudioBuffer<float> inBuf(width, blockSize), bufA(width, blockSize), bufB(width, blockSize);
    std::vector<float> renderOut; // planar [width][srcTotal]
    renderOut.assign(static_cast<size_t>(width) * static_cast<size_t>(srcTotal), 0.0f);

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

    auto evaluate = [&](const std::vector<double>& theta) -> EvalOut {
        EvalOut out;
        // push theta (static slots once; curve slots per block below)
        for (int si : activeSlots) {
            auto pairs = heddle::evalParams(cfg.slots[si].params, 0);
            for (size_t mi = 0; mi < managed.size(); ++mi) {
                if (managed[mi].slotIdx != si) continue;
                for (auto& kv : pairs)
                    if (kv.first == managed[mi].name) kv.second = heddle::Param::clamp01((float)theta[mi]);
            }
            backend.setParams(cfg.slots[si].id, pairs);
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
                        for (auto& kv : pairs)
                            if (kv.first == managed[mi].name) kv.second = heddle::Param::clamp01((float)theta[mi]);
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
        // measure
        std::vector<float> rMix = mixdown(renderOut, width, srcTotal);
        // density term FIRST, on the UNSCALED render (level-invariant by
        // construction: both sides are -18 dBFS-normalized 24-band spectra)
        if (haveFolder) {
            const auto densNorm = heddle::mo::normalizeRms(rMix, -18.0);
            const auto specDens = heddle::mo::bandSpectrum(densNorm, scfgDens);
            out.cDensity = heddle::mo::knnMeanDistance(densityModel, specDens);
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

    // ---- initial evaluation + search -----------------------------------------
    std::vector<double> theta0(managed.size());
    for (size_t i = 0; i < managed.size(); ++i) theta0[i] = managed[i].theta0;

    int evalCount = 0;
    auto costFn = [&](const std::vector<double>& theta) {
        ++evalCount;
        return evaluate(theta).cost;
    };
    EvalOut initial = evaluate(theta0);

    std::printf("heddle-match: %d managed param(s), optimizer=%s seeds=%d, initial cost %.4f",
                (int)managed.size(), a.optimizer.c_str(), a.seeds, initial.cost);
    if (haveRef) std::printf(" (spectral %.4f, dynamics %.4f)", initial.cSpectral, initial.cDynamics);
    if (haveFolder) std::printf(" (density %.4f)", initial.cDensity);
    std::printf("\n");

    if (a.optimizer != "compass" && a.optimizer != "cma")
        return fail("--optimizer must be 'compass' or 'cma'");
    if (a.seeds < 1)
        return fail("--seeds must be >= 1");

    heddle::mo::OptimizerConfig ocfg;
    ocfg.maxEvals = std::max(100, a.maxEvals / std::max(1, a.seeds));
    ocfg.startStep = a.startStep;
    ocfg.minStep = a.minStep;
    ocfg.bounds.assign(managed.size(), {0.0, 1.0});

    // ---- multi-seed search (compass | CMA-ES) --------------------------------
    struct RunResult { std::vector<double> theta; double cost; bool converged; };
    std::vector<RunResult> runs;
    const int kDims = (int)managed.size();
    for (int s = 0; s < a.seeds; ++s) {
        std::vector<double> start = theta0;
        if (a.optimizer == "compass" && s > 0) {
            // alternate deterministic starts: LHS draws in [0,1]^k (= bounds)
            const auto pts = heddle::mo::latinHypercube(1, kDims, a.rngSeed + 1000u + (unsigned)s);
            start = pts[0];
        }
        RunResult rr;
        if (a.optimizer == "cma") {
            heddle::mo::CmaConfig cc;
            cc.maxEvals = ocfg.maxEvals;
            cc.sigma0 = a.cmaSigma0;
            cc.seed = a.rngSeed + (unsigned)s;
            cc.bounds = ocfg.bounds;
            cc.stagnationLimit = 40;
            const auto r = heddle::mo::cmaMinimize(costFn, start, cc);
            rr.theta = r.x; rr.cost = r.fx; rr.converged = r.converged;
        } else {
            const auto r = heddle::mo::optimize(costFn, start, ocfg);
            rr.theta = r.theta; rr.cost = r.cost; rr.converged = r.converged;
        }
        runs.push_back(rr);
        std::printf("  seed %d: cost %.4f (%s)\n", s, rr.cost,
                    rr.converged ? "converged" : "budget");
    }
    size_t bestIdx = 0;
    for (size_t i = 1; i < runs.size(); ++i)
        if (runs[i].cost < runs[bestIdx].cost) bestIdx = i;
    const std::vector<double>& bestTheta = runs[bestIdx].theta;

    EvalOut finalEv = evaluate(bestTheta);
    if (finalEv.cost >= kBadCost * 0.5)
        return fail("render failed for the final theta - chain/plugin error");

    // ---- sampling-rank significance (optional) --------------------------------
    double rankFrac = -1.0, rankLo = 0.0, rankHi = 0.0;
    bool rankSignificant = false;
    if (a.rankSamples > 0) {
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

    std::printf("heddle-match: final cost %.4f after %d eval(s) (best seed %d, %s)\n",
                finalEv.cost, evalCount, (int)bestIdx,
                runs[bestIdx].converged ? "converged" : "budget spent");
    for (size_t i = 0; i < managed.size(); ++i)
        std::printf("  %s:%s  %.4f -> %.4f\n", managed[i].slotId.c_str(),
                    managed[i].name.c_str(), theta0[i], bestTheta[i]);

    // ---- matched.wav ----------------------------------------------------------
    {
        auto fileOut = juce::File(a.out.c_str()).createOutputStream();
        if (fileOut == nullptr) return fail("cannot open output for writing: " + a.out);
        juce::WavAudioFormat wav;
        auto writer = std::unique_ptr<juce::AudioFormatWriter>(
            wav.createWriterFor(fileOut.get(), srcRate, (unsigned int)width, 32, {}, 0));
        if (writer == nullptr) return fail("cannot create output WAV: " + a.out);
        fileOut.release();
        juce::AudioBuffer<float> outBuf(width, (int)srcTotal);
        for (int c = 0; c < width; ++c)
            std::memcpy(outBuf.getWritePointer(c, 0),
                        renderOut.data() + static_cast<size_t>(c) * (size_t)srcTotal,
                        sizeof(float) * (size_t)srcTotal);
        // NOTE: renderOut currently holds the LAST evaluate()'s render - which
        // was finalEv (best theta) - correct by construction: finalEv was
        // evaluated after the optimizer returned.
        if (!writer->writeFromAudioSampleBuffer(outBuf, 0, (int)srcTotal))
            return fail("failed writing matched WAV");
        writer->flush();
    }

    // ---- matched.json (config with the best theta) ----------------------------
    {
        heddle::ChainConfig outCfg = cfg;
        for (size_t i = 0; i < managed.size(); ++i) {
            for (auto& kv : outCfg.slots[managed[i].slotIdx].params)
                if (kv.first == managed[i].name) {
                    kv.second.value = heddle::Param::clamp01((float)bestTheta[i]);
                    kv.second.curve = heddle::Curve{}; // static (managed are static by contract)
                }
        }
        std::ofstream f(a.json, std::ios::trunc);
        if (!f) return fail("cannot write " + a.json);
        f << heddle::config::dump(outCfg);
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
          << "- chain: " << a.chain << " (" << activeSlots.size() << " enabled slot(s))\n"
          << formula << "\n"
          << (haveRef
                  ? std::string("- level policy: render RMS-normalized to the reference "
                                "(timbre-only cost; level is the trim's job - family R5)\n")
                  : std::string("- level policy: no reference; the density cost is "
                                "level-invariant by construction (-18 dBFS both sides)\n"))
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
              << "- features: 24 log bands, 20 - " << scfgDens.fMax << " Hz (common fMax = "
                 "min(20 kHz, 0.49 x lowest rate)); each file RMS-normalized to -18 dBFS\n";
            for (size_t i = 0; i < folderUsed.size(); ++i) f << "  - used: " << folderUsed[i] << "\n";
            for (size_t i = 0; i < folderSkipped.size(); ++i) f << "  - skipped: " << folderSkipped[i] << "\n";
            f << "\n";
        }
        f << "## Managed parameters\n\n"
          << "| slot | param | theta0 | theta_best |\n|---|---|---|---|\n";
        for (size_t i = 0; i < managed.size(); ++i)
            f << "| " << managed[i].slotId << " | " << managed[i].name << " | "
              << theta0[i] << " | " << bestTheta[i] << " |\n";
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
          << ")\n\n"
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
        if (haveFolder)
            f << "- family membership is a kNN PROXY on 24-band spectra (F3 v0): folder "
                 "envelopes/dynamics are not yet in the cost; MP3/AAC/OGG need conversion "
                 "(no decoder in the product path).\n";
    }

    std::printf("heddle-match: wrote %s, %s, %s\n", a.out.c_str(), a.json.c_str(), a.report.c_str());
    return 0;
}