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

class BitwigMultisampleFormat
{
public:
    // Parse a Bitwig Studio / Studio One .multisample (ZIP containing multisample.xml + audio files) into SampleMapState.
    static bool parseFile(const juce::File& multisampleFile,
                          SampleMapState& outState,
                          juce::String& outError);

    // Export SampleMapState as a self-contained Bitwig / Studio One .multisample archive (STORED ZIP with multisample.xml + WAVs).
    static bool exportPresetWithSamples(const SampleMapState& state,
                                        const juce::File& targetFile,
                                        AudioEngine* audioEngine,
                                        juce::String& outError);
};

} // namespace openwav
