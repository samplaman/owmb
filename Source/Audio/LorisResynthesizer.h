#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_audio_basics/juce_audio_basics.h>
 #include <juce_audio_formats/juce_audio_formats.h>
 #include <juce_core/juce_core.h>
#endif

#include <vector>
#include <memory>
#include <functional>
#include <atomic>
#include <thread>
#include <string>

namespace openwav
{

struct ResynthesizedZone
{
    juce::File audioFile;
    juce::String sampleName;
    int rootNote { 60 };
    int keyLow { 48 };
    int keyHigh { 72 };
    int velLow { 0 };
    int velHigh { 127 };
    int roundRobinIndex { 1 };
    bool isReleaseTrigger { false };
    int mapPlacementMode { 0 }; // 0 = Replace Map, 1 = Append/Layer on Map, 2 = Add as Release Layer
    double sampleRate { 44100.0 };
    int numChannels { 1 };
    int numSamples { 0 };
    bool isLooping { false };
    bool loopMarkersSet { false };
    double loopInRatio { 0.0 };
    double loopOutRatio { 1.0 };
    double loopCrossfadeMs { 0.0 };
    float fineTuneCents { 0.0f };
};

struct RoundRobinSourceZone
{
    juce::File sourceFile;
    juce::String sampleName;
    int rootNote { 60 };
    int keyLow { 48 };
    int keyHigh { 72 };
    int velLow { 0 };
    int velHigh { 127 };
    int existingRoundRobinIndex { 1 };
    bool isReleaseTrigger { false };
    bool isLooping { false };
    bool loopMarkersSet { false };
    double loopInRatio { 0.0 };
    double loopOutRatio { 1.0 };
    double loopCrossfadeMs { 0.0 };
    float fineTuneCents { 0.0f };
};

struct LorisResynthesisConfig
{
    juce::File sourceFile;
    juce::AudioBuffer<float> sourceBuffer;
    double sampleRate { 44100.0 };
    juce::String baseSampleName { "Resynthesized" };

    int rootNote { 60 };             // MIDI 0-127
    bool autoDetectRoot { true };    // Calculate root pitch if true
    int minNote { 36 };              // C2
    int maxNote { 84 };              // C6
    int noteStride { 3 };            // 1 = chromatic, 2 = whole tone, 3 = minor 3rd, 12 = octave

    // Sample Mapper Multi-Layer Generation
    int velocityLayers { 1 };        // 1..4 acoustic spectral velocity layers
    int roundRobinCount { 1 };       // 1..6 organic partial-varied Round-Robin takes per zone
    int mapPlacementMode { 0 };      // 0 = Replace Current Map, 1 = Layer/Append, 2 = Add as Release Triggers

    // Spectral / Formant / Harmonic Sculpting
    bool preserveFormants { true };  // Keep spectral formant envelope stationary
    float formantShiftSemitones { 0.0f }; // -12.0 .. +12.0 semitones formant warp
    int harmonicMode { 0 };          // 0 = Natural, 1 = Odd (Hollow), 2 = Even (Warm), 3 = Pure Low, 4 = Bell Inharmonic, 5 = Octave Shimmer
    float noisinessScale { 1.0f };   // 0.0 (Pure Sinusoidal) .. 2.0 (Breathy / Noise-Enhanced)
    float stereoSpread { 0.0f };     // 0.0 .. 1.0 (Stereo partial panning + unison micro-detune)

    // Temporal / Envelope Sculpting
    float timeStretchRatio { 1.0f }; // 0.25x .. 4.0x duration
    bool preserveAttackTransient { true }; // Keep first ~45ms transient unstretched via Loris::Dilator
    bool keyScaleDecay { false };    // Higher notes decay naturally faster like acoustic strings/pianos
    float gainDb { 0.0f };           // Post-synthesis gain adjustment

    double freqResolutionHz { 0.0 }; // 0.0 = auto based on root note
    double windowWidthHz { 0.0 };    // 0.0 = auto based on resolution
    double freqDriftHz { 0.0 };      // 0.0 = auto based on resolution

    bool enableLooping { false };
    bool hasSourceLoopPoints { false };
    double loopInRatio { 0.0 };
    double loopOutRatio { 1.0 };
    double loopCrossfadeMs { 25.0 };

    juce::File outputDirectory;      // Directory to write generated WAV files
};

class LorisResynthesizer
{
public:
    LorisResynthesizer();
    ~LorisResynthesizer();

    static int detectRootMidiNote(const juce::AudioBuffer<float>& buffer, double sampleRate);
    static juce::String getMidiNoteName(int midiNoteNumber, bool includeOctave = true);

    // Quick synchronous single-note render for auditioning settings inside the Loris dialog
    static bool renderSingleNotePreview(const LorisResynthesisConfig& config,
                                        int targetMidiNote,
                                        juce::AudioBuffer<float>& outBuffer,
                                        double& outSampleRate,
                                        juce::String& outError);

    // Synthesize `additionalTakes` new organic partial-varied Round-Robin WAVs directly
    // from one sample zone at its original pitch (no cross-note pitch shifting),
    // preserving key/velocity ranges, loop points, and metadata.
    // Assigns roundRobinIndex starting at `startingRrIndex` (e.g. maxExistingRR + 1).
    // If maxDetuneCents > 0, assigns a subtle alternating/varied ±cents offset to each take's fineTuneCents.
    static bool generateRoundRobinTakesForZone(const RoundRobinSourceZone& src,
                                               int additionalTakes,
                                               int startingRrIndex,
                                               const juce::File& outputDirectory,
                                               std::vector<ResynthesizedZone>& outZones,
                                               juce::String& outError,
                                               float maxDetuneCents = 0.0f);

    void cancel();
    bool isRunning() const { return processing.load(std::memory_order_relaxed); }

    // Run resynthesis asynchronously on a background thread
    void startResynthesis(
        const LorisResynthesisConfig& config,
        std::function<void(float progress, const juce::String& statusText)> progressCallback,
        std::function<void(const std::vector<ResynthesizedZone>& zones, bool success, const juce::String& errorMsg)> completionCallback);

private:
    void runProcessing(
        LorisResynthesisConfig config,
        std::function<void(float, const juce::String&)> progressCallback,
        std::function<void(const std::vector<ResynthesizedZone>&, bool, const juce::String&)> completionCallback);

    std::atomic<bool> processing { false };
    std::atomic<bool> cancelRequested { false };
    std::unique_ptr<std::thread> workerThread;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LorisResynthesizer)
};

} // namespace openwav
