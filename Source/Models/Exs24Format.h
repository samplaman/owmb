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

class Exs24Format
{
public:
    // Quick header check: returns true if the file begins with a valid EXS24 block magic (SOBT/SOBJ/TBOS/JBOS).
    static bool isExs24File(const juce::File& file);

    // Parse an Apple Logic EXS24 / Sampler (.exs) instrument into OWMB's SampleMapState.
    // Supports big-endian and little-endian variants, 0x80-flagged sizes, zones, groups
    // (round-robin chains, release triggers, velocity ranges, volume), sample trims,
    // loop points/crossfades, global ADSR parameters, and smart sample file resolution.
    static bool parseFile(const juce::File& exsFile,
                          SampleMapState& outState,
                          juce::String& outError);

    // Export SampleMapState as a Logic Pro / EXS24 (.exs) instrument alongside a companion
    // "<Name> Samples/" folder of PCM WAV audio files (preserving key/velocity ranges,
    // tuning, gain, sample trim, loop points, round-robin group chains, release triggers, and ADSR).
    static bool exportPresetWithSamples(const SampleMapState& state,
                                        const juce::File& targetExsFile,
                                        AudioEngine* audioEngine,
                                        juce::String& outError);
};

} // namespace openwav
