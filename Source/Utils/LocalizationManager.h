#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
#endif

#include <vector>

namespace openwav
{

struct LanguageEntry
{
    juce::String code;        // e.g. "en", "es", "fr", "de", or "custom:<filename>"
    juce::String displayName; // e.g. "English (Default)", "Español"
    bool isBuiltIn { true };
    juce::File externalFile;
};

class LocalizationManager
{
public:
    static LocalizationManager& instance();

    // Returns all built-in languages + any custom .txt packs in ~/Documents/OWMB_Languages/
    std::vector<LanguageEntry> getAvailableLanguages() const;

    // Applies the requested language code ("en" resets to default English).
    // Returns true if the language was found and applied.
    bool setLanguage(const juce::String& code);

    juce::String getCurrentLanguageCode() const { return currentCode; }
    juce::String getLanguageDisplayName(const juce::String& code) const;

    // External community translation folder
    static juce::File getLanguagesDirectory();

    // Writes an English starter template .txt file to ~/Documents/OWMB_Languages/OWMB_Template_en.txt
    static juce::File exportEnglishTemplate();

    // Shorthand wrapper around JUCE's TRANS macro
    static juce::String tr(const juce::String& englishText) { return TRANS(englishText); }

private:
    LocalizationManager() = default;
    static juce::String getBuiltInPackText(const juce::String& code);

    juce::String currentCode { "en" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LocalizationManager)
};

} // namespace openwav
