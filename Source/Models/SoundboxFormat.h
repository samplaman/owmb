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
    // Quick check: returns true if the file has a .sbpack or .sbp extension.
    static bool isSoundboxFile(const juce::File& file);

    // Quick check: returns true if the file begins with a standard unencrypted ZIP signature (PK\x03\x04).
    static bool isUnencryptedZipArchive(const juce::File& file);

    // Parse an unencrypted user-created Audiomodern Soundbox pack (.sbpack) or preset (.sbp)
    // into SampleMapState. Extracts pack audio assets into OpenWav's ImportedMaps cache.
    // Returns false with a clear error message if the pack is encrypted or unreadable.
    static bool parseFile(const juce::File& file,
                          SampleMapState& outState,
                          juce::String& outError);

    // Parse an individual unencrypted .sbp / JSON / XML Soundbox preset file,
    // optionally resolving relative sample paths against sampleSearchRoot.
    static bool parsePresetFile(const juce::File& presetFile,
                                const juce::File& sampleSearchRoot,
                                SampleMapState& outState,
                                juce::String& outError);
};

} // namespace openwav
