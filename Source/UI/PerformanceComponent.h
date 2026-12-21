#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
#endif

#include "../Audio/AudioEngine.h"
#include "../Audio/PerformanceRackDSP.h"
#include "../Models/PluginState.h"
#include "OpenWavLookAndFeel.h"
#include <vector>
#include <memory>
#include <functional>

namespace openwav
{

// ─────────────────────────────────────────────────────────────────────────────
//  Custom Hardware Rotary Knob LookAndFeel
// ─────────────────────────────────────────────────────────────────────────────
class RackKnobLookAndFeel : public OpenWavLookAndFeel
{
public:
    RackKnobLookAndFeel();
    ~RackKnobLookAndFeel() override = default;

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider& slider) override;

    void setAccentColour(juce::Colour c) { accent = c; }

private:
    juce::Colour accent { juce::Colour(0, 212, 255) };
};

// ─────────────────────────────────────────────────────────────────────────────
//  Individual Parameter Knob Component
// ─────────────────────────────────────────────────────────────────────────────
class RackKnobControl : public juce::Component,
                        public juce::Slider::Listener,
                        public juce::ComboBox::Listener
{
public:
    RackKnobControl(const EffectParamInfo& info,
                    float initialValue,
                    juce::Colour accentColour,
                    std::function<void(float)> onParamChange);
    ~RackKnobControl() override;

    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void sliderValueChanged(juce::Slider* slider) override;
    void comboBoxChanged(juce::ComboBox* comboBox) override;
    void setValue(float val, bool sendNotification = false);

    std::function<void()> onRightClick;

private:
    EffectParamInfo paramInfo;
    std::function<void(float)> onChange;
    RackKnobLookAndFeel knobLnf;

    juce::Label titleLabel;
    juce::Slider knobSlider;
    juce::Label valueLabel;
    std::unique_ptr<juce::ComboBox> choiceCombo;
    bool isChoice { false };
};

// ─────────────────────────────────────────────────────────────────────────────
//  Rack Unit Component: Individual 19" Hardware Effect Module
// ─────────────────────────────────────────────────────────────────────────────
class RackUnitComponent : public juce::Component,
                          public juce::Button::Listener,
                          public juce::ComboBox::Listener,
                          public juce::FileDragAndDropTarget
{
public:
    RackUnitComponent(std::shared_ptr<RackEffectBase> effect,
                      int unitIndex,
                      int totalUnits,
                      std::function<void(int)> onMoveUp,
                      std::function<void(int)> onMoveDown,
                      std::function<void(int)> onDelete,
                      std::function<void()> onParamsChanged,
                      std::function<void(int, const EffectParamInfo&)> onKnobRightClick = {});
    ~RackUnitComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void buttonClicked(juce::Button* button) override;
    void comboBoxChanged(juce::ComboBox* comboBox) override;

    // FileDragAndDropTarget (for dropping audio samples onto Wavetable Synth)
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    void updateTelemetry();
    void syncKnobValues();
    void rebuildParameterControls();
    void updateLfoMapButtonText();
    void updateIrButtonText();
    void updateWavetableButtonText();
    void updateSf2ButtonText();
    void setMapLfoCallback(std::function<void(RackUnitComponent*, std::shared_ptr<RackMidiLFO>)> cb) { mapLfoCallback = std::move(cb); }

private:
    void drawRackOverlay(juce::Graphics& g, const juce::Rectangle<float>& bounds);
    void drawSampleSonicsLogo(juce::Graphics& g, const juce::Rectangle<float>& bounds, float earWidth);

    std::shared_ptr<RackEffectBase> effect;
    int index { 0 };
    int totalCount { 0 };

    std::function<void(int)> moveUpCallback;
    std::function<void(int)> moveDownCallback;
    std::function<void(int)> deleteCallback;
    std::function<void()> paramsChangedCallback;
    std::function<void(int, const EffectParamInfo&)> knobRightClickCallback;
    std::function<void(RackUnitComponent*, std::shared_ptr<RackMidiLFO>)> mapLfoCallback;

    // Header Controls
    juce::Label slotLabel;
    juce::TextButton powerButton;
    juce::Label titleBadge;
    juce::ComboBox presetCombo;
    juce::TextButton btnEditScript { "Edit Code" };
    juce::TextButton btnMapLfo { "Map: Unmapped" };
    juce::TextButton btnLoadIr { "Load IR..." };
    std::unique_ptr<juce::FileChooser> irFileChooser;
    juce::TextButton btnLoadWavetable { "WT: Load/Drop..." };
    std::unique_ptr<juce::FileChooser> wtFileChooser;
    juce::TextButton btnLoadSf2 { "SF2: Load/Drop..." };
    std::unique_ptr<juce::FileChooser> sf2FileChooser;
    bool isFileDragHovering { false };
    juce::TextButton btnMoveUp { "Move Up" };
    juce::TextButton btnMoveDown { "Move Down" };
    juce::TextButton btnDelete { "X" };

    // Parameter Knobs Container
    juce::OwnedArray<RackKnobControl> controls;

    float telemetryValue { 0.0f };
};

// ─────────────────────────────────────────────────────────────────────────────
//  Main Performance Component (Effects Rack Bay + Master Controls)
// ─────────────────────────────────────────────────────────────────────────────
class PerformanceComponent : public juce::Component,
                             public juce::Button::Listener,
                             public juce::Slider::Listener,
                             public juce::ComboBox::Listener,
                             public juce::Timer
{
public:
    explicit PerformanceComponent(AudioEngine& engine);
    ~PerformanceComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void buttonClicked(juce::Button* button) override;
    void sliderValueChanged(juce::Slider* slider) override;
    void comboBoxChanged(juce::ComboBox* comboBox) override;
    void timerCallback() override;

    // State Serialization
    PerformanceRackState getState() const;
    void setState(const PerformanceRackState& state);

    void refreshRack();

    std::function<void(int effectIndex, const EffectParamInfo& info)> onMidiLearnRequested;
    std::function<void(int effectIndex, const juce::String& paramId)> onClearMidiLearnRequested;
    std::function<int(int effectIndex, const juce::String& paramId)> getLearnedCcCallback;

private:
    void showAddEffectMenu();
    void showPresetsMenu();
    void drawEmptyRackPlaceholder(juce::Graphics& g, const juce::Rectangle<int>& area);

    AudioEngine& audioEngine;

    // Top Master Toolbar
    juce::Label rackTitleLabel;
    juce::Label targetSubtitleLabel;
    juce::Label unitCountLabel;
    juce::TextButton btnAddEffect { "+ Add Effect" };
    juce::TextButton btnPresets { "Rack Presets" };
    juce::TextButton btnClearAll { "Clear All" };

    juce::TextButton btnMasterBypass { "Master Bypass" };
    juce::Label masterGainLabel { {}, "Output" };
    juce::Slider masterGainSlider;

    // Rack Bay Viewport & Container
    juce::Viewport rackViewport;
    class RackBayComponent : public juce::Component
    {
    public:
        RackBayComponent(PerformanceComponent& owner) : ownerComp(owner) {}
        void paint(juce::Graphics& g) override;
        void resized() override;
    private:
        PerformanceComponent& ownerComp;
    };
    RackBayComponent rackBay;

    juce::OwnedArray<RackUnitComponent> rackUnits;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PerformanceComponent)
};

} // namespace openwav

