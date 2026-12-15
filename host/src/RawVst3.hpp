#pragma once

// Raw VST3 parameter-curve machinery - used by the host's DEFAULT
// (curve_resolution == 0) in-block path.
//
// Why raw: the JUCE host wrapper collapses every param change to ONE
// (param, value, offset 0) point per process() call (see
// juce_VST3PluginFormat.cpp, processAudio: inputParameterChanges->set(id,
// value, 0)). A VST3 host is, however, allowed to build a full multi-point
// IParameterChanges per block, and the VST3 spec says the plugin may
// evaluate the linear curve between queue points at any sample:
//   "Every point of the value queue defines a linear section of the curve as
//    a straight line from the previous point of a block to the new one. So
//    the plug-in can calculate the value of the curve for any sample."
// JUCE's host API never exposes multi-point queuing, so the whole queue has
// to be delivered by driving Vst::IAudioProcessor::process() directly with a
// real IParameterChanges. This file provides:
//   * RawParamQueue   - a two-point IParamValueQueue (start @ offset 0,
//                       end @ offset S-1) for one param.
//   * RawParamChanges - an IParameterChanges holding one queue per active
//                       param for the current block.
//   * rawProcess()    - one IAudioProcessor::process() call carrying the
//                       queue, mirroring the ProcessData JUCE builds in
//                       VST3PluginInstance::processAudio.
//
// The host fills RawParamChanges once per block (evalCurve at the block's
// first and last sample for each active param) and makes a single
// rawProcess() call. Compliant plugins interpolate per-sample -> smooth;
// latching plugins hold one value per block (the end value). Oversampling
// (curve_resolution > 0) is a separate, opt-in path (substep loop over JUCE
// processBlock) and does not use this file.
//
// COM plumbing follows the proven pattern JUCE's own host-side VST3 COM
// classes use (juce_VST3PluginFormat.cpp: JUCE_DECLARE_VST3_COM_* macros):
// a private refCount member + a memcmp-based queryInterface, rather than the
// SDK's IMPLEMENT_* macros, which assume the class also declared the
// __funknownRefCount member (the raw FUnknown base does not).

#include <cstdint>
#include <cstring>
#include <vector>

#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/vsttypes.h"

namespace heddle
{
namespace rawv
{
// The SDK has no global `Vst` alias (only `Steinberg::Vst`), and this code is
// written with a bare `Vst::` prefix throughout. Bind it locally.
namespace Vst = Steinberg::Vst;

// These SDK types are used unqualified below. Pull them in fully qualified:
// FUnknown / TUID / int32 / uint32 / tresult / the kResult* + kNoInterface
// constants live in `Steinberg` (base), everything else in `Steinberg::Vst`.
// NOTE: the result type is `tresult` (all-lowercase, ftypes.h) -- NOT
// `tresult`.
using Steinberg::FUnknown;
using Steinberg::TUID;
using Steinberg::FUID;
using Steinberg::int32;
using Steinberg::uint32;
using Steinberg::tresult;
using Steinberg::kResultOk;
using Steinberg::kResultTrue;
using Steinberg::kResultFalse;
using Steinberg::kNoInterface;
using Vst::ParamID;
using Vst::ParamValue;
using Vst::IParamValueQueue;
using Vst::IParameterChanges;
using Vst::IAudioProcessor;
using Vst::AudioBusBuffers;
using Vst::ProcessData;
using Vst::ProcessModes;
using Vst::kSample32;

// Shared COM (FUnknown) base: refCounting + a memcmp queryInterface that
// answers FUnknown and the object's own interface. The plugin never
// re-queries these for a third type (it uses the concrete pointers it is
// handed), so answering only the two ids is complete. ComBase itself is NOT
// an FUnknown; the caller passes the derived object's FUnknown subobject
// (the VST interface base) as `self` to be handed back on a match.
class ComBase
{
public:
    virtual ~ComBase () = default;

    tresult queryInterface (FUnknown* self, const TUID iid, void** object)
    {
        if (object == nullptr)
            return kResultFalse;

        // Compare via the SDK's own iidEqual (const void* + const void*), which
        // handles both the TUID (char[16]) argument and the FUID iid objects.
        if (Steinberg::FUnknownPrivate::iidEqual (iid, FUnknown::iid)
            || Steinberg::FUnknownPrivate::iidEqual (iid, ownIid ()))
        {
            addRef ();
            *object = self;
            return kResultOk;
        }

        *object = nullptr;
        return kNoInterface;
    }

    uint32 addRef ()
    {
        return (uint32) ++refCount_;
    }

    uint32 release ()
    {
        const uint32 r = (uint32) --refCount_;
        if (r == 0)
            delete this;
        return r;
    }

protected:
    ComBase () = default;

    virtual const FUID& ownIid () const = 0;
    int refCount_ = 1;
};

// --------------------------------------------------------------------------
// Two-point IParamValueQueue for ONE param over ONE block.
//
//   Point 0 -> { offset 0,   value v0 }   (block-start value)
//   Point 1 -> { offset S-1, value v1 }   (block-end value)
//
// A compliant plugin linearly interpolates between the two across the block,
// reaching v1 exactly at the last sample. If v0 == v1 the param is constant
// over the block (harmless; the host includes it so the queue is uniform).
// --------------------------------------------------------------------------
class RawParamQueue final : public Vst::IParamValueQueue, private ComBase
{
public:
    RawParamQueue () = default;

    // Two-point convenience form (the common case: start + end of block).
    RawParamQueue (ParamID id, ParamValue a, ParamValue b, int32 s)
        : paramId_ (id), samples_ (s < 1 ? 1 : s)
    {
        offsets_.push_back (0);
        values_.push_back (a);
        offsets_.push_back (samples_ - 1);
        values_.push_back (b);
    }

    // ONE-point form (0.1.36): a single point at offset 0 -- the value holds
    // for the whole block. This is exactly the shape JUCE's own host-side
    // wrapper sends (ParameterChanges::set(id, value, 0) in processAudio),
    // and the only shape proven in the field against strict third-party
    // processors (FabFilter ignored our multi-point queues while returning
    // kResultOk -- 0.1.35 field logs).
    RawParamQueue (ParamID id, ParamValue v)
        : paramId_ (id), samples_ (1)
    {
        offsets_.push_back (0);
        values_.push_back (v);
    }

    // N-point form: the host builds a full (offset, value) list, sorted
    // non-decreasing in offset, first offset 0, last offset samples-1.
    RawParamQueue (ParamID id, int32 s,
                   const std::vector<int32>& offsets,
                   const std::vector<ParamValue>& values)
        : paramId_ (id), samples_ (s < 1 ? 1 : s)
    {
        const size_t n = std::min (offsets.size (), values.size ());
        for (size_t i = 0; i < n; ++i)
        {
            int32 off = offsets [i];
            if (off < 0) off = 0;
            if (off > samples_ - 1) off = samples_ - 1;
            offsets_.push_back (off);
            values_.push_back (values [i]);
        }
    }

    ~RawParamQueue () override = default;

    // FUnknown
    tresult PLUGIN_API queryInterface (const TUID iid, void** object) override
    {
        return ComBase::queryInterface (
            static_cast<FUnknown*> (static_cast<Vst::IParamValueQueue*> (this)),
            iid, object);
    }
    uint32 PLUGIN_API addRef () override
    {
        return ComBase::addRef ();
    }
    uint32 PLUGIN_API release () override
    {
        return ComBase::release ();
    }

    // IParamValueQueue
    ParamID PLUGIN_API getParameterId () override
    {
        return paramId_;
    }

    int32 PLUGIN_API getPointCount () override
    {
        return static_cast<int32> (offsets_.size ());
    }

    tresult PLUGIN_API getPoint (int32 index, int32& sampleOffset /*out*/,
                                  ParamValue& value /*out*/) override
    {
        if (index < 0 || index >= static_cast<int32> (offsets_.size ()))
            return kResultFalse;
        sampleOffset = offsets_ [index];
        value        = values_ [index];
        return kResultTrue;
    }

    tresult PLUGIN_API addPoint (int32, ParamValue, int32& index /*out*/) override
    {
        // Read-only for the plugin: the host sizes the queue up front.
        index = -1;
        return kResultFalse;
    }

private:
    const FUID& ownIid () const override
    {
        return Vst::IParamValueQueue::iid;
    }

    ParamID            paramId_ = 0;
    int32              samples_ = 1;
    std::vector<int32> offsets_;   // sample offsets within the block, sorted
    std::vector<ParamValue> values_;  // matching values; offsets_[0]=0,
                                      // offsets_[last]=samples_-1
};

// --------------------------------------------------------------------------
// IParameterChanges for ONE block: one queue per active param.
// --------------------------------------------------------------------------
class RawParamChanges final : public Vst::IParameterChanges, private ComBase
{
public:
    RawParamChanges () = default;

    // The host appends one queue per active param for this block.
    void append (ParamID id, ParamValue v0, ParamValue v1, int32 samples)
    {
        queues_.push_back (new RawParamQueue (id, v0, v1, samples));
    }

    // One-point append (0.1.36): offset 0, value held for the block --
    // the JUCE-identical shape (see RawParamQueue's one-point ctor).
    void appendOne (ParamID id, ParamValue v)
    {
        queues_.push_back (new RawParamQueue (id, v));
    }

    // N-point form: one queue per active param built from a sorted
    // (offset, value) list. Used by the whole-queue path when a block carries
    // sub-block waypoints (in-block kinks).
    void append (ParamID id, int32 samples,
                 const std::vector<int32>& offsets,
                 const std::vector<ParamValue>& values)
    {
        queues_.push_back (new RawParamQueue (id, samples, offsets, values));
    }

    void clear ()
    {
        for (auto* q : queues_)
            q->release ();
        queues_.clear ();
    }

    int count () const
    {
        return static_cast<int> (queues_.size ());
    }

    // FUnknown (the changes object answers IParameterChanges, not a queue)
    tresult PLUGIN_API queryInterface (const TUID iid, void** object) override
    {
        return ComBase::queryInterface (
            static_cast<FUnknown*> (static_cast<Vst::IParameterChanges*> (this)),
            iid, object);
    }
    uint32 PLUGIN_API addRef () override
    {
        return ComBase::addRef ();
    }
    uint32 PLUGIN_API release () override
    {
        return ComBase::release ();
    }

    // IParameterChanges
    int32 PLUGIN_API getParameterCount () override
    {
        return static_cast<int32> (queues_.size ());
    }

    IParamValueQueue* PLUGIN_API getParameterData (int32 index) override
    {
        return (index >= 0 && index < static_cast<int32> (queues_.size ()))
            ? queues_[index]
            : nullptr;
    }

    IParamValueQueue* PLUGIN_API addParameterData (const ParamID&,
                                                   int32& index /*out*/) override
    {
        // Read-only for the plugin; the host builds the list up front.
        index = -1;
        return nullptr;
    }

    ~RawParamChanges () override
    {
        clear ();
    }

private:
    const FUID& ownIid () const override
    {
        return Vst::IParameterChanges::iid;
    }

    std::vector<RawParamQueue*> queues_;
};

// --------------------------------------------------------------------------
// Output-side collector (0.1.39): the VST3 processor->host parameter channel.
// ProcessData.outputParameterChanges is where a plugin reports parameter
// values it changed during process() (JUCE's own wrapper passes a real
// object and reads it back via forEach after every call). Our raw call
// passed nullptr -- the host was deaf to plugin-side reports: field-proven
// shape -- the audio DID follow the OSC faders (the user's ears), while the
// Pro-Q3 editor stayed visually frozen and the host-side parameter mirrors
// (paramValue readback, values sidecar) kept load-time values.
// --------------------------------------------------------------------------
class RawOutQueue final : public Vst::IParamValueQueue, private ComBase
{
public:
    explicit RawOutQueue (ParamID id) : paramId_ (id) {}

    tresult PLUGIN_API queryInterface (const TUID iid, void** object) override
    {
        return ComBase::queryInterface (
            static_cast<FUnknown*> (static_cast<Vst::IParamValueQueue*> (this)),
            iid, object);
    }
    uint32 PLUGIN_API addRef () override { return ComBase::addRef (); }
    uint32 PLUGIN_API release () override { return ComBase::release (); }

    ParamID PLUGIN_API getParameterId () override { return paramId_; }
    int32 PLUGIN_API getPointCount () override
    { return static_cast<int32> (offsets_.size ()); }
    tresult PLUGIN_API getPoint (int32 index, int32& sampleOffset,
                                 ParamValue& value) override
    {
        if (index < 0 || index >= static_cast<int32> (offsets_.size ()))
            return kResultFalse;
        sampleOffset = offsets_ [index];
        value        = values_ [index];
        return kResultTrue;
    }
    tresult PLUGIN_API addPoint (int32 sampleOffset, ParamValue value,
                                 int32& index) override
    {
        offsets_.push_back (sampleOffset);
        values_.push_back (value);
        index = static_cast<int32> (offsets_.size ()) - 1;
        return kResultTrue;
    }

    // Host-side readback helper: the LAST point is the current value.
    bool lastPoint (int32& off, ParamValue& v) const
    {
        if (offsets_.empty ()) return false;
        off = offsets_.back ();
        v   = values_.back ();
        return true;
    }
    void clear () { offsets_.clear (); values_.clear (); }

private:
    const FUID& ownIid () const override { return Vst::IParamValueQueue::iid; }
    ParamID                paramId_;
    std::vector<int32>     offsets_;
    std::vector<ParamValue> values_;
};

class OutputCollector final : public Vst::IParameterChanges, private ComBase
{
public:
    ~OutputCollector () override { clear (); }

    void clear ()
    {
        for (auto* q : queues_) q->release ();
        queues_.clear ();
    }

    tresult PLUGIN_API queryInterface (const TUID iid, void** object) override
    {
        return ComBase::queryInterface (
            static_cast<FUnknown*> (static_cast<Vst::IParameterChanges*> (this)),
            iid, object);
    }
    uint32 PLUGIN_API addRef () override { return ComBase::addRef (); }
    uint32 PLUGIN_API release () override { return ComBase::release (); }

    int32 PLUGIN_API getParameterCount () override
    { return static_cast<int32> (queues_.size ()); }
    IParamValueQueue* PLUGIN_API getParameterData (int32 index) override
    {
        return (index >= 0 && index < static_cast<int32> (queues_.size ()))
            ? queues_ [index] : nullptr;
    }
    IParamValueQueue* PLUGIN_API addParameterData (const ParamID& id,
                                                   int32& index) override
    {
        for (int32 i = 0; i < static_cast<int32> (queues_.size ()); ++i)
            if (queues_ [i]->getParameterId () == id) { index = i; return queues_ [i]; }
        queues_.push_back (new RawOutQueue (id));
        index = static_cast<int32> (queues_.size ()) - 1;
        return queues_.back ();
    }

    // Host-side readback: every reported queue's last point (id, value).
    // Cost is proportional to what the PLUGIN reports -- a static EQ
    // reports nothing and this is a no-op; a heavy streamer shows up in
    // the relay counter (host CPU-STATS), never silently.
    template <typename Fn>
    void forEach (Fn fn)
    {
        for (auto* q : queues_) {
            int32 off; ParamValue v;
            if (q->lastPoint (off, v))
                fn (static_cast<uint32_t> (q->getParameterId ()), v);
        }
    }

private:
    const FUID& ownIid () const override { return Vst::IParameterChanges::iid; }
    std::vector<RawOutQueue*> queues_;
};

// --------------------------------------------------------------------------
// NullEventList (0.1.40): JUCE-parity completion. JUCE's wrapper always
// passes valid (possibly empty) IEventList objects for inputEvents/
// outputEvents; ours were nullptr -- the last structural delta between our
// call and any DAW's. Field context: Melda (JUCE-made) GUIs follow the OSC
// queue live while FabFilter's native parameter display stays frozen (audio/
// meters move). A defensive plugin may gate internal reporting/display paths
// on these pointers being valid.
// --------------------------------------------------------------------------
class NullEventList final : public Vst::IEventList, private ComBase
{
public:
    tresult PLUGIN_API queryInterface (const TUID iid, void** object) override
    {
        return ComBase::queryInterface (
            static_cast<FUnknown*> (static_cast<Vst::IEventList*> (this)),
            iid, object);
    }
    uint32 PLUGIN_API addRef () override { return ComBase::addRef (); }
    uint32 PLUGIN_API release () override { return ComBase::release (); }

    int32   PLUGIN_API getEventCount () override { return 0; }
    tresult PLUGIN_API getEvent (int32, Vst::Event&) override
    { return kResultFalse; }
    tresult PLUGIN_API addEvent (Vst::Event&) override { return kResultFalse; }

private:
    const FUID& ownIid () const override { return Vst::IEventList::iid; }
};

// --------------------------------------------------------------------------
// rawProcess - one IAudioProcessor::process() call carrying the block's
// one-point parameter queue (plus a real outputParameterChanges collector).
//
// Mirrors VST3PluginInstance::processAudio (juce_VST3PluginFormat.cpp):
// single input + output bus, 32-bit float, realtime mode, the block size in
// numSamples, and inputParameterChanges = the queue (or nullptr when no
// param is active this block). Buffers are the host's live float arrays,
// exactly as JUCE fills them. `component` is the plugin's raw Vst::
// IAudioProcessor (the QueryInterface of JUCE's IComponent), the same object
// JUCE calls process() on.
// --------------------------------------------------------------------------
inline tresult rawProcess (Vst::IAudioProcessor* component,
                           uint32                sampleRate,
                           uint32                numSamples,
                           float**               inCh,
                           uint32                inNumCh,
                           float**               outCh,
                           uint32                outNumCh,
                           RawParamChanges*      changes,
                           std::int64_t          projectTimeSamples,
                           OutputCollector*      outChanges = nullptr)
{
    if (component == nullptr || numSamples == 0)
        return kResultFalse;

    // One input bus + one output bus, 32-bit float, realtime. This mirrors
    // exactly the (single-bus, width=max(in,out)) layout JUCE builds for
    // processBlock in VST3PluginInstance::processAudio - JUCE fills the
    // same planar (width, samples) buffer, zero-padding channels beyond the
    // plugin's real width.
    //
    // 0.1.35 (task 00032): the sample rate DOES matter -- not as a ProcessData
    // field, but as ProcessContext.sampleRate ("always valid" per the SDK).
    // JUCE's own processAudio fills a ProcessContext (updateTimingInformation);
    // we left it null. A lenient wrapper (JUCE's own plugins) tolerates that,
    // but a strict third-party processor (FabFilter) can treat a context-less
    // call as non-realtime and silently ignore the parameter queues while
    // still rendering audio -- exactly the field symptom: ACKs fine, curves
    // scheduled, plugin never moves. (This SDK's AudioBusBuffers has no
    // numSamples field -- the block size travels in ProcessData::numSamples,
    // which we already set.)

    AudioBusBuffers inBuffers  {};
    // The caller hands the host's own live work buffers (float** from
    // std::vector<float*>::data()); inputs are writable by VST3 contract (the
    // plugin may process in place). Mirrors how JUCE hands its writable work
    // buffer to the same call.
    inBuffers.channelBuffers32 = inCh;
    inBuffers.numChannels      = (int32) inNumCh;

    AudioBusBuffers outBuffers {};
    outBuffers.channelBuffers32 = outCh;
    outBuffers.numChannels      = (int32) outNumCh;

    ProcessData pd {};
    pd.symbolicSampleSize     = kSample32;
    pd.processMode            = (int32) ProcessModes::kRealtime;
    pd.numSamples             = (int32) numSamples;
    pd.numInputs              = 1;
    pd.numOutputs             = 1;
    pd.inputs                 = &inBuffers;
    pd.outputs                = &outBuffers;
    // 0.1.40: JUCE parity -- the changes object is ALWAYS passed (valid but
    // possibly empty), never nullptr; the old count()>0 gate made idle
    // blocks structurally different from any DAW call.
    pd.inputParameterChanges  =
        (changes != nullptr)
            ? static_cast<IParameterChanges*> (changes)
            : nullptr;
    // 0.1.39: the plugin->host parameter channel (JUCE's wrapper passes a
    // real object and reads it back after every call; we passed nullptr).
    pd.outputParameterChanges =
        outChanges != nullptr
            ? static_cast<IParameterChanges*> (outChanges)
            : nullptr;

    // 0.1.35: a real ProcessContext, mirroring JUCE's updateTimingInformation.
    // kPlaying: the host only runs audio blocks while the rack feeds it (i.e.
    // the DAW is playing/running), so claiming transport-play is accurate.
    // projectTimeSamples: the caller passes its cumulative processed-frame
    // count -- monotonic, which is all a plugin may rely on between blocks.
    Vst::ProcessContext ctx {};
    ctx.sampleRate         = (double) sampleRate;
    ctx.projectTimeSamples = (Vst::TSamples) projectTimeSamples;
    ctx.state              = (uint32) Vst::ProcessContext::kPlaying;
    pd.processContext      = &ctx;

    // 0.1.40: valid empty event lists (JUCE parity; see NullEventList).
    NullEventList inEvents, outEvents;
    pd.inputEvents  = static_cast<Vst::IEventList*> (&inEvents);
    pd.outputEvents = static_cast<Vst::IEventList*> (&outEvents);

    return component->process (pd);
}

} // namespace rawv
} // namespace heddle
