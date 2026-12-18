#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
#endif

#include "../Audio/AudioEngine.h"
#include "../Models/PluginState.h"
#include <functional>
#include <vector>

namespace openwav
{

class InstrumentKnobWidget : public juce::Component
{
public:
    explicit InstrumentKnobWidget(InstrumentKnobState state);
    ~InstrumentKnobWidget() override = default;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

    void setEditMode(bool editing);
    void setSelected(bool sel);
    void setState(const InstrumentKnobState& newState);
    void setLabelBandHeight(float hPx) { labelBandHeightPx = hPx; }
    void setLabelFontSize(float fontPx) { labelFontSizePx = fontPx; }
    const InstrumentKnobState& getState() const { return knobState; }
    InstrumentKnobState& getMutableState() { return knobState; }
    bool isInteracting() const { return draggingValue || draggingMove || draggingResizeHandle; }

    std::function<void(InstrumentKnobWidget*)> onSelected;
    std::function<void(InstrumentKnobWidget*)> onRightClick;
    std::function<void(InstrumentKnobWidget*, float newValue)> onValueChanged;
    std::function<void(InstrumentKnobWidget*, juce::Point<int> parentDelta, bool snapToGrid)> onMovedInEdit;
    std::function<void(InstrumentKnobWidget*, int newSizePx)> onResizedInEdit;
    std::function<void()> onInteractionFinished;

private:
    void refreshFilmstripImage();

    InstrumentKnobState knobState;
    juce::Image filmstripImage;
    juce::String loadedFilmstripPath;
    bool editMode { false };
    bool selected { false };
    bool hovering { false };
    bool draggingResizeHandle { false };
    bool draggingMove { false };
    bool draggingValue { false };
    float labelBandHeightPx { 20.0f };
    float labelFontSizePx { 11.5f };
    float dragStartValue { 0.5f };
    int dragStartSize { 84 };
    juce::Point<int> dragStartScreenPos;

    juce::Rectangle<float> getResizeHandleBounds() const;
};

class InstrumentViewComponent : public juce::Component,
                                private juce::Timer
{
public:
    explicit InstrumentViewComponent(AudioEngine& engine);
    ~InstrumentViewComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

    InstrumentPanelState getState() const;
    void setState(const InstrumentPanelState& state);
    void clearGui();
    void applyAllMacros(bool includeSamplerAdsr = true);
    void syncSamplerKnobDisplays(float attackMs, float decayMs, float sustainLevel, float releaseMs);
    void syncKnobsFromBackend();

    std::function<void()> onStateChanged;
    std::function<void()> onOpenFxRackRequested;
    std::function<void(const juce::String& paramId, float normalizedValue)> onSamplerParamMacroChanged;
    std::function<void(int presetIndex, const juce::File& presetFile)> onBundledPresetSelected;

private:
    class MacroTargetRow : public juce::Component
    {
    public:
        MacroTargetRow(const InstrumentMacroTarget& target, int index,
                       bool exportsToDecentSampler,
                       std::function<void(int, juce::Component*)> onRetargetClicked,
                       std::function<void(int, float, float, bool)> onEdit,
                       std::function<void(int)> onRemove);
        void resized() override;
        void paint(juce::Graphics& g) override;

    private:
        int rowIndex { 0 };
        bool dsSupported { false };
        juce::TextButton targetButton;
        juce::Label minLabel { {}, "Min" };
        juce::Slider minSlider;
        juce::Label maxLabel { {}, "Max" };
        juce::Slider maxSlider;
        juce::TextButton invertButton { "Inv" };
        juce::TextButton removeButton { "X" };
    };

    void rebuildKnobsFromState();
    void layoutKnobs();
    void selectKnob(int index);
    void setEditModeActive(bool shouldEdit);
    void addNewKnob();
    void duplicateSelectedKnob();
    void deleteSelectedKnob();
    void showKnobTemplatesMenu();
    void applyStudioLayoutPreset(int presetId);
    std::shared_ptr<RackEffectBase> ensureRackEffectOfType(PerformanceEffectType type);
    void applyKnobMacros(const InstrumentKnobState& knob, bool includeSamplerAdsr = true);
    void showBindingMenu(int replaceTargetIndex = -1, juce::Component* anchorComp = nullptr);
    static bool isTargetExportableToDecentSampler(const InstrumentMacroTarget& t);
    void chooseBackgroundImage();
    void clearBackgroundImage();
    void chooseKnobFilmstripImage();
    void loadBackgroundImageFromPath(const juce::String& path);
    void syncInspectorFromSelectedKnob();
    void syncBundledPresetControls();
    void selectBundledPresetByIndex(int newIndex);
    void rebuildMacroRows();
    void updateToolbarVisibility();
    void timerCallback() override;
    juce::Rectangle<int> getCanvasBounds() const;
    juce::Rectangle<float> getActivePanelBounds() const;
    juce::Rectangle<int> getInspectorBounds() const;

    AudioEngine& audioEngine;
    InstrumentPanelState panelState;
    juce::OwnedArray<InstrumentKnobWidget> knobWidgets;
    int selectedKnobIndex { -1 };
    bool editMode { false };

    juce::Image bgImage;

    // Top control strip
    juce::Label instrumentTitleLabel;
    juce::TextButton editLayoutButton { "Edit Knobs" };
    juce::TextButton addKnobButton { "+ Add Knob" };
    juce::TextButton templatesButton { "Knob Layouts" };
    juce::TextButton setBgButton { "BG Image" };
    juce::TextButton clearBgButton { "Clear BG" };
    juce::Label bgDimLabel { {}, "Dim:" };
    juce::Slider bgDimSlider;
    juce::ComboBox bgFitCombo;
    juce::TextButton prevPresetButton { "<" };
    juce::ComboBox bundledPresetCombo;
    juce::TextButton nextPresetButton { ">" };
    bool isSyncingBundledPresets { false };
    juce::TextButton fxRackButton { "FX Rack" };

    // Right-side Knob Placement & Effect Bindings Editor (visible in Edit Mode)
    juce::Label inspectorHeaderLabel { {}, "Knob Placement & Bindings" };
    juce::Label noSelectionLabel { {}, "Click a knob on the canvas to edit its\nplacement & effect bindings,\nor click '+ Add Knob'." };

    juce::Label knobNameLabel { {}, "Label:" };
    juce::TextEditor knobNameEditor;

    juce::Label knobPosLabel { {}, "Place:" };
    juce::Slider knobPosXSlider;
    juce::Slider knobPosYSlider;

    juce::Label knobStyleLabel { {}, "Style:" };
    juce::ComboBox knobStyleCombo;
    juce::TextButton loadFilmstripButton { "Filmstrip..." };
    juce::ToggleButton showLabelToggle { "Label" };

    juce::Label knobSizeLabel { {}, "Size:" };
    juce::Slider knobSizeSlider;

    juce::Label knobDefaultLabel { {}, "Value:" };
    juce::Slider knobDefaultSlider;

    juce::Label knobColourLabel { {}, "Colour:" };
    juce::OwnedArray<juce::TextButton> colourSwatches;
    std::vector<juce::String> swatchHexes;

    juce::TextButton duplicateKnobButton { "Duplicate" };
    juce::TextButton deleteKnobButton { "Delete Knob" };

    juce::Label macrosHeaderLabel { {}, "Effect & Parameter Bindings" };
    juce::TextButton addMacroButton { "+ Bind Effect / Parameter..." };
    juce::Viewport macroListViewport;
    juce::Component macroListContainer;
    juce::OwnedArray<MacroTargetRow> macroRows;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InstrumentViewComponent)
};

} // namespace openwav
