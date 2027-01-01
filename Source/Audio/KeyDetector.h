#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_audio_basics/juce_audio_basics.h>
 #include <juce_core/juce_core.h>
#endif

namespace openwav
{

struct KeyDetectionResult
{
    bool valid { false };
    juce::String keyTag;      // OWMB tag format, e.g. "#Key_A_Minor", "#Key_C_Major"
    juce::String displayName; // Human-readable, e.g. "A Minor", "C Major"
    juce::String camelotCode; // Harmonic mixing code, e.g. "8A", "8B"
    int rawKeyEnum { 24 };    // KeyFinder::key_t (24 == SILENCE)
};

class KeyDetector
{
public:
    // Offline musical key detection powered by libKeyFinder + FFTW3.
    // Analyses up to maxSeconds (default 45s) from the middle/beginning of the buffer.
    // Thread-safe: guards FFTW planner creation via an internal mutex.
    static KeyDetectionResult detectKey(const juce::AudioBuffer<float>& buffer,
                                        double sampleRate,
                                        double maxSeconds = 45.0);

    static KeyDetectionResult detectKey(const float* monoSamples,
                                        int numSamples,
                                        double sampleRate,
                                        double maxSeconds = 45.0);

    // Format helpers converting between "#Key_A_Minor" and "A Minor" / "8A"
    static juce::String formatKeyTagForDisplay(const juce::String& keyTag);
    static juce::String camelotCodeForKeyTag(const juce::String& keyTag);
};

} // namespace openwav
