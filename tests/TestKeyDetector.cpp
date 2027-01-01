#include "TestFramework.h"

#include "../Source/Audio/KeyDetector.h"

#include <cmath>

namespace
{
juce::AudioBuffer<float> makeChordBuffer(const std::vector<double>& freqsHz, double sampleRate, double seconds)
{
    const int numSamples = static_cast<int>(sampleRate * seconds);
    juce::AudioBuffer<float> buf(1, numSamples);
    float* out = buf.getWritePointer(0);
    const float amp = 0.4f / static_cast<float>(freqsHz.size());

    for (int i = 0; i < numSamples; ++i)
    {
        const double t = static_cast<double>(i) / sampleRate;
        double sum = 0.0;
        for (double f : freqsHz)
        {
            sum += std::sin(2.0 * juce::MathConstants<double>::pi * f * t);
            sum += 0.35 * std::sin(4.0 * juce::MathConstants<double>::pi * f * t);
            sum += 0.15 * std::sin(6.0 * juce::MathConstants<double>::pi * f * t);
        }
        out[i] = static_cast<float>(sum) * amp;
    }
    return buf;
}
} // namespace

OW_TEST("KeyDetector", silentBufferReturnsInvalid)
{
    juce::AudioBuffer<float> silent(1, 44100 * 2);
    silent.clear();
    const auto res = openwav::KeyDetector::detectKey(silent, 44100.0);
    OW_CHECK(!res.valid);
    return true;
}

OW_TEST("KeyDetector", detectsCMajorChord)
{
    // C4, E4, G4 (C major triad)
    const auto buf = makeChordBuffer({ 261.6256, 329.6276, 391.9954 }, 44100.0, 3.0);
    const auto res = openwav::KeyDetector::detectKey(buf, 44100.0);
#if defined(OWMB_HAS_KEYFINDER)
    OW_CHECK(res.valid);
    OW_CHECK_EQ(res.keyTag, juce::String("#Key_C_Major"));
    OW_CHECK_EQ(res.camelotCode, juce::String("8B"));
#else
    OW_CHECK(!res.valid);
#endif
    return true;
}

OW_TEST("KeyDetector", detectsAMinorChord)
{
    // A3, C4, E4 (A minor triad)
    const auto buf = makeChordBuffer({ 220.0, 261.6256, 329.6276 }, 44100.0, 3.0);
    const auto res = openwav::KeyDetector::detectKey(buf, 44100.0);
#if defined(OWMB_HAS_KEYFINDER)
    OW_CHECK(res.valid);
    OW_CHECK_EQ(res.keyTag, juce::String("#Key_A_Minor"));
    OW_CHECK_EQ(res.camelotCode, juce::String("8A"));
#else
    OW_CHECK(!res.valid);
#endif
    return true;
}

OW_TEST("KeyDetector", formatsDisplayAndCamelot)
{
    OW_CHECK_EQ(openwav::KeyDetector::formatKeyTagForDisplay("#Key_A_Minor"), juce::String("A Minor"));
    OW_CHECK_EQ(openwav::KeyDetector::formatKeyTagForDisplay("#Key_F#_Major"), juce::String("F# Major"));
    OW_CHECK_EQ(openwav::KeyDetector::camelotCodeForKeyTag("#Key_A_Minor"), juce::String("8A"));
    OW_CHECK_EQ(openwav::KeyDetector::camelotCodeForKeyTag("#Key_C_Major"), juce::String("8B"));
    OW_CHECK_EQ(openwav::KeyDetector::camelotCodeForKeyTag("#Key_F#_Minor"), juce::String("11A"));
    return true;
}
