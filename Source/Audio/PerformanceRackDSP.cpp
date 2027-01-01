#if defined(OWMB_HAS_SIGNALSMITH_STRETCH)
#include "signalsmith-stretch/signalsmith-stretch.h"
#endif

#include "PerformanceRackDSP.h"
#if defined(OWMB_HAS_DAISYSP)
 #include "daisysp.h"
#endif
#if defined(OWMB_HAS_TSF)
 #if defined(__clang__) || defined(__GNUC__)
  #pragma GCC diagnostic push
  #pragma GCC diagnostic ignored "-Wsign-conversion"
  #pragma GCC diagnostic ignored "-Wconversion"
  #pragma GCC diagnostic ignored "-Wunused-function"
  #pragma GCC diagnostic ignored "-Wshadow"
 #endif
 #define TSF_IMPLEMENTATION
 #include "tsf.h"
 #if defined(__clang__) || defined(__GNUC__)
  #pragma GCC diagnostic pop
 #endif
#endif

namespace openwav
{

// ─────────────────────────────────────────────────────────────────────────────
//  1. Studio Reverb Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackReverb::RackReverb()
{
    loadPreset(0);
}

void RackReverb::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    reverb.setSampleRate(sampleRate);
    dryCopy.setSize(2, maxBlockSize);

    int maxPreDelaySamples = static_cast<int>(sampleRate * 0.25); // up to 250ms
    preDelayLineL.assign(maxPreDelaySamples, 0.0f);
    preDelayLineR.assign(maxPreDelaySamples, 0.0f);
    preDelayWritePos = 0;
}

void RackReverb::reset()
{
    reverb.reset();
    std::fill(preDelayLineL.begin(), preDelayLineL.end(), 0.0f);
    std::fill(preDelayLineR.begin(), preDelayLineR.end(), 0.0f);
    preDelayWritePos = 0;
}

std::vector<EffectParamInfo> RackReverb::getParameterInfos() const
{
    return {
        { "size", "Size", 0.0f, 1.0f, 0.6f, "" },
        { "damp", "Damping", 0.0f, 1.0f, 0.4f, "" },
        { "width", "Width", 0.0f, 1.0f, 1.0f, "" },
        { "predelay", "Pre-Delay", 0.0f, 100.0f, 10.0f, "ms" },
        { "mix", "Mix", 0.0f, 1.0f, 0.35f, "%" }
    };
}

void RackReverb::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "size") roomSize.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
    else if (paramId == "damp") damping.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
    else if (paramId == "width") width.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
    else if (paramId == "predelay") preDelayMs.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
}

float RackReverb::getParameter(const juce::String& paramId) const
{
    if (paramId == "size") return roomSize.load(std::memory_order_relaxed);
    if (paramId == "damp") return damping.load(std::memory_order_relaxed);
    if (paramId == "width") return width.load(std::memory_order_relaxed);
    if (paramId == "predelay") return preDelayMs.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackReverb::getPresetNames() const
{
    return { "Large Hall", "Drum Plate", "Tight Room", "Ambient Space", "Cathedral" };
}

void RackReverb::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: // Large Hall
            setParameter("size", 0.75f); setParameter("damp", 0.35f); setParameter("width", 1.0f); setParameter("predelay", 20.0f); setParameter("mix", 0.35f);
            break;
        case 1: // Drum Plate
            setParameter("size", 0.45f); setParameter("damp", 0.6f); setParameter("width", 0.9f); setParameter("predelay", 5.0f); setParameter("mix", 0.28f);
            break;
        case 2: // Tight Room
            setParameter("size", 0.25f); setParameter("damp", 0.7f); setParameter("width", 0.7f); setParameter("predelay", 0.0f); setParameter("mix", 0.22f);
            break;
        case 3: // Ambient Space
            setParameter("size", 0.92f); setParameter("damp", 0.2f); setParameter("width", 1.0f); setParameter("predelay", 40.0f); setParameter("mix", 0.55f);
            break;
        case 4: // Cathedral
            setParameter("size", 0.98f); setParameter("damp", 0.15f); setParameter("width", 1.0f); setParameter("predelay", 50.0f); setParameter("mix", 0.45f);
            break;
        default: break;
    }
}

void RackReverb::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);

    if (curMix <= 0.0001f)
        return;

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    // Apply pre-delay
    float pdMs = preDelayMs.load(std::memory_order_relaxed);
    int delaySamples = juce::jlimit(0, static_cast<int>(preDelayLineL.size() - 1), static_cast<int>(pdMs * 0.001 * currentSampleRate));

    if (delaySamples > 0 && !preDelayLineL.empty())
    {
        for (int i = 0; i < numSamples; ++i)
        {
            size_t readPos = (preDelayWritePos + preDelayLineL.size() - delaySamples) % preDelayLineL.size();
            float inL = buffer.getSample(0, i);
            float inR = (numChannels > 1) ? buffer.getSample(1, i) : inL;

            preDelayLineL[preDelayWritePos] = inL;
            preDelayLineR[preDelayWritePos] = inR;

            buffer.setSample(0, i, preDelayLineL[readPos]);
            if (numChannels > 1) buffer.setSample(1, i, preDelayLineR[readPos]);

            preDelayWritePos = (preDelayWritePos + 1) % preDelayLineL.size();
        }
    }

    params.roomSize = roomSize.load(std::memory_order_relaxed);
    params.damping = damping.load(std::memory_order_relaxed);
    params.wetLevel = 1.0f;
    params.dryLevel = 0.0f;
    params.width = width.load(std::memory_order_relaxed);
    reverb.setParameters(params);

    if (numChannels >= 2)
        reverb.processStereo(buffer.getWritePointer(0), buffer.getWritePointer(1), numSamples);
    else
        reverb.processMono(buffer.getWritePointer(0), numSamples);

    // Wet/dry crossfade
    float dryGain = 1.0f - curMix;
    float wetGain = curMix;
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* writePtr = buffer.getWritePointer(ch);
        const auto* dryPtr = dryCopy.getReadPointer(ch);
        for (int i = 0; i < numSamples; ++i)
            writePtr[i] = dryPtr[i] * dryGain + writePtr[i] * wetGain;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  2. Stereo Tape / Ping-Pong Delay Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackDelay::RackDelay()
{
    loadPreset(0);
}

void RackDelay::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    int maxDelaySamples = static_cast<int>(sampleRate * 2.5); // up to 2.5s
    delayBufferL.assign(maxDelaySamples, 0.0f);
    delayBufferR.assign(maxDelaySamples, 0.0f);
    writePos = 0;
    dampFilterL = 0.0f;
    dampFilterR = 0.0f;
    dryCopy.setSize(2, maxBlockSize);
}

void RackDelay::reset()
{
    std::fill(delayBufferL.begin(), delayBufferL.end(), 0.0f);
    std::fill(delayBufferR.begin(), delayBufferR.end(), 0.0f);
    writePos = 0;
    dampFilterL = 0.0f;
    dampFilterR = 0.0f;
}

std::vector<EffectParamInfo> RackDelay::getParameterInfos() const
{
    return {
        { "time", "Time", 20.0f, 1500.0f, 350.0f, "ms" },
        { "feedback", "Feedback", 0.0f, 0.92f, 0.45f, "%" },
        { "damp", "Damp Cutoff", 500.0f, 16000.0f, 4500.0f, "Hz" },
        { "pingpong", "Ping-Pong", 0.0f, 1.0f, 0.5f, "%" },
        { "mix", "Mix", 0.0f, 1.0f, 0.35f, "%" }
    };
}

void RackDelay::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "time") timeMs.store(juce::jlimit(20.0f, 1500.0f, value), std::memory_order_relaxed);
    else if (paramId == "feedback") feedback.store(juce::jlimit(0.0f, 0.95f, value), std::memory_order_relaxed);
    else if (paramId == "damp") dampFreqHz.store(juce::jlimit(500.0f, 16000.0f, value), std::memory_order_relaxed);
    else if (paramId == "pingpong") pingPong.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
}

float RackDelay::getParameter(const juce::String& paramId) const
{
    if (paramId == "time") return timeMs.load(std::memory_order_relaxed);
    if (paramId == "feedback") return feedback.load(std::memory_order_relaxed);
    if (paramId == "damp") return dampFreqHz.load(std::memory_order_relaxed);
    if (paramId == "pingpong") return pingPong.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackDelay::getPresetNames() const
{
    return { "Slapback Echo", "Ping-Pong Stereo", "Dotted Eighth", "Space Dub Echo", "Warm Tape Roll" };
}

void RackDelay::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: // Slapback Echo
            setParameter("time", 90.0f); setParameter("feedback", 0.15f); setParameter("damp", 5000.0f); setParameter("pingpong", 0.0f); setParameter("mix", 0.35f);
            break;
        case 1: // Ping-Pong Stereo
            setParameter("time", 320.0f); setParameter("feedback", 0.55f); setParameter("damp", 4500.0f); setParameter("pingpong", 1.0f); setParameter("mix", 0.40f);
            break;
        case 2: // Dotted Eighth
            setParameter("time", 250.0f); setParameter("feedback", 0.50f); setParameter("damp", 6000.0f); setParameter("pingpong", 0.6f); setParameter("mix", 0.35f);
            break;
        case 3: // Space Dub Echo
            setParameter("time", 520.0f); setParameter("feedback", 0.78f); setParameter("damp", 2500.0f); setParameter("pingpong", 0.75f); setParameter("mix", 0.45f);
            break;
        case 4: // Warm Tape Roll
            setParameter("time", 400.0f); setParameter("feedback", 0.40f); setParameter("damp", 2000.0f); setParameter("pingpong", 0.2f); setParameter("mix", 0.30f);
            break;
        default: break;
    }
}

void RackDelay::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0 || delayBufferL.empty())
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);

    if (curMix <= 0.0001f)
        return;

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    float tMs = timeMs.load(std::memory_order_relaxed);
    float fb = feedback.load(std::memory_order_relaxed);
    float pp = pingPong.load(std::memory_order_relaxed);
    float dFreq = dampFreqHz.load(std::memory_order_relaxed);

    // Single-pole lowpass damping coefficient
    float alpha = std::min(0.95f, 1.0f - std::exp(-2.0f * juce::MathConstants<float>::pi * dFreq / static_cast<float>(currentSampleRate)));

    size_t bufSize = delayBufferL.size();
    float delaySamplesFloat = juce::jlimit(1.0f, static_cast<float>(bufSize - 2), static_cast<float>(tMs * 0.001 * currentSampleRate));
    size_t delaySamples = static_cast<size_t>(delaySamplesFloat);

    for (int i = 0; i < numSamples; ++i)
    {
        size_t readL = (writePos + bufSize - delaySamples) % bufSize;
        // Ping pong delay introduces offset on right channel
        size_t offsetR = delaySamples + static_cast<size_t>(delaySamples * 0.5f * pp);
        size_t readR = (writePos + bufSize - (offsetR % bufSize)) % bufSize;

        float delayedL = delayBufferL[readL];
        float delayedR = delayBufferR[readR];

        // Damping filter
        dampFilterL += alpha * (delayedL - dampFilterL);
        dampFilterR += alpha * (delayedR - dampFilterR);

        float inL = buffer.getSample(0, i);
        float inR = (numChannels > 1) ? buffer.getSample(1, i) : inL;

        // Feedback with cross-feed if ping-pong is active
        float nextL = inL + (1.0f - pp * 0.5f) * dampFilterL * fb + (pp * 0.5f) * dampFilterR * fb;
        float nextR = inR + (1.0f - pp * 0.5f) * dampFilterR * fb + (pp * 0.5f) * dampFilterL * fb;

        // Soft saturation in feedback path
        nextL = std::tanh(nextL);
        nextR = std::tanh(nextR);

        delayBufferL[writePos] = nextL;
        delayBufferR[writePos] = nextR;

        writePos = (writePos + 1) % bufSize;

        float wetL = delayedL;
        float wetR = delayedR;

        buffer.setSample(0, i, inL * (1.0f - curMix) + wetL * curMix);
        if (numChannels > 1)
            buffer.setSample(1, i, inR * (1.0f - curMix) + wetR * curMix);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  3. Multi-Mode SVF Filter Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackFilter::RackFilter()
{
    loadPreset(0);
}

void RackFilter::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    s1_L = s2_L = s1_R = s2_R = 0.0f;
    dryCopy.setSize(2, maxBlockSize);
}

void RackFilter::reset()
{
    s1_L = s2_L = s1_R = s2_R = 0.0f;
}

std::vector<EffectParamInfo> RackFilter::getParameterInfos() const
{
    return {
        { "cutoff", "Cutoff", 20.0f, 20000.0f, 1800.0f, "Hz" },
        { "res", "Resonance", 0.5f, 9.5f, 1.5f, "" },
        { "mode", "Filter Mode", 0.0f, 3.0f, 0.0f, "", true, { "LowPass", "HighPass", "BandPass", "Notch" } },
        { "drive", "Drive", 1.0f, 4.0f, 1.0f, "x" },
        { "mix", "Mix", 0.0f, 1.0f, 1.0f, "%" }
    };
}

void RackFilter::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "cutoff") cutoffHz.store(juce::jlimit(20.0f, 20000.0f, value), std::memory_order_relaxed);
    else if (paramId == "res") resonance.store(juce::jlimit(0.5f, 10.0f, value), std::memory_order_relaxed);
    else if (paramId == "mode") mode.store(std::round(juce::jlimit(0.0f, 3.0f, value)), std::memory_order_relaxed);
    else if (paramId == "drive") drive.store(juce::jlimit(1.0f, 5.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
}

float RackFilter::getParameter(const juce::String& paramId) const
{
    if (paramId == "cutoff") return cutoffHz.load(std::memory_order_relaxed);
    if (paramId == "res") return resonance.load(std::memory_order_relaxed);
    if (paramId == "mode") return mode.load(std::memory_order_relaxed);
    if (paramId == "drive") return drive.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackFilter::getPresetNames() const
{
    return { "Warm 12dB Lo-Pass", "Acid Resonance Sweep", "High-Pass Clear", "Radio Telephone Bandpass", "Deep Notch Shifter" };
}

void RackFilter::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: // Warm Lo-Pass
            setParameter("cutoff", 1400.0f); setParameter("res", 1.2f); setParameter("mode", 0.0f); setParameter("drive", 1.1f); setParameter("mix", 1.0f);
            break;
        case 1: // Acid Resonance Sweep
            setParameter("cutoff", 850.0f); setParameter("res", 7.5f); setParameter("mode", 0.0f); setParameter("drive", 2.2f); setParameter("mix", 1.0f);
            break;
        case 2: // High-Pass Clear
            setParameter("cutoff", 350.0f); setParameter("res", 1.0f); setParameter("mode", 1.0f); setParameter("drive", 1.0f); setParameter("mix", 1.0f);
            break;
        case 3: // Radio Telephone Bandpass
            setParameter("cutoff", 1600.0f); setParameter("res", 4.0f); setParameter("mode", 2.0f); setParameter("drive", 1.5f); setParameter("mix", 1.0f);
            break;
        case 4: // Deep Notch Shifter
            setParameter("cutoff", 2400.0f); setParameter("res", 5.0f); setParameter("mode", 3.0f); setParameter("drive", 1.0f); setParameter("mix", 0.85f);
            break;
        default: break;
    }
}

void RackFilter::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    float fCut = cutoffHz.load(std::memory_order_relaxed);
    float q = resonance.load(std::memory_order_relaxed);
    int filterMode = static_cast<int>(mode.load(std::memory_order_relaxed));
    float drv = drive.load(std::memory_order_relaxed);

    // Andrew Simper SVF coefficients
    float g = std::tan(juce::MathConstants<float>::pi * fCut / static_cast<float>(currentSampleRate));
    float k = 1.0f / q;
    float a1 = 1.0f / (1.0f + g * (g + k));
    float a2 = g * a1;
    float a3 = g * a2;

    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float& s1 = (ch == 0) ? s1_L : s1_R;
            float& s2 = (ch == 0) ? s2_L : s2_R;

            float x = buffer.getSample(ch, i) * drv;
            // Nonlinear drive saturation inside filter loop
            x = std::tanh(x);

            float v3 = x - s2;
            float v1 = a1 * s1 + a2 * v3;
            float v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0f * v1 - s1;
            s2 = 2.0f * v2 - s2;

            float low = v2;
            float band = v1;
            float high = x - k * v1 - v2;
            float notch = low + high;

            float out = low;
            if (filterMode == 1) out = high;
            else if (filterMode == 2) out = band;
            else if (filterMode == 3) out = notch;

            float dry = dryCopy.getSample(ch, i);
            buffer.setSample(ch, i, dry * (1.0f - curMix) + out * curMix);
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  4. Analog Saturation & Overdrive Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackDistortion::RackDistortion()
{
    loadPreset(0);
}

void RackDistortion::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    toneFilterL = toneFilterR = 0.0f;
    dryCopy.setSize(2, maxBlockSize);
}

void RackDistortion::reset()
{
    toneFilterL = toneFilterR = 0.0f;
}

std::vector<EffectParamInfo> RackDistortion::getParameterInfos() const
{
    return {
        { "drive", "Drive", 0.0f, 36.0f, 12.0f, "dB" },
        { "tone", "Tone", 0.0f, 1.0f, 0.5f, "" },
        { "type", "Type", 0.0f, 9.0f, 0.0f, "", true,
          { "Tape", "Tube", "Overdrive", "Fuzz", "Hard Clip",
            "Wavefolder", "Diode", "Rectifier", "Bit-Fold", "Console" } },
        { "outgain", "Output", -18.0f, 12.0f, 0.0f, "dB" },
        { "mix", "Mix", 0.0f, 1.0f, 0.8f, "%" }
    };
}

void RackDistortion::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "drive") driveDb.store(juce::jlimit(0.0f, 36.0f, value), std::memory_order_relaxed);
    else if (paramId == "tone") tone.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
    else if (paramId == "type") type.store(std::round(juce::jlimit(0.0f, 9.0f, value)), std::memory_order_relaxed);
    else if (paramId == "outgain") outGainDb.store(juce::jlimit(-18.0f, 12.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
}

float RackDistortion::getParameter(const juce::String& paramId) const
{
    if (paramId == "drive") return driveDb.load(std::memory_order_relaxed);
    if (paramId == "tone") return tone.load(std::memory_order_relaxed);
    if (paramId == "type") return type.load(std::memory_order_relaxed);
    if (paramId == "outgain") return outGainDb.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackDistortion::getPresetNames() const
{
    return {
        "Tape Saturation",
        "Warm Tube Amp",
        "Punchy Overdrive",
        "Heavy Fuzz",
        "Digital Hard Clip",
        "West-Coast Wavefolder",
        "Asymmetric Diode Grit",
        "Octave Rectifier Fuzz",
        "Industrial Bit-Fold",
        "Analog Console Glue",
        "Screaming Lead Drive",
        "Sub Bass Warmth",
        "Crushed Drum Smash",
        "Broken Radio Drive"
    };
}

void RackDistortion::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: // Tape Saturation
            setParameter("drive", 8.0f); setParameter("tone", 0.45f); setParameter("type", 0.0f); setParameter("outgain", -1.0f); setParameter("mix", 0.8f);
            break;
        case 1: // Warm Tube Amp
            setParameter("drive", 14.0f); setParameter("tone", 0.55f); setParameter("type", 1.0f); setParameter("outgain", -2.5f); setParameter("mix", 0.85f);
            break;
        case 2: // Punchy Overdrive
            setParameter("drive", 20.0f); setParameter("tone", 0.65f); setParameter("type", 2.0f); setParameter("outgain", -4.0f); setParameter("mix", 0.9f);
            break;
        case 3: // Heavy Fuzz
            setParameter("drive", 28.0f); setParameter("tone", 0.4f); setParameter("type", 3.0f); setParameter("outgain", -6.0f); setParameter("mix", 0.75f);
            break;
        case 4: // Digital Hard Clip
            setParameter("drive", 16.0f); setParameter("tone", 0.7f); setParameter("type", 4.0f); setParameter("outgain", -3.0f); setParameter("mix", 0.65f);
            break;
        case 5: // West-Coast Wavefolder
            setParameter("drive", 22.0f); setParameter("tone", 0.62f); setParameter("type", 5.0f); setParameter("outgain", -3.5f); setParameter("mix", 0.88f);
            break;
        case 6: // Asymmetric Diode Grit
            setParameter("drive", 18.0f); setParameter("tone", 0.58f); setParameter("type", 6.0f); setParameter("outgain", -2.5f); setParameter("mix", 0.85f);
            break;
        case 7: // Octave Rectifier Fuzz
            setParameter("drive", 24.0f); setParameter("tone", 0.68f); setParameter("type", 7.0f); setParameter("outgain", -5.0f); setParameter("mix", 0.78f);
            break;
        case 8: // Industrial Bit-Fold
            setParameter("drive", 30.0f); setParameter("tone", 0.74f); setParameter("type", 8.0f); setParameter("outgain", -6.5f); setParameter("mix", 0.82f);
            break;
        case 9: // Analog Console Glue
            setParameter("drive", 5.5f); setParameter("tone", 0.52f); setParameter("type", 9.0f); setParameter("outgain", -0.5f); setParameter("mix", 0.72f);
            break;
        case 10: // Screaming Lead Drive
            setParameter("drive", 32.0f); setParameter("tone", 0.80f); setParameter("type", 6.0f); setParameter("outgain", -6.0f); setParameter("mix", 0.95f);
            break;
        case 11: // Sub Bass Warmth
            setParameter("drive", 11.0f); setParameter("tone", 0.24f); setParameter("type", 9.0f); setParameter("outgain", -1.5f); setParameter("mix", 0.75f);
            break;
        case 12: // Crushed Drum Smash
            setParameter("drive", 25.0f); setParameter("tone", 0.56f); setParameter("type", 4.0f); setParameter("outgain", -5.0f); setParameter("mix", 0.55f);
            break;
        case 13: // Broken Radio Drive
            setParameter("drive", 26.0f); setParameter("tone", 0.30f); setParameter("type", 8.0f); setParameter("outgain", -4.5f); setParameter("mix", 0.92f);
            break;
        default: break;
    }
}

void RackDistortion::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    float drvGain = std::pow(10.0f, driveDb.load(std::memory_order_relaxed) / 20.0f);
    float outGain = std::pow(10.0f, outGainDb.load(std::memory_order_relaxed) / 20.0f);
    int distType = static_cast<int>(type.load(std::memory_order_relaxed));
    float tParam = tone.load(std::memory_order_relaxed);

    // Tone lowpass filter coefficient
    float toneFreq = 1200.0f + tParam * 14000.0f;
    float alpha = std::min(0.95f, 1.0f - std::exp(-2.0f * juce::MathConstants<float>::pi * toneFreq / static_cast<float>(currentSampleRate)));

    float peakIn = 0.0f;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        float& toneFilter = (ch == 0) ? toneFilterL : toneFilterR;
        auto* writePtr = buffer.getWritePointer(ch);

        for (int i = 0; i < numSamples; ++i)
        {
            float in = writePtr[i] * drvGain;
            peakIn = std::max(peakIn, std::abs(in));

            float saturated = in;
            switch (distType)
            {
                case 0: // Tape (smooth hyperbolic tangent with second harmonic bias)
                    saturated = std::tanh(in + 0.15f * in * in) - 0.15f;
                    break;
                case 1: // Tube (asymmetric soft clipping)
                    if (in > 0.0f)
                        saturated = 1.0f - std::exp(-in);
                    else
                        saturated = - (1.0f - std::exp(in * 0.8f));
                    break;
                case 2: // Overdrive (cubic curve)
                    saturated = juce::jlimit(-1.0f, 1.0f, in - (in * in * in) / 3.0f);
                    break;
                case 3: // Fuzz (extreme wavefolding)
                    saturated = std::sin(in * 1.5f);
                    break;
                case 4: // Hard Clip
                    saturated = juce::jlimit(-0.95f, 0.95f, in);
                    break;
                case 5: // Wavefolder (West-Coast harmonic folding)
                {
                    float x = juce::jlimit(-6.0f, 6.0f, in * 0.85f);
                    saturated = std::sin(x * juce::MathConstants<float>::halfPi);
                    break;
                }
                case 6: // Asymmetric Diode (germanium/silicon knee)
                {
                    const float pos = std::tanh(in * 1.35f);
                    const float neg = in / (1.0f + std::abs(in * 0.65f));
                    saturated = (in >= 0.0f) ? (0.85f * pos) : (0.95f * neg);
                    break;
                }
                case 7: // Rectifier (full-wave octave fuzz)
                    saturated = std::tanh(std::abs(in * 1.25f) * 1.4f - 0.35f);
                    break;
                case 8: // Bit-Fold (quantized wavefold crunch)
                {
                    const float q = std::round(in * 4.0f) * 0.25f;
                    saturated = std::sin(juce::jlimit(-5.0f, 5.0f, q * 1.4f));
                    break;
                }
                case 9: // Console (subtle analog console transformer warmth)
                default:
                    saturated = std::tanh(in * 0.75f) * 1.15f;
                    break;
            }

            // Apply tone lowpass filter
            toneFilter += alpha * (saturated - toneFilter);
            float wet = toneFilter * outGain;

            float dry = dryCopy.getSample(ch, i);
            writePtr[i] = dry * (1.0f - curMix) + wet * curMix;
        }
    }

    currentDriveMeter.store(juce::jlimit(0.0f, 1.0f, peakIn / 4.0f), std::memory_order_relaxed);
}

// ─────────────────────────────────────────────────────────────────────────────
//  5. Stereo Chorus & Ensemble Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackChorus::RackChorus()
{
    loadPreset(0);
}

void RackChorus::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    int maxDelay = static_cast<int>(sampleRate * 0.06); // 60ms delay line
    delayL.assign(maxDelay, 0.0f);
    delayR.assign(maxDelay, 0.0f);
    writePos = 0;
    lfoPhaseL = 0.0;
    lfoPhaseR = juce::MathConstants<double>::halfPi;
    dryCopy.setSize(2, maxBlockSize);
}

void RackChorus::reset()
{
    std::fill(delayL.begin(), delayL.end(), 0.0f);
    std::fill(delayR.begin(), delayR.end(), 0.0f);
    writePos = 0;
}

std::vector<EffectParamInfo> RackChorus::getParameterInfos() const
{
    return {
        { "rate", "Rate", 0.1f, 8.0f, 1.2f, "Hz" },
        { "depth", "Depth", 0.5f, 10.0f, 4.0f, "ms" },
        { "feedback", "Feedback", 0.0f, 0.7f, 0.25f, "%" },
        { "width", "Stereo Width", 0.0f, 1.0f, 0.85f, "%" },
        { "mix", "Mix", 0.0f, 1.0f, 0.5f, "%" }
    };
}

void RackChorus::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "rate") rateHz.store(juce::jlimit(0.1f, 8.0f, value), std::memory_order_relaxed);
    else if (paramId == "depth") depthMs.store(juce::jlimit(0.5f, 10.0f, value), std::memory_order_relaxed);
    else if (paramId == "feedback") feedback.store(juce::jlimit(0.0f, 0.7f, value), std::memory_order_relaxed);
    else if (paramId == "width") stereoWidth.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
}

float RackChorus::getParameter(const juce::String& paramId) const
{
    if (paramId == "rate") return rateHz.load(std::memory_order_relaxed);
    if (paramId == "depth") return depthMs.load(std::memory_order_relaxed);
    if (paramId == "feedback") return feedback.load(std::memory_order_relaxed);
    if (paramId == "width") return stereoWidth.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackChorus::getPresetNames() const
{
    return { "Subtle Shimmer", "Classic 80s Chorus", "Slow Dimension", "Fast Rotary Vibrato", "Deep Flanger" };
}

void RackChorus::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: // Subtle Shimmer
            setParameter("rate", 0.8f); setParameter("depth", 2.5f); setParameter("feedback", 0.15f); setParameter("width", 0.75f); setParameter("mix", 0.35f);
            break;
        case 1: // Classic 80s Chorus
            setParameter("rate", 1.4f); setParameter("depth", 4.5f); setParameter("feedback", 0.30f); setParameter("width", 1.0f); setParameter("mix", 0.5f);
            break;
        case 2: // Slow Dimension
            setParameter("rate", 0.35f); setParameter("depth", 6.0f); setParameter("feedback", 0.20f); setParameter("width", 1.0f); setParameter("mix", 0.55f);
            break;
        case 3: // Fast Rotary Vibrato
            setParameter("rate", 5.5f); setParameter("depth", 3.0f); setParameter("feedback", 0.05f); setParameter("width", 0.9f); setParameter("mix", 0.65f);
            break;
        case 4: // Deep Flanger
            setParameter("rate", 0.4f); setParameter("depth", 1.8f); setParameter("feedback", 0.65f); setParameter("width", 0.8f); setParameter("mix", 0.5f);
            break;
        default: break;
    }
}

void RackChorus::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0 || delayL.empty())
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);

    if (curMix <= 0.0001f)
        return;

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    float rate = rateHz.load(std::memory_order_relaxed);
    float depth = depthMs.load(std::memory_order_relaxed);
    float fb = feedback.load(std::memory_order_relaxed);
    float widthFactor = stereoWidth.load(std::memory_order_relaxed);

    double phaseInc = 2.0 * juce::MathConstants<double>::pi * rate / currentSampleRate;
    size_t bufSize = delayL.size();
    float baseDelaySamples = 0.015f * static_cast<float>(currentSampleRate); // 15ms base delay
    float modDepthSamples = (depth * 0.001f) * static_cast<float>(currentSampleRate);

    for (int i = 0; i < numSamples; ++i)
    {
        float modL = static_cast<float>(std::sin(lfoPhaseL));
        float modR = static_cast<float>(std::sin(lfoPhaseL + widthFactor * juce::MathConstants<double>::halfPi));

        float delayLFloat = baseDelaySamples + modDepthSamples * modL;
        float delayRFloat = baseDelaySamples + modDepthSamples * modR;

        // Linear interpolation read
        auto readFromDelay = [&](const std::vector<float>& buf, float dSamples) -> float {
            float readIdx = static_cast<float>(writePos) - dSamples;
            while (readIdx < 0.0f) readIdx += bufSize;
            size_t idx0 = static_cast<size_t>(readIdx) % bufSize;
            size_t idx1 = (idx0 + 1) % bufSize;
            float frac = readIdx - std::floor(readIdx);
            return buf[idx0] + frac * (buf[idx1] - buf[idx0]);
        };

        float wetL = readFromDelay(delayL, delayLFloat);
        float wetR = readFromDelay(delayR, delayRFloat);

        float inL = buffer.getSample(0, i);
        float inR = (numChannels > 1) ? buffer.getSample(1, i) : inL;

        delayL[writePos] = inL + wetL * fb;
        delayR[writePos] = inR + wetR * fb;

        writePos = (writePos + 1) % bufSize;

        lfoPhaseL = std::fmod(lfoPhaseL + phaseInc, 2.0 * juce::MathConstants<double>::pi);

        buffer.setSample(0, i, inL * (1.0f - curMix) + wetL * curMix);
        if (numChannels > 1)
            buffer.setSample(1, i, inR * (1.0f - curMix) + wetR * curMix);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  6. VCA Studio Compressor Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackCompressor::RackCompressor()
{
    loadPreset(0);
}

void RackCompressor::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    envDb = -96.0f;
    currentGainReductionDb.store(0.0f, std::memory_order_relaxed);
    dryCopy.setSize(2, maxBlockSize);
}

void RackCompressor::reset()
{
    envDb = -96.0f;
    currentGainReductionDb.store(0.0f, std::memory_order_relaxed);
}

std::vector<EffectParamInfo> RackCompressor::getParameterInfos() const
{
    return {
        { "thresh", "Threshold", -40.0f, 0.0f, -14.0f, "dB" },
        { "ratio", "Ratio", 1.0f, 20.0f, 4.0f, ":1" },
        { "attack", "Attack", 0.5f, 80.0f, 12.0f, "ms" },
        { "release", "Release", 10.0f, 800.0f, 120.0f, "ms" },
        { "makeup", "Makeup", 0.0f, 24.0f, 4.0f, "dB" },
        { "mix", "Mix", 0.0f, 1.0f, 1.0f, "%" }
    };
}

void RackCompressor::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "thresh") thresholdDb.store(juce::jlimit(-40.0f, 0.0f, value), std::memory_order_relaxed);
    else if (paramId == "ratio") ratio.store(juce::jlimit(1.0f, 20.0f, value), std::memory_order_relaxed);
    else if (paramId == "attack") attackMs.store(juce::jlimit(0.5f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "release") releaseMs.store(juce::jlimit(10.0f, 1000.0f, value), std::memory_order_relaxed);
    else if (paramId == "makeup") makeupDb.store(juce::jlimit(0.0f, 24.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
}

float RackCompressor::getParameter(const juce::String& paramId) const
{
    if (paramId == "thresh") return thresholdDb.load(std::memory_order_relaxed);
    if (paramId == "ratio") return ratio.load(std::memory_order_relaxed);
    if (paramId == "attack") return attackMs.load(std::memory_order_relaxed);
    if (paramId == "release") return releaseMs.load(std::memory_order_relaxed);
    if (paramId == "makeup") return makeupDb.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackCompressor::getPresetNames() const
{
    return { "Punchy Drums", "Smooth Vocal Leveler", "Bus Glue", "Fast Brickwall Limiter", "Heavy Smash & Crush" };
}

void RackCompressor::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: // Punchy Drums
            setParameter("thresh", -16.0f); setParameter("ratio", 4.0f); setParameter("attack", 25.0f); setParameter("release", 80.0f); setParameter("makeup", 4.5f); setParameter("mix", 1.0f);
            break;
        case 1: // Smooth Vocal Leveler
            setParameter("thresh", -20.0f); setParameter("ratio", 2.5f); setParameter("attack", 15.0f); setParameter("release", 180.0f); setParameter("makeup", 5.0f); setParameter("mix", 1.0f);
            break;
        case 2: // Bus Glue
            setParameter("thresh", -12.0f); setParameter("ratio", 2.0f); setParameter("attack", 30.0f); setParameter("release", 100.0f); setParameter("makeup", 2.0f); setParameter("mix", 1.0f);
            break;
        case 3: // Fast Limiter
            setParameter("thresh", -4.0f); setParameter("ratio", 16.0f); setParameter("attack", 0.5f); setParameter("release", 40.0f); setParameter("makeup", 2.5f); setParameter("mix", 1.0f);
            break;
        case 4: // Heavy Smash & Crush
            setParameter("thresh", -26.0f); setParameter("ratio", 12.0f); setParameter("attack", 3.0f); setParameter("release", 60.0f); setParameter("makeup", 10.0f); setParameter("mix", 0.8f);
            break;
        default: break;
    }
}

void RackCompressor::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
    {
        currentGainReductionDb.store(0.0f, std::memory_order_relaxed);
        return;
    }

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    float thresh = thresholdDb.load(std::memory_order_relaxed);
    float rat = ratio.load(std::memory_order_relaxed);
    float attMs = attackMs.load(std::memory_order_relaxed);
    float relMs = releaseMs.load(std::memory_order_relaxed);
    float makeGain = std::pow(10.0f, makeupDb.load(std::memory_order_relaxed) / 20.0f);

    float alphaAttack = std::exp(-1.0f / (attMs * 0.001f * static_cast<float>(currentSampleRate)));
    float alphaRelease = std::exp(-1.0f / (relMs * 0.001f * static_cast<float>(currentSampleRate)));

    float maxGr = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        float levelL = std::abs(buffer.getSample(0, i));
        float levelR = (numChannels > 1) ? std::abs(buffer.getSample(1, i)) : levelL;
        float peak = std::max(levelL, levelR);

        float peakDb = (peak > 1e-5f) ? (20.0f * std::log10(peak)) : -100.0f;

        // Envelope detection
        if (peakDb > envDb)
            envDb = alphaAttack * envDb + (1.0f - alphaAttack) * peakDb;
        else
            envDb = alphaRelease * envDb + (1.0f - alphaRelease) * peakDb;

        // Gain computer (soft knee)
        float grDb = 0.0f;
        if (envDb > thresh)
        {
            grDb = (thresh - envDb) * (1.0f - 1.0f / rat);
        }

        maxGr = std::min(maxGr, grDb);
        float compGain = std::pow(10.0f, grDb / 20.0f) * makeGain;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float dry = dryCopy.getSample(ch, i);
            float wet = dry * compGain;
            buffer.setSample(ch, i, dry * (1.0f - curMix) + wet * curMix);
        }
    }

    currentGainReductionDb.store(-maxGr, std::memory_order_relaxed);
}

// ─────────────────────────────────────────────────────────────────────────────
//  7. Vintage Bitcrusher & Lo-Fi Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackBitcrusher::RackBitcrusher()
{
    loadPreset(0);
}

void RackBitcrusher::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    holdL = holdR = 0.0f;
    sampleCounter = 0.0f;
    postFilterStateL = postFilterStateR = 0.0f;
    dryCopy.setSize(2, maxBlockSize);
}

void RackBitcrusher::reset()
{
    holdL = holdR = 0.0f;
    sampleCounter = 0.0f;
    postFilterStateL = postFilterStateR = 0.0f;
}

std::vector<EffectParamInfo> RackBitcrusher::getParameterInfos() const
{
    return {
        { "bits", "Bit Depth", 3.0f, 16.0f, 10.0f, "bit", true },
        { "downsample", "Downsample", 1.0f, 24.0f, 3.0f, "x", true },
        { "noise", "Vinyl Noise", 0.0f, 0.3f, 0.05f, "%" },
        { "filter", "Post Filter", 500.0f, 18000.0f, 6000.0f, "Hz" },
        { "mix", "Mix", 0.0f, 1.0f, 0.75f, "%" }
    };
}

void RackBitcrusher::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "bits") bitDepth.store(juce::jlimit(2.0f, 16.0f, value), std::memory_order_relaxed);
    else if (paramId == "downsample") downsample.store(juce::jlimit(1.0f, 32.0f, value), std::memory_order_relaxed);
    else if (paramId == "noise") noiseAmount.store(juce::jlimit(0.0f, 0.5f, value), std::memory_order_relaxed);
    else if (paramId == "filter") postFilterHz.store(juce::jlimit(400.0f, 20000.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
}

float RackBitcrusher::getParameter(const juce::String& paramId) const
{
    if (paramId == "bits") return bitDepth.load(std::memory_order_relaxed);
    if (paramId == "downsample") return downsample.load(std::memory_order_relaxed);
    if (paramId == "noise") return noiseAmount.load(std::memory_order_relaxed);
    if (paramId == "filter") return postFilterHz.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackBitcrusher::getPresetNames() const
{
    return { "12-Bit Classic Sampler", "8-Bit Chiptune Arcade", "Downsampled Lo-Fi Chill", "Digital Crunch", "Vinyl Hiss & Grit" };
}

void RackBitcrusher::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: // 12-Bit Classic Sampler
            setParameter("bits", 12.0f); setParameter("downsample", 2.0f); setParameter("noise", 0.02f); setParameter("filter", 9000.0f); setParameter("mix", 0.85f);
            break;
        case 1: // 8-Bit Chiptune Arcade
            setParameter("bits", 8.0f); setParameter("downsample", 6.0f); setParameter("noise", 0.04f); setParameter("filter", 4500.0f); setParameter("mix", 1.0f);
            break;
        case 2: // Downsampled Lo-Fi Chill
            setParameter("bits", 10.0f); setParameter("downsample", 4.0f); setParameter("noise", 0.08f); setParameter("filter", 3800.0f); setParameter("mix", 0.7f);
            break;
        case 3: // Digital Crunch
            setParameter("bits", 5.0f); setParameter("downsample", 8.0f); setParameter("noise", 0.12f); setParameter("filter", 7500.0f); setParameter("mix", 0.65f);
            break;
        case 4: // Vinyl Hiss & Grit
            setParameter("bits", 14.0f); setParameter("downsample", 1.0f); setParameter("noise", 0.18f); setParameter("filter", 5500.0f); setParameter("mix", 0.6f);
            break;
        default: break;
    }
}

void RackBitcrusher::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    float bits = bitDepth.load(std::memory_order_relaxed);
    float ds = downsample.load(std::memory_order_relaxed);
    float noise = noiseAmount.load(std::memory_order_relaxed);
    float filterHz = postFilterHz.load(std::memory_order_relaxed);

    float numLevels = std::pow(2.0f, bits);
    float invLevels = 1.0f / numLevels;
    float alpha = std::min(0.95f, 1.0f - std::exp(-2.0f * juce::MathConstants<float>::pi * filterHz / static_cast<float>(currentSampleRate)));

    for (int i = 0; i < numSamples; ++i)
    {
        sampleCounter += 1.0f;
        if (sampleCounter >= ds)
        {
            sampleCounter = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                float in = buffer.getSample(ch, i);
                // Quantize to bit depth
                float quantized = std::floor(in * numLevels + 0.5f) * invLevels;
                if (ch == 0) holdL = quantized;
                else holdR = quantized;
            }
        }

        // Add subtle noise
        rngState = rngState * 1664525u + 1013904223u;
        float randomNoise = (static_cast<float>(rngState & 0xFFFF) / 32768.0f - 1.0f) * noise * 0.2f;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float crushed = ((ch == 0) ? holdL : holdR) + randomNoise;
            float& fState = (ch == 0) ? postFilterStateL : postFilterStateR;
            fState += alpha * (crushed - fState);

            float dry = dryCopy.getSample(ch, i);
            buffer.setSample(ch, i, dry * (1.0f - curMix) + fState * curMix);
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  8. 3-Band Parametric EQ Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackParametricEQ::RackParametricEQ()
{
    loadPreset(0);
}

void RackParametricEQ::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = sampleRate;
    reset();
}

void RackParametricEQ::reset()
{
    lowStateL = lowStateR = { 0, 0, 0, 0 };
    midStateL = midStateR = { 0, 0, 0, 0 };
    highStateL = highStateR = { 0, 0, 0, 0 };
}

std::vector<EffectParamInfo> RackParametricEQ::getParameterInfos() const
{
    return {
        { "lowgain", "Low Gain", -18.0f, 18.0f, 0.0f, "dB" },
        { "lowfreq", "Low Freq", 40.0f, 400.0f, 120.0f, "Hz" },
        { "midgain", "Mid Gain", -18.0f, 18.0f, 0.0f, "dB" },
        { "midfreq", "Mid Freq", 200.0f, 8000.0f, 1200.0f, "Hz" },
        { "midq", "Mid Q", 0.5f, 5.0f, 1.2f, "" },
        { "highgain", "High Gain", -18.0f, 18.0f, 0.0f, "dB" },
        { "highfreq", "High Freq", 2000.0f, 16000.0f, 6500.0f, "Hz" }
    };
}

void RackParametricEQ::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "lowgain") lowGainDb.store(juce::jlimit(-18.0f, 18.0f, value), std::memory_order_relaxed);
    else if (paramId == "lowfreq") lowFreqHz.store(juce::jlimit(40.0f, 400.0f, value), std::memory_order_relaxed);
    else if (paramId == "midgain") midGainDb.store(juce::jlimit(-18.0f, 18.0f, value), std::memory_order_relaxed);
    else if (paramId == "midfreq") midFreqHz.store(juce::jlimit(200.0f, 8000.0f, value), std::memory_order_relaxed);
    else if (paramId == "midq") midQ.store(juce::jlimit(0.5f, 5.0f, value), std::memory_order_relaxed);
    else if (paramId == "highgain") highGainDb.store(juce::jlimit(-18.0f, 18.0f, value), std::memory_order_relaxed);
    else if (paramId == "highfreq") highFreqHz.store(juce::jlimit(2000.0f, 16000.0f, value), std::memory_order_relaxed);
}

float RackParametricEQ::getParameter(const juce::String& paramId) const
{
    if (paramId == "lowgain") return lowGainDb.load(std::memory_order_relaxed);
    if (paramId == "lowfreq") return lowFreqHz.load(std::memory_order_relaxed);
    if (paramId == "midgain") return midGainDb.load(std::memory_order_relaxed);
    if (paramId == "midfreq") return midFreqHz.load(std::memory_order_relaxed);
    if (paramId == "midq") return midQ.load(std::memory_order_relaxed);
    if (paramId == "highgain") return highGainDb.load(std::memory_order_relaxed);
    if (paramId == "highfreq") return highFreqHz.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackParametricEQ::getPresetNames() const
{
    return { "Flat", "Loudness Smile Curve", "Mid Scoop & Punch", "Vocal Air & Presence", "Deep Bass Booster" };
}

void RackParametricEQ::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: // Flat
            setParameter("lowgain", 0.0f); setParameter("midgain", 0.0f); setParameter("highgain", 0.0f);
            break;
        case 1: // Loudness Smile Curve
            setParameter("lowgain", 4.5f); setParameter("lowfreq", 100.0f); setParameter("midgain", -2.5f); setParameter("midfreq", 1000.0f); setParameter("midq", 1.0f); setParameter("highgain", 5.0f); setParameter("highfreq", 8000.0f);
            break;
        case 2: // Mid Scoop & Punch
            setParameter("lowgain", 3.0f); setParameter("lowfreq", 80.0f); setParameter("midgain", -5.0f); setParameter("midfreq", 500.0f); setParameter("midq", 1.8f); setParameter("highgain", 2.0f); setParameter("highfreq", 7000.0f);
            break;
        case 3: // Vocal Air & Presence
            setParameter("lowgain", -2.0f); setParameter("lowfreq", 120.0f); setParameter("midgain", 3.5f); setParameter("midfreq", 3000.0f); setParameter("midq", 1.4f); setParameter("highgain", 6.0f); setParameter("highfreq", 11000.0f);
            break;
        case 4: // Deep Bass Booster
            setParameter("lowgain", 7.0f); setParameter("lowfreq", 75.0f); setParameter("midgain", -1.0f); setParameter("midfreq", 800.0f); setParameter("midq", 1.0f); setParameter("highgain", 0.0f); setParameter("highfreq", 6500.0f);
            break;
        default: break;
    }
}

void RackParametricEQ::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();

    float lGain = lowGainDb.load(std::memory_order_relaxed);
    float lFreq = lowFreqHz.load(std::memory_order_relaxed);
    float mGain = midGainDb.load(std::memory_order_relaxed);
    float mFreq = midFreqHz.load(std::memory_order_relaxed);
    float mQ = midQ.load(std::memory_order_relaxed);
    float hGain = highGainDb.load(std::memory_order_relaxed);
    float hFreq = highFreqHz.load(std::memory_order_relaxed);

    if (std::abs(lGain) < 0.01f && std::abs(mGain) < 0.01f && std::abs(hGain) < 0.01f)
        return;

    struct Coeffs { float b0, b1, b2, a1, a2; };

    auto calcLowShelf = [fs = currentSampleRate](float f0, float gainDb) -> Coeffs {
        float A = std::pow(10.0f, gainDb / 40.0f);
        float w0 = 2.0f * juce::MathConstants<float>::pi * f0 / static_cast<float>(fs);
        float cosW = std::cos(w0), sinW = std::sin(w0);
        float beta = std::sqrt(A + A);
        float a0 = (A + 1.0f) + (A - 1.0f) * cosW + beta * sinW;
        return {
            (A * ((A + 1.0f) - (A - 1.0f) * cosW + beta * sinW)) / a0,
            (2.0f * A * ((A - 1.0f) - (A + 1.0f) * cosW)) / a0,
            (A * ((A + 1.0f) - (A - 1.0f) * cosW - beta * sinW)) / a0,
            (-2.0f * ((A - 1.0f) + (A + 1.0f) * cosW)) / a0,
            ((A + 1.0f) + (A - 1.0f) * cosW - beta * sinW) / a0
        };
    };

    auto calcPeaking = [fs = currentSampleRate](float f0, float gainDb, float Q) -> Coeffs {
        float A = std::pow(10.0f, gainDb / 40.0f);
        float w0 = 2.0f * juce::MathConstants<float>::pi * f0 / static_cast<float>(fs);
        float cosW = std::cos(w0), sinW = std::sin(w0);
        float alpha = sinW / (2.0f * Q);
        float a0 = 1.0f + alpha / A;
        return {
            (1.0f + alpha * A) / a0,
            (-2.0f * cosW) / a0,
            (1.0f - alpha * A) / a0,
            (-2.0f * cosW) / a0,
            (1.0f - alpha / A) / a0
        };
    };

    auto calcHighShelf = [fs = currentSampleRate](float f0, float gainDb) -> Coeffs {
        float A = std::pow(10.0f, gainDb / 40.0f);
        float w0 = 2.0f * juce::MathConstants<float>::pi * f0 / static_cast<float>(fs);
        float cosW = std::cos(w0), sinW = std::sin(w0);
        float beta = std::sqrt(A + A);
        float a0 = (A + 1.0f) - (A - 1.0f) * cosW + beta * sinW;
        return {
            (A * ((A + 1.0f) + (A - 1.0f) * cosW + beta * sinW)) / a0,
            (-2.0f * A * ((A - 1.0f) + (A + 1.0f) * cosW)) / a0,
            (A * ((A + 1.0f) + (A - 1.0f) * cosW - beta * sinW)) / a0,
            (2.0f * ((A - 1.0f) - (A + 1.0f) * cosW)) / a0,
            ((A + 1.0f) - (A - 1.0f) * cosW - beta * sinW) / a0
        };
    };

    Coeffs cLow = calcLowShelf(lFreq, lGain);
    Coeffs cMid = calcPeaking(mFreq, mGain, mQ);
    Coeffs cHigh = calcHighShelf(hFreq, hGain);

    auto applyFilter = [](float in, FilterState& s, const Coeffs& c) -> float {
        float out = c.b0 * in + c.b1 * s.x1 + c.b2 * s.x2 - c.a1 * s.y1 - c.a2 * s.y2;
        s.x2 = s.x1; s.x1 = in;
        s.y2 = s.y1; s.y1 = out;
        return out;
    };

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* writePtr = buffer.getWritePointer(ch);
        FilterState& sL = (ch == 0) ? lowStateL : lowStateR;
        FilterState& sM = (ch == 0) ? midStateL : midStateR;
        FilterState& sH = (ch == 0) ? highStateL : highStateR;

        for (int i = 0; i < numSamples; ++i)
        {
            float s = writePtr[i];
            if (std::abs(lGain) >= 0.01f) s = applyFilter(s, sL, cLow);
            if (std::abs(mGain) >= 0.01f) s = applyFilter(s, sM, cMid);
            if (std::abs(hGain) >= 0.01f) s = applyFilter(s, sH, cHigh);
            writePtr[i] = s;
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  9. Pitch Shifter & Harmonizer Implementation (Signalsmith Stretch real-time engine)
// ─────────────────────────────────────────────────────────────────────────────
struct RackPitchShifter::StretchImpl
{
#if defined(OWMB_HAS_SIGNALSMITH_STRETCH)
    signalsmith::stretch::SignalsmithStretch<float> stretch;
    int preparedChannels { 0 };
    double preparedRate { 0.0 };
    float lastSemitones { -999.0f };
    float lastTonality { -999.0f };

    void prepare(int numChannels, double sampleRate)
    {
        preparedChannels = std::max(1, std::min(2, numChannels));
        preparedRate = sampleRate > 0.0 ? sampleRate : 44100.0;
        stretch.presetCheaper(preparedChannels, static_cast<float>(preparedRate), true);
        stretch.reset();
        lastSemitones = -999.0f;
        lastTonality = -999.0f;
    }

    void reset()
    {
        if (preparedChannels > 0)
            stretch.reset();
    }
#endif
};

RackPitchShifter::RackPitchShifter()
    : stretchImpl(std::make_unique<StretchImpl>())
{
    loadPreset(0);
}

RackPitchShifter::~RackPitchShifter() = default;

void RackPitchShifter::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    grainSizeSamples = static_cast<float>(sampleRate * 0.045); // fallback grain
    int maxDelay = static_cast<int>(sampleRate * 0.25);
    delayBufferL.assign(maxDelay, 0.0f);
    delayBufferR.assign(maxDelay, 0.0f);
    writePos = 0;
    readHead1 = 0.0;
    readHead2 = grainSizeSamples * 0.5;
    dryCopy.setSize(2, std::max(64, maxBlockSize));
    wetBuf.setSize(2, std::max(64, maxBlockSize));

#if defined(OWMB_HAS_SIGNALSMITH_STRETCH)
    stretchImpl->prepare(2, sampleRate);
#endif
}

void RackPitchShifter::reset()
{
    std::fill(delayBufferL.begin(), delayBufferL.end(), 0.0f);
    std::fill(delayBufferR.begin(), delayBufferR.end(), 0.0f);
    writePos = 0;
    readHead1 = 0.0;
    readHead2 = grainSizeSamples * 0.5;
#if defined(OWMB_HAS_SIGNALSMITH_STRETCH)
    stretchImpl->reset();
#endif
}

std::vector<EffectParamInfo> RackPitchShifter::getParameterInfos() const
{
    return {
        { "pitch", "Pitch Shift", -24.0f, 24.0f, 0.0f, "st", true },
        { "fine", "Fine Tune", -50.0f, 50.0f, 0.0f, "ct" },
        { "mix", "Mix", 0.0f, 1.0f, 0.5f, "%" },
        { "tonality", "Tonality", 0.0f, 1.0f, 0.5f, "%" }
    };
}

void RackPitchShifter::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "pitch") semitones.store(juce::jlimit(-24.0f, 24.0f, value), std::memory_order_relaxed);
    else if (paramId == "fine") fineTuneCents.store(juce::jlimit(-50.0f, 50.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
    else if (paramId == "tonality") tonality.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
}

float RackPitchShifter::getParameter(const juce::String& paramId) const
{
    if (paramId == "pitch") return semitones.load(std::memory_order_relaxed);
    if (paramId == "fine") return fineTuneCents.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    if (paramId == "tonality") return tonality.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackPitchShifter::getPresetNames() const
{
    return { "Sub Octave (-12st)", "Upper Octave (+12st)", "Fifth Up (+7st)", "Detuned Doubler (+9ct)", "Fifth Down (-5st)", "Full Shimmer (+24st)" };
}

void RackPitchShifter::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: // Sub Octave
            setParameter("pitch", -12.0f); setParameter("fine", 0.0f); setParameter("mix", 0.5f); setParameter("tonality", 0.5f);
            break;
        case 1: // Upper Octave
            setParameter("pitch", 12.0f); setParameter("fine", 0.0f); setParameter("mix", 0.45f); setParameter("tonality", 0.55f);
            break;
        case 2: // Fifth Up
            setParameter("pitch", 7.0f); setParameter("fine", 0.0f); setParameter("mix", 0.40f); setParameter("tonality", 0.6f);
            break;
        case 3: // Detuned Doubler
            setParameter("pitch", 0.0f); setParameter("fine", 9.0f); setParameter("mix", 0.5f); setParameter("tonality", 0.5f);
            break;
        case 4: // Fifth Down
            setParameter("pitch", -5.0f); setParameter("fine", 0.0f); setParameter("mix", 0.40f); setParameter("tonality", 0.55f);
            break;
        case 5: // Full Shimmer (+24st)
            setParameter("pitch", 24.0f); setParameter("fine", 4.0f); setParameter("mix", 0.35f); setParameter("tonality", 0.65f);
            break;
        default: break;
    }
}

void RackPitchShifter::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = std::min(2, buffer.getNumChannels());
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);
    float semis = semitones.load(std::memory_order_relaxed);
    float fine = fineTuneCents.load(std::memory_order_relaxed);

    if (std::abs(semis) < 0.01f && std::abs(fine) < 0.01f)
        return;

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

#if defined(OWMB_HAS_SIGNALSMITH_STRETCH)
    if (stretchImpl != nullptr)
    {
        if (stretchImpl->preparedChannels != numChannels)
            stretchImpl->prepare(numChannels, currentSampleRate > 0.0 ? currentSampleRate : 44100.0);

        const float totalSemi = semis + fine * 0.01f;
        const float curTonality = tonality.load(std::memory_order_relaxed);
        if (std::abs(totalSemi - stretchImpl->lastSemitones) > 0.001f
            || std::abs(curTonality - stretchImpl->lastTonality) > 0.005f)
        {
            const float limitHz = 2000.0f + curTonality * 10000.0f;
            const float tonalityNorm = limitHz / static_cast<float>(std::max(8000.0, stretchImpl->preparedRate));
            stretchImpl->stretch.setTransposeSemitones(totalSemi, tonalityNorm);
            stretchImpl->lastSemitones = totalSemi;
            stretchImpl->lastTonality = curTonality;
        }

        wetBuf.setSize(numChannels, numSamples, false, false, true);
        const float* inPtrs[2] = { dryCopy.getReadPointer(0),
                                   numChannels > 1 ? dryCopy.getReadPointer(1) : dryCopy.getReadPointer(0) };
        float* outPtrs[2] = { wetBuf.getWritePointer(0),
                              numChannels > 1 ? wetBuf.getWritePointer(1) : wetBuf.getWritePointer(0) };

        stretchImpl->stretch.process(inPtrs, numSamples, outPtrs, numSamples);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float* d = dryCopy.getReadPointer(ch);
            const float* w = wetBuf.getReadPointer(ch);
            float* dst = buffer.getWritePointer(ch);
            for (int i = 0; i < numSamples; ++i)
                dst[i] = d[i] * (1.0f - curMix) + w[i] * curMix;
        }
        return;
    }
#endif

    if (delayBufferL.empty())
        return;

    float pitchRatio = std::pow(2.0f, (semis + fine / 100.0f) / 12.0f);
    double rate = 1.0 - pitchRatio; // read head advance relative to write pos

    size_t bufSize = delayBufferL.size();
    float gSize = grainSizeSamples;

    for (int i = 0; i < numSamples; ++i)
    {
        delayBufferL[writePos] = buffer.getSample(0, i);
        if (numChannels > 1) delayBufferR[writePos] = buffer.getSample(1, i);

        readHead1 += rate;
        readHead2 += rate;

        while (readHead1 >= gSize) readHead1 -= gSize;
        while (readHead1 < 0.0) readHead1 += gSize;
        while (readHead2 >= gSize) readHead2 -= gSize;
        while (readHead2 < 0.0) readHead2 += gSize;

        // Triangular crossfade windows
        float win1 = 1.0f - std::abs((2.0f * static_cast<float>(readHead1) / gSize) - 1.0f);
        float win2 = 1.0f - std::abs((2.0f * static_cast<float>(readHead2) / gSize) - 1.0f);

        auto readGrain = [&](const std::vector<float>& buf, double head) -> float {
            float rPos = static_cast<float>(writePos) - static_cast<float>(head);
            while (rPos < 0.0f) rPos += bufSize;
            size_t idx0 = static_cast<size_t>(rPos) % bufSize;
            size_t idx1 = (idx0 + 1) % bufSize;
            float frac = rPos - std::floor(rPos);
            return buf[idx0] + frac * (buf[idx1] - buf[idx0]);
        };

        float wetL = readGrain(delayBufferL, readHead1) * win1 + readGrain(delayBufferL, readHead2) * win2;
        float wetR = readGrain(delayBufferR, readHead1) * win1 + readGrain(delayBufferR, readHead2) * win2;

        writePos = (writePos + 1) % bufSize;

        float dryL = dryCopy.getSample(0, i);
        buffer.setSample(0, i, dryL * (1.0f - curMix) + wetL * curMix);
        if (numChannels > 1)
        {
            float dryR = dryCopy.getSample(1, i);
            buffer.setSample(1, i, dryR * (1.0f - curMix) + wetR * curMix);
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  10. Tremolo & Auto-Panner Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackTremolo::RackTremolo()
{
    loadPreset(0);
}

void RackTremolo::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    phase = 0.0;
    dryCopy.setSize(2, maxBlockSize);
}

void RackTremolo::reset()
{
    phase = 0.0;
}

std::vector<EffectParamInfo> RackTremolo::getParameterInfos() const
{
    return {
        { "rate", "Rate", 0.2f, 20.0f, 4.0f, "Hz" },
        { "depth", "Depth", 0.0f, 1.0f, 0.65f, "%" },
        { "shape", "LFO Waveform", 0.0f, 2.0f, 0.0f, "", true, { "Sine", "Triangle", "Square" } },
        { "phase", "Stereo Phase", 0.0f, 180.0f, 90.0f, "deg" },
        { "mix", "Mix", 0.0f, 1.0f, 1.0f, "%" }
    };
}

void RackTremolo::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "rate") rateHz.store(juce::jlimit(0.2f, 20.0f, value), std::memory_order_relaxed);
    else if (paramId == "depth") depth.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
    else if (paramId == "shape") shape.store(std::round(juce::jlimit(0.0f, 2.0f, value)), std::memory_order_relaxed);
    else if (paramId == "phase") stereoPhaseDeg.store(juce::jlimit(0.0f, 180.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
}

float RackTremolo::getParameter(const juce::String& paramId) const
{
    if (paramId == "rate") return rateHz.load(std::memory_order_relaxed);
    if (paramId == "depth") return depth.load(std::memory_order_relaxed);
    if (paramId == "shape") return shape.load(std::memory_order_relaxed);
    if (paramId == "phase") return stereoPhaseDeg.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackTremolo::getPresetNames() const
{
    return { "Vintage Tube Tremolo", "Stereo Auto-Pan", "Helicopter Square Chop", "Slow Ambient Drift", "Fast Rotary Flutter" };
}

void RackTremolo::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: // Vintage Tube Tremolo
            setParameter("rate", 4.2f); setParameter("depth", 0.65f); setParameter("shape", 0.0f); setParameter("phase", 0.0f); setParameter("mix", 1.0f);
            break;
        case 1: // Stereo Auto-Pan
            setParameter("rate", 1.8f); setParameter("depth", 0.85f); setParameter("shape", 0.0f); setParameter("phase", 180.0f); setParameter("mix", 1.0f);
            break;
        case 2: // Helicopter Square Chop
            setParameter("rate", 8.0f); setParameter("depth", 0.95f); setParameter("shape", 2.0f); setParameter("phase", 0.0f); setParameter("mix", 1.0f);
            break;
        case 3: // Slow Ambient Drift
            setParameter("rate", 0.45f); setParameter("depth", 0.50f); setParameter("shape", 1.0f); setParameter("phase", 120.0f); setParameter("mix", 0.9f);
            break;
        case 4: // Fast Rotary Flutter
            setParameter("rate", 12.0f); setParameter("depth", 0.40f); setParameter("shape", 0.0f); setParameter("phase", 90.0f); setParameter("mix", 0.75f);
            break;
        default: break;
    }
}

void RackTremolo::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    float rHz = rateHz.load(std::memory_order_relaxed);
    float dep = depth.load(std::memory_order_relaxed);
    int waveShape = static_cast<int>(shape.load(std::memory_order_relaxed));
    float sPhase = stereoPhaseDeg.load(std::memory_order_relaxed) * (juce::MathConstants<float>::pi / 180.0f);

    double phaseInc = 2.0 * juce::MathConstants<double>::pi * rHz / currentSampleRate;

    auto evalLfo = [&](double p) -> float {
        float normP = static_cast<float>(std::fmod(p / (2.0 * juce::MathConstants<double>::pi), 1.0));
        if (normP < 0.0f) normP += 1.0f;

        if (waveShape == 1) // Triangle
            return (normP < 0.5f) ? (4.0f * normP - 1.0f) : (3.0f - 4.0f * normP);
        if (waveShape == 2) // Square
            return (normP < 0.5f) ? 1.0f : -1.0f;
        return static_cast<float>(std::sin(p)); // Sine
    };

    for (int i = 0; i < numSamples; ++i)
    {
        float lfoL = evalLfo(phase);
        float lfoR = evalLfo(phase + sPhase);

        float gainL = 1.0f - dep * 0.5f * (1.0f - lfoL);
        float gainR = 1.0f - dep * 0.5f * (1.0f - lfoR);

        phase = std::fmod(phase + phaseInc, 2.0 * juce::MathConstants<double>::pi);

        float dryL = dryCopy.getSample(0, i);
        buffer.setSample(0, i, dryL * (1.0f - curMix) + dryL * gainL * curMix);

        if (numChannels > 1)
        {
            float dryR = dryCopy.getSample(1, i);
            buffer.setSample(1, i, dryR * (1.0f - curMix) + dryR * gainR * curMix);
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  11. Stereo Analog Phaser Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackPhaser::RackPhaser()
{
    reset();
}

void RackPhaser::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    dryCopy.setSize(2, maxBlockSize, false, true, false);
    reset();
}

void RackPhaser::reset()
{
    for (auto& ch : allpassStates)
        ch.fill(0.0f);
    feedbackBuffer.fill(0.0f);
    lfoPhase = 0.0;
}

std::vector<EffectParamInfo> RackPhaser::getParameterInfos() const
{
    return {
        { "rate", "Rate", 0.05f, 8.0f, 0.5f, "Hz", false, {} },
        { "depth", "Depth", 0.0f, 1.0f, 0.75f, "%", false, {} },
        { "feedback", "Feedback", -0.95f, 0.95f, 0.5f, "%", false, {} },
        { "poles", "Stages", 0.0f, 2.0f, 1.0f, "", true, { "4-Stage", "8-Stage", "12-Stage" } },
        { "spread", "Stereo", 0.0f, 180.0f, 90.0f, "°", false, {} },
        { "mix", "Mix", 0.0f, 1.0f, 0.5f, "%", false, {} }
    };
}

void RackPhaser::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "rate") rateHz.store(value, std::memory_order_relaxed);
    else if (paramId == "depth") depth.store(value, std::memory_order_relaxed);
    else if (paramId == "feedback") feedback.store(value, std::memory_order_relaxed);
    else if (paramId == "poles") poles.store(value, std::memory_order_relaxed);
    else if (paramId == "spread") stereoPhaseDeg.store(value, std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(value, std::memory_order_relaxed);
}

float RackPhaser::getParameter(const juce::String& paramId) const
{
    if (paramId == "rate") return rateHz.load(std::memory_order_relaxed);
    if (paramId == "depth") return depth.load(std::memory_order_relaxed);
    if (paramId == "feedback") return feedback.load(std::memory_order_relaxed);
    if (paramId == "poles") return poles.load(std::memory_order_relaxed);
    if (paramId == "spread") return stereoPhaseDeg.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackPhaser::getPresetNames() const
{
    return {
        "Subtle 4-Stage Drift",
        "Deep 8-Stage Sweep",
        "Vocal Liquid Jet",
        "Barber-Pole Whirlwind",
        "Vintage 70s Stomp",
        "Slow Cosmic Phase"
    };
}

void RackPhaser::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0:
            setParameter("rate", 0.3f); setParameter("depth", 0.5f); setParameter("feedback", 0.3f); setParameter("poles", 0.0f); setParameter("spread", 45.0f); setParameter("mix", 0.5f);
            break;
        case 1:
            setParameter("rate", 0.6f); setParameter("depth", 0.85f); setParameter("feedback", 0.7f); setParameter("poles", 1.0f); setParameter("spread", 90.0f); setParameter("mix", 0.5f);
            break;
        case 2:
            setParameter("rate", 1.2f); setParameter("depth", 0.9f); setParameter("feedback", -0.75f); setParameter("poles", 2.0f); setParameter("spread", 120.0f); setParameter("mix", 0.6f);
            break;
        case 3:
            setParameter("rate", 3.5f); setParameter("depth", 0.8f); setParameter("feedback", 0.8f); setParameter("poles", 1.0f); setParameter("spread", 180.0f); setParameter("mix", 0.5f);
            break;
        case 4:
            setParameter("rate", 0.4f); setParameter("depth", 0.7f); setParameter("feedback", 0.45f); setParameter("poles", 0.0f); setParameter("spread", 0.0f); setParameter("mix", 0.5f);
            break;
        case 5:
            setParameter("rate", 0.12f); setParameter("depth", 0.95f); setParameter("feedback", 0.6f); setParameter("poles", 2.0f); setParameter("spread", 90.0f); setParameter("mix", 0.5f);
            break;
        default: break;
    }
}

void RackPhaser::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);
    float fb = feedback.load(std::memory_order_relaxed);
    float dep = depth.load(std::memory_order_relaxed);
    float rHz = rateHz.load(std::memory_order_relaxed);
    int numPoles = (static_cast<int>(poles.load(std::memory_order_relaxed)) + 1) * 4;
    float spreadRad = stereoPhaseDeg.load(std::memory_order_relaxed) * juce::MathConstants<float>::pi / 180.0f;

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    double phaseInc = (2.0 * juce::MathConstants<double>::pi * rHz) / currentSampleRate;

    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            double chPhase = lfoPhase + (ch == 1 ? spreadRad : 0.0);
            float lfo = 0.5f * (1.0f + static_cast<float>(std::sin(chPhase)));
            float fMin = 200.0f;
            float fMax = 4500.0f;
            float fc = fMin + (fMax - fMin) * (lfo * dep + (1.0f - dep) * 0.5f);
            float w = static_cast<float>(std::tan(juce::MathConstants<double>::pi * fc / currentSampleRate));
            float alpha = (w - 1.0f) / (w + 1.0f);

            float input = dryCopy.getSample(ch, i) + feedbackBuffer[ch] * fb;
            float x = input;

            for (int p = 0; p < numPoles; ++p)
            {
                float y = alpha * x + allpassStates[ch][p];
                allpassStates[ch][p] = x - alpha * y;
                x = y;
            }

            feedbackBuffer[ch] = x;
            float dry = dryCopy.getSample(ch, i);
            buffer.setSample(ch, i, dry * (1.0f - curMix) + x * curMix);
        }

        lfoPhase = std::fmod(lfoPhase + phaseInc, 2.0 * juce::MathConstants<double>::pi);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  12. Tape & BBD Stereo Flanger Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackFlanger::RackFlanger()
{
    prepare(44100.0, 512);
}

void RackFlanger::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    size_t lineLen = static_cast<size_t>(sampleRate * 0.05) + 64;
    delayLineL.assign(lineLen, 0.0f);
    delayLineR.assign(lineLen, 0.0f);
    writePos = 0;
    dryCopy.setSize(2, maxBlockSize, false, true, false);
    reset();
}

void RackFlanger::reset()
{
    std::fill(delayLineL.begin(), delayLineL.end(), 0.0f);
    std::fill(delayLineR.begin(), delayLineR.end(), 0.0f);
    writePos = 0;
    lfoPhase = 0.0;
}

std::vector<EffectParamInfo> RackFlanger::getParameterInfos() const
{
    return {
        { "rate", "Rate", 0.02f, 5.0f, 0.25f, "Hz", false, {} },
        { "depth", "Depth", 0.0f, 1.0f, 0.8f, "%", false, {} },
        { "delay", "Manual", 0.2f, 12.0f, 2.5f, "ms", false, {} },
        { "feedback", "Feedback", -0.98f, 0.98f, 0.65f, "%", false, {} },
        { "spread", "Stereo", 0.0f, 1.0f, 0.7f, "%", false, {} },
        { "mix", "Mix", 0.0f, 1.0f, 0.5f, "%", false, {} }
    };
}

void RackFlanger::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "rate") rateHz.store(value, std::memory_order_relaxed);
    else if (paramId == "depth") depth.store(value, std::memory_order_relaxed);
    else if (paramId == "delay") delayMs.store(value, std::memory_order_relaxed);
    else if (paramId == "feedback") feedback.store(value, std::memory_order_relaxed);
    else if (paramId == "spread") stereoSpread.store(value, std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(value, std::memory_order_relaxed);
}

float RackFlanger::getParameter(const juce::String& paramId) const
{
    if (paramId == "rate") return rateHz.load(std::memory_order_relaxed);
    if (paramId == "depth") return depth.load(std::memory_order_relaxed);
    if (paramId == "delay") return delayMs.load(std::memory_order_relaxed);
    if (paramId == "feedback") return feedback.load(std::memory_order_relaxed);
    if (paramId == "spread") return stereoSpread.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackFlanger::getPresetNames() const
{
    return {
        "Jet Engine Sweep",
        "Through-Zero Tape Flange",
        "Subtle Metallic Edge",
        "Sci-Fi Resonator",
        "Thick 80s Dimension",
        "Deep Underwater Flange"
    };
}

void RackFlanger::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0:
            setParameter("rate", 0.2f); setParameter("depth", 0.85f); setParameter("delay", 2.0f); setParameter("feedback", 0.8f); setParameter("spread", 0.8f); setParameter("mix", 0.5f);
            break;
        case 1:
            setParameter("rate", 0.1f); setParameter("depth", 0.95f); setParameter("delay", 0.8f); setParameter("feedback", -0.7f); setParameter("spread", 0.5f); setParameter("mix", 0.5f);
            break;
        case 2:
            setParameter("rate", 0.5f); setParameter("depth", 0.4f); setParameter("delay", 1.2f); setParameter("feedback", 0.4f); setParameter("spread", 0.6f); setParameter("mix", 0.35f);
            break;
        case 3:
            setParameter("rate", 1.8f); setParameter("depth", 0.9f); setParameter("delay", 4.5f); setParameter("feedback", 0.92f); setParameter("spread", 1.0f); setParameter("mix", 0.6f);
            break;
        case 4:
            setParameter("rate", 0.35f); setParameter("depth", 0.7f); setParameter("delay", 3.0f); setParameter("feedback", -0.55f); setParameter("spread", 0.9f); setParameter("mix", 0.5f);
            break;
        case 5:
            setParameter("rate", 0.08f); setParameter("depth", 1.0f); setParameter("delay", 6.0f); setParameter("feedback", 0.75f); setParameter("spread", 0.75f); setParameter("mix", 0.55f);
            break;
        default: break;
    }
}

void RackFlanger::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);
    float fb = feedback.load(std::memory_order_relaxed);
    float dep = depth.load(std::memory_order_relaxed);
    float manDelay = delayMs.load(std::memory_order_relaxed) * 0.001f * static_cast<float>(currentSampleRate);
    float rHz = rateHz.load(std::memory_order_relaxed);
    float spreadPhase = stereoSpread.load(std::memory_order_relaxed) * juce::MathConstants<float>::pi;

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    size_t lineLen = delayLineL.size();
    if (lineLen < 128) return;

    double phaseInc = (2.0 * juce::MathConstants<double>::pi * rHz) / currentSampleRate;

    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& line = (ch == 0) ? delayLineL : delayLineR;
            double chPhase = lfoPhase + (ch == 1 ? spreadPhase : 0.0);
            float mod = 0.5f * (1.0f + static_cast<float>(std::sin(chPhase)));
            float delaySamps = juce::jlimit(1.0f, static_cast<float>(lineLen - 4), manDelay * (1.0f + dep * (mod * 2.0f - 1.0f)));

            double readPos = static_cast<double>(writePos) - delaySamps;
            if (readPos < 0.0) readPos += lineLen;

            size_t idx0 = static_cast<size_t>(readPos);
            size_t idx1 = (idx0 + 1) % lineLen;
            float frac = static_cast<float>(readPos - std::floor(readPos));
            float flanged = line[idx0] + frac * (line[idx1] - line[idx0]);

            float dry = dryCopy.getSample(ch, i);
            line[writePos] = dry + flanged * fb;

            buffer.setSample(ch, i, dry * (1.0f - curMix) + flanged * curMix);
        }

        writePos = (writePos + 1) % lineLen;
        lfoPhase = std::fmod(lfoPhase + phaseInc, 2.0 * juce::MathConstants<double>::pi);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  13. Stereo Width & Spatial Imager Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackStereoImager::RackStereoImager()
{
    reset();
}

void RackStereoImager::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = sampleRate;
    reset();
}

void RackStereoImager::reset()
{
    sideHpState = 0.0f;
}

std::vector<EffectParamInfo> RackStereoImager::getParameterInfos() const
{
    return {
        { "width", "Width", 0.0f, 2.0f, 1.35f, "%", false, {} },
        { "monobass", "Mono Bass", 20.0f, 500.0f, 120.0f, "Hz", false, {} },
        { "balance", "Balance", -1.0f, 1.0f, 0.0f, "%", false, {} },
        { "sidegain", "Side Gain", -12.0f, 12.0f, 0.0f, "dB", false, {} },
        { "midgain", "Mid Gain", -12.0f, 12.0f, 0.0f, "dB", false, {} }
    };
}

void RackStereoImager::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "width") width.store(value, std::memory_order_relaxed);
    else if (paramId == "monobass") monoBassCutoffHz.store(value, std::memory_order_relaxed);
    else if (paramId == "balance") balance.store(value, std::memory_order_relaxed);
    else if (paramId == "sidegain") sideGainDb.store(value, std::memory_order_relaxed);
    else if (paramId == "midgain") midGainDb.store(value, std::memory_order_relaxed);
}

float RackStereoImager::getParameter(const juce::String& paramId) const
{
    if (paramId == "width") return width.load(std::memory_order_relaxed);
    if (paramId == "monobass") return monoBassCutoffHz.load(std::memory_order_relaxed);
    if (paramId == "balance") return balance.load(std::memory_order_relaxed);
    if (paramId == "sidegain") return sideGainDb.load(std::memory_order_relaxed);
    if (paramId == "midgain") return midGainDb.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackStereoImager::getPresetNames() const
{
    return {
        "Master Width & Mono Bass",
        "Ultra-Wide Ambience (200%)",
        "Mono Compatibility Check",
        "Side High-Shimmer Boost",
        "Tight Vocal Centering",
        "Sub Bass Anchor (250 Hz)"
    };
}

void RackStereoImager::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0:
            setParameter("width", 1.35f); setParameter("monobass", 120.0f); setParameter("balance", 0.0f); setParameter("sidegain", 0.0f); setParameter("midgain", 0.0f);
            break;
        case 1:
            setParameter("width", 1.85f); setParameter("monobass", 150.0f); setParameter("balance", 0.0f); setParameter("sidegain", 2.5f); setParameter("midgain", -1.0f);
            break;
        case 2:
            setParameter("width", 0.0f); setParameter("monobass", 20.0f); setParameter("balance", 0.0f); setParameter("sidegain", 0.0f); setParameter("midgain", 0.0f);
            break;
        case 3:
            setParameter("width", 1.5f); setParameter("monobass", 200.0f); setParameter("balance", 0.0f); setParameter("sidegain", 3.0f); setParameter("midgain", 0.0f);
            break;
        case 4:
            setParameter("width", 0.85f); setParameter("monobass", 100.0f); setParameter("balance", 0.0f); setParameter("sidegain", -2.0f); setParameter("midgain", 1.5f);
            break;
        case 5:
            setParameter("width", 1.25f); setParameter("monobass", 250.0f); setParameter("balance", 0.0f); setParameter("sidegain", 0.5f); setParameter("midgain", 0.0f);
            break;
        default: break;
    }
}

void RackStereoImager::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0 || buffer.getNumChannels() < 2)
        return;

    int numSamples = buffer.getNumSamples();
    float w = width.load(std::memory_order_relaxed);
    float mbFreq = monoBassCutoffHz.load(std::memory_order_relaxed);
    float bal = balance.load(std::memory_order_relaxed);
    float sGain = std::pow(10.0f, sideGainDb.load(std::memory_order_relaxed) / 20.0f);
    float mGain = std::pow(10.0f, midGainDb.load(std::memory_order_relaxed) / 20.0f);

    float alpha = static_cast<float>(std::exp(-2.0 * juce::MathConstants<double>::pi * mbFreq / currentSampleRate));
    float panL = (bal < 0.0f) ? 1.0f : (1.0f - bal);
    float panR = (bal > 0.0f) ? 1.0f : (1.0f + bal);

    auto* left = buffer.getWritePointer(0);
    auto* right = buffer.getWritePointer(1);

    for (int i = 0; i < numSamples; ++i)
    {
        float l = left[i];
        float r = right[i];

        float mid = (l + r) * 0.5f * mGain;
        float rawSide = (l - r) * 0.5f;

        sideHpState = rawSide - (rawSide - sideHpState) * alpha;
        float side = (rawSide - sideHpState) * w * sGain;

        left[i] = (mid + side) * panL;
        right[i] = (mid - side) * panR;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  14. Dynamic Auto-Wah & Envelope Filter Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackAutoWah::RackAutoWah()
{
    reset();
}

void RackAutoWah::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    dryCopy.setSize(2, maxBlockSize, false, true, false);
    reset();
}

void RackAutoWah::reset()
{
    envFollower = 0.0f;
    s1[0] = s1[1] = 0.0f;
    s2[0] = s2[1] = 0.0f;
}

std::vector<EffectParamInfo> RackAutoWah::getParameterInfos() const
{
    return {
        { "sens", "Sensitivity", 0.0f, 1.0f, 0.6f, "%", false, {} },
        { "depth", "Depth", 0.0f, 1.0f, 0.75f, "%", false, {} },
        { "q", "Resonance", 0.5f, 10.0f, 4.5f, "", false, {} },
        { "base", "Base Freq", 40.0f, 3000.0f, 350.0f, "Hz", false, {} },
        { "attack", "Attack", 1.0f, 100.0f, 12.0f, "ms", false, {} },
        { "release", "Release", 20.0f, 500.0f, 120.0f, "ms", false, {} },
        { "mode", "Type", 0.0f, 2.0f, 0.0f, "", true, { "Lowpass", "Bandpass", "Highpass" } },
        { "mix", "Mix", 0.0f, 1.0f, 0.85f, "%", false, {} }
    };
}

void RackAutoWah::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "sens") sensitivity.store(value, std::memory_order_relaxed);
    else if (paramId == "depth") depth.store(value, std::memory_order_relaxed);
    else if (paramId == "q") resonance.store(value, std::memory_order_relaxed);
    else if (paramId == "base") baseCutoffHz.store(value, std::memory_order_relaxed);
    else if (paramId == "attack") attackMs.store(value, std::memory_order_relaxed);
    else if (paramId == "release") releaseMs.store(value, std::memory_order_relaxed);
    else if (paramId == "mode") mode.store(value, std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(value, std::memory_order_relaxed);
}

float RackAutoWah::getParameter(const juce::String& paramId) const
{
    if (paramId == "sens") return sensitivity.load(std::memory_order_relaxed);
    if (paramId == "depth") return depth.load(std::memory_order_relaxed);
    if (paramId == "q") return resonance.load(std::memory_order_relaxed);
    if (paramId == "base") return baseCutoffHz.load(std::memory_order_relaxed);
    if (paramId == "attack") return attackMs.load(std::memory_order_relaxed);
    if (paramId == "release") return releaseMs.load(std::memory_order_relaxed);
    if (paramId == "mode") return mode.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackAutoWah::getPresetNames() const
{
    return {
        "Classic Funk Wah",
        "Subtle Dynamic Pluck",
        "Acid Squawk Bandpass",
        "Down-Sweep Duck",
        "Talkbox Vowel",
        "Punchy Slap Bass"
    };
}

void RackAutoWah::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0:
            setParameter("sens", 0.65f); setParameter("depth", 0.8f); setParameter("q", 5.0f); setParameter("base", 300.0f); setParameter("attack", 10.0f); setParameter("release", 110.0f); setParameter("mode", 0.0f); setParameter("mix", 0.9f);
            break;
        case 1:
            setParameter("sens", 0.45f); setParameter("depth", 0.5f); setParameter("q", 2.5f); setParameter("base", 500.0f); setParameter("attack", 5.0f); setParameter("release", 75.0f); setParameter("mode", 0.0f); setParameter("mix", 0.65f);
            break;
        case 2:
            setParameter("sens", 0.8f); setParameter("depth", 0.9f); setParameter("q", 8.0f); setParameter("base", 200.0f); setParameter("attack", 8.0f); setParameter("release", 140.0f); setParameter("mode", 1.0f); setParameter("mix", 0.85f);
            break;
        case 3:
            setParameter("sens", 0.55f); setParameter("depth", 0.7f); setParameter("q", 3.8f); setParameter("base", 1800.0f); setParameter("attack", 15.0f); setParameter("release", 220.0f); setParameter("mode", 0.0f); setParameter("mix", 0.8f);
            break;
        case 4:
            setParameter("sens", 0.75f); setParameter("depth", 0.85f); setParameter("q", 6.5f); setParameter("base", 450.0f); setParameter("attack", 18.0f); setParameter("release", 160.0f); setParameter("mode", 1.0f); setParameter("mix", 0.95f);
            break;
        case 5:
            setParameter("sens", 0.7f); setParameter("depth", 0.7f); setParameter("q", 4.0f); setParameter("base", 120.0f); setParameter("attack", 6.0f); setParameter("release", 90.0f); setParameter("mode", 0.0f); setParameter("mix", 0.8f);
            break;
        default: break;
    }
}

void RackAutoWah::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);
    float sens = sensitivity.load(std::memory_order_relaxed);
    float dep = depth.load(std::memory_order_relaxed);
    float q = resonance.load(std::memory_order_relaxed);
    float baseF = baseCutoffHz.load(std::memory_order_relaxed);
    float attCoeff = static_cast<float>(std::exp(-1.0 / ((attackMs.load(std::memory_order_relaxed) * 0.001f) * currentSampleRate)));
    float relCoeff = static_cast<float>(std::exp(-1.0 / ((releaseMs.load(std::memory_order_relaxed) * 0.001f) * currentSampleRate)));
    int fMode = static_cast<int>(mode.load(std::memory_order_relaxed));

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        float inputMag = std::abs(dryCopy.getSample(0, i));
        if (numChannels > 1)
            inputMag = std::max(inputMag, std::abs(dryCopy.getSample(1, i)));

        if (inputMag > envFollower)
            envFollower = inputMag + attCoeff * (envFollower - inputMag);
        else
            envFollower = inputMag + relCoeff * (envFollower - inputMag);

        float modFc = baseF * std::pow(2.0f, envFollower * sens * dep * 4.0f);
        modFc = juce::jlimit(20.0f, static_cast<float>(currentSampleRate * 0.48), modFc);

        float g = static_cast<float>(std::tan(juce::MathConstants<double>::pi * modFc / currentSampleRate));
        float k = 1.0f / q;
        float a1 = 1.0f / (1.0f + g * (g + k));
        float a2 = g * a1;
        float a3 = g * a2;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float in = dryCopy.getSample(ch, i);
            float v3 = in - s2[ch];
            float v1 = a1 * s1[ch] + a2 * v3;
            float v2 = s2[ch] + a2 * s1[ch] + a3 * v3;
            s1[ch] = 2.0f * v1 - s1[ch];
            s2[ch] = 2.0f * v2 - s2[ch];

            float lp = v2;
            float bp = v1;
            float hp = in - k * v1 - v2;

            float out = (fMode == 1) ? bp : ((fMode == 2) ? hp : lp);
            buffer.setSample(ch, i, in * (1.0f - curMix) + out * curMix);
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  15. Metallic Ring Modulator Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackRingModulator::RackRingModulator()
{
    reset();
}

void RackRingModulator::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    dryCopy.setSize(2, maxBlockSize, false, true, false);
    reset();
}

void RackRingModulator::reset()
{
    carrierPhase = 0.0;
    lfoPhase = 0.0;
}

std::vector<EffectParamInfo> RackRingModulator::getParameterInfos() const
{
    return {
        { "carrier", "Carrier Freq", 1.0f, 4000.0f, 440.0f, "Hz", false, {} },
        { "shape", "Waveform", 0.0f, 2.0f, 0.0f, "", true, { "Sine", "Triangle", "Square" } },
        { "lforate", "LFO Rate", 0.0f, 20.0f, 0.0f, "Hz", false, {} },
        { "lfodepth", "LFO Depth", 0.0f, 1.0f, 0.0f, "%", false, {} },
        { "mix", "Mix", 0.0f, 1.0f, 0.6f, "%", false, {} }
    };
}

void RackRingModulator::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "carrier") carrierFreqHz.store(value, std::memory_order_relaxed);
    else if (paramId == "shape") waveShape.store(value, std::memory_order_relaxed);
    else if (paramId == "lforate") lfoRateHz.store(value, std::memory_order_relaxed);
    else if (paramId == "lfodepth") lfoDepth.store(value, std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(value, std::memory_order_relaxed);
}

float RackRingModulator::getParameter(const juce::String& paramId) const
{
    if (paramId == "carrier") return carrierFreqHz.load(std::memory_order_relaxed);
    if (paramId == "shape") return waveShape.load(std::memory_order_relaxed);
    if (paramId == "lforate") return lfoRateHz.load(std::memory_order_relaxed);
    if (paramId == "lfodepth") return lfoDepth.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackRingModulator::getPresetNames() const
{
    return {
        "Sci-Fi Dalek Robot",
        "Tubular Bells",
        "Subtle Harmonic Clang",
        "Tremolo Ring Stutter",
        "Alien Transmission",
        "Sub Harmonic Drone (60 Hz)"
    };
}

void RackRingModulator::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0:
            setParameter("carrier", 280.0f); setParameter("shape", 0.0f); setParameter("lforate", 0.0f); setParameter("lfodepth", 0.0f); setParameter("mix", 0.75f);
            break;
        case 1:
            setParameter("carrier", 1120.0f); setParameter("shape", 1.0f); setParameter("lforate", 0.0f); setParameter("lfodepth", 0.0f); setParameter("mix", 0.5f);
            break;
        case 2:
            setParameter("carrier", 640.0f); setParameter("shape", 0.0f); setParameter("lforate", 2.0f); setParameter("lfodepth", 0.25f); setParameter("mix", 0.35f);
            break;
        case 3:
            setParameter("carrier", 18.0f); setParameter("shape", 2.0f); setParameter("lforate", 0.0f); setParameter("lfodepth", 0.0f); setParameter("mix", 0.8f);
            break;
        case 4:
            setParameter("carrier", 880.0f); setParameter("shape", 2.0f); setParameter("lforate", 6.5f); setParameter("lfodepth", 0.8f); setParameter("mix", 0.65f);
            break;
        case 5:
            setParameter("carrier", 60.0f); setParameter("shape", 0.0f); setParameter("lforate", 0.5f); setParameter("lfodepth", 0.15f); setParameter("mix", 0.5f);
            break;
        default: break;
    }
}

void RackRingModulator::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);
    float baseCarrier = carrierFreqHz.load(std::memory_order_relaxed);
    int shape = static_cast<int>(waveShape.load(std::memory_order_relaxed));
    float lfoR = lfoRateHz.load(std::memory_order_relaxed);
    float lfoD = lfoDepth.load(std::memory_order_relaxed);

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    double lfoInc = (2.0 * juce::MathConstants<double>::pi * lfoR) / currentSampleRate;

    for (int i = 0; i < numSamples; ++i)
    {
        float lfoVal = (lfoR > 0.001f) ? static_cast<float>(std::sin(lfoPhase)) : 0.0f;
        float actualCarrier = baseCarrier * (1.0f + lfoVal * lfoD);
        double carrierInc = (2.0 * juce::MathConstants<double>::pi * actualCarrier) / currentSampleRate;

        float carrierVal = 0.0f;
        double normP = carrierPhase / (2.0 * juce::MathConstants<double>::pi);
        normP = normP - std::floor(normP);

        if (shape == 1)
            carrierVal = (normP < 0.5) ? static_cast<float>(4.0 * normP - 1.0) : static_cast<float>(3.0 - 4.0 * normP);
        else if (shape == 2)
            carrierVal = (normP < 0.5) ? 1.0f : -1.0f;
        else
            carrierVal = static_cast<float>(std::sin(carrierPhase));

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float dry = dryCopy.getSample(ch, i);
            float wet = dry * carrierVal;
            buffer.setSample(ch, i, dry * (1.0f - curMix) + wet * curMix);
        }

        carrierPhase = std::fmod(carrierPhase + carrierInc, 2.0 * juce::MathConstants<double>::pi);
        lfoPhase = std::fmod(lfoPhase + lfoInc, 2.0 * juce::MathConstants<double>::pi);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  16. Vintage Amp & Cabinet Simulator Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackAmpCabinet::RackAmpCabinet()
{
    reset();
}

void RackAmpCabinet::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    dryCopy.setSize(2, maxBlockSize, false, true, false);
    reset();
}

void RackAmpCabinet::reset()
{
    sBass[0] = sBass[1] = 0.0f;
    sTreble[0] = sTreble[1] = 0.0f;
    sCab[0] = sCab[1] = 0.0f;
}

std::vector<EffectParamInfo> RackAmpCabinet::getParameterInfos() const
{
    return {
        { "drive", "Drive", 0.0f, 1.0f, 0.45f, "%", false, {} },
        { "bass", "Bass", 0.0f, 1.0f, 0.5f, "%", false, {} },
        { "mid", "Middle", 0.0f, 1.0f, 0.5f, "%", false, {} },
        { "treble", "Treble", 0.0f, 1.0f, 0.5f, "%", false, {} },
        { "presence", "Presence", 0.0f, 1.0f, 0.5f, "%", false, {} },
        { "cab", "Cabinet", 0.0f, 4.0f, 0.0f, "", true, { "British 4x12", "Tweed 1x12", "Boutique 2x12", "Ampeg 8x10", "Radio Horn" } },
        { "output", "Master", -18.0f, 6.0f, -2.0f, "dB", false, {} },
        { "mix", "Mix", 0.0f, 1.0f, 1.0f, "%", false, {} }
    };
}

void RackAmpCabinet::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "drive") drive.store(value, std::memory_order_relaxed);
    else if (paramId == "bass") bass.store(value, std::memory_order_relaxed);
    else if (paramId == "mid") mid.store(value, std::memory_order_relaxed);
    else if (paramId == "treble") treble.store(value, std::memory_order_relaxed);
    else if (paramId == "presence") presence.store(value, std::memory_order_relaxed);
    else if (paramId == "cab") cabinetType.store(value, std::memory_order_relaxed);
    else if (paramId == "output") outputGainDb.store(value, std::memory_order_relaxed);
    else if (paramId == "mix") mix.store(value, std::memory_order_relaxed);
}

float RackAmpCabinet::getParameter(const juce::String& paramId) const
{
    if (paramId == "drive") return drive.load(std::memory_order_relaxed);
    if (paramId == "bass") return bass.load(std::memory_order_relaxed);
    if (paramId == "mid") return mid.load(std::memory_order_relaxed);
    if (paramId == "treble") return treble.load(std::memory_order_relaxed);
    if (paramId == "presence") return presence.load(std::memory_order_relaxed);
    if (paramId == "cab") return cabinetType.load(std::memory_order_relaxed);
    if (paramId == "output") return outputGainDb.load(std::memory_order_relaxed);
    if (paramId == "mix") return mix.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackAmpCabinet::getPresetNames() const
{
    return {
        "British 4x12 Crunch",
        "Warm Tweed Clean",
        "Ampeg Bass Punch",
        "High-Gain Solo Lead",
        "Lo-Fi Phone Speaker",
        "Boutique Chime"
    };
}

void RackAmpCabinet::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0:
            setParameter("drive", 0.6f); setParameter("bass", 0.55f); setParameter("mid", 0.65f); setParameter("treble", 0.6f); setParameter("presence", 0.55f); setParameter("cab", 0.0f); setParameter("output", -3.0f); setParameter("mix", 1.0f);
            break;
        case 1:
            setParameter("drive", 0.22f); setParameter("bass", 0.6f); setParameter("mid", 0.5f); setParameter("treble", 0.45f); setParameter("presence", 0.4f); setParameter("cab", 1.0f); setParameter("output", 0.0f); setParameter("mix", 1.0f);
            break;
        case 2:
            setParameter("drive", 0.38f); setParameter("bass", 0.8f); setParameter("mid", 0.35f); setParameter("treble", 0.4f); setParameter("presence", 0.3f); setParameter("cab", 3.0f); setParameter("output", -2.0f); setParameter("mix", 1.0f);
            break;
        case 3:
            setParameter("drive", 0.88f); setParameter("bass", 0.5f); setParameter("mid", 0.75f); setParameter("treble", 0.7f); setParameter("presence", 0.7f); setParameter("cab", 0.0f); setParameter("output", -5.0f); setParameter("mix", 1.0f);
            break;
        case 4:
            setParameter("drive", 0.5f); setParameter("bass", 0.1f); setParameter("mid", 0.9f); setParameter("treble", 0.2f); setParameter("presence", 0.1f); setParameter("cab", 4.0f); setParameter("output", -1.0f); setParameter("mix", 1.0f);
            break;
        case 5:
            setParameter("drive", 0.4f); setParameter("bass", 0.45f); setParameter("mid", 0.6f); setParameter("treble", 0.75f); setParameter("presence", 0.65f); setParameter("cab", 2.0f); setParameter("output", -2.5f); setParameter("mix", 1.0f);
            break;
        default: break;
    }
}

void RackAmpCabinet::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    float curMix = mix.load(std::memory_order_relaxed);
    float drv = 1.0f + drive.load(std::memory_order_relaxed) * 12.0f;
    float bGain = 0.5f + bass.load(std::memory_order_relaxed) * 1.0f;
    float mGain = 0.5f + mid.load(std::memory_order_relaxed) * 1.0f;
    float tGain = 0.5f + treble.load(std::memory_order_relaxed) * 1.0f;
    float pGain = 0.5f + presence.load(std::memory_order_relaxed) * 1.0f;
    int cab = static_cast<int>(cabinetType.load(std::memory_order_relaxed));
    float outVol = std::pow(10.0f, outputGainDb.load(std::memory_order_relaxed) / 20.0f);

    dryCopy.setSize(numChannels, numSamples, false, false, true);
    for (int ch = 0; ch < numChannels; ++ch)
        dryCopy.copyFrom(ch, 0, buffer, ch, 0, numSamples);

    float cabCutoff = 4800.0f;
    if (cab == 1) cabCutoff = 4200.0f;
    else if (cab == 2) cabCutoff = 5400.0f;
    else if (cab == 3) cabCutoff = 3500.0f;
    else if (cab == 4) cabCutoff = 2400.0f;
    float cabCoeff = static_cast<float>(std::exp(-2.0 * juce::MathConstants<double>::pi * cabCutoff / currentSampleRate));

    for (int i = 0; i < numSamples; ++i)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float in = dryCopy.getSample(ch, i);

            float x = in * drv;
            float sat = std::tanh(x + 0.15f * x * x);

            sBass[ch] += 0.05f * (sat - sBass[ch]);
            float bassComponent = sBass[ch] * bGain;

            sTreble[ch] += 0.25f * (sat - sTreble[ch]);
            float trebleComponent = (sat - sTreble[ch]) * tGain;

            float midComponent = (sat - bassComponent - trebleComponent) * mGain;
            float shaped = (bassComponent + midComponent + trebleComponent + sat * pGain * 0.3f);

            sCab[ch] = shaped + cabCoeff * (sCab[ch] - shaped);
            float wet = sCab[ch] * outVol;

            buffer.setSample(ch, i, in * (1.0f - curMix) + wet * curMix);
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  17. Global ADSR Gain Envelope Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackADSREnvelope::RackADSREnvelope()
{
    loadPreset(0);
}

void RackADSREnvelope::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    reset();
}

void RackADSREnvelope::reset()
{
    fastEnv[0] = fastEnv[1] = 0.0f;
    slowEnv[0] = slowEnv[1] = 0.0f;
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
}

std::vector<EffectParamInfo> RackADSREnvelope::getParameterInfos() const
{
    return {
        { "attack",  "Attack",  0.1f, 5000.0f,  5.0f,   "ms", false, {} },
        { "decay",   "Decay",   1.0f, 5000.0f,  200.0f, "ms", false, {} },
        { "sustain", "Sustain", 0.0f, 100.0f,   100.0f, "%",  false, {} },
        { "release", "Release", 1.0f, 10000.0f, 300.0f, "ms", false, {} },
        { "punch",   "Punch",   0.0f, 100.0f,   0.0f,   "%",  false, {} },
        { "gain",    "Gain",   -24.0f, 12.0f,   0.0f,   "dB", false, {} }
    };
}

void RackADSREnvelope::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "attack")       attackMs.store(juce::jlimit(0.1f, 5000.0f, value), std::memory_order_relaxed);
    else if (paramId == "decay")   decayMs.store(juce::jlimit(1.0f, 5000.0f, value), std::memory_order_relaxed);
    else if (paramId == "sustain") sustainPercent.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "release") releaseMs.store(juce::jlimit(1.0f, 10000.0f, value), std::memory_order_relaxed);
    else if (paramId == "punch")   punchPercent.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "gain")    gainDb.store(juce::jlimit(-24.0f, 12.0f, value), std::memory_order_relaxed);
}

float RackADSREnvelope::getParameter(const juce::String& paramId) const
{
    if (paramId == "attack")       return attackMs.load(std::memory_order_relaxed);
    if (paramId == "decay")        return decayMs.load(std::memory_order_relaxed);
    if (paramId == "sustain")      return sustainPercent.load(std::memory_order_relaxed);
    if (paramId == "release")      return releaseMs.load(std::memory_order_relaxed);
    if (paramId == "punch")        return punchPercent.load(std::memory_order_relaxed);
    if (paramId == "gain")         return gainDb.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackADSREnvelope::getPresetNames() const
{
    return {
        "Default Linear",
        "Fast Percussive / Staccato",
        "Pluck & Tight Key",
        "Smooth Pad & Swell",
        "Slow Ambient Drone",
        "Organ Gate (Zero Rel)",
        "Punchy Snare & Clap",
        "Long Lush Reverb Tail"
    };
}

void RackADSREnvelope::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: // Default Linear
            setParameter("attack", 5.0f); setParameter("decay", 200.0f); setParameter("sustain", 100.0f); setParameter("release", 300.0f); setParameter("punch", 0.0f); setParameter("gain", 0.0f);
            break;
        case 1: // Fast Percussive / Staccato
            setParameter("attack", 0.5f); setParameter("decay", 120.0f); setParameter("sustain", 0.0f); setParameter("release", 80.0f); setParameter("punch", 35.0f); setParameter("gain", 0.0f);
            break;
        case 2: // Pluck & Tight Key
            setParameter("attack", 1.0f); setParameter("decay", 350.0f); setParameter("sustain", 25.0f); setParameter("release", 180.0f); setParameter("punch", 20.0f); setParameter("gain", 0.0f);
            break;
        case 3: // Smooth Pad & Swell
            setParameter("attack", 650.0f); setParameter("decay", 800.0f); setParameter("sustain", 85.0f); setParameter("release", 1200.0f); setParameter("punch", 0.0f); setParameter("gain", 1.0f);
            break;
        case 4: // Slow Ambient Drone
            setParameter("attack", 1800.0f); setParameter("decay", 1500.0f); setParameter("sustain", 90.0f); setParameter("release", 3500.0f); setParameter("punch", 0.0f); setParameter("gain", 2.0f);
            break;
        case 5: // Organ Gate (Zero Rel)
            setParameter("attack", 2.0f); setParameter("decay", 50.0f); setParameter("sustain", 100.0f); setParameter("release", 10.0f); setParameter("punch", 0.0f); setParameter("gain", 0.0f);
            break;
        case 6: // Punchy Snare & Clap
            setParameter("attack", 0.1f); setParameter("decay", 240.0f); setParameter("sustain", 0.0f); setParameter("release", 150.0f); setParameter("punch", 60.0f); setParameter("gain", 1.5f);
            break;
        case 7: // Long Lush Reverb Tail
            setParameter("attack", 10.0f); setParameter("decay", 500.0f); setParameter("sustain", 70.0f); setParameter("release", 4500.0f); setParameter("punch", 10.0f); setParameter("gain", 0.0f);
            break;
        default: break;
    }
}

void RackADSREnvelope::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();

    float punch = punchPercent.load(std::memory_order_relaxed) * 0.01f;
    float gainLinear = std::pow(10.0f, gainDb.load(std::memory_order_relaxed) / 20.0f);

    float fastCoeff = std::exp(-1.0f / (0.005f * static_cast<float>(currentSampleRate)));
    float slowCoeff = std::exp(-1.0f / (0.040f * static_cast<float>(currentSampleRate)));

    float sumSq = 0.0f;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* channelData = buffer.getWritePointer(ch);
        int stateIdx = (ch == 0) ? 0 : 1;
        float fEnv = fastEnv[stateIdx];
        float sEnv = slowEnv[stateIdx];

        for (int i = 0; i < numSamples; ++i)
        {
            float s = channelData[i];
            float absS = std::abs(s);

            fEnv = absS + fastCoeff * (fEnv - absS);
            sEnv = absS + slowCoeff * (sEnv - absS);

            if (punch > 0.001f)
            {
                float diff = fEnv - sEnv;
                if (diff > 0.0f)
                {
                    s += s * (diff * punch * 2.5f);
                }
            }

            s *= gainLinear;
            channelData[i] = s;
            sumSq += s * s;
        }

        fastEnv[stateIdx] = fEnv;
        slowEnv[stateIdx] = sEnv;
    }

    float rms = std::sqrt(sumSq / static_cast<float>(std::max(1, numChannels * numSamples)));
    float curMeter = currentTelemetryMeter.load(std::memory_order_relaxed);
    currentTelemetryMeter.store(curMeter * 0.75f + rms * 0.25f, std::memory_order_relaxed);
}

// ─────────────────────────────────────────────────────────────────────────────
//  PerformanceRackDSP Implementation
// ─────────────────────────────────────────────────────────────────────────────
PerformanceRackDSP::PerformanceRackDSP()
{
}

void PerformanceRackDSP::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = sampleRate;
    currentBlockSize = maxBlockSize;

    const juce::SpinLock::ScopedLockType sl(chainLock);
    for (auto& fx : activeChain)
    {
        if (fx)
            fx->prepare(sampleRate, maxBlockSize);
    }
}

void PerformanceRackDSP::reset()
{
    const juce::SpinLock::ScopedLockType sl(chainLock);
    for (auto& fx : activeChain)
    {
        if (fx)
            fx->reset();
    }
}

void PerformanceRackDSP::process(juce::AudioBuffer<float>& buffer)
{
    if (masterBypassed.load(std::memory_order_relaxed) || buffer.getNumSamples() == 0)
        return;

    // Fast lock-free read of active chain
    if (chainLock.tryEnter())
    {
        for (auto& fx : activeChain)
        {
            if (fx && !fx->getBypassed())
                fx->process(buffer);
        }
        chainLock.exit();
    }

    // Apply master gain and soft ceiling limiter to avoid harsh digital clipping
    float mg = masterGain.load(std::memory_order_relaxed);
    if (std::abs(mg - 1.0f) > 0.001f)
    {
        buffer.applyGain(mg);
    }

    // Soft-knee safety ceiling at +/-0.99
    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* ptr = buffer.getWritePointer(ch);
        for (int i = 0; i < numSamples; ++i)
        {
            float val = ptr[i];
            if (val > 0.95f) ptr[i] = 0.95f + 0.04f * std::tanh((val - 0.95f) / 0.04f);
            else if (val < -0.95f) ptr[i] = -0.95f + 0.04f * std::tanh((val + 0.95f) / 0.04f);
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  18. Live Granulator Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackGranulator::RackGranulator() = default;

void RackGranulator::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSr = (sampleRate > 0.0) ? sampleRate : 44100.0;
    ringSize = std::max(4096, static_cast<int>(currentSr * 2.0));
    ringBuffer.setSize(2, ringSize);
    reset();
}

void RackGranulator::reset()
{
    ringBuffer.clear();
    writePos = 0;
    spawnCounter = 0.0;
    for (auto& g : grains)
        g.active = false;
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
}

void RackGranulator::process(juce::AudioBuffer<float>& buffer)
{
    if (getBypassed() || ringSize <= 0)
        return;

    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    const float gSizeMs = juce::jlimit(15.0f, 400.0f, sizeMs.load(std::memory_order_relaxed));
    const float dens = juce::jlimit(4.0f, 45.0f, densityHz.load(std::memory_order_relaxed));
    const float pSemi = juce::jlimit(-24.0f, 24.0f, pitchSemitones.load(std::memory_order_relaxed));
    const float spray = juce::jlimit(0.0f, 100.0f, sprayPercent.load(std::memory_order_relaxed)) * 0.01f;
    const float spread = juce::jlimit(0.0f, 100.0f, spreadPercent.load(std::memory_order_relaxed)) * 0.01f;
    const bool frozen = (freezeState.load(std::memory_order_relaxed) >= 0.5f);
    const float wetMix = juce::jlimit(0.0f, 100.0f, mixPercent.load(std::memory_order_relaxed)) * 0.01f;
    const float dryMix = 1.0f - wetMix;

    const int grainLenSamples = std::max(64, static_cast<int>((gSizeMs * 0.001) * currentSr));
    const double spawnInterval = std::max(32.0, currentSr / static_cast<double>(dens));
    const double pitchRatio = std::pow(2.0, static_cast<double>(pSemi) / 12.0);
    const double maxSprayOffset = static_cast<double>(ringSize) * 0.45 * static_cast<double>(spray);

    float* ch0 = buffer.getWritePointer(0);
    float* ch1 = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;
    const float* ringL = ringBuffer.getReadPointer(0);
    const float* ringR = ringBuffer.getReadPointer(1);
    float* ringWriteL = ringBuffer.getWritePointer(0);
    float* ringWriteR = ringBuffer.getWritePointer(1);

    float meterPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = ch0[i];
        const float inR = (ch1 != nullptr) ? ch1[i] : inL;

        if (!frozen)
        {
            ringWriteL[writePos] = inL;
            ringWriteR[writePos] = inR;
            writePos = (writePos + 1) % ringSize;
        }

        spawnCounter += 1.0;
        if (spawnCounter >= spawnInterval)
        {
            spawnCounter -= spawnInterval;
            for (auto& g : grains)
            {
                if (!g.active)
                {
                    g.active = true;
                    g.ageSamples = 0;
                    g.totalSamples = grainLenSamples;
                    g.pitchRatio = pitchRatio;

                    const double backOff = std::max(static_cast<double>(grainLenSamples) * std::max(1.0, pitchRatio) + 64.0,
                                                    rng.nextDouble() * maxSprayOffset + 64.0);
                    double startPos = static_cast<double>(writePos) - backOff;
                    while (startPos < 0.0) startPos += static_cast<double>(ringSize);
                    g.readPos = std::fmod(startPos, static_cast<double>(ringSize));

                    const float pan = 0.5f + (rng.nextFloat() - 0.5f) * spread;
                    g.panL = std::cos(pan * juce::MathConstants<float>::halfPi);
                    g.panR = std::sin(pan * juce::MathConstants<float>::halfPi);
                    break;
                }
            }
        }

        float wetL = 0.0f;
        float wetR = 0.0f;

        for (auto& g : grains)
        {
            if (!g.active)
                continue;

            const double phase = static_cast<double>(g.ageSamples) / static_cast<double>(g.totalSamples);
            const float win = 0.5f * (1.0f - std::cos(juce::MathConstants<float>::twoPi * static_cast<float>(phase)));

            const int idx0 = static_cast<int>(g.readPos) % ringSize;
            const int idx1 = (idx0 + 1) % ringSize;
            const float frac = static_cast<float>(g.readPos - std::floor(g.readPos));

            const float sL = ringL[idx0] + frac * (ringL[idx1] - ringL[idx0]);
            const float sR = ringR[idx0] + frac * (ringR[idx1] - ringR[idx0]);
            const float mono = 0.5f * (sL + sR);

            wetL += mono * win * g.panL * 0.55f;
            wetR += mono * win * g.panR * 0.55f;

            g.readPos += g.pitchRatio;
            if (g.readPos >= static_cast<double>(ringSize))
                g.readPos -= static_cast<double>(ringSize);

            if (++g.ageSamples >= g.totalSamples)
                g.active = false;
        }

        const float outL = inL * dryMix + wetL * wetMix;
        const float outR = inR * dryMix + wetR * wetMix;
        ch0[i] = outL;
        if (ch1 != nullptr) ch1[i] = outR;

        meterPeak = std::max(meterPeak, std::max(std::abs(wetL), std::abs(wetR)));
    }

    currentTelemetryMeter.store(juce::jlimit(0.0f, 1.0f, meterPeak), std::memory_order_relaxed);
}

std::vector<EffectParamInfo> RackGranulator::getParameterInfos() const
{
    return {
        { "size",    "Grain Size",   15.0f,  400.0f, 120.0f, " ms", false },
        { "density", "Density",      4.0f,   45.0f,  18.0f,  " Hz", false },
        { "pitch",   "Pitch",       -24.0f,  24.0f,  0.0f,   " st", false },
        { "spray",   "Spray",        0.0f,   100.0f, 25.0f,  "%",   false },
        { "spread",  "Stereo",       0.0f,   100.0f, 65.0f,  "%",   false },
        { "freeze",  "Freeze",       0.0f,   1.0f,   0.0f,   "",    true, { "Live", "Frozen" } },
        { "mix",     "Mix",          0.0f,   100.0f, 55.0f,  "%",   false }
    };
}

void RackGranulator::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "size") sizeMs.store(value, std::memory_order_relaxed);
    else if (paramId == "density") densityHz.store(value, std::memory_order_relaxed);
    else if (paramId == "pitch") pitchSemitones.store(value, std::memory_order_relaxed);
    else if (paramId == "spray") sprayPercent.store(value, std::memory_order_relaxed);
    else if (paramId == "spread") spreadPercent.store(value, std::memory_order_relaxed);
    else if (paramId == "freeze") freezeState.store(value, std::memory_order_relaxed);
    else if (paramId == "mix") mixPercent.store(value, std::memory_order_relaxed);
}

float RackGranulator::getParameter(const juce::String& paramId) const
{
    if (paramId == "size") return sizeMs.load(std::memory_order_relaxed);
    if (paramId == "density") return densityHz.load(std::memory_order_relaxed);
    if (paramId == "pitch") return pitchSemitones.load(std::memory_order_relaxed);
    if (paramId == "spray") return sprayPercent.load(std::memory_order_relaxed);
    if (paramId == "spread") return spreadPercent.load(std::memory_order_relaxed);
    if (paramId == "freeze") return freezeState.load(std::memory_order_relaxed);
    if (paramId == "mix") return mixPercent.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackGranulator::getPresetNames() const
{
    return {
        "Shimmer Cloud (+12st)",
        "Frozen Pad",
        "Glitch Scatter",
        "Subtle Texture",
        "Sub-Octave Fog (-12st)",
        "Fifths Crystal (+7st)",
        "Micro-Grain Stutter",
        "Frozen Choir Sustainer"
    };
}

void RackGranulator::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: sizeMs = 150.0f; densityHz = 22.0f; pitchSemitones = 12.0f;  sprayPercent = 30.0f; spreadPercent = 80.0f; freezeState = 0.0f; mixPercent = 50.0f; break;
        case 1: sizeMs = 260.0f; densityHz = 16.0f; pitchSemitones = 0.0f;   sprayPercent = 45.0f; spreadPercent = 75.0f; freezeState = 1.0f; mixPercent = 85.0f; break;
        case 2: sizeMs = 45.0f;  densityHz = 34.0f; pitchSemitones = 7.0f;   sprayPercent = 85.0f; spreadPercent = 95.0f; freezeState = 0.0f; mixPercent = 65.0f; break;
        case 3: sizeMs = 110.0f; densityHz = 14.0f; pitchSemitones = 0.0f;   sprayPercent = 18.0f; spreadPercent = 45.0f; freezeState = 0.0f; mixPercent = 35.0f; break;
        case 4: sizeMs = 220.0f; densityHz = 15.0f; pitchSemitones = -12.0f; sprayPercent = 40.0f; spreadPercent = 70.0f; freezeState = 0.0f; mixPercent = 55.0f; break;
        case 5: sizeMs = 135.0f; densityHz = 24.0f; pitchSemitones = 7.0f;   sprayPercent = 28.0f; spreadPercent = 88.0f; freezeState = 0.0f; mixPercent = 48.0f; break;
        case 6: sizeMs = 22.0f;  densityHz = 42.0f; pitchSemitones = 0.0f;   sprayPercent = 12.0f; spreadPercent = 60.0f; freezeState = 0.0f; mixPercent = 75.0f; break;
        case 7: sizeMs = 340.0f; densityHz = 20.0f; pitchSemitones = 12.0f;  sprayPercent = 55.0f; spreadPercent = 92.0f; freezeState = 1.0f; mixPercent = 90.0f; break;
        default: break;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  19. Shimmer Reverb Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackShimmerReverb::RackShimmerReverb() = default;

void RackShimmerReverb::prepare(double sampleRate, int maxBlockSize)
{
    currentSr = (sampleRate > 0.0) ? sampleRate : 44100.0;
    juce::dsp::ProcessSpec spec { currentSr, static_cast<juce::uint32>(std::max(1, maxBlockSize)), 2 };
    reverb.prepare(spec);
    pitchBufSize = std::max(4096, static_cast<int>(currentSr * 0.2));
    pitchDelayBuf.setSize(2, pitchBufSize);
    reset();
}

void RackShimmerReverb::reset()
{
    reverb.reset();
    pitchDelayBuf.clear();
    pitchWritePos = 0;
    phaseA = 0.0;
    phaseB = 0.5;
    fbStateL = fbStateR = 0.0f;
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
}

void RackShimmerReverb::process(juce::AudioBuffer<float>& buffer)
{
    if (getBypassed() || pitchBufSize <= 0)
        return;

    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    const float size = juce::jlimit(0.0f, 100.0f, roomSize.load(std::memory_order_relaxed)) * 0.01f;
    const float shim = juce::jlimit(0.0f, 100.0f, shimmerAmount.load(std::memory_order_relaxed)) * 0.01f;
    const float pSemi = juce::jlimit(-12.0f, 24.0f, pitchSemi.load(std::memory_order_relaxed));
    const float damp = juce::jlimit(0.0f, 100.0f, damping.load(std::memory_order_relaxed)) * 0.01f;
    const float mix = juce::jlimit(0.0f, 100.0f, mixPercent.load(std::memory_order_relaxed)) * 0.01f;

    juce::dsp::Reverb::Parameters rp;
    rp.roomSize = size;
    rp.damping = damp;
    rp.wetLevel = 1.0f;
    rp.dryLevel = 0.0f;
    rp.width = 1.0f;
    reverb.setParameters(rp);

    juce::AudioBuffer<float> wetBuf(2, numSamples);
    wetBuf.copyFrom(0, 0, buffer, 0, 0, numSamples);
    wetBuf.copyFrom(1, 0, buffer, numCh > 1 ? 1 : 0, 0, numSamples);

    const double pitchRatio = std::pow(2.0, static_cast<double>(pSemi) / 12.0);
    const double phInc = (1.0 - pitchRatio) * (currentSr > 0.0 ? 1.0 / static_cast<double>(pitchBufSize) : 0.0001);
    float* pWriteL = pitchDelayBuf.getWritePointer(0);
    float* pWriteR = pitchDelayBuf.getWritePointer(1);
    const float* pReadL = pitchDelayBuf.getReadPointer(0);
    const float* pReadR = pitchDelayBuf.getReadPointer(1);

    float* wL = wetBuf.getWritePointer(0);
    float* wR = wetBuf.getWritePointer(1);

    for (int i = 0; i < numSamples; ++i)
    {
        pWriteL[pitchWritePos] = wL[i] + fbStateL * shim * 0.45f;
        pWriteR[pitchWritePos] = wR[i] + fbStateR * shim * 0.45f;

        auto readDelay = [&](double ph, const float* buf) -> float {
            double d = ph * static_cast<double>(pitchBufSize);
            double rpPos = static_cast<double>(pitchWritePos) - d;
            while (rpPos < 0.0) rpPos += static_cast<double>(pitchBufSize);
            int i0 = static_cast<int>(rpPos) % pitchBufSize;
            int i1 = (i0 + 1) % pitchBufSize;
            float frac = static_cast<float>(rpPos - std::floor(rpPos));
            return buf[i0] + frac * (buf[i1] - buf[i0]);
        };

        const float wA = 0.5f * (1.0f - std::cos(juce::MathConstants<float>::twoPi * static_cast<float>(phaseA)));
        const float wB = 0.5f * (1.0f - std::cos(juce::MathConstants<float>::twoPi * static_cast<float>(phaseB)));

        const float shL = readDelay(phaseA, pReadL) * wA + readDelay(phaseB, pReadL) * wB;
        const float shR = readDelay(phaseA, pReadR) * wA + readDelay(phaseB, pReadR) * wB;

        fbStateL = shL;
        fbStateR = shR;

        wL[i] = wL[i] * (1.0f - shim * 0.4f) + shL * shim;
        wR[i] = wR[i] * (1.0f - shim * 0.4f) + shR * shim;

        pitchWritePos = (pitchWritePos + 1) % pitchBufSize;
        phaseA += phInc;
        phaseB += phInc;
        while (phaseA >= 1.0) phaseA -= 1.0;
        while (phaseA < 0.0) phaseA += 1.0;
        while (phaseB >= 1.0) phaseB -= 1.0;
        while (phaseB < 0.0) phaseB += 1.0;
    }

    juce::dsp::AudioBlock<float> block(wetBuf);
    juce::dsp::ProcessContextReplacing<float> ctx(block);
    reverb.process(ctx);

    float meterPeak = 0.0f;
    float* outL = buffer.getWritePointer(0);
    float* outR = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;
    for (int i = 0; i < numSamples; ++i)
    {
        outL[i] = outL[i] * (1.0f - mix) + wL[i] * mix;
        if (outR != nullptr)
            outR[i] = outR[i] * (1.0f - mix) + wR[i] * mix;
        meterPeak = std::max(meterPeak, std::max(std::abs(wL[i]), std::abs(wR[i])));
    }
    currentTelemetryMeter.store(juce::jlimit(0.0f, 1.0f, meterPeak), std::memory_order_relaxed);
}

std::vector<EffectParamInfo> RackShimmerReverb::getParameterInfos() const
{
    return {
        { "size",    "Room Size", 10.0f, 100.0f, 82.0f, "%",   false },
        { "shimmer", "Shimmer",   0.0f,  100.0f, 55.0f, "%",   false },
        { "pitch",   "Pitch",    -12.0f, 24.0f,  12.0f, " st", false },
        { "damping", "Damping",   0.0f,  100.0f, 35.0f, "%",   false },
        { "mix",     "Mix",       0.0f,  100.0f, 45.0f, "%",   false }
    };
}

void RackShimmerReverb::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "size") roomSize.store(value, std::memory_order_relaxed);
    else if (paramId == "shimmer") shimmerAmount.store(value, std::memory_order_relaxed);
    else if (paramId == "pitch") pitchSemi.store(value, std::memory_order_relaxed);
    else if (paramId == "damping") damping.store(value, std::memory_order_relaxed);
    else if (paramId == "mix") mixPercent.store(value, std::memory_order_relaxed);
}

float RackShimmerReverb::getParameter(const juce::String& paramId) const
{
    if (paramId == "size") return roomSize.load(std::memory_order_relaxed);
    if (paramId == "shimmer") return shimmerAmount.load(std::memory_order_relaxed);
    if (paramId == "pitch") return pitchSemi.load(std::memory_order_relaxed);
    if (paramId == "damping") return damping.load(std::memory_order_relaxed);
    if (paramId == "mix") return mixPercent.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackShimmerReverb::getPresetNames() const
{
    return {
        "Cathedral Shimmer (+12st)",
        "Fifths Halo (+7st)",
        "Dark Sub Ambient (-12st)",
        "Double Octave Spire (+24st)",
        "Warm Unison Bloom (0st)",
        "quartal Nebula (+5st)",
        "Velvet Choir Cloud",
        "Infinite Starlight"
    };
}

void RackShimmerReverb::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: roomSize = 88.0f; shimmerAmount = 65.0f; pitchSemi = 12.0f;  damping = 28.0f; mixPercent = 50.0f; break;
        case 1: roomSize = 78.0f; shimmerAmount = 50.0f; pitchSemi = 7.0f;   damping = 40.0f; mixPercent = 45.0f; break;
        case 2: roomSize = 92.0f; shimmerAmount = 35.0f; pitchSemi = -12.0f; damping = 72.0f; mixPercent = 55.0f; break;
        case 3: roomSize = 85.0f; shimmerAmount = 58.0f; pitchSemi = 24.0f;  damping = 38.0f; mixPercent = 40.0f; break;
        case 4: roomSize = 80.0f; shimmerAmount = 42.0f; pitchSemi = 0.0f;   damping = 45.0f; mixPercent = 42.0f; break;
        case 5: roomSize = 84.0f; shimmerAmount = 52.0f; pitchSemi = 5.0f;   damping = 34.0f; mixPercent = 48.0f; break;
        case 6: roomSize = 90.0f; shimmerAmount = 45.0f; pitchSemi = 12.0f;  damping = 62.0f; mixPercent = 52.0f; break;
        case 7: roomSize = 98.0f; shimmerAmount = 82.0f; pitchSemi = 12.0f;  damping = 20.0f; mixPercent = 68.0f; break;
        default: break;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  20. Tape Wow & Flutter Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackTapeFlutter::RackTapeFlutter() = default;

void RackTapeFlutter::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSr = (sampleRate > 0.0) ? sampleRate : 44100.0;
    delayBufSize = std::max(4096, static_cast<int>(currentSr * 0.15));
    delayBuf.setSize(2, delayBufSize);
    reset();
}

void RackTapeFlutter::reset()
{
    delayBuf.clear();
    writePos = 0;
    wowPhase = flutterPhase = 0.0;
    lpStateL = lpStateR = 0.0f;
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
}

void RackTapeFlutter::process(juce::AudioBuffer<float>& buffer)
{
    if (getBypassed() || delayBufSize <= 0)
        return;

    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    const float wow = juce::jlimit(0.0f, 100.0f, wowAmount.load(std::memory_order_relaxed)) * 0.01f;
    const float flutter = juce::jlimit(0.0f, 100.0f, flutterAmount.load(std::memory_order_relaxed)) * 0.01f;
    const float warmth = juce::jlimit(0.0f, 100.0f, warmthAmount.load(std::memory_order_relaxed)) * 0.01f;
    const float cutoff = juce::jlimit(2000.0f, 18000.0f, toneHz.load(std::memory_order_relaxed));
    const float mix = juce::jlimit(0.0f, 100.0f, mixPercent.load(std::memory_order_relaxed)) * 0.01f;

    const float lpAlpha = juce::jlimit(0.01f, 0.99f, 1.0f - std::exp(-juce::MathConstants<float>::twoPi * cutoff / static_cast<float>(currentSr)));
    const double wowInc = juce::MathConstants<double>::twoPi * 0.85 / currentSr;
    const double flutterInc = juce::MathConstants<double>::twoPi * 6.4 / currentSr;
    const float drive = 1.0f + warmth * 2.5f;

    float* ch0 = buffer.getWritePointer(0);
    float* ch1 = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;
    float* dWriteL = delayBuf.getWritePointer(0);
    float* dWriteR = delayBuf.getWritePointer(1);
    const float* dReadL = delayBuf.getReadPointer(0);
    const float* dReadR = delayBuf.getReadPointer(1);

    float meterPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = ch0[i];
        const float inR = (ch1 != nullptr) ? ch1[i] : inL;

        dWriteL[writePos] = inL;
        dWriteR[writePos] = inR;

        const double modMs = 6.0 + wow * 5.5 * std::sin(wowPhase) + flutter * 1.3 * std::sin(flutterPhase);
        const double delaySamples = juce::jlimit(1.0, static_cast<double>(delayBufSize - 2), modMs * 0.001 * currentSr);

        double rp = static_cast<double>(writePos) - delaySamples;
        while (rp < 0.0) rp += static_cast<double>(delayBufSize);
        const int i0 = static_cast<int>(rp) % delayBufSize;
        const int i1 = (i0 + 1) % delayBufSize;
        const float frac = static_cast<float>(rp - std::floor(rp));

        float wL = dReadL[i0] + frac * (dReadL[i1] - dReadL[i0]);
        float wR = dReadR[i0] + frac * (dReadR[i1] - dReadR[i0]);

        if (warmth > 0.001f)
        {
            wL = std::tanh(wL * drive) / std::tanh(drive);
            wR = std::tanh(wR * drive) / std::tanh(drive);
        }

        lpStateL += lpAlpha * (wL - lpStateL);
        lpStateR += lpAlpha * (wR - lpStateR);
        wL = lpStateL;
        wR = lpStateR;

        ch0[i] = inL * (1.0f - mix) + wL * mix;
        if (ch1 != nullptr) ch1[i] = inR * (1.0f - mix) + wR * mix;

        writePos = (writePos + 1) % delayBufSize;
        wowPhase += wowInc;
        flutterPhase += flutterInc;
        if (wowPhase >= juce::MathConstants<double>::twoPi) wowPhase -= juce::MathConstants<double>::twoPi;
        if (flutterPhase >= juce::MathConstants<double>::twoPi) flutterPhase -= juce::MathConstants<double>::twoPi;

        meterPeak = std::max(meterPeak, std::max(std::abs(wL), std::abs(wR)));
    }
    currentTelemetryMeter.store(juce::jlimit(0.0f, 1.0f, meterPeak), std::memory_order_relaxed);
}

std::vector<EffectParamInfo> RackTapeFlutter::getParameterInfos() const
{
    return {
        { "wow",     "Wow",     0.0f,    100.0f,   35.0f,   "%",  false },
        { "flutter", "Flutter", 0.0f,    100.0f,   25.0f,   "%",  false },
        { "warmth",  "Warmth",  0.0f,    100.0f,   40.0f,   "%",  false },
        { "tone",    "Tone",    2000.0f, 18000.0f, 9500.0f, " Hz", false },
        { "mix",     "Mix",     0.0f,    100.0f,   80.0f,   "%",  false }
    };
}

void RackTapeFlutter::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "wow") wowAmount.store(value, std::memory_order_relaxed);
    else if (paramId == "flutter") flutterAmount.store(value, std::memory_order_relaxed);
    else if (paramId == "warmth") warmthAmount.store(value, std::memory_order_relaxed);
    else if (paramId == "tone") toneHz.store(value, std::memory_order_relaxed);
    else if (paramId == "mix") mixPercent.store(value, std::memory_order_relaxed);
}

float RackTapeFlutter::getParameter(const juce::String& paramId) const
{
    if (paramId == "wow") return wowAmount.load(std::memory_order_relaxed);
    if (paramId == "flutter") return flutterAmount.load(std::memory_order_relaxed);
    if (paramId == "warmth") return warmthAmount.load(std::memory_order_relaxed);
    if (paramId == "tone") return toneHz.load(std::memory_order_relaxed);
    if (paramId == "mix") return mixPercent.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackTapeFlutter::getPresetNames() const
{
    return {
        "VHS Lo-Fi",
        "Warm Mastering Tape",
        "Broken Cassette",
        "Mellotron Tape Frame",
        "Boards of Nostalgia",
        "Reel-to-Reel 15 IPS",
        "Sun-Warped Vinyl",
        "Subtle Analog Drift"
    };
}

void RackTapeFlutter::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: wowAmount = 48.0f; flutterAmount = 35.0f; warmthAmount = 55.0f; toneHz = 6200.0f;  mixPercent = 90.0f;  break;
        case 1: wowAmount = 12.0f; flutterAmount = 8.0f;  warmthAmount = 35.0f; toneHz = 14500.0f; mixPercent = 70.0f;  break;
        case 2: wowAmount = 80.0f; flutterAmount = 70.0f; warmthAmount = 75.0f; toneHz = 3800.0f;  mixPercent = 100.0f; break;
        case 3: wowAmount = 32.0f; flutterAmount = 42.0f; warmthAmount = 48.0f; toneHz = 5400.0f;  mixPercent = 100.0f; break;
        case 4: wowAmount = 62.0f; flutterAmount = 28.0f; warmthAmount = 60.0f; toneHz = 4900.0f;  mixPercent = 95.0f;  break;
        case 5: wowAmount = 18.0f; flutterAmount = 14.0f; warmthAmount = 50.0f; toneHz = 12800.0f; mixPercent = 85.0f;  break;
        case 6: wowAmount = 72.0f; flutterAmount = 10.0f; warmthAmount = 42.0f; toneHz = 7200.0f;  mixPercent = 100.0f; break;
        case 7: wowAmount = 15.0f; flutterAmount = 12.0f; warmthAmount = 22.0f; toneHz = 16000.0f; mixPercent = 55.0f;  break;
        default: break;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  21. Transient Shaper Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackTransientShaper::RackTransientShaper() = default;

void RackTransientShaper::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSr = (sampleRate > 0.0) ? sampleRate : 44100.0;
    reset();
}

void RackTransientShaper::reset()
{
    fastEnvL = fastEnvR = 0.0f;
    slowEnvL = slowEnvR = 0.0f;
    sustainEnvL = sustainEnvR = 0.0f;
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
}

void RackTransientShaper::process(juce::AudioBuffer<float>& buffer)
{
    if (getBypassed())
        return;

    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    const float atkAmt = juce::jlimit(-100.0f, 100.0f, attackAmt.load(std::memory_order_relaxed)) * 0.01f;
    const float susAmt = juce::jlimit(-100.0f, 100.0f, sustainAmt.load(std::memory_order_relaxed)) * 0.01f;
    const float outGain = std::pow(10.0f, juce::jlimit(-12.0f, 12.0f, outputDb.load(std::memory_order_relaxed)) / 20.0f);
    const float mix = juce::jlimit(0.0f, 100.0f, mixPercent.load(std::memory_order_relaxed)) * 0.01f;

    const float fastAtk = 1.0f - std::exp(-1.0f / (0.002f * static_cast<float>(currentSr)));
    const float fastRel = 1.0f - std::exp(-1.0f / (0.025f * static_cast<float>(currentSr)));
    const float slowAtk = 1.0f - std::exp(-1.0f / (0.020f * static_cast<float>(currentSr)));
    const float slowRel = 1.0f - std::exp(-1.0f / (0.180f * static_cast<float>(currentSr)));
    const float susRel  = 1.0f - std::exp(-1.0f / (0.350f * static_cast<float>(currentSr)));

    float* ch0 = buffer.getWritePointer(0);
    float* ch1 = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;
    float meterMax = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = ch0[i];
        const float inR = (ch1 != nullptr) ? ch1[i] : inL;

        auto shapeChannel = [&](float sample, float& fEnv, float& sEnv, float& susEnv) -> float {
            const float absS = std::abs(sample);
            fEnv += (absS > fEnv ? fastAtk : fastRel) * (absS - fEnv);
            sEnv += (absS > sEnv ? slowAtk : slowRel) * (absS - sEnv);
            susEnv += (absS > susEnv ? slowAtk : susRel) * (absS - susEnv);

            const float diff = std::max(0.0f, fEnv - sEnv);
            const float normDiff = juce::jlimit(0.0f, 1.0f, diff / (sEnv + 0.01f));
            const float tailFactor = juce::jlimit(0.0f, 1.0f, (susEnv - diff) / (susEnv + 0.01f));

            const float gain = juce::jlimit(0.15f, 4.0f, 1.0f + atkAmt * normDiff * 2.2f + susAmt * tailFactor * 1.4f);
            return sample * gain * outGain;
        };

        const float wetL = shapeChannel(inL, fastEnvL, slowEnvL, sustainEnvL);
        const float wetR = shapeChannel(inR, fastEnvR, slowEnvR, sustainEnvR);

        ch0[i] = inL * (1.0f - mix) + wetL * mix;
        if (ch1 != nullptr) ch1[i] = inR * (1.0f - mix) + wetR * mix;

        meterMax = std::max(meterMax, std::abs(fastEnvL - slowEnvL) * 4.0f);
    }

    currentTelemetryMeter.store(juce::jlimit(0.0f, 1.0f, meterMax), std::memory_order_relaxed);
}

std::vector<EffectParamInfo> RackTransientShaper::getParameterInfos() const
{
    return {
        { "attack",  "Attack",  -100.0f, 100.0f, 35.0f,  "%",   false },
        { "sustain", "Sustain", -100.0f, 100.0f, 0.0f,   "%",   false },
        { "output",  "Output",  -12.0f,  12.0f,  0.0f,   " dB", false },
        { "mix",     "Mix",      0.0f,   100.0f, 100.0f, "%",   false }
    };
}

void RackTransientShaper::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "attack") attackAmt.store(value, std::memory_order_relaxed);
    else if (paramId == "sustain") sustainAmt.store(value, std::memory_order_relaxed);
    else if (paramId == "output") outputDb.store(value, std::memory_order_relaxed);
    else if (paramId == "mix") mixPercent.store(value, std::memory_order_relaxed);
}

float RackTransientShaper::getParameter(const juce::String& paramId) const
{
    if (paramId == "attack") return attackAmt.load(std::memory_order_relaxed);
    if (paramId == "sustain") return sustainAmt.load(std::memory_order_relaxed);
    if (paramId == "output") return outputDb.load(std::memory_order_relaxed);
    if (paramId == "mix") return mixPercent.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackTransientShaper::getPresetNames() const
{
    return {
        "Punchy Drums",
        "Tight & Dry Gate-Feel",
        "Roomy Sustain Bloom",
        "Snappy Snare Crack",
        "Soft Bowed Pad (No Attack)",
        "Plucked Acoustic Bite",
        "Slammed Smash Sustain",
        "Subtle Mix Definition"
    };
}

void RackTransientShaper::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: attackAmt = 65.0f;  sustainAmt = -15.0f; outputDb = 0.0f;  mixPercent = 100.0f; break;
        case 1: attackAmt = 30.0f;  sustainAmt = -70.0f; outputDb = 1.0f;  mixPercent = 100.0f; break;
        case 2: attackAmt = -10.0f; sustainAmt = 70.0f;  outputDb = -1.5f; mixPercent = 100.0f; break;
        case 3: attackAmt = 88.0f;  sustainAmt = -25.0f; outputDb = -1.0f; mixPercent = 100.0f; break;
        case 4: attackAmt = -90.0f; sustainAmt = 45.0f;  outputDb = 1.5f;  mixPercent = 100.0f; break;
        case 5: attackAmt = 52.0f;  sustainAmt = -35.0f; outputDb = 0.5f;  mixPercent = 100.0f; break;
        case 6: attackAmt = 40.0f;  sustainAmt = 80.0f;  outputDb = -2.5f; mixPercent = 85.0f;  break;
        case 7: attackAmt = 24.0f;  sustainAmt = 10.0f;  outputDb = 0.0f;  mixPercent = 65.0f;  break;
        default: break;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  22. WaveScript User DSP Module Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackScriptDSP::RackScriptDSP()
{
    const auto& presets = WaveScriptCompiler::getFactoryPresets();
    if (!presets.empty())
        compileAndSetScript(presets[0].code, true);
}

void RackScriptDSP::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = (sampleRate > 1000.0) ? sampleRate : 44100.0;
    runtime.prepare(currentSampleRate, 2);
    pendingInitFlag.store(true, std::memory_order_release);
}

void RackScriptDSP::reset()
{
    runtime.reset();
    pendingInitFlag.store(true, std::memory_order_release);
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
}

WaveScriptCompileResult RackScriptDSP::compileAndSetScript(const juce::String& newSourceCode, bool applyParamDefaults)
{
    WaveScriptCompileResult res;
    auto compiled = WaveScriptCompiler::compile(newSourceCode, res);

    {
        const juce::ScopedLock sl(uiMetaLock);
        currentSourceCode = newSourceCode;
        lastCompileResult = res;
        if (compiled != nullptr && res.ok)
        {
            cachedScriptTitle = compiled->scriptName.isNotEmpty() ? compiled->scriptName : "WaveScript DSP";
            cachedParamSpecs = compiled->paramSpecs;
        }
    }

    if (compiled != nullptr && res.ok)
    {
        if (applyParamDefaults)
        {
            for (size_t i = 0; i < 4; ++i)
                paramValues[i].store(compiled->paramSpecs[i].defaultValue, std::memory_order_relaxed);
        }
        else
        {
            for (size_t i = 0; i < 4; ++i)
            {
                const float cur = paramValues[i].load(std::memory_order_relaxed);
                paramValues[i].store(juce::jlimit(compiled->paramSpecs[i].minValue,
                                                  compiled->paramSpecs[i].maxValue, cur),
                                     std::memory_order_relaxed);
            }
        }

        {
            const juce::SpinLock::ScopedLockType lock(programLock);
            activeProgram = std::move(compiled);
        }
        pendingInitFlag.store(true, std::memory_order_release);
    }

    return res;
}

juce::String RackScriptDSP::getScriptSourceCode() const
{
    const juce::ScopedLock sl(uiMetaLock);
    return currentSourceCode;
}

juce::String RackScriptDSP::getScriptTitle() const
{
    const juce::ScopedLock sl(uiMetaLock);
    return cachedScriptTitle.isNotEmpty() ? cachedScriptTitle : "WaveScript DSP";
}

int RackScriptDSP::getActivePresetIndex() const
{
    juce::String src;
    juce::String title;
    {
        const juce::ScopedLock sl(uiMetaLock);
        src = currentSourceCode.trim();
        title = cachedScriptTitle;
    }

    const auto& presets = WaveScriptCompiler::getFactoryPresets();
    for (size_t i = 0; i < presets.size(); ++i)
    {
        if (presets[i].code.trim() == src)
            return static_cast<int>(i);
    }
    for (size_t i = 0; i < presets.size(); ++i)
    {
        if (presets[i].name.equalsIgnoreCase(title))
            return static_cast<int>(i);
    }
    return -1;
}

WaveScriptCompileResult RackScriptDSP::getLastCompileResult() const
{
    const juce::ScopedLock sl(uiMetaLock);
    return lastCompileResult;
}

juce::String RackScriptDSP::getName() const
{
    const juce::String title = getScriptTitle();
    if (title.isEmpty() || title.equalsIgnoreCase("WaveScript DSP"))
        return "WaveScript DSP";
    return "WS: " + title;
}

void RackScriptDSP::process(juce::AudioBuffer<float>& buffer)
{
    if (getBypassed())
        return;

    const int numSamples = buffer.getNumSamples();
    const int numCh = buffer.getNumChannels();
    if (numSamples <= 0 || numCh <= 0)
        return;

    std::shared_ptr<const WaveScriptProgram> prog;
    {
        const juce::SpinLock::ScopedTryLockType tryLock(programLock);
        if (!tryLock.isLocked() || !activeProgram)
            return;
        prog = activeProgram;
    }

    if (runtime.currentSr <= 0.0)
        runtime.prepare(currentSampleRate, 2);

    const float wetMix = juce::jlimit(0.0f, 100.0f, mixPercent.load(std::memory_order_relaxed)) * 0.01f;
    const float dryMix = 1.0f - wetMix;

    runtime.regs[WaveScriptProgram::RegSampleRate] = runtime.currentSr;
    runtime.regs[WaveScriptProgram::RegBlockSize]  = static_cast<double>(numSamples);
    runtime.regs[WaveScriptProgram::RegPi]         = juce::MathConstants<double>::pi;
    runtime.regs[WaveScriptProgram::RegTwoPi]      = juce::MathConstants<double>::twoPi;
    runtime.regs[WaveScriptProgram::RegP1]         = paramValues[0].load(std::memory_order_relaxed);
    runtime.regs[WaveScriptProgram::RegP2]         = paramValues[1].load(std::memory_order_relaxed);
    runtime.regs[WaveScriptProgram::RegP3]         = paramValues[2].load(std::memory_order_relaxed);
    runtime.regs[WaveScriptProgram::RegP4]         = paramValues[3].load(std::memory_order_relaxed);
    runtime.regs[WaveScriptProgram::RegMix]        = wetMix;

    if (pendingInitFlag.exchange(false, std::memory_order_acq_rel))
    {
        const size_t limit = std::min(runtime.regs.size(), static_cast<size_t>(prog->totalRegistersUsed + 4));
        for (size_t r = WaveScriptProgram::FirstUserReg; r < limit; ++r)
            runtime.regs[r] = 0.0;
        if (!prog->initCode.empty())
            runtime.executeSection(prog->initCode);
    }

    if (!prog->blockCode.empty())
        runtime.executeSection(prog->blockCode);

    float* ch0 = buffer.getWritePointer(0);
    float* ch1 = (numCh > 1) ? buffer.getWritePointer(1) : nullptr;
    float meterPeak = 0.0f;
    const double invSr = 1.0 / runtime.currentSr;

    for (int i = 0; i < numSamples; ++i)
    {
        const double dryL = ch0[i];
        const double dryR = (ch1 != nullptr) ? ch1[i] : dryL;

        runtime.regs[WaveScriptProgram::RegInL]         = dryL;
        runtime.regs[WaveScriptProgram::RegInR]         = dryR;
        runtime.regs[WaveScriptProgram::RegOutL]        = dryL;
        runtime.regs[WaveScriptProgram::RegOutR]        = dryR;
        runtime.regs[WaveScriptProgram::RegSampleIndex] = static_cast<double>(runtime.sampleCounter);
        runtime.regs[WaveScriptProgram::RegTime]        = static_cast<double>(runtime.sampleCounter) * invSr;

        runtime.executeSection(prog->sampleCode);
        runtime.advanceDelayWriteHeads();
        ++runtime.sampleCounter;

        double wetL = runtime.regs[WaveScriptProgram::RegOutL];
        double wetR = runtime.regs[WaveScriptProgram::RegOutR];
        if (!std::isfinite(wetL)) wetL = 0.0;
        if (!std::isfinite(wetR)) wetR = 0.0;
        wetL = std::clamp(wetL, -4.0, 4.0);
        wetR = std::clamp(wetR, -4.0, 4.0);

        const float finalL = static_cast<float>(dryL * dryMix + wetL * wetMix);
        const float finalR = static_cast<float>(dryR * dryMix + wetR * wetMix);
        ch0[i] = finalL;
        if (ch1 != nullptr)
            ch1[i] = finalR;

        meterPeak = std::max(meterPeak, std::max(std::abs(finalL), std::abs(finalR)));
    }

    currentTelemetryMeter.store(juce::jlimit(0.0f, 1.0f, meterPeak), std::memory_order_relaxed);
}

std::vector<EffectParamInfo> RackScriptDSP::getParameterInfos() const
{
    std::array<WaveScriptParamSpec, 4> specs;
    {
        const juce::ScopedLock sl(uiMetaLock);
        specs = cachedParamSpecs;
    }

    std::vector<EffectParamInfo> infos;
    infos.reserve(5);
    for (size_t i = 0; i < 4; ++i)
    {
        EffectParamInfo p;
        p.id = "p" + juce::String(i + 1);
        p.name = specs[i].name.isNotEmpty() ? specs[i].name : ("Param " + juce::String(i + 1));
        p.minValue = specs[i].minValue;
        p.maxValue = specs[i].maxValue;
        p.defaultValue = specs[i].defaultValue;
        p.suffix = specs[i].suffix;
        p.isInt = false;
        infos.push_back(std::move(p));
    }
    infos.push_back({ "mix", "Mix", 0.0f, 100.0f, 100.0f, "%", false });
    return infos;
}

void RackScriptDSP::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "p1") paramValues[0].store(value, std::memory_order_relaxed);
    else if (paramId == "p2") paramValues[1].store(value, std::memory_order_relaxed);
    else if (paramId == "p3") paramValues[2].store(value, std::memory_order_relaxed);
    else if (paramId == "p4") paramValues[3].store(value, std::memory_order_relaxed);
    else if (paramId == "mix") mixPercent.store(value, std::memory_order_relaxed);
}

float RackScriptDSP::getParameter(const juce::String& paramId) const
{
    if (paramId == "p1") return paramValues[0].load(std::memory_order_relaxed);
    if (paramId == "p2") return paramValues[1].load(std::memory_order_relaxed);
    if (paramId == "p3") return paramValues[2].load(std::memory_order_relaxed);
    if (paramId == "p4") return paramValues[3].load(std::memory_order_relaxed);
    if (paramId == "mix") return mixPercent.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackScriptDSP::getPresetNames() const
{
    juce::StringArray arr;
    for (const auto& fp : WaveScriptCompiler::getFactoryPresets())
        arr.add(fp.name);
    return arr;
}

void RackScriptDSP::loadPreset(int presetIndex)
{
    const auto& presets = WaveScriptCompiler::getFactoryPresets();
    if (presetIndex >= 0 && presetIndex < static_cast<int>(presets.size()))
    {
        compileAndSetScript(presets[static_cast<size_t>(presetIndex)].code, true);
        mixPercent.store(100.0f, std::memory_order_relaxed);
    }
}

std::shared_ptr<RackEffectBase> PerformanceRackDSP::createEffect(PerformanceEffectType type)
{
    switch (type)
    {
        case PerformanceEffectType::Reverb:          return std::make_shared<RackReverb>();
        case PerformanceEffectType::Delay:           return std::make_shared<RackDelay>();
        case PerformanceEffectType::Filter:          return std::make_shared<RackFilter>();
        case PerformanceEffectType::Distortion:      return std::make_shared<RackDistortion>();
        case PerformanceEffectType::Chorus:          return std::make_shared<RackChorus>();
        case PerformanceEffectType::Compressor:      return std::make_shared<RackCompressor>();
        case PerformanceEffectType::Bitcrusher:      return std::make_shared<RackBitcrusher>();
        case PerformanceEffectType::ParametricEQ:    return std::make_shared<RackParametricEQ>();
        case PerformanceEffectType::PitchShifter:    return std::make_shared<RackPitchShifter>();
        case PerformanceEffectType::Tremolo:         return std::make_shared<RackTremolo>();
        case PerformanceEffectType::Phaser:          return std::make_shared<RackPhaser>();
        case PerformanceEffectType::Flanger:         return std::make_shared<RackFlanger>();
        case PerformanceEffectType::StereoImager:    return std::make_shared<RackStereoImager>();
        case PerformanceEffectType::AutoWah:         return std::make_shared<RackAutoWah>();
        case PerformanceEffectType::RingModulator:   return std::make_shared<RackRingModulator>();
        case PerformanceEffectType::AmpCabinet:      return std::make_shared<RackAmpCabinet>();
        case PerformanceEffectType::ADSREnvelope:    return std::make_shared<RackADSREnvelope>();
        case PerformanceEffectType::Granulator:      return std::make_shared<RackGranulator>();
        case PerformanceEffectType::ShimmerReverb:   return std::make_shared<RackShimmerReverb>();
        case PerformanceEffectType::TapeFlutter:     return std::make_shared<RackTapeFlutter>();
        case PerformanceEffectType::TransientShaper:      return std::make_shared<RackTransientShaper>();
        case PerformanceEffectType::ScriptDSP:            return std::make_shared<RackScriptDSP>();
        case PerformanceEffectType::MidiChordProgression: return std::make_shared<RackMidiChordProgression>();
        case PerformanceEffectType::MidiLFO:              return std::make_shared<RackMidiLFO>();
        case PerformanceEffectType::ConvolutionReverb:    return std::make_shared<RackConvolutionReverb>();
        case PerformanceEffectType::MidiArpeggiator:      return std::make_shared<RackMidiArpeggiator>();
        case PerformanceEffectType::SfxGenerator:         return std::make_shared<RackSfxGenerator>();
        case PerformanceEffectType::WavetableSynth:       return std::make_shared<RackWavetableSynth>();
        case PerformanceEffectType::DaisySynth:           return std::make_shared<RackDaisySynth>();
        case PerformanceEffectType::TinySoundFont:        return std::make_shared<RackTinySoundFont>();
        default: break;
    }
    return nullptr;
}

std::shared_ptr<RackEffectBase> PerformanceRackDSP::addEffect(PerformanceEffectType type)
{
    auto newFx = createEffect(type);
    if (!newFx) return nullptr;

    if (newFx->getId().isEmpty())
        newFx->setId(juce::Uuid().toString());

    newFx->prepare(currentSampleRate, currentBlockSize);

    const juce::SpinLock::ScopedLockType sl(chainLock);
    activeChain.push_back(newFx);
    return newFx;
}

void PerformanceRackDSP::removeEffect(int index)
{
    const juce::SpinLock::ScopedLockType sl(chainLock);
    if (index >= 0 && index < static_cast<int>(activeChain.size()))
    {
        activeChain.erase(activeChain.begin() + index);
    }
}

void PerformanceRackDSP::moveEffect(int fromIndex, int toIndex)
{
    const juce::SpinLock::ScopedLockType sl(chainLock);
    int count = static_cast<int>(activeChain.size());
    if (fromIndex >= 0 && fromIndex < count && toIndex >= 0 && toIndex < count && fromIndex != toIndex)
    {
        auto item = activeChain[fromIndex];
        activeChain.erase(activeChain.begin() + fromIndex);
        activeChain.insert(activeChain.begin() + toIndex, item);
    }
}

void PerformanceRackDSP::clearEffects()
{
    const juce::SpinLock::ScopedLockType sl(chainLock);
    activeChain.clear();
}

int PerformanceRackDSP::getNumEffects() const
{
    const juce::SpinLock::ScopedLockType sl(chainLock);
    return static_cast<int>(activeChain.size());
}

std::shared_ptr<RackEffectBase> PerformanceRackDSP::getEffect(int index) const
{
    const juce::SpinLock::ScopedLockType sl(chainLock);
    if (index >= 0 && index < static_cast<int>(activeChain.size()))
        return activeChain[index];
    return nullptr;
}

std::vector<std::shared_ptr<RackEffectBase>> PerformanceRackDSP::getEffectsSnapshot() const
{
    const juce::SpinLock::ScopedLockType sl(chainLock);
    return activeChain;
}

bool PerformanceRackDSP::hasActiveMidiArpeggiator() const
{
    if (masterBypassed.load(std::memory_order_relaxed))
        return false;

    if (chainLock.tryEnter())
    {
        bool found = false;
        for (const auto& fx : activeChain)
        {
            if (fx && fx->getType() == PerformanceEffectType::MidiArpeggiator && !fx->getBypassed())
            {
                found = true;
                break;
            }
        }
        chainLock.exit();
        return found;
    }
    return false;
}

bool PerformanceRackDSP::getActiveADSREnvelope(float& attackSec, float& decaySec, float& sustainLevel, float& releaseSec) const
{
    if (masterBypassed.load(std::memory_order_relaxed))
        return false;

    const juce::SpinLock::ScopedLockType sl(chainLock);
    for (const auto& fx : activeChain)
    {
        if (fx && fx->getType() == PerformanceEffectType::ADSREnvelope && !fx->getBypassed())
        {
            attackSec = fx->getParameter("attack") / 1000.0f;
            decaySec = fx->getParameter("decay") / 1000.0f;
            sustainLevel = fx->getParameter("sustain") / 100.0f;
            releaseSec = fx->getParameter("release") / 1000.0f;
            return true;
        }
    }
    return false;
}

juce::StringArray PerformanceRackDSP::getRackTemplateNames() const
{
    return {
        "Empty Rack",
        // Keys, Pads & Synths (1..8)
        "Keys & Synths: Neo-Soul & Rhodes Keys",
        "Keys & Synths: 80s Dream Pop Chorus",
        "Keys & Synths: Funkadelic Synth Bass",
        "Keys & Synths: Blade Runner CS-80 Brass",
        "Keys & Synths: Solina Vintage String Machine",
        "Keys & Synths: Acid 303 Squelch Line",
        "Keys & Synths: Crystalline Shimmer Pad",
        "Keys & Synths: Warm Prophet Poly Synth",
        // Lo-Fi, Tape & Nostalgia (9..14)
        "Lo-Fi & Tape: Lo-Fi Vintage Vinyl",
        "Lo-Fi & Tape: Boards of Nostalgia Warble",
        "Lo-Fi & Tape: 1987 SP-1200 Beatmaker",
        "Lo-Fi & Tape: Worn 4-Track Portastudio",
        "Lo-Fi & Tape: 78 RPM Shellac Gramophone",
        "Lo-Fi & Tape: Outside the Club Wall",
        // Ambient, Cinematic & Granular (15..20)
        "Ambient & Cinema: Ambient Space Station",
        "Ambient & Cinema: Frozen Granular Cathedral",
        "Ambient & Cinema: Sub-Abyss Dark Braaam",
        "Ambient & Cinema: Shoegaze Reverse Bloom",
        "Ambient & Cinema: Sympathetic Resonant Harp",
        "Ambient & Cinema: Infinite Velvet Drone",
        // Drums, Percussion & Bass (21..25)
        "Drums & Bass: Slammed Drum Bus",
        "Drums & Bass: 80s Gated Snare Cannon",
        "Drums & Bass: Transient Snap & Bus Glue",
        "Drums & Bass: 808 Sub-Boom & Top Grit",
        "Drums & Bass: Glitch Stutter Breakbeat",
        // Guitars, Amps & Organs (26..30)
        "Guitars & Organs: Guitar Hero Lead Rig",
        "Guitars & Organs: Surf Spring Twang",
        "Guitars & Organs: Psychedelic Dub Echo",
        "Guitars & Organs: Cathedral Pipe Organ Maker",
        "Guitars & Organs: Hendrix Optical Uni-Vibe",
        // Vocals, Choirs & Mixing/Experimental (31..36)
        "Vocals & Master: Talking Formant Choir",
        "Vocals & Master: Eventide Micro-Shift Doubler",
        "Vocals & Master: Clean Master Bus",
        "Vocals & Master: Stereo Width & Polish",
        "Vocals & Master: OTT Multiband Hype",
        "Vocals & Master: Sci-Fi Sound Design Lab",
        // Distortion & Grit (37..44)
        "Distortion & Grit: Industrial Shredder",
        "Distortion & Grit: West-Coast Wavefolder",
        "Distortion & Grit: Screaming Metal Stack",
        "Distortion & Grit: Analog Tape Console",
        "Distortion & Grit: Parallel Drum Smash",
        "Distortion & Grit: Octave Fuzz Psychedelia",
        "Distortion & Grit: Broken Radio Lo-Fi",
        "Distortion & Grit: Sub Bass Growl"
    };
}

void PerformanceRackDSP::loadRackTemplate(int templateIndex)
{
    clearEffects();

    auto addNative = [this](PerformanceEffectType t, int presetIdx) {
        auto fx = addEffect(t);
        if (fx) fx->loadPreset(presetIdx);
        return fx;
    };

    auto addWaveScript = [this](const juce::String& presetName, float wetMixPct = 100.0f) {
        auto fx = std::dynamic_pointer_cast<RackScriptDSP>(addEffect(PerformanceEffectType::ScriptDSP));
        if (fx)
        {
            const auto& list = WaveScriptCompiler::getFactoryPresets();
            for (size_t i = 0; i < list.size(); ++i)
            {
                if (list[i].name.equalsIgnoreCase(presetName))
                {
                    fx->loadPreset(static_cast<int>(i));
                    break;
                }
            }
            fx->setParameter("mix", wetMixPct);
        }
        return fx;
    };

    switch (templateIndex)
    {
        // --- Keys, Pads & Synths ---
        case 1: // Neo-Soul & Rhodes Keys
            addNative(PerformanceEffectType::Phaser, 0);
            addNative(PerformanceEffectType::Chorus, 1);
            addNative(PerformanceEffectType::Tremolo, 0);
            addNative(PerformanceEffectType::AmpCabinet, 1);
            break;
        case 2: // 80s Dream Pop Chorus
            addNative(PerformanceEffectType::Flanger, 4);
            addNative(PerformanceEffectType::Chorus, 0);
            addNative(PerformanceEffectType::Delay, 2);
            addNative(PerformanceEffectType::Reverb, 3);
            break;
        case 3: // Funkadelic Synth Bass
            addNative(PerformanceEffectType::AutoWah, 0);
            addNative(PerformanceEffectType::Distortion, 0);
            addNative(PerformanceEffectType::Compressor, 1);
            break;
        case 4: // Blade Runner CS-80 Brass
            addWaveScript("Tape Hysteresis Warmth", 85.0f);
            addWaveScript("Dimension Ensemble Chorus", 55.0f);
            addNative(PerformanceEffectType::Delay, 1);
            addWaveScript("4x4 FDN Concert Hall", 48.0f);
            break;
        case 5: // Solina Vintage String Machine
            addNative(PerformanceEffectType::ADSREnvelope, 3);
            addWaveScript("Solina 3-Phase String Ensemble", 85.0f);
            addWaveScript("8-Stage Krautrock Phaser", 45.0f);
            addWaveScript("Dattorro Lush Plate Reverb", 42.0f);
            break;
        case 6: // Acid 303 Squelch Line
            addWaveScript("Acid Envelope SVF Filter", 100.0f);
            addWaveScript("Tube Foldback Saturator", 65.0f);
            addWaveScript("Ping-Pong Mod Delay", 38.0f);
            break;
        case 7: // Crystalline Shimmer Pad
            addNative(PerformanceEffectType::ADSREnvelope, 3);
            addNative(PerformanceEffectType::Granulator, 0);
            addNative(PerformanceEffectType::ShimmerReverb, 0);
            addNative(PerformanceEffectType::StereoImager, 0);
            break;
        case 8: // Warm Prophet Poly Synth
            addWaveScript("24dB Ladder Lowpass Drive", 90.0f);
            addNative(PerformanceEffectType::TapeFlutter, 7);
            addNative(PerformanceEffectType::Chorus, 0);
            addNative(PerformanceEffectType::Reverb, 1);
            break;

        // --- Lo-Fi, Tape & Nostalgia ---
        case 9: // Lo-Fi Vintage Vinyl
            addNative(PerformanceEffectType::Bitcrusher, 0);
            addNative(PerformanceEffectType::Distortion, 0);
            addNative(PerformanceEffectType::Filter, 0);
            break;
        case 10: // Boards of Nostalgia Warble
            addNative(PerformanceEffectType::TapeFlutter, 4);
            addWaveScript("Vinyl Dust, Crackle & Warp", 80.0f);
            addWaveScript("BBD Bucket-Brigade Analog Delay", 35.0f);
            break;
        case 11: // 1987 SP-1200 Beatmaker
            addWaveScript("1987 12-Bit Sampler Crunch", 100.0f);
            addNative(PerformanceEffectType::TransientShaper, 0);
            addWaveScript("FET 1176 Slam Compressor", 65.0f);
            break;
        case 12: // Worn 4-Track Portastudio
            addWaveScript("Worn Cassette Deck 4-Track", 100.0f);
            addWaveScript("Tape Bus Glue & Limiter", 85.0f);
            addWaveScript("Small Wooden Studio Room", 25.0f);
            break;
        case 13: // 78 RPM Shellac Gramophone
            addWaveScript("Gramophone 78 RPM Shellac Horn", 100.0f);
            addNative(PerformanceEffectType::Reverb, 2);
            break;
        case 14: // Outside the Club Wall
            addWaveScript("Underwater Muffled Club Wall", 100.0f);
            addWaveScript("Sub-Boom Resonator Boost", 70.0f);
            break;

        // --- Ambient, Cinematic & Granular ---
        case 15: // Ambient Space Station
            addNative(PerformanceEffectType::Chorus, 0);
            addNative(PerformanceEffectType::Delay, 1);
            addNative(PerformanceEffectType::Reverb, 3);
            break;
        case 16: // Frozen Granular Cathedral
            addNative(PerformanceEffectType::Granulator, 1);
            addWaveScript("Octave-Up Shimmer Halo", 55.0f);
            addWaveScript("Mid/Side Air & Width", 80.0f);
            break;
        case 17: // Sub-Abyss Dark Braaam
            addWaveScript("Sub-Harmonic Cinema Boom", 85.0f);
            addNative(PerformanceEffectType::Distortion, 1);
            addWaveScript("Sub-Abyss Dark Drone Verb", 52.0f);
            break;
        case 18: // Shoegaze Reverse Bloom
            addWaveScript("Auto-Volume Swell (Slow Gear)", 100.0f);
            addWaveScript("Bloom Reverse Swell Space", 75.0f);
            addNative(PerformanceEffectType::Distortion, 2);
            addNative(PerformanceEffectType::ShimmerReverb, 1);
            break;
        case 19: // Sympathetic Resonant Harp
            addWaveScript("Minor Chord Sympathetic Strings", 75.0f);
            addWaveScript("Golden Ratio Multi-Tap Cluster", 40.0f);
            addNative(PerformanceEffectType::ShimmerReverb, 0);
            break;
        case 20: // Infinite Velvet Drone
            addNative(PerformanceEffectType::ADSREnvelope, 4);
            addWaveScript("Granular Scatter Cloud", 65.0f);
            addWaveScript("Infinite Freeze Velvet Pad", 70.0f);
            break;

        // --- Drums, Percussion & Bass ---
        case 21: // Slammed Drum Bus
            addNative(PerformanceEffectType::Compressor, 0);
            addNative(PerformanceEffectType::Distortion, 1);
            addNative(PerformanceEffectType::ParametricEQ, 1);
            break;
        case 22: // 80s Gated Snare Cannon
            addNative(PerformanceEffectType::TransientShaper, 3);
            addWaveScript("80s Gated Drum Reverb", 58.0f);
            addWaveScript("Pultec Low-End Trickster", 80.0f);
            break;
        case 23: // Transient Snap & Bus Glue
            addWaveScript("Transient Punch Sculptor", 100.0f);
            addWaveScript("Class-A Console Transformer", 75.0f);
            addWaveScript("Tape Bus Glue & Limiter", 90.0f);
            break;
        case 24: // 808 Sub-Boom & Top Grit
            addWaveScript("Multiband Bass/Top Overdrive", 90.0f);
            addWaveScript("Sub-Bass Mono Anchor & Punch", 100.0f);
            addWaveScript("Soft-Knee Mastering Clipper", 100.0f);
            break;
        case 25: // Glitch Stutter Breakbeat
            addWaveScript("Stutter Glitch Buffer Repeater", 55.0f);
            addWaveScript("Rhythmic Trance Gate Chopper", 50.0f);
            addNative(PerformanceEffectType::Compressor, 0);
            break;

        // --- Guitars, Amps & Organs ---
        case 26: // Guitar Hero Lead Rig
            addNative(PerformanceEffectType::Compressor, 0);
            addNative(PerformanceEffectType::AmpCabinet, 0);
            addNative(PerformanceEffectType::Delay, 0);
            addNative(PerformanceEffectType::Reverb, 0);
            break;
        case 27: // Surf Spring Twang
            addWaveScript("Harmonic Brownface Tremolo", 75.0f);
            addNative(PerformanceEffectType::AmpCabinet, 1);
            addWaveScript("Slapback Rockabilly Sun Studio", 45.0f);
            addWaveScript("Spring Tank Surf Reverb", 55.0f);
            break;
        case 28: // Psychedelic Dub Echo
            addNative(PerformanceEffectType::Tremolo, 1);
            addWaveScript("Dub Reggae Siren Tape Echo", 52.0f);
            addNative(PerformanceEffectType::Reverb, 0);
            break;
        case 29: // Cathedral Pipe Organ Maker
            addWaveScript("Octave Up + Down Organ Maker", 100.0f);
            addWaveScript("Rotary Leslie Horn & Drum", 75.0f);
            addWaveScript("4x4 FDN Concert Hall", 50.0f);
            break;
        case 30: // Hendrix Optical Uni-Vibe
            addWaveScript("Germanium Fuzz Pedal", 80.0f);
            addWaveScript("Vintage Optical Uni-Vibe", 85.0f);
            addNative(PerformanceEffectType::AmpCabinet, 0);
            addWaveScript("Dattorro Lush Plate Reverb", 30.0f);
            break;

        // --- Vocals, Choirs, Mixing & Experimental ---
        case 31: // Talking Formant Choir
            addWaveScript("Vowel Formant Morph (A-E-I-O-U)", 90.0f);
            addWaveScript("Micro-Shift Eventide Detune", 65.0f);
            addNative(PerformanceEffectType::Reverb, 3);
            break;
        case 32: // Eventide Micro-Shift Doubler
            addWaveScript("Presence & Vocal Exciter", 75.0f);
            addWaveScript("Dynamic De-Esser & Harsh Tamer", 85.0f);
            addWaveScript("Micro-Shift Eventide Detune", 60.0f);
            addWaveScript("Ducking Vocal/Lead Delay", 45.0f);
            break;
        case 33: // Clean Master Bus
            addNative(PerformanceEffectType::ParametricEQ, 3);
            addNative(PerformanceEffectType::Compressor, 2);
            addWaveScript("Mastering Finalizer Polish", 100.0f);
            break;
        case 34: // Stereo Width & Polish
            addNative(PerformanceEffectType::StereoImager, 0);
            addWaveScript("Pultec Low-End Trickster", 75.0f);
            addNative(PerformanceEffectType::Reverb, 1);
            break;
        case 35: // OTT Multiband Hype
            addWaveScript("OTT-Style Up/Down Enhancer", 75.0f);
            addWaveScript("Mid/Side Dynamic Saturator", 65.0f);
            addWaveScript("Soft-Knee Mastering Clipper", 100.0f);
            break;
        case 36: // Sci-Fi Sound Design Lab
            addWaveScript("Laser Dispersive Chirp Zap", 65.0f);
            addWaveScript("Bode-Style Frequency Shifter", 50.0f);
            addWaveScript("Alien Bio-Sonar Cavern", 55.0f);
            break;
        case 37: // Industrial Shredder
            addNative(PerformanceEffectType::Distortion, 8); // Industrial Bit-Fold
            addNative(PerformanceEffectType::Bitcrusher, 1);
            addNative(PerformanceEffectType::ParametricEQ, 1);
            addNative(PerformanceEffectType::Compressor, 2);
            break;
        case 38: // West-Coast Wavefolder
            addNative(PerformanceEffectType::Distortion, 5); // West-Coast Wavefolder
            addNative(PerformanceEffectType::AutoWah, 0);
            addNative(PerformanceEffectType::Delay, 1);
            addNative(PerformanceEffectType::ShimmerReverb, 0);
            break;
        case 39: // Screaming Metal Stack
            addNative(PerformanceEffectType::Distortion, 10); // Screaming Lead Drive
            addNative(PerformanceEffectType::AmpCabinet, 2);
            addNative(PerformanceEffectType::ParametricEQ, 2);
            addNative(PerformanceEffectType::Reverb, 0);
            break;
        case 40: // Analog Tape Console
            addNative(PerformanceEffectType::Distortion, 9); // Analog Console Glue
            addNative(PerformanceEffectType::TapeFlutter, 0);
            addNative(PerformanceEffectType::Compressor, 0);
            addNative(PerformanceEffectType::ParametricEQ, 0);
            break;
        case 41: // Parallel Drum Smash
            addNative(PerformanceEffectType::Distortion, 12); // Crushed Drum Smash
            addNative(PerformanceEffectType::TransientShaper, 0);
            addNative(PerformanceEffectType::Compressor, 1);
            break;
        case 42: // Octave Fuzz Psychedelia
            addNative(PerformanceEffectType::Distortion, 7); // Octave Rectifier Fuzz
            addNative(PerformanceEffectType::Phaser, 0);
            addNative(PerformanceEffectType::Delay, 0);
            addNative(PerformanceEffectType::Reverb, 1);
            break;
        case 43: // Broken Radio Lo-Fi
            addNative(PerformanceEffectType::Distortion, 13); // Broken Radio Drive
            addNative(PerformanceEffectType::Bitcrusher, 2);
            addNative(PerformanceEffectType::Filter, 2);
            break;
        case 44: // Sub Bass Growl
            addNative(PerformanceEffectType::Distortion, 11); // Sub Bass Warmth
            addNative(PerformanceEffectType::Distortion, 6);  // Asymmetric Diode Grit
            addNative(PerformanceEffectType::Compressor, 1);
            addNative(PerformanceEffectType::ParametricEQ, 1);
            break;

        default:
            break;
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  23. MIDI Chord Progression Generator / Harmonizer
// ─────────────────────────────────────────────────────────────────────────────
RackMidiChordProgression::RackMidiChordProgression()
{
    reset();
}

void RackMidiChordProgression::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSr = sampleRate > 0.0 ? sampleRate : 44100.0;
    reset();
}

void RackMidiChordProgression::reset()
{
    for (auto& chArr : activeInputNotes)
    {
        for (auto& slot : chArr)
            slot.count = 0;
    }
    stepSampleAccum = 0.0;
    currentStep.store(0, std::memory_order_relaxed);
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
}

std::vector<EffectParamInfo> RackMidiChordProgression::getParameterInfos() const
{
    return {
        { "progression", "Progression", 0.0f, 7.0f, 1.0f, "", true,
          { "Static Chord", "Pop I-V-vi-IV", "Neo-Soul ii-V-I-vi", "Jazz ii-V-I-VI7",
            "Epic i-VI-III-VII", "House i-iv-VII-III", "Lofi i-VI-iv-V", "Ambient Sus2-4" } },
        { "chordType", "Voicing", 0.0f, 10.0f, 0.0f, "", true,
          { "Major Triad", "Minor Triad", "Power (1-5-8)", "Sus2", "Sus4",
            "Major 7th", "Minor 7th", "Dominant 7th", "Major 9th", "Minor 9th", "Octave Stack" } },
        { "rootKey", "Key Root", 0.0f, 11.0f, 0.0f, "", true,
          { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" } },
        { "scaleMode", "Scale Lock", 0.0f, 4.0f, 1.0f, "", true,
          { "Off", "Major", "Natural Minor", "Dorian", "Pentatonic" } },
        { "inversion", "Inversion", -2.0f, 2.0f, 0.0f, "", true, {} },
        { "stepMode", "Step Advance", 0.0f, 2.0f, 0.0f, "", true,
          { "Per Note", "1 Bar", "2 Beats" } },
        { "velScale", "Chord Vel", 25.0f, 125.0f, 85.0f, "%", false, {} }
    };
}

void RackMidiChordProgression::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "progression") progressionIdx.store(juce::jlimit(0.0f, 7.0f, value), std::memory_order_relaxed);
    else if (paramId == "chordType") chordTypeIdx.store(juce::jlimit(0.0f, 10.0f, value), std::memory_order_relaxed);
    else if (paramId == "rootKey") rootKeyIdx.store(juce::jlimit(0.0f, 11.0f, value), std::memory_order_relaxed);
    else if (paramId == "scaleMode") scaleModeIdx.store(juce::jlimit(0.0f, 4.0f, value), std::memory_order_relaxed);
    else if (paramId == "inversion") inversionVal.store(juce::jlimit(-2.0f, 2.0f, value), std::memory_order_relaxed);
    else if (paramId == "stepMode") stepModeIdx.store(juce::jlimit(0.0f, 2.0f, value), std::memory_order_relaxed);
    else if (paramId == "velScale") velScalePct.store(juce::jlimit(25.0f, 125.0f, value), std::memory_order_relaxed);
}

float RackMidiChordProgression::getParameter(const juce::String& paramId) const
{
    if (paramId == "progression") return progressionIdx.load(std::memory_order_relaxed);
    if (paramId == "chordType") return chordTypeIdx.load(std::memory_order_relaxed);
    if (paramId == "rootKey") return rootKeyIdx.load(std::memory_order_relaxed);
    if (paramId == "scaleMode") return scaleModeIdx.load(std::memory_order_relaxed);
    if (paramId == "inversion") return inversionVal.load(std::memory_order_relaxed);
    if (paramId == "stepMode") return stepModeIdx.load(std::memory_order_relaxed);
    if (paramId == "velScale") return velScalePct.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackMidiChordProgression::getPresetNames() const
{
    return {
        "Pop Anthem (I-V-vi-IV)",
        "Neo-Soul 7ths (ii-V-I-vi)",
        "Jazz Lounge 9ths",
        "Deep House Chords",
        "Lofi Chill Chords",
        "Ambient Suspended",
        "Epic Minor",
        "Power Fifths Stack"
    };
}

void RackMidiChordProgression::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: setParameter("progression", 1.0f); setParameter("chordType", 0.0f); setParameter("scaleMode", 1.0f); setParameter("inversion", 0.0f); setParameter("stepMode", 0.0f); setParameter("velScale", 85.0f); break;
        case 1: setParameter("progression", 2.0f); setParameter("chordType", 6.0f); setParameter("scaleMode", 1.0f); setParameter("inversion", 1.0f); setParameter("stepMode", 0.0f); setParameter("velScale", 82.0f); break;
        case 2: setParameter("progression", 3.0f); setParameter("chordType", 8.0f); setParameter("scaleMode", 1.0f); setParameter("inversion", 1.0f); setParameter("stepMode", 0.0f); setParameter("velScale", 78.0f); break;
        case 3: setParameter("progression", 5.0f); setParameter("chordType", 6.0f); setParameter("scaleMode", 2.0f); setParameter("inversion", 0.0f); setParameter("stepMode", 0.0f); setParameter("velScale", 88.0f); break;
        case 4: setParameter("progression", 6.0f); setParameter("chordType", 9.0f); setParameter("scaleMode", 2.0f); setParameter("inversion", -1.0f); setParameter("stepMode", 0.0f); setParameter("velScale", 75.0f); break;
        case 5: setParameter("progression", 7.0f); setParameter("chordType", 3.0f); setParameter("scaleMode", 1.0f); setParameter("inversion", 1.0f); setParameter("stepMode", 0.0f); setParameter("velScale", 75.0f); break;
        case 6: setParameter("progression", 4.0f); setParameter("chordType", 1.0f); setParameter("scaleMode", 2.0f); setParameter("inversion", 0.0f); setParameter("stepMode", 0.0f); setParameter("velScale", 90.0f); break;
        case 7: setParameter("progression", 0.0f); setParameter("chordType", 2.0f); setParameter("scaleMode", 0.0f); setParameter("inversion", 0.0f); setParameter("stepMode", 0.0f); setParameter("velScale", 95.0f); break;
        default: break;
    }
}

int RackMidiChordProgression::quantizeNoteToScale(int note, int rootNote, int scaleMode) const
{
    if (scaleMode <= 0)
        return juce::jlimit(0, 127, note);

    static constexpr int kMajor[7]      = { 0, 2, 4, 5, 7, 9, 11 };
    static constexpr int kMinor[7]      = { 0, 2, 3, 5, 7, 8, 10 };
    static constexpr int kDorian[7]     = { 0, 2, 3, 5, 7, 9, 10 };
    static constexpr int kPentatonic[5] = { 0, 2, 4, 7, 9 };

    const int* scale = kMajor;
    int scaleLen = 7;
    if (scaleMode == 2)      scale = kMinor;
    else if (scaleMode == 3) scale = kDorian;
    else if (scaleMode == 4) { scale = kPentatonic; scaleLen = 5; }

    const int rel = ((note - rootNote) % 12 + 12) % 12;
    const int octBase = note - rel;

    int bestOffset = scale[0];
    int bestDist = 99;
    for (int i = 0; i < scaleLen; ++i)
    {
        int d = std::abs(rel - scale[i]);
        if (d < bestDist)
        {
            bestDist = d;
            bestOffset = scale[i];
        }
    }
    return juce::jlimit(0, 127, octBase + bestOffset);
}

int RackMidiChordProgression::buildChordForNote(int inputNote, std::array<int8_t, kMaxChordNotes>& outNotes) const
{
    const int prog = juce::jlimit(0, 7, static_cast<int>(progressionIdx.load(std::memory_order_relaxed) + 0.5f));
    const int cType = juce::jlimit(0, 10, static_cast<int>(chordTypeIdx.load(std::memory_order_relaxed) + 0.5f));
    const int root = juce::jlimit(0, 11, static_cast<int>(rootKeyIdx.load(std::memory_order_relaxed) + 0.5f));
    const int scale = juce::jlimit(0, 4, static_cast<int>(scaleModeIdx.load(std::memory_order_relaxed) + 0.5f));
    const int inv = juce::jlimit(-2, 2, static_cast<int>(std::round(inversionVal.load(std::memory_order_relaxed))));
    const int step = currentStep.load(std::memory_order_relaxed) & 3;

    // 4-step progressions: { rootOffsetSemitones, chordTypeOverride }
    struct StepChord { int8_t offset; int8_t chordType; };
    static constexpr StepChord kProgressions[8][4] = {
        { { 0, -1 }, { 0, -1 }, { 0, -1 }, { 0, -1 } }, // 0: Static (uses chordType param)
        { { 0,  0 }, { 7,  0 }, { 9,  1 }, { 5,  0 } }, // 1: Pop I-V-vi-IV
        { { 2,  6 }, { 7,  7 }, { 0,  5 }, { 9,  6 } }, // 2: Neo-Soul ii7-V7-Imaj7-vi7
        { { 2,  9 }, { 7,  7 }, { 0,  8 }, { 9,  7 } }, // 3: Jazz ii9-V7-Imaj9-VI7
        { { 0,  1 }, { 8,  0 }, { 3,  0 }, { 10, 0 } }, // 4: Epic i-VI-III-VII
        { { 0,  6 }, { 5,  6 }, { 10, 5 }, { 3,  5 } }, // 5: House i7-iv7-VIImaj7-IIImaj7
        { { 0,  9 }, { 8,  5 }, { 5,  6 }, { 7,  7 } }, // 6: Lofi i9-VImaj7-iv7-V7
        { { 0,  3 }, { 5,  4 }, { 7,  8 }, { 2,  3 } }  // 7: Ambient Sus2-Sus4
    };

    int baseNote = quantizeNoteToScale(inputNote, root, scale);
    int activeChordType = cType;
    if (prog > 0)
    {
        const auto& sc = kProgressions[prog][step];
        baseNote = juce::jlimit(0, 127, baseNote + sc.offset);
        if (sc.chordType >= 0)
            activeChordType = sc.chordType;
    }

    // Interval templates (up to 5 notes)
    static constexpr int8_t kChordIntervals[11][5] = {
        { 0, 4, 7, -1, -1 },     // 0: Major Triad
        { 0, 3, 7, -1, -1 },     // 1: Minor Triad
        { 0, 7, 12, -1, -1 },    // 2: Power (1-5-8)
        { 0, 2, 7, -1, -1 },     // 3: Sus2
        { 0, 5, 7, -1, -1 },     // 4: Sus4
        { 0, 4, 7, 11, -1 },     // 5: Major 7th
        { 0, 3, 7, 10, -1 },     // 6: Minor 7th
        { 0, 4, 7, 10, -1 },     // 7: Dominant 7th
        { 0, 4, 7, 11, 14 },     // 8: Major 9th
        { 0, 3, 7, 10, 14 },     // 9: Minor 9th
        { -12, 0, 12, -1, -1 }   // 10: Octave Stack
    };

    int count = 0;
    for (int i = 0; i < 5 && count < kMaxChordNotes; ++i)
    {
        const int8_t iv = kChordIntervals[activeChordType][i];
        if (iv == -1 && i > 0)
            break;
        outNotes[static_cast<size_t>(count++)] = static_cast<int8_t>(juce::jlimit(0, 127, baseNote + iv));
    }

    // Apply inversions cleanly without changing note count
    if (count > 1 && inv != 0)
    {
        if (inv > 0)
        {
            for (int k = 0; k < inv; ++k)
            {
                int idx = k % count;
                outNotes[static_cast<size_t>(idx)] = static_cast<int8_t>(juce::jlimit(0, 127, outNotes[static_cast<size_t>(idx)] + 12));
            }
        }
        else
        {
            for (int k = 0; k < -inv; ++k)
            {
                int idx = count - 1 - (k % count);
                outNotes[static_cast<size_t>(idx)] = static_cast<int8_t>(juce::jlimit(0, 127, outNotes[static_cast<size_t>(idx)] - 12));
            }
        }
    }

    return count;
}

void RackMidiChordProgression::processMidiBlock(juce::MidiBuffer& midiMessages,
                                                int numSamples,
                                                double sampleRate,
                                                double hostBpm,
                                                bool /*hostPlaying*/)
{
    const double sr = sampleRate > 0.0 ? sampleRate : (currentSr > 0.0 ? currentSr : 44100.0);
    const int stepMode = juce::jlimit(0, 2, static_cast<int>(stepModeIdx.load(std::memory_order_relaxed) + 0.5f));
    const double bpm = hostBpm > 20.0 ? hostBpm : 120.0;

    if (!getBypassed() && stepMode > 0 && numSamples > 0)
    {
        const double beatsPerStep = (stepMode == 1) ? 4.0 : 2.0;
        const double samplesPerStep = (60.0 / bpm) * beatsPerStep * sr;
        stepSampleAccum += static_cast<double>(numSamples);
        if (stepSampleAccum >= samplesPerStep && samplesPerStep > 1.0)
        {
            stepSampleAccum = std::fmod(stepSampleAccum, samplesPerStep);
            currentStep.store((currentStep.load(std::memory_order_relaxed) + 1) & 3, std::memory_order_relaxed);
        }
    }

    if (midiMessages.isEmpty())
    {
        float meter = currentTelemetryMeter.load(std::memory_order_relaxed);
        currentTelemetryMeter.store(meter * 0.90f, std::memory_order_relaxed);
        return;
    }

    const float vScale = juce::jlimit(0.25f, 1.25f, velScalePct.load(std::memory_order_relaxed) * 0.01f);
    const bool bypassed = getBypassed();
    juce::MidiBuffer output;

    for (const auto metadata : midiMessages)
    {
        const auto msg = metadata.getMessage();
        const int pos = metadata.samplePosition;

        if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            for (auto& chArr : activeInputNotes)
                for (auto& slot : chArr)
                    slot.count = 0;
            output.addEvent(msg, pos);
            continue;
        }

        const int ch = juce::jlimit(1, 16, msg.getChannel());
        const size_t chIdx = static_cast<size_t>(ch - 1);

        if (msg.isNoteOn())
        {
            const int inNote = juce::jlimit(0, 127, msg.getNoteNumber());
            auto& slot = activeInputNotes[chIdx][static_cast<size_t>(inNote)];

            // Release any previously active chord notes for this input note
            for (uint8_t i = 0; i < slot.count; ++i)
                output.addEvent(juce::MidiMessage::noteOff(ch, slot.notes[i]), pos);
            slot.count = 0;

            if (bypassed)
            {
                output.addEvent(msg, pos);
                continue;
            }

            std::array<int8_t, kMaxChordNotes> chordNotes {};
            const int numNotes = buildChordForNote(inNote, chordNotes);
            const float inVel = msg.getFloatVelocity();
            const float chordVel = juce::jlimit(0.05f, 1.0f, inVel * vScale);

            for (int i = 0; i < numNotes; ++i)
            {
                const int outN = chordNotes[static_cast<size_t>(i)];
                slot.notes[static_cast<size_t>(i)] = static_cast<int8_t>(outN);
                const float vel = (i == 0) ? inVel : chordVel;
                output.addEvent(juce::MidiMessage::noteOn(ch, outN, vel), pos);
            }
            slot.count = static_cast<uint8_t>(numNotes);

            if (stepMode == 0)
                currentStep.store((currentStep.load(std::memory_order_relaxed) + 1) & 3, std::memory_order_relaxed);

            currentTelemetryMeter.store(1.0f, std::memory_order_relaxed);
        }
        else if (msg.isNoteOff())
        {
            const int inNote = juce::jlimit(0, 127, msg.getNoteNumber());
            auto& slot = activeInputNotes[chIdx][static_cast<size_t>(inNote)];
            if (slot.count > 0)
            {
                for (uint8_t i = 0; i < slot.count; ++i)
                    output.addEvent(juce::MidiMessage::noteOff(ch, slot.notes[i], msg.getFloatVelocity()), pos);
                slot.count = 0;
            }
            else
            {
                output.addEvent(msg, pos);
            }
        }
        else
        {
            output.addEvent(msg, pos);
        }
    }

    midiMessages.swapWith(output);
}

// ─────────────────────────────────────────────────────────────────────────────
//  24. Mappable MIDI & Rack Parameter LFO
// ─────────────────────────────────────────────────────────────────────────────
RackMidiLFO::RackMidiLFO()
{
    reset();
}

void RackMidiLFO::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSr = sampleRate > 0.0 ? sampleRate : 44100.0;
    reset();
}

void RackMidiLFO::reset()
{
    phase = 0.0;
    shValue = 0.0f;
    shTriggered = false;
    lastSentCcValue = -1;
    lastSentPitchValue = -1;
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
}

uint64_t RackMidiLFO::fnv1a64(const juce::String& s)
{
    if (s.isEmpty())
        return 0;
    const char* ptr = s.toRawUTF8();
    uint64_t h = 14695981039346656037ULL;
    while (*ptr != '\0')
    {
        h ^= static_cast<uint8_t>(*ptr++);
        h *= 1099511628211ULL;
    }
    return h == 0 ? 1 : h;
}

std::vector<EffectParamInfo> RackMidiLFO::getParameterInfos() const
{
    return {
        { "rate", "Rate", 0.05f, 20.0f, 1.5f, " Hz", false, {} },
        { "waveform", "Waveform", 0.0f, 5.0f, 0.0f, "", true,
          { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "S&H Random" } },
        { "depth", "Depth", 0.0f, 100.0f, 50.0f, "%", false, {} },
        { "center", "Center", 0.0f, 100.0f, 50.0f, "%", false, {} },
        { "polarity", "Polarity", 0.0f, 2.0f, 0.0f, "", true,
          { "Bipolar", "Unipolar +", "Unipolar -" } },
        { "retrigger", "Retrigger", 0.0f, 1.0f, 0.0f, "", true,
          { "Free Run", "Note On" } },
        { "midiCc", "MIDI CC#", 1.0f, 127.0f, 1.0f, "", true, {} }
    };
}

void RackMidiLFO::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "rate") rateHz.store(juce::jlimit(0.05f, 20.0f, value), std::memory_order_relaxed);
    else if (paramId == "waveform") waveformIdx.store(juce::jlimit(0.0f, 5.0f, value), std::memory_order_relaxed);
    else if (paramId == "depth") depthPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "center") centerPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "polarity") polarityIdx.store(juce::jlimit(0.0f, 2.0f, value), std::memory_order_relaxed);
    else if (paramId == "retrigger") retriggerIdx.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
    else if (paramId == "midiCc") midiCcNum.store(juce::jlimit(1.0f, 127.0f, value), std::memory_order_relaxed);
}

float RackMidiLFO::getParameter(const juce::String& paramId) const
{
    if (paramId == "rate") return rateHz.load(std::memory_order_relaxed);
    if (paramId == "waveform") return waveformIdx.load(std::memory_order_relaxed);
    if (paramId == "depth") return depthPct.load(std::memory_order_relaxed);
    if (paramId == "center") return centerPct.load(std::memory_order_relaxed);
    if (paramId == "polarity") return polarityIdx.load(std::memory_order_relaxed);
    if (paramId == "retrigger") return retriggerIdx.load(std::memory_order_relaxed);
    if (paramId == "midiCc") return midiCcNum.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackMidiLFO::getPresetNames() const
{
    return {
        "Slow Filter Sweep",
        "Wobble Bass (Saw Down)",
        "Stepped S&H Glitch",
        "Gentle Vibrato / Pitch",
        "Gate Square Pulse",
        "Fast Tremolo Mod"
    };
}

void RackMidiLFO::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: setParameter("rate", 0.35f); setParameter("waveform", 0.0f); setParameter("depth", 65.0f); setParameter("center", 50.0f); setParameter("polarity", 0.0f); setParameter("retrigger", 0.0f); break;
        case 1: setParameter("rate", 3.5f);  setParameter("waveform", 3.0f); setParameter("depth", 80.0f); setParameter("center", 45.0f); setParameter("polarity", 0.0f); setParameter("retrigger", 1.0f); break;
        case 2: setParameter("rate", 6.0f);  setParameter("waveform", 5.0f); setParameter("depth", 75.0f); setParameter("center", 50.0f); setParameter("polarity", 0.0f); setParameter("retrigger", 0.0f); break;
        case 3: setParameter("rate", 5.2f);  setParameter("waveform", 0.0f); setParameter("depth", 18.0f); setParameter("center", 50.0f); setParameter("polarity", 0.0f); setParameter("retrigger", 0.0f); break;
        case 4: setParameter("rate", 4.0f);  setParameter("waveform", 4.0f); setParameter("depth", 100.0f); setParameter("center", 0.0f); setParameter("polarity", 1.0f); setParameter("retrigger", 1.0f); break;
        case 5: setParameter("rate", 8.5f);  setParameter("waveform", 1.0f); setParameter("depth", 60.0f); setParameter("center", 50.0f); setParameter("polarity", 0.0f); setParameter("retrigger", 0.0f); break;
        default: break;
    }
}

void RackMidiLFO::setMappingTarget(const juce::String& effectId,
                                   const juce::String& paramId,
                                   float minVal,
                                   float maxVal,
                                   bool isInt,
                                   const juce::String& displayLabel)
{
    {
        const juce::SpinLock::ScopedLockType sl(mappingLock);
        targetEffectId = effectId;
        targetParamId = paramId;
        targetLabel = displayLabel.isNotEmpty() ? displayLabel : "Unmapped";
    }
    targetMinVal.store(minVal, std::memory_order_relaxed);
    targetMaxVal.store(maxVal, std::memory_order_relaxed);
    targetIsInt.store(isInt, std::memory_order_relaxed);
    targetEffectHash.store(fnv1a64(effectId), std::memory_order_release);
}

void RackMidiLFO::clearMappingTarget()
{
    setMappingTarget("", "", 0.0f, 1.0f, false, "Unmapped");
}

juce::String RackMidiLFO::getTargetEffectId() const
{
    const juce::SpinLock::ScopedLockType sl(mappingLock);
    return targetEffectId;
}

juce::String RackMidiLFO::getTargetParamId() const
{
    const juce::SpinLock::ScopedLockType sl(mappingLock);
    return targetParamId;
}

juce::String RackMidiLFO::getTargetDisplayLabel() const
{
    const juce::SpinLock::ScopedLockType sl(mappingLock);
    return targetLabel;
}

void RackMidiLFO::getTargetParamForAudio(juce::String& outParamId, float& outMin, float& outMax, bool& outIsInt) const
{
    const juce::SpinLock::ScopedLockType sl(mappingLock);
    outParamId = targetParamId;
    outMin = targetMinVal.load(std::memory_order_relaxed);
    outMax = targetMaxVal.load(std::memory_order_relaxed);
    outIsInt = targetIsInt.load(std::memory_order_relaxed);
}

float RackMidiLFO::advanceBlock(int numSamples, double sampleRate, const juce::MidiBuffer& midiMessages)
{
    const double sr = sampleRate > 0.0 ? sampleRate : (currentSr > 0.0 ? currentSr : 44100.0);
    const int retrig = static_cast<int>(retriggerIdx.load(std::memory_order_relaxed) + 0.5f);
    if (retrig == 1)
    {
        for (const auto metadata : midiMessages)
        {
            if (metadata.getMessage().isNoteOn())
            {
                phase = 0.0;
                shTriggered = false;
                break;
            }
        }
    }

    const int wf = juce::jlimit(0, 5, static_cast<int>(waveformIdx.load(std::memory_order_relaxed) + 0.5f));
    const double hz = static_cast<double>(juce::jlimit(0.05f, 20.0f, rateHz.load(std::memory_order_relaxed)));
    const float depth = juce::jlimit(0.0f, 1.0f, depthPct.load(std::memory_order_relaxed) * 0.01f);
    const float center = juce::jlimit(0.0f, 1.0f, centerPct.load(std::memory_order_relaxed) * 0.01f);
    const int pol = juce::jlimit(0, 2, static_cast<int>(polarityIdx.load(std::memory_order_relaxed) + 0.5f));

    double prevPhase = phase;
    phase += (hz * static_cast<double>(std::max(1, numSamples))) / sr;
    if (phase >= 1.0)
    {
        phase = std::fmod(phase, 1.0);
        shTriggered = false;
    }
    if (wf == 5 && (!shTriggered || phase < prevPhase))
    {
        rngState = rngState * 1664525u + 1013904223u;
        shValue = (static_cast<float>(rngState & 0xFFFFu) / 32767.5f) - 1.0f;
        shTriggered = true;
    }

    float rawBipolar = 0.0f;
    switch (wf)
    {
        case 0: rawBipolar = std::sin(static_cast<float>(phase * juce::MathConstants<double>::twoPi)); break;
        case 1: rawBipolar = 1.0f - 4.0f * std::abs(static_cast<float>(phase) - 0.5f); break;
        case 2: rawBipolar = static_cast<float>(phase) * 2.0f - 1.0f; break;
        case 3: rawBipolar = 1.0f - static_cast<float>(phase) * 2.0f; break;
        case 4: rawBipolar = (phase < 0.5) ? 1.0f : -1.0f; break;
        case 5: rawBipolar = shValue; break;
        default: break;
    }

    float modNorm = center;
    if (pol == 0)      modNorm = center + rawBipolar * (depth * 0.5f);
    else if (pol == 1) modNorm = center + ((rawBipolar * 0.5f + 0.5f) * depth);
    else               modNorm = center - ((rawBipolar * 0.5f + 0.5f) * depth);

    modNorm = juce::jlimit(0.0f, 1.0f, modNorm);
    currentTelemetryMeter.store(modNorm, std::memory_order_relaxed);
    return modNorm;
}

void PerformanceRackDSP::processMidiBlock(juce::MidiBuffer& midiMessages,
                                          int numSamples,
                                          double hostBpm,
                                          bool hostPlaying)
{
    if (masterBypassed.load(std::memory_order_relaxed))
        return;

    const uint64_t midiTargetHash = RackMidiLFO::fnv1a64("__midi__");

    if (chainLock.tryEnter())
    {
        for (auto& fx : activeChain)
        {
            if (!fx)
                continue;

            if (fx->getType() == PerformanceEffectType::MidiChordProgression)
            {
                if (auto* chordFx = dynamic_cast<RackMidiChordProgression*>(fx.get()))
                    chordFx->processMidiBlock(midiMessages, numSamples, currentSampleRate, hostBpm, hostPlaying);
            }
            else if (fx->getType() == PerformanceEffectType::MidiArpeggiator)
            {
                if (auto* arpFx = dynamic_cast<RackMidiArpeggiator*>(fx.get()))
                    arpFx->processMidiBlock(midiMessages, numSamples, currentSampleRate, hostBpm, hostPlaying);
            }
            else if (fx->getType() == PerformanceEffectType::SfxGenerator && !fx->getBypassed())
            {
                if (auto* sfxFx = dynamic_cast<RackSfxGenerator*>(fx.get()))
                    sfxFx->processMidiBlock(midiMessages, numSamples, currentSampleRate);
            }
            else if (fx->getType() == PerformanceEffectType::WavetableSynth && !fx->getBypassed())
            {
                if (auto* wtFx = dynamic_cast<RackWavetableSynth*>(fx.get()))
                    wtFx->processMidiBlock(midiMessages, numSamples, currentSampleRate);
            }
            else if (fx->getType() == PerformanceEffectType::DaisySynth && !fx->getBypassed())
            {
                if (auto* daisyFx = dynamic_cast<RackDaisySynth*>(fx.get()))
                    daisyFx->processMidiBlock(midiMessages, numSamples, currentSampleRate);
            }
            else if (fx->getType() == PerformanceEffectType::TinySoundFont && !fx->getBypassed())
            {
                if (auto* tsfFx = dynamic_cast<RackTinySoundFont*>(fx.get()))
                    tsfFx->processMidiBlock(midiMessages, numSamples, currentSampleRate);
            }
            else if (numSamples > 0 && fx->getType() == PerformanceEffectType::MidiLFO && !fx->getBypassed())
            {
                if (auto* lfoFx = dynamic_cast<RackMidiLFO*>(fx.get()))
                {
                    const float modNorm = lfoFx->advanceBlock(numSamples, currentSampleRate, midiMessages);
                    const uint64_t targetHash = lfoFx->getTargetEffectHash();
                    if (targetHash == 0)
                        continue;

                    juce::String paramId;
                    float minV = 0.0f, maxV = 1.0f;
                    bool isInt = false;
                    lfoFx->getTargetParamForAudio(paramId, minV, maxV, isInt);

                    if (targetHash == midiTargetHash)
                    {
                        if (paramId == "cc")
                        {
                            const int ccVal = juce::jlimit(0, 127, static_cast<int>(modNorm * 127.0f + 0.5f));
                            if (ccVal != lfoFx->lastSentCcValue)
                            {
                                lfoFx->lastSentCcValue = ccVal;
                                midiMessages.addEvent(juce::MidiMessage::controllerEvent(1, lfoFx->getMidiCcNumber(), ccVal), 0);
                            }
                        }
                        else if (paramId == "pitch")
                        {
                            const int pwVal = juce::jlimit(0, 16383, static_cast<int>(modNorm * 16383.0f + 0.5f));
                            if (pwVal != lfoFx->lastSentPitchValue)
                            {
                                lfoFx->lastSentPitchValue = pwVal;
                                midiMessages.addEvent(juce::MidiMessage::pitchWheel(1, pwVal), 0);
                            }
                        }
                    }
                    else
                    {
                        for (auto& targetFx : activeChain)
                        {
                            if (!targetFx || targetFx.get() == lfoFx)
                                continue;
                            if (RackMidiLFO::fnv1a64(targetFx->getId()) == targetHash)
                            {
                                float mapped = minV + modNorm * (maxV - minV);
                                if (isInt)
                                    mapped = std::round(mapped);
                                targetFx->setParameter(paramId, mapped);
                                break;
                            }
                        }
                    }
                }
            }
        }
        chainLock.exit();
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  25. IR Convolution Reverb (WAV / AIFF / FLAC + Built-In Procedural IRs)
// ─────────────────────────────────────────────────────────────────────────────
RackConvolutionReverb::RackConvolutionReverb()
{
    loadBuiltInIr(0);
}

void RackConvolutionReverb::prepare(double sampleRate, int maxBlockSize)
{
    currentSr = sampleRate > 0.0 ? sampleRate : 44100.0;
    currentMaxBlock = std::max(64, maxBlockSize);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = currentSr;
    spec.maximumBlockSize = static_cast<juce::uint32>(currentMaxBlock);
    spec.numChannels = 2;
    convolution.prepare(spec);

    dryBuffer.setSize(2, currentMaxBlock, false, true, true);
    const int maxPreDelaySamples = static_cast<int>(currentSr * 0.30) + 16;
    preDelayBuffer.setSize(2, maxPreDelaySamples, false, true, true);
    preDelayBuffer.clear();
    preDelayWritePos = 0;

    isPrepared = true;
    reset();
}

void RackConvolutionReverb::reset()
{
    convolution.reset();
    if (preDelayBuffer.getNumSamples() > 0)
        preDelayBuffer.clear();
    preDelayWritePos = 0;
    lpStateL = lpStateR = 0.0f;
    hpStateL = hpStateR = 0.0f;
    hpPrevInL = hpPrevInR = 0.0f;
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
}

std::vector<EffectParamInfo> RackConvolutionReverb::getParameterInfos() const
{
    return {
        { "predelay", "Pre-Delay", 0.0f, 250.0f, 12.0f, " ms", false, {} },
        { "lowCut", "Low Cut", 20.0f, 1000.0f, 80.0f, " Hz", false, {} },
        { "highCut", "High Cut", 1200.0f, 20000.0f, 14000.0f, " Hz", false, {} },
        { "width", "Width", 0.0f, 200.0f, 100.0f, "%", false, {} },
        { "gain", "Output", -18.0f, 12.0f, 0.0f, " dB", false, {} },
        { "mix", "Mix", 0.0f, 100.0f, 35.0f, "%", false, {} }
    };
}

void RackConvolutionReverb::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "predelay") predelayMs.store(juce::jlimit(0.0f, 250.0f, value), std::memory_order_relaxed);
    else if (paramId == "lowCut") lowCutHz.store(juce::jlimit(20.0f, 1000.0f, value), std::memory_order_relaxed);
    else if (paramId == "highCut") highCutHz.store(juce::jlimit(1200.0f, 20000.0f, value), std::memory_order_relaxed);
    else if (paramId == "width") widthPct.store(juce::jlimit(0.0f, 200.0f, value), std::memory_order_relaxed);
    else if (paramId == "gain") gainDb.store(juce::jlimit(-18.0f, 12.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix") mixPercent.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
}

float RackConvolutionReverb::getParameter(const juce::String& paramId) const
{
    if (paramId == "predelay") return predelayMs.load(std::memory_order_relaxed);
    if (paramId == "lowCut") return lowCutHz.load(std::memory_order_relaxed);
    if (paramId == "highCut") return highCutHz.load(std::memory_order_relaxed);
    if (paramId == "width") return widthPct.load(std::memory_order_relaxed);
    if (paramId == "gain") return gainDb.load(std::memory_order_relaxed);
    if (paramId == "mix") return mixPercent.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackConvolutionReverb::getPresetNames() const
{
    return {
        "Studio Plate",
        "Cathedral Hall",
        "Wooden Room",
        "Spring Tank",
        "Industrial Warehouse",
        "Lush Ambient Space"
    };
}

void RackConvolutionReverb::loadPreset(int presetIndex)
{
    loadBuiltInIr(presetIndex);
    switch (presetIndex)
    {
        case 0: setParameter("predelay", 10.0f); setParameter("lowCut", 120.0f); setParameter("highCut", 12000.0f); setParameter("width", 110.0f); setParameter("mix", 32.0f); break;
        case 1: setParameter("predelay", 28.0f); setParameter("lowCut", 90.0f);  setParameter("highCut", 8500.0f);  setParameter("width", 125.0f); setParameter("mix", 45.0f); break;
        case 2: setParameter("predelay", 4.0f);  setParameter("lowCut", 140.0f); setParameter("highCut", 10500.0f); setParameter("width", 90.0f);  setParameter("mix", 25.0f); break;
        case 3: setParameter("predelay", 0.0f);  setParameter("lowCut", 220.0f); setParameter("highCut", 6500.0f);  setParameter("width", 75.0f);  setParameter("mix", 38.0f); break;
        case 4: setParameter("predelay", 35.0f); setParameter("lowCut", 75.0f);  setParameter("highCut", 11000.0f); setParameter("width", 130.0f); setParameter("mix", 40.0f); break;
        case 5: setParameter("predelay", 42.0f); setParameter("lowCut", 100.0f); setParameter("highCut", 16000.0f); setParameter("width", 150.0f); setParameter("mix", 52.0f); break;
        default: break;
    }
}

void RackConvolutionReverb::loadBuiltInIr(int presetIndex)
{
    const double irSr = currentSr > 0.0 ? currentSr : 44100.0;
    float durSec = 1.6f;
    float damp = 0.25f;
    int seedOffset = presetIndex * 997;

    juce::String name = "Studio Plate";
    switch (presetIndex)
    {
        case 0: durSec = 1.6f; damp = 0.20f; name = "Studio Plate"; break;
        case 1: durSec = 3.4f; damp = 0.40f; name = "Cathedral Hall"; break;
        case 2: durSec = 0.65f; damp = 0.35f; name = "Wooden Room"; break;
        case 3: durSec = 1.3f; damp = 0.55f; name = "Spring Tank"; break;
        case 4: durSec = 2.4f; damp = 0.28f; name = "Industrial Warehouse"; break;
        case 5: durSec = 4.2f; damp = 0.15f; name = "Lush Ambient Space"; break;
        default: break;
    }

    const int numIrSamples = std::max(512, static_cast<int>(irSr * durSec));
    juce::AudioBuffer<float> irBuf(2, numIrSamples);

    uint32_t rngL = 0x9E3779B9u + static_cast<uint32_t>(seedOffset);
    uint32_t rngR = 0x85EBCA6Bu + static_cast<uint32_t>(seedOffset * 3);
    float lpL = 0.0f, lpR = 0.0f;
    const float lpAlpha = 1.0f - juce::jlimit(0.05f, 0.92f, damp);

    for (int i = 0; i < numIrSamples; ++i)
    {
        const float tNorm = static_cast<float>(i) / static_cast<float>(numIrSamples);
        const float env = std::pow(1.0f - tNorm, 2.2f) * std::exp(-4.5f * tNorm);
        const float fadeIn = (i < 64) ? (static_cast<float>(i) / 64.0f) : 1.0f;

        rngL = rngL * 1664525u + 1013904223u;
        rngR = rngR * 1664525u + 1013904223u;
        float nL = (static_cast<float>(rngL & 0xFFFFu) / 32767.5f) - 1.0f;
        float nR = (static_cast<float>(rngR & 0xFFFFu) / 32767.5f) - 1.0f;

        lpL += lpAlpha * (nL - lpL);
        lpR += lpAlpha * (nR - lpR);

        float sL = lpL * env * fadeIn;
        float sR = lpR * env * fadeIn;

        // Subtle early reflections
        if (i == 420 || i == 980 || i == 1650 || i == 2410)
            sL += 0.45f * env;
        if (i == 530 || i == 1120 || i == 1890 || i == 2720)
            sR += 0.45f * env;

        irBuf.setSample(0, i, sL);
        irBuf.setSample(1, i, sR);
    }

    convolution.loadImpulseResponse(std::move(irBuf),
                                    irSr,
                                    juce::dsp::Convolution::Stereo::yes,
                                    juce::dsp::Convolution::Trim::yes,
                                    juce::dsp::Convolution::Normalise::yes);

    const juce::SpinLock::ScopedLockType sl(irMetaLock);
    irFilePath.clear();
    irDisplayName = name;
}

bool RackConvolutionReverb::loadIrFromFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

    convolution.loadImpulseResponse(file,
                                    juce::dsp::Convolution::Stereo::yes,
                                    juce::dsp::Convolution::Trim::yes,
                                    0,
                                    juce::dsp::Convolution::Normalise::yes);

    const juce::SpinLock::ScopedLockType sl(irMetaLock);
    irFilePath = file.getFullPathName();
    irDisplayName = file.getFileNameWithoutExtension();
    return true;
}

juce::String RackConvolutionReverb::getIrFilePath() const
{
    const juce::SpinLock::ScopedLockType sl(irMetaLock);
    return irFilePath;
}

juce::String RackConvolutionReverb::getIrDisplayName() const
{
    const juce::SpinLock::ScopedLockType sl(irMetaLock);
    return irDisplayName;
}

void RackConvolutionReverb::process(juce::AudioBuffer<float>& buffer)
{
    if (!isPrepared || buffer.getNumSamples() == 0 || buffer.getNumChannels() == 0)
        return;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples > dryBuffer.getNumSamples())
        return;

    // 1. Copy dry signal
    for (int ch = 0; ch < std::min(2, numChannels); ++ch)
        dryBuffer.copyFrom(ch, 0, buffer, ch, 0, numSamples);
    if (numChannels == 1)
        dryBuffer.copyFrom(1, 0, buffer, 0, 0, numSamples);

    // 2. Apply Pre-Delay into stereo buffer
    const int preDelayBufLen = preDelayBuffer.getNumSamples();
    const int delaySamples = juce::jlimit(0, std::max(0, preDelayBufLen - 2),
                                          static_cast<int>(predelayMs.load(std::memory_order_relaxed) * 0.001f * static_cast<float>(currentSr)));
    if (delaySamples > 0 && preDelayBufLen > 0)
    {
        auto* pL = preDelayBuffer.getWritePointer(0);
        auto* pR = preDelayBuffer.getWritePointer(1);
        auto* bL = buffer.getWritePointer(0);
        auto* bR = numChannels > 1 ? buffer.getWritePointer(1) : nullptr;
        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = bL[i];
            const float inR = bR ? bR[i] : inL;
            const int readPos = (preDelayWritePos - delaySamples + preDelayBufLen) % preDelayBufLen;
            bL[i] = pL[readPos];
            if (bR) bR[i] = pR[readPos];
            pL[preDelayWritePos] = inL;
            pR[preDelayWritePos] = inR;
            if (++preDelayWritePos >= preDelayBufLen)
                preDelayWritePos = 0;
        }
    }

    // 3. Convolve stereo wet buffer
    juce::dsp::AudioBlock<float> fullBlock(buffer);
    auto stereoBlock = fullBlock.getSubsetChannelBlock(0, static_cast<size_t>(std::min(2, numChannels)));
    juce::dsp::ProcessContextReplacing<float> ctx(stereoBlock);
    convolution.process(ctx);

    // 4. Wet Tone Shaping (Low-Cut HPF, High-Cut LPF), Stereo Width, Trim & Dry/Wet Mix
    const float mix = juce::jlimit(0.0f, 1.0f, mixPercent.load(std::memory_order_relaxed) * 0.01f);
    const float dryGain = 1.0f - mix;
    const float wetTrim = juce::Decibels::decibelsToGain(gainDb.load(std::memory_order_relaxed)) * mix;
    const float width = juce::jlimit(0.0f, 2.0f, widthPct.load(std::memory_order_relaxed) * 0.01f);

    const float hpHz = juce::jlimit(20.0f, 1000.0f, lowCutHz.load(std::memory_order_relaxed));
    const float lpHz = juce::jlimit(1200.0f, 20000.0f, highCutHz.load(std::memory_order_relaxed));
    const float hpR = std::exp(-juce::MathConstants<float>::twoPi * hpHz / static_cast<float>(currentSr));
    const float lpAlpha = 1.0f - std::exp(-juce::MathConstants<float>::twoPi * lpHz / static_cast<float>(currentSr));

    auto* outL = buffer.getWritePointer(0);
    auto* outR = numChannels > 1 ? buffer.getWritePointer(1) : nullptr;
    const auto* dryL = dryBuffer.getReadPointer(0);
    const auto* dryR = dryBuffer.getReadPointer(1);

    float peakWet = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        float wL = outL[i];
        float wR = outR ? outR[i] : wL;

        // 1-pole High-Pass (Low Cut)
        float hpL = hpR * (hpStateL + wL - hpPrevInL);
        hpPrevInL = wL;
        hpStateL = hpL;

        float hpR_out = hpR * (hpStateR + wR - hpPrevInR);
        hpPrevInR = wR;
        hpStateR = hpR_out;

        // 1-pole Low-Pass (High Cut)
        lpStateL += lpAlpha * (hpL - lpStateL);
        lpStateR += lpAlpha * (hpR_out - lpStateR);

        // Stereo Width (Mid / Side)
        const float mid = 0.5f * (lpStateL + lpStateR);
        const float side = 0.5f * (lpStateL - lpStateR) * width;
        const float shapedL = mid + side;
        const float shapedR = mid - side;

        peakWet = std::max(peakWet, std::max(std::abs(shapedL), std::abs(shapedR)));

        outL[i] = dryL[i] * dryGain + shapedL * wetTrim;
        if (outR)
            outR[i] = dryR[i] * dryGain + shapedR * wetTrim;
    }

    const float prevMeter = currentTelemetryMeter.load(std::memory_order_relaxed);
    currentTelemetryMeter.store(std::max(peakWet * mix, prevMeter * 0.85f), std::memory_order_relaxed);
}

// ─────────────────────────────────────────────────────────────────────────────
//  26. MIDI Arpeggiator (Tempo-Synced Real-Time Pattern Sequencer)
// ─────────────────────────────────────────────────────────────────────────────
RackMidiArpeggiator::RackMidiArpeggiator()
{
    reset();
}

void RackMidiArpeggiator::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSr = sampleRate > 0.0 ? sampleRate : 44100.0;
    reset();
}

void RackMidiArpeggiator::reset()
{
    heldVelocities.fill(0);
    asPlayedCount = 0;
    activePlayingCount = 0;
    latchResetOnNextNote = false;
    stepSampleAccum = 0.0;
    gateRemainingSamples = 0.0;
    arpStepIndex = 0;
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
}

std::vector<EffectParamInfo> RackMidiArpeggiator::getParameterInfos() const
{
    return {
        { "rate", "Rate", 0.0f, 8.0f, 6.0f, "", true,
          { "1/1", "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32" } },
        { "pattern", "Pattern", 0.0f, 6.0f, 0.0f, "", true,
          { "Up", "Down", "Up/Down", "Down/Up", "Random", "As Played", "Chord Pulse" } },
        { "octaves", "Octaves", 1.0f, 4.0f, 2.0f, "", true, {} },
        { "gate", "Gate", 10.0f, 100.0f, 65.0f, "%", false, {} },
        { "swing", "Swing", 0.0f, 65.0f, 0.0f, "%", false, {} },
        { "latch", "Latch", 0.0f, 1.0f, 0.0f, "", true, { "Off", "On" } },
        { "velMode", "Velocity", 0.0f, 2.0f, 0.0f, "", true, { "Input Vel", "Fixed 100", "Accent 1-4" } }
    };
}

void RackMidiArpeggiator::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "rate") rateIdx.store(juce::jlimit(0.0f, 8.0f, value), std::memory_order_relaxed);
    else if (paramId == "pattern") patternIdx.store(juce::jlimit(0.0f, 6.0f, value), std::memory_order_relaxed);
    else if (paramId == "octaves") octavesVal.store(juce::jlimit(1.0f, 4.0f, value), std::memory_order_relaxed);
    else if (paramId == "gate") gatePct.store(juce::jlimit(10.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "swing") swingPct.store(juce::jlimit(0.0f, 65.0f, value), std::memory_order_relaxed);
    else if (paramId == "latch") latchMode.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
    else if (paramId == "velMode") velModeIdx.store(juce::jlimit(0.0f, 2.0f, value), std::memory_order_relaxed);
}

float RackMidiArpeggiator::getParameter(const juce::String& paramId) const
{
    if (paramId == "rate") return rateIdx.load(std::memory_order_relaxed);
    if (paramId == "pattern") return patternIdx.load(std::memory_order_relaxed);
    if (paramId == "octaves") return octavesVal.load(std::memory_order_relaxed);
    if (paramId == "gate") return gatePct.load(std::memory_order_relaxed);
    if (paramId == "swing") return swingPct.load(std::memory_order_relaxed);
    if (paramId == "latch") return latchMode.load(std::memory_order_relaxed);
    if (paramId == "velMode") return velModeIdx.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackMidiArpeggiator::getPresetNames() const
{
    return {
        "Classic Up 1/16",
        "Trance Gate Up/Down",
        "Synthwave 1/8 Bass",
        "Ambient 3-Octave Drift",
        "Latched Chord Pulse",
        "Random Glitch 1/32"
    };
}

void RackMidiArpeggiator::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: setParameter("rate", 6.0f); setParameter("pattern", 0.0f); setParameter("octaves", 2.0f); setParameter("gate", 65.0f); setParameter("swing", 0.0f);  setParameter("latch", 0.0f); setParameter("velMode", 0.0f); break;
        case 1: setParameter("rate", 6.0f); setParameter("pattern", 2.0f); setParameter("octaves", 2.0f); setParameter("gate", 45.0f); setParameter("swing", 0.0f);  setParameter("latch", 0.0f); setParameter("velMode", 2.0f); break;
        case 2: setParameter("rate", 4.0f); setParameter("pattern", 0.0f); setParameter("octaves", 1.0f); setParameter("gate", 80.0f); setParameter("swing", 12.0f); setParameter("latch", 0.0f); setParameter("velMode", 2.0f); break;
        case 3: setParameter("rate", 5.0f); setParameter("pattern", 3.0f); setParameter("octaves", 3.0f); setParameter("gate", 92.0f); setParameter("swing", 0.0f);  setParameter("latch", 1.0f); setParameter("velMode", 0.0f); break;
        case 4: setParameter("rate", 6.0f); setParameter("pattern", 6.0f); setParameter("octaves", 1.0f); setParameter("gate", 55.0f); setParameter("swing", 18.0f); setParameter("latch", 1.0f); setParameter("velMode", 2.0f); break;
        case 5: setParameter("rate", 8.0f); setParameter("pattern", 4.0f); setParameter("octaves", 4.0f); setParameter("gate", 40.0f); setParameter("swing", 0.0f);  setParameter("latch", 0.0f); setParameter("velMode", 1.0f); break;
        default: break;
    }
}

void RackMidiArpeggiator::addHeldNote(int note, uint8_t vel, int channel)
{
    if (note < 0 || note >= 128)
        return;

    const bool latch = latchMode.load(std::memory_order_relaxed) >= 0.5f;
    if (latch && latchResetOnNextNote)
    {
        heldVelocities.fill(0);
        asPlayedCount = 0;
        latchResetOnNextNote = false;
    }

    heldChannel = juce::jlimit(1, 16, channel);
    const bool alreadyHeld = heldVelocities[static_cast<size_t>(note)] > 0;
    heldVelocities[static_cast<size_t>(note)] = std::max<uint8_t>(1, vel);

    if (!alreadyHeld && asPlayedCount < kMaxPoolNotes)
        asPlayedNotes[static_cast<size_t>(asPlayedCount++)] = static_cast<int8_t>(note);
}

void RackMidiArpeggiator::removeHeldNote(int note)
{
    if (note < 0 || note >= 128)
        return;

    const bool latch = latchMode.load(std::memory_order_relaxed) >= 0.5f;
    if (latch)
    {
        // In Latch mode, keep notes sounding; mark to replace pool on next fresh key press
        latchResetOnNextNote = true;
        return;
    }

    heldVelocities[static_cast<size_t>(note)] = 0;
    for (int i = 0; i < asPlayedCount; ++i)
    {
        if (asPlayedNotes[static_cast<size_t>(i)] == note)
        {
            for (int j = i; j < asPlayedCount - 1; ++j)
                asPlayedNotes[static_cast<size_t>(j)] = asPlayedNotes[static_cast<size_t>(j + 1)];
            --asPlayedCount;
            break;
        }
    }
}

void RackMidiArpeggiator::emitActiveNoteOffs(juce::MidiBuffer& out, int samplePos)
{
    for (int i = 0; i < activePlayingCount; ++i)
        out.addEvent(juce::MidiMessage::noteOff(activePlayingChannel, activePlayingNotes[static_cast<size_t>(i)]), samplePos);
    activePlayingCount = 0;
}

int RackMidiArpeggiator::buildSequence(std::array<int8_t, 128>& outNotes) const
{
    const int pat = juce::jlimit(0, 6, static_cast<int>(patternIdx.load(std::memory_order_relaxed) + 0.5f));
    const int octs = juce::jlimit(1, 4, static_cast<int>(octavesVal.load(std::memory_order_relaxed) + 0.5f));

    std::array<int8_t, kMaxPoolNotes> baseNotes {};
    int baseCount = 0;
    if (pat == 5) // As Played
    {
        for (int i = 0; i < asPlayedCount && baseCount < kMaxPoolNotes; ++i)
        {
            const int n = asPlayedNotes[static_cast<size_t>(i)];
            if (heldVelocities[static_cast<size_t>(n)] > 0)
                baseNotes[static_cast<size_t>(baseCount++)] = static_cast<int8_t>(n);
        }
    }
    else
    {
        for (int n = 0; n < 128 && baseCount < kMaxPoolNotes; ++n)
        {
            if (heldVelocities[static_cast<size_t>(n)] > 0)
                baseNotes[static_cast<size_t>(baseCount++)] = static_cast<int8_t>(n);
        }
    }

    if (baseCount == 0)
        return 0;

    int seqCount = 0;
    auto pushNote = [&](int n) {
        if (seqCount < 128)
            outNotes[static_cast<size_t>(seqCount++)] = static_cast<int8_t>(juce::jlimit(0, 127, n));
    };

    if (pat == 0 || pat == 4 || pat == 5 || pat == 6) // Up, Random, AsPlayed, Chord
    {
        for (int o = 0; o < octs; ++o)
            for (int i = 0; i < baseCount; ++i)
                pushNote(baseNotes[static_cast<size_t>(i)] + o * 12);
    }
    else if (pat == 1) // Down
    {
        for (int o = octs - 1; o >= 0; --o)
            for (int i = baseCount - 1; i >= 0; --i)
                pushNote(baseNotes[static_cast<size_t>(i)] + o * 12);
    }
    else if (pat == 2) // Up/Down
    {
        for (int o = 0; o < octs; ++o)
            for (int i = 0; i < baseCount; ++i)
                pushNote(baseNotes[static_cast<size_t>(i)] + o * 12);
        const int upLen = seqCount;
        for (int i = upLen - 2; i >= 1; --i)
            pushNote(outNotes[static_cast<size_t>(i)]);
    }
    else if (pat == 3) // Down/Up
    {
        for (int o = octs - 1; o >= 0; --o)
            for (int i = baseCount - 1; i >= 0; --i)
                pushNote(baseNotes[static_cast<size_t>(i)] + o * 12);
        const int dnLen = seqCount;
        for (int i = dnLen - 2; i >= 1; --i)
            pushNote(outNotes[static_cast<size_t>(i)]);
    }

    return seqCount;
}

void RackMidiArpeggiator::processMidiBlock(juce::MidiBuffer& midiMessages,
                                           int numSamples,
                                           double sampleRate,
                                           double hostBpm,
                                           bool /*hostPlaying*/)
{
    const double sr = sampleRate > 0.0 ? sampleRate : (currentSr > 0.0 ? currentSr : 44100.0);
    const bool bypassed = getBypassed();
    const bool wasEmpty = (asPlayedCount == 0);

    juce::MidiBuffer out;
    for (const auto metadata : midiMessages)
    {
        const auto msg = metadata.getMessage();
        const int pos = metadata.samplePosition;

        if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            heldVelocities.fill(0);
            asPlayedCount = 0;
            emitActiveNoteOffs(out, pos);
            out.addEvent(msg, pos);
            continue;
        }

        if (bypassed)
        {
            if (activePlayingCount > 0)
                emitActiveNoteOffs(out, pos);
            out.addEvent(msg, pos);
            continue;
        }

        if (msg.isNoteOn())
        {
            const uint8_t v = static_cast<uint8_t>(juce::jlimit(1, 127, static_cast<int>(msg.getVelocity())));
            addHeldNote(msg.getNoteNumber(), v, msg.getChannel());
        }
        else if (msg.isNoteOff())
        {
            removeHeldNote(msg.getNoteNumber());
        }
        else
        {
            out.addEvent(msg, pos);
        }
    }

    if (bypassed)
    {
        midiMessages.swapWith(out);
        currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
        return;
    }

    std::array<int8_t, 128> seqNotes {};
    const int seqLen = buildSequence(seqNotes);

    if (seqLen == 0)
    {
        emitActiveNoteOffs(out, 0);
        stepSampleAccum = 0.0;
        gateRemainingSamples = 0.0;
        arpStepIndex = 0;
        midiMessages.swapWith(out);
        float m = currentTelemetryMeter.load(std::memory_order_relaxed);
        currentTelemetryMeter.store(m * 0.85f, std::memory_order_relaxed);
        return;
    }

    if (numSamples <= 0)
    {
        // Triggered from UI keyboard click; processBlock will clock the arp immediately
        if (wasEmpty)
        {
            stepSampleAccum = 1e9;
            arpStepIndex = 0;
        }
        midiMessages.swapWith(out);
        return;
    }

    static constexpr double kRateBeats[9] = {
        4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125
    };
    const int rIdx = juce::jlimit(0, 8, static_cast<int>(rateIdx.load(std::memory_order_relaxed) + 0.5f));
    const double bpm = hostBpm > 20.0 ? hostBpm : 120.0;
    const double baseStepSamples = std::max(64.0, (60.0 / bpm) * kRateBeats[rIdx] * sr);
    const double swingRatio = juce::jlimit(0.0, 0.65, static_cast<double>(swingPct.load(std::memory_order_relaxed)) * 0.01);
    const double gateRatio = juce::jlimit(0.10, 1.0, static_cast<double>(gatePct.load(std::memory_order_relaxed)) * 0.01);
    const int pat = juce::jlimit(0, 6, static_cast<int>(patternIdx.load(std::memory_order_relaxed) + 0.5f));
    const int velMode = juce::jlimit(0, 2, static_cast<int>(velModeIdx.load(std::memory_order_relaxed) + 0.5f));

    if (wasEmpty)
    {
        stepSampleAccum = baseStepSamples;
        arpStepIndex = 0;
    }

    int cursor = 0;
    while (cursor < numSamples)
    {
        // Handle Gate-Off if it lands inside this block
        if (activePlayingCount > 0 && gateRemainingSamples > 0.0)
        {
            const int remBlock = numSamples - cursor;
            if (gateRemainingSamples <= static_cast<double>(remBlock))
            {
                const int offPos = juce::jlimit(0, numSamples - 1, cursor + static_cast<int>(gateRemainingSamples));
                emitActiveNoteOffs(out, offPos);
                gateRemainingSamples = 0.0;
            }
        }

        const bool isOddStep = (arpStepIndex & 1) != 0;
        const double curStepDur = baseStepSamples * (isOddStep ? (1.0 - swingRatio * 0.5) : (1.0 + swingRatio * 0.5));
        const double samplesToNextStep = curStepDur - stepSampleAccum;
        const int remBlock = numSamples - cursor;

        if (samplesToNextStep <= static_cast<double>(remBlock))
        {
            const int trigPos = juce::jlimit(0, numSamples - 1, cursor + std::max(0, static_cast<int>(samplesToNextStep)));
            if (activePlayingCount > 0)
            {
                emitActiveNoteOffs(out, trigPos);
                gateRemainingSamples = 0.0;
            }

            // Determine note(s) and velocity for this step
            const int stepMod = arpStepIndex % seqLen;
            int outVelInt = 100;
            if (velMode == 0)
            {
                const int baseN = seqNotes[static_cast<size_t>(stepMod)] % 12;
                uint8_t foundVel = 0;
                for (int n = 0; n < 128; ++n)
                {
                    if (heldVelocities[static_cast<size_t>(n)] > 0 && (n % 12) == baseN)
                    {
                        foundVel = heldVelocities[static_cast<size_t>(n)];
                        break;
                    }
                }
                outVelInt = foundVel > 0 ? static_cast<int>(foundVel) : 96;
            }
            else if (velMode == 2)
            {
                outVelInt = ((arpStepIndex & 3) == 0) ? 120 : 82;
            }

            const float outVel = juce::jlimit(0.05f, 1.0f, static_cast<float>(outVelInt) / 127.0f);
            activePlayingChannel = heldChannel;
            activePlayingCount = 0;

            if (pat == 6) // Chord Pulse: trigger all held notes at once
            {
                for (int n = 0; n < 128 && activePlayingCount < kMaxPoolNotes; ++n)
                {
                    if (heldVelocities[static_cast<size_t>(n)] > 0)
                    {
                        activePlayingNotes[static_cast<size_t>(activePlayingCount++)] = static_cast<int8_t>(n);
                        out.addEvent(juce::MidiMessage::noteOn(activePlayingChannel, n, outVel), trigPos);
                    }
                }
            }
            else
            {
                int pickIdx = stepMod;
                if (pat == 4) // Random
                {
                    rngState = rngState * 1664525u + 1013904223u;
                    pickIdx = static_cast<int>((rngState >> 16) % static_cast<uint32_t>(seqLen));
                }
                const int chosenNote = seqNotes[static_cast<size_t>(pickIdx)];
                activePlayingNotes[0] = static_cast<int8_t>(chosenNote);
                activePlayingCount = 1;
                out.addEvent(juce::MidiMessage::noteOn(activePlayingChannel, chosenNote, outVel), trigPos);
            }

            ++arpStepIndex;
            stepSampleAccum = 0.0;
            gateRemainingSamples = std::max(32.0, curStepDur * gateRatio);
            currentTelemetryMeter.store(1.0f, std::memory_order_relaxed);

            cursor = trigPos + 1;
        }
        else
        {
            stepSampleAccum += static_cast<double>(remBlock);
            if (gateRemainingSamples > 0.0)
                gateRemainingSamples = std::max(0.0, gateRemainingSamples - static_cast<double>(remBlock));
            break;
        }
    }

    if (activePlayingCount == 0)
    {
        float m = currentTelemetryMeter.load(std::memory_order_relaxed);
        currentTelemetryMeter.store(m * 0.88f, std::memory_order_relaxed);
    }

    midiMessages.swapWith(out);
}

// ─────────────────────────────────────────────────────────────────────────────
//  26. Procedural DSP SFX & Foley Generator (MIDI-Controlled)
// ─────────────────────────────────────────────────────────────────────────────
void RackSfxGenerator::SvfState::process(float x, float cutoffHz, float q, double sr,
                                         float& outLp, float& outBp, float& outHp)
{
    const float safeSr = static_cast<float>(std::max(8000.0, sr));
    const float clampedFc = juce::jlimit(20.0f, safeSr * 0.44f, cutoffHz);
    const float clampedQ = juce::jlimit(0.5f, 18.0f, q);
    const float g = std::tan(juce::MathConstants<float>::pi * clampedFc / safeSr);
    const float k = 1.0f / clampedQ;
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;
    const float v3 = x - ic2eq;
    const float v1 = a1 * ic1eq + a2 * v3;
    const float v2 = ic2eq + a2 * ic1eq + a3 * v3;
    ic1eq = 2.0f * v1 - ic1eq;
    ic2eq = 2.0f * v2 - ic2eq;
    outLp = v2;
    outBp = v1;
    outHp = x - k * v1 - v2;
}

RackSfxGenerator::RackSfxGenerator()
{
    reset();
}

void RackSfxGenerator::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = std::max(8000.0, sampleRate);
    reset();
}

void RackSfxGenerator::reset()
{
    for (auto& v : voices)
        v = OneShotVoice {};
    nextVoiceIdx = 0;

    windSvfL.reset();
    windSvfR.reset();
    rainBedSvfL.reset();
    rainBedSvfR.reset();
    rainDropSvf.reset();
    fireLowSvf.reset();
    firePopSvf.reset();
    oceanSvfL.reset();
    oceanSvfR.reset();

    brownL = brownR = 0.0f;
    pinkL = pinkR = 0.0f;
    lfoPhase1 = 0.0f;
    lfoPhase2 = 0.25f;
    dropEnvL = dropEnvR = 0.0f;
    popEnvL = popEnvR = 0.0f;
    gateEnv = 0.0f;

    heldNotesCount.store(0, std::memory_order_relaxed);
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);

    const juce::SpinLock::ScopedLockType sl(triggerLock);
    pendingTriggerCount = 0;
}

float RackSfxGenerator::nextRandBipolar()
{
    uint32_t x = rngState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState = (x != 0u) ? x : 0x9E3779B9u;
    return static_cast<float>(static_cast<int32_t>(rngState)) * (1.0f / 2147483648.0f);
}

float RackSfxGenerator::nextRandUnipolar()
{
    return nextRandBipolar() * 0.5f + 0.5f;
}

void RackSfxGenerator::triggerOneShot(int engine, int surface, int midiNote, float velocity)
{
    OneShotVoice& v = voices[static_cast<size_t>(nextVoiceIdx)];
    nextVoiceIdx = (nextVoiceIdx + 1) % kMaxOneShotVoices;

    v = OneShotVoice {};
    v.active = true;
    v.engineType = engine;
    v.surfaceType = surface;
    v.ageSec = 0.0f;
    v.velocity = juce::jlimit(0.05f, 1.0f, velocity);
    v.randSeed = nextRandUnipolar();
    v.pan = nextRandBipolar() * juce::jlimit(0.0f, 1.0f, spacePct.load(std::memory_order_relaxed) * 0.01f) * 0.7f;

    const float notePitch = std::pow(2.0f, (static_cast<float>(midiNote) - 60.0f) / 12.0f);
    const float jitter = 0.90f + v.randSeed * 0.20f;
    v.pitchScale = juce::jlimit(0.25f, 4.0f, notePitch * jitter);

    const float baseDecaySec = juce::jlimit(0.05f, 4.0f, decayMs.load(std::memory_order_relaxed) * 0.001f);
    if (engine == 0) // Footsteps
        v.durationSec = juce::jlimit(0.08f, 1.2f, baseDecaySec * (0.45f + 0.20f * v.randSeed));
    else if (engine == 3) // Thunder
        v.durationSec = juce::jlimit(0.8f, 6.0f, baseDecaySec * (2.2f + 0.8f * v.randSeed));
    else if (engine == 6) // Whoosh
        v.durationSec = juce::jlimit(0.15f, 4.0f, baseDecaySec * 1.15f);
    else if (engine == 8) // Heartbeat
        v.durationSec = juce::jlimit(0.45f, 1.5f, baseDecaySec * 0.9f);
    else if (engine == 9) // Explosion
        v.durationSec = juce::jlimit(0.7f, 6.0f, baseDecaySec * (2.0f + 0.7f * v.randSeed));
    else if (engine == 10) // Gunshot
        v.durationSec = juce::jlimit(0.25f, 2.5f, baseDecaySec * 0.85f);
    else if (engine == 11) // Laser / Sci-Fi
        v.durationSec = juce::jlimit(0.12f, 2.0f, baseDecaySec * 0.7f);
    else if (engine == 14) // Door Slam / Impact
        v.durationSec = juce::jlimit(0.2f, 2.0f, baseDecaySec * 0.75f);
    else
        v.durationSec = baseDecaySec;
}

std::vector<EffectParamInfo> RackSfxGenerator::getParameterInfos() const
{
    return {
        { "engine", "SFX Engine", 0.0f, 15.0f, 0.0f, "", true,
          { "Footsteps", "Wind", "Rain", "Thunder", "Fire Crackle", "Ocean Surf", "Whoosh",
            "Water Stream", "Heartbeat", "Explosion", "Gunshot", "Laser / Sci-Fi",
            "Siren / Alarm", "Vinyl / Static", "Door Slam", "Crickets / Night" } },
        { "surface", "Surface", 0.0f, 4.0f, 0.0f, "", true,
          { "Gravel", "Wood", "Snow", "Grass", "Metal" } },
        { "intensity", "Intensity", 0.0f, 100.0f, 75.0f, "%" },
        { "tone", "Tone", 0.0f, 100.0f, 50.0f, "%" },
        { "space", "Space", 0.0f, 100.0f, 35.0f, "%" },
        { "decay", "Decay", 50.0f, 4000.0f, 450.0f, " ms" },
        { "triggerMode", "Trigger", 0.0f, 1.0f, 0.0f, "", true,
          { "MIDI Gate/Hit", "Continuous" } },
        { "level", "Level", 0.0f, 100.0f, 75.0f, "%" },
        { "mix", "Mix", 0.0f, 100.0f, 100.0f, "%" }
    };
}

void RackSfxGenerator::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "engine")           engineIdx.store(juce::jlimit(0.0f, 15.0f, value), std::memory_order_relaxed);
    else if (paramId == "surface")     surfaceIdx.store(juce::jlimit(0.0f, 4.0f, value), std::memory_order_relaxed);
    else if (paramId == "intensity")   intensityPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "tone")        tonePct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "space")       spacePct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "decay")       decayMs.store(juce::jlimit(50.0f, 4000.0f, value), std::memory_order_relaxed);
    else if (paramId == "triggerMode") triggerModeIdx.store(juce::jlimit(0.0f, 1.0f, value), std::memory_order_relaxed);
    else if (paramId == "level")       levelPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix")         mixPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
}

float RackSfxGenerator::getParameter(const juce::String& paramId) const
{
    if (paramId == "engine")           return engineIdx.load(std::memory_order_relaxed);
    if (paramId == "surface")          return surfaceIdx.load(std::memory_order_relaxed);
    if (paramId == "intensity")        return intensityPct.load(std::memory_order_relaxed);
    if (paramId == "tone")             return tonePct.load(std::memory_order_relaxed);
    if (paramId == "space")            return spacePct.load(std::memory_order_relaxed);
    if (paramId == "decay")            return decayMs.load(std::memory_order_relaxed);
    if (paramId == "triggerMode")      return triggerModeIdx.load(std::memory_order_relaxed);
    if (paramId == "level")            return levelPct.load(std::memory_order_relaxed);
    if (paramId == "mix")              return mixPct.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackSfxGenerator::getPresetNames() const
{
    return {
        "Footsteps - Gravel Walk",
        "Footsteps - Wood Floor",
        "Footsteps - Snow Crunch",
        "Footsteps - Grass Step",
        "Footsteps - Metal Grate",
        "Wind - Howling Gale",
        "Wind - Soft Breeze",
        "Rain - Steady Drizzle",
        "Rain - Heavy Downpour",
        "Thunder - Distant Roll",
        "Thunder - Close Crack",
        "Fire - Campfire Crackle",
        "Fire - Roaring Hearth",
        "Ocean - Rolling Surf",
        "Ocean - Stormy Waves",
        "Whoosh - Cinematic Sweep",
        "Whoosh - Fast Whip",
        "Water - Forest Brook",
        "Water - Cave Drip Stream",
        "Heartbeat - Deep Pulse",
        "Explosion - Massive Boom",
        "Explosion - Small Blast",
        "Gunshot - Pistol Crack",
        "Gunshot - Cannon Thump",
        "Laser - Sci-Fi Zap",
        "Siren - Emergency Sweep",
        "Static - Dusty Vinyl",
        "Impact - Heavy Door Slam",
        "Crickets - Summer Night"
    };
}

void RackSfxGenerator::loadPreset(int presetIndex)
{
    auto set = [&](float eng, float surf, float inten, float tone, float space,
                   float dec, float trig, float lvl) {
        engineIdx.store(eng, std::memory_order_relaxed);
        surfaceIdx.store(surf, std::memory_order_relaxed);
        intensityPct.store(inten, std::memory_order_relaxed);
        tonePct.store(tone, std::memory_order_relaxed);
        spacePct.store(space, std::memory_order_relaxed);
        decayMs.store(dec, std::memory_order_relaxed);
        triggerModeIdx.store(trig, std::memory_order_relaxed);
        levelPct.store(lvl, std::memory_order_relaxed);
        mixPct.store(100.0f, std::memory_order_relaxed);
    };

    switch (presetIndex)
    {
        case 0:  set(0,  0, 80, 52, 30,  360, 0, 85); break; // Footsteps - Gravel
        case 1:  set(0,  1, 75, 42, 22,  260, 0, 88); break; // Footsteps - Wood
        case 2:  set(0,  2, 82, 58, 28,  480, 0, 82); break; // Footsteps - Snow
        case 3:  set(0,  3, 72, 48, 35,  380, 0, 82); break; // Footsteps - Grass
        case 4:  set(0,  4, 88, 70, 40,  420, 0, 80); break; // Footsteps - Metal
        case 5:  set(1,  0, 85, 58, 75,  900, 1, 72); break; // Wind - Howling Gale
        case 6:  set(1,  0, 45, 38, 65, 1100, 1, 68); break; // Wind - Soft Breeze
        case 7:  set(2,  1, 55, 48, 70,  600, 1, 72); break; // Rain - Steady Drizzle
        case 8:  set(2,  4, 92, 68, 85,  600, 1, 76); break; // Rain - Heavy Downpour
        case 9:  set(3,  0, 90, 34, 80, 2200, 0, 92); break; // Thunder - Distant Roll
        case 10: set(3,  0, 98, 68, 75, 1400, 0, 95); break; // Thunder - Close Crack
        case 11: set(4,  0, 68, 55, 45,  500, 1, 78); break; // Fire - Campfire Crackle
        case 12: set(4,  0, 94, 42, 60,  650, 1, 84); break; // Fire - Roaring Hearth
        case 13: set(5,  0, 72, 40, 85, 1400, 1, 74); break; // Ocean - Rolling Surf
        case 14: set(5,  0, 95, 58, 92, 1600, 1, 80); break; // Ocean - Stormy Waves
        case 15: set(6,  0, 85, 55, 70,  950, 0, 84); break; // Whoosh - Cinematic Sweep
        case 16: set(6,  0, 95, 78, 55,  260, 0, 86); break; // Whoosh - Fast Whip
        case 17: set(7,  0, 68, 58, 72,  700, 1, 76); break; // Water - Forest Brook
        case 18: set(7,  0, 42, 72, 85,  900, 1, 74); break; // Water - Cave Drip Stream
        case 19: set(8,  0, 85, 35, 25,  680, 0, 92); break; // Heartbeat - Deep Pulse
        case 20: set(9,  0, 98, 42, 85, 2400, 0, 92); break; // Explosion - Massive Boom
        case 21: set(9,  0, 80, 62, 55,  950, 0, 88); break; // Explosion - Small Blast
        case 22: set(10, 0, 92, 66, 55,  520, 0, 90); break; // Gunshot - Pistol Crack
        case 23: set(10, 0, 96, 30, 72, 1200, 0, 92); break; // Gunshot - Cannon Thump
        case 24: set(11, 0, 88, 62, 45,  320, 0, 82); break; // Laser - Sci-Fi Zap
        case 25: set(12, 0, 80, 52, 65,  500, 0, 72); break; // Siren - Emergency Sweep
        case 26: set(13, 0, 62, 48, 50,  500, 1, 78); break; // Static - Dusty Vinyl
        case 27: set(14, 1, 90, 44, 40,  560, 0, 90); break; // Impact - Heavy Door Slam
        case 28: set(15, 0, 74, 60, 80,  700, 1, 70); break; // Crickets - Summer Night
        default: break;
    }
}

void RackSfxGenerator::processMidiBlock(juce::MidiBuffer& midiMessages,
                                        int /*numSamples*/,
                                        double /*sampleRate*/)
{
    int held = heldNotesCount.load(std::memory_order_relaxed);
    const int eng = juce::jlimit(0, 15, static_cast<int>(std::round(engineIdx.load(std::memory_order_relaxed))));
    const bool isOneShotEngine = (eng == 0 || eng == 3 || eng == 6 || eng == 8
                                  || eng == 9 || eng == 10 || eng == 11 || eng == 14);

    for (const auto meta : midiMessages)
    {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn())
        {
            const int note = msg.getNoteNumber();
            const float vel = juce::jlimit(0.05f, 1.0f, static_cast<float>(msg.getVelocity()) / 127.0f);
            ++held;
            lastMidiNote.store(note, std::memory_order_relaxed);
            lastVelocity.store(vel, std::memory_order_relaxed);

            if (isOneShotEngine && triggerLock.tryEnter())
            {
                if (pendingTriggerCount < kMaxPendingTriggers)
                    pendingTriggers[static_cast<size_t>(pendingTriggerCount++)] = { note, vel };
                triggerLock.exit();
            }
        }
        else if (msg.isNoteOff())
        {
            held = std::max(0, held - 1);
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            held = 0;
        }
        else if (msg.isController() && msg.getControllerNumber() == 1) // Mod wheel
        {
            modWheel.store(static_cast<float>(msg.getControllerValue()) / 127.0f, std::memory_order_relaxed);
        }
    }

    heldNotesCount.store(held, std::memory_order_relaxed);
}

void RackSfxGenerator::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed))
    {
        float m = currentTelemetryMeter.load(std::memory_order_relaxed);
        currentTelemetryMeter.store(m * 0.85f, std::memory_order_relaxed);
        return;
    }

    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    const int eng = juce::jlimit(0, 15, static_cast<int>(std::round(engineIdx.load(std::memory_order_relaxed))));
    const int surf = juce::jlimit(0, 4, static_cast<int>(std::round(surfaceIdx.load(std::memory_order_relaxed))));
    const float intenParam = juce::jlimit(0.0f, 1.0f, intensityPct.load(std::memory_order_relaxed) * 0.01f);
    const float tone = juce::jlimit(0.0f, 1.0f, tonePct.load(std::memory_order_relaxed) * 0.01f);
    const float space = juce::jlimit(0.0f, 1.0f, spacePct.load(std::memory_order_relaxed) * 0.01f);
    const bool continuousMode = (triggerModeIdx.load(std::memory_order_relaxed) >= 0.5f);
    const float outGain = juce::jlimit(0.0f, 1.5f, levelPct.load(std::memory_order_relaxed) * 0.012f);
    const float mix = juce::jlimit(0.0f, 1.0f, mixPct.load(std::memory_order_relaxed) * 0.01f);
    const float mod = modWheel.load(std::memory_order_relaxed);
    const float vel = lastVelocity.load(std::memory_order_relaxed);
    const int midiNote = lastMidiNote.load(std::memory_order_relaxed);
    const float noteShift = juce::jlimit(0.35f, 3.0f, std::pow(2.0f, (static_cast<float>(midiNote) - 60.0f) / 18.0f));
    const float dt = 1.0f / static_cast<float>(std::max(8000.0, currentSampleRate));

    // Drain queued MIDI one-shot triggers
    if (triggerLock.tryEnter())
    {
        for (int i = 0; i < pendingTriggerCount; ++i)
        {
            const auto& t = pendingTriggers[static_cast<size_t>(i)];
            triggerOneShot(eng, surf, t.note, t.velocity);
        }
        pendingTriggerCount = 0;
        triggerLock.exit();
    }

    const bool ambientEngine = (eng == 1 || eng == 2 || eng == 4 || eng == 5
                                || eng == 7 || eng == 12 || eng == 13 || eng == 15);
    const float targetGate = (ambientEngine && (continuousMode || heldNotesCount.load(std::memory_order_relaxed) > 0)) ? 1.0f : 0.0f;
    const float gateAtk = std::exp(-dt / 0.08f);
    const float gateRel = std::exp(-dt / juce::jlimit(0.06f, 2.5f, decayMs.load(std::memory_order_relaxed) * 0.001f));
    const float effectiveInten = juce::jlimit(0.05f, 1.25f, intenParam * (0.65f + 0.35f * vel) + mod * 0.35f);

    float* chL = buffer.getWritePointer(0);
    float* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;
    float peak = 0.0f;

    for (int s = 0; s < numSamples; ++s)
    {
        const float wL = nextRandBipolar();
        const float wR = nextRandBipolar();

        // Smooth noise colours
        brownL = (brownL + 0.035f * wL) * 0.992f;
        brownR = (brownR + 0.035f * wR) * 0.992f;
        pinkL = 0.85f * pinkL + 0.15f * wL;
        pinkR = 0.85f * pinkR + 0.15f * wR;

        // Ambient gate
        const float coeff = (targetGate > gateEnv) ? gateAtk : gateRel;
        gateEnv = coeff * gateEnv + (1.0f - coeff) * targetGate;

        float genL = 0.0f;
        float genR = 0.0f;

        // 1. Ambient / Continuous DSP engines
        if (gateEnv > 0.0005f)
        {
            if (eng == 1) // Wind
            {
                lfoPhase1 += (0.09f + 0.22f * effectiveInten) * dt;
                lfoPhase2 += (0.04f + 0.11f * effectiveInten) * dt;
                if (lfoPhase1 >= 1.0f) lfoPhase1 -= 1.0f;
                if (lfoPhase2 >= 1.0f) lfoPhase2 -= 1.0f;

                const float gust1 = 0.5f + 0.5f * std::sin(juce::MathConstants<float>::twoPi * lfoPhase1);
                const float gust2 = 0.5f + 0.5f * std::sin(juce::MathConstants<float>::twoPi * lfoPhase2);
                const float fcL = (180.0f + 950.0f * tone * (0.45f + 0.85f * gust1)) * noteShift;
                const float fcR = (195.0f + 980.0f * tone * (0.45f + 0.85f * gust2)) * noteShift;
                const float q = 1.6f + 4.2f * effectiveInten;

                float lpL, bpL, hpL, lpR, bpR, hpR;
                windSvfL.process(pinkL * 0.9f, fcL, q, currentSampleRate, lpL, bpL, hpL);
                windSvfR.process(pinkR * 0.9f, fcR, q, currentSampleRate, lpR, bpR, hpR);
                const float ampL = (0.35f + 0.75f * gust1) * gateEnv * effectiveInten;
                const float ampR = (0.35f + 0.75f * gust2) * gateEnv * effectiveInten;
                genL += (bpL * 1.15f + lpL * 0.4f) * ampL;
                genR += (bpR * 1.15f + lpR * 0.4f) * ampR;
            }
            else if (eng == 2) // Rain
            {
                const float bedFc = (700.0f + 3600.0f * tone) * juce::jlimit(0.5f, 2.0f, noteShift);
                float lpL, bpL, hpL, lpR, bpR, hpR;
                rainBedSvfL.process(wL * 0.30f, bedFc, 0.7f, currentSampleRate, lpL, bpL, hpL);
                rainBedSvfR.process(wR * 0.30f, bedFc * 1.04f, 0.7f, currentSampleRate, lpR, bpR, hpR);

                // Poisson droplet impulses
                const float dropRate = (6.0f + 65.0f * effectiveInten) * dt;
                if (nextRandUnipolar() < dropRate)
                    dropEnvL = 0.5f + 0.5f * nextRandUnipolar();
                if (nextRandUnipolar() < dropRate)
                    dropEnvR = 0.5f + 0.5f * nextRandUnipolar();

                const float dropDecay = std::exp(-dt / (0.005f + 0.012f * (1.0f - tone)));
                dropEnvL *= dropDecay;
                dropEnvR *= dropDecay;

                const float dropFreq = (1200.0f + 2800.0f * tone + surf * 380.0f) * juce::jlimit(0.6f, 1.8f, noteShift);
                float dLp, dBp, dHp;
                rainDropSvf.process((dropEnvL - dropEnvR) * 0.9f, dropFreq, 2.4f, currentSampleRate, dLp, dBp, dHp);

                const float dropL = (dBp + dropEnvL * wL * 0.35f) * (0.4f + 0.6f * space);
                const float dropR = (-dBp + dropEnvR * wR * 0.35f) * (0.4f + 0.6f * space);
                genL += (bpL * 0.8f + lpL * 0.25f + dropL) * gateEnv * effectiveInten;
                genR += (bpR * 0.8f + lpR * 0.25f + dropR) * gateEnv * effectiveInten;
            }
            else if (eng == 4) // Fire Crackle
            {
                float lp, bp, hp;
                fireLowSvf.process(brownL * 2.2f, 130.0f + 160.0f * tone, 0.8f, currentSampleRate, lp, bp, hp);

                const float popRate = (3.0f + 28.0f * effectiveInten) * dt;
                if (nextRandUnipolar() < popRate)
                    popEnvL = 0.6f + 0.4f * nextRandUnipolar();
                if (nextRandUnipolar() < popRate)
                    popEnvR = 0.6f + 0.4f * nextRandUnipolar();

                const float popDecay = std::exp(-dt / 0.0045f);
                popEnvL *= popDecay;
                popEnvR *= popDecay;

                float pLp, pBp, pHp;
                firePopSvf.process((popEnvL * wL + popEnvR * wR) * 1.4f,
                                   (1800.0f + 2400.0f * tone) * noteShift, 1.8f,
                                   currentSampleRate, pLp, pBp, pHp);

                genL += (lp * 0.9f + pHp * 0.7f + popEnvL * wL * 0.45f) * gateEnv * effectiveInten;
                genR += (lp * 0.9f - pHp * 0.5f + popEnvR * wR * 0.45f) * gateEnv * effectiveInten;
            }
            else if (eng == 5) // Ocean Surf
            {
                lfoPhase1 += (0.06f + 0.09f * effectiveInten) * dt;
                if (lfoPhase1 >= 1.0f) lfoPhase1 -= 1.0f;
                const float wave = std::pow(0.5f + 0.5f * std::sin(juce::MathConstants<float>::twoPi * lfoPhase1), 1.7f);
                const float waveFc = (160.0f + 1400.0f * wave * (0.5f + 0.7f * tone)) * noteShift;

                float lpL, bpL, hpL, lpR, bpR, hpR;
                oceanSvfL.process(pinkL * 0.85f, waveFc, 0.9f, currentSampleRate, lpL, bpL, hpL);
                oceanSvfR.process(pinkR * 0.85f, waveFc * 1.06f, 0.9f, currentSampleRate, lpR, bpR, hpR);
                const float swell = (0.18f + 0.95f * wave) * gateEnv * effectiveInten;
                genL += (lpL * 0.9f + bpL * 0.45f) * swell;
                genR += (lpR * 0.9f + bpR * 0.45f) * swell;
            }
            else if (eng == 7) // Water Stream / Bubbling Brook
            {
                lfoPhase1 += (2.8f + 5.5f * effectiveInten) * dt;
                lfoPhase2 += (3.7f + 6.2f * effectiveInten) * dt;
                if (lfoPhase1 >= 1.0f) lfoPhase1 -= 1.0f;
                if (lfoPhase2 >= 1.0f) lfoPhase2 -= 1.0f;

                const float modL = 0.5f + 0.5f * std::sin(juce::MathConstants<float>::twoPi * lfoPhase1);
                const float modR = 0.5f + 0.5f * std::sin(juce::MathConstants<float>::twoPi * lfoPhase2);
                const float fcL = (420.0f + 1250.0f * tone * (0.4f + 0.9f * modL)) * noteShift;
                const float fcR = (480.0f + 1320.0f * tone * (0.4f + 0.9f * modR)) * noteShift;

                const float bubbleRate = (8.0f + 34.0f * effectiveInten) * dt;
                if (nextRandUnipolar() < bubbleRate) dropEnvL = 0.6f + 0.4f * nextRandUnipolar();
                if (nextRandUnipolar() < bubbleRate) dropEnvR = 0.6f + 0.4f * nextRandUnipolar();
                const float bDec = std::exp(-dt / 0.018f);
                dropEnvL *= bDec;
                dropEnvR *= bDec;

                float lpL, bpL, hpL, lpR, bpR, hpR;
                oceanSvfL.process(pinkL * 0.65f + dropEnvL * wL * 0.7f, fcL, 2.8f + 2.5f * modL, currentSampleRate, lpL, bpL, hpL);
                oceanSvfR.process(pinkR * 0.65f + dropEnvR * wR * 0.7f, fcR, 2.8f + 2.5f * modR, currentSampleRate, lpR, bpR, hpR);
                genL += (bpL * 0.95f + lpL * 0.25f) * gateEnv * effectiveInten;
                genR += (bpR * 0.95f + lpR * 0.25f) * gateEnv * effectiveInten;
            }
            else if (eng == 12) // Siren / Alarm
            {
                lfoPhase2 += (0.35f + 1.45f * effectiveInten) * dt;
                if (lfoPhase2 >= 1.0f) lfoPhase2 -= 1.0f;
                const float sweep = 0.5f + 0.5f * std::sin(juce::MathConstants<float>::twoPi * lfoPhase2);
                const float sFreq = (380.0f + 520.0f * sweep * (0.5f + 0.8f * tone)) * noteShift;
                lfoPhase1 += sFreq * dt;
                if (lfoPhase1 >= 1.0f) lfoPhase1 -= 1.0f;

                const float sig = 0.65f * std::sin(juce::MathConstants<float>::twoPi * lfoPhase1)
                                + 0.30f * std::sin(juce::MathConstants<float>::twoPi * lfoPhase1 * 2.0f)
                                + 0.12f * wL * 0.2f;
                float lp, bp, hp;
                windSvfL.process(sig, 1100.0f + 2200.0f * tone, 1.2f, currentSampleRate, lp, bp, hp);
                const float panL = 0.65f + 0.35f * std::sin(juce::MathConstants<float>::twoPi * lfoPhase2) * space;
                const float panR = 0.65f - 0.35f * std::sin(juce::MathConstants<float>::twoPi * lfoPhase2) * space;
                genL += lp * panL * gateEnv * 0.72f;
                genR += lp * panR * gateEnv * 0.72f;
            }
            else if (eng == 13) // Vinyl / Radio Static
            {
                const float hissFc = (1600.0f + 5200.0f * tone) * juce::jlimit(0.5f, 1.8f, noteShift);
                float lpL, bpL, hpL, lpR, bpR, hpR;
                rainBedSvfL.process(pinkL * 0.35f + wL * 0.18f, hissFc, 0.8f, currentSampleRate, lpL, bpL, hpL);
                rainBedSvfR.process(pinkR * 0.35f + wR * 0.18f, hissFc * 1.03f, 0.8f, currentSampleRate, lpR, bpR, hpR);

                const float dustRate = (4.0f + 32.0f * effectiveInten) * dt;
                if (nextRandUnipolar() < dustRate) popEnvL = 0.5f + 0.5f * nextRandUnipolar();
                if (nextRandUnipolar() < dustRate) popEnvR = 0.5f + 0.5f * nextRandUnipolar();
                const float dDec = std::exp(-dt / 0.0022f);
                popEnvL *= dDec;
                popEnvR *= dDec;

                genL += (lpL * 0.55f + bpL * 0.35f + popEnvL * wL * 1.1f) * gateEnv * effectiveInten;
                genR += (lpR * 0.55f + bpR * 0.35f + popEnvR * wR * 1.1f) * gateEnv * effectiveInten;
            }
            else if (eng == 15) // Crickets / Night
            {
                lfoPhase2 += (1.1f + 0.7f * effectiveInten) * dt;
                if (lfoPhase2 >= 1.0f) lfoPhase2 -= 1.0f;
                // Rhythmic burst gate: 3 quick chirps per cycle
                const float burst = (lfoPhase2 < 0.42f) ? 1.0f : 0.0f;
                const float pulse = std::max(0.0f, std::sin(juce::MathConstants<float>::twoPi * lfoPhase2 * 18.0f)) * burst;
                const float cFreq = (3400.0f + 1600.0f * tone) * juce::jlimit(0.6f, 1.5f, noteShift);
                lfoPhase1 += cFreq * dt;
                if (lfoPhase1 >= 1.0f) lfoPhase1 -= 1.0f;

                const float chirp = (std::sin(juce::MathConstants<float>::twoPi * lfoPhase1)
                                     + 0.25f * std::sin(juce::MathConstants<float>::twoPi * lfoPhase1 * 2.0f)) * pulse;
                const float nightBed = brownL * 0.45f;
                genL += (chirp * 0.45f + nightBed) * gateEnv * effectiveInten;
                genR += (chirp * 0.45f * (0.7f + 0.3f * space) + brownR * 0.45f) * gateEnv * effectiveInten;
            }
        }

        // 2. Polyphonic One-Shot SFX voices (Footsteps, Thunder, Whoosh)
        for (auto& v : voices)
        {
            if (!v.active)
                continue;

            const float t = v.ageSec / v.durationSec;
            if (t >= 1.0f)
            {
                v.active = false;
                continue;
            }

            float sample = 0.0f;

            if (v.engineType == 0) // Footsteps
            {
                // Heel/toe body thump
                const float bodyEnv = std::exp(-t * 14.0f);
                const float bodyFreq = (65.0f + 45.0f * std::exp(-t * 22.0f))
                                     * ((v.surfaceType == 1) ? 1.45f : (v.surfaceType == 4) ? 2.1f : 1.0f)
                                     * v.pitchScale;
                v.bodyPhase += bodyFreq * dt;
                if (v.bodyPhase >= 1.0f) v.bodyPhase -= 1.0f;
                const float thump = std::sin(juce::MathConstants<float>::twoPi * v.bodyPhase) * bodyEnv;

                // Surface crunch/scrape burst
                float crunchEnv = std::exp(-t * 6.5f);
                if (v.surfaceType == 0) // Gravel: grainy bursts
                {
                    if (nextRandUnipolar() < 0.08f) v.crunchHold = 0.4f + 0.6f * nextRandUnipolar();
                    v.crunchHold *= 0.92f;
                    crunchEnv *= (0.45f + 0.85f * v.crunchHold);
                }
                else if (v.surfaceType == 2) // Snow: longer crisp crunch
                {
                    crunchEnv = std::sin(juce::jlimit(0.0f, 1.0f, t * 2.2f) * juce::MathConstants<float>::pi)
                                * std::exp(-t * 3.0f);
                }
                else if (v.surfaceType == 3) // Grass: soft swish
                {
                    crunchEnv = std::exp(-t * 4.5f) * 0.7f;
                }

                float cFc = 1400.0f;
                float cQ = 1.4f;
                if (v.surfaceType == 0) { cFc = 2200.0f; cQ = 1.8f; }
                else if (v.surfaceType == 1) { cFc = 520.0f; cQ = 3.2f; }
                else if (v.surfaceType == 2) { cFc = 3000.0f; cQ = 1.2f; }
                else if (v.surfaceType == 3) { cFc = 1100.0f; cQ = 0.9f; }
                else if (v.surfaceType == 4) { cFc = 1850.0f; cQ = 6.5f; }

                cFc *= (0.65f + 0.85f * tone) * v.pitchScale;
                float lp, bp, hp;
                v.svf1.process(wL * 0.85f, cFc, cQ, currentSampleRate, lp, bp, hp);

                float bodyMix = (v.surfaceType == 1) ? 0.95f : (v.surfaceType == 2) ? 0.45f : 0.65f;
                sample = (thump * bodyMix + bp * crunchEnv * 0.95f) * v.velocity * (0.75f + 0.45f * intenParam);
            }
            else if (v.engineType == 3) // Thunder
            {
                const float rumbleEnv = std::sin(juce::jlimit(0.0f, 1.0f, t * 6.0f) * juce::MathConstants<float>::halfPi)
                                      * std::exp(-t * 2.6f);
                const float crackEnv = std::exp(-t * 16.0f);
                const float subMod = 0.55f + 0.45f * std::sin(juce::MathConstants<float>::twoPi * v.bodyPhase);
                v.bodyPhase += (2.4f + 3.2f * v.randSeed) * dt;
                if (v.bodyPhase >= 1.0f) v.bodyPhase -= 1.0f;

                float lp, bp, hp;
                v.svf1.process(brownL * 3.5f + wL * 0.4f, (90.0f + 240.0f * tone) * v.pitchScale, 0.9f,
                               currentSampleRate, lp, bp, hp);
                float cLp, cBp, cHp;
                v.svf2.process(wR * crackEnv * 0.9f, 1400.0f + 1600.0f * tone, 1.5f,
                               currentSampleRate, cLp, cBp, cHp);

                sample = (lp * rumbleEnv * subMod * 1.4f + cBp * 0.6f) * v.velocity * (0.8f + 0.4f * intenParam);
            }
            else if (v.engineType == 6) // Whoosh / Sweep
            {
                const float env = std::sin(t * juce::MathConstants<float>::pi);
                const float sweepFc = (180.0f + (1600.0f + 2400.0f * tone) * env * env) * v.pitchScale;
                float lp, bp, hp;
                v.svf1.process(pinkL * 0.95f, sweepFc, 2.2f + 3.0f * intenParam, currentSampleRate, lp, bp, hp);
                sample = (bp * 1.35f + lp * 0.25f) * env * v.velocity * (0.8f + 0.4f * intenParam);
            }
            else if (v.engineType == 8) // Heartbeat (dual lub-dub)
            {
                const float t1 = t;
                const float t2 = t - 0.28f;
                float beat = 0.0f;
                if (t1 >= 0.0f && t1 < 0.35f)
                {
                    const float e1 = std::exp(-t1 * 18.0f);
                    const float f1 = (48.0f + 52.0f * std::exp(-t1 * 28.0f)) * v.pitchScale;
                    v.bodyPhase += f1 * dt;
                    if (v.bodyPhase >= 1.0f) v.bodyPhase -= 1.0f;
                    beat += std::sin(juce::MathConstants<float>::twoPi * v.bodyPhase) * e1 * 1.1f;
                }
                if (t2 >= 0.0f && t2 < 0.35f)
                {
                    const float e2 = std::exp(-t2 * 21.0f);
                    const float f2 = (42.0f + 44.0f * std::exp(-t2 * 30.0f)) * v.pitchScale;
                    v.subPhase += f2 * dt;
                    if (v.subPhase >= 1.0f) v.subPhase -= 1.0f;
                    beat += std::sin(juce::MathConstants<float>::twoPi * v.subPhase) * e2 * 0.85f;
                }
                sample = beat * v.velocity * (0.85f + 0.4f * intenParam);
            }
            else if (v.engineType == 9) // Explosion
            {
                const float subEnv = std::exp(-t * 4.2f);
                const float crackEnv = std::exp(-t * 14.0f);
                const float debrisEnv = std::exp(-t * 2.2f);
                const float fSub = (36.0f + 95.0f * std::exp(-t * 14.0f)) * v.pitchScale;
                v.bodyPhase += fSub * dt;
                if (v.bodyPhase >= 1.0f) v.bodyPhase -= 1.0f;
                const float sub = std::sin(juce::MathConstants<float>::twoPi * v.bodyPhase) * subEnv;

                float lp, bp, hp;
                v.svf1.process(brownL * 3.8f + wL * 1.1f, (110.0f + 900.0f * tone * debrisEnv) * v.pitchScale,
                               0.85f, currentSampleRate, lp, bp, hp);
                sample = (sub * 0.95f + lp * debrisEnv * 1.35f + wR * crackEnv * 0.65f)
                       * v.velocity * (0.85f + 0.45f * intenParam);
            }
            else if (v.engineType == 10) // Gunshot / Crack
            {
                const float snapEnv = std::exp(-t * 36.0f);
                const float tailEnv = std::exp(-t * 5.2f);
                const float fBoom = (70.0f + 160.0f * std::exp(-t * 32.0f)) * v.pitchScale;
                v.bodyPhase += fBoom * dt;
                if (v.bodyPhase >= 1.0f) v.bodyPhase -= 1.0f;
                const float boom = std::sin(juce::MathConstants<float>::twoPi * v.bodyPhase) * std::exp(-t * 11.0f);

                float lp, bp, hp;
                v.svf1.process(wL * 1.3f, (900.0f + 2600.0f * tone) * v.pitchScale, 1.3f,
                               currentSampleRate, lp, bp, hp);
                sample = (wR * snapEnv * 1.25f + boom * 0.85f + (lp * 0.7f + bp * 0.65f) * tailEnv)
                       * v.velocity * (0.85f + 0.45f * intenParam);
            }
            else if (v.engineType == 11) // Laser / Sci-Fi
            {
                const float env = std::exp(-t * 5.0f);
                const float freq = (180.0f + (1600.0f + 2200.0f * tone) * std::exp(-t * 7.5f)) * v.pitchScale;
                v.bodyPhase += freq * dt;
                if (v.bodyPhase >= 1.0f) v.bodyPhase -= 1.0f;
                const float saw = v.bodyPhase * 2.0f - 1.0f;
                const float sine = std::sin(juce::MathConstants<float>::twoPi * v.bodyPhase);

                float lp, bp, hp;
                v.svf1.process(saw * 0.65f + sine * 0.55f, freq * 2.2f, 4.5f, currentSampleRate, lp, bp, hp);
                sample = (lp * 0.8f + bp * 0.5f) * env * v.velocity * (0.75f + 0.35f * intenParam);
            }
            else if (v.engineType == 14) // Door Slam / Impact
            {
                const float bodyEnv = std::exp(-t * 10.5f);
                const float rattleEnv = std::exp(-t * 6.5f) * (0.5f + 0.5f * std::sin(juce::MathConstants<float>::twoPi * t * 9.0f));
                const float fBody = (62.0f + 88.0f * std::exp(-t * 24.0f)) * v.pitchScale;
                v.bodyPhase += fBody * dt;
                if (v.bodyPhase >= 1.0f) v.bodyPhase -= 1.0f;
                const float body = std::sin(juce::MathConstants<float>::twoPi * v.bodyPhase) * bodyEnv;

                float lp, bp, hp;
                v.svf1.process(wL * 1.1f, (260.0f + 1200.0f * tone) * v.pitchScale, 2.2f,
                               currentSampleRate, lp, bp, hp);
                sample = (body * 1.1f + lp * bodyEnv * 0.9f + bp * rattleEnv * 0.55f)
                       * v.velocity * (0.85f + 0.4f * intenParam);
            }

            v.ageSec += dt;

            const float panL = std::cos((v.pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f);
            const float panR = std::sin((v.pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f);
            genL += sample * panL;
            genR += sample * panR;
        }

        // Stereo width + soft limiter
        const float mid = 0.5f * (genL + genR);
        const float side = 0.5f * (genL - genR) * (0.5f + 1.1f * space);
        const float wetL = std::tanh((mid + side) * outGain);
        const float wetR = std::tanh((mid - side) * outGain);

        const float dryL = chL[s];
        chL[s] = dryL * (1.0f - mix) + wetL * mix;
        if (chR != nullptr)
        {
            const float dryR = chR[s];
            chR[s] = dryR * (1.0f - mix) + wetR * mix;
        }

        peak = std::max(peak, std::max(std::abs(wetL), std::abs(wetR)));
    }

    const float prevMeter = currentTelemetryMeter.load(std::memory_order_relaxed);
    currentTelemetryMeter.store(std::max(peak, prevMeter * 0.85f), std::memory_order_relaxed);
}

// ─────────────────────────────────────────────────────────────────────────────
//  27. MIDI-Controlled Wavetable Synth (Supports Dropped Audio Samples)
// ─────────────────────────────────────────────────────────────────────────────
float RackWavetableSynth::SvfFilter::processLp(float x, float fc, float q, double sr)
{
    const float safeSr = static_cast<float>(std::max(8000.0, sr));
    const float clampedFc = juce::jlimit(30.0f, safeSr * 0.44f, fc);
    const float clampedQ = juce::jlimit(0.5f, 14.0f, q);
    const float g = std::tan(juce::MathConstants<float>::pi * clampedFc / safeSr);
    const float k = 1.0f / clampedQ;
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;
    const float v3 = x - ic2eq;
    const float v1 = a1 * ic1eq + a2 * v3;
    const float v2 = ic2eq + a2 * ic1eq + a3 * v3;
    ic1eq = 2.0f * v1 - ic1eq;
    ic2eq = 2.0f * v2 - ic2eq;
    return v2;
}

RackWavetableSynth::RackWavetableSynth()
{
    loadBuiltInWavetable(0);
    reset();
}

void RackWavetableSynth::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = std::max(8000.0, sampleRate);
    reset();
}

void RackWavetableSynth::reset()
{
    for (auto& v : voices)
        v = Voice {};
    voiceAgeCounter = 0;
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);

    const juce::SpinLock::ScopedLockType sl(midiLock);
    pendingMidiCount = 0;
}

void RackWavetableSynth::loadBuiltInWavetable(int tableIndex)
{
    auto tbl = std::make_shared<WavetableData>();
    const float twoPi = juce::MathConstants<float>::twoPi;

    for (int f = 0; f < kNumFrames; ++f)
    {
        const float pos = static_cast<float>(f) / static_cast<float>(kNumFrames - 1);
        float peak = 0.001f;

        for (int i = 0; i < kFrameSize; ++i)
        {
            const float ph = static_cast<float>(i) / static_cast<float>(kFrameSize);
            float sample = 0.0f;

            if (tableIndex == 1) // Vocal Formant
            {
                const float f1 = 2.0f + 3.0f * pos;
                const float f2 = 6.0f + 6.0f * (1.0f - pos);
                sample = 0.55f * std::sin(twoPi * ph)
                       + 0.32f * std::sin(twoPi * ph * std::floor(f1))
                       + 0.24f * std::sin(twoPi * ph * std::floor(f2))
                       + 0.14f * std::sin(twoPi * ph * (std::floor(f2) + 1.0f));
                tbl->displayName = "Vocal Formant";
            }
            else if (tableIndex == 2) // Metallic Bell
            {
                const float modIdx = 0.6f + 4.0f * pos;
                sample = std::sin(twoPi * ph + modIdx * std::sin(twoPi * ph * 3.0f))
                       + 0.35f * std::sin(twoPi * ph * 5.0f * (1.0f - 0.1f * pos));
                tbl->displayName = "Metallic Bell";
            }
            else if (tableIndex == 3) // Warm Pad
            {
                const int maxH = 2 + static_cast<int>(pos * 14.0f);
                for (int h = 1; h <= maxH; ++h)
                    sample += std::sin(twoPi * ph * static_cast<float>(h) + static_cast<float>(h) * pos * 0.7f)
                              / (static_cast<float>(h) * 0.85f);
                tbl->displayName = "Warm Pad";
            }
            else // 0: Analog Morph (Sine -> Tri -> Saw -> Pulse)
            {
                const float sine = std::sin(twoPi * ph);
                const float tri = 1.0f - 4.0f * std::abs(ph - 0.5f);
                const float saw = 2.0f * ph - 1.0f;
                const float pw = 0.18f + 0.32f * (1.0f - pos);
                const float pulse = (ph < pw) ? 1.0f : -1.0f;
                if (pos < 0.333f)
                    sample = sine + (tri - sine) * (pos * 3.0f);
                else if (pos < 0.666f)
                    sample = tri + (saw - tri) * ((pos - 0.333f) * 3.0f);
                else
                    sample = saw + (pulse - saw) * ((pos - 0.666f) * 3.0f);
                tbl->displayName = "Analog Morph";
            }

            tbl->frames[static_cast<size_t>(f)][static_cast<size_t>(i)] = sample;
            peak = std::max(peak, std::abs(sample));
        }

        const float inv = 0.95f / peak;
        for (int i = 0; i < kFrameSize; ++i)
            tbl->frames[static_cast<size_t>(f)][static_cast<size_t>(i)] *= inv;
    }

    const juce::SpinLock::ScopedLockType sl(tableLock);
    activeTable = std::move(tbl);
}

bool RackWavetableSynth::loadWavetableFromFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
    if (!reader || reader->lengthInSamples <= 0)
        return false;

    const int64_t totalSamples = std::min<int64_t>(reader->lengthInSamples, 44100 * 30);
    if (totalSamples < 8)
        return false;

    juce::AudioBuffer<float> temp(static_cast<int>(reader->numChannels), static_cast<int>(totalSamples));
    if (!reader->read(&temp, 0, static_cast<int>(totalSamples), 0, true, true))
        return false;

    // Mix down to mono and remove DC offset
    std::vector<float> mono(static_cast<size_t>(totalSamples), 0.0f);
    const int nCh = temp.getNumChannels();
    double mean = 0.0;
    for (int i = 0; i < static_cast<int>(totalSamples); ++i)
    {
        float sum = 0.0f;
        for (int c = 0; c < nCh; ++c)
            sum += temp.getSample(c, i);
        const float m = sum / static_cast<float>(std::max(1, nCh));
        mono[static_cast<size_t>(i)] = m;
        mean += static_cast<double>(m);
    }
    mean /= static_cast<double>(totalSamples);
    for (auto& s : mono)
        s -= static_cast<float>(mean);

    // Slice evenly into kNumFrames x kFrameSize wavetable frames
    auto tbl = std::make_shared<WavetableData>();
    tbl->filePath = file.getFullPathName();
    tbl->displayName = file.getFileNameWithoutExtension();

    const double maxStart = static_cast<double>(std::max<int64_t>(0, totalSamples - kFrameSize));
    for (int f = 0; f < kNumFrames; ++f)
    {
        const double pos = (kNumFrames > 1) ? (static_cast<double>(f) / static_cast<double>(kNumFrames - 1)) : 0.0;
        const double startIdx = pos * maxStart;
        float framePeak = 0.0005f;

        for (int i = 0; i < kFrameSize; ++i)
        {
            const double readPos = (totalSamples >= kFrameSize)
                                       ? (startIdx + static_cast<double>(i))
                                       : (std::fmod(startIdx + static_cast<double>(i) * (static_cast<double>(totalSamples) / static_cast<double>(kFrameSize)),
                                                    static_cast<double>(totalSamples)));
            const int i0 = juce::jlimit(0, static_cast<int>(totalSamples) - 1, static_cast<int>(readPos));
            const int i1 = (i0 + 1) % static_cast<int>(totalSamples);
            const float frac = static_cast<float>(readPos - std::floor(readPos));
            const float s = mono[static_cast<size_t>(i0)] + (mono[static_cast<size_t>(i1)] - mono[static_cast<size_t>(i0)]) * frac;
            // Subtle window edge taper so single-cycle loops don't click
            const float edgeFade = (i < 8) ? (static_cast<float>(i) / 8.0f)
                                 : (i >= kFrameSize - 8) ? (static_cast<float>(kFrameSize - 1 - i) / 8.0f)
                                 : 1.0f;
            const float val = s * (0.25f + 0.75f * edgeFade);
            tbl->frames[static_cast<size_t>(f)][static_cast<size_t>(i)] = val;
            framePeak = std::max(framePeak, std::abs(val));
        }

        const float inv = (framePeak > 0.002f) ? (0.95f / framePeak) : 1.0f;
        for (int i = 0; i < kFrameSize; ++i)
            tbl->frames[static_cast<size_t>(f)][static_cast<size_t>(i)] *= inv;
    }

    const juce::SpinLock::ScopedLockType sl(tableLock);
    activeTable = std::move(tbl);
    return true;
}

juce::String RackWavetableSynth::getSampleFilePath() const
{
    const juce::SpinLock::ScopedLockType sl(tableLock);
    return activeTable ? activeTable->filePath : juce::String();
}

juce::String RackWavetableSynth::getSampleDisplayName() const
{
    const juce::SpinLock::ScopedLockType sl(tableLock);
    return activeTable ? activeTable->displayName : juce::String("Analog Morph");
}

std::vector<EffectParamInfo> RackWavetableSynth::getParameterInfos() const
{
    return {
        { "position",  "Position",  0.0f,    100.0f,   20.0f,   "%" },
        { "morph",     "Morph",     0.0f,    100.0f,    0.0f,   "%" },
        { "unison",    "Unison",    0.0f,    100.0f,   25.0f,   "%" },
        { "cutoff",    "Cutoff",   80.0f,  16000.0f, 4200.0f,   " Hz" },
        { "resonance", "Reso",      0.0f,    100.0f,   15.0f,   "%" },
        { "attack",    "Attack",    1.0f,   2000.0f,   12.0f,   " ms" },
        { "release",   "Release",  20.0f,   4000.0f,  320.0f,   " ms" },
        { "level",     "Level",     0.0f,    100.0f,   75.0f,   "%" },
        { "mix",       "Mix",       0.0f,    100.0f,  100.0f,   "%" }
    };
}

void RackWavetableSynth::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "position")       positionPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "morph")     morphPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "unison")    unisonPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "cutoff")    cutoffHz.store(juce::jlimit(80.0f, 16000.0f, value), std::memory_order_relaxed);
    else if (paramId == "resonance") resPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "attack")    attackMs.store(juce::jlimit(1.0f, 2000.0f, value), std::memory_order_relaxed);
    else if (paramId == "release")   releaseMs.store(juce::jlimit(20.0f, 4000.0f, value), std::memory_order_relaxed);
    else if (paramId == "level")     levelPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix")       mixPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
}

float RackWavetableSynth::getParameter(const juce::String& paramId) const
{
    if (paramId == "position")       return positionPct.load(std::memory_order_relaxed);
    if (paramId == "morph")          return morphPct.load(std::memory_order_relaxed);
    if (paramId == "unison")         return unisonPct.load(std::memory_order_relaxed);
    if (paramId == "cutoff")         return cutoffHz.load(std::memory_order_relaxed);
    if (paramId == "resonance")      return resPct.load(std::memory_order_relaxed);
    if (paramId == "attack")         return attackMs.load(std::memory_order_relaxed);
    if (paramId == "release")        return releaseMs.load(std::memory_order_relaxed);
    if (paramId == "level")          return levelPct.load(std::memory_order_relaxed);
    if (paramId == "mix")            return mixPct.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackWavetableSynth::getPresetNames() const
{
    return {
        "Analog Morph",
        "Vocal Formant",
        "Metallic Bell",
        "Warm Detuned Pad",
        "Plucky Lead",
        "Deep Sub Bass"
    };
}

void RackWavetableSynth::loadPreset(int presetIndex)
{
    switch (presetIndex)
    {
        case 0: // Analog Morph
            loadBuiltInWavetable(0);
            positionPct.store(25.0f, std::memory_order_relaxed);
            morphPct.store(0.0f, std::memory_order_relaxed);
            unisonPct.store(25.0f, std::memory_order_relaxed);
            cutoffHz.store(4200.0f, std::memory_order_relaxed);
            resPct.store(15.0f, std::memory_order_relaxed);
            attackMs.store(12.0f, std::memory_order_relaxed);
            releaseMs.store(320.0f, std::memory_order_relaxed);
            break;
        case 1: // Vocal Formant
            loadBuiltInWavetable(1);
            positionPct.store(45.0f, std::memory_order_relaxed);
            morphPct.store(18.0f, std::memory_order_relaxed);
            unisonPct.store(45.0f, std::memory_order_relaxed);
            cutoffHz.store(5600.0f, std::memory_order_relaxed);
            resPct.store(28.0f, std::memory_order_relaxed);
            attackMs.store(65.0f, std::memory_order_relaxed);
            releaseMs.store(620.0f, std::memory_order_relaxed);
            break;
        case 2: // Metallic Bell
            loadBuiltInWavetable(2);
            positionPct.store(55.0f, std::memory_order_relaxed);
            morphPct.store(22.0f, std::memory_order_relaxed);
            unisonPct.store(30.0f, std::memory_order_relaxed);
            cutoffHz.store(9500.0f, std::memory_order_relaxed);
            resPct.store(18.0f, std::memory_order_relaxed);
            attackMs.store(2.0f, std::memory_order_relaxed);
            releaseMs.store(1200.0f, std::memory_order_relaxed);
            break;
        case 3: // Warm Detuned Pad
            loadBuiltInWavetable(3);
            positionPct.store(62.0f, std::memory_order_relaxed);
            morphPct.store(10.0f, std::memory_order_relaxed);
            unisonPct.store(75.0f, std::memory_order_relaxed);
            cutoffHz.store(2400.0f, std::memory_order_relaxed);
            resPct.store(22.0f, std::memory_order_relaxed);
            attackMs.store(340.0f, std::memory_order_relaxed);
            releaseMs.store(1450.0f, std::memory_order_relaxed);
            break;
        case 4: // Plucky Lead
            loadBuiltInWavetable(0);
            positionPct.store(78.0f, std::memory_order_relaxed);
            morphPct.store(35.0f, std::memory_order_relaxed);
            unisonPct.store(40.0f, std::memory_order_relaxed);
            cutoffHz.store(3200.0f, std::memory_order_relaxed);
            resPct.store(42.0f, std::memory_order_relaxed);
            attackMs.store(3.0f, std::memory_order_relaxed);
            releaseMs.store(210.0f, std::memory_order_relaxed);
            break;
        case 5: // Deep Sub Bass
            loadBuiltInWavetable(0);
            positionPct.store(12.0f, std::memory_order_relaxed);
            morphPct.store(12.0f, std::memory_order_relaxed);
            unisonPct.store(12.0f, std::memory_order_relaxed);
            cutoffHz.store(520.0f, std::memory_order_relaxed);
            resPct.store(20.0f, std::memory_order_relaxed);
            attackMs.store(6.0f, std::memory_order_relaxed);
            releaseMs.store(180.0f, std::memory_order_relaxed);
            break;
        default:
            break;
    }
    mixPct.store(100.0f, std::memory_order_relaxed);
}

void RackWavetableSynth::startVoice(int note, float velocity)
{
    int pick = -1;
    uint64_t oldestAge = UINT64_MAX;
    int oldestIdx = 0;

    for (int i = 0; i < kMaxVoices; ++i)
    {
        auto& v = voices[static_cast<size_t>(i)];
        if (!v.active)
        {
            pick = i;
            break;
        }
        if (v.ageOrder < oldestAge)
        {
            oldestAge = v.ageOrder;
            oldestIdx = i;
        }
    }

    if (pick < 0)
        pick = oldestIdx;

    auto& v = voices[static_cast<size_t>(pick)];
    v.active = true;
    v.gateOpen = true;
    v.midiNote = note;
    v.velocity = juce::jlimit(0.05f, 1.0f, velocity);
    v.phaseA = 0.0f;
    v.phaseB = 0.13f;
    v.envLevel = 0.0f;
    v.envStage = 1;
    v.ageOrder = ++voiceAgeCounter;
    v.filterL.reset();
    v.filterR.reset();
}

void RackWavetableSynth::releaseVoice(int note)
{
    for (auto& v : voices)
    {
        if (v.active && v.midiNote == note && v.gateOpen)
        {
            v.gateOpen = false;
            v.envStage = 3;
        }
    }
}

void RackWavetableSynth::processMidiBlock(juce::MidiBuffer& midiMessages,
                                          int /*numSamples*/,
                                          double /*sampleRate*/)
{
    for (const auto meta : midiMessages)
    {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn())
        {
            if (midiLock.tryEnter())
            {
                if (pendingMidiCount < kMaxPendingMidi)
                    pendingMidi[static_cast<size_t>(pendingMidiCount++)] = { true, msg.getNoteNumber(), msg.getVelocity() / 127.0f };
                midiLock.exit();
            }
        }
        else if (msg.isNoteOff())
        {
            if (midiLock.tryEnter())
            {
                if (pendingMidiCount < kMaxPendingMidi)
                    pendingMidi[static_cast<size_t>(pendingMidiCount++)] = { false, msg.getNoteNumber(), 0.0f };
                midiLock.exit();
            }
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            if (midiLock.tryEnter())
            {
                if (pendingMidiCount < kMaxPendingMidi)
                    pendingMidi[static_cast<size_t>(pendingMidiCount++)] = { false, -1, 0.0f };
                midiLock.exit();
            }
        }
        else if (msg.isController() && msg.getControllerNumber() == 1)
        {
            modWheel.store(msg.getControllerValue() / 127.0f, std::memory_order_relaxed);
        }
        else if (msg.isPitchWheel())
        {
            const float norm = (static_cast<float>(msg.getPitchWheelValue()) - 8192.0f) / 8192.0f;
            pitchBendSemitones.store(norm * 2.0f, std::memory_order_relaxed);
        }
    }
}

float RackWavetableSynth::readTableSample(const WavetableData& tbl, float phase01, float framePos01) const
{
    const float fp = juce::jlimit(0.0f, 1.0f, framePos01) * static_cast<float>(kNumFrames - 1);
    const int f0 = juce::jlimit(0, kNumFrames - 1, static_cast<int>(fp));
    const int f1 = std::min(kNumFrames - 1, f0 + 1);
    const float fFrac = fp - static_cast<float>(f0);

    float ph = phase01 - std::floor(phase01);
    const float sp = ph * static_cast<float>(kFrameSize);
    const int i0 = juce::jlimit(0, kFrameSize - 1, static_cast<int>(sp));
    const int i1 = (i0 + 1) % kFrameSize;
    const float sFrac = sp - static_cast<float>(i0);

    const auto& row0 = tbl.frames[static_cast<size_t>(f0)];
    const auto& row1 = tbl.frames[static_cast<size_t>(f1)];
    const float a = row0[static_cast<size_t>(i0)] + (row0[static_cast<size_t>(i1)] - row0[static_cast<size_t>(i0)]) * sFrac;
    const float b = row1[static_cast<size_t>(i0)] + (row1[static_cast<size_t>(i1)] - row1[static_cast<size_t>(i0)]) * sFrac;
    return a + (b - a) * fFrac;
}

void RackWavetableSynth::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed))
    {
        float m = currentTelemetryMeter.load(std::memory_order_relaxed);
        currentTelemetryMeter.store(m * 0.85f, std::memory_order_relaxed);
        return;
    }

    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    // Drain MIDI queue
    if (midiLock.tryEnter())
    {
        for (int i = 0; i < pendingMidiCount; ++i)
        {
            const auto& e = pendingMidi[static_cast<size_t>(i)];
            if (e.isNoteOn)
                startVoice(e.note, e.velocity);
            else if (e.note < 0)
            {
                for (auto& v : voices)
                {
                    v.gateOpen = false;
                    if (v.active) v.envStage = 3;
                }
            }
            else
                releaseVoice(e.note);
        }
        pendingMidiCount = 0;
        midiLock.exit();
    }

    std::shared_ptr<const WavetableData> tbl;
    if (tableLock.tryEnter())
    {
        tbl = activeTable;
        tableLock.exit();
    }
    if (!tbl)
        return;

    const float basePos = juce::jlimit(0.0f, 1.0f, positionPct.load(std::memory_order_relaxed) * 0.01f + modWheel.load(std::memory_order_relaxed) * 0.65f);
    const float morph = juce::jlimit(0.0f, 1.0f, morphPct.load(std::memory_order_relaxed) * 0.01f);
    const float unison = juce::jlimit(0.0f, 1.0f, unisonPct.load(std::memory_order_relaxed) * 0.01f);
    const float fc = juce::jlimit(80.0f, 16000.0f, cutoffHz.load(std::memory_order_relaxed));
    const float q = 0.65f + juce::jlimit(0.0f, 1.0f, resPct.load(std::memory_order_relaxed) * 0.01f) * 8.5f;
    const float atkSec = juce::jlimit(0.001f, 2.0f, attackMs.load(std::memory_order_relaxed) * 0.001f);
    const float relSec = juce::jlimit(0.02f, 4.0f, releaseMs.load(std::memory_order_relaxed) * 0.001f);
    const float outGain = juce::jlimit(0.0f, 1.5f, levelPct.load(std::memory_order_relaxed) * 0.011f);
    const float mix = juce::jlimit(0.0f, 1.0f, mixPct.load(std::memory_order_relaxed) * 0.01f);
    const float bendSemi = pitchBendSemitones.load(std::memory_order_relaxed);
    const float dt = 1.0f / static_cast<float>(std::max(8000.0, currentSampleRate));
    const float atkStep = dt / atkSec;
    const float relCoeff = std::exp(-dt / (relSec * 0.35f));
    const float detuneRatio = std::pow(2.0f, (unison * 0.28f) / 12.0f);

    float* chL = buffer.getWritePointer(0);
    float* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;
    float peak = 0.0f;

    for (int s = 0; s < numSamples; ++s)
    {
        float sumL = 0.0f;
        float sumR = 0.0f;

        for (auto& v : voices)
        {
            if (!v.active)
                continue;

            if (v.envStage == 1) // Attack
            {
                v.envLevel += atkStep;
                if (v.envLevel >= 1.0f)
                {
                    v.envLevel = 1.0f;
                    v.envStage = 2;
                }
            }
            else if (v.envStage == 3) // Release
            {
                v.envLevel *= relCoeff;
                if (v.envLevel < 0.0008f)
                {
                    v.active = false;
                    v.envLevel = 0.0f;
                    continue;
                }
            }

            const float freq = 440.0f * std::pow(2.0f, (static_cast<float>(v.midiNote) + bendSemi - 69.0f) / 12.0f);
            v.phaseA += (freq * detuneRatio) * dt;
            v.phaseB += (freq / detuneRatio) * dt;
            if (v.phaseA >= 1.0f) v.phaseA -= 1.0f;
            if (v.phaseB >= 1.0f) v.phaseB -= 1.0f;

            // Phase distortion / morph
            float phA = v.phaseA;
            float phB = v.phaseB;
            if (morph > 0.001f)
            {
                const float bend = 0.5f + 0.42f * morph;
                phA = (phA < bend) ? (0.5f * phA / bend) : (0.5f + 0.5f * (phA - bend) / (1.0f - bend));
                phB = (phB < bend) ? (0.5f * phB / bend) : (0.5f + 0.5f * (phB - bend) / (1.0f - bend));
            }

            const float oscL = readTableSample(*tbl, phA, basePos);
            const float oscR = readTableSample(*tbl, phB, basePos);
            const float envFc = juce::jlimit(60.0f, 16000.0f, fc * (0.25f + 0.75f * v.envLevel));
            const float filL = v.filterL.processLp(oscL, envFc, q, currentSampleRate);
            const float filR = v.filterR.processLp(oscR, envFc, q, currentSampleRate);

            const float vGain = v.envLevel * v.velocity * 0.28f;
            sumL += filL * vGain;
            sumR += filR * vGain;
        }

        const float wetL = std::tanh(sumL * outGain);
        const float wetR = std::tanh(sumR * outGain);

        const float dryL = chL[s];
        chL[s] = dryL * (1.0f - mix) + wetL * mix;
        if (chR != nullptr)
        {
            const float dryR = chR[s];
            chR[s] = dryR * (1.0f - mix) + wetR * mix;
        }

        peak = std::max(peak, std::max(std::abs(wetL), std::abs(wetR)));
    }

    const float prevMeter = currentTelemetryMeter.load(std::memory_order_relaxed);
    currentTelemetryMeter.store(std::max(peak, prevMeter * 0.85f), std::memory_order_relaxed);
}

// ─────────────────────────────────────────────────────────────────────────────
//  28. DaisySP Physical Modeling & Analog Drum Synth (MIDI-Controlled)
// ─────────────────────────────────────────────────────────────────────────────
struct RackDaisySynth::DaisyImpl
{
    static constexpr int kNumPolyVoices = 4;
    static constexpr int kMaxDelayLen = 4096;

    struct CustomPmVoice
    {
        bool active { false };
        bool gateOpen { false };
        int midiNote { 60 };
        float freq { 220.0f };
        float velocity { 0.8f };
        float ageSec { 0.0f };
        float envLevel { 0.0f };
        float vibPhase { 0.0f };
        float lpState { 0.0f };
        float hpState { 0.0f };
        float phase1 { 0.0f };
        float phase2 { 0.0f };
        float phase3 { 0.0f };
        float phase4 { 0.0f };
        float phase5 { 0.0f };
        float phase6 { 0.0f };
        int writeIdx { 0 };
        std::array<float, kMaxDelayLen> delayBuf {};

        void reset()
        {
            active = false;
            gateOpen = false;
            ageSec = 0.0f;
            envLevel = 0.0f;
            vibPhase = 0.0f;
            lpState = 0.0f;
            hpState = 0.0f;
            phase1 = phase2 = phase3 = phase4 = phase5 = phase6 = 0.0f;
            writeIdx = 0;
            delayBuf.fill(0.0f);
        }

        float readDelayFrac(float delaySamples) const
        {
            const float clamped = juce::jlimit(1.0f, static_cast<float>(kMaxDelayLen - 2), delaySamples);
            float readPos = static_cast<float>(writeIdx) - clamped;
            if (readPos < 0.0f) readPos += static_cast<float>(kMaxDelayLen);
            const int i0 = static_cast<int>(readPos) % kMaxDelayLen;
            const int i1 = (i0 + 1) % kMaxDelayLen;
            const float frac = readPos - std::floor(readPos);
            return delayBuf[static_cast<size_t>(i0)] + (delayBuf[static_cast<size_t>(i1)] - delayBuf[static_cast<size_t>(i0)]) * frac;
        }
    };

    int nextStringVoice { 0 };
    int nextModalVoice { 0 };
    int nextCustomVoice { 0 };
    uint32_t rngState { 0xA5A51234u };
    std::array<CustomPmVoice, kNumPolyVoices> customVoices {};

    float nextNoise()
    {
        uint32_t x = rngState;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        rngState = (x != 0u) ? x : 0xA5A51234u;
        return static_cast<float>(static_cast<int32_t>(rngState)) * (1.0f / 2147483648.0f);
    }

#if defined(OWMB_HAS_DAISYSP)
    std::array<daisysp::StringVoice, kNumPolyVoices> strings;
    std::array<daisysp::ModalVoice, kNumPolyVoices> modals;
    daisysp::AnalogBassDrum kick;
    daisysp::AnalogSnareDrum snare;
    daisysp::HiHat<> hihat;

    void initAll(double sr)
    {
        const float fsr = static_cast<float>(std::max(8000.0, sr));
        for (auto& s : strings)
            s.Init(fsr);
        for (auto& m : modals)
            m.Init(fsr);
        kick.Init(fsr);
        snare.Init(fsr);
        hihat.Init(fsr);
        for (auto& cv : customVoices)
            cv.reset();
    }
#else
    void initAll(double)
    {
        for (auto& cv : customVoices)
            cv.reset();
    }
#endif
};

RackDaisySynth::RackDaisySynth()
    : impl(std::make_unique<DaisyImpl>())
{
    prepare(44100.0, 512);
}

RackDaisySynth::~RackDaisySynth() = default;

void RackDaisySynth::prepare(double sampleRate, int /*maxBlockSize*/)
{
    currentSampleRate = std::max(8000.0, sampleRate);
    if (impl)
        impl->initAll(currentSampleRate);
    reset();
}

void RackDaisySynth::reset()
{
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
    const juce::SpinLock::ScopedLockType sl(triggerLock);
    pendingTriggerCount = 0;
}

std::vector<EffectParamInfo> RackDaisySynth::getParameterInfos() const
{
    return {
        { "model",      "Model",      0.0f,  9.0f,  0.0f, "", true,
          { "Karplus String", "Modal Resonator", "Analog Kick", "Analog Snare", "Metallic Hi-Hat",
            "Waveguide Flute", "Bowed String", "Tubular Bell/Gong", "Kalimba / Mbira", "Frame Drum / Taiko" } },
        { "structure",  "Structure",  0.0f, 100.0f, 40.0f, "%" },
        { "brightness", "Bright",     0.0f, 100.0f, 62.0f, "%" },
        { "damping",    "Damping",    0.0f, 100.0f, 58.0f, "%" },
        { "accent",     "Accent",     0.0f, 100.0f, 75.0f, "%" },
        { "pitch",      "Pitch",    -24.0f,  24.0f,  0.0f, " st", true },
        { "level",      "Level",      0.0f, 100.0f, 78.0f, "%" },
        { "mix",        "Mix",        0.0f, 100.0f, 100.0f, "%" }
    };
}

void RackDaisySynth::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "model")           modelIdx.store(juce::jlimit(0.0f, 9.0f, value), std::memory_order_relaxed);
    else if (paramId == "structure")  structurePct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "brightness") brightnessPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "damping")    dampingPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "accent")     accentPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "pitch")      pitchSemi.store(juce::jlimit(-24.0f, 24.0f, value), std::memory_order_relaxed);
    else if (paramId == "level")      levelPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix")        mixPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
}

float RackDaisySynth::getParameter(const juce::String& paramId) const
{
    if (paramId == "model")           return modelIdx.load(std::memory_order_relaxed);
    if (paramId == "structure")       return structurePct.load(std::memory_order_relaxed);
    if (paramId == "brightness")      return brightnessPct.load(std::memory_order_relaxed);
    if (paramId == "damping")         return dampingPct.load(std::memory_order_relaxed);
    if (paramId == "accent")          return accentPct.load(std::memory_order_relaxed);
    if (paramId == "pitch")           return pitchSemi.load(std::memory_order_relaxed);
    if (paramId == "level")           return levelPct.load(std::memory_order_relaxed);
    if (paramId == "mix")             return mixPct.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackDaisySynth::getPresetNames() const
{
    return {
        "Plucked Nylon String",
        "Metallic Resonator Bell",
        "Wooden Marimba",
        "Resonant Glass Chime",
        "Bright Harp Pluck",
        "TR-808 Punchy Kick",
        "TR-808 Snappy Snare",
        "TR-808 Crisp Hi-Hat",
        "Deep Sub Tom",
        "Industrial Metal Hit",
        "Bamboo Waveguide Flute",
        "Breathy Pan Pipe",
        "Solo Bowed Cello",
        "Expressive Violin Bow",
        "Cathedral Tubular Bell",
        "Deep Temple Gong",
        "Warm Kalimba Tine",
        "Bright Mbira Pluck",
        "Deep Taiko Drum",
        "Hand Frame Drum"
    };
}

void RackDaisySynth::loadPreset(int presetIndex)
{
    auto set = [&](float mdl, float str, float br, float dmp, float acc, float p, float lvl) {
        modelIdx.store(mdl, std::memory_order_relaxed);
        structurePct.store(str, std::memory_order_relaxed);
        brightnessPct.store(br, std::memory_order_relaxed);
        dampingPct.store(dmp, std::memory_order_relaxed);
        accentPct.store(acc, std::memory_order_relaxed);
        pitchSemi.store(p, std::memory_order_relaxed);
        levelPct.store(lvl, std::memory_order_relaxed);
        mixPct.store(100.0f, std::memory_order_relaxed);
    };

    switch (presetIndex)
    {
        case 0:  set(0, 32, 48, 66, 78,   0, 82); break; // Plucked Nylon String
        case 1:  set(1, 78, 72, 74, 85,   0, 78); break; // Metallic Resonator Bell
        case 2:  set(1, 18, 42, 36, 82,   0, 84); break; // Wooden Marimba
        case 3:  set(1, 64, 88, 86, 74,  12, 76); break; // Resonant Glass Chime
        case 4:  set(0, 44, 78, 82, 72,   0, 80); break; // Bright Harp Pluck
        case 5:  set(2, 48, 52, 68, 88, -12, 90); break; // TR-808 Punchy Kick
        case 6:  set(3, 62, 68, 54, 86,   0, 86); break; // TR-808 Snappy Snare
        case 7:  set(4, 58, 72, 46, 80,   0, 80); break; // TR-808 Crisp Hi-Hat
        case 8:  set(2, 22, 30, 58, 84,   0, 88); break; // Deep Sub Tom
        case 9:  set(1, 94, 84, 62, 96,  -7, 82); break; // Industrial Metal Hit
        case 10: set(5, 34, 62, 68, 78,   0, 82); break; // Bamboo Waveguide Flute
        case 11: set(5, 68, 48, 54, 74,  -5, 80); break; // Breathy Pan Pipe
        case 12: set(6, 52, 46, 72, 82, -12, 84); break; // Solo Bowed Cello
        case 13: set(6, 60, 76, 68, 78,   0, 80); break; // Expressive Violin Bow
        case 14: set(7, 45, 74, 86, 88,   0, 80); break; // Cathedral Tubular Bell
        case 15: set(7, 92, 54, 94, 92, -12, 82); break; // Deep Temple Gong
        case 16: set(8, 36, 48, 62, 80,   0, 86); break; // Warm Kalimba Tine
        case 17: set(8, 72, 82, 70, 84,  12, 82); break; // Bright Mbira Pluck
        case 18: set(9, 78, 38, 78, 94, -12, 92); break; // Deep Taiko Drum
        case 19: set(9, 34, 62, 48, 82,   0, 86); break; // Hand Frame Drum
        default: break;
    }
}

void RackDaisySynth::processMidiBlock(juce::MidiBuffer& midiMessages,
                                      int /*numSamples*/,
                                      double /*sampleRate*/)
{
    for (const auto meta : midiMessages)
    {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn())
        {
            const int note = msg.getNoteNumber();
            const float vel = juce::jlimit(0.05f, 1.0f, static_cast<float>(msg.getVelocity()) / 127.0f);
            if (triggerLock.tryEnter())
            {
                if (pendingTriggerCount < kMaxPendingTriggers)
                    pendingTriggers[static_cast<size_t>(pendingTriggerCount++)] = { true, note, vel };
                triggerLock.exit();
            }
        }
        else if (msg.isNoteOff())
        {
            const int note = msg.getNoteNumber();
            if (triggerLock.tryEnter())
            {
                if (pendingTriggerCount < kMaxPendingTriggers)
                    pendingTriggers[static_cast<size_t>(pendingTriggerCount++)] = { false, note, 0.0f };
                triggerLock.exit();
            }
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            if (triggerLock.tryEnter())
            {
                if (pendingTriggerCount < kMaxPendingTriggers)
                    pendingTriggers[static_cast<size_t>(pendingTriggerCount++)] = { false, -1, 0.0f };
                triggerLock.exit();
            }
        }
    }
}

void RackDaisySynth::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || !impl)
    {
        float m = currentTelemetryMeter.load(std::memory_order_relaxed);
        currentTelemetryMeter.store(m * 0.85f, std::memory_order_relaxed);
        return;
    }

    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

    const int model = juce::jlimit(0, 9, static_cast<int>(std::round(modelIdx.load(std::memory_order_relaxed))));
    const float str = juce::jlimit(0.0f, 1.0f, structurePct.load(std::memory_order_relaxed) * 0.01f);
    const float bri = juce::jlimit(0.0f, 1.0f, brightnessPct.load(std::memory_order_relaxed) * 0.01f);
    const float dmp = juce::jlimit(0.0f, 1.0f, dampingPct.load(std::memory_order_relaxed) * 0.01f);
    const float acc = juce::jlimit(0.0f, 1.0f, accentPct.load(std::memory_order_relaxed) * 0.01f);
    const float pOff = pitchSemi.load(std::memory_order_relaxed);
    const float outGain = juce::jlimit(0.0f, 1.5f, levelPct.load(std::memory_order_relaxed) * 0.011f);
    const float mix = juce::jlimit(0.0f, 1.0f, mixPct.load(std::memory_order_relaxed) * 0.01f);
    const float sr = static_cast<float>(std::max(8000.0, currentSampleRate));
    const float dt = 1.0f / sr;

#if defined(OWMB_HAS_DAISYSP)
    // Update continuous DaisySP model params
    for (auto& s : impl->strings)
    {
        s.SetStructure(str);
        s.SetBrightness(bri);
        s.SetDamping(dmp);
    }
    for (auto& m : impl->modals)
    {
        m.SetStructure(str);
        m.SetBrightness(bri);
        m.SetDamping(dmp);
    }
    impl->kick.SetTone(bri);
    impl->kick.SetDecay(dmp);
    impl->kick.SetSelfFmAmount(str * 0.85f);
    impl->snare.SetTone(bri);
    impl->snare.SetDecay(dmp);
    impl->snare.SetSnappy(str);
    impl->hihat.SetTone(bri);
    impl->hihat.SetDecay(dmp);
    impl->hihat.SetNoisiness(str);
#endif

    // Drain MIDI triggers
    if (triggerLock.tryEnter())
    {
        for (int i = 0; i < pendingTriggerCount; ++i)
        {
            const auto& t = pendingTriggers[static_cast<size_t>(i)];
            if (!t.isNoteOn)
            {
                for (auto& cv : impl->customVoices)
                {
                    if (t.note < 0 || cv.midiNote == t.note)
                        cv.gateOpen = false;
                }
                continue;
            }

            const float freq = 440.0f * std::pow(2.0f, (static_cast<float>(t.note) + pOff - 69.0f) / 12.0f);
            const float effAcc = juce::jlimit(0.05f, 1.0f, acc * t.velocity);

            if (model >= 5)
            {
                auto& cv = impl->customVoices[static_cast<size_t>(impl->nextCustomVoice)];
                impl->nextCustomVoice = (impl->nextCustomVoice + 1) % DaisyImpl::kNumPolyVoices;
                cv.reset();
                cv.active = true;
                cv.gateOpen = true;
                cv.midiNote = t.note;
                cv.freq = juce::jlimit(32.0f, 3600.0f, freq);
                cv.velocity = effAcc;
                if (model == 5 || model == 6)
                    cv.envLevel = 0.02f;
                else
                    cv.envLevel = 1.0f;
            }
#if defined(OWMB_HAS_DAISYSP)
            else if (model == 0) // Karplus String
            {
                auto& v = impl->strings[static_cast<size_t>(impl->nextStringVoice)];
                impl->nextStringVoice = (impl->nextStringVoice + 1) % DaisyImpl::kNumPolyVoices;
                v.SetFreq(juce::jlimit(32.0f, 4000.0f, freq));
                v.SetAccent(effAcc);
                v.Trig();
            }
            else if (model == 1) // Modal Resonator
            {
                auto& v = impl->modals[static_cast<size_t>(impl->nextModalVoice)];
                impl->nextModalVoice = (impl->nextModalVoice + 1) % DaisyImpl::kNumPolyVoices;
                v.SetFreq(juce::jlimit(32.0f, 5000.0f, freq));
                v.SetAccent(effAcc);
                v.Trig();
            }
            else if (model == 2) // Analog Kick
            {
                impl->kick.SetFreq(juce::jlimit(28.0f, 220.0f, freq * 0.25f));
                impl->kick.SetAccent(effAcc);
                impl->kick.Trig();
            }
            else if (model == 3) // Analog Snare
            {
                impl->snare.SetFreq(juce::jlimit(90.0f, 600.0f, freq * 0.65f));
                impl->snare.SetAccent(effAcc);
                impl->snare.Trig();
            }
            else if (model == 4) // Metallic Hi-Hat
            {
                impl->hihat.SetFreq(juce::jlimit(180.0f, 2400.0f, freq));
                impl->hihat.SetAccent(effAcc);
                impl->hihat.Trig();
            }
#endif
        }
        pendingTriggerCount = 0;
        triggerLock.exit();
    }

    float* chL = buffer.getWritePointer(0);
    float* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;
    float peak = 0.0f;

    for (int s = 0; s < numSamples; ++s)
    {
        float sigL = 0.0f;
        float sigR = 0.0f;

        if (model >= 5)
        {
            const float twoPi = juce::MathConstants<float>::twoPi;
            for (int i = 0; i < DaisyImpl::kNumPolyVoices; ++i)
            {
                auto& cv = impl->customVoices[static_cast<size_t>(i)];
                if (!cv.active)
                    continue;

                float vOut = 0.0f;
                const float n = impl->nextNoise();

                if (model == 5) // Waveguide Flute
                {
                    const float atkRate = dt / 0.045f;
                    const float relRate = std::exp(-dt / (0.09f + 0.35f * dmp));
                    if (cv.gateOpen)
                        cv.envLevel = std::min(1.0f, cv.envLevel + atkRate);
                    else
                        cv.envLevel *= relRate;

                    if (!cv.gateOpen && cv.envLevel < 0.001f)
                    {
                        cv.active = false;
                        continue;
                    }

                    cv.vibPhase += 5.2f * dt;
                    if (cv.vibPhase >= 1.0f) cv.vibPhase -= 1.0f;
                    const float vib = 1.0f + 0.0065f * std::sin(twoPi * cv.vibPhase) * juce::jlimit(0.0f, 1.0f, cv.ageSec * 2.0f);
                    const float dSamp = sr / std::max(40.0f, cv.freq * vib);
                    const float bore = cv.readDelayFrac(dSamp);
                    const float jetIn = (cv.envLevel * 0.65f + n * (0.06f + 0.24f * str) * cv.envLevel) - bore * 0.52f;
                    const float jet = juce::jlimit(-1.2f, 1.2f, jetIn - (jetIn * jetIn * jetIn) * 0.333f);
                    const float lpAlpha = 0.18f + 0.52f * bri;
                    cv.lpState += lpAlpha * ((bore * 0.86f + jet * 0.42f) - cv.lpState);
                    cv.delayBuf[static_cast<size_t>(cv.writeIdx)] = std::tanh(cv.lpState * 1.15f);
                    cv.writeIdx = (cv.writeIdx + 1) % DaisyImpl::kMaxDelayLen;
                    vOut = cv.lpState * cv.velocity * cv.envLevel * 0.85f;
                }
                else if (model == 6) // Bowed String
                {
                    const float atkRate = dt / (0.09f + 0.22f * (1.0f - bri));
                    const float relRate = std::exp(-dt / (0.14f + 0.65f * dmp));
                    if (cv.gateOpen)
                        cv.envLevel = std::min(1.0f, cv.envLevel + atkRate);
                    else
                        cv.envLevel *= relRate;

                    if (!cv.gateOpen && cv.envLevel < 0.001f)
                    {
                        cv.active = false;
                        continue;
                    }

                    cv.vibPhase += 4.8f * dt;
                    if (cv.vibPhase >= 1.0f) cv.vibPhase -= 1.0f;
                    const float vib = 1.0f + 0.008f * std::sin(twoPi * cv.vibPhase) * juce::jlimit(0.0f, 1.0f, cv.ageSec * 1.6f);
                    const float dSamp = sr / std::max(32.0f, cv.freq * vib);
                    const float strOut = cv.readDelayFrac(dSamp);
                    const float bowVel = (0.35f + 0.55f * str) * cv.envLevel + n * 0.035f * cv.envLevel;
                    const float delta = bowVel - strOut;
                    // Smooth bow-string friction reflection table
                    const float friction = delta / (1.0f + 4.5f * delta * delta);
                    const float dampAlpha = 0.12f + 0.45f * bri;
                    cv.lpState += dampAlpha * ((strOut * (0.94f + 0.04f * dmp) + friction * 0.68f) - cv.lpState);
                    cv.delayBuf[static_cast<size_t>(cv.writeIdx)] = std::tanh(cv.lpState);
                    cv.writeIdx = (cv.writeIdx + 1) % DaisyImpl::kMaxDelayLen;
                    // Subtle wooden body resonance
                    cv.hpState += 0.08f * (cv.lpState - cv.hpState);
                    vOut = (cv.lpState * 0.72f + (cv.lpState - cv.hpState) * 0.48f) * cv.velocity * cv.envLevel * 0.95f;
                }
                else if (model == 7) // Tubular Bell / Gong (6-mode inharmonic metal)
                {
                    const float baseDec = 0.8f + 3.8f * dmp;
                    if (cv.ageSec > baseDec * 3.0f)
                    {
                        cv.active = false;
                        continue;
                    }
                    const float r1 = 1.00f;
                    const float r2 = 2.00f + 0.18f * str;
                    const float r3 = 2.76f + 0.35f * str;
                    const float r4 = 4.07f + 0.62f * str;
                    const float r5 = 5.40f + 0.85f * str;
                    const float r6 = 6.72f + 1.10f * str;
                    cv.phase1 = std::fmod(cv.phase1 + cv.freq * r1 * dt, 1.0f);
                    cv.phase2 = std::fmod(cv.phase2 + cv.freq * r2 * dt, 1.0f);
                    cv.phase3 = std::fmod(cv.phase3 + cv.freq * r3 * dt, 1.0f);
                    cv.phase4 = std::fmod(cv.phase4 + cv.freq * r4 * dt, 1.0f);
                    cv.phase5 = std::fmod(cv.phase5 + cv.freq * r5 * dt, 1.0f);
                    cv.phase6 = std::fmod(cv.phase6 + cv.freq * r6 * dt, 1.0f);
                    const float t = cv.ageSec / baseDec;
                    const float m1 = std::sin(twoPi * cv.phase1) * std::exp(-t * 1.1f);
                    const float m2 = std::sin(twoPi * cv.phase2) * std::exp(-t * 1.9f) * (0.45f + 0.25f * bri);
                    const float m3 = std::sin(twoPi * cv.phase3) * std::exp(-t * 2.5f) * (0.35f + 0.25f * bri);
                    const float m4 = std::sin(twoPi * cv.phase4) * std::exp(-t * 3.4f) * (0.28f * bri);
                    const float m5 = std::sin(twoPi * cv.phase5) * std::exp(-t * 4.6f) * (0.22f * bri);
                    const float m6 = std::sin(twoPi * cv.phase6) * std::exp(-t * 6.0f) * (0.16f * bri);
                    const float click = n * std::exp(-cv.ageSec * 110.0f) * 0.25f;
                    vOut = (m1 * 0.6f + m2 + m3 + m4 + m5 + m6 + click) * cv.velocity * 0.48f;
                }
                else if (model == 8) // Kalimba / Mbira (struck tine)
                {
                    const float dec = 0.25f + 1.45f * dmp;
                    if (cv.ageSec > dec * 2.8f)
                    {
                        cv.active = false;
                        continue;
                    }
                    const float t = cv.ageSec / dec;
                    cv.phase1 = std::fmod(cv.phase1 + cv.freq * dt, 1.0f);
                    cv.phase2 = std::fmod(cv.phase2 + cv.freq * (2.75f + 0.35f * str) * dt, 1.0f);
                    cv.phase3 = std::fmod(cv.phase3 + cv.freq * (5.40f + 0.50f * str) * dt, 1.0f);
                    const float fund = std::sin(twoPi * cv.phase1) * std::exp(-t * 2.0f);
                    const float ot1  = std::sin(twoPi * cv.phase2) * std::exp(-t * 6.5f) * (0.25f + 0.45f * bri);
                    const float ot2  = std::sin(twoPi * cv.phase3) * std::exp(-t * 14.0f) * (0.18f * bri);
                    const float nail = n * std::exp(-cv.ageSec * 180.0f) * (0.18f + 0.28f * bri);
                    vOut = (fund * 0.9f + ot1 + ot2 + nail) * cv.velocity * 0.65f;
                }
                else if (model == 9) // Frame Drum / Taiko
                {
                    const float dec = 0.22f + 1.35f * dmp;
                    if (cv.ageSec > dec * 2.6f)
                    {
                        cv.active = false;
                        continue;
                    }
                    const float t = cv.ageSec / dec;
                    const float pitchDrop = 1.0f + (0.65f + 0.55f * str) * std::exp(-cv.ageSec * 22.0f);
                    const float fBase = juce::jlimit(32.0f, 320.0f, cv.freq * 0.42f) * pitchDrop;
                    cv.phase1 = std::fmod(cv.phase1 + fBase * dt, 1.0f);
                    cv.phase2 = std::fmod(cv.phase2 + fBase * 1.59f * dt, 1.0f);
                    cv.phase3 = std::fmod(cv.phase3 + fBase * 2.14f * dt, 1.0f);
                    const float skin1 = std::sin(twoPi * cv.phase1) * std::exp(-t * 2.6f);
                    const float skin2 = std::sin(twoPi * cv.phase2) * std::exp(-t * 5.2f) * (0.25f + 0.35f * str);
                    const float skin3 = std::sin(twoPi * cv.phase3) * std::exp(-t * 8.4f) * (0.18f * bri);
                    const float mallet = n * std::exp(-cv.ageSec * 55.0f) * (0.35f + 0.35f * bri);
                    vOut = (skin1 * 0.95f + skin2 + skin3 + mallet) * cv.velocity * 0.72f;
                }

                cv.ageSec += dt;
                const float pan = (i % 2 == 0) ? 0.85f : 0.55f;
                sigL += vOut * pan;
                sigR += vOut * (1.4f - pan);
            }
        }
#if defined(OWMB_HAS_DAISYSP)
        else if (model == 0)
        {
            for (int i = 0; i < DaisyImpl::kNumPolyVoices; ++i)
            {
                const float vOut = impl->strings[static_cast<size_t>(i)].Process() * 0.55f;
                const float pan = (i % 2 == 0) ? 0.85f : 0.55f;
                sigL += vOut * pan;
                sigR += vOut * (1.4f - pan);
            }
        }
        else if (model == 1)
        {
            for (int i = 0; i < DaisyImpl::kNumPolyVoices; ++i)
            {
                const float vOut = impl->modals[static_cast<size_t>(i)].Process() * 0.5f;
                const float pan = (i % 2 == 0) ? 0.85f : 0.55f;
                sigL += vOut * pan;
                sigR += vOut * (1.4f - pan);
            }
        }
        else if (model == 2)
        {
            const float k = impl->kick.Process();
            sigL = sigR = k;
        }
        else if (model == 3)
        {
            const float sn = impl->snare.Process();
            sigL = sigR = sn;
        }
        else if (model == 4)
        {
            const float hh = impl->hihat.Process();
            sigL = sigR = hh;
        }
#endif

        const float wetL = std::tanh(sigL * outGain);
        const float wetR = std::tanh(sigR * outGain);

        const float dryL = chL[s];
        chL[s] = dryL * (1.0f - mix) + wetL * mix;
        if (chR != nullptr)
        {
            const float dryR = chR[s];
            chR[s] = dryR * (1.0f - mix) + wetR * mix;
        }

        peak = std::max(peak, std::max(std::abs(wetL), std::abs(wetR)));
    }

    const float prevMeter = currentTelemetryMeter.load(std::memory_order_relaxed);
    currentTelemetryMeter.store(std::max(peak, prevMeter * 0.85f), std::memory_order_relaxed);
}

// ─────────────────────────────────────────────────────────────────────────────
//  29. TinySoundFont (tsf.h) Zero-Extraction SF2 Player (MIDI-Controlled)
// ─────────────────────────────────────────────────────────────────────────────
struct RackTinySoundFont::TsfImpl
{
#if defined(OWMB_HAS_TSF)
    tsf* synth { nullptr };
#endif
    juce::String filePath;
    juce::String displayName { "No SF2 Loaded" };
    juce::StringArray presetNames;
    int activePreset { 0 };
    double sampleRate { 44100.0 };

    ~TsfImpl()
    {
        close();
    }

    void close()
    {
#if defined(OWMB_HAS_TSF)
        if (synth != nullptr)
        {
            tsf_close(synth);
            synth = nullptr;
        }
#endif
        presetNames.clear();
        activePreset = 0;
    }
};

RackTinySoundFont::RackTinySoundFont()
    : impl(std::make_unique<TsfImpl>())
{
    prepare(44100.0, 512);
}

RackTinySoundFont::~RackTinySoundFont() = default;

void RackTinySoundFont::prepare(double sampleRate, int maxBlockSize)
{
    currentSampleRate = std::max(8000.0, sampleRate);
    renderInterleaved.resize(static_cast<size_t>(std::max(512, maxBlockSize)) * 2, 0.0f);

    const juce::SpinLock::ScopedLockType sl(tsfLock);
    if (impl)
    {
        impl->sampleRate = currentSampleRate;
#if defined(OWMB_HAS_TSF)
        if (impl->synth != nullptr)
            tsf_set_output(impl->synth, TSF_STEREO_INTERLEAVED, static_cast<int>(currentSampleRate), 0.0f);
#endif
    }
    reset();
}

void RackTinySoundFont::reset()
{
    currentTelemetryMeter.store(0.0f, std::memory_order_relaxed);
    {
        const juce::SpinLock::ScopedLockType ml(midiLock);
        pendingMidiCount = 0;
    }
    if (tsfLock.tryEnter())
    {
#if defined(OWMB_HAS_TSF)
        if (impl && impl->synth != nullptr)
            tsf_note_off_all(impl->synth);
#endif
        tsfLock.exit();
    }
}

bool RackTinySoundFont::loadSf2FromFile(const juce::File& file)
{
    if (!file.existsAsFile())
        return false;

#if defined(OWMB_HAS_TSF)
    tsf* loaded = tsf_load_filename(file.getFullPathName().toRawUTF8());
    if (loaded == nullptr)
        return false;

    tsf_set_output(loaded, TSF_STEREO_INTERLEAVED, static_cast<int>(std::max(8000.0, currentSampleRate)), 0.0f);
    tsf_set_max_voices(loaded, 64);

    juce::StringArray names;
    const int count = tsf_get_presetcount(loaded);
    for (int i = 0; i < count; ++i)
    {
        const char* pName = tsf_get_presetname(loaded, i);
        names.add(pName != nullptr && pName[0] != '\0' ? juce::String::fromUTF8(pName)
                                                       : ("Preset " + juce::String(i + 1)));
    }
    if (names.isEmpty())
        names.add(file.getFileNameWithoutExtension());

    const juce::SpinLock::ScopedLockType sl(tsfLock);
    impl->close();
    impl->synth = loaded;
    impl->filePath = file.getFullPathName();
    impl->displayName = file.getFileNameWithoutExtension();
    impl->presetNames = names;
    impl->activePreset = 0;
    presetParam.store(0.0f, std::memory_order_relaxed);
    return true;
#else
    juce::ignoreUnused(file);
    return false;
#endif
}

juce::String RackTinySoundFont::getSf2FilePath() const
{
    const juce::SpinLock::ScopedLockType sl(tsfLock);
    return impl ? impl->filePath : juce::String();
}

juce::String RackTinySoundFont::getSf2DisplayName() const
{
    const juce::SpinLock::ScopedLockType sl(tsfLock);
    return impl ? impl->displayName : juce::String("No SF2 Loaded");
}

std::vector<EffectParamInfo> RackTinySoundFont::getParameterInfos() const
{
    return {
        { "transpose", "Transpose", -24.0f, 24.0f,   0.0f, " st", true },
        { "gain",      "Gain",      -24.0f, 12.0f,   0.0f, " dB" },
        { "mix",       "Mix",         0.0f, 100.0f, 100.0f, "%" }
    };
}

void RackTinySoundFont::setParameter(const juce::String& paramId, float value)
{
    if (paramId == "transpose") transposeSemi.store(juce::jlimit(-24.0f, 24.0f, value), std::memory_order_relaxed);
    else if (paramId == "gain") gainDb.store(juce::jlimit(-24.0f, 12.0f, value), std::memory_order_relaxed);
    else if (paramId == "mix")  mixPct.store(juce::jlimit(0.0f, 100.0f, value), std::memory_order_relaxed);
}

float RackTinySoundFont::getParameter(const juce::String& paramId) const
{
    if (paramId == "transpose") return transposeSemi.load(std::memory_order_relaxed);
    if (paramId == "gain")      return gainDb.load(std::memory_order_relaxed);
    if (paramId == "mix")       return mixPct.load(std::memory_order_relaxed);
    return 0.0f;
}

juce::StringArray RackTinySoundFont::getPresetNames() const
{
    const juce::SpinLock::ScopedLockType sl(tsfLock);
    if (impl && !impl->presetNames.isEmpty())
        return impl->presetNames;
    return { "Drop or Load .sf2..." };
}

void RackTinySoundFont::loadPreset(int presetIndex)
{
    const juce::SpinLock::ScopedLockType sl(tsfLock);
    if (!impl || impl->presetNames.isEmpty())
        return;
    const int idx = juce::jlimit(0, impl->presetNames.size() - 1, presetIndex);
    impl->activePreset = idx;
    presetParam.store(static_cast<float>(idx), std::memory_order_relaxed);
#if defined(OWMB_HAS_TSF)
    if (impl->synth != nullptr)
        tsf_note_off_all(impl->synth);
#endif
}

void RackTinySoundFont::processMidiBlock(juce::MidiBuffer& midiMessages,
                                         int /*numSamples*/,
                                         double /*sampleRate*/)
{
    for (const auto meta : midiMessages)
    {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn())
        {
            if (midiLock.tryEnter())
            {
                if (pendingMidiCount < kMaxPendingMidi)
                    pendingMidi[static_cast<size_t>(pendingMidiCount++)] = { 0, msg.getNoteNumber(), msg.getFloatVelocity() };
                midiLock.exit();
            }
        }
        else if (msg.isNoteOff())
        {
            if (midiLock.tryEnter())
            {
                if (pendingMidiCount < kMaxPendingMidi)
                    pendingMidi[static_cast<size_t>(pendingMidiCount++)] = { 1, msg.getNoteNumber(), 0.0f };
                midiLock.exit();
            }
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            if (midiLock.tryEnter())
            {
                if (pendingMidiCount < kMaxPendingMidi)
                    pendingMidi[static_cast<size_t>(pendingMidiCount++)] = { 2, 0, 0.0f };
                midiLock.exit();
            }
        }
        else if (msg.isPitchWheel())
        {
            const float norm = (static_cast<float>(msg.getPitchWheelValue()) - 8192.0f) / 8192.0f;
            if (midiLock.tryEnter())
            {
                if (pendingMidiCount < kMaxPendingMidi)
                    pendingMidi[static_cast<size_t>(pendingMidiCount++)] = { 3, 0, norm };
                midiLock.exit();
            }
        }
    }
}

void RackTinySoundFont::process(juce::AudioBuffer<float>& buffer)
{
    if (isBypassed.load(std::memory_order_relaxed) || !impl)
    {
        float m = currentTelemetryMeter.load(std::memory_order_relaxed);
        currentTelemetryMeter.store(m * 0.85f, std::memory_order_relaxed);
        return;
    }

    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return;

#if defined(OWMB_HAS_TSF)
    const int tr = static_cast<int>(std::round(transposeSemi.load(std::memory_order_relaxed)));
    const float outGain = juce::Decibels::decibelsToGain(gainDb.load(std::memory_order_relaxed));
    const float mix = juce::jlimit(0.0f, 1.0f, mixPct.load(std::memory_order_relaxed) * 0.01f);

    if (static_cast<int>(renderInterleaved.size()) < numSamples * 2)
        renderInterleaved.resize(static_cast<size_t>(numSamples) * 2, 0.0f);

    float peak = 0.0f;
    if (tsfLock.tryEnter())
    {
        if (impl->synth != nullptr)
        {
            const int activePreset = impl->activePreset;

            if (midiLock.tryEnter())
            {
                for (int i = 0; i < pendingMidiCount; ++i)
                {
                    const auto& e = pendingMidi[static_cast<size_t>(i)];
                    const int mappedNote = juce::jlimit(0, 127, e.note + tr);
                    if (e.type == 0)
                        tsf_note_on(impl->synth, activePreset, mappedNote, e.value);
                    else if (e.type == 1)
                        tsf_note_off(impl->synth, activePreset, mappedNote);
                    else if (e.type == 2)
                        tsf_note_off_all(impl->synth);
                    else if (e.type == 3)
                        tsf_channel_set_pitchwheel(impl->synth, 0, static_cast<int>((e.value * 8192.0f) + 8192.0f));
                }
                pendingMidiCount = 0;
                midiLock.exit();
            }

            std::fill(renderInterleaved.begin(), renderInterleaved.begin() + static_cast<ptrdiff_t>(numSamples * 2), 0.0f);
            tsf_render_float(impl->synth, renderInterleaved.data(), numSamples, 0);

            float* chL = buffer.getWritePointer(0);
            float* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;
            for (int s = 0; s < numSamples; ++s)
            {
                const float wetL = renderInterleaved[static_cast<size_t>(s * 2)] * outGain;
                const float wetR = renderInterleaved[static_cast<size_t>(s * 2 + 1)] * outGain;
                chL[s] = chL[s] * (1.0f - mix) + wetL * mix;
                if (chR != nullptr)
                    chR[s] = chR[s] * (1.0f - mix) + wetR * mix;
                peak = std::max(peak, std::max(std::abs(wetL), std::abs(wetR)));
            }
        }
        tsfLock.exit();
    }

    const float prevMeter = currentTelemetryMeter.load(std::memory_order_relaxed);
    currentTelemetryMeter.store(std::max(peak, prevMeter * 0.85f), std::memory_order_relaxed);
#else
    juce::ignoreUnused(buffer);
#endif
}

} // namespace openwav

