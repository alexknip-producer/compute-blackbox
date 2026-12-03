// SPDX-License-Identifier: GPL-3.0-only
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace Steinberg;
using namespace Steinberg::Vst;

void require (bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error (message);
}

// Input and output are headerless interleaved stereo PCM24 in int32 words.
void render (const char* bundle, const char* source, const char* destination, bool variable)
{
    std::string error;
    auto module = VST3::Hosting::Module::create (bundle, error);
    if (!module)
        throw std::runtime_error (error);
    const auto& factory = module->getFactory ();
    IPtr<IComponent> component;
    for (const auto& info : factory.classInfos ())
        if (info.category () == kVstAudioEffectClass)
            component = factory.createInstance<IComponent> (info.ID ());
    require (component != nullptr, "missing processor class");
    auto host = owned (new HostApplication);
    require (component->initialize (host) == kResultOk, "initialize");
    FUnknownPtr<IAudioProcessor> processor (component);
    require (processor != nullptr, "missing audio processor");
    require (component->activateBus (kAudio, kInput, 0, true) == kResultOk, "input bus");
    require (component->activateBus (kAudio, kOutput, 0, true) == kResultOk, "output bus");

    constexpr int32 maxFrames = 1021;
    ProcessSetup setup {kOffline, kSample32, maxFrames, 44100};
    for (double rate : {44100., 88200., 96000., 192000.})
    {
        setup.sampleRate = rate;
        require (processor->setupProcessing (setup) != kResultOk, "unexpected supported sample rate");
    }
    setup.sampleRate = 48000;
    require (processor->setupProcessing (setup) == kResultOk, "48 kHz setup");
    require (processor->getLatencySamples () == 0, "unexpected plugin latency");
    require (component->setActive (true) == kResultOk, "activate");
    require (processor->setProcessing (true) == kResultOk, "start processing");

    std::ifstream input (source, std::ios::binary);
    std::ofstream output (destination, std::ios::binary);
    require (input && output, "open PCM files");
    std::array<int32_t, 2 * maxFrames> pcm;
    float left[maxFrames], right[maxFrames], outLeft[maxFrames], outRight[maxFrames];
    float* inChannels[] = {left, right};
    float* outChannels[] = {outLeft, outRight};
    AudioBusBuffers inBus, outBus;
    inBus.numChannels = outBus.numChannels = 2;
    inBus.channelBuffers32 = inChannels;
    outBus.channelBuffers32 = outChannels;
    ProcessData data;
    data.processMode = kOffline;
    data.symbolicSampleSize = kSample32;
    data.numInputs = data.numOutputs = 1;
    data.inputs = &inBus;
    data.outputs = &outBus;

    constexpr std::array sizes {1, 257, 31, 1021, 7, 18, 511, 64, 129};
    unsigned block = 0;
    for (;;)
    {
        const auto size = variable ? sizes[block++ % sizes.size ()] : 16;
        input.read (reinterpret_cast<char*> (pcm.data ()), size * 2 * sizeof (int32_t));
        const auto bytes = input.gcount ();
        require (bytes % (2 * sizeof (int32_t)) == 0 && !input.bad (), "invalid PCM input");
        if (bytes == 0)
            break;
        data.numSamples = static_cast<int32> (bytes / (2 * sizeof (int32_t)));
        for (int32 i = 0; i < data.numSamples; ++i)
        {
            left[i] = pcm[2 * i] / 8388608.f;
            right[i] = pcm[2 * i + 1] / 8388608.f;
        }
        require (processor->process (data) == kResultOk, "process");
        for (int32 i = 0; i < data.numSamples; ++i)
        {
            pcm[2 * i] = static_cast<int32_t> (outLeft[i] * 8388608.f);
            pcm[2 * i + 1] = static_cast<int32_t> (outRight[i] * 8388608.f);
        }
        output.write (reinterpret_cast<const char*> (pcm.data ()), bytes);
        require (static_cast<bool> (output), "write PCM");
    }
    require (processor->setProcessing (false) == kResultOk, "stop processing");
    require (component->setActive (false) == kResultOk, "deactivate");
    require (component->terminate () == kResultOk, "terminate");
}

int main (int argc, char** argv)
{
    try
    {
        require (argc == 5, "usage: church_organ_render bundle input.pcm output.pcm fixed|variable");
        render (argv[1], argv[2], argv[3], std::string (argv[4]) == "variable");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what () << '\n';
        return 1;
    }
}
