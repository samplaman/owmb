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
    struct PresetInfo
    {
        uint16_t bank { 0 };
        uint16_t program { 0 };
        juce::String name;
    };

    // Quick header check: returns true if the file begins with RIFF....sfbk.
    static bool isSoundFont2File(const juce::File& file);

    // Virtual preset reference helpers for storing SF2 bank/program selections
    // inside SampleMapState::instrument.bundledPresetPaths.
    // Format: "<fullPath>#sf2preset:<bank>:<program>:<name>"
    static juce::String makePresetRef(const juce::File& sf2File,
                                      uint16_t bank,
                                      uint16_t program,
                                      const juce::String& name);
    static bool isPresetRef(const juce::String& ref);
    static bool parsePresetRef(const juce::String& ref,
                               juce::File& outSf2File,
                               uint16_t& outBank,
                               uint16_t& outProgram,
                               juce::String& outName);
    static juce::String getDisplayNameForPresetRef(const juce::String& ref);
    static bool presetRefFileExists(const juce::String& ref);

    // Parse a SoundFont 2 (.sf2) file into SampleMapState, extracting referenced PCM samples
    // (automatically re-interleaving linked L/R stereo pairs) into cached WAV files for OWMB playback.
    // When targetBank >= 0 && targetProgram >= 0, selects that preset if present and playable;
    // otherwise selects the first non-empty preset sorted by bank and program.
    // Populates outState.instrument.bundledPresetPaths when multiple playable presets exist.
    static bool parseFile(const juce::File& sf2File,
                          SampleMapState& outState,
                          juce::String& outError,
                          int targetBank = -1,
                          int targetProgram = -1);

    // Convenience helper to parse an SF2 preset reference string produced by makePresetRef().
    static bool parsePresetRefFile(const juce::String& presetRef,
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
