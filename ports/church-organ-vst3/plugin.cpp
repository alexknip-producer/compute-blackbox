// SPDX-License-Identifier: GPL-3.0-only
#include "base/source/fstreamer.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <memory>

extern "C" {
#include "llfx.h"
}

namespace {
using namespace Steinberg;
using namespace Steinberg::Vst;

#include "manifest.h"

const FUID kProcessorId (0xE2B105BA, 0xDEB44DD8, 0xA6FB290F, 0x02F56A90);
const FUID kControllerId (0x30707205, 0xDBC74957, 0x8B6D7BED, 0x511887BA);
constexpr auto kControlCount = std::size (kControls);
constexpr ParamID kBypass = kControlCount;
constexpr uint32 kStateVersion = 1;
constexpr int32 kChunkFrames = 128;
constexpr float kPcmScale = 8388608.f;
static_assert (kControlCount < sizeof (uint64));
static_assert (std::atomic<uint64>::is_always_lock_free);
static_assert ([] {
    for (const auto& control : kControls)
        if (control.minimum < 0 || control.maximum > 255)
            return false;
    return true;
} ());

struct Settings
{
    std::array<uint8_t, 2 * kControlCount> controls {};
    bool bypass = false;

    Settings ()
    {
        for (size_t i = 0; i < kControlCount; ++i)
            set (i, kControls[i].initial);
    }

    explicit Settings (uint64 packed)
    {
        for (size_t i = 0; i < kControlCount; ++i)
            set (i, (packed >> (8 * i)) & 255);
        bypass = (packed >> (8 * kControlCount)) != 0;
    }

    uint64 pack () const
    {
        uint64 packed = static_cast<uint64> (bypass) << (8 * kControlCount);
        for (size_t i = 0; i < kControlCount; ++i)
            packed |= static_cast<uint64> (get (i)) << (8 * i);
        return packed;
    }

    void set (size_t index, int value)
    {
        // LLFX ABI 1.2 stores each control as a little-endian uint16.
        controls[2 * index] = static_cast<uint8_t> (value & 255);
        controls[2 * index + 1] = static_cast<uint8_t> (value >> 8);
    }

    int get (size_t index) const
    {
        return controls[2 * index] | (controls[2 * index + 1] << 8);
    }

    void apply (ParamID id, ParamValue normalized)
    {
        if (!std::isfinite (normalized))
            return;
        if (id == kBypass)
        {
            bypass = normalized >= .5;
            return;
        }
        const auto& control = kControls[id];
        const auto steps = (control.maximum - control.minimum) / control.step;
        const auto step = std::lround (std::clamp (normalized, 0., 1.) * steps);
        set (id, control.minimum + static_cast<int> (step) * control.step);
    }

    bool read (IBStream* stream)
    {
        if (!stream)
            return false;
        IBStreamer reader (stream, kLittleEndian);
        uint32 version;
        if (!reader.readInt32u (version) || version != kStateVersion)
            return false;
        for (size_t i = 0; i < kControlCount; ++i)
        {
            uint16 value;
            if (!reader.readInt16u (value) || value < kControls[i].minimum ||
                value > kControls[i].maximum || (value - kControls[i].minimum) % kControls[i].step)
                return false;
            set (i, value);
        }
        uint8 value;
        if (!reader.readInt8u (value) || value > 1)
            return false;
        bypass = value != 0;
        return true;
    }

    bool write (IBStream* stream) const
    {
        if (!stream)
            return false;
        IBStreamer writer (stream, kLittleEndian);
        if (!writer.writeInt32u (kStateVersion))
            return false;
        for (size_t i = 0; i < kControlCount; ++i)
            if (!writer.writeInt16u (static_cast<uint16> (get (i))))
                return false;
        return writer.writeInt8u (bypass);
    }
};

struct Automation
{
    IParamValueQueue* queue = nullptr;
    int32 index = 0;
    int32 next = 0;
    ParamValue value = 0.;

    void advance (int32 frames)
    {
        while (index < queue->getPointCount ())
        {
            int32 offset;
            if (queue->getPoint (index++, offset, value) == kResultTrue)
            {
                next = std::clamp (offset, 0, frames);
                return;
            }
        }
        queue = nullptr;
    }
};

int32_t toPcm24 (float sample)
{
    if (!std::isfinite (sample))
        return 0;
    return static_cast<int32_t> (
        std::clamp (sample * kPcmScale, -kPcmScale, kPcmScale - 1.f));
}

class Processor final : public AudioEffect
{
public:
    Processor () { setControllerClass (kControllerId); }

    static FUnknown* create (void*) { return static_cast<IAudioProcessor*> (new Processor); }

    tresult PLUGIN_API initialize (FUnknown* context) override
    {
        if (!state)
            return kOutOfMemory;
        const auto result = AudioEffect::initialize (context);
        if (result != kResultOk)
            return result;
        addAudioInput (STR16 ("Guitar DI"), SpeakerArr::kStereo);
        addAudioOutput (STR16 ("Organ"), SpeakerArr::kStereo);
        return kResultOk;
    }

    tresult PLUGIN_API setBusArrangements (SpeakerArrangement* in, int32 nIn,
                                          SpeakerArrangement* out, int32 nOut) override
    {
        if (nIn != 1 || nOut != 1 || !in || !out)
            return kResultFalse;
        if ((in[0] != SpeakerArr::kMono && in[0] != SpeakerArr::kStereo) ||
            (out[0] != SpeakerArr::kStereo &&
             !(in[0] == SpeakerArr::kMono && out[0] == SpeakerArr::kMono)))
            return kResultFalse;
        return AudioEffect::setBusArrangements (in, nIn, out, nOut);
    }

    tresult PLUGIN_API setupProcessing (ProcessSetup& setup) override
    {
        if (setup.sampleRate != LLFX_SAMPLE_RATE || setup.symbolicSampleSize != kSample32)
            return kResultFalse;
        return AudioEffect::setupProcessing (setup);
    }

    tresult PLUGIN_API setActive (TBool active) override
    {
        if (active && state)
            std::memset (state.get (), 0, kStateBytes);
        return AudioEffect::setActive (active);
    }

    tresult PLUGIN_API setProcessing (TBool) override { return kResultOk; }

    uint32 PLUGIN_API getLatencySamples () override { return kLatency; }
    // The input history and celeste tap drain within this many silent frames.
    uint32 PLUGIN_API getTailSamples () override { return 4096; }

    tresult PLUGIN_API setState (IBStream* stream) override
    {
        Settings loaded;
        if (!loaded.read (stream))
            return kResultFalse;
        savedSettings.store (loaded.pack ());
        return kResultOk;
    }

    tresult PLUGIN_API getState (IBStream* stream) override
    {
        return Settings (savedSettings.load ()).write (stream) ? kResultOk : kResultFalse;
    }

    tresult PLUGIN_API process (ProcessData& data) override
    {
        if (data.symbolicSampleSize != kSample32 || data.numSamples < 0)
            return kResultFalse;
        if (data.numSamples && processSetup.sampleRate != LLFX_SAMPLE_RATE)
            return kResultFalse;
        if (data.numOutputs == 1 && (data.outputs[0].numChannels < 0 ||
                                     data.outputs[0].numChannels > 2))
            return kResultFalse;

        auto initial = savedSettings.load ();
        Settings settings (initial);
        std::array<Automation, kControlCount + 1> automation {};
        if (auto* changes = data.inputParameterChanges)
        {
            for (int32 i = 0; i < changes->getParameterCount (); ++i)
            {
                auto* queue = changes->getParameterData (i);
                if (queue && queue->getParameterId () <= kBypass)
                {
                    auto& cursor = automation[queue->getParameterId ()];
                    cursor = {queue};
                    cursor.advance (data.numSamples);
                }
            }
        }

        int32 offset = 0;
        uint64 silent = 3;
        for (;;)
        {
            auto end = offset + std::min (kChunkFrames, data.numSamples - offset);
            for (ParamID id = 0; id <= kBypass; ++id)
            {
                auto& cursor = automation[id];
                while (cursor.queue && cursor.next <= offset)
                {
                    settings.apply (id, cursor.value);
                    cursor.advance (data.numSamples);
                }
                if (cursor.queue)
                    end = std::min (end, cursor.next);
            }
            if (offset == data.numSamples)
                break;
            if (data.numOutputs == 1 && data.outputs[0].numChannels > 0)
                render (data, settings, offset, end - offset, silent);
            offset = end;
        }
        if (data.numSamples && data.numOutputs == 1)
            data.outputs[0].silenceFlags = silent & ((uint64 {1} << data.outputs[0].numChannels) - 1);
        // A state restore on the control thread takes precedence over this block's automation.
        const auto updated = settings.pack ();
        if (updated != initial)
            savedSettings.compare_exchange_strong (initial, updated);
        return kResultOk;
    }

private:
    void render (ProcessData& data, const Settings& settings, int32 offset, int32 frames,
                 uint64& silent)
    {
        auto& out = data.outputs[0];
        const auto* in = data.numInputs == 1 ? &data.inputs[0] : nullptr;
        const float* left = inputChannel (in, 0);
        const float* right = in && in->numChannels == 2 ? inputChannel (in, 1) : left;
        std::array<int32_t, 2 * kChunkFrames> pcm;
        for (int32 i = 0; i < frames; ++i)
        {
            pcm[2 * i] = toPcm24 (left ? left[offset + i] : 0.f);
            pcm[2 * i + 1] = toPcm24 (right ? right[offset + i] : 0.f);
        }
        llfx_process (state.get (), settings.controls.data (), pcm.data (), frames);
        const float* dry[] = {left, right};
        for (int32 c = 0; c < out.numChannels; ++c)
        {
            auto* channel = out.channelBuffers32[c];
            if (!channel)
                continue;
            for (int32 i = 0; i < frames; ++i)
            {
                const auto sample = settings.bypass ? (dry[c] ? dry[c][offset + i] : 0.f)
                                                    : pcm[2 * i + c] / kPcmScale;
                channel[offset + i] = sample;
                if (sample != 0.f)
                    silent &= ~(uint64 {1} << c);
            }
        }
    }

    static const float* inputChannel (const AudioBusBuffers* bus, int32 channel)
    {
        if (!bus || channel >= bus->numChannels || (bus->silenceFlags & (uint64 {1} << channel)))
            return nullptr;
        return bus->channelBuffers32[channel];
    }

    std::atomic<uint64> savedSettings {Settings ().pack ()};
    std::unique_ptr<void, decltype (&std::free)> state {std::calloc (1, kStateBytes), std::free};
};

class Controller final : public EditController
{
public:
    static FUnknown* create (void*) { return static_cast<IEditController*> (new Controller); }

    tresult PLUGIN_API initialize (FUnknown* context) override
    {
        const auto result = EditController::initialize (context);
        if (result != kResultOk)
            return result;
        for (ParamID i = 0; i < kControlCount; ++i)
        {
            const auto& control = kControls[i];
            parameters.addParameter (new RangeParameter (
                control.name, i, nullptr, control.minimum, control.maximum, control.initial,
                (control.maximum - control.minimum) / control.step));
        }
        parameters.addParameter (STR16 ("Bypass"), nullptr, 1, 0.,
                                 ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass, kBypass);
        return kResultOk;
    }

    tresult PLUGIN_API setComponentState (IBStream* stream) override
    {
        Settings loaded;
        if (!loaded.read (stream))
            return kResultFalse;
        for (ParamID i = 0; i < kControlCount; ++i)
            setParamNormalized (i, plainParamToNormalized (i, loaded.get (i)));
        return setParamNormalized (kBypass, loaded.bypass);
    }
};
}

BEGIN_FACTORY_DEF ("COMPUTE", "https://github.com/alexknip-producer/compute-blackbox", "")
DEF_CLASS2 (INLINE_UID_FROM_FUID (kProcessorId), Steinberg::PClassInfo::kManyInstances,
            kVstAudioEffectClass, kName, Vst::kDistributable, Vst::PlugType::kFx,
            kVersion, kVstVersionString, Processor::create)
DEF_CLASS2 (INLINE_UID_FROM_FUID (kControllerId), Steinberg::PClassInfo::kManyInstances,
            kVstComponentControllerClass, kName, 0, "", kVersion, kVstVersionString,
            Controller::create)
END_FACTORY
