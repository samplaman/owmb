#include "WavetableConverter.h"
#include "LorisResynthesizer.h"
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>

namespace openwav
{

namespace
{

bool writeWavetableFile(const std::vector<std::vector<float>>& frames,
                        const juce::File& outputFile,
                        juce::String& outError)
{
    if (frames.empty())
    {
        outError = "No wavetable frames generated.";
        return false;
    }

    const int frameSize = WavetableConverter::kFrameSize;
    const int totalSamples = static_cast<int>(frames.size()) * frameSize;

    juce::AudioBuffer<float> buf(1, totalSamples);
    float* dst = buf.getWritePointer(0);
    for (size_t f = 0; f < frames.size(); ++f)
    {
        const auto& fr = frames[f];
        const int copyLen = std::min(frameSize, static_cast<int>(fr.size()));
        std::copy(fr.begin(), fr.begin() + copyLen, dst + static_cast<int>(f) * frameSize);
        if (copyLen < frameSize)
            std::fill(dst + static_cast<int>(f) * frameSize + copyLen,
                      dst + static_cast<int>(f + 1) * frameSize, 0.0f);
    }

    outputFile.getParentDirectory().createDirectory();
    if (outputFile.existsAsFile())
        outputFile.deleteFile();

    std::unique_ptr<juce::FileOutputStream> fos(outputFile.createOutputStream());
    if (!fos || !fos->openedOk())
    {
        outError = "Could not open output file: " + outputFile.getFullPathName();
        return false;
    }

    juce::WavAudioFormat wavFormat;
    juce::StringPairArray meta;
    // Standard wavetable comment hint (Serum/Vital compatible metadata)
    meta.set(juce::WavAudioFormat::riffInfoComment,
             "OWMB Wavetable: " + juce::String(frames.size()) + " frames x " + juce::String(frameSize) + " samples");

    std::unique_ptr<juce::AudioFormatWriter> writer(
        wavFormat.createWriterFor(fos.get(), 44100.0, 1, 24, meta, 0));
    if (!writer)
    {
        outError = "Failed to initialize WAV writer.";
        return false;
    }

    fos.release();
    if (!writer->writeFromAudioSampleBuffer(buf, 0, totalSamples))
    {
        outError = "Failed writing wavetable samples.";
        return false;
    }
    return true;
}

// Convert a single 2048-sample cycle to minimum/zero-phase sine-aligned form
// so every frame starts cleanly at 0 and morphs smoothly without phase cancellation.
void phaseAlignAndNormalizeFrame(std::vector<float>& frame,
                                 juce::dsp::FFT& fft,
                                 std::vector<float>& fftBuf)
{
    const int N = WavetableConverter::kFrameSize;
    const int numBins = N / 2 + 1;

    // Remove DC offset first
    double mean = 0.0;
    for (int i = 0; i < N; ++i)
        mean += frame[static_cast<size_t>(i)];
    mean /= static_cast<double>(N);

    std::fill(fftBuf.begin(), fftBuf.end(), 0.0f);
    for (int i = 0; i < N; ++i)
        fftBuf[static_cast<size_t>(i)] = static_cast<float>(frame[static_cast<size_t>(i)] - mean);

    fft.performRealOnlyForwardTransform(fftBuf.data(), true);

    // Zero DC bin and rebuild as a clean sine-phase harmonic series (0 at t=0, smooth morphing)
    fftBuf[0] = 0.0f;
    fftBuf[1] = 0.0f;
    constexpr int maxHarmonic = 512; // Limit extreme Nyquist-edge aliasing
    for (int b = 1; b < numBins; ++b)
    {
        const size_t ri = static_cast<size_t>(b * 2);
        if (b > maxHarmonic || b == numBins - 1)
        {
            fftBuf[ri] = 0.0f;
            fftBuf[ri + 1] = 0.0f;
        }
        else
        {
            const float re = fftBuf[ri];
            const float im = fftBuf[ri + 1];
            const float mag = std::sqrt(re * re + im * im);
            fftBuf[ri] = 0.0f;
            fftBuf[ri + 1] = -mag; // Pure sine phase: starts cleanly at 0 crossing
        }
    }

    fft.performRealOnlyInverseTransform(fftBuf.data());

    float peak = 0.0f;
    for (int i = 0; i < N; ++i)
    {
        frame[static_cast<size_t>(i)] = fftBuf[static_cast<size_t>(i)];
        peak = std::max(peak, std::abs(frame[static_cast<size_t>(i)]));
    }

    if (peak > 1.0e-6f)
    {
        const float target = juce::Decibels::decibelsToGain(-0.3f);
        const float g = target / peak;
        for (int i = 0; i < N; ++i)
            frame[static_cast<size_t>(i)] *= g;
    }
}

void interpolateFrames(const std::vector<float>& a,
                       const std::vector<float>& b,
                       int numIntermediate,
                       std::vector<std::vector<float>>& out)
{
    if (numIntermediate <= 0)
        return;

    const int N = WavetableConverter::kFrameSize;
    for (int k = 1; k <= numIntermediate; ++k)
    {
        const float t = static_cast<float>(k) / static_cast<float>(numIntermediate + 1);
        std::vector<float> mid(static_cast<size_t>(N), 0.0f);
        float peak = 0.0f;
        for (int i = 0; i < N; ++i)
        {
            const float v = a[static_cast<size_t>(i)] * (1.0f - t) + b[static_cast<size_t>(i)] * t;
            mid[static_cast<size_t>(i)] = v;
            peak = std::max(peak, std::abs(v));
        }
        if (peak > 1.0e-6f)
        {
            const float g = juce::Decibels::decibelsToGain(-0.3f) / peak;
            for (int i = 0; i < N; ++i)
                mid[static_cast<size_t>(i)] *= g;
        }
        out.push_back(std::move(mid));
    }
}

} // namespace

bool WavetableConverter::extractPhaseAlignedFrames(const juce::File& audioFile,
                                                   int rootNoteHint,
                                                   int numFrames,
                                                   std::vector<std::vector<float>>& outFrames,
                                                   juce::String& outError)
{
    outFrames.clear();
    if (!audioFile.existsAsFile())
    {
        outError = "Audio file not found: " + audioFile.getFileName();
        return false;
    }

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(audioFile));
    if (!reader || reader->lengthInSamples < 32)
    {
        outError = "Could not decode audio file: " + audioFile.getFileName();
        return false;
    }

    const double sr = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
    const int numCh = std::clamp(static_cast<int>(reader->numChannels), 1, 2);
    const int totalSamples = static_cast<int>(std::min<int64_t>(reader->lengthInSamples, 48000LL * 60LL));

    juce::AudioBuffer<float> buf(numCh, totalSamples);
    buf.clear();
    if (!reader->read(&buf, 0, totalSamples, 0, true, numCh > 1))
    {
        outError = "Failed reading samples from: " + audioFile.getFileName();
        return false;
    }

    // Build mono sum for cycle extraction
    std::vector<float> mono(static_cast<size_t>(totalSamples), 0.0f);
    const float invCh = 1.0f / static_cast<float>(numCh);
    float globalPeak = 0.0f;
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* rd = buf.getReadPointer(ch);
        for (int i = 0; i < totalSamples; ++i)
            mono[static_cast<size_t>(i)] += rd[i] * invCh;
    }
    for (int i = 0; i < totalSamples; ++i)
        globalPeak = std::max(globalPeak, std::abs(mono[static_cast<size_t>(i)]));

    if (globalPeak < 1.0e-5f)
    {
        outError = "Sample is silent: " + audioFile.getFileName();
        return false;
    }

    // Locate active region (skip leading/trailing silence)
    const float activeThresh = globalPeak * 0.04f;
    int activeStart = 0;
    while (activeStart < totalSamples - 1 && std::abs(mono[static_cast<size_t>(activeStart)]) < activeThresh)
        ++activeStart;
    int activeEnd = totalSamples - 1;
    while (activeEnd > activeStart + 1 && std::abs(mono[static_cast<size_t>(activeEnd)]) < activeThresh)
        --activeEnd;

    // Determine single-cycle period from rootNote (auto-detect if invalid)
    int rootNote = rootNoteHint;
    if (rootNote < 12 || rootNote > 115)
        rootNote = LorisResynthesizer::detectRootMidiNote(buf, sr);
    if (rootNote < 12 || rootNote > 115)
        rootNote = 60;

    const double rootFreq = 440.0 * std::pow(2.0, (static_cast<double>(rootNote) - 69.0) / 12.0);
    const int cycleLen = std::clamp(static_cast<int>(std::llround(sr / std::max(20.0, rootFreq))), 16, std::max(16, totalSamples));

    const int effFrames = std::clamp(numFrames, 1, 64);
    const int usableSpan = std::max(1, (activeEnd - activeStart) - cycleLen);

    juce::dsp::FFT fft(kFftOrder);
    std::vector<float> fftBuf(kFrameSize * 2, 0.0f);
    std::vector<float> cycleBuf(static_cast<size_t>(cycleLen), 0.0f);

    for (int f = 0; f < effFrames; ++f)
    {
        const double t = (effFrames == 1) ? 0.25 : (static_cast<double>(f) / static_cast<double>(effFrames - 1));
        // Slight bias toward attack/early sustain so harmonic evolution is rich (like a piano decay)
        const double curvedT = std::pow(t, 1.35);
        int startPos = activeStart + static_cast<int>(std::llround(curvedT * static_cast<double>(usableSpan)));
        startPos = std::clamp(startPos, 0, std::max(0, totalSamples - cycleLen));

        for (int i = 0; i < cycleLen; ++i)
            cycleBuf[static_cast<size_t>(i)] = mono[static_cast<size_t>(startPos + i)];

        // Resample extracted cycle to exactly 2048 samples
        std::vector<float> frame(static_cast<size_t>(kFrameSize), 0.0f);
        juce::LagrangeInterpolator interp;
        interp.reset();
        const double ratio = static_cast<double>(cycleLen) / static_cast<double>(kFrameSize);
        interp.process(ratio, cycleBuf.data(), frame.data(), kFrameSize);

        phaseAlignAndNormalizeFrame(frame, fft, fftBuf);
        outFrames.push_back(std::move(frame));
    }

    return !outFrames.empty();
}

bool WavetableConverter::exportPerSampleWavetables(const std::vector<WavetableZoneInput>& zones,
                                                   const juce::File& outputDirectory,
                                                   int framesPerSample,
                                                   int& outExportedFiles,
                                                   juce::String& outError)
{
    outExportedFiles = 0;
    if (zones.empty())
    {
        outError = "No zones in sample map.";
        return false;
    }

    outputDirectory.createDirectory();
    for (const auto& z : zones)
    {
        if (!z.audioFile.existsAsFile())
            continue;

        std::vector<std::vector<float>> frames;
        juce::String err;
        if (!extractPhaseAlignedFrames(z.audioFile, z.rootNote, framesPerSample, frames, err))
            continue;

        const juce::String stem = juce::File::createLegalFileName(
            z.name.isNotEmpty() ? juce::File(z.name).getFileNameWithoutExtension()
                                : z.audioFile.getFileNameWithoutExtension());
        const juce::File outFile = outputDirectory.getChildFile(
            stem + "_WT_" + juce::String(frames.size()) + "x2048.wav");

        if (writeWavetableFile(frames, outFile, err))
            ++outExportedFiles;
    }

    if (outExportedFiles == 0)
    {
        outError = "Failed to export any wavetables from the sample map.";
        return false;
    }
    return true;
}

bool WavetableConverter::exportCombinedWavetable(const std::vector<WavetableZoneInput>& zones,
                                                 const juce::File& outputWavFile,
                                                 int framesPerSample,
                                                 bool sortByVelocity,
                                                 int morphFramesBetweenZones,
                                                 int& outTotalFrames,
                                                 juce::String& outError)
{
    outTotalFrames = 0;
    if (zones.empty())
    {
        outError = "No zones in sample map.";
        return false;
    }

    std::vector<WavetableZoneInput> sorted = zones;
    std::sort(sorted.begin(), sorted.end(), [sortByVelocity](const WavetableZoneInput& a, const WavetableZoneInput& b) {
        if (sortByVelocity && a.velLow != b.velLow)
            return a.velLow < b.velLow;
        if (a.rootNote != b.rootNote)
            return a.rootNote < b.rootNote;
        return a.velLow < b.velLow;
    });

    std::vector<std::vector<float>> allFrames;
    constexpr int kMaxTotalFrames = 256; // Standard wavetable upper limit (Serum/Vital)

    for (const auto& z : sorted)
    {
        if (!z.audioFile.existsAsFile())
            continue;
        if (static_cast<int>(allFrames.size()) >= kMaxTotalFrames)
            break;

        std::vector<std::vector<float>> zoneFrames;
        juce::String err;
        if (!extractPhaseAlignedFrames(z.audioFile, z.rootNote, framesPerSample, zoneFrames, err) || zoneFrames.empty())
            continue;

        // Smooth morph transition frames between previous zone and this zone
        if (!allFrames.empty() && morphFramesBetweenZones > 0 &&
            static_cast<int>(allFrames.size()) + morphFramesBetweenZones < kMaxTotalFrames)
        {
            interpolateFrames(allFrames.back(), zoneFrames.front(), morphFramesBetweenZones, allFrames);
        }

        for (auto& fr : zoneFrames)
        {
            if (static_cast<int>(allFrames.size()) >= kMaxTotalFrames)
                break;
            allFrames.push_back(std::move(fr));
        }
    }

    if (allFrames.empty())
    {
        outError = "No valid audio zones found to build a wavetable.";
        return false;
    }

    if (!writeWavetableFile(allFrames, outputWavFile, outError))
        return false;

    outTotalFrames = static_cast<int>(allFrames.size());
    return true;
}

} // namespace openwav
