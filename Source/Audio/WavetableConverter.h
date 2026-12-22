#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
 #include <juce_audio_basics/juce_audio_basics.h>
 #include <juce_audio_formats/juce_audio_formats.h>
#endif

#include <vector>

namespace openwav
{

struct WavetableZoneInput
{
    juce::File audioFile;
    juce::String name;
    int rootNote { 60 };
    int keyLow { 0 };
    int keyHigh { 127 };
    int velLow { 0 };
    int velHigh { 127 };
};

/**
 * Converts Sample Map zones into Serum/Vital/Surge/OWMB-compatible
 * single-cycle wavetables (2048 samples per frame) with FFT phase alignment
 * and smooth morph frames between zones.
 */
class WavetableConverter
{
public:
    static constexpr int kFftOrder = 11;
    static constexpr int kFrameSize = 1 << kFftOrder; // 2048 samples per frame

    // Extract `numFrames` phase-aligned, DC-free, peak-normalized 2048-sample cycles
    // spanning the active envelope of one audio sample.
    static bool extractPhaseAlignedFrames(const juce::File& audioFile,
                                          int rootNoteHint,
                                          int numFrames,
                                          std::vector<std::vector<float>>& outFrames,
                                          juce::String& outError);

    // Export one evolving wavetable WAV per sample zone into `outputDirectory`.
    static bool exportPerSampleWavetables(const std::vector<WavetableZoneInput>& zones,
                                          const juce::File& outputDirectory,
                                          int framesPerSample,
                                          int& outExportedFiles,
                                          juce::String& outError);

    // Sort all zones (by pitch or velocity), extract phase-aligned frames per zone,
    // insert optional morphed transition frames between zones, and write one combined
    // 2048 x totalFrames mono WAV file.
    static bool exportCombinedWavetable(const std::vector<WavetableZoneInput>& zones,
                                        const juce::File& outputWavFile,
                                        int framesPerSample,
                                        bool sortByVelocity,
                                        int morphFramesBetweenZones,
                                        int& outTotalFrames,
                                        juce::String& outError);
};

} // namespace openwav
