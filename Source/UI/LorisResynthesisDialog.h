#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
#endif

#include "../Audio/LorisResynthesizer.h"
#include "../Models/MediaItem.h"

namespace openwav
{

class AudioEngine;

class LorisResynthesisDialog : public juce::Component,
                               public juce::Button::Listener,
                               public juce::ComboBox::Listener
{
public:
    explicit LorisResynthesisDialog(std::function<void(const std::vector<ResynthesizedZone>&)> onFinishedCallback,
                                    AudioEngine* previewEngine = nullptr);
    ~LorisResynthesisDialog() override;

    void setSourceSample(const juce::File& file,
                         const juce::AudioBuffer<float>& buffer,
                         double sampleRate,
                         int initialRootNote = 60,
                         bool initialLoopEnabled = false,
                         bool hasExplicitLoopRegion = false,
                         double initialLoopInRatio = 0.0,
                         double initialLoopOutRatio = 1.0,
                         double initialCrossfadeMs = -1.0);
    void setSourceMediaItem(const MediaItem& item, const juce::AudioBuffer<float>& buffer, double sampleRate);

    void paint(juce::Graphics& g) override;
    void resized() override;

    void buttonClicked(juce::Button* button) override;
    void comboBoxChanged(juce::ComboBox* comboBoxThatHasChanged) override;

    static void showDialog(juce::Component* parentComponent,
                           const juce::File& sourceFile,
                           const juce::AudioBuffer<float>& buffer,
                           double sampleRate,
                           int rootNote,
                           std::function<void(const std::vector<ResynthesizedZone>&)> onFinished,
                           bool initialLoopEnabled = false,
                           bool hasExplicitLoopRegion = false,
                           double initialLoopInRatio = 0.0,
                           double initialLoopOutRatio = 1.0,
                           double initialCrossfadeMs = -1.0,
                           AudioEngine* previewEngine = nullptr);

private:
    void populateNoteComboBox(juce::ComboBox& box, int defaultNote);
    LorisResynthesisConfig buildCurrentConfig() const;
    void updateBankEstimateLabel();
    void previewSingleNote();
    void startResynthesis();
    void setControlsEnabled(bool enabled);
    void updateStatus(float progress, const juce::String& text);

    std::function<void(const std::vector<ResynthesizedZone>&)> onFinished;
    AudioEngine* audioEngine { nullptr };

    LorisResynthesizer resynthesizer;
    LorisResynthesisConfig config;

    // Header
    juce::Label titleLabel;
    juce::Label sampleInfoLabel;
    juce::Label bankSummaryBadge;

    // Left Column: Key Range & Sample Mapper Multi-Layering
    juce::Label sectionMapLabel { {}, "KEY RANGE & MAPPER LAYERS" };
    juce::Label rootNoteLabel;
    juce::ComboBox rootNoteBox;
    juce::TextButton autoDetectBtn { "Auto" };

    juce::Label minNoteLabel;
    juce::ComboBox minNoteBox;
    juce::Label maxNoteLabel;
    juce::ComboBox maxNoteBox;

    juce::Label strideLabel;
    juce::ComboBox strideBox;

    juce::Label velLayersLabel { {}, "Velocity Layers:" };
    juce::ComboBox velLayersBox;

    juce::Label rrCountLabel { {}, "Round-Robins:" };
    juce::ComboBox rrCountBox;

    juce::Label placementLabel { {}, "Map Placement:" };
    juce::ComboBox placementBox;

    juce::Label qualityLabel;
    juce::ComboBox qualityBox;

    // Right Column: Additive Spectral, Formant & Temporal Sculpting
    juce::Label sectionSculptLabel { {}, "SPECTRAL & TEMPORAL SCULPTING" };
    juce::Label harmonicModeLabel { {}, "Harmonics:" };
    juce::ComboBox harmonicModeBox;

    juce::ToggleButton formantLockToggle { "Preserve Formants" };
    juce::Label formantShiftLabel { {}, "Formant Shift:" };
    juce::Slider formantShiftSlider;

    juce::Label timeStretchLabel { {}, "Time Stretch:" };
    juce::Slider timeStretchSlider;
    juce::ToggleButton preserveTransientToggle { "Lock Attack Transient (Dilator)" };
    juce::ToggleButton keyScaleDecayToggle { "Acoustic Key-Scaled Decay" };

    juce::Label noisinessLabel { {}, "Breath / Noise:" };
    juce::Slider noisinessSlider;

    juce::Label stereoSpreadLabel { {}, "Stereo Spread:" };
    juce::Slider stereoSpreadSlider;

    juce::ToggleButton loopZonesToggle { "Sustain Loop Notes" };
    juce::Label xfadeLabel;
    juce::Slider xfadeSlider;

    // Progress & Footer Buttons
    juce::ProgressBar progressBar;
    double progressValue { 0.0 };
    juce::Label statusLabel;

    juce::TextButton previewBtn { "Preview Note" };
    juce::TextButton startBtn { "Generate Resynthesized Bank" };
    juce::TextButton cancelBtn { "Cancel" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LorisResynthesisDialog)
};

} // namespace openwav
