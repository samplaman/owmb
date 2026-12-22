#include "MergeSamplesDialog.h"
#include "OpenWavLookAndFeel.h"
#include "ToastOverlay.h"
#include "../Audio/AudioEngine.h"
#include <juce_dsp/juce_dsp.h>

#include <cmath>
#include <algorithm>

namespace openwav
{

namespace
{

bool isSupportedAudio(const juce::File& f)
{
    return f.existsAsFile() && f.hasFileExtension("wav;aif;aiff;aifc;flac;ogg;mp3;m4a;caf");
}

bool readFileToBuffer(juce::AudioFormatManager& fm,
                      const juce::File& file,
                      juce::AudioBuffer<float>& outBuf,
                      double& outSr,
                      juce::String& outError)
{
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
    if (!reader)
    {
        outError = "Could not read audio file: " + file.getFileName();
        return false;
    }

    const int numCh = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));
    const int64_t numSamples = reader->lengthInSamples;
    if (numSamples <= 0)
    {
        outError = "Audio file is empty: " + file.getFileName();
        return false;
    }

    // Safety cap (~10 min at 48kHz) to avoid exhausting memory on giant recordings
    constexpr int64_t kMaxSamples = 48000LL * 600LL;
    if (numSamples > kMaxSamples)
    {
        outError = "Audio file is too large to merge in memory: " + file.getFileName();
        return false;
    }

    outBuf.setSize(numCh, static_cast<int>(numSamples));
    outBuf.clear();
    if (!reader->read(&outBuf, 0, static_cast<int>(numSamples), 0, true, numCh > 1))
    {
        outError = "Failed reading samples from: " + file.getFileName();
        return false;
    }

    outSr = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
    return true;
}

void resampleBufferIfNeeded(juce::AudioBuffer<float>& buf, double srcSr, double dstSr)
{
    if (srcSr <= 0.0 || dstSr <= 0.0 || std::abs(srcSr - dstSr) < 1.0)
        return;

    const double ratio = srcSr / dstSr;
    const int srcLen = buf.getNumSamples();
    const int dstLen = juce::jmax(1, static_cast<int>(std::llround(static_cast<double>(srcLen) / ratio)));
    const int numCh = buf.getNumChannels();

    juce::AudioBuffer<float> resampled(numCh, dstLen);
    for (int ch = 0; ch < numCh; ++ch)
    {
        juce::LagrangeInterpolator interp;
        interp.reset();
        interp.process(ratio, buf.getReadPointer(ch), resampled.getWritePointer(ch), dstLen);
    }

    buf = std::move(resampled);
}

} // namespace

MergeSamplesDialog::MergeSamplesDialog(AudioEngine& engine,
                                       const juce::File& initialSampleA,
                                       const juce::File& initialSampleB)
    : audioEngine(engine)
{
    titleLabel.setFont(OpenWavLookAndFeel::getTitleFont(16.0f));
    titleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
    addAndMakeVisible(titleLabel);

    subtitleLabel.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, false));
    subtitleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(subtitleLabel);

    auto setupVolSlider = [this](juce::Slider& s) {
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 22);
        s.setRange(-36.0, 12.0, 0.1);
        s.setValue(0.0, juce::dontSendNotification);
        s.setTextValueSuffix(" dB");
        s.setDoubleClickReturnValue(true, 0.0);
        addAndMakeVisible(s);
    };

    // Sample A
    labelA.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, true));
    labelA.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    addAndMakeVisible(labelA);

    pathLabelA.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, false));
    pathLabelA.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
    addAndMakeVisible(pathLabelA);

    browseBtnA.onClick = [this] { browseForSample(true); };
    addAndMakeVisible(browseBtnA);

    volLabelA.setFont(OpenWavLookAndFeel::getBodyFont(11.5f, false));
    volLabelA.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(volLabelA);
    setupVolSlider(volSliderA);

    // Sample B
    labelB.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, true));
    labelB.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    addAndMakeVisible(labelB);

    pathLabelB.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, false));
    pathLabelB.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
    addAndMakeVisible(pathLabelB);

    browseBtnB.onClick = [this] { browseForSample(false); };
    addAndMakeVisible(browseBtnB);

    volLabelB.setFont(OpenWavLookAndFeel::getBodyFont(11.5f, false));
    volLabelB.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(volLabelB);
    setupVolSlider(volSliderB);

    // Options
    modeLabel.setFont(OpenWavLookAndFeel::getBodyFont(11.5f, false));
    modeLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(modeLabel);

    modeBox.addItem("Sum (A + B)", 1);
    modeBox.addItem("Spectral Morph (A x B)", 2);
    modeBox.setSelectedId(1, juce::dontSendNotification);
    modeBox.onChange = [this] {
        const bool isMorph = (modeBox.getSelectedId() == 2);
        morphLabel.setVisible(isMorph);
        morphSlider.setVisible(isMorph);
        mergeButton.setButtonText(isMorph ? "Morph & Save WAV..." : "Merge & Save WAV...");
    };
    addAndMakeVisible(modeBox);

    morphLabel.setFont(OpenWavLookAndFeel::getBodyFont(11.5f, false));
    morphLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addChildComponent(morphLabel);

    morphSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    morphSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 52, 22);
    morphSlider.setRange(0.0, 100.0, 1.0);
    morphSlider.setValue(50.0, juce::dontSendNotification);
    morphSlider.setTextValueSuffix("%");
    morphSlider.setDoubleClickReturnValue(true, 50.0);
    addChildComponent(morphSlider);

    normalizeToggle.setToggleState(true, juce::dontSendNotification);
    addAndMakeVisible(normalizeToggle);

    infoLabel.setFont(OpenWavLookAndFeel::getCaptionFont(11.0f, false));
    infoLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(infoLabel);

    // Buttons
    previewButton.onClick = [this] { performPreview(); };
    addAndMakeVisible(previewButton);

    cancelButton.onClick = [this] { closeContainingDialog(); };
    addAndMakeVisible(cancelButton);

    mergeButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.22f));
    mergeButton.onClick = [this] { performMergeAndSave(); };
    addAndMakeVisible(mergeButton);

    if (isSupportedAudio(initialSampleA))
        setSampleFile(true, initialSampleA);
    if (isSupportedAudio(initialSampleB))
        setSampleFile(false, initialSampleB);

    updateInfoSummary();
    setSize(520, 366);
}

void MergeSamplesDialog::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark);

    // Card behind Sample A
    auto cardA = juce::Rectangle<float>(16.0f, 68.0f, static_cast<float>(getWidth() - 32), 78.0f);
    g.setColour(OpenWavLookAndFeel::bgCard);
    g.fillRoundedRectangle(cardA, 8.0f);
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawRoundedRectangle(cardA.reduced(0.5f), 8.0f, 1.0f);

    // Card behind Sample B
    auto cardB = juce::Rectangle<float>(16.0f, 156.0f, static_cast<float>(getWidth() - 32), 78.0f);
    g.setColour(OpenWavLookAndFeel::bgCard);
    g.fillRoundedRectangle(cardB, 8.0f);
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawRoundedRectangle(cardB.reduced(0.5f), 8.0f, 1.0f);
}

void MergeSamplesDialog::resized()
{
    const int w = getWidth();
    titleLabel.setBounds(18, 12, w - 36, 26);
    subtitleLabel.setBounds(18, 38, w - 36, 20);

    // Sample A card contents
    labelA.setBounds(28, 76, 72, 24);
    browseBtnA.setBounds(w - 110, 76, 82, 24);
    pathLabelA.setBounds(100, 76, w - 218, 24);
    volLabelA.setBounds(28, 110, 48, 24);
    volSliderA.setBounds(78, 108, w - 106, 28);

    // Sample B card contents
    labelB.setBounds(28, 164, 72, 24);
    browseBtnB.setBounds(w - 110, 164, 82, 24);
    pathLabelB.setBounds(100, 164, w - 218, 24);
    volLabelB.setBounds(28, 198, 48, 24);
    volSliderB.setBounds(78, 196, w - 106, 28);

    // Options rows
    modeLabel.setBounds(18, 244, 42, 24);
    modeBox.setBounds(62, 244, 178, 24);
    morphLabel.setBounds(252, 244, 46, 24);
    morphSlider.setBounds(300, 242, w - 318, 28);

    normalizeToggle.setBounds(18, 280, 240, 26);
    infoLabel.setBounds(264, 280, w - 282, 26);

    // Footer buttons
    const int btnY = getHeight() - 44;
    previewButton.setBounds(18, btnY, 96, 28);
    mergeButton.setBounds(w - 172, btnY, 154, 28);
    cancelButton.setBounds(w - 258, btnY, 78, 28);
}

bool MergeSamplesDialog::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
        if (isSupportedAudio(juce::File(f)))
            return true;
    return false;
}

void MergeSamplesDialog::filesDropped(const juce::StringArray& files, int /*x*/, int y)
{
    juce::Array<juce::File> audioFiles;
    for (const auto& path : files)
    {
        const juce::File f(path);
        if (isSupportedAudio(f))
            audioFiles.add(f);
    }
    if (audioFiles.isEmpty())
        return;

    if (audioFiles.size() >= 2)
    {
        setSampleFile(true, audioFiles[0]);
        setSampleFile(false, audioFiles[1]);
    }
    else
    {
        const bool dropOnA = (y < 152) || !sampleFileA.existsAsFile();
        setSampleFile(dropOnA, audioFiles[0]);
    }
}

void MergeSamplesDialog::browseForSample(bool isSampleA)
{
    auto chooser = std::make_shared<juce::FileChooser>(
        isSampleA ? "Select Sample A" : "Select Sample B",
        (isSampleA && sampleFileA.existsAsFile()) ? sampleFileA.getParentDirectory()
                                                  : (sampleFileB.existsAsFile() ? sampleFileB.getParentDirectory()
                                                                                : juce::File::getSpecialLocation(juce::File::userHomeDirectory)),
        "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.m4a;*.caf");

    juce::Component::SafePointer<MergeSamplesDialog> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis, chooser, isSampleA](const juce::FileChooser& fc) {
            if (safeThis == nullptr)
                return;
            const juce::File chosen = fc.getResult();
            if (chosen.existsAsFile())
                safeThis->setSampleFile(isSampleA, chosen);
        });
}

void MergeSamplesDialog::setSampleFile(bool isSampleA, const juce::File& file)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));

    const double sr = (reader && reader->sampleRate > 0.0) ? reader->sampleRate : 0.0;
    const int ch = reader ? static_cast<int>(reader->numChannels) : 0;
    const double sec = (reader && sr > 0.0) ? static_cast<double>(reader->lengthInSamples) / sr : 0.0;

    if (isSampleA)
    {
        sampleFileA = file;
        srA = sr; chA = ch; lenSecA = sec;
        pathLabelA.setText(file.getFileName(), juce::dontSendNotification);
        pathLabelA.setTooltip(file.getFullPathName());
    }
    else
    {
        sampleFileB = file;
        srB = sr; chB = ch; lenSecB = sec;
        pathLabelB.setText(file.getFileName(), juce::dontSendNotification);
        pathLabelB.setTooltip(file.getFullPathName());
    }

    updateInfoSummary();
}

void MergeSamplesDialog::updateInfoSummary()
{
    const bool hasA = sampleFileA.existsAsFile();
    const bool hasB = sampleFileB.existsAsFile();
    const bool ready = hasA && hasB;

    previewButton.setEnabled(ready);
    mergeButton.setEnabled(ready);

    if (!ready)
    {
        infoLabel.setText("Select both samples to merge", juce::dontSendNotification);
        return;
    }

    const double outSr = std::max(srA, srB);
    const int outCh = juce::jlimit(1, 2, std::max(chA, chB));
    const double outSec = std::max(lenSecA, lenSecB);
    infoLabel.setText(juce::String(static_cast<int>(outSr)) + " Hz  |  "
                      + (outCh == 2 ? "Stereo" : "Mono") + "  |  "
                      + juce::String(outSec, 2) + " s",
                      juce::dontSendNotification);
}

bool MergeSamplesDialog::renderSummedBuffer(const juce::File& fileA,
                                            float gainDbA,
                                            const juce::File& fileB,
                                            float gainDbB,
                                            bool normalizePeak,
                                            juce::AudioBuffer<float>& outBuffer,
                                            double& outSampleRate,
                                            juce::String& outError)
{
    if (!fileA.existsAsFile() || !fileB.existsAsFile())
    {
        outError = "Please select both Sample A and Sample B.";
        return false;
    }

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();

    juce::AudioBuffer<float> bufA, bufB;
    double sr1 = 44100.0, sr2 = 44100.0;
    if (!readFileToBuffer(fm, fileA, bufA, sr1, outError))
        return false;
    if (!readFileToBuffer(fm, fileB, bufB, sr2, outError))
        return false;

    const double targetSr = std::max(sr1, sr2);
    resampleBufferIfNeeded(bufA, sr1, targetSr);
    resampleBufferIfNeeded(bufB, sr2, targetSr);

    const int outCh = juce::jlimit(1, 2, std::max(bufA.getNumChannels(), bufB.getNumChannels()));
    const int outLen = std::max(bufA.getNumSamples(), bufB.getNumSamples());

    const float linA = juce::Decibels::decibelsToGain(gainDbA, -96.0f);
    const float linB = juce::Decibels::decibelsToGain(gainDbB, -96.0f);

    outBuffer.setSize(outCh, outLen);
    outBuffer.clear();

    const int chA = bufA.getNumChannels();
    const int lenA = bufA.getNumSamples();
    const int chB = bufB.getNumChannels();
    const int lenB = bufB.getNumSamples();

    float peak = 0.0f;
    for (int ch = 0; ch < outCh; ++ch)
    {
        float* dst = outBuffer.getWritePointer(ch);
        const float* srcA = bufA.getReadPointer(std::min(ch, chA - 1));
        const float* srcB = bufB.getReadPointer(std::min(ch, chB - 1));

        for (int i = 0; i < outLen; ++i)
        {
            float v = 0.0f;
            if (i < lenA) v += srcA[i] * linA;
            if (i < lenB) v += srcB[i] * linB;
            dst[i] = v;
            peak = std::max(peak, std::abs(v));
        }
    }

    if (normalizePeak && peak > 0.0001f)
    {
        const float targetPeak = juce::Decibels::decibelsToGain(-0.3f);
        outBuffer.applyGain(targetPeak / peak);
    }
    else if (peak > 1.0f)
    {
        for (int ch = 0; ch < outCh; ++ch)
        {
            float* dst = outBuffer.getWritePointer(ch);
            for (int i = 0; i < outLen; ++i)
                dst[i] = juce::jlimit(-1.0f, 1.0f, dst[i]);
        }
    }

    outSampleRate = targetSr;
    return true;
}

bool MergeSamplesDialog::renderSpectralMorphBuffer(const juce::File& fileA,
                                                   float gainDbA,
                                                   const juce::File& fileB,
                                                   float gainDbB,
                                                   float morphAmount,
                                                   bool normalizePeak,
                                                   juce::AudioBuffer<float>& outBuffer,
                                                   double& outSampleRate,
                                                   juce::String& outError)
{
    if (!fileA.existsAsFile() || !fileB.existsAsFile())
    {
        outError = "Please select both Sample A and Sample B.";
        return false;
    }

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();

    juce::AudioBuffer<float> bufA, bufB;
    double sr1 = 44100.0, sr2 = 44100.0;
    if (!readFileToBuffer(fm, fileA, bufA, sr1, outError))
        return false;
    if (!readFileToBuffer(fm, fileB, bufB, sr2, outError))
        return false;

    const double targetSr = std::max(sr1, sr2);
    resampleBufferIfNeeded(bufA, sr1, targetSr);
    resampleBufferIfNeeded(bufB, sr2, targetSr);

    const int outCh = juce::jlimit(1, 2, std::max(bufA.getNumChannels(), bufB.getNumChannels()));
    const int outLen = std::max(bufA.getNumSamples(), bufB.getNumSamples());
    const float linA = juce::Decibels::decibelsToGain(gainDbA, -96.0f);
    const float linB = juce::Decibels::decibelsToGain(gainDbB, -96.0f);
    const float m = juce::jlimit(0.0f, 1.0f, morphAmount);

    constexpr int fftOrder = 10; // 1024-pt STFT
    constexpr int fftSize = 1 << fftOrder;
    constexpr int hop = fftSize / 4;
    constexpr int numBins = fftSize / 2 + 1;
    juce::dsp::FFT fft(fftOrder);
    juce::dsp::WindowingFunction<float> window(fftSize, juce::dsp::WindowingFunction<float>::hann);
    std::vector<float> winWeights(fftSize, 1.0f);
    window.multiplyWithWindowingTable(winWeights.data(), fftSize);

    outBuffer.setSize(outCh, outLen);
    outBuffer.clear();

    std::vector<float> fftA(fftSize * 2, 0.0f);
    std::vector<float> fftB(fftSize * 2, 0.0f);
    std::vector<float> outAccum(static_cast<size_t>(outLen), 0.0f);
    std::vector<float> winAccum(static_cast<size_t>(outLen), 0.0f);

    const int chA = bufA.getNumChannels();
    const int lenA = bufA.getNumSamples();
    const int chB = bufB.getNumChannels();
    const int lenB = bufB.getNumSamples();

    float peak = 0.0f;
    for (int ch = 0; ch < outCh; ++ch)
    {
        const float* srcA = bufA.getReadPointer(std::min(ch, chA - 1));
        const float* srcB = bufB.getReadPointer(std::min(ch, chB - 1));
        std::fill(outAccum.begin(), outAccum.end(), 0.0f);
        std::fill(winAccum.begin(), winAccum.end(), 0.0f);

        for (int pos = 0; pos < outLen; pos += hop)
        {
            std::fill(fftA.begin(), fftA.end(), 0.0f);
            std::fill(fftB.begin(), fftB.end(), 0.0f);
            const int avail = std::min(fftSize, outLen - pos);
            for (int i = 0; i < avail; ++i)
            {
                const float w = winWeights[static_cast<size_t>(i)];
                if (pos + i < lenA) fftA[static_cast<size_t>(i)] = srcA[pos + i] * linA * w;
                if (pos + i < lenB) fftB[static_cast<size_t>(i)] = srcB[pos + i] * linB * w;
            }

            fft.performRealOnlyForwardTransform(fftA.data(), true);
            fft.performRealOnlyForwardTransform(fftB.data(), true);

            // Geometric magnitude morph + blend toward B's carrier phase above 50%
            for (int b = 0; b < numBins; ++b)
            {
                const size_t ri = static_cast<size_t>(b * 2);
                const float reA = fftA[ri], imA = fftA[ri + 1];
                const float reB = fftB[ri], imB = fftB[ri + 1];
                const float magA = std::sqrt(reA * reA + imA * imA);
                const float magB = std::sqrt(reB * reB + imB * imB);
                const float morphedMag = std::pow(std::max(1.0e-7f, magA), 1.0f - m)
                                       * std::pow(std::max(1.0e-7f, magB), m);

                // Use A's phase when m <= 0.5, smoothly switching to B's phase above 0.5
                const float srcRe = (m <= 0.5f) ? reA : reB;
                const float srcIm = (m <= 0.5f) ? imA : imB;
                const float srcMag = (m <= 0.5f) ? magA : magB;
                const float scale = (srcMag > 1.0e-6f) ? (morphedMag / srcMag) : 0.0f;

                fftA[ri] = srcRe * scale;
                fftA[ri + 1] = srcIm * scale;
            }

            fft.performRealOnlyInverseTransform(fftA.data());
            for (int i = 0; i < avail; ++i)
            {
                const float w = winWeights[static_cast<size_t>(i)];
                outAccum[static_cast<size_t>(pos + i)] += fftA[static_cast<size_t>(i)] * w;
                winAccum[static_cast<size_t>(pos + i)] += w * w;
            }
        }

        float* dst = outBuffer.getWritePointer(ch);
        for (int i = 0; i < outLen; ++i)
        {
            const float norm = winAccum[static_cast<size_t>(i)];
            const float v = (norm > 1.0e-5f) ? (outAccum[static_cast<size_t>(i)] / norm) : 0.0f;
            dst[i] = v;
            peak = std::max(peak, std::abs(v));
        }
    }

    if (normalizePeak && peak > 0.0001f)
    {
        const float targetPeak = juce::Decibels::decibelsToGain(-0.3f);
        outBuffer.applyGain(targetPeak / peak);
    }
    else if (peak > 1.0f)
    {
        for (int ch = 0; ch < outCh; ++ch)
        {
            float* dst = outBuffer.getWritePointer(ch);
            for (int i = 0; i < outLen; ++i)
                dst[i] = juce::jlimit(-1.0f, 1.0f, dst[i]);
        }
    }

    outSampleRate = targetSr;
    return true;
}

bool MergeSamplesDialog::writeWav24Bit(const juce::AudioBuffer<float>& buffer,
                                       double sampleRate,
                                       const juce::File& outputFile,
                                       juce::String& outError)
{
    outputFile.getParentDirectory().createDirectory();
    if (outputFile.existsAsFile())
        outputFile.deleteFile();

    std::unique_ptr<juce::FileOutputStream> fos(outputFile.createOutputStream());
    if (!fos || !fos->openedOk())
    {
        outError = "Could not open output file for writing: " + outputFile.getFullPathName();
        return false;
    }

    juce::WavAudioFormat wavFormat;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wavFormat.createWriterFor(fos.get(),
                                  sampleRate,
                                  static_cast<unsigned int>(buffer.getNumChannels()),
                                  24,
                                  {},
                                  0));
    if (!writer)
    {
        outError = "Failed to initialize WAV writer.";
        return false;
    }

    fos.release(); // writer takes ownership
    if (!writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples()))
    {
        outError = "Failed writing merged audio data.";
        return false;
    }
    return true;
}

void MergeSamplesDialog::performPreview()
{
    juce::AudioBuffer<float> summed;
    double outSr = 44100.0;
    juce::String err;
    const bool isMorph = (modeBox.getSelectedId() == 2);
    const bool ok = isMorph
                        ? renderSpectralMorphBuffer(sampleFileA, static_cast<float>(volSliderA.getValue()),
                                                    sampleFileB, static_cast<float>(volSliderB.getValue()),
                                                    static_cast<float>(morphSlider.getValue() * 0.01),
                                                    normalizeToggle.getToggleState(),
                                                    summed, outSr, err)
                        : renderSummedBuffer(sampleFileA, static_cast<float>(volSliderA.getValue()),
                                             sampleFileB, static_cast<float>(volSliderB.getValue()),
                                             normalizeToggle.getToggleState(),
                                             summed, outSr, err);
    if (!ok)
    {
        ToastOverlay::show("Preview failed: " + err, true);
        return;
    }

    const juce::File previewFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                       .getChildFile("owmb_merge_preview.wav");
    if (!writeWav24Bit(summed, outSr, previewFile, err))
    {
        ToastOverlay::show("Preview failed: " + err, true);
        return;
    }

    audioEngine.loadFile(previewFile, true);
}

void MergeSamplesDialog::performMergeAndSave()
{
    juce::AudioBuffer<float> summed;
    double outSr = 44100.0;
    juce::String err;
    const bool isMorph = (modeBox.getSelectedId() == 2);
    const bool ok = isMorph
                        ? renderSpectralMorphBuffer(sampleFileA, static_cast<float>(volSliderA.getValue()),
                                                    sampleFileB, static_cast<float>(volSliderB.getValue()),
                                                    static_cast<float>(morphSlider.getValue() * 0.01),
                                                    normalizeToggle.getToggleState(),
                                                    summed, outSr, err)
                        : renderSummedBuffer(sampleFileA, static_cast<float>(volSliderA.getValue()),
                                             sampleFileB, static_cast<float>(volSliderB.getValue()),
                                             normalizeToggle.getToggleState(),
                                             summed, outSr, err);
    if (!ok)
    {
        ToastOverlay::show("Merge failed: " + err, true);
        return;
    }

    const juce::String sep = isMorph ? " x " : " + ";
    const juce::String defaultName = juce::File::createLegalFileName(
        sampleFileA.getFileNameWithoutExtension() + sep + sampleFileB.getFileNameWithoutExtension() + ".wav");
    const juce::File defaultFile = sampleFileA.getParentDirectory().getChildFile(defaultName);

    auto chooser = std::make_shared<juce::FileChooser>(
        "Save Merged Sample (.wav)",
        defaultFile,
        "*.wav");

    juce::Component::SafePointer<MergeSamplesDialog> safeThis(this);
    chooser->launchAsync(
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [safeThis, chooser, summed = std::move(summed), outSr](const juce::FileChooser& fc) {
            if (safeThis == nullptr)
                return;
            juce::File target = fc.getResult();
            if (target == juce::File())
                return;
            if (!target.hasFileExtension(".wav"))
                target = target.withFileExtension(".wav");

            juce::String writeErr;
            if (writeWav24Bit(summed, outSr, target, writeErr))
            {
                ToastOverlay::show("Merged sample saved: " + target.getFileName());
                auto cb = safeThis->onMerged;
                safeThis->closeContainingDialog();
                if (cb)
                    cb(target);
            }
            else
            {
                ToastOverlay::show("Merge failed: " + writeErr, true);
            }
        });
}

void MergeSamplesDialog::closeContainingDialog()
{
    if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
        dw->exitModalState(0);
}

void MergeSamplesDialog::showDialog(juce::Component* parent,
                                    AudioEngine& engine,
                                    const juce::File& initialSampleA,
                                    const juce::File& initialSampleB,
                                    std::function<void(const juce::File&)> onMergedCallback)
{
    auto* content = new MergeSamplesDialog(engine, initialSampleA, initialSampleB);
    content->onMerged = std::move(onMergedCallback);

    juce::DialogWindow::LaunchOptions opts;
    opts.content.setOwned(content);
    opts.dialogTitle = "Merge / Sum Two Samples";
    opts.dialogBackgroundColour = OpenWavLookAndFeel::bgDark;
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = false;
    if (parent != nullptr)
        opts.componentToCentreAround = parent;

    opts.launchAsync();
}

} // namespace openwav
