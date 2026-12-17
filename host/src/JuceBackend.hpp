#pragma once

#include <memory>
#include <atomic>      // 00041: note-feed command atomics
#include <cstdint>   // 0.1.35: std::int64_t member
#include <map>       // 0.1.42: dispPending_
#include <unordered_map> // 0.1.43: paramIndex_
#include <utility>   // 0.1.42: std::pair keys
#include <string>
#include <vector>

#include "heddle/chain.hpp"
#include "heddle/param.hpp"

namespace juce {
class AudioPluginInstance;
class AudioProcessorParameter;
class AudioProcessor;
class MidiBuffer;   // 00041: consumeNoteFeed parameter (complete type only in the .cpp)
}

namespace Steinberg {
namespace Vst {
class IAudioProcessor;
class IEditController;
}
}

namespace heddle {

// JUCE-backed implementation of heddle::IPluginBackend.
//
// Loads VST3 plugin instances (the only format enabled in this build —
// see JUCE_PLUGINHOST_VST3) and maps their parameter surface onto the
// platform-agnostic heddle::Param / heddle::ParamSet model. Normalized
// 0..1 space is used everywhere, matching the core library.
//
// All JUCE calls here happen on the calling thread, which main() makes
// the JUCE message thread via juce::initialiseJuce_GUI().
class JuceBackend : public IPluginBackend {
public:
    JuceBackend();
    ~JuceBackend() override;

    // IPluginBackend
    bool load(const SlotConfig& slot, ParamSet& outParams) override;
    bool setParams(const std::string& slotId,
                   const std::vector<std::pair<std::string, float>>& namedValues) override;
    bool setParam(const std::string& slotId, uint32_t id, float normValue) override;

    // Load a plugin by file path (convenience for the smoke CLI / tests).
    // Populates outParams with the full param surface; returns false (and
    // fills err) if the plugin could not be loaded or has no parameters.
    bool loadSlot(const std::string& slotId, const std::string& path,
                  ParamSet& outParams, std::string* err = nullptr);

    // Push one block through the slot's plugin.
    //   in:  input, float32, interleaved, [channel][frame]
    //   out: output, float32, interleaved, [channel][frame]
    // Returns the number of frames processed, or -1 on error.
    int process(const std::string& slotId, const float* in, float* out,
                int channels, int frames);

    // Push `frames` samples through the slot's plugin from EXPLICIT per-channel
    // pointers (in[ch] / out[ch] each point at `frames` contiguous samples of
    // channel ch). This is the form the in-block curve scheduler uses: the
    // host's planar work buffers have channel-stride == full block size, so a
    // sub-block read cannot use the flat `in + ch*frames` stride that process()
    // assumes — the caller hands in the true per-channel pointers instead.
    // Returns the number of frames processed, or -1 on error.
    int processChannels(const std::string& slotId, const float* const* in,
                        float* const* out, int channels, int frames);

    // ---- 00041: MIDI note feed (optimization-time injection) ---------------
    // Per-slot note state written on the MESSAGE thread (the host's OSC
    // /chain/<slot>/{note,notoff,trig} commands), consumed on the AUDIO
    // thread inside processChannels()/process(): a latched note sounds from
    // noteOn until noteOff; a trig one-shot auto note-offs after durMs.
    // v1 scope: MIDI channel 0, one latched + one pending trig per slot,
    // single channel. NO notes -> the block's MidiBuffer stays EMPTY ->
    // byte-identical behavior for every existing chain (hard requirement).
    // All hand-off state is lock-free atomics; the block path reuses a
    // thread-local MidiBuffer (no allocations after warm-up). The raw
    // in-block VST3 path (rawProcess) does NOT carry notes in v1 -- note
    // feeding targets the JUCE processBlock path (fast path + CLI renderers).
    // Returns false when the slot is unknown / not loaded.
    bool noteOn(const std::string& slotId, int key, int vel);
    bool noteOff(const std::string& slotId, int key);  // key < 0 = all
    bool noteTrig(const std::string& slotId, int key, int vel, int durMs);

    // Re-prepare every loaded slot for the given offline process spec. loadSlot
    // prepares instances at a default rate (44100/512) so they exist before the
    // renderer knows the input file's sample rate; the renderer calls this once
    // it has read the file, so processing runs at the file's true rate/block.
    void setProcessSpec(double sampleRate, int samplesPerBlock);

    // Largest bus width (max of input and output channel count) across all
    // loaded slots, at least 1. The renderer sizes its shared processing buffer
    // to this so no slot — wider on either the input or output side — can
    // read/write past the buffer.
    int busWidth() const;

    // Number of output channels of the slot's plugin (totalNumOutputChannels).
    // The input channel count is returned if the slot is not loaded.
    int channelCount(const std::string& slotId, int fallback) const;

    // ---- Raw VST3 in-block curve path (curve_resolution == 0) ---------------
    // The JUCE host wrapper latches ONE (param, value, offset-0) point per
    // process() call, so a smooth in-block curve cannot be expressed through
    // JUCE's processBlock. The VST3 host API, however, allows a full multi-point
    // IParameterChanges per block and the plugin is expected to interpolate
    // between queue points per-sample. When the plugin is a VST3 we can reach
    // its raw Vst::IAudioProcessor (via the JUCE ExtensionsVisitor) and drive
    // process() directly with a two-point queue (start @ offset 0, end @
    // offset S-1) -- one call per block. This is the DEFAULT in-block path.
    //
    // The raw pointer is resolved once on the message thread by resolveRaw()
    // (called from setProcessSpec after prepareToPlay, when the VST3 instance
    // is fully created). rawProcess()/hasRawProcessor() are then pure readers,
    // safe to call from the audio thread. A non-VST3 slot resolves to nullptr
    // and the caller falls back to the JUCE processBlock path (processChannels
    // with curveSubstep_).
    //
    // rawProcess() returns the number of frames processed, or -1 if the slot
    // has no raw IAudioProcessor (non-VST3) -- the caller falls back. in/out
    // are per-channel pointers each pointing at `frames` samples of channel ch
    // (the work buffers' channel stride is the full block size, so the caller
    // passes true per-channel pointers, as processChannels does). `changes`
    // is the block's RawParamChanges (2-point queue per active param), or
    // nullptr when no param is active this block. The plugin learns the sample
    // rate / block size from prepareToPlay (already issued), so this call
    // carries no rate (the SDK's ProcessData has no sample-rate field).
    int rawProcess(const std::string& slotId,
                   float** in, float** out,
                   int channels, int frames,
                   void* rawParamChanges);

    // True if the slot's plugin is a VST3 with a resolvable raw IAudioProcessor
    // (the in-block raw path is available). Pure read of a message-thread-resolved
    // pointer, safe from the audio thread.
    bool hasRawProcessor(const std::string& slotId) const;
    // 0.1.41: host->display relay. MESSAGE THREAD ONLY (controller calls
    // belong to the GUI-thread family; scheduleCurveSet/restoreSavedValues/
    // refreshModel all run there). Pushes the normalized value into the
    // plugin's edit-controller store so the plugin's own GUI reflects
    // host-originated sets. True when the controller accepted it.
    bool relayParamDisplay(const std::string& slotId, uint32_t paramId, float norm);
    bool slotHasController(const std::string& slotId) const;
    // 0.1.42: how the controller was reached: 0=none, 1=component QI
    // (unified), 2=JUCE accessor (separate controller). Startup log.
    int slotControllerSource(const std::string& slotId) const;
    // 0.1.42: THROTTLED display relay. noteParamDisplay records the latest
    // target per (slot,param); flushParamDisplays (message thread, host
    // timer) sends at most one controller update per parameter per 250 ms
    // (~4 Hz, user-specified) and always delivers the FINAL value once the
    // stream goes quiet. A 60 Hz fader wiggle must not hammer the plugin's
    // GUI at block rate.
    void noteParamDisplay(const std::string& slotId, uint32_t paramId, float norm);
    void flushParamDisplays();

    // Resolve every slot's raw Vst::IAudioProcessor (VST3 only). Message thread.
    void resolveRaw();

    int numLoadedSlots() const;

    // 0.1.31 (task 00028): the slot's native JUCE processor, so the host can
    // open the plugin's OWN editor window (double-click in the rack ->
    // /heddle/ui). Message thread only. nullptr when the slot is unknown or
    // not loaded.
    juce::AudioProcessor* processorFor(const std::string& slotId) const;

    // Read the live (normalized 0..1) value of a plugin parameter by model
    // param id, so the host can detect plugin-internal changes (automation,
    // an injected Bypass, an in-plugin editor change) that this backend does
    // not surface as host-change events. Returns -1 if the slot or param is
    // not found. Safe to call from the message thread: JUCE parameters are
    // thread-safe for reads.
    float paramValue(const std::string& slotId, uint32_t id) const;

    // 00033 P3: the plugin's OWN value string for a param at a normalized
    // value (VST3 getParamStringByValue / JUCE getText - e.g. "1.25 kHz",
    // "+3.5 dB"). The match apply path calibrates physical ranges through
    // this: a hosted VST3 parameter surface carries no raw min/max, so the
    // plugin's text conversion is the only plugin-agnostic source of truth.
    // Message thread only. Empty when the slot/param is unknown or the
    // plugin provides no text.
    std::string paramText(const std::string& slotId, uint32_t id,
                          float norm) const;

private:
    struct Slot {
        std::string id;
        std::string path;
        std::unique_ptr<juce::AudioPluginInstance> instance;
        // Raw VST3 accessors for the in-block curve path (curve_resolution==0).
        // audioProcessor_ is the plugin's own IAudioProcessor, reached through
        // JUCE's ExtensionsVisitor (getIComponentPtr()->queryInterface). We own
        // one COM reference (addRef'd on retrieval) and release it in releaseRaw().
        Steinberg::Vst::IAudioProcessor* audioProcessor_ = nullptr;
        // 0.1.41: the DISPLAY path. The process queue feeds the DSP; the
        // plugin's GUI reads the edit-controller store, which queue
        // application does not sync (field-verified: fresh editors read
        // stale values). setParamNormalized is the spec'd host->GUI lever
        // ("update the according GUI element(s) only!" - no echo back, so
        // no loop with the queue path). Reached by component QI when the
        // plugin is unified (OWNED reference); otherwise - the field verdict
        // for FabFilter AND Melda: QI=none - by the JUCE accessor in
        // 0.1.42 (BORROWED: JUCE owns the reference). ctrlSource_ logs which
        // path won; releaseRaw() releases only owned references.
        Steinberg::Vst::IEditController* editController_ = nullptr;
        bool editControllerOwned_ = false;
        int ctrlSource_ = 0;   // 0=none, 1=component QI (unified), 2=JUCE accessor
        // Bus channel counts (the plugin's real input/output width) at the time
        // the raw accessor was resolved; rawProcess sizes the two
        // AudioBusBuffers to these so an in-place plugin reads/writes every
        // channel and nothing past them.
        int rawInCh = 1;
        int rawOutCh = 1;
        // 0.1.43: O(1) param-id -> parameter-pointer index for the mirror
        // polling hot path (fillParamIndex at creation + resolveRaw). The
        // pointers are owned by the instance and die with the slot.
        std::unordered_map<uint32_t, juce::AudioProcessorParameter*> paramIndex_;
        // 00041: MIDI note feed. NoteFeed = MESSAGE-thread writes / AUDIO-thread
        // reads (lock-free; trigSeq is the release flag for the trig payload).
        // NotePlay = AUDIO-thread-only playback bookkeeping (processChannels is
        // its sole owner; the slot's move ctor/assign transfer it as-is --
        // moves happen while the audio side is quiesced).
        struct NoteFeed {
            std::atomic<int> latchKey{-1};        // -1 = no latched note
            std::atomic<int> latchVel{100};       // 1..127
            std::atomic<unsigned> trigSeq{0};     // bumped per trig request
            std::atomic<int> trigKey{-1};
            std::atomic<int> trigVel{100};
            std::atomic<std::int64_t> trigDurSamples{0};  // durMs * rate (OSC thread)
        } notes;
        struct NotePlay {
            int seenTrigSeq = 0;                  // last trigSeq consumed
            int pendKey = -1;                     // trig awaiting/holding note-on
            int pendVel = 100;
            std::int64_t pendOffFrame = -1;       // absolute frame of its note-off
            bool pendStarted = false;             // note-on already injected
            bool latchSounding = false;           // latched note currently on
            int latchSoundingKey = -1;
            std::int64_t clock = 0;               // frames consumed by this slot
        } notePlay;
        // Defined in JuceBackend.cpp: release() needs the complete
        // Steinberg::Vst::IAudioProcessor type, but the header only forward-
        // declares it (to keep including JuceBackend.hpp cheap for the CLIs).
        void releaseRaw();
        Slot() = default;
        // Defined in JuceBackend.cpp: the body instantiates the
        // unique_ptr<juce::AudioPluginInstance> member, which needs the
        // COMPLETE JUCE type (forward-declared only in this header). An
        // inline definition gets instantiated in every including TU
        // (smoke.cpp / host_main.cpp / render.cpp) — MSVC 14.51 (CI's
        // VS 2026 image) hard-errors with C2027/C2338 "can't delete an
        // incomplete type" there, where older MSVC was lenient.
        Slot(const std::string& i, const std::string& p,
             std::unique_ptr<juce::AudioPluginInstance> inst);
        // The user-declared ~Slot() suppresses the implicit move ctor/assign;
        // declare them explicitly (defined in JuceBackend.cpp) so slots_
        // (std::vector<Slot>) can reallocate. Moving transfers the unique_ptr
        // and the borrowed audioProcessor_ pointer as-is.
        Slot(Slot&&) noexcept;
        Slot& operator=(Slot&&) noexcept;
        ~Slot();
        Slot(const Slot&) = delete;
        Slot& operator=(const Slot&) = delete;
    };

    std::vector<Slot> slots_;
    // 00041: consume one block of the slot's note-feed state and append the
    // resulting events to `midi`. AUDIO THREAD ONLY; sole caller is
    // processChannels (the flat process() form delegates there). No notes ->
    // nothing appended (the caller's buffer stays empty = legacy behavior).
    void consumeNoteFeed(Slot& slot, int frames, juce::MidiBuffer& midi);
    // 0.1.42: pending display relays (message thread only -
    // note from scheduleCurveSet/restore, flush from the host timer).
    struct DispPend { float v = 0.f; bool dirty = false; double nextAllowed = 0.0; };
    std::map<std::pair<std::string, uint32_t>, DispPend> dispPending_;
    // 00039: ADAPTIVE display cadence (0.1.43 fixed 4 Hz -> throughput-gated
    // up to 20 Hz; user field verdict: "4hz visual update is way too low,
    // looks like slideshow and is unusable"). Ladder {0.25, 0.10, 0.05} s;
    // 1 s eval tick inside flushParamDisplays: healthy = no relay failures,
    // avg flush cost < 1 ms, no dirty-backlog growth; two consecutive
    // healthy evals step up one rung, ANY degradation drops straight to
    // 0.25 (4 Hz). One log line per change.
    double dispWindowSec_ = 0.25;
    int    dispGoodRuns_  = 0;
    double dispLastEval_  = 0.0;
    size_t dispDirtyLast_ = 0;
    double dispCostSum_   = 0.0;   // ms of relay work, summed per window
    int    dispFlushCalls_ = 0;    // flushes since last eval
    int    dispFails_      = 0;    // relay failures since last eval
    // 0.1.35: cumulative frames handed to rawProcess -- the ProcessContext
    // projectTimeSamples source (monotonic per backend).
    std::int64_t rawFrames_ = 0;
    // 00041: sample rate for trig duration -> sample conversion. MESSAGE
    // thread only (setProcessSpec writes, noteTrig reads -- both on the
    // message thread; the audio thread never sees it). 44100 until the
    // first setProcessSpec.
    double noteSampleRate_ = 44100.0;
};

// 0.1.39: cumulative plugin-reported parameter changes relayed (CPU-STATS relay=).
unsigned long long heddle_relayCount();
// 0.1.41: host->GUI edit-path relays (CPU-STATS dispRelay=).
unsigned long long heddle_displayRelayCount();

}  // namespace heddle
