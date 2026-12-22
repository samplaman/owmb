#include "LorisResynthesizer.h"
#include <Analyzer.h>
#include <Synthesizer.h>
#include <PartialList.h>
#include <PartialUtils.h>
#include <Dilator.h>
#include <LinearEnvelope.h>
#include <cmath>
#include <algorithm>
#include <random>

namespace openwav
{

namespace
{

// Smoothed log-frequency spectral envelope (20 Hz .. 20 kHz across 96 1/8-octave bins)
struct SpectralFormantProfile
{
    static constexpr int NumBins = 96;
    static constexpr double MinHz = 20.0;
    static constexpr double MaxHz = 20000.0;
    std::array<double, NumBins> binAmp {};
    bool valid { false };

    static double hzToContinuousBin(double hz)
    {
        const double clamped = std::clamp(hz, MinHz, MaxHz);
        const double norm = std::log(clamped / MinHz) / std::log(MaxHz / MinHz);
        return std::clamp(norm * static_cast<double>(NumBins - 1), 0.0, static_cast<double>(NumBins - 1));
    }

    double sampleAt(double hz) const
    {
        if (!valid)
            return 1.0;
        const double pos = hzToContinuousBin(hz);
        const int i0 = std::clamp(static_cast<int>(std::floor(pos)), 0, NumBins - 1);
        const int i1 = std::min(NumBins - 1, i0 + 1);
        const double frac = pos - static_cast<double>(i0);
        return std::max(1e-6, binAmp[static_cast<size_t>(i0)] * (1.0 - frac) + binAmp[static_cast<size_t>(i1)] * frac);
    }

    static SpectralFormantProfile buildFromPartials(const Loris::PartialList& partials)
    {
        SpectralFormantProfile prof;
        std::array<double, NumBins> sumAmp {};
        std::array<int, NumBins> counts {};

        for (auto it = partials.begin(); it != partials.end(); ++it)
        {
            for (auto bp = it->begin(); bp != it->end(); ++bp)
            {
                const double f = bp.breakpoint().frequency();
                const double a = bp.breakpoint().amplitude();
                if (f >= MinHz && f <= MaxHz && a > 1e-6)
                {
                    const int bin = std::clamp(static_cast<int>(std::round(hzToContinuousBin(f))), 0, NumBins - 1);
                    sumAmp[static_cast<size_t>(bin)] = std::max(sumAmp[static_cast<size_t>(bin)], a);
                    counts[static_cast<size_t>(bin)]++;
                }
            }
        }

        // Fill empty bins by nearest neighbor, then apply 5-tap Gaussian-like smoothing so formants are smooth
        double lastVal = 1e-4;
        for (int b = 0; b < NumBins; ++b)
        {
            if (counts[static_cast<size_t>(b)] > 0)
                lastVal = sumAmp[static_cast<size_t>(b)];
            else
                sumAmp[static_cast<size_t>(b)] = lastVal;
        }
        for (int b = NumBins - 2; b >= 0; --b)
        {
            if (counts[static_cast<size_t>(b)] == 0)
                sumAmp[static_cast<size_t>(b)] = 0.5 * (sumAmp[static_cast<size_t>(b)] + sumAmp[static_cast<size_t>(b + 1)]);
        }

        for (int pass = 0; pass < 3; ++pass)
        {
            std::array<double, NumBins> smoothed = sumAmp;
            for (int b = 1; b < NumBins - 1; ++b)
            {
                smoothed[static_cast<size_t>(b)] =
                    0.25 * sumAmp[static_cast<size_t>(b - 1)]
                    + 0.50 * sumAmp[static_cast<size_t>(b)]
                    + 0.25 * sumAmp[static_cast<size_t>(b + 1)];
            }
            sumAmp = smoothed;
        }

        prof.binAmp = sumAmp;
        prof.valid = true;
        return prof;
    }
};

// Mutate a PartialList for a specific target pitch, velocity layer, RR index, harmonic mode, and time dilation
Loris::PartialList sculptNotePartials(
    const Loris::PartialList& basePartials,
    const SpectralFormantProfile& formantProfile,
    const LorisResynthesisConfig& config,
    double sourceFundamentalHz,
    double pitchRatio,
    double semitonesFromRoot,
    int velLayerIndex,
    int totalVelLayers,
    int rrIndex,
    int totalRrCount,
    int channelSide, // 0 = mono/left, 1 = right (for stereo partial spread)
    bool generateStereoFromMono)
{
    Loris::PartialList partials = basePartials;
    const double nyquistLimit = std::max(4000.0, config.sampleRate * 0.485);

    // 1. Non-Uniform Time Stretch / Key-Scaled Decay via Loris::Dilator
    double effStretch = std::clamp(static_cast<double>(config.timeStretchRatio), 0.25, 4.0);
    if (config.keyScaleDecay && !config.enableLooping)
    {
        // Acoustic string/piano decay scaling: higher notes decay faster, lower notes ring slightly longer
        const double keyFactor = std::pow(2.0, -semitonesFromRoot / 36.0);
        effStretch = std::clamp(effStretch * keyFactor, 0.25, 4.5);
    }

    if (std::abs(effStretch - 1.0) > 0.01 && !partials.empty())
    {
        auto span = Loris::PartialUtils::timeSpan(partials.begin(), partials.end());
        const double endT = std::max(0.02, span.second);
        Loris::Dilator dilator;
        dilator.insert(0.0, 0.0);
        if (config.preserveAttackTransient && endT > 0.09)
        {
            // Keep first 45ms attack transient crisp (1:1) and stretch sustain/decay tail
            const double atkEnd = std::min(0.045, endT * 0.30);
            const double targetTotal = std::max(atkEnd + 0.015, endT * effStretch);
            dilator.insert(atkEnd, atkEnd);
            dilator.insert(endT, targetTotal);
        }
        else
        {
            dilator.insert(endT, endT * effStretch);
        }
        for (auto it = partials.begin(); it != partials.end(); ++it)
            dilator.dilate(*it);
    }

    // 2. Breath / Noise Bandwidth Scaling
    if (std::abs(config.noisinessScale - 1.0f) > 0.01f)
    {
        Loris::PartialUtils::scaleNoiseRatio(
            partials.begin(), partials.end(),
            std::clamp(static_cast<double>(config.noisinessScale), 0.0, 2.5));
    }

    const double targetFundamentalHz = std::max(16.0, sourceFundamentalHz * pitchRatio);
    const double formantShiftRatio = std::pow(2.0, static_cast<double>(config.formantShiftSemitones) / 12.0);
    const double velNorm = (totalVelLayers <= 1)
        ? 1.0
        : (static_cast<double>(velLayerIndex) / static_cast<double>(totalVelLayers - 1)); // 0.0 (pp) .. 1.0 (ff)

    std::mt19937 rng(static_cast<uint32_t>(
        104729u
        + static_cast<uint32_t>(rrIndex * 7919)
        + static_cast<uint32_t>((velLayerIndex + 1) * 1301)
        + static_cast<uint32_t>(channelSide * 3571)
        + static_cast<uint32_t>(std::llround((semitonesFromRoot + 64.0) * 100.0))));
    std::uniform_real_distribution<double> uniNeg1To1(-1.0, 1.0);
    std::uniform_real_distribution<double> uniPhase(-3.14159265, 3.14159265);

    Loris::PartialList octaveShimmerExtras;
    int partialCounter = 0;

    for (auto it = partials.begin(); it != partials.end(); ++it, ++partialCounter)
    {
        const double avgSrcFreq = std::max(20.0, Loris::PartialUtils::weightedAvgFrequency(*it));
        const double approxHarmonic = std::max(1.0, avgSrcFreq / std::max(20.0, sourceFundamentalHz));
        const int nearestHarmInt = std::max(1, static_cast<int>(std::round(approxHarmonic)));

        // Round-robin organic micro-variations (subtle zero-centered detune, phase offset, harmonic micro-balance)
        double rrFreqMul = 1.0;
        double rrAmpMul = 1.0;
        double rrBwMul = 1.0;
        double rrPhaseDelta = 0.0;
        if (totalRrCount > 1)
        {
            // +/- 1.8 cents per partial (smaller on fundamental so tuning stays rock-solid)
            const double maxCents = (nearestHarmInt == 1) ? 0.45 : 1.85;
            const double cents = uniNeg1To1(rng) * maxCents;
            rrFreqMul = std::pow(2.0, cents / 1200.0);
            rrAmpMul = 1.0 + uniNeg1To1(rng) * ((nearestHarmInt == 1) ? 0.03 : 0.085);
            rrBwMul = std::clamp(1.0 + uniNeg1To1(rng) * 0.10, 0.5, 1.5);
            rrPhaseDelta = uniPhase(rng);
        }

        // Stereo Partial Spread (pan alternating upper harmonics L/R + subtle L/R unison micro-detune)
        double stereoAmpMul = 1.0;
        double stereoFreqMul = 1.0;
        if (config.stereoSpread > 0.005f)
        {
            const double sp = std::clamp(static_cast<double>(config.stereoSpread), 0.0, 1.0);
            if (nearestHarmInt > 1 && generateStereoFromMono)
            {
                // Keep fundamental centered; spread higher harmonics alternately L/R
                const double dir = (nearestHarmInt % 2 == 0) ? 1.0 : -1.0;
                const double harmWeight = std::clamp((approxHarmonic - 1.0) / 8.0, 0.0, 1.0);
                const double pan = dir * sp * 0.65 * harmWeight; // -0.65 .. +0.65
                const double angle = (pan + 1.0) * 0.25 * 3.14159265358979323846;
                stereoAmpMul = (channelSide == 0) ? (std::cos(angle) * 1.41421356) : (std::sin(angle) * 1.41421356);
            }
            const double sideSign = (channelSide == 0) ? -1.0 : 1.0;
            const double unisonCents = sideSign * sp * ((nearestHarmInt == 1) ? 0.6 : 1.8);
            stereoFreqMul = std::pow(2.0, unisonCents / 1200.0);
        }

        // Harmonic Sculpting Mode
        double harmonicAmpMul = 1.0;
        double inharmonicStretch = 1.0;
        switch (config.harmonicMode)
        {
            case 1: // Odd Harmonics (Hollow / Clarinet / Square)
                harmonicAmpMul = (nearestHarmInt % 2 == 1) ? 1.18 : 0.22;
                break;
            case 2: // Even Harmonics (Warm Organ / Triode)
                harmonicAmpMul = (nearestHarmInt == 1 || nearestHarmInt % 2 == 0) ? 1.16 : 0.42;
                break;
            case 3: // Pure Fundamental + Low Harmonics (Flute / Mellow)
                harmonicAmpMul = 1.0 / std::pow(approxHarmonic, 1.45);
                break;
            case 4: // Bell / Piano String Inharmonicity: sqrt(1 + B * k^2)
                inharmonicStretch = std::sqrt(1.0 + 0.00065 * approxHarmonic * approxHarmonic);
                break;
            default:
                break;
        }

        // Spectral Velocity Layer Sculpting (soft layers roll off upper harmonics naturally; ff adds brilliance)
        double velHarmonicMul = 1.0;
        double velGainMul = 1.0;
        if (totalVelLayers > 1)
        {
            const double rollOffExp = (1.0 - velNorm) * 1.30 - (velNorm * 0.12);
            velHarmonicMul = std::clamp(std::pow(std::max(1.0, approxHarmonic), -rollOffExp), 0.04, 1.35);
            velGainMul = 0.62 + 0.38 * velNorm;
        }

        for (auto bpIt = it->begin(); bpIt != it->end(); ++bpIt)
        {
            auto& bp = bpIt.breakpoint();
            const double origFreq = bp.frequency();
            const double newFreq = origFreq * pitchRatio * inharmonicStretch * rrFreqMul * stereoFreqMul;

            if (newFreq <= 15.0 || newFreq >= nyquistLimit)
            {
                bp.setAmplitude(0.0);
                continue;
            }

            double ampScale = rrAmpMul * stereoAmpMul * harmonicAmpMul * velHarmonicMul * velGainMul;

            // True Spectral Envelope Formant Preservation + Formant Shift
            if (config.preserveFormants || std::abs(config.formantShiftSemitones) > 0.05f)
            {
                const double envLookupHz = config.preserveFormants
                    ? (newFreq / formantShiftRatio)
                    : (origFreq / formantShiftRatio);
                const double origEnv = formantProfile.sampleAt(origFreq);
                const double targetEnv = formantProfile.sampleAt(envLookupHz);
                const double envRatio = std::clamp(targetEnv / std::max(1e-5, origEnv), 0.12, 4.0);
                // Blend 75% true formant envelope + 25% gentle tilt so extreme shifts stay musical & artifact-free
                const double gentleTilt = 1.0 / std::pow(std::max(0.25, pitchRatio), 0.25);
                ampScale *= (0.75 * envRatio + 0.25 * gentleTilt);
            }

            bp.setFrequency(newFreq);
            bp.setAmplitude(bp.amplitude() * ampScale);
            bp.setBandwidth(std::clamp(bp.bandwidth() * rrBwMul * (0.75 + 0.25 * velNorm), 0.0, 0.99));
            if (rrPhaseDelta != 0.0)
                bp.setPhase(bp.phase() + rrPhaseDelta);
        }

        // Mode 5: Octave Shimmer (+1 octave airy partial layer)
        if (config.harmonicMode == 5 && nearestHarmInt <= 10)
        {
            Loris::Partial shimmer = *it;
            for (auto bpIt = shimmer.begin(); bpIt != shimmer.end(); ++bpIt)
            {
                auto& bp = bpIt.breakpoint();
                const double f2 = bp.frequency() * 2.0015;
                if (f2 < nyquistLimit)
                {
                    bp.setFrequency(f2);
                    bp.setAmplitude(bp.amplitude() * 0.26);
                }
                else
                {
                    bp.setAmplitude(0.0);
                }
            }
            octaveShimmerExtras.push_back(shimmer);
        }
    }

    for (auto& sp : octaveShimmerExtras)
        partials.push_back(sp);

    // Ensure targetFundamentalHz isn't unused if referenced by future extensions
    (void)targetFundamentalHz;
    return partials;
}

} // namespace

LorisResynthesizer::LorisResynthesizer()
{
}

LorisResynthesizer::~LorisResynthesizer()
{
    cancel();
    if (workerThread && workerThread->joinable())
    {
        workerThread->join();
    }
}

void LorisResynthesizer::cancel()
{
    cancelRequested.store(true, std::memory_order_release);
}

int LorisResynthesizer::detectRootMidiNote(const juce::AudioBuffer<float>& buffer, double sampleRate)
{
    if (buffer.getNumSamples() < 512 || sampleRate <= 0.0)
        return 60; // Default C4

    const int numSamples = std::min(buffer.getNumSamples(), (int)(sampleRate * 2.0)); // up to 2s
    std::vector<float> mono(numSamples, 0.0f);

    const int numChannels = buffer.getNumChannels();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const float* readPtr = buffer.getReadPointer(ch);
        for (int i = 0; i < numSamples; ++i)
        {
            mono[i] += readPtr[i] / (float)numChannels;
        }
    }

    const int minLag = (int)(sampleRate / 2000.0);
    const int maxLag = (int)(sampleRate / 40.0);

    if (maxLag >= numSamples / 2)
        return 60;

    float maxCorrelation = -1.0f;
    int bestLag = -1;

    double energy0 = 0.0;
    for (int i = 0; i < numSamples / 2; ++i)
        energy0 += mono[i] * mono[i];

    if (energy0 < 1e-6)
        return 60;

    for (int lag = minLag; lag <= maxLag; ++lag)
    {
        double sum = 0.0;
        double energyLag = 0.0;
        for (int i = 0; i < numSamples / 2; ++i)
        {
            sum += mono[i] * mono[i + lag];
            energyLag += mono[i + lag] * mono[i + lag];
        }

        double norm = std::sqrt(energy0 * energyLag);
        if (norm > 1e-6)
        {
            float corr = (float)(sum / norm);
            if (corr > maxCorrelation)
            {
                maxCorrelation = corr;
                bestLag = lag;
            }
        }
    }

    if (bestLag > 0 && maxCorrelation > 0.45f)
    {
        double lagFine = bestLag;
        if (bestLag > minLag && bestLag < maxLag)
        {
            double y1 = 0, y2 = 0, y3 = 0;
            for (int i = 0; i < numSamples / 2; ++i)
            {
                y1 += mono[i] * mono[i + bestLag - 1];
                y2 += mono[i] * mono[i + bestLag];
                y3 += mono[i] * mono[i + bestLag + 1];
            }
            double denom = (y1 - 2.0 * y2 + y3);
            if (std::abs(denom) > 1e-9)
            {
                double delta = (y1 - y3) / (2.0 * denom);
                if (std::abs(delta) < 1.0)
                    lagFine += delta;
            }
        }

        double fundamentalHz = sampleRate / lagFine;
        if (fundamentalHz >= 20.0 && fundamentalHz <= 4000.0)
        {
            int midiNote = (int)std::round(69.0 + 12.0 * std::log2(fundamentalHz / 440.0));
            return std::clamp(midiNote, 0, 127);
        }
    }

    return 60; // Fallback C4
}

juce::String LorisResynthesizer::getMidiNoteName(int midiNoteNumber, bool includeOctave)
{
    static const char* const noteNames[] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };

    int note = ((midiNoteNumber % 12) + 12) % 12;
    int octave = (midiNoteNumber / 12) - 1;

    juce::String name = noteNames[note];
    if (includeOctave)
        name << octave;

    return name;
}

bool LorisResynthesizer::renderSingleNotePreview(const LorisResynthesisConfig& config,
                                                 int targetMidiNote,
                                                 juce::AudioBuffer<float>& outBuffer,
                                                 double& outSampleRate,
                                                 juce::String& outError)
{
    try
    {
        if (config.sourceBuffer.getNumSamples() <= 0 || config.sampleRate <= 0.0)
        {
            outError = "No source audio loaded for preview.";
            return false;
        }

        const double sr = config.sampleRate;
        outSampleRate = sr;
        const int srcChannels = config.sourceBuffer.getNumChannels();
        const int numSamples = config.sourceBuffer.getNumSamples();
        const double fundamentalHz = 440.0 * std::pow(2.0, (config.rootNote - 69) / 12.0);
        const double resolutionHz = (config.freqResolutionHz > 0.0) ? config.freqResolutionHz : std::clamp(fundamentalHz * 0.8, 25.0, 350.0);
        const double windowWidthHz = (config.windowWidthHz > 0.0) ? config.windowWidthHz : (resolutionHz * 2.0);
        const double freqDriftHz = (config.freqDriftHz > 0.0) ? config.freqDriftHz : (resolutionHz * 0.5);

        std::vector<Loris::PartialList> chPartials(static_cast<size_t>(srcChannels));
        std::vector<SpectralFormantProfile> chProfiles(static_cast<size_t>(srcChannels));
        for (int ch = 0; ch < srcChannels; ++ch)
        {
            std::vector<double> inAudio(static_cast<size_t>(numSamples));
            const float* rd = config.sourceBuffer.getReadPointer(ch);
            for (int i = 0; i < numSamples; ++i)
                inAudio[static_cast<size_t>(i)] = static_cast<double>(rd[i]);

            Loris::Analyzer analyzer(resolutionHz, windowWidthHz);
            analyzer.setFreqDrift(freqDriftHz);
            chPartials[static_cast<size_t>(ch)] = analyzer.analyze(inAudio, sr);
            chProfiles[static_cast<size_t>(ch)] = SpectralFormantProfile::buildFromPartials(chPartials[static_cast<size_t>(ch)]);
        }

        const bool stereoFromMono = (srcChannels == 1 && config.stereoSpread > 0.005f);
        const int outChannels = stereoFromMono ? 2 : srcChannels;
        const double semitones = static_cast<double>(targetMidiNote - config.rootNote);
        const double pitchRatio = std::pow(2.0, semitones / 12.0);
        const float gainScale = std::pow(10.0f, config.gainDb / 20.0f);

        LorisResynthesisConfig cfgCopy = config;
        cfgCopy.sampleRate = sr;

        std::vector<std::vector<double>> rendered(static_cast<size_t>(outChannels));
        size_t maxLen = 0;
        for (int ch = 0; ch < outChannels; ++ch)
        {
            const int srcCh = stereoFromMono ? 0 : ch;
            auto sculpted = sculptNotePartials(
                chPartials[static_cast<size_t>(srcCh)],
                chProfiles[static_cast<size_t>(srcCh)],
                cfgCopy, fundamentalHz, pitchRatio, semitones,
                std::max(0, config.velocityLayers - 1), std::max(1, config.velocityLayers),
                1, std::max(1, config.roundRobinCount),
                ch, stereoFromMono);

            std::vector<double> audio;
            Loris::Synthesizer synth(sr, audio);
            synth.synthesize(sculpted.begin(), sculpted.end());
            maxLen = std::max(maxLen, audio.size());
            rendered[static_cast<size_t>(ch)] = std::move(audio);
        }

        if (maxLen == 0)
        {
            outError = "Preview synthesis produced empty output.";
            return false;
        }

        outBuffer.setSize(outChannels, static_cast<int>(maxLen));
        outBuffer.clear();
        for (int ch = 0; ch < outChannels; ++ch)
        {
            float* wr = outBuffer.getWritePointer(ch);
            const auto& vec = rendered[static_cast<size_t>(ch)];
            for (size_t s = 0; s < vec.size(); ++s)
                wr[s] = juce::jlimit(-1.0f, 1.0f, static_cast<float>(vec[s]) * gainScale);
        }
        return true;
    }
    catch (const std::exception& e)
    {
        outError = e.what();
        return false;
    }
}

void LorisResynthesizer::startResynthesis(
    const LorisResynthesisConfig& config,
    std::function<void(float progress, const juce::String& statusText)> progressCallback,
    std::function<void(const std::vector<ResynthesizedZone>& zones, bool success, const juce::String& errorMsg)> completionCallback)
{
    if (processing.load(std::memory_order_relaxed))
    {
        if (completionCallback)
            completionCallback({}, false, "Resynthesis is already in progress.");
        return;
    }

    if (workerThread && workerThread->joinable())
    {
        workerThread->join();
    }

    cancelRequested.store(false, std::memory_order_release);
    processing.store(true, std::memory_order_release);

    workerThread = std::make_unique<std::thread>([this, config, progressCallback, completionCallback]() {
        runProcessing(config, progressCallback, completionCallback);
    });
}

void LorisResynthesizer::runProcessing(
    LorisResynthesisConfig config,
    std::function<void(float, const juce::String&)> progressCallback,
    std::function<void(const std::vector<ResynthesizedZone>&, bool, const juce::String&)> completionCallback)
{
    std::vector<ResynthesizedZone> resultZones;
    juce::String errorMessage;
    bool success = false;

    auto reportProgress = [progressCallback](float p, const juce::String& txt) {
        if (progressCallback)
        {
            juce::MessageManager::callAsync([progressCallback, p, txt]() {
                progressCallback(p, txt);
            });
        }
    };

    try
    {
        // 1. Prepare Audio Source Buffer
        juce::AudioBuffer<float> sourceBuf;
        double sr = config.sampleRate;

        if (config.sourceBuffer.getNumSamples() > 0)
        {
            sourceBuf.makeCopyOf(config.sourceBuffer);
        }
        else if (config.sourceFile.existsAsFile())
        {
            juce::AudioFormatManager formatMgr;
            formatMgr.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader(formatMgr.createReaderFor(config.sourceFile));
            if (reader != nullptr)
            {
                sourceBuf.setSize((int)reader->numChannels, (int)reader->lengthInSamples);
                reader->read(&sourceBuf, 0, (int)reader->lengthInSamples, 0, true, true);
                sr = reader->sampleRate;
            }
            else
            {
                throw std::runtime_error("Failed to read audio file: " + config.sourceFile.getFullPathName().toStdString());
            }
        }
        else
        {
            throw std::runtime_error("No valid audio source buffer or file provided.");
        }

        if (sourceBuf.getNumSamples() == 0 || sr <= 0.0)
            throw std::runtime_error("Invalid sample data or sample rate.");

        config.sampleRate = sr;

        // 2. Determine Root Note
        int rootNote = config.rootNote;
        if (config.autoDetectRoot)
        {
            reportProgress(0.05f, "Detecting root pitch...");
            rootNote = detectRootMidiNote(sourceBuf, sr);
        }

        double fundamentalHz = 440.0 * std::pow(2.0, (rootNote - 69) / 12.0);

        // 3. Configure Loris Analyzer & Extract Formant Envelopes
        double resolutionHz = (config.freqResolutionHz > 0.0) ? config.freqResolutionHz : std::clamp(fundamentalHz * 0.8, 25.0, 350.0);
        double windowWidthHz = (config.windowWidthHz > 0.0) ? config.windowWidthHz : (resolutionHz * 2.0);
        double freqDriftHz = (config.freqDriftHz > 0.0) ? config.freqDriftHz : (resolutionHz * 0.5);

        reportProgress(0.10f, "Analyzing partials & spectral formants (f0 = " + juce::String(fundamentalHz, 1) + " Hz)...");

        const int srcChannels = sourceBuf.getNumChannels();
        const int numSamples = sourceBuf.getNumSamples();

        std::vector<Loris::PartialList> channelPartials(static_cast<size_t>(srcChannels));
        std::vector<SpectralFormantProfile> channelProfiles(static_cast<size_t>(srcChannels));

        for (int ch = 0; ch < srcChannels; ++ch)
        {
            if (cancelRequested.load(std::memory_order_relaxed))
                throw std::runtime_error("Resynthesis cancelled by user.");

            std::vector<double> inAudio(static_cast<size_t>(numSamples));
            const float* chData = sourceBuf.getReadPointer(ch);
            for (int i = 0; i < numSamples; ++i)
                inAudio[static_cast<size_t>(i)] = static_cast<double>(chData[i]);

            Loris::Analyzer analyzer(resolutionHz, windowWidthHz);
            analyzer.setFreqDrift(freqDriftHz);

            channelPartials[static_cast<size_t>(ch)] = analyzer.analyze(inAudio, sr);
            channelProfiles[static_cast<size_t>(ch)] = SpectralFormantProfile::buildFromPartials(channelPartials[static_cast<size_t>(ch)]);
        }

        if (channelPartials[0].empty())
            throw std::runtime_error("Loris analysis produced no partials. Check input audio signal level.");

        // 4. Prepare Output Directory
        juce::File outDir = config.outputDirectory;
        if (!outDir.isDirectory())
        {
            outDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("OWMB_Loris_Resynth_" + juce::String(juce::Time::getMillisecondCounter()));
            outDir.createDirectory();
        }

        // 5. Generate Target Notes × Velocity Layers × Round-Robin Variations
        const int minN = std::clamp(config.minNote, 0, 127);
        const int maxN = std::clamp(config.maxNote, minN, 127);
        const int stride = std::max(1, config.noteStride);
        const int numVelLayers = std::clamp(config.velocityLayers, 1, 4);
        const int numRr = std::clamp(config.roundRobinCount, 1, 8);
        const bool stereoFromMono = (srcChannels == 1 && config.stereoSpread > 0.005f);
        const int outChannels = stereoFromMono ? 2 : srcChannels;
        const bool isRelLayer = (config.mapPlacementMode == 2);

        std::vector<int> targetNotes;
        for (int n = minN; n <= maxN; n += stride)
            targetNotes.push_back(n);

        // Compute non-overlapping MIDI velocity splits (0..127)
        std::vector<std::pair<int, int>> velSplits;
        for (int v = 0; v < numVelLayers; ++v)
        {
            const int vLo = (v == 0) ? 0 : (velSplits.back().second + 1);
            const int vHi = (v == numVelLayers - 1)
                ? 127
                : std::clamp(static_cast<int>(std::round(((v + 1) * 127.0) / numVelLayers)), vLo, 126);
            velSplits.push_back({ vLo, vHi });
        }

        const float gainScale = std::pow(10.0f, config.gainDb / 20.0f);
        const size_t totalJobs = targetNotes.size() * static_cast<size_t>(numVelLayers) * static_cast<size_t>(numRr);
        size_t completedJobs = 0;

        for (size_t idx = 0; idx < targetNotes.size(); ++idx)
        {
            const int midiNote = targetNotes[idx];
            const double semitones = static_cast<double>(midiNote - rootNote);
            const double pitchRatio = std::pow(2.0, semitones / 12.0);
            const juce::String noteName = getMidiNoteName(midiNote);

            int keyLow = (idx == 0) ? minN : (midiNote - (stride / 2));
            int keyHigh = (idx == targetNotes.size() - 1) ? maxN : (midiNote + ((stride - 1) / 2));
            keyLow = std::clamp(keyLow, 0, 127);
            keyHigh = std::clamp(keyHigh, keyLow, 127);

            for (int vIdx = 0; vIdx < numVelLayers; ++vIdx)
            {
                const int velLow = velSplits[static_cast<size_t>(vIdx)].first;
                const int velHigh = velSplits[static_cast<size_t>(vIdx)].second;

                for (int rr = 1; rr <= numRr; ++rr)
                {
                    if (cancelRequested.load(std::memory_order_relaxed))
                        throw std::runtime_error("Resynthesis cancelled by user.");

                    const float prog = 0.16f + 0.80f * (static_cast<float>(completedJobs) / static_cast<float>(std::max<size_t>(1, totalJobs)));
                    juce::String desc = "Synthesizing " + noteName;
                    if (numVelLayers > 1) desc += " [Vel " + juce::String(vIdx + 1) + "/" + juce::String(numVelLayers) + "]";
                    if (numRr > 1) desc += " [RR " + juce::String(rr) + "/" + juce::String(numRr) + "]";
                    reportProgress(prog, desc + " (" + juce::String(completedJobs + 1) + "/" + juce::String(static_cast<int>(totalJobs)) + ")...");

                    std::vector<std::vector<double>> synthesizedChannels(static_cast<size_t>(outChannels));
                    size_t maxLen = 0;

                    for (int ch = 0; ch < outChannels; ++ch)
                    {
                        const int srcCh = stereoFromMono ? 0 : ch;
                        Loris::PartialList notePartials = sculptNotePartials(
                            channelPartials[static_cast<size_t>(srcCh)],
                            channelProfiles[static_cast<size_t>(srcCh)],
                            config, fundamentalHz, pitchRatio, semitones,
                            vIdx, numVelLayers, rr, numRr, ch, stereoFromMono);

                        std::vector<double> renderedAudio;
                        Loris::Synthesizer synth(sr, renderedAudio);
                        synth.synthesize(notePartials.begin(), notePartials.end());

                        synthesizedChannels[static_cast<size_t>(ch)] = std::move(renderedAudio);
                        if (synthesizedChannels[static_cast<size_t>(ch)].size() > maxLen)
                            maxLen = synthesizedChannels[static_cast<size_t>(ch)].size();
                    }

                    ++completedJobs;
                    if (maxLen == 0)
                        continue;

                    juce::AudioBuffer<float> renderedBuffer(outChannels, static_cast<int>(maxLen));
                    renderedBuffer.clear();

                    for (int ch = 0; ch < outChannels; ++ch)
                    {
                        float* writePtr = renderedBuffer.getWritePointer(ch);
                        const auto& chData = synthesizedChannels[static_cast<size_t>(ch)];
                        for (size_t s = 0; s < chData.size(); ++s)
                            writePtr[s] = juce::jlimit(-1.0f, 1.0f, static_cast<float>(chData[s]) * gainScale);
                    }

                    double effLoopIn = 0.0;
                    double effLoopOut = 1.0;
                    double effCrossfadeMs = 0.0;
                    const bool applyLoop = config.enableLooping && !isRelLayer && maxLen > 32;

                    if (applyLoop)
                    {
                        if (config.hasSourceLoopPoints && (config.loopOutRatio - config.loopInRatio) > 0.005)
                        {
                            effLoopIn  = std::clamp(config.loopInRatio, 0.0, 0.99);
                            effLoopOut = std::clamp(config.loopOutRatio, effLoopIn + 0.005, 1.0);
                        }
                        else
                        {
                            const double totalDurSec = static_cast<double>(maxLen) / sr;
                            effLoopIn  = (totalDurSec >= 0.45) ? 0.16 : 0.06;
                            effLoopOut = (totalDurSec >= 0.45) ? 0.88 : 0.94;
                        }

                        const double loopDurMs = ((effLoopOut - effLoopIn) * static_cast<double>(maxLen) / sr) * 1000.0;
                        const double maxXfMs   = std::min(500.0, std::max(0.0, loopDurMs * 0.5));
                        effCrossfadeMs = std::clamp(config.loopCrossfadeMs, 0.0, maxXfMs);
                    }

                    juce::String cleanBaseName = config.baseSampleName.isEmpty() ? "LorisSample" : config.baseSampleName;
                    cleanBaseName = juce::File::createLegalFileName(cleanBaseName);

                    juce::String fileName = cleanBaseName + "_Loris_" + noteName + "_" + juce::String(midiNote);
                    if (numVelLayers > 1)
                        fileName += "_v" + juce::String(velLow) + "-" + juce::String(velHigh);
                    if (numRr > 1)
                        fileName += "_rr" + juce::String(rr);
                    if (isRelLayer)
                        fileName += "_rel";
                    fileName += ".wav";

                    juce::File noteFile = outDir.getChildFile(fileName);
                    noteFile.deleteFile();

                    {
                        juce::StringPairArray wavMeta;
                        wavMeta.set("MidiUnityNote", juce::String(midiNote));
                        if (applyLoop)
                        {
                            const int64_t ls = std::clamp<int64_t>(
                                static_cast<int64_t>(std::llround(effLoopIn * static_cast<double>(maxLen))),
                                0, static_cast<int64_t>(maxLen) - 2);
                            const int64_t le = std::clamp<int64_t>(
                                static_cast<int64_t>(std::llround(effLoopOut * static_cast<double>(maxLen))) - 1,
                                ls + 1, static_cast<int64_t>(maxLen) - 1);
                            wavMeta.set("NumSampleLoops", "1");
                            wavMeta.set("Loop0Identifier", "0");
                            wavMeta.set("Loop0Type", "0");
                            wavMeta.set("Loop0Start", juce::String(ls));
                            wavMeta.set("Loop0End", juce::String(le));
                            wavMeta.set("Loop0Fraction", "0");
                            wavMeta.set("Loop0PlayCount", "0");
                            if (effCrossfadeMs > 0.0)
                            {
                                wavMeta.set(juce::WavAudioFormat::riffInfoComment,
                                            "loop_crossfade=" + juce::String(effCrossfadeMs / 1000.0, 4));
                            }
                        }

                        std::unique_ptr<juce::FileOutputStream> outStream(noteFile.createOutputStream());
                        if (outStream != nullptr)
                        {
                            juce::WavAudioFormat wavFormat;
                            std::unique_ptr<juce::AudioFormatWriter> writer(
                                wavFormat.createWriterFor(outStream.get(), sr,
                                                          static_cast<unsigned int>(renderedBuffer.getNumChannels()),
                                                          24, wavMeta, 0));
                            if (writer != nullptr)
                            {
                                outStream.release();
                                writer->writeFromAudioSampleBuffer(renderedBuffer, 0, renderedBuffer.getNumSamples());
                                writer.reset();
                            }
                        }
                    }

                    ResynthesizedZone zone;
                    zone.audioFile = noteFile;
                    zone.sampleName = fileName;
                    zone.rootNote = midiNote;
                    zone.keyLow = keyLow;
                    zone.keyHigh = keyHigh;
                    zone.velLow = velLow;
                    zone.velHigh = velHigh;
                    zone.roundRobinIndex = rr;
                    zone.isReleaseTrigger = isRelLayer;
                    zone.mapPlacementMode = config.mapPlacementMode;
                    zone.sampleRate = sr;
                    zone.numChannels = outChannels;
                    zone.numSamples = static_cast<int>(maxLen);
                    zone.isLooping = applyLoop;
                    zone.loopMarkersSet = applyLoop;
                    zone.loopInRatio = applyLoop ? effLoopIn : 0.0;
                    zone.loopOutRatio = applyLoop ? effLoopOut : 1.0;
                    zone.loopCrossfadeMs = applyLoop ? effCrossfadeMs : 0.0;
                    resultZones.push_back(std::move(zone));
                }
            }
        }

        if (resultZones.empty())
            throw std::runtime_error("Failed to generate any valid resynthesized zones.");

        reportProgress(1.0f, "Loris resynthesis complete!");
        success = true;
    }
    catch (const std::exception& e)
    {
        errorMessage = e.what();
        success = false;
    }
    catch (...)
    {
        errorMessage = "Unknown error occurred during Loris resynthesis.";
        success = false;
    }

    processing.store(false, std::memory_order_release);

    if (completionCallback)
    {
        juce::MessageManager::callAsync([completionCallback, resultZones, success, errorMessage]() {
            completionCallback(resultZones, success, errorMessage);
        });
    }
}

bool LorisResynthesizer::generateRoundRobinTakesForZone(const RoundRobinSourceZone& src,
                                                        int additionalTakes,
                                                        int startingRrIndex,
                                                        const juce::File& outputDirectory,
                                                        std::vector<ResynthesizedZone>& outZones,
                                                        juce::String& outError,
                                                        float maxDetuneCents)
{
    try
    {
        if (!src.sourceFile.existsAsFile())
        {
            outError = "Source audio file not found: " + src.sourceFile.getFileName();
            return false;
        }
        if (additionalTakes <= 0)
        {
            outError = "Number of Round-Robin takes must be at least 1.";
            return false;
        }

        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(src.sourceFile));
        if (!reader || reader->lengthInSamples <= 0)
        {
            outError = "Could not decode audio file: " + src.sourceFile.getFileName();
            return false;
        }

        const double sr = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
        const int srcChannels = std::clamp(static_cast<int>(reader->numChannels), 1, 2);
        const int numSamples = static_cast<int>(std::min<int64_t>(reader->lengthInSamples, 48000LL * 120LL));

        juce::AudioBuffer<float> srcBuffer(srcChannels, numSamples);
        srcBuffer.clear();
        if (!reader->read(&srcBuffer, 0, numSamples, 0, true, srcChannels > 1))
        {
            outError = "Failed reading audio samples from: " + src.sourceFile.getFileName();
            return false;
        }

        const int rootNote = std::clamp(src.rootNote, 0, 127);
        const double fundamentalHz = 440.0 * std::pow(2.0, (rootNote - 69) / 12.0);
        const double resolutionHz = std::clamp(fundamentalHz * 0.8, 25.0, 350.0);
        const double windowWidthHz = resolutionHz * 2.0;
        const double freqDriftHz = resolutionHz * 0.5;

        // Analyze each channel once, then synthesize each RR variation from the partials
        std::vector<Loris::PartialList> chPartials(static_cast<size_t>(srcChannels));
        std::vector<SpectralFormantProfile> chProfiles(static_cast<size_t>(srcChannels));
        for (int ch = 0; ch < srcChannels; ++ch)
        {
            std::vector<double> inAudio(static_cast<size_t>(numSamples));
            const float* rd = srcBuffer.getReadPointer(ch);
            for (int i = 0; i < numSamples; ++i)
                inAudio[static_cast<size_t>(i)] = static_cast<double>(rd[i]);

            Loris::Analyzer analyzer(resolutionHz, windowWidthHz);
            analyzer.setFreqDrift(freqDriftHz);
            chPartials[static_cast<size_t>(ch)] = analyzer.analyze(inAudio, sr);
            chProfiles[static_cast<size_t>(ch)] = SpectralFormantProfile::buildFromPartials(chPartials[static_cast<size_t>(ch)]);
        }

        juce::File outDir = outputDirectory;
        if (outDir == juce::File())
        {
            outDir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                         .getChildFile("OpenWav")
                         .getChildFile("LorisBanks")
                         .getChildFile("RR_" + juce::String(juce::Time::currentTimeMillis()));
        }
        outDir.createDirectory();

        LorisResynthesisConfig cfg;
        cfg.sampleRate = sr;
        cfg.rootNote = rootNote;
        cfg.preserveFormants = true;
        cfg.preserveAttackTransient = true;
        cfg.noisinessScale = 1.0f;
        cfg.timeStretchRatio = 1.0f;
        cfg.stereoSpread = 0.0f;
        cfg.gainDb = 0.0f;

        const int startRr = std::max(2, startingRrIndex);
        const int totalRr = std::max(2, startRr + additionalTakes - 1);
        const juce::String baseStem = juce::File::createLegalFileName(
            src.sampleName.isNotEmpty()
                ? juce::File(src.sampleName).getFileNameWithoutExtension()
                : src.sourceFile.getFileNameWithoutExtension());

        for (int take = 0; take < additionalTakes; ++take)
        {
            const int rrIdx = startRr + take;
            std::vector<std::vector<double>> rendered(static_cast<size_t>(srcChannels));
            size_t maxLen = 0;

            for (int ch = 0; ch < srcChannels; ++ch)
            {
                auto sculpted = sculptNotePartials(
                    chPartials[static_cast<size_t>(ch)],
                    chProfiles[static_cast<size_t>(ch)],
                    cfg, fundamentalHz, /*pitchRatio=*/1.0, /*semitones=*/0.0,
                    /*velIdx=*/0, /*numVel=*/1,
                    rrIdx, totalRr, ch, /*stereoFromMono=*/false);

                std::vector<double> audio;
                Loris::Synthesizer synth(sr, audio);
                synth.synthesize(sculpted.begin(), sculpted.end());
                maxLen = std::max(maxLen, audio.size());
                rendered[static_cast<size_t>(ch)] = std::move(audio);
            }

            if (maxLen == 0)
                continue;

            juce::AudioBuffer<float> outBuf(srcChannels, static_cast<int>(maxLen));
            outBuf.clear();
            float peak = 0.0f;
            for (int ch = 0; ch < srcChannels; ++ch)
            {
                float* wr = outBuf.getWritePointer(ch);
                const auto& vec = rendered[static_cast<size_t>(ch)];
                for (size_t s = 0; s < vec.size(); ++s)
                {
                    const float v = static_cast<float>(vec[s]);
                    wr[s] = v;
                    peak = std::max(peak, std::abs(v));
                }
            }
            if (peak > 0.99f)
                outBuf.applyGain(0.99f / peak);

            const juce::String fileName = baseStem + "_LorisRR" + juce::String(rrIdx) + ".wav";
            const juce::File noteFile = outDir.getChildFile(fileName);
            noteFile.deleteFile();

            juce::StringPairArray wavMeta;
            wavMeta.set("MidiUnityNote", juce::String(rootNote));
            if (src.isLooping && src.loopMarkersSet && maxLen > 32)
            {
                const int64_t ls = std::clamp<int64_t>(
                    static_cast<int64_t>(std::llround(src.loopInRatio * static_cast<double>(maxLen))),
                    0, static_cast<int64_t>(maxLen) - 2);
                const int64_t le = std::clamp<int64_t>(
                    static_cast<int64_t>(std::llround(src.loopOutRatio * static_cast<double>(maxLen))) - 1,
                    ls + 1, static_cast<int64_t>(maxLen) - 1);
                wavMeta.set("NumSampleLoops", "1");
                wavMeta.set("Loop0Identifier", "0");
                wavMeta.set("Loop0Type", "0");
                wavMeta.set("Loop0Start", juce::String(ls));
                wavMeta.set("Loop0End", juce::String(le));
            }

            std::unique_ptr<juce::FileOutputStream> outStream(noteFile.createOutputStream());
            if (!outStream)
                continue;

            juce::WavAudioFormat wavFormat;
            std::unique_ptr<juce::AudioFormatWriter> writer(
                wavFormat.createWriterFor(outStream.get(), sr,
                                          static_cast<unsigned int>(srcChannels),
                                          24, wavMeta, 0));
            if (!writer)
                continue;

            outStream.release();
            writer->writeFromAudioSampleBuffer(outBuf, 0, outBuf.getNumSamples());
            writer.reset();

            ResynthesizedZone z;
            z.audioFile = noteFile;
            z.sampleName = fileName;
            z.rootNote = rootNote;
            z.keyLow = src.keyLow;
            z.keyHigh = src.keyHigh;
            z.velLow = src.velLow;
            z.velHigh = src.velHigh;
            z.roundRobinIndex = rrIdx;
            z.isReleaseTrigger = src.isReleaseTrigger;
            z.mapPlacementMode = 1; // Always append/layer — never replace existing map zones
            z.sampleRate = sr;
            z.numChannels = srcChannels;
            z.numSamples = static_cast<int>(maxLen);
            z.isLooping = src.isLooping;
            z.loopMarkersSet = src.loopMarkersSet;
            z.loopInRatio = src.loopInRatio;
            z.loopOutRatio = src.loopOutRatio;
            z.loopCrossfadeMs = src.loopCrossfadeMs;

            if (maxDetuneCents > 0.01f)
            {
                const float limit = std::clamp(maxDetuneCents, 0.0f, 50.0f);
                // Deterministic pseudo-random spread seeded per zone & RR index, alternating sign
                uint32_t seed = static_cast<uint32_t>(baseStem.hashCode())
                              ^ (static_cast<uint32_t>(rootNote) * 2654435761u)
                              ^ (static_cast<uint32_t>(rrIdx) * 40503u);
                seed ^= seed >> 13;
                seed *= 0x5bd1e995u;
                seed ^= seed >> 15;
                const float mag = 0.35f + 0.65f * (static_cast<float>(seed & 0xFFFFu) / 65535.0f);
                const float sign = ((take % 2) == 0) ? 1.0f : -1.0f;
                z.fineTuneCents = std::round(sign * mag * limit * 10.0f) * 0.1f;
            }

            outZones.push_back(std::move(z));
        }

        if (outZones.empty())
        {
            outError = "Loris RR generation produced no output for: " + src.sourceFile.getFileName();
            return false;
        }
        return true;
    }
    catch (const std::exception& e)
    {
        outError = e.what();
        return false;
    }
}

} // namespace openwav
