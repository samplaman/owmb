#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
 #include <juce_audio_formats/juce_audio_formats.h>
#endif

#include "PluginState.h"

namespace openwav
{

class AudioEngine;

class AbletonAdvFormat
{
public:
    // Parse an Ableton Live Sampler / Simpler (.adv or .adg) gzipped XML preset into SampleMapState.
    static bool parseFile(const juce::File& advFile,
                          SampleMapState& outState,
                          juce::String& outError);

    // Export SampleMapState as a GZIP-compressed Ableton Live Sampler (.adv) preset with companion WAV samples.
    static bool exportPresetWithSamples(const SampleMapState& state,
                                        const juce::File& targetAdvFile,
                                        AudioEngine* audioEngine,
                                        juce::String& outError);
};

} // namespace openwav
