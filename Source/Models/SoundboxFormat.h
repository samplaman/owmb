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

class SoundboxFormat
{
public:
    // Quick check: returns true if the file has a .sbpack, .sbp, or .sbset extension.
    static bool isSoundboxFile(const juce::File& file);

    // Quick check: returns true if the file begins with a standard unencrypted ZIP signature (PK\x03\x04).
    static bool isUnencryptedZipArchive(const juce::File& file);

    // Parse an unencrypted Audiomodern Soundbox pack (.sbpack) or preset (.sbp / .sbset)
    // into SampleMapState. Extracts pack audio assets into OpenWav's ImportedMaps cache.
    // Returns false with a clear error message if the pack is encrypted or unreadable.
    static bool parseFile(const juce::File& file,
                          SampleMapState& outState,
                          juce::String& outError);

    // Parse an individual unencrypted .sbset / .sbp / JSON / XML Soundbox preset file,
    // optionally resolving relative sample paths and pack.amx against sampleSearchRoot.
    static bool parsePresetFile(const juce::File& presetFile,
                                const juce::File& sampleSearchRoot,
                                SampleMapState& outState,
                                juce::String& outError);

    // Export a SampleMapState into an unencrypted native Audiomodern Soundbox .sbpack ZIP archive
    // containing pack.amx, _presets/p0.sbset, and _samples/s0..sN.
    static bool exportToPack(const SampleMapState& state,
                             const juce::File& outputSbpackFile,
                             juce::String& outError);
};

} // namespace openwav
