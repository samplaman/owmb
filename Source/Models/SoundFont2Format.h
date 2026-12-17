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

class SoundFont2Format
{
public:
    // Quick header check: returns true if the file begins with RIFF....sfbk.
    static bool isSoundFont2File(const juce::File& file);

    // Parse a SoundFont 2 (.sf2) file into SampleMapState, extracting referenced PCM samples
    // (automatically re-interleaving linked L/R stereo pairs) into cached WAV files for OWMB playback.
    static bool parseFile(const juce::File& sf2File,
                          SampleMapState& outState,
                          juce::String& outError);

    // Export SampleMapState as a self-contained SoundFont 2.01 (.sf2) binary file
    // (16-bit PCM sdta + full pdta presets/instruments/stereo-linked samples, key/vel ranges, loops, tuning, and ADSR).
    static bool exportPresetWithSamples(const SampleMapState& state,
                                        const juce::File& targetSf2File,
                                        AudioEngine* audioEngine,
                                        juce::String& outError);
};

} // namespace openwav
