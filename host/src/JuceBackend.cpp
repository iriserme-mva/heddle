#include "JuceBackend.hpp"

#include <algorithm>
#include <atomic>   // 0.1.39: g_relay
#include <chrono>   // 0.1.42: flushParamDisplays clock
#include <cstring>
#include <cstdio>   // 0.1.37: HEDDLE_DBG_PARAMS
#include <cstdlib>  // std::getenv
#include <string>
#include <utility>

#include <juce_audio_processors/juce_audio_processors.h>
// NOTE: no direct include of utilities/juce_ExtensionsVisitor.h here -- the
// umbrella header above already includes it (line 147), and that utility
// header has NO include guard (only #ifndef DOXYGEN), so a second include
// redefines juce::ExtensionsVisitor (C2011).

// Raw VST3 interfaces (IComponent / IAudioProcessor) used by the in-block
// curve path. The SDK root is on the include path (host/CMakeLists.txt); the
// SDK objects themselves are already compiled into juce::juce_audio_processors,
// so this is headers-only here -- no second copy, no ODR clash.
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"

// 0.1.42: accessor DEFINED in the patched juce_VST3PluginFormat.cpp --
// host/juce-heddle-editcontroller.patch, applied by hand to existing
// _deps trees and by the FetchContent PATCH_COMMAND (host/CMakeLists.txt)
// to fresh fetches/CI. Returns the SAME IEditController JUCE's wrapper
// created in initialise() -- the one the editor is bound to -- as a
// BORROWED pointer (JUCE owns the reference). Null before initialise()
// or for non-VST3 instances.
namespace juce { class AudioPluginInstance; }
Steinberg::Vst::IEditController* heddleGetVst3EditController(
    juce::AudioPluginInstance*) noexcept;

#include "RawVst3.hpp"

namespace heddle {

// 0.1.43: defined next to paramValue; forward-declared here because the
// slot-creation path (above it) also builds the index.
static void fillParamIndex(
    std::unordered_map<uint32_t, juce::AudioProcessorParameter*>& idx,
    juce::AudioPluginInstance* inst);

namespace {

// Parse a JUCE parameter identifier into a 32-bit param id. JUCE's VST3 host
// exposes the raw Vst::ParamID (a uint32) as a *decimal* string, so this
// round-trips exactly. Non-numeric identifiers fall back to the slot index.
uint32_t paramIdFromJuce(const juce::String& id, uint32_t fallbackId) {
    // 0.1.38: VST3 ParamID is int32 and plugins MAY use negative ids. The
    // old digits-only check sent every non-digit id (incl. "-12345") to the
    // index fallback -- internally consistent for the JUCE set/query paths,
    // but the raw in-block queue then carried INDEXES as VST3 ids, which a
    // strict third-party processor silently ignores while returning
    // kResultOk (the FabFilter field break: ACKs fine, curves scheduled,
    // raw kResultOk, plugin never moves). Parse the sign; wrap to int32
    // bits so enumeration, set/query matching and the raw queue all agree.
    if (id.isNotEmpty()) {
        size_t i = (id[0] == '-') ? 1 : 0;
        if (i > 0 && i >= (size_t) id.length()) i = 0;   // lone "-" -> fallback
        bool allDigits = i < (size_t) id.length();
        for (size_t k = i; allDigits && k < (size_t) id.length(); ++k)
            if (!juce::CharacterFunctions::isDigit(id[k])) allDigits = false;
        if (allDigits)
            return static_cast<uint32_t>(
                static_cast<int32_t>(id.getLargeIntValue()));
    }
    return fallbackId;
}

// Map a single JUCE parameter onto the heddle::Param model.
// 0.1.37 diagnostics (HEDDLE_DBG_PARAMS=1): log the id-space facts that the
// sidecar id keys depend on -- whether the hosted cast succeeded, the raw
// JUCE parameter-id string, and the id actually assigned. This is what
// settles "does setParam(id) agree with the enumeration that SAVED the id".
static bool g_dbgParams = (std::getenv("HEDDLE_DBG_PARAMS") != nullptr);

heddle::Param mapParam(const juce::AudioProcessorParameter* p, uint32_t fallbackId) {
    heddle::Param param;

    const auto* hosted =
        dynamic_cast<const juce::HostedAudioProcessorParameter*>(p);
    if (g_dbgParams) {
        std::fprintf(stderr, "DBG-PARAM idx=%u hosted=%d juceId='%s' -> ",
                     fallbackId, hosted != nullptr,
                     hosted ? hosted->getParameterID().toUTF8().getAddress() : "?");
    }
    // (0.1.37: braces -- the debug insert initially left a dangling else.)
    if (hosted != nullptr)
        param.id = paramIdFromJuce(hosted->getParameterID(), fallbackId);
    else
        param.id = fallbackId;
    if (g_dbgParams)
        std::fprintf(stderr, "id=%u title='%s'\n",
                     param.id, p->getName(128).toUTF8().getAddress());

    param.title = p->getName(128).toStdString();
    param.units = p->getLabel().toStdString();
    param.defaultValue = p->getDefaultValue();
    param.value = p->getValue();
    param.automatable = p->isAutomatable();

    const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(p);
    if (ranged != nullptr) {
        const juce::NormalisableRange<float> range = ranged->getNormalisableRange();
        param.minValue = range.start;
        param.maxValue = range.end;
    } else {
        param.minValue = 0.f;
        param.maxValue = 1.f;
    }

    // Discrete vs continuous. JUCE 8's VST3 host reports
    // getNumSteps() == getDefaultNumParameterSteps() for continuous params
    // and stepCount+1 for discrete ones; isDiscrete() normalizes that.
    const int steps = p->getNumSteps();
    if (p->isDiscrete() && steps > 1) {
        param.stepCount = steps;
        // Labels for discrete params. For raw VST3 this is ALWAYS empty:
        // VST3 ParameterInfo carries no value strings, and JUCE's
        // VST3Parameter (what the VST3 format actually returns to us)
        // returns {} from getAllValueStrings() — even for a choice param.
        // Only a non-format (in-process JUCE-native) host would expose
        // labels, which this backend never does.
        std::vector<std::string> items;
        const juce::StringArray sa = p->getAllValueStrings();
        for (int i = 0; i < sa.size(); ++i)
            items.push_back(sa[i].toStdString());
        if (!items.empty()) {
            param.listItems = std::move(items);
            param.kind = heddle::ParamKind::Enum;
        } else {
            param.kind = heddle::ParamKind::Float;  // stepped float, no labels
        }
    } else {
        param.stepCount = 0;
        param.kind = heddle::ParamKind::Float;
    }

    return param;
}

// Resolve the plugin's raw Vst::IAudioProcessor (only for VST3 instances).
// JUCE's AudioPluginInstance::getExtensions() dispatches to our visitor; the
// VST3Client hands back the same IComponent JUCE itself drives (getIComponentPtr),
// which we QueryInterface to IAudioProcessor. We keep one COM reference (the
// caller releases it via Slot::releaseRaw). Non-VST3 formats call visitUnknown
// and this returns nullptr -- the caller then uses the JUCE processBlock path.
Steinberg::Vst::IAudioProcessor* rawAudioProcessorOf(juce::AudioPluginInstance& inst) {
    // A visitor deriving from ExtensionsVisitor; the VST3 plugin instance's
    // getExtensions() builds its own VST3Client and calls visitVST3Client with
    // it. getIComponentPtr() is the same IComponent JUCE drives.
    struct V3 final : juce::ExtensionsVisitor {
        Steinberg::Vst::IComponent* component = nullptr;
        void visitVST3Client(const juce::ExtensionsVisitor::VST3Client& c) override {
            component = c.getIComponentPtr();
        }
    };
    V3 v3;
    inst.getExtensions(v3);
    if (v3.component == nullptr)
        return nullptr;

    // getIComponentPtr() hands a BORROWED pointer (JUCE's component.get(), no
    // addRef), so we must not release it. The queryInterface below returns a
    // fresh, independent reference on the IAudioProcessor interface -- that one
    // we DO own, and it is released later by Slot::releaseRaw().
    Steinberg::Vst::IAudioProcessor* audio = nullptr;
    const auto r =
        v3.component->queryInterface(Steinberg::Vst::IAudioProcessor::iid,
                                     reinterpret_cast<void**>(&audio));
    return (r == Steinberg::kResultOk) ? audio : nullptr;
}

}  // namespace

// 0.1.39: cumulative count of plugin-reported parameter changes relayed
// into the host-side mirrors (CPU-STATS relay=). Answers the perf question
// from the field: cost is proportional to what the PLUGIN reports, and the
// counter makes that visible instead of theoretical.
static std::atomic<unsigned long long> g_relay{0};
unsigned long long heddle_relayCount() { return g_relay.load(std::memory_order_relaxed); }

// 0.1.41: cumulative host->GUI edit-path relays (controller store updates via
// setParamNormalized). Field decider for whether the display path fires.
static std::atomic<unsigned long long> g_dispRelay{0};
unsigned long long heddle_displayRelayCount() { return g_dispRelay.load(std::memory_order_relaxed); }

JuceBackend::JuceBackend() = default;
JuceBackend::~JuceBackend() = default;

bool JuceBackend::load(const SlotConfig& slot, ParamSet& outParams) {
    std::string err;
    if (!loadSlot(slot.id, slot.pluginPath, outParams, &err))
        return false;
    // Apply configured param values on top of plugin defaults (curve params
    // resolve to their frame-0 value). The model update is for
    // introspection; the push below is what actually changes the audio.
    for (const auto& kv : slot.params) {
        heddle::Param* p = outParams.findByName(kv.first);
        if (p != nullptr)
            p->value = heddle::Param::clamp01(kv.second.atStart());
    }
    return setParams(slot.id, evalParams(slot.params, 0));
}

bool JuceBackend::setParams(const std::string& slotId,
                            const std::vector<std::pair<std::string, float>>& namedValues) {
    for (auto& slot : slots_) {
        if (slot.id != slotId || slot.instance == nullptr)
            continue;
        const auto& params = slot.instance->getParameters();
        for (const auto& kv : namedValues) {
            const std::string name = kv.first;
            const float value = heddle::Param::clamp01(kv.second);
            for (int i = 0; i < params.size(); ++i) {
                if (params[i]->getName(128).toStdString() != name)
                    continue;
                const_cast<juce::AudioProcessorParameter*>(params[i])
                    ->setValueNotifyingHost(value);
                break;
            }
            // Unknown names are skipped: they may belong to a different plugin
            // after a hot-swap, and are kept in the config for that case.
        }
        return true;
    }
    return false;  // slot not found
}

bool JuceBackend::loadSlot(const std::string& slotId, const std::string& path,
                           ParamSet& outParams, std::string* err) {
    outParams = ParamSet{};

    const juce::File file(juce::String(path.c_str()));
    // A VST3 plugin is a bundle *directory* (HeddleSmokePlugin.vst3/Contents/…);
    // a VST2 plugin is a bare file (.so / .dll / .fx). Accept either and let
    // the format manager below decide which — fileMightContainThisPluginType +
    // findAllTypesForFile handle the file-vs-bundle distinction. A bare
    // existsAsFile() would wrongly reject every VST3 bundle.
    if (!file.exists()) {
        if (err) *err = "plugin not found: " + path;
        return false;
    }

    juce::AudioPluginFormatManager mgr;
    mgr.addDefaultFormats();

    juce::AudioPluginFormat* format = nullptr;
    for (int i = 0; i < mgr.getNumFormats(); ++i) {
        auto* f = mgr.getFormat(i);
        if (f != nullptr && f->fileMightContainThisPluginType(file.getFullPathName())) {
            format = f;
            break;
        }
    }
    if (format == nullptr) {
        if (err) *err = "no plugin format can load: " + path;
        return false;
    }

    juce::OwnedArray<juce::PluginDescription> descs;
    format->findAllTypesForFile(descs, file.getFullPathName());
    if (descs.size() == 0) {
        if (err) *err = "no plugin types found in: " + path;
        return false;
    }

    const juce::PluginDescription& desc = *descs[0];
    juce::String errStr;
    auto instance =
        mgr.createPluginInstance(desc, 44100.0, 512, errStr);
    if (instance == nullptr) {
        if (err) *err = "failed to create plugin instance: " + errStr.toStdString();
        return false;
    }

    instance->prepareToPlay(44100.0, 512);

    outParams.pluginId = slotId;
    outParams.pluginName = instance->getName().toStdString();
    outParams.loadedPath = path;

    const auto* params = instance->getParameters().data();
    const int n = instance->getParameters().size();
    for (int i = 0; i < n; ++i)
        outParams.params.push_back(mapParam(params[i], static_cast<uint32_t>(i)));

    if (outParams.params.empty()) {
        if (err) *err = "plugin has no parameters: " + path;
        return false;
    }

    slots_.push_back({slotId, path, std::move(instance)});
    // 0.1.43: O(1) mirror-lookup index (see fillParamIndex). Hot-apply
    // recreates instances through this path, so every (re)load refreshes it.
    fillParamIndex(slots_.back().paramIndex_, slots_.back().instance.get());
    return true;
}

bool JuceBackend::setParam(const std::string& slotId, uint32_t id,
                           float normValue) {
    for (auto& slot : slots_) {
        if (slot.id != slotId || slot.instance == nullptr)
            continue;
        const auto& params = slot.instance->getParameters();
        for (int i = 0; i < params.size(); ++i) {
            const auto* hosted =
                dynamic_cast<const juce::HostedAudioProcessorParameter*>(params[i]);
            // 0.1.37: mirror mapParam's id computation EXACTLY (fallback =
            // the parameter INDEX, not 0) so the id the enumeration saved
            // into a sidecar is always the id this matches. Numeric VST3-id
            // plugins never reach the fallback; the alignment covers plugins
            // whose JUCE ids are non-numeric.
            const uint32_t pid = hosted != nullptr
                ? paramIdFromJuce(hosted->getParameterID(), (uint32_t) i)
                : (uint32_t) i;
            if (pid == id) {
                const_cast<juce::AudioProcessorParameter*>(params[i])
                    ->setValueNotifyingHost(normValue);
                return true;
            }
        }
        return false;  // slot found but param id unknown
    }
    return false;  // slot not found
}

int JuceBackend::process(const std::string& slotId, const float* in, float* out,
                         int channels, int frames) {
    // Flat-pointer form (render.cpp, smoke CLI): the caller lays out one
    // (width, frames) planar buffer and passes its channel 0 base pointer;
    // per-channel stride is exactly `frames`, so this just adapts to
    // per-channel pointers and delegates to processChannels().
    const float* inPtrs[8];
    float* outPtrs[8];
    for (int ch = 0; ch < channels && ch < 8; ++ch) {
        inPtrs[ch] = (in != nullptr) ? in + (size_t)ch * frames : nullptr;
        outPtrs[ch] = (out != nullptr) ? out + (size_t)ch * frames : nullptr;
    }
    return processChannels(slotId, inPtrs, outPtrs, channels, frames);
}

int JuceBackend::processChannels(const std::string& slotId, const float* const* in,
                                 float* const* out, int channels, int frames) {
    for (auto& slot : slots_) {
        if (slot.id != slotId || slot.instance == nullptr)
            continue;

        auto& inst = *slot.instance;
        const int inCh = std::max(1, inst.getTotalNumInputChannels());
        const int outCh = std::max(1, inst.getTotalNumOutputChannels());
        const int width = std::max(inCh, outCh);
        // Per-channel pointer variant: one process() per sub-block slice.
        // The caller supplies (possibly offset) channel pointers into the
        // planar work buffers, so this copy only spans `frames` samples per
        // channel -- the plugin sees exactly the slice being rendered.
        juce::AudioBuffer<float> buf(width, frames);
        for (int ch = 0; ch < inCh && ch < channels; ++ch) {
            if (in != nullptr && in[ch] != nullptr)
                std::memcpy(buf.getWritePointer(ch), in[ch],
                            (size_t)frames * sizeof(float));
            else
                buf.clear(ch, 0, frames);
        }
        for (int ch = std::max(inCh, channels); ch < width; ++ch)
            buf.clear(ch, 0, frames);

        // 00041: MIDI note feed. thread_local reuse: the header keeps JUCE
        // types forward-declared only (a MidiBuffer member is impossible
        // there), and thread_local preserves the no-allocation block path
        // after warm-up; safe under the single-audio-thread contract (the
        // host's audio callback / the CLIs' render thread are the only
        // callers). NO notes -> the buffer stays EMPTY -> byte-identical
        // legacy processBlock call for every existing chain.
        thread_local juce::MidiBuffer midi;
        midi.clear();
        consumeNoteFeed(slot, frames, midi);
        inst.processBlock(buf, midi);
        // TEMP 00041 debug (remove after diagnosis): throttled proof that
        // note events reach the plugin and what the plugin writes back.
        {
            static thread_local long dbgBlocks = 0;
            if (++dbgBlocks % 200 == 0) {
                double sq = 0.0;
                for (int ch = 0; ch < std::min(outCh, width); ++ch)
                    for (int i = 0; i < frames; ++i) {
                        double v = buf.getReadPointer(ch)[i];
                        sq += v * v;
                    }
                double rms = std::sqrt(sq / std::max(1, frames * std::min(outCh, width)));
                std::fprintf(stderr, "[00041dbg] slot=%s ev=%d bufRms=%.6f\n",
                             slot.id.c_str(), midi.getNumEvents(), rms);
            }
        }

        for (int ch = 0; ch < outCh && ch < channels; ++ch) {
            if (out != nullptr && out[ch] != nullptr)
                std::memcpy(out[ch], buf.getReadPointer(ch),
                            (size_t)frames * sizeof(float));
        }
        return frames;
    }
    return -1;
}

int JuceBackend::channelCount(const std::string& slotId, int fallback) const {
    for (const auto& slot : slots_) {
        if (slot.id == slotId && slot.instance != nullptr)
            return std::max(1, slot.instance->getTotalNumOutputChannels());
    }
    return fallback;
}

// ---- 00041: MIDI note feed -------------------------------------------------
// Command side: MESSAGE thread (the host's OSC handlers). Payload writes are
// relaxed; the flag each consumer polls (latchKey for the latch, trigSeq for
// a trig) carries the release so the audio thread's acquire load orders the
// payload reads behind it.
bool JuceBackend::noteOn(const std::string& slotId, int key, int vel) {
    if (key < 0 || key > 127) return false;
    for (auto& slot : slots_) {
        if (slot.id != slotId || slot.instance == nullptr) continue;
        slot.notes.latchVel.store(juce::jlimit(1, 127, vel),
                                  std::memory_order_relaxed);
        slot.notes.latchKey.store(key, std::memory_order_release);
        return true;
    }
    return false;
}

bool JuceBackend::noteOff(const std::string& slotId, int key) {
    (void) key;  // v1: one latched note per slot -- any key (or <0 = all)
                 // clears it; per-key tracking is multi-slot-channel v2.
    for (auto& slot : slots_) {
        if (slot.id != slotId || slot.instance == nullptr) continue;
        slot.notes.latchKey.store(-1, std::memory_order_release);
        return true;
    }
    return false;
}

bool JuceBackend::noteTrig(const std::string& slotId, int key, int vel,
                           int durMs) {
    if (key < 0 || key > 127 || durMs < 0) return false;
    for (auto& slot : slots_) {
        if (slot.id != slotId || slot.instance == nullptr) continue;
        slot.notes.trigVel.store(juce::jlimit(1, 127, vel),
                                 std::memory_order_relaxed);
        slot.notes.trigKey.store(key, std::memory_order_relaxed);
        std::int64_t durSamples = 0;
        if (durMs > 0)
            durSamples = (std::int64_t)(durMs * noteSampleRate_ / 1000.0);
        slot.notes.trigDurSamples.store(durSamples, std::memory_order_relaxed);
        slot.notes.trigSeq.fetch_add(1, std::memory_order_release);
        return true;
    }
    return false;
}

// Audio-thread side: consume one block of the slot's note state and append
// the events to `midi` (offsets are samples within THIS block). Latched
// notes transition at block boundaries (v1 granularity; a mid-block notoff
// lands at the next boundary -- <= one block of late release). Trig
// one-shots: note-on at the block where the request is seen, note-off at
// the deadline (may span blocks; a re-trigger cuts the previous one-shot).
void JuceBackend::consumeNoteFeed(Slot& slot, int frames,
                                  juce::MidiBuffer& midi) {
    auto& st = slot.notePlay;
    const std::int64_t blockStart = st.clock;
    st.clock += frames;
    const std::int64_t blockEnd = st.clock;  // exclusive

    // 1) Latched note transitions.
    const int lk = slot.notes.latchKey.load(std::memory_order_acquire);
    if (lk >= 0 && !st.latchSounding) {
        const int vel = slot.notes.latchVel.load(std::memory_order_relaxed);
        midi.addEvent(juce::MidiMessage::noteOn(
                          0, (juce::uint8) lk, (float) vel / 127.f),
                      0);
        st.latchSounding = true;
        st.latchSoundingKey = lk;
    } else if (lk < 0 && st.latchSounding) {
        midi.addEvent(juce::MidiMessage::noteOff(
                          0, (juce::uint8) st.latchSoundingKey),
                      0);
        st.latchSounding = false;
        st.latchSoundingKey = -1;
    }

    // 2) Trig one-shots: pick up a new request (trigSeq is the release flag;
    //    payload reads are ordered behind the acquire load).
    const unsigned ts = slot.notes.trigSeq.load(std::memory_order_acquire);
    if ((int) ts != st.seenTrigSeq) {
        st.seenTrigSeq = (int) ts;
        if (st.pendStarted && st.pendKey >= 0)
            // Retrigger: cut the previous one-shot at this block start
            // (note-off before the new note-on at the same offset).
            midi.addEvent(juce::MidiMessage::noteOff(
                              0, (juce::uint8) st.pendKey),
                          0);
        st.pendKey = slot.notes.trigKey.load(std::memory_order_relaxed);
        st.pendVel = slot.notes.trigVel.load(std::memory_order_relaxed);
        const std::int64_t dur =
            slot.notes.trigDurSamples.load(std::memory_order_relaxed);
        st.pendOffFrame = blockStart + (dur > 0 ? dur : 0);
        st.pendStarted = false;
    }
    if (st.pendKey >= 0) {
        if (!st.pendStarted) {
            midi.addEvent(juce::MidiMessage::noteOn(
                              0, (juce::uint8) st.pendKey,
                              (float) st.pendVel / 127.f),
                          0);
            st.pendStarted = true;
        }
        if (st.pendOffFrame < blockEnd) {
            const int off = (int) juce::jlimit<std::int64_t>(
                0, frames, st.pendOffFrame - blockStart);
            midi.addEvent(juce::MidiMessage::noteOff(
                              0, (juce::uint8) st.pendKey),
                          off);
            st.pendKey = -1;
            st.pendStarted = false;
            st.pendOffFrame = -1;
        }
    }
}

// Out-of-line Slot raw teardown: needs the complete Steinberg::Vst::IAudioProcessor
// type (only forward-declared in the header).
JuceBackend::Slot::~Slot() { releaseRaw(); }
// Out-of-line 3-arg ctor: the body touches the unique_ptr<AudioPluginInstance>
// member, which requires the complete JUCE type; an inline body would be
// instantiated in every TU that includes JuceBackend.hpp (smoke.cpp et al.),
// where MSVC 14.51 (CI) hard-errors on the incomplete type.
JuceBackend::Slot::Slot(const std::string& i, const std::string& p,
                        std::unique_ptr<juce::AudioPluginInstance> inst)
    : id(i), path(p), instance(std::move(inst)) {}
JuceBackend::Slot::Slot(Slot&& other) noexcept
    : id(std::move(other.id)),
      path(std::move(other.path)),
      instance(std::move(other.instance)),
      audioProcessor_(other.audioProcessor_),
      editController_(other.editController_),
      editControllerOwned_(other.editControllerOwned_),
      ctrlSource_(other.ctrlSource_),
      rawInCh(other.rawInCh),
      rawOutCh(other.rawOutCh),
      paramIndex_(std::move(other.paramIndex_)) {
    other.audioProcessor_ = nullptr;  // moved-from holds no COM reference
    other.editController_ = nullptr;
    other.editControllerOwned_ = false;
    other.ctrlSource_ = 0;
    other.rawInCh = 1;
    other.rawOutCh = 1;
    // 00041: note-feed state transfers value-wise (atomics are never shared;
    // moves happen while the audio side is quiesced -- hot apply).
    notes.latchKey.store(other.notes.latchKey.load(std::memory_order_relaxed));
    notes.latchVel.store(other.notes.latchVel.load(std::memory_order_relaxed));
    notes.trigSeq.store(other.notes.trigSeq.load(std::memory_order_relaxed));
    notes.trigKey.store(other.notes.trigKey.load(std::memory_order_relaxed));
    notes.trigVel.store(other.notes.trigVel.load(std::memory_order_relaxed));
    notes.trigDurSamples.store(other.notes.trigDurSamples.load(std::memory_order_relaxed));
    notePlay = other.notePlay;
}
JuceBackend::Slot& JuceBackend::Slot::operator=(Slot&& other) noexcept {
    if (this != &other) {
        releaseRaw();
        id          = std::move(other.id);
        path        = std::move(other.path);
        instance    = std::move(other.instance);
        audioProcessor_ = other.audioProcessor_;
        editController_   = other.editController_;
        editControllerOwned_ = other.editControllerOwned_;
        ctrlSource_         = other.ctrlSource_;
        rawInCh           = other.rawInCh;
        rawOutCh          = other.rawOutCh;
        paramIndex_       = std::move(other.paramIndex_);
        other.audioProcessor_ = nullptr;
        other.editController_ = nullptr;
        other.editControllerOwned_ = false;
        other.ctrlSource_ = 0;
        other.rawInCh = 1;
        other.rawOutCh = 1;
        // 00041: note-feed state transfers value-wise (see move ctor).
        notes.latchKey.store(other.notes.latchKey.load(std::memory_order_relaxed));
        notes.latchVel.store(other.notes.latchVel.load(std::memory_order_relaxed));
        notes.trigSeq.store(other.notes.trigSeq.load(std::memory_order_relaxed));
        notes.trigKey.store(other.notes.trigKey.load(std::memory_order_relaxed));
        notes.trigVel.store(other.notes.trigVel.load(std::memory_order_relaxed));
        notes.trigDurSamples.store(other.notes.trigDurSamples.load(std::memory_order_relaxed));
        notePlay = other.notePlay;
    }
    return *this;
}
void JuceBackend::Slot::releaseRaw() {
    if (audioProcessor_ != nullptr) {
        audioProcessor_->release();
        audioProcessor_ = nullptr;
    }
    if (editController_ != nullptr && editControllerOwned_) {
        editController_->release();   // 0.1.42: only OWNED (QI) refs; the
        }                             // accessor path is borrowed (JUCE owns)
    editController_ = nullptr;
    editControllerOwned_ = false;
    ctrlSource_ = 0;
}

int JuceBackend::slotControllerSource(const std::string& slotId) const {
    for (const auto& slot : slots_) {
        if (slot.id == slotId)
            return slot.ctrlSource_;
    }
    return 0;
}

void JuceBackend::noteParamDisplay(const std::string& slotId, uint32_t paramId, float norm) {
    // Message thread only. Latest-value-wins: a burst of sets for one param
    // keeps only the last target pending until its adaptive window
    // (dispWindowSec_, 00039: 4-20 Hz) elapses.
    auto& p = dispPending_[std::make_pair(slotId, paramId)];
    p.v = norm;
    p.dirty = true;
}

void JuceBackend::flushParamDisplays() {
    if (dispPending_.empty())
        return;
    const double t0 = std::chrono::duration<double>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    int fails = 0;
    size_t dirtyCount = 0;
    for (auto& kv : dispPending_) {
        auto& p = kv.second;
        if (p.dirty) ++dirtyCount;
        if (!p.dirty || t0 < p.nextAllowed)
            continue;
        if (relayParamDisplay(kv.first.first, kv.first.second, p.v))
            p.dirty = false;
        else
            ++fails;
        // Rate-limit BOTH outcomes: a failed relay (controller not live yet
        // - resolveRaw runs inside the audio start, and restore values are
        // noted before that) stays pending and retries in the same window,
        // so nothing is ever silently dropped.
        p.nextAllowed = t0 + dispWindowSec_;   // 00039: adaptive cadence
    }
    const double now = std::chrono::duration<double>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    dispCostSum_ += (now - t0) * 1000.0;
    ++dispFlushCalls_;
    dispFails_ += fails;
    // 00039: 1 s eval tick - the throughput gate for the cadence ladder.
    if (now - dispLastEval_ >= 1.0) {
        const double avgCost = dispFlushCalls_ > 0
                ? dispCostSum_ / static_cast<double>(dispFlushCalls_) : 0.0;
        const bool healthy = (dispFails_ == 0) && (avgCost < 1.0)
                          && (dirtyCount <= dispDirtyLast_);
        const double old = dispWindowSec_;
        if (healthy) {
            if (++dispGoodRuns_ >= 2 && dispWindowSec_ > 0.05) {
                dispWindowSec_ = (dispWindowSec_ > 0.10) ? 0.10 : 0.05;
                dispGoodRuns_ = 0;
            }
        } else {
            dispGoodRuns_ = 0;
            dispWindowSec_ = 0.25;   // immediate fallback to 4 Hz
        }
        if (dispWindowSec_ != old) {
            std::printf("heddle: display cadence -> %.0f Hz (avgFlushCost=%.2f ms, fails=%d, dirty=%zu)\n",
                        1.0 / dispWindowSec_, avgCost, dispFails_, dirtyCount);
            std::fflush(stdout);
        }
        dispDirtyLast_ = dirtyCount;
        dispCostSum_ = 0.0;
        dispFlushCalls_ = 0;
        dispFails_ = 0;
        dispLastEval_ = now;
    }
    // Entries stay (dirty=false) - the next note re-arms them. The FINAL
    // value of every stream is always pending somewhere -> always delivered.
}

bool JuceBackend::slotHasController(const std::string& slotId) const {
    for (const auto& slot : slots_) {
        if (slot.id == slotId)
            return slot.editController_ != nullptr;
    }
    return false;
}

bool JuceBackend::relayParamDisplay(const std::string& slotId, uint32_t paramId, float norm) {
    for (auto& slot : slots_) {
        if (slot.id != slotId)
            continue;
        if (slot.editController_ == nullptr && slot.instance != nullptr) {
            // 0.1.42 lazy retry: the controller appears with initialise();
            // resolveRaw normally already has it, but a slot resolved around
            // an unusual init order gets its chance here (message thread).
            slot.editController_ = heddleGetVst3EditController(slot.instance.get());
            if (slot.editController_ != nullptr && slot.ctrlSource_ == 0)
                slot.ctrlSource_ = 2;
        }
        if (slot.editController_ == nullptr)
            return false;
        // Message thread only - see the header. setParamNormalized updates
        // the controller store (what the plugin GUI reads); per spec the
        // controller must NOT echo it back, so there is no feedback loop
        // with the queue path (which already carries the value to the DSP).
        const auto r = slot.editController_->setParamNormalized(paramId,
                                                                (double)norm);
        if (r == Steinberg::kResultOk) {
            g_dispRelay.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        return false;
    }
    return false;
}

bool JuceBackend::hasRawProcessor(const std::string& slotId) const {
    for (const auto& slot : slots_) {
        if (slot.id == slotId)
            return slot.audioProcessor_ != nullptr;
    }
    return false;
}

void JuceBackend::resolveRaw() {
    // Message thread, after prepareToPlay: the VST3 instance is fully created
    // and its ExtensionsVisitor answers visitVST3Client. Re-resolve every slot
    // (releases any stale reference from a previous setProcessSpec/hot-apply).
    for (auto& slot : slots_) {
        slot.releaseRaw();
        if (slot.instance == nullptr)
            continue;
        slot.audioProcessor_ = rawAudioProcessorOf(*slot.instance);
        if (slot.audioProcessor_ != nullptr) {
            slot.rawInCh  = std::max(1, slot.instance->getTotalNumInputChannels());
            slot.rawOutCh = std::max(1, slot.instance->getTotalNumOutputChannels());
            // 0.1.41: QI for the edit controller (the DISPLAY path). JUCE's own
            // fetchController tries the component QI first and only
            // factory-creates a separate controller on null; we mirror that
            // order. Null here = separate-controller plugin -> the relay is a
            // no-op and host_main logs QI=none per slot at startup.
            Steinberg::Vst::IEditController* ctrl = nullptr;
            const auto rc = slot.audioProcessor_->queryInterface(
                Steinberg::Vst::IEditController::iid,
                reinterpret_cast<void**>(&ctrl));
            if (rc == Steinberg::kResultOk) {
                slot.editController_ = ctrl;   // unified: OWNED QI reference
                slot.ctrlSource_ = 1;
            } else {
                // 0.1.42: separate-controller plugin (field verdict 2026-12-15:
                // FabFilter AND Melda both QI=none). JUCE created its own
                // controller in initialise(); the patched accessor hands us the
                // SAME instance the editor is bound to. BORROWED - JUCE owns it.
                slot.editController_ = heddleGetVst3EditController(slot.instance.get());
                slot.ctrlSource_ = (slot.editController_ != nullptr) ? 2 : 0;
            }
        }
        // 0.1.43: rebuild the O(1) mirror-lookup index on every
        // (re-)resolution (the setProcessSpec path).
        fillParamIndex(slot.paramIndex_, slot.instance.get());
    }
}

int JuceBackend::rawProcess(const std::string& slotId, float** in,
                            float** out, int channels, int frames,
                            void* rawParamChanges) {
    for (const auto& slot : slots_) {
        if (slot.id != slotId)
            continue;
        if (slot.audioProcessor_ == nullptr)
            return -1;  // not a VST3 (or not resolved) -> caller falls back

        // rawv::rawProcess (RawVst3.hpp) builds the two AudioBusBuffers, a
        // single-bus realtime ProcessData, and hands `rawParamChanges` as
        // inputParameterChanges (nullptr when no param is active). The plugin
        // learned sample rate / block size from prepareToPlay. Buffers are
        // sized to the plugin's real bus widths so an in-place plugin reads
        // and writes every channel and nothing past them. `channels` is the
        // host's work-buffer width (== min bus width by construction).
        (void) channels;
        heddle::rawv::RawParamChanges* changes =
            static_cast<heddle::rawv::RawParamChanges*>(rawParamChanges);
        // 0.1.35: the sample rate now feeds ProcessContext.sampleRate
        // ("always valid" per the SDK) -- the null-context call was the
        // FabFilter parameter-automation break.
        const double sr = slot.instance
                              ? slot.instance->getSampleRate() : 0.0;
        heddle::rawv::OutputCollector outChanges;   // 0.1.39
        const auto r = heddle::rawv::rawProcess(
            slot.audioProcessor_,
            sr > 0.0 ? (uint32_t) sr : 0u,
            (uint32_t) frames,
            in,
            (uint32_t) slot.rawInCh,
            out,
            (uint32_t) slot.rawOutCh,
            changes,
            rawFrames_,
            &outChanges);
        rawFrames_ += frames;
        if (r == Steinberg::kResultOk) {
            // 0.1.39: relay the plugin's reported parameter changes (the
            // VST3 processor->host channel; JUCE's own wrapper does the same
            // via outputParameterChanges->forEach). This refreshes the
            // host-side parameter mirrors, so paramValue readback -- and the
            // values sidecar built from it -- see the plugin's ACTUAL state
            // instead of load-time values. Audio-thread-only, no locks:
            // JUCE's own processAudio sends these listener messages from the
            // audio thread too. Cost is proportional to reported changes
            // (a static EQ reports nothing -> no-op); g_relay makes it
            // visible in CPU-STATS.
            outChanges.forEach([&] (uint32_t pid, float v) {
                g_relay.fetch_add(1, std::memory_order_relaxed);
                for (auto& s2 : slots_) {
                    if (s2.id != slotId || s2.instance == nullptr) continue;
                    const auto& plist = s2.instance->getParameters();
                    for (int i = 0; i < plist.size(); ++i) {
                        const auto* hosted =
                            dynamic_cast<const juce::HostedAudioProcessorParameter*>(
                                plist[i]);
                        const uint32_t qid = hosted != nullptr
                            ? paramIdFromJuce(hosted->getParameterID(),
                                              (uint32_t) i)
                            : (uint32_t) i;
                        if (qid == pid) {
                            const float cv = heddle::Param::clamp01(v);
                            const_cast<juce::AudioProcessorParameter*>(plist[i])
                                ->setValueNotifyingHost(cv);
                            break;
                        }
                    }
                    break;   // slot processed (found or not)
                }
            });
        }
        return (r == Steinberg::kResultOk) ? frames : -1;
    }
    return -1;
}

int JuceBackend::busWidth() const {
    int width = 1;
    for (const auto& slot : slots_) {
        if (slot.instance == nullptr)
            continue;
        width = std::max(width, slot.instance->getTotalNumInputChannels());
        width = std::max(width, slot.instance->getTotalNumOutputChannels());
    }
    return width;
}

void JuceBackend::setProcessSpec(double sampleRate, int samplesPerBlock) {
    // 00041: trig duration -> sample conversion source (message thread;
    // noteTrig reads it on the same thread).
    noteSampleRate_ = sampleRate;
    for (auto& slot : slots_)
        if (slot.instance != nullptr)
            slot.instance->prepareToPlay(sampleRate, samplesPerBlock);
    // Now that every VST3 instance is prepared (setupProcessing issued), the
    // ExtensionsVisitor answers visitVST3Client -- resolve the raw
    // IAudioProcessor pointers the in-block curve path (curve_resolution==0)
    // uses. Message thread only; the audio thread reads them as plain pointers.
    resolveRaw();
}

int JuceBackend::numLoadedSlots() const {
    return static_cast<int>(slots_.size());
}

// 0.1.43: O(1) param-id -> parameter-pointer index for the mirror-polling
// hot path. refreshModel queries EVERY param every tick; the old linear
// scan with a dynamic_cast per param was O(n^2) per pass -- field-measured
// 72-86% of the message thread on a 676-param chain (2026-12-15). Rebuilt
// at slot creation AND in resolveRaw, so every (re)load path refreshes it.
// The pointers are owned by the instance and die with the slot. Id logic
// mirrors the old paramValue exactly (0.1.37 mapParam space).
static void fillParamIndex(
    std::unordered_map<uint32_t, juce::AudioProcessorParameter*>& idx,
    juce::AudioPluginInstance* inst) {
    idx.clear();
    if (inst == nullptr)
        return;
    const auto pl = inst->getParameters();
    const auto* params = pl.data();
    for (int i = 0; i < pl.size(); ++i) {
        const auto* hosted =
            dynamic_cast<const juce::HostedAudioProcessorParameter*>(params[i]);
        const uint32_t pid = hosted != nullptr
            ? paramIdFromJuce(hosted->getParameterID(), (uint32_t) i)
            : (uint32_t) i;
        idx.emplace(pid, params[i]);
    }
}

float JuceBackend::paramValue(const std::string& slotId, uint32_t id) const {
    for (const auto& slot : slots_) {
        if (slot.id != slotId || slot.instance == nullptr)
            continue;
        // 0.1.43: O(1) index (see fillParamIndex). Empty before the first
        // resolveRaw/creation -> -1 (callers skip; audio hasn't started).
        const auto it = slot.paramIndex_.find(id);
        if (it == slot.paramIndex_.end() || it->second == nullptr)
            return -1.f;  // slot found but param id unknown
        return it->second->getValue();
    }
    return -1.f;  // slot not found
}

std::string JuceBackend::paramText(const std::string& slotId, uint32_t id,
                                   float norm) const {
    for (const auto& slot : slots_) {
        if (slot.id != slotId || slot.instance == nullptr)
            continue;
        // Same O(1) index as paramValue (fillParamIndex at creation).
        const auto it = slot.paramIndex_.find(id);
        if (it == slot.paramIndex_.end() || it->second == nullptr)
            return std::string();  // slot found but param id unknown
        // JUCE getText takes the NORMALIZED value; for a hosted VST3 param
        // this is the plugin's own getParamStringByValue (VST3Parameter),
        // so e.g. "1.25 kHz" / "+3.5 dB" come from the plugin itself.
        return it->second->getText(norm, 128).toStdString();
    }
    return std::string();  // slot not found
}

juce::AudioProcessor* JuceBackend::processorFor(const std::string& slotId) const {
    for (const auto& s : slots_)
        if (s.id == slotId && s.instance)
            return s.instance.get();   // AudioPluginInstance IS-A AudioProcessor
    return nullptr;
}

}  // namespace heddle
