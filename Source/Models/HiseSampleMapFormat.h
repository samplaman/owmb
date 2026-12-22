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

class HiseSampleMapFormat
{
public:
    // Quick check: returns true if the XML element is a HISE <samplemap> document.
    static bool isHiseSampleMapXml(const juce::XmlElement& xml);

    // Quick check: returns true if the file is an XML file whose root element is a HISE <samplemap>.
    static bool isHiseSampleMapFile(const juce::File& file);

    // Parse a HISE samplemap (.xml / .samplemap) into SampleMapState.
    // Resolves {PROJECT_FOLDER} and relative sample paths against the samplemap directory
    // and standard HISE sibling Samples/ folders.
    // Returns false with a clear error message if the map uses an unreadable HLAC monolith (.ch1/.hr1).
    static bool parseFile(const juce::File& file,
                          SampleMapState& outState,
                          juce::String& outError);

    // Export SampleMapState into a HISE samplemap XML file alongside a Samples/ folder
    // referencing audio files via {PROJECT_FOLDER}<relativePath>.
    static bool exportPresetWithSamples(const SampleMapState& state,
                                        const juce::File& targetXmlFile,
                                        AudioEngine* audioEngine,
                                        juce::String& outError);
};

} // namespace openwav
