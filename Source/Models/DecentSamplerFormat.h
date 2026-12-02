#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
 #include <juce_audio_formats/juce_audio_formats.h>
#endif

#include "PluginState.h"
#include <map>

namespace openwav
{

class AudioEngine;

class DecentSamplerFormat
{
public:
    struct ResolvedZoneAsset
    {
        SampleMapZoneState zone;
        juce::String relativeSamplePath; // Forward-slash relative path inside preset/bundle (e.g. "Samples/C4_rr1.wav")
        juce::int64 totalFrames { 0 };
        double sampleRate { 44100.0 };
    };

    // Build a complete <DecentSampler> XML tree from SampleMapState and resolved sample paths/frame counts.
    static std::unique_ptr<juce::XmlElement> buildPresetXml(
        const SampleMapState& state,
        const std::vector<ResolvedZoneAsset>& resolvedZones,
        const juce::String& presetTitle,
        const juce::String& relativeBgImagePath = {},
        const std::map<juce::String, juce::String>& relativeKnobFilmstrips = {});

    // Export a standalone .dspreset XML file plus a companion Samples/ folder containing all mapped audio files.
    static bool exportPresetWithSamples(
        const SampleMapState& state,
        const juce::File& targetDspresetFile,
        AudioEngine* audioEngine,
        juce::String& outError);

    // Export a self-contained .dslibrary (DecentSampler library archive) containing .dspreset, DSInfo.xml, Samples/, and Artwork/.
    static bool exportDsLibrary(
        const SampleMapState& state,
        const juce::File& targetDsLibraryFile,
        AudioEngine* audioEngine,
        juce::String& outError);

    // Parse a .dspreset XML file or .dslibrary archive into OWMB's SampleMapState (preserving RR groups, loops, envelopes, and OWMB metadata).
    static bool parseFile(
        const juce::File& file,
        SampleMapState& outState,
        juce::String& outError);

    // Discover all valid .dspreset files belonging to the same extracted bundle (.zip / .dslibrary) or sibling Presets folder.
    static juce::Array<juce::File> discoverBundlePresets(
        const juce::File& activePresetFile,
        const juce::File& explicitRootDir = {});

    static bool isDecentSamplerXml(const juce::XmlElement& root);
};

} // namespace openwav
