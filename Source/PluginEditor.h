#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_audio_processors/juce_audio_processors.h>
 #include <juce_audio_utils/juce_audio_utils.h>
#endif
#include "PluginProcessor.h"
#include "UI/OpenWavLookAndFeel.h"
#include "UI/HeaderBarComponent.h"
#include "UI/VerticalNavRailComponent.h"
#include "UI/TagPanelComponent.h"
#include "UI/FileBrowserPanelComponent.h"
#include "UI/SampleTableComponent.h"
#include "UI/FolderBrowserComponent.h"
#include "UI/SampleCloudComponent.h"
#include "UI/LibrariesComponent.h"
#include "UI/CommunityLibrariesComponent.h"
#include "UI/WaveformTransportComponent.h"
#include "UI/RecallPadsComponent.h"
#include "UI/RecorderComponent.h"
#include "UI/ScanProgressDialog.h"
#include "UI/AboutDialog.h"
#include "UI/ShortcutsDialogComponent.h"
#include "UI/MobileTransferDialog.h"
#include "UI/SimilarityGraphPopup.h"
#include "UI/AnalysisComponent.h"
#include "UI/EditComponent.h"
#include "UI/SampleMapComponent.h"
#include "UI/SamplerRackComponent.h"
#include "UI/CommandPaletteOverlay.h"
#include "UI/CueSheetComponent.h"
#include "UI/ToastOverlay.h"
#include "UI/PerformanceComponent.h"
#include "UI/MultiOutMixerComponent.h"
#include "UI/SliceConfigComponent.h"
#include "UI/AiKitBuilderDialog.h"

namespace openwav
{

class OpenWavAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     public HeaderBarListener,
                                     public TagPanelListener,
                                     public SampleTableListener,
                                     public SampleCloudListener,
                                     public juce::FileDragAndDropTarget,
                                     public juce::DragAndDropContainer,
                                     private juce::Timer
{
public:
    explicit OpenWavAudioProcessorEditor(OpenWavAudioProcessor& p);
    ~OpenWavAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void triggerExitSequence();

    // HeaderBarListener Callbacks
    void searchTextChanged(const juce::String& newText) override;
    void formatFilterChanged(const juce::String& extension) override;
    void sampleTypeFilterChanged(SampleTypeFilter filter) override;
    void addFolderRequested() override;
    void rescanRequested() override;
    void settingsRequested() override;
    void panicRequested() override;
    void viewModeChanged(ViewMode mode) override;
    void searchBarUpPressed() override;
    void searchBarDownPressed() override;

    // TagPanelListener Callbacks
    void tagFilterSelectionChanged(const std::set<juce::String>& selectedTags, bool matchAllTags, bool favoritesOnly) override;
    void sampleTypeQuickFilterChanged(SampleTypeFilter typeFilter) override;
    void scannedFolderClicked(const juce::String& folderPath) override;

    // SampleTableListener Callbacks
    void sampleSelected(const MediaItem& item) override;
    void sampleDoubleClicked(const MediaItem& item) override;
    void displayedItemsChanged(const std::vector<MediaItem>& items) override;
    void addToSampleMapRequested(const MediaItem& item) override;
    void autoSliceToSamplerRequested(const MediaItem& item) override;
    void editSampleRequested(const MediaItem& item) override;

    // SampleCloudListener Callbacks
    void cloudSampleSelected(const MediaItem& item) override;
    void cloudSampleDoubleClicked(const MediaItem& item) override;

    // juce::FileDragAndDropTarget Callbacks
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    // juce::DragAndDropContainer Callbacks
    bool shouldDropFilesWhenDraggedExternally(const juce::DragAndDropTarget::SourceDetails& sourceDetails,
                                              juce::StringArray& files,
                                              bool& canMoveFiles) override;

    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    void mouseDown(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    
    void setTagPanelWidth(int newWidth);
    void applyUiScale(float scale);

    void saveStateToProcessor();
    void restoreStateFromProcessor();

private:
    void syncSampleMapRackContext();
    void ensureEditableSamplerInstance(const juce::String& preferredNewName = {});
    void triggerFilterUpdate();
    void updateNativeTitleBarTheme();
    void timerCallback() override;
    void autoEnableNewMidiInputs();
    void ensureStandaloneAudioInputEnabled();
    bool standaloneAudioInputChecked { false };

    class MidiDevicePollTimer : public juce::Timer
    {
    public:
        explicit MidiDevicePollTimer(OpenWavAudioProcessorEditor& o) : owner(o) {}
        void timerCallback() override { owner.autoEnableNewMidiInputs(); }
    private:
        OpenWavAudioProcessorEditor& owner;
    };
    MidiDevicePollTimer midiDevicePollTimer { *this };
    std::set<juce::String> knownMidiInputIds;

    bool uiReady = false;
    bool isExiting = false;

    OpenWavAudioProcessor& audioProcessor;
    OpenWavLookAndFeel lookAndFeel;

    HeaderBarComponent headerBar;
    VerticalNavRailComponent verticalNavRail;
    TagPanelComponent tagPanel;
    FileBrowserPanelComponent fileBrowserPanel;
    bool useFileBrowserLeftPanel { true };

    class LeftPanelResizerBar : public juce::Component
    {
    public:
        explicit LeftPanelResizerBar(OpenWavAudioProcessorEditor& ownerComponent)
            : owner(ownerComponent)
        {
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        }

        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;

    private:
        OpenWavAudioProcessorEditor& owner;
        int dragStartX { 0 };
        int startWidth { 348 };
    };

    class MasterKeyboardBar : public juce::Component
    {
    public:
        MasterKeyboardBar(OpenWavAudioProcessor& processor, AudioEngine& engine);
        void paint(juce::Graphics& g) override;
        void resized() override;

    private:
        class ClickableDarkKeyboard : public juce::MidiKeyboardComponent
        {
        public:
            ClickableDarkKeyboard(juce::MidiKeyboardState& state, Orientation orientation);
            std::function<void(int noteNumber, float velocity)> onMouseNoteOn;
            std::function<void(int noteNumber)> onMouseNoteOff;
            void setClickVelocity(float v) { clickVel = juce::jlimit(0.05f, 1.0f, v); }

        protected:
            bool mouseDownOnKey(int midiNoteNumber, const juce::MouseEvent& e) override;
            bool mouseDraggedToKey(int midiNoteNumber, const juce::MouseEvent& e) override;
            void mouseUpOnKey(int midiNoteNumber, const juce::MouseEvent& e) override;
            void drawWhiteNote(int midiNoteNumber, juce::Graphics& g,
                               juce::Rectangle<float> area,
                               bool isDown, bool isOver,
                               juce::Colour lineColour, juce::Colour textColour) override;
            void drawBlackNote(int midiNoteNumber, juce::Graphics& g,
                               juce::Rectangle<float> area,
                               bool isDown, bool isOver,
                               juce::Colour noteFillColour) override;

        private:
            float clickVel { 100.0f / 127.0f };
            int activeMouseNote { -1 };
        };

        void shiftOctave(int delta);
        void updateRangeLabel();

        OpenWavAudioProcessor& audioProcessor;
        AudioEngine& audioEngine;
        ClickableDarkKeyboard keyboard;
        juce::Label titleLabel;
        juce::TextButton octDownBtn { "- Oct" };
        juce::TextButton octUpBtn { "+ Oct" };
        juce::Label rangeLabel;
        juce::Label velLabel;
        juce::Slider velSlider;
        juce::Label chLabel;
        juce::ComboBox chCombo;
        juce::TextButton panicBtn { "All Off" };
        int lowestVisibleNote { 36 }; // Centered around C4 (MIDI 60)
        int activeClickChannel { 1 };
        bool userShiftedOctave { false };
    };

    LeftPanelResizerBar leftPanelResizer;
    int tagPanelWidth { 348 };
    bool initialStandaloneSized { false };

    SampleTableComponent sampleTable;
    FolderBrowserComponent folderBrowser;
    SampleCloudComponent sampleCloud;
    LibrariesComponent librariesComponent;
    CommunityLibrariesComponent communityLibrariesComponent;
    RecorderComponent recorderComponent;
    WaveformTransportComponent waveformTransport;
    RecallPadsComponent recallPads;
    MasterKeyboardBar masterKeyboardBar;
    ScanProgressDialog scanProgressDialog;
    AboutDialog aboutDialog;
    ShortcutsDialogComponent shortcutsDialog;
    MobileTransferDialog mobileTransferDialog;
    SimilarityGraphPopup similarityGraphPopup;
    AnalysisComponent analysisComponent;
    EditComponent editComponent;
    SampleMapComponent sampleMapComponent;
    SamplerRackComponent samplerRackComponent;
    PerformanceComponent performanceComponent;
    MultiOutMixerComponent multiOutMixerComponent;
    CueSheetComponent cueSheetComponent;
    CommandPaletteOverlay commandPalette;
    ToastOverlay toastOverlay;

    std::unique_ptr<juce::TooltipWindow> tooltipWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OpenWavAudioProcessorEditor)
};

} // namespace openwav
