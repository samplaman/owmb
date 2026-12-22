#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_extra/juce_gui_extra.h>
 #include <juce_audio_formats/juce_audio_formats.h>
 #include <juce_audio_basics/juce_audio_basics.h>
#endif

#include <functional>

namespace openwav
{

class AudioEngine;

/**
 * Dialog allowing users to sum/merge two audio samples together
 * with independent volume controls (dB) for both inputs and optional
 * peak normalization to prevent clipping.
 */
class MergeSamplesDialog : public juce::Component,
                           public juce::FileDragAndDropTarget
{
public:
    MergeSamplesDialog(AudioEngine& engine,
                       const juce::File& initialSampleA = {},
                       const juce::File& initialSampleB = {});
    ~MergeSamplesDialog() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override;

    // Drag & drop audio files onto the dialog to populate Sample A / Sample B
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    // Called on the message thread after a merged WAV is saved successfully
    std::function<void(const juce::File& mergedFile)> onMerged;

    // Pure audio summing helper (resamples lower rate if needed, handles mono/stereo mismatch)
    static bool renderSummedBuffer(const juce::File& fileA,
                                   float gainDbA,
                                   const juce::File& fileB,
                                   float gainDbB,
                                   bool normalizePeak,
                                   juce::AudioBuffer<float>& outBuffer,
                                   double& outSampleRate,
                                   juce::String& outError);

    // Cross-synthesis STFT spectral morph (hybridizes magnitude spectra of A and B)
    static bool renderSpectralMorphBuffer(const juce::File& fileA,
                                          float gainDbA,
                                          const juce::File& fileB,
                                          float gainDbB,
                                          float morphAmount,
                                          bool normalizePeak,
                                          juce::AudioBuffer<float>& outBuffer,
                                          double& outSampleRate,
                                          juce::String& outError);

    static bool writeWav24Bit(const juce::AudioBuffer<float>& buffer,
                              double sampleRate,
                              const juce::File& outputFile,
                              juce::String& outError);

    // Launch inside a dark DialogWindow matching other OWMB tool dialogs
    static void showDialog(juce::Component* parent,
                           AudioEngine& engine,
                           const juce::File& initialSampleA = {},
                           const juce::File& initialSampleB = {},
                           std::function<void(const juce::File&)> onMergedCallback = {});

private:
    void browseForSample(bool isSampleA);
    void setSampleFile(bool isSampleA, const juce::File& file);
    void updateInfoSummary();
    void performPreview();
    void performMergeAndSave();
    void closeContainingDialog();

    AudioEngine& audioEngine;
    juce::File sampleFileA;
    juce::File sampleFileB;
    double srA { 0.0 }, srB { 0.0 };
    int chA { 0 }, chB { 0 };
    double lenSecA { 0.0 }, lenSecB { 0.0 };

    // UI Controls
    juce::Label titleLabel { {}, "Merge / Sum Two Samples" };
    juce::Label subtitleLabel { {}, "Sum two audio files together with independent volume levels." };

    juce::Label labelA { {}, "Sample A" };
    juce::Label pathLabelA { {}, "No file selected" };
    juce::TextButton browseBtnA { "Browse..." };
    juce::Label volLabelA { {}, "Vol A" };
    juce::Slider volSliderA;

    juce::Label labelB { {}, "Sample B" };
    juce::Label pathLabelB { {}, "No file selected (or drop audio here)" };
    juce::TextButton browseBtnB { "Browse..." };
    juce::Label volLabelB { {}, "Vol B" };
    juce::Slider volSliderB;

    juce::ToggleButton normalizeToggle { "Normalize output peak (-0.3 dB)" };
    juce::Label modeLabel { {}, "Mode" };
    juce::ComboBox modeBox;
    juce::Label morphLabel { {}, "Morph" };
    juce::Slider morphSlider;
    juce::Label infoLabel { {}, "" };

    juce::TextButton previewButton { "Preview" };
    juce::TextButton cancelButton { "Cancel" };
    juce::TextButton mergeButton { "Merge & Save WAV..." };
};

} // namespace openwav
