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

class MpcXpmFormat
{
public:
    // Parse an Akai MPC Keygroup or Drum Program (.xpm XML) into SampleMapState.
    static bool parseFile(const juce::File& xpmFile,
                          SampleMapState& outState,
                          juce::String& outError);

    // Export SampleMapState as an Akai MPC Keygroup Program (.xpm) alongside companion .WAV files.
    static bool exportPresetWithSamples(const SampleMapState& state,
                                        const juce::File& targetXpmFile,
                                        AudioEngine* audioEngine,
                                        juce::String& outError);
};

} // namespace openwav
