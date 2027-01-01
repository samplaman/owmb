#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
 #include <juce_graphics/juce_graphics.h>
 #include <juce_audio_basics/juce_audio_basics.h>
 #include <juce_dsp/juce_dsp.h>
#endif

#include <vector>
#include <memory>
#include <atomic>
#include <map>
#include <array>
#include <cmath>
#include <cstdint>
#include <algorithm>
#include "WaveScriptDSP.h"

namespace openwav
{

enum class PerformanceEffectType : int
{
    Reverb = 0,
    Delay,
    Filter,
    Distortion,
    Chorus,
    Compressor,
    Bitcrusher,
    ParametricEQ,
    PitchShifter,
    Tremolo,
    Phaser,
    Flanger,
    StereoImager,
    AutoWah,
    RingModulator,
    AmpCabinet,
    ADSREnvelope,
    Granulator,
    ShimmerReverb,
    TapeFlutter,
    TransientShaper,
    ScriptDSP,
    MidiChordProgression,
    MidiLFO,
    ConvolutionReverb,
    MidiArpeggiator,
    SfxGenerator,
    WavetableSynth,
    DaisySynth,
    TinySoundFont
};

struct EffectParamInfo
{
    juce::String id;
    juce::String name;
    float minValue { 0.0f };
    float maxValue { 1.0f };
    float defaultValue { 0.5f };
    juce::String suffix;
    bool isInt { false };
    juce::StringArray choiceLabels;
};

// ─────────────────────────────────────────────────────────────────────────────
//  Base Rack Effect
// ─────────────────────────────────────────────────────────────────────────────
class RackEffectBase
{
public:
    virtual ~RackEffectBase() = default;

    virtual void prepare(double sampleRate, int maxBlockSize) = 0;
    virtual void reset() = 0;
    virtual void process(juce::AudioBuffer<float>& buffer) = 0;

    virtual PerformanceEffectType getType() const = 0;
    virtual juce::String getName() const = 0;
    virtual juce::Colour getAccentColour() const = 0;

    virtual std::vector<EffectParamInfo> getParameterInfos() const = 0;
    virtual void setParameter(const juce::String& paramId, float value) = 0;
    virtual float getParameter(const juce::String& paramId) const = 0;

    virtual juce::StringArray getPresetNames() const = 0;
    virtual void loadPreset(int presetIndex) = 0;

    void setBypassed(bool b) { isBypassed.store(b, std::memory_order_relaxed); }
    bool getBypassed() const { return isBypassed.load(std::memory_order_relaxed); }

    juce::String getId() const { return instanceId; }
    void setId(const juce::String& id) { instanceId = id; }

    virtual float getTelemetryMeter() const { return 0.0f; }

protected:
    std::atomic<bool> isBypassed { false };
    juce::String instanceId { juce::Uuid().toString() };
    double currentSampleRate { 44100.0 };
};

// ─────────────────────────────────────────────────────────────────────────────
//  1. Studio Reverb
// ─────────────────────────────────────────────────────────────────────────────
class RackReverb : public RackEffectBase
{
public:
    RackReverb();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::Reverb; }
    juce::String getName() const override { return "Studio Reverb"; }
    juce::Colour getAccentColour() const override { return juce::Colour(155, 89, 182); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    juce::Reverb reverb;
    juce::Reverb::Parameters params;
    std::atomic<float> roomSize { 0.6f };
    std::atomic<float> damping { 0.4f };
    std::atomic<float> width { 1.0f };
    std::atomic<float> mix { 0.35f };
    std::atomic<float> preDelayMs { 10.0f };

    juce::AudioBuffer<float> dryCopy;
    std::vector<float> preDelayLineL, preDelayLineR;
    size_t preDelayWritePos { 0 };
};

// ─────────────────────────────────────────────────────────────────────────────
//  2. Stereo Tape / Ping-Pong Delay
// ─────────────────────────────────────────────────────────────────────────────
class RackDelay : public RackEffectBase
{
public:
    RackDelay();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::Delay; }
    juce::String getName() const override { return "Stereo Delay"; }
    juce::Colour getAccentColour() const override { return juce::Colour(0, 210, 255); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> timeMs { 350.0f };
    std::atomic<float> feedback { 0.45f };
    std::atomic<float> dampFreqHz { 4500.0f };
    std::atomic<float> pingPong { 0.5f };
    std::atomic<float> mix { 0.35f };

    std::vector<float> delayBufferL;
    std::vector<float> delayBufferR;
    size_t writePos { 0 };
    float dampFilterL { 0.0f };
    float dampFilterR { 0.0f };
    juce::AudioBuffer<float> dryCopy;
};

// ─────────────────────────────────────────────────────────────────────────────
//  3. Multi-Mode SVF Filter
// ─────────────────────────────────────────────────────────────────────────────
class RackFilter : public RackEffectBase
{
public:
    RackFilter();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::Filter; }
    juce::String getName() const override { return "Multi-Mode Filter"; }
    juce::Colour getAccentColour() const override { return juce::Colour(46, 204, 113); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> cutoffHz { 1800.0f };
    std::atomic<float> resonance { 1.5f };
    std::atomic<float> mode { 0.0f }; // 0: LowPass, 1: HighPass, 2: BandPass, 3: Notch
    std::atomic<float> drive { 1.0f };
    std::atomic<float> mix { 1.0f };

    // State-Variable Filter states for stereo
    float s1_L { 0.0f }, s2_L { 0.0f };
    float s1_R { 0.0f }, s2_R { 0.0f };
    juce::AudioBuffer<float> dryCopy;
};

// ─────────────────────────────────────────────────────────────────────────────
//  4. Analog Saturation & Overdrive
// ─────────────────────────────────────────────────────────────────────────────
class RackDistortion : public RackEffectBase
{
public:
    RackDistortion();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::Distortion; }
    juce::String getName() const override { return "Analog Saturation"; }
    juce::Colour getAccentColour() const override { return juce::Colour(243, 156, 18); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentDriveMeter.load(std::memory_order_relaxed); }

private:
    std::atomic<float> driveDb { 12.0f };
    std::atomic<float> tone { 0.5f };
    std::atomic<float> type { 0.0f }; // 0: Tape, 1: Tube, 2: Overdrive, 3: Fuzz, 4: Hard Clip
    std::atomic<float> outGainDb { 0.0f };
    std::atomic<float> mix { 0.8f };

    mutable std::atomic<float> currentDriveMeter { 0.0f };
    float toneFilterL { 0.0f };
    float toneFilterR { 0.0f };
    juce::AudioBuffer<float> dryCopy;
};

// ─────────────────────────────────────────────────────────────────────────────
//  5. Stereo Chorus & Ensemble
// ─────────────────────────────────────────────────────────────────────────────
class RackChorus : public RackEffectBase
{
public:
    RackChorus();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::Chorus; }
    juce::String getName() const override { return "Stereo Chorus"; }
    juce::Colour getAccentColour() const override { return juce::Colour(233, 30, 99); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> rateHz { 1.2f };
    std::atomic<float> depthMs { 4.0f };
    std::atomic<float> feedback { 0.25f };
    std::atomic<float> stereoWidth { 0.85f };
    std::atomic<float> mix { 0.5f };

    std::vector<float> delayL, delayR;
    size_t writePos { 0 };
    double lfoPhaseL { 0.0 }, lfoPhaseR { juce::MathConstants<double>::halfPi };
    juce::AudioBuffer<float> dryCopy;
};

// ─────────────────────────────────────────────────────────────────────────────
//  6. VCA Studio Compressor
// ─────────────────────────────────────────────────────────────────────────────
class RackCompressor : public RackEffectBase
{
public:
    RackCompressor();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::Compressor; }
    juce::String getName() const override { return "Studio Compressor"; }
    juce::Colour getAccentColour() const override { return juce::Colour(231, 76, 60); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentGainReductionDb.load(std::memory_order_relaxed); }

private:
    std::atomic<float> thresholdDb { -14.0f };
    std::atomic<float> ratio { 4.0f };
    std::atomic<float> attackMs { 12.0f };
    std::atomic<float> releaseMs { 120.0f };
    std::atomic<float> makeupDb { 4.0f };
    std::atomic<float> mix { 1.0f };

    float envDb { -96.0f };
    mutable std::atomic<float> currentGainReductionDb { 0.0f };
    juce::AudioBuffer<float> dryCopy;
};

// ─────────────────────────────────────────────────────────────────────────────
//  7. Vintage Bitcrusher & Lo-Fi
// ─────────────────────────────────────────────────────────────────────────────
class RackBitcrusher : public RackEffectBase
{
public:
    RackBitcrusher();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::Bitcrusher; }
    juce::String getName() const override { return "Vintage Bitcrusher"; }
    juce::Colour getAccentColour() const override { return juce::Colour(241, 196, 15); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> bitDepth { 10.0f };
    std::atomic<float> downsample { 3.0f };
    std::atomic<float> noiseAmount { 0.05f };
    std::atomic<float> postFilterHz { 6000.0f };
    std::atomic<float> mix { 0.7f };

    float holdL { 0.0f }, holdR { 0.0f };
    float sampleCounter { 0.0f };
    float postFilterStateL { 0.0f }, postFilterStateR { 0.0f };
    uint32_t rngState { 123456789 };
    juce::AudioBuffer<float> dryCopy;
};

// ─────────────────────────────────────────────────────────────────────────────
//  8. 3-Band Parametric EQ
// ─────────────────────────────────────────────────────────────────────────────
class RackParametricEQ : public RackEffectBase
{
public:
    RackParametricEQ();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::ParametricEQ; }
    juce::String getName() const override { return "3-Band EQ"; }
    juce::Colour getAccentColour() const override { return juce::Colour(52, 152, 219); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> lowGainDb { 0.0f };
    std::atomic<float> lowFreqHz { 120.0f };
    std::atomic<float> midGainDb { 0.0f };
    std::atomic<float> midFreqHz { 1200.0f };
    std::atomic<float> midQ { 1.2f };
    std::atomic<float> highGainDb { 0.0f };
    std::atomic<float> highFreqHz { 6500.0f };

    struct FilterState { float x1 { 0 }, x2 { 0 }, y1 { 0 }, y2 { 0 }; };
    FilterState lowStateL, lowStateR;
    FilterState midStateL, midStateR;
    FilterState highStateL, highStateR;
};

// ─────────────────────────────────────────────────────────────────────────────
//  9. Pitch Shifter & Harmonizer
// ─────────────────────────────────────────────────────────────────────────────
class RackPitchShifter : public RackEffectBase
{
public:
    RackPitchShifter();
    ~RackPitchShifter() override;
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::PitchShifter; }
    juce::String getName() const override { return "Pitch Harmonizer"; }
    juce::Colour getAccentColour() const override { return juce::Colour(142, 68, 173); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> semitones { 0.0f };
    std::atomic<float> fineTuneCents { 0.0f };
    std::atomic<float> mix { 0.5f };
    std::atomic<float> tonality { 0.5f };

    struct StretchImpl;
    std::unique_ptr<StretchImpl> stretchImpl;

    std::vector<float> delayBufferL, delayBufferR;
    size_t writePos { 0 };
    double readHead1 { 0.0 }, readHead2 { 0.0 };
    float grainSizeSamples { 2048.0f };
    juce::AudioBuffer<float> dryCopy;
    juce::AudioBuffer<float> wetBuf;
};

// ─────────────────────────────────────────────────────────────────────────────
//  10. Tremolo & Auto-Panner
// ─────────────────────────────────────────────────────────────────────────────
class RackTremolo : public RackEffectBase
{
public:
    RackTremolo();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::Tremolo; }
    juce::String getName() const override { return "Tremolo & Panner"; }
    juce::Colour getAccentColour() const override { return juce::Colour(26, 188, 156); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> rateHz { 4.0f };
    std::atomic<float> depth { 0.65f };
    std::atomic<float> shape { 0.0f }; // 0: Sine, 1: Triangle, 2: Square
    std::atomic<float> stereoPhaseDeg { 90.0f }; // 0 = Tremolo, 180 = Auto-Pan
    std::atomic<float> mix { 1.0f };

    double phase { 0.0 };
    juce::AudioBuffer<float> dryCopy;
};

// ─────────────────────────────────────────────────────────────────────────────
//  11. Stereo Analog Phaser
// ─────────────────────────────────────────────────────────────────────────────
class RackPhaser : public RackEffectBase
{
public:
    RackPhaser();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::Phaser; }
    juce::String getName() const override { return "Analog Phaser"; }
    juce::Colour getAccentColour() const override { return juce::Colour(230, 126, 34); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> rateHz { 0.5f };
    std::atomic<float> depth { 0.75f };
    std::atomic<float> feedback { 0.5f };
    std::atomic<float> poles { 1.0f }; // 0: 4-stage, 1: 8-stage, 2: 12-stage
    std::atomic<float> stereoPhaseDeg { 90.0f };
    std::atomic<float> mix { 0.5f };

    double lfoPhase { 0.0 };
    std::array<std::array<float, 12>, 2> allpassStates;
    std::array<float, 2> feedbackBuffer { 0.0f, 0.0f };
    juce::AudioBuffer<float> dryCopy;
};

// ─────────────────────────────────────────────────────────────────────────────
//  12. Tape & BBD Stereo Flanger
// ─────────────────────────────────────────────────────────────────────────────
class RackFlanger : public RackEffectBase
{
public:
    RackFlanger();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::Flanger; }
    juce::String getName() const override { return "Tape Flanger"; }
    juce::Colour getAccentColour() const override { return juce::Colour(52, 152, 219); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> rateHz { 0.25f };
    std::atomic<float> depth { 0.8f };
    std::atomic<float> delayMs { 2.5f };
    std::atomic<float> feedback { 0.65f };
    std::atomic<float> stereoSpread { 0.7f };
    std::atomic<float> mix { 0.5f };

    double lfoPhase { 0.0 };
    std::vector<float> delayLineL, delayLineR;
    size_t writePos { 0 };
    juce::AudioBuffer<float> dryCopy;
};

// ─────────────────────────────────────────────────────────────────────────────
//  13. Stereo Width & Spatial Imager
// ─────────────────────────────────────────────────────────────────────────────
class RackStereoImager : public RackEffectBase
{
public:
    RackStereoImager();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::StereoImager; }
    juce::String getName() const override { return "Stereo Imager"; }
    juce::Colour getAccentColour() const override { return juce::Colour(46, 204, 113); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> width { 1.35f }; // 0 = Mono, 1.0 = Normal, 2.0 = Ultra-Wide
    std::atomic<float> monoBassCutoffHz { 120.0f };
    std::atomic<float> balance { 0.0f }; // -1.0 to +1.0
    std::atomic<float> sideGainDb { 0.0f };
    std::atomic<float> midGainDb { 0.0f };

    // 1-pole high-pass filter state for side channel bass collapse
    float sideHpState { 0.0f };
};

// ─────────────────────────────────────────────────────────────────────────────
//  14. Dynamic Auto-Wah & Envelope Filter
// ─────────────────────────────────────────────────────────────────────────────
class RackAutoWah : public RackEffectBase
{
public:
    RackAutoWah();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::AutoWah; }
    juce::String getName() const override { return "Dynamic Auto-Wah"; }
    juce::Colour getAccentColour() const override { return juce::Colour(241, 196, 15); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> sensitivity { 0.6f };
    std::atomic<float> depth { 0.75f };
    std::atomic<float> resonance { 4.5f };
    std::atomic<float> baseCutoffHz { 350.0f };
    std::atomic<float> attackMs { 12.0f };
    std::atomic<float> releaseMs { 120.0f };
    std::atomic<float> mode { 0.0f }; // 0: Lowpass, 1: Bandpass, 2: Highpass
    std::atomic<float> mix { 0.85f };

    float envFollower { 0.0f };
    float s1[2] { 0.0f, 0.0f };
    float s2[2] { 0.0f, 0.0f };
    juce::AudioBuffer<float> dryCopy;
};

// ─────────────────────────────────────────────────────────────────────────────
//  15. Metallic Ring Modulator
// ─────────────────────────────────────────────────────────────────────────────
class RackRingModulator : public RackEffectBase
{
public:
    RackRingModulator();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::RingModulator; }
    juce::String getName() const override { return "Ring Modulator"; }
    juce::Colour getAccentColour() const override { return juce::Colour(155, 89, 182); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> carrierFreqHz { 440.0f };
    std::atomic<float> waveShape { 0.0f }; // 0: Sine, 1: Triangle, 2: Square
    std::atomic<float> lfoRateHz { 0.0f };
    std::atomic<float> lfoDepth { 0.0f };
    std::atomic<float> mix { 0.6f };

    double carrierPhase { 0.0 };
    double lfoPhase { 0.0 };
    juce::AudioBuffer<float> dryCopy;
};

// ─────────────────────────────────────────────────────────────────────────────
//  16. Vintage Amp & Cabinet Simulator
// ─────────────────────────────────────────────────────────────────────────────
class RackAmpCabinet : public RackEffectBase
{
public:
    RackAmpCabinet();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::AmpCabinet; }
    juce::String getName() const override { return "Amp & Cabinet"; }
    juce::Colour getAccentColour() const override { return juce::Colour(192, 57, 43); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

private:
    std::atomic<float> drive { 0.45f };
    std::atomic<float> bass { 0.5f };
    std::atomic<float> mid { 0.5f };
    std::atomic<float> treble { 0.5f };
    std::atomic<float> presence { 0.5f };
    std::atomic<float> cabinetType { 0.0f }; // 0: British 4x12, 1: Tweed 1x12, 2: Boutique 2x12, 3: Ampeg Bass 8x10, 4: Radio Box
    std::atomic<float> outputGainDb { -2.0f };
    std::atomic<float> mix { 1.0f };

    float sBass[2] { 0.0f, 0.0f };
    float sTreble[2] { 0.0f, 0.0f };
    float sCab[2] { 0.0f, 0.0f };
    juce::AudioBuffer<float> dryCopy;
};

// ─────────────────────────────────────────────────────────────────────────────
//  17. Global ADSR Gain Envelope
// ─────────────────────────────────────────────────────────────────────────────
class RackADSREnvelope : public RackEffectBase
{
public:
    RackADSREnvelope();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::ADSREnvelope; }
    juce::String getName() const override { return "Global ADSR Envelope"; }
    juce::Colour getAccentColour() const override { return juce::Colour(245, 166, 35); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

    float getAttackSec() const { return attackMs.load(std::memory_order_relaxed) / 1000.0f; }
    float getDecaySec() const { return decayMs.load(std::memory_order_relaxed) / 1000.0f; }
    float getSustainLevel() const { return sustainPercent.load(std::memory_order_relaxed) / 100.0f; }
    float getReleaseSec() const { return releaseMs.load(std::memory_order_relaxed) / 1000.0f; }

private:
    std::atomic<float> attackMs { 5.0f };
    std::atomic<float> decayMs { 200.0f };
    std::atomic<float> sustainPercent { 100.0f };
    std::atomic<float> releaseMs { 300.0f };
    std::atomic<float> punchPercent { 0.0f };
    std::atomic<float> gainDb { 0.0f };

    std::atomic<float> currentTelemetryMeter { 0.0f };

    float fastEnv[2] { 0.0f, 0.0f };
    float slowEnv[2] { 0.0f, 0.0f };
};

// ─────────────────────────────────────────────────────────────────────────────
//  18. Live Granulator (Real-Time Ring Buffer + Freeze + Pitch/Spray/Spread)
// ─────────────────────────────────────────────────────────────────────────────
class RackGranulator : public RackEffectBase
{
public:
    RackGranulator();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::Granulator; }
    juce::String getName() const override { return "Live Granulator"; }
    juce::Colour getAccentColour() const override { return juce::Colour(0, 210, 235); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

private:
    struct Grain
    {
        bool active { false };
        double readPos { 0.0 };
        double pitchRatio { 1.0 };
        int ageSamples { 0 };
        int totalSamples { 1 };
        float panL { 1.0f };
        float panR { 1.0f };
    };

    static constexpr int kMaxGrains = 16;
    std::array<Grain, kMaxGrains> grains;

    juce::AudioBuffer<float> ringBuffer;
    int ringSize { 88200 };
    int writePos { 0 };
    double spawnCounter { 0.0 };
    double currentSr { 44100.0 };
    juce::Random rng;

    std::atomic<float> sizeMs { 120.0f };
    std::atomic<float> densityHz { 18.0f };
    std::atomic<float> pitchSemitones { 0.0f };
    std::atomic<float> sprayPercent { 25.0f };
    std::atomic<float> spreadPercent { 65.0f };
    std::atomic<float> freezeState { 0.0f };
    std::atomic<float> mixPercent { 55.0f };
    std::atomic<float> currentTelemetryMeter { 0.0f };
};

// ─────────────────────────────────────────────────────────────────────────────
//  19. Shimmer Reverb (Octave/Fifth Feedback Pitch-Shifted Reverb)
// ─────────────────────────────────────────────────────────────────────────────
class RackShimmerReverb : public RackEffectBase
{
public:
    RackShimmerReverb();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::ShimmerReverb; }
    juce::String getName() const override { return "Shimmer Reverb"; }
    juce::Colour getAccentColour() const override { return juce::Colour(155, 110, 255); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

private:
    juce::dsp::Reverb reverb;
    juce::AudioBuffer<float> pitchDelayBuf;
    int pitchBufSize { 8192 };
    int pitchWritePos { 0 };
    double phaseA { 0.0 };
    double phaseB { 0.5 };
    double currentSr { 44100.0 };
    float fbStateL { 0.0f };
    float fbStateR { 0.0f };

    std::atomic<float> roomSize { 82.0f };
    std::atomic<float> shimmerAmount { 55.0f };
    std::atomic<float> pitchSemi { 12.0f };
    std::atomic<float> damping { 35.0f };
    std::atomic<float> mixPercent { 45.0f };
    std::atomic<float> currentTelemetryMeter { 0.0f };
};

// ─────────────────────────────────────────────────────────────────────────────
//  20. Tape Wow & Flutter (Pitch Drift + Warm Tape Saturation + Tone)
// ─────────────────────────────────────────────────────────────────────────────
class RackTapeFlutter : public RackEffectBase
{
public:
    RackTapeFlutter();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::TapeFlutter; }
    juce::String getName() const override { return "Tape Wow & Flutter"; }
    juce::Colour getAccentColour() const override { return juce::Colour(235, 130, 70); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

private:
    juce::AudioBuffer<float> delayBuf;
    int delayBufSize { 8192 };
    int writePos { 0 };
    double wowPhase { 0.0 };
    double flutterPhase { 0.0 };
    double currentSr { 44100.0 };
    float lpStateL { 0.0f };
    float lpStateR { 0.0f };

    std::atomic<float> wowAmount { 35.0f };
    std::atomic<float> flutterAmount { 25.0f };
    std::atomic<float> warmthAmount { 40.0f };
    std::atomic<float> toneHz { 9500.0f };
    std::atomic<float> mixPercent { 80.0f };
    std::atomic<float> currentTelemetryMeter { 0.0f };
};

// ─────────────────────────────────────────────────────────────────────────────
//  21. Transient Shaper (Attack Punch & Sustain Sculptor)
// ─────────────────────────────────────────────────────────────────────────────
class RackTransientShaper : public RackEffectBase
{
public:
    RackTransientShaper();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::TransientShaper; }
    juce::String getName() const override { return "Transient Shaper"; }
    juce::Colour getAccentColour() const override { return juce::Colour(60, 220, 140); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

private:
    double currentSr { 44100.0 };
    float fastEnvL { 0.0f }, fastEnvR { 0.0f };
    float slowEnvL { 0.0f }, slowEnvR { 0.0f };
    float sustainEnvL { 0.0f }, sustainEnvR { 0.0f };

    std::atomic<float> attackAmt { 35.0f };
    std::atomic<float> sustainAmt { 0.0f };
    std::atomic<float> outputDb { 0.0f };
    std::atomic<float> mixPercent { 100.0f };
    std::atomic<float> currentTelemetryMeter { 0.0f };
};

// ─────────────────────────────────────────────────────────────────────────────
//  22. WaveScript User DSP Module (Real-Time Bytecode Audio Scripting Engine)
// ─────────────────────────────────────────────────────────────────────────────
class RackScriptDSP : public RackEffectBase
{
public:
    RackScriptDSP();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::ScriptDSP; }
    juce::String getName() const override;
    juce::Colour getAccentColour() const override { return juce::Colour(16, 185, 129); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

    WaveScriptCompileResult compileAndSetScript(const juce::String& newSourceCode, bool applyParamDefaults = false);
    juce::String getScriptSourceCode() const;
    juce::String getScriptTitle() const;
    int getActivePresetIndex() const;
    WaveScriptCompileResult getLastCompileResult() const;

private:
    mutable juce::SpinLock programLock;
    std::shared_ptr<const WaveScriptProgram> activeProgram;
    std::atomic<bool> pendingInitFlag { true };

    mutable juce::CriticalSection uiMetaLock;
    juce::String currentSourceCode;
    juce::String cachedScriptTitle { "WaveScript DSP" };
    std::array<WaveScriptParamSpec, 4> cachedParamSpecs;
    WaveScriptCompileResult lastCompileResult;

    WaveScriptRuntimeState runtime;
    std::array<std::atomic<float>, 4> paramValues { 9.5f, 30.0f, 7800.0f, -1.5f };
    std::atomic<float> mixPercent { 100.0f };
    std::atomic<float> currentTelemetryMeter { 0.0f };
};

// ─────────────────────────────────────────────────────────────────────────────
//  23. MIDI Chord Progression Generator / Harmonizer (Real-Time MIDI FX)
// ─────────────────────────────────────────────────────────────────────────────
class RackMidiChordProgression : public RackEffectBase
{
public:
    RackMidiChordProgression();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>&) override {}
    void processMidiBlock(juce::MidiBuffer& midiMessages, int numSamples, double sampleRate, double hostBpm, bool hostPlaying);

    PerformanceEffectType getType() const override { return PerformanceEffectType::MidiChordProgression; }
    juce::String getName() const override { return "MIDI Chord Progression"; }
    juce::Colour getAccentColour() const override { return juce::Colour(56, 189, 248); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

private:
    static constexpr int kMaxChordNotes = 8;
    struct ActiveChordNote
    {
        std::array<int8_t, kMaxChordNotes> notes {};
        uint8_t count { 0 };
    };

    int buildChordForNote(int inputNote, std::array<int8_t, kMaxChordNotes>& outNotes) const;
    int quantizeNoteToScale(int note, int rootNote, int scaleMode) const;

    std::array<std::array<ActiveChordNote, 128>, 16> activeInputNotes {};
    double currentSr { 44100.0 };
    double stepSampleAccum { 0.0 };
    std::atomic<int> currentStep { 0 };
    std::atomic<float> currentTelemetryMeter { 0.0f };

    // Parameters
    std::atomic<float> progressionIdx { 1.0f }; // 0=Static, 1=Pop I-V-vi-IV, ...
    std::atomic<float> chordTypeIdx { 0.0f };   // 0=Maj, 1=Min, ...
    std::atomic<float> rootKeyIdx { 0.0f };     // 0=C .. 11=B
    std::atomic<float> scaleModeIdx { 1.0f };   // 0=Off, 1=Major, 2=Minor, 3=Dorian, 4=Pentatonic
    std::atomic<float> inversionVal { 0.0f };   // -2 .. +2
    std::atomic<float> stepModeIdx { 0.0f };    // 0=Per Note, 1=1 Bar, 2=2 Beats
    std::atomic<float> velScalePct { 85.0f };   // 25% .. 125%
};

// ─────────────────────────────────────────────────────────────────────────────
//  24. Mappable MIDI & Rack Parameter LFO (Real-Time Modulation Source)
// ─────────────────────────────────────────────────────────────────────────────
class RackMidiLFO : public RackEffectBase
{
public:
    RackMidiLFO();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>&) override {}

    PerformanceEffectType getType() const override { return PerformanceEffectType::MidiLFO; }
    juce::String getName() const override { return "MIDI LFO (Mappable)"; }
    juce::Colour getAccentColour() const override { return juce::Colour(168, 85, 247); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

    // Target mapping API (UI thread sets; audio thread reads lock-free via hashes/atomics)
    void setMappingTarget(const juce::String& effectId,
                          const juce::String& paramId,
                          float minVal,
                          float maxVal,
                          bool isInt,
                          const juce::String& displayLabel);
    void clearMappingTarget();

    juce::String getTargetEffectId() const;
    juce::String getTargetParamId() const;
    juce::String getTargetDisplayLabel() const;
    float getTargetMinVal() const { return targetMinVal.load(std::memory_order_relaxed); }
    float getTargetMaxVal() const { return targetMaxVal.load(std::memory_order_relaxed); }
    bool getTargetIsInt() const { return targetIsInt.load(std::memory_order_relaxed); }

    // Audio-thread LFO advancement (returns normalized 0..1 modulated value)
    float advanceBlock(int numSamples, double sampleRate, const juce::MidiBuffer& midiMessages);
    uint64_t getTargetEffectHash() const { return targetEffectHash.load(std::memory_order_relaxed); }
    void getTargetParamForAudio(juce::String& outParamId, float& outMin, float& outMax, bool& outIsInt) const;
    int getMidiCcNumber() const { return juce::jlimit(1, 127, static_cast<int>(midiCcNum.load(std::memory_order_relaxed) + 0.5f)); }

    static uint64_t fnv1a64(const juce::String& s);

private:
    double currentSr { 44100.0 };
    double phase { 0.0 };
    float shValue { 0.0f };
    bool shTriggered { false };
    uint32_t rngState { 0x12345678u };
    int lastSentCcValue { -1 };
    int lastSentPitchValue { -1 };

    std::atomic<float> currentTelemetryMeter { 0.0f };

    // Parameters
    std::atomic<float> rateHz { 1.5f };       // 0.05 .. 20.0 Hz
    std::atomic<float> waveformIdx { 0.0f };  // 0=Sine, 1=Tri, 2=SawUp, 3=SawDn, 4=Square, 5=S&H
    std::atomic<float> depthPct { 50.0f };    // 0 .. 100 %
    std::atomic<float> centerPct { 50.0f };   // 0 .. 100 %
    std::atomic<float> polarityIdx { 0.0f };  // 0=Bipolar, 1=Unipolar+, 2=Unipolar-
    std::atomic<float> retriggerIdx { 0.0f }; // 0=Free, 1=Note On
    std::atomic<float> midiCcNum { 1.0f };    // 1 .. 127

    mutable juce::SpinLock mappingLock;
    juce::String targetEffectId;
    juce::String targetParamId;
    juce::String targetLabel { "Unmapped" };
    std::atomic<uint64_t> targetEffectHash { 0 };
    std::atomic<float> targetMinVal { 0.0f };
    std::atomic<float> targetMaxVal { 1.0f };
    std::atomic<bool> targetIsInt { false };

    friend class PerformanceRackDSP;
};

// ─────────────────────────────────────────────────────────────────────────────
//  25. IR Convolution Reverb (WAV / AIFF / FLAC + Built-In Procedural IRs)
// ─────────────────────────────────────────────────────────────────────────────
class RackConvolutionReverb : public RackEffectBase
{
public:
    RackConvolutionReverb();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;

    PerformanceEffectType getType() const override { return PerformanceEffectType::ConvolutionReverb; }
    juce::String getName() const override { return "IR Convolution Reverb"; }
    juce::Colour getAccentColour() const override { return juce::Colour(45, 212, 191); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

    bool loadIrFromFile(const juce::File& file);
    juce::String getIrFilePath() const;
    juce::String getIrDisplayName() const;

private:
    void loadBuiltInIr(int presetIndex);

    juce::dsp::Convolution convolution;
    juce::AudioBuffer<float> dryBuffer;
    juce::AudioBuffer<float> preDelayBuffer;
    int preDelayWritePos { 0 };
    double currentSr { 44100.0 };
    int currentMaxBlock { 512 };
    bool isPrepared { false };

    float lpStateL { 0.0f }, lpStateR { 0.0f };
    float hpStateL { 0.0f }, hpStateR { 0.0f };
    float hpPrevInL { 0.0f }, hpPrevInR { 0.0f };

    std::atomic<float> predelayMs { 12.0f };
    std::atomic<float> lowCutHz { 80.0f };
    std::atomic<float> highCutHz { 14000.0f };
    std::atomic<float> widthPct { 100.0f };
    std::atomic<float> gainDb { 0.0f };
    std::atomic<float> mixPercent { 35.0f };
    std::atomic<float> currentTelemetryMeter { 0.0f };

    mutable juce::SpinLock irMetaLock;
    juce::String irFilePath;
    juce::String irDisplayName { "Studio Plate" };
};

// ─────────────────────────────────────────────────────────────────────────────
//  26. MIDI Arpeggiator (Tempo-Synced Real-Time Pattern Sequencer)
// ─────────────────────────────────────────────────────────────────────────────
class RackMidiArpeggiator : public RackEffectBase
{
public:
    RackMidiArpeggiator();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>&) override {}
    void processMidiBlock(juce::MidiBuffer& midiMessages, int numSamples, double sampleRate, double hostBpm, bool hostPlaying);

    PerformanceEffectType getType() const override { return PerformanceEffectType::MidiArpeggiator; }
    juce::String getName() const override { return "MIDI Arpeggiator"; }
    juce::Colour getAccentColour() const override { return juce::Colour(244, 114, 182); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

private:
    static constexpr int kMaxPoolNotes = 32;
    void addHeldNote(int note, uint8_t vel, int channel);
    void removeHeldNote(int note);
    void emitActiveNoteOffs(juce::MidiBuffer& out, int samplePos);
    int buildSequence(std::array<int8_t, 128>& outNotes) const;

    std::array<uint8_t, 128> heldVelocities {};
    std::array<int8_t, kMaxPoolNotes> asPlayedNotes {};
    int asPlayedCount { 0 };
    int heldChannel { 1 };
    bool latchResetOnNextNote { false };

    std::array<int8_t, kMaxPoolNotes> activePlayingNotes {};
    int activePlayingCount { 0 };
    int activePlayingChannel { 1 };

    double currentSr { 44100.0 };
    double stepSampleAccum { 0.0 };
    double gateRemainingSamples { 0.0 };
    int arpStepIndex { 0 };
    uint32_t rngState { 0xCAFEBABEu };
    std::atomic<float> currentTelemetryMeter { 0.0f };

    std::atomic<float> rateIdx { 6.0f };      // 0..8 (6 = 1/16)
    std::atomic<float> patternIdx { 0.0f };   // 0=Up,1=Down,2=Up/Down,3=Down/Up,4=Random,5=AsPlayed,6=Chord
    std::atomic<float> octavesVal { 2.0f };   // 1..4
    std::atomic<float> gatePct { 65.0f };     // 10..100%
    std::atomic<float> swingPct { 0.0f };     // 0..65%
    std::atomic<float> latchMode { 0.0f };    // 0=Off, 1=On
    std::atomic<float> velModeIdx { 0.0f };   // 0=Input, 1=Fixed 100, 2=Accent 1-4
};

// ─────────────────────────────────────────────────────────────────────────────
//  26. Procedural DSP SFX & Foley Generator (MIDI-Controlled)
// ─────────────────────────────────────────────────────────────────────────────
class RackSfxGenerator : public RackEffectBase
{
public:
    RackSfxGenerator();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;
    void processMidiBlock(juce::MidiBuffer& midiMessages, int numSamples, double sampleRate);

    PerformanceEffectType getType() const override { return PerformanceEffectType::SfxGenerator; }
    juce::String getName() const override { return "SFX Generator"; }
    juce::Colour getAccentColour() const override { return juce::Colour(245, 158, 11); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

private:
    struct SvfState
    {
        float ic1eq { 0.0f };
        float ic2eq { 0.0f };
        void reset() { ic1eq = 0.0f; ic2eq = 0.0f; }
        void process(float x, float cutoffHz, float q, double sr, float& outLp, float& outBp, float& outHp);
    };

    struct OneShotVoice
    {
        bool active { false };
        int engineType { 0 };     // 0=Footsteps, 3=Thunder, 6=Whoosh, 8=Heartbeat, 9=Explosion, 10=Gunshot, 11=Laser, 14=Impact
        int surfaceType { 0 };    // 0=Gravel, 1=Wood, 2=Snow, 3=Grass, 4=Metal
        float ageSec { 0.0f };
        float durationSec { 0.45f };
        float velocity { 0.8f };
        float pitchScale { 1.0f };
        float pan { 0.0f };       // -1..1
        float randSeed { 0.5f };
        float bodyPhase { 0.0f };
        float subPhase { 0.0f };
        float crunchHold { 0.0f };
        float lpState { 0.0f };
        SvfState svf1;
        SvfState svf2;
    };

    static constexpr int kMaxOneShotVoices = 8;

    float nextRandBipolar();
    float nextRandUnipolar();
    void triggerOneShot(int engine, int surface, int midiNote, float velocity);

    std::array<OneShotVoice, kMaxOneShotVoices> voices {};
    int nextVoiceIdx { 0 };
    uint32_t rngState { 0x9E3779B9u };

    // Continuous / ambient DSP states
    SvfState windSvfL, windSvfR;
    SvfState rainBedSvfL, rainBedSvfR;
    SvfState rainDropSvf;
    SvfState fireLowSvf, firePopSvf;
    SvfState oceanSvfL, oceanSvfR;
    float brownL { 0.0f }, brownR { 0.0f };
    float pinkL { 0.0f }, pinkR { 0.0f };
    float lfoPhase1 { 0.0f }, lfoPhase2 { 0.25f };
    float dropEnvL { 0.0f }, dropEnvR { 0.0f };
    float popEnvL { 0.0f }, popEnvR { 0.0f };
    float gateEnv { 0.0f };

    // MIDI state (atomic for safe cross-thread reads/writes)
    std::atomic<int> heldNotesCount { 0 };
    std::atomic<int> lastMidiNote { 60 };
    std::atomic<float> lastVelocity { 0.8f };
    std::atomic<float> modWheel { 0.0f };
    std::atomic<float> currentTelemetryMeter { 0.0f };

    // Pending triggers queued from processMidiBlock()
    struct PendingTrigger
    {
        int note { 60 };
        float velocity { 0.8f };
    };
    static constexpr int kMaxPendingTriggers = 16;
    juce::SpinLock triggerLock;
    std::array<PendingTrigger, kMaxPendingTriggers> pendingTriggers {};
    int pendingTriggerCount { 0 };

    // User parameters
    std::atomic<float> engineIdx { 0.0f };       // 0..15
    std::atomic<float> surfaceIdx { 0.0f };      // 0..4
    std::atomic<float> intensityPct { 75.0f };   // 0..100
    std::atomic<float> tonePct { 50.0f };        // 0..100
    std::atomic<float> spacePct { 35.0f };       // 0..100
    std::atomic<float> decayMs { 450.0f };       // 50..4000
    std::atomic<float> triggerModeIdx { 0.0f };  // 0=MIDI Gate/Hit, 1=Continuous
    std::atomic<float> levelPct { 75.0f };       // 0..100
    std::atomic<float> mixPct { 100.0f };        // 0..100
};

// ─────────────────────────────────────────────────────────────────────────────
//  27. MIDI-Controlled Wavetable Synth (Supports Dropped Audio Samples)
// ─────────────────────────────────────────────────────────────────────────────
class RackWavetableSynth : public RackEffectBase
{
public:
    static constexpr int kNumFrames = 32;
    static constexpr int kFrameSize = 256;

    RackWavetableSynth();
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;
    void processMidiBlock(juce::MidiBuffer& midiMessages, int numSamples, double sampleRate);

    PerformanceEffectType getType() const override { return PerformanceEffectType::WavetableSynth; }
    juce::String getName() const override { return "Wavetable Synth"; }
    juce::Colour getAccentColour() const override { return juce::Colour(56, 189, 248); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    bool loadWavetableFromFile(const juce::File& file);
    void loadBuiltInWavetable(int tableIndex);
    juce::String getSampleFilePath() const;
    juce::String getSampleDisplayName() const;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

private:
    struct WavetableData
    {
        std::array<std::array<float, kFrameSize>, kNumFrames> frames {};
        juce::String filePath;
        juce::String displayName { "Analog Morph" };
    };

    struct SvfFilter
    {
        float ic1eq { 0.0f };
        float ic2eq { 0.0f };
        void reset() { ic1eq = 0.0f; ic2eq = 0.0f; }
        float processLp(float x, float cutoffHz, float q, double sr);
    };

    struct Voice
    {
        bool active { false };
        bool gateOpen { false };
        int midiNote { 60 };
        float velocity { 0.8f };
        float phaseA { 0.0f };
        float phaseB { 0.0f };
        float envLevel { 0.0f };
        int envStage { 0 }; // 0=idle, 1=attack, 2=sustain, 3=release
        uint64_t ageOrder { 0 };
        SvfFilter filterL;
        SvfFilter filterR;
    };

    static constexpr int kMaxVoices = 8;

    float readTableSample(const WavetableData& tbl, float phase01, float framePos01) const;
    void startVoice(int note, float velocity);
    void releaseVoice(int note);

    mutable juce::SpinLock tableLock;
    std::shared_ptr<const WavetableData> activeTable;

    std::array<Voice, kMaxVoices> voices {};
    uint64_t voiceAgeCounter { 0 };

    struct PendingMidiEvent
    {
        bool isNoteOn { true };
        int note { 60 };
        float velocity { 0.8f };
    };
    static constexpr int kMaxPendingMidi = 32;
    juce::SpinLock midiLock;
    std::array<PendingMidiEvent, kMaxPendingMidi> pendingMidi {};
    int pendingMidiCount { 0 };

    std::atomic<float> modWheel { 0.0f };
    std::atomic<float> pitchBendSemitones { 0.0f };
    std::atomic<float> currentTelemetryMeter { 0.0f };

    // User parameters
    std::atomic<float> positionPct { 20.0f };    // 0..100%
    std::atomic<float> morphPct { 0.0f };        // 0..100%
    std::atomic<float> unisonPct { 25.0f };      // 0..100%
    std::atomic<float> cutoffHz { 4200.0f };     // 80..16000 Hz
    std::atomic<float> resPct { 15.0f };         // 0..100%
    std::atomic<float> attackMs { 12.0f };       // 1..2000 ms
    std::atomic<float> releaseMs { 320.0f };     // 20..4000 ms
    std::atomic<float> levelPct { 75.0f };       // 0..100%
    std::atomic<float> mixPct { 100.0f };        // 0..100%
};

// ─────────────────────────────────────────────────────────────────────────────
//  28. DaisySP Physical Modeling & Analog Drum Synth (MIDI-Controlled)
// ─────────────────────────────────────────────────────────────────────────────
class RackDaisySynth : public RackEffectBase
{
public:
    RackDaisySynth();
    ~RackDaisySynth() override;
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;
    void processMidiBlock(juce::MidiBuffer& midiMessages, int numSamples, double sampleRate);

    PerformanceEffectType getType() const override { return PerformanceEffectType::DaisySynth; }
    juce::String getName() const override { return "DaisySP Synth"; }
    juce::Colour getAccentColour() const override { return juce::Colour(16, 185, 129); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

private:
    struct DaisyImpl;
    std::unique_ptr<DaisyImpl> impl;

    struct PendingTrigger
    {
        bool isNoteOn { true };
        int note { 60 };
        float velocity { 0.8f };
    };
    static constexpr int kMaxPendingTriggers = 32;
    juce::SpinLock triggerLock;
    std::array<PendingTrigger, kMaxPendingTriggers> pendingTriggers {};
    int pendingTriggerCount { 0 };

    std::atomic<float> currentTelemetryMeter { 0.0f };

    // User parameters
    std::atomic<float> modelIdx { 0.0f };       // 0..9: String, Modal, Kick, Snare, HiHat, Flute, Bowed, Bell/Gong, Kalimba, FrameDrum
    std::atomic<float> structurePct { 40.0f };  // 0..100%
    std::atomic<float> brightnessPct { 62.0f }; // 0..100%
    std::atomic<float> dampingPct { 58.0f };    // 0..100%
    std::atomic<float> accentPct { 75.0f };     // 0..100%
    std::atomic<float> pitchSemi { 0.0f };      // -24..+24 st
    std::atomic<float> levelPct { 78.0f };      // 0..100%
    std::atomic<float> mixPct { 100.0f };       // 0..100%
};

// ─────────────────────────────────────────────────────────────────────────────
//  29. TinySoundFont (tsf.h) Zero-Extraction SF2 Player (MIDI-Controlled)
// ─────────────────────────────────────────────────────────────────────────────
class RackTinySoundFont : public RackEffectBase
{
public:
    RackTinySoundFont();
    ~RackTinySoundFont() override;
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(juce::AudioBuffer<float>& buffer) override;
    void processMidiBlock(juce::MidiBuffer& midiMessages, int numSamples, double sampleRate);

    PerformanceEffectType getType() const override { return PerformanceEffectType::TinySoundFont; }
    juce::String getName() const override { return "TinySoundFont SF2"; }
    juce::Colour getAccentColour() const override { return juce::Colour(168, 85, 247); }

    std::vector<EffectParamInfo> getParameterInfos() const override;
    void setParameter(const juce::String& paramId, float value) override;
    float getParameter(const juce::String& paramId) const override;

    juce::StringArray getPresetNames() const override;
    void loadPreset(int presetIndex) override;

    bool loadSf2FromFile(const juce::File& file);
    juce::String getSf2FilePath() const;
    juce::String getSf2DisplayName() const;

    float getTelemetryMeter() const override { return currentTelemetryMeter.load(std::memory_order_relaxed); }

private:
    struct TsfImpl;
    std::unique_ptr<TsfImpl> impl;
    mutable juce::SpinLock tsfLock;

    struct PendingMidi
    {
        int type { 0 }; // 0=noteOn, 1=noteOff, 2=allNotesOff, 3=pitchBend
        int note { 60 };
        float value { 0.8f };
    };
    static constexpr int kMaxPendingMidi = 64;
    juce::SpinLock midiLock;
    std::array<PendingMidi, kMaxPendingMidi> pendingMidi {};
    int pendingMidiCount { 0 };

    std::vector<float> renderInterleaved;
    std::atomic<float> currentTelemetryMeter { 0.0f };

    // User parameters
    std::atomic<float> presetParam { 0.0f };
    std::atomic<float> transposeSemi { 0.0f };  // -24..+24 st
    std::atomic<float> gainDb { 0.0f };         // -24..+12 dB
    std::atomic<float> mixPct { 100.0f };       // 0..100%
};

// ─────────────────────────────────────────────────────────────────────────────
//  PerformanceRackDSP: Lock-Free Multi-Effect Signal Chain Manager
// ─────────────────────────────────────────────────────────────────────────────
class PerformanceRackDSP
{
public:
    PerformanceRackDSP();
    ~PerformanceRackDSP() = default;

    void prepare(double sampleRate, int maxBlockSize);
    void reset();
    void process(juce::AudioBuffer<float>& buffer);
    void processMidiBlock(juce::MidiBuffer& midiMessages, int numSamples, double hostBpm, bool hostPlaying);

    // Rack Chain Operations (Called from UI thread, synchronized for audio thread)
    std::shared_ptr<RackEffectBase> addEffect(PerformanceEffectType type);
    void removeEffect(int index);
    void moveEffect(int fromIndex, int toIndex);
    void clearEffects();

    void setMasterBypassed(bool b) { masterBypassed.store(b, std::memory_order_relaxed); }
    bool isMasterBypassed() const { return masterBypassed.load(std::memory_order_relaxed); }

    void setMasterGain(float gain) { masterGain.store(juce::jlimit(0.0f, 2.0f, gain), std::memory_order_relaxed); }
    float getMasterGain() const { return masterGain.load(std::memory_order_relaxed); }

    void loadRackTemplate(int templateIndex);
    juce::StringArray getRackTemplateNames() const;

    int getNumEffects() const;
    std::shared_ptr<RackEffectBase> getEffect(int index) const;
    std::vector<std::shared_ptr<RackEffectBase>> getEffectsSnapshot() const;

    bool getActiveADSREnvelope(float& attackSec, float& decaySec, float& sustainLevel, float& releaseSec) const;
    bool hasActiveMidiArpeggiator() const;

    static std::shared_ptr<RackEffectBase> createEffect(PerformanceEffectType type);

private:
    void publishNewChain(const std::vector<std::shared_ptr<RackEffectBase>>& newChain);

    double currentSampleRate { 44100.0 };
    int currentBlockSize { 512 };

    std::atomic<bool> masterBypassed { false };
    std::atomic<float> masterGain { 1.0f };

    // Double-buffered lock-free effect chain for audio thread
    mutable juce::SpinLock chainLock;
    std::vector<std::shared_ptr<RackEffectBase>> activeChain;
};

} // namespace openwav
