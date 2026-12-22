#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
#endif
#include "../Audio/AudioEngine.h"
#include "../Audio/LorisResynthesizer.h"
#include "../Models/MediaItem.h"
#include "../Models/PluginState.h"
#include "InstrumentViewComponent.h"
#include <vector>

namespace openwav
{

struct SampleMapZone
{
    juce::String filePath;
    juce::String sampleName;
    int rootNote { 60 };  // MIDI Note 0-127 (60 = C4)
    int keyLow { 48 };    // C3
    int keyHigh { 72 };   // C5
    int velLow { 0 };     // 0-127
    int velHigh { 127 };
    int roundRobinIndex { 1 }; // 1 to 8
    float fineTuneCents { 0.0f }; // -100 to +100 cents
    float gainDb { 0.0f };        // -24 to +12 dB
    float attackMs { 5.0f };      // 0 to 2000 ms
    float decayMs { 100.0f };     // 0 to 2000 ms
    float sustainLevel { 1.0f };  // 0 to 1.0
    float releaseMs { 200.0f };   // 0 to 5000 ms
    float velocitySensitivity { -1.0f }; // -1.0 = inherit global, 0.0 to 1.0 = zone override
    double sampleStartRatio { 0.0 };
    double sampleEndRatio { 1.0 };
    double loopInRatio { 0.0 };
    double loopOutRatio { 1.0 };
    double loopCrossfadeMs { 0.0 };
    double fadeInMs { 0.0 };
    double fadeOutMs { 0.0 };
    int fadeInCurveType { 0 };
    int fadeOutCurveType { 0 };
    bool loopMarkersSet { false };
    bool isLooping { false };
    bool isReleaseTrigger { false };
    int outputBus { 0 };
    bool isSelected { false };
};

class VelocityCurveComponent : public juce::Component
{
public:
    VelocityCurveComponent();
    ~VelocityCurveComponent() override = default;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

    void setSensitivity(float s);
    float getSensitivity() const { return sensitivity; }

    void setCurve(float c);
    float getCurve() const { return curve; }

    void setCurveMode(int mode);
    int getCurveMode() const { return curveMode; }

    void setMinFloor(int floorVal);
    int getMinFloor() const { return minFloor; }

    float computeResponse(float inVel) const;

    void triggerHit(int velInt);
    void updateHitFade();

    std::function<void(float newSens, float newCurve, int newMode)> onCurveChanged;
    std::function<void(int inV, int outV, float dbGain)> onVelocityHit;

private:
    float sensitivity { 1.0f }; // 0.0 to 1.0
    float curve { 0.0f };       // -1.0 to +1.0
    int curveMode { 0 };        // 0=Lin, 1=Soft, 2=Hard, 3=S-Curve, 4=Fixed
    int minFloor { 0 };         // 0 to 127

    bool isDraggingNode { false };
    bool isHoveringNode { false };
    juce::Point<float> hoverPos;

    int lastHitVel { -1 };
    float lastHitResponse { 0.0f };
    uint32_t lastHitTimeMs { 0 };

    juce::Rectangle<float> getGraphArea() const;
    juce::Point<float> getNodePosition(const juce::Rectangle<float>& graphArea) const;
};

class SampleMapComponent : public juce::Component,
                           public juce::Slider::Listener,
                           public juce::Button::Listener,
                           public juce::MidiKeyboardState::Listener,
                           public juce::FileDragAndDropTarget,
                           public juce::DragAndDropTarget,
                           public AudioEngineListener,
                           public juce::Timer
{
public:
    explicit SampleMapComponent(AudioEngine& engine);
    ~SampleMapComponent() override;

    void timerCallback() override;

    void sampleLoaded(const juce::String& filePath) override;
    void pitchTrackingStateChanged(bool enabled) override;
    void oneShotStateChanged(bool enabled) override;
    void loopingStateChanged(bool enabled) override;
    void randomLoopStateChanged(bool enabled) override;

    void handleNoteOn(juce::MidiKeyboardState* state, int midiChannel, int midiNoteNumber, float velocity) override;
    void handleNoteOff(juce::MidiKeyboardState* state, int midiChannel, int midiNoteNumber, float velocity) override;

    // juce::FileDragAndDropTarget
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    // juce::DragAndDropTarget
    bool isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;
    void itemDragEnter(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;
    void itemDragExit(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;
    void itemDropped(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;

    void sliderValueChanged(juce::Slider* slider) override;
    void buttonClicked(juce::Button* button) override;

    void addSample(const MediaItem& item);
    void addSampleWithMapping(const MediaItem& item,
                              int rootNote,
                              int keyLow,
                              int keyHigh,
                              int velLow = 0,
                              int velHigh = 127,
                              int roundRobinIndex = 1);
    void addSampleFile(const juce::File& file);
    void autoSliceToSampler(const MediaItem& item, const std::vector<double>& customSliceRatios = {});
    void sliceLoadedSample(const std::vector<double>& sliceRatios);
    void sliceFileToZones(const juce::File& audioFile, const juce::AudioBuffer<float>& buffer, double sampleRate, const std::vector<double>& sliceRatios);
    void deleteSelectedZones();
    void clearAllZones();
    void clearSampleMapAndGui(bool notifyStateChanged = false);
    void autoMapByPitch();
    void autoMapChromatic();
    void autoMapVelocityLayers();
    void autoMapRoundRobin();
    void saveSampleMapToFile();
    void showSaveMapMenu();
    void showExportBundleMenu();
    void exportDecentSamplerPreset();
    void exportDecentSamplerLibrary();
    void exportExs24Preset();
    void exportSfzPreset();
    void exportSoundFont2Preset();
    void exportAbletonAdvPreset();
    void exportMpcXpmPreset();
    void exportBitwigMultisamplePreset();
    void exportSoundboxPack();
    void exportHiseSampleMap();
    void convertMapToWavetable(int mode);
    void loadSampleMapFromFile();
    void loadSampleMapFromUrlDialog();
    void downloadAndImportInstrument(const juce::String& urlOrRepo);
    bool loadSampleMapFile(const juce::File& file);
    bool loadSampleMapState(const SampleMapState& parsedState);
    bool loadExtractedDirectoryIntoSampler(const juce::File& dir,
                                           const juce::String& preferredName,
                                           juce::String& outSummary,
                                           juce::String& outError);
    bool switchBundledPreset(int presetIndex, const juce::File& presetFile);
    static bool extractArchiveToDirectory(const juce::File& archiveFile,
                                          const juce::File& destDir,
                                          juce::String& outError);
    static bool parseSampleMapFromDirectory(const juce::File& dir,
                                            const juce::String& preferredName,
                                            SampleMapState& outState,
                                            juce::String& outSummary,
                                            juce::String& outError);
    static bool parseSampleMapFromFile(const juce::File& file, SampleMapState& outState, juce::String& outError);
    static void applyPresetRackEffectsToEngine(const SampleMapState& state, AudioEngine& engine);

    struct RackSlotSummary
    {
        int index { 0 };
        juce::String id;
        juce::String name;
        juce::String accentHex;
    };
    void setRackEditingContext(int slotIndex,
                               const juce::String& slotName,
                               const juce::String& slotId = {},
                               const juce::String& accentHex = {},
                               const std::vector<RackSlotSummary>& allSlots = {});
    int getActiveRackSlotIndex() const { return activeRackSlotIndex; }
    juce::String getActiveRackSlotId() const { return activeRackSlotId; }
    bool isEditingLocked() const { return editingLockedNoInstance; }

    void exportSampleMapToZip();
    void exportZonesAsMidiPattern();
    void openLorisResynthesisDialog();
    void generateLorisRoundRobinGroups(int additionalTakes, bool onlyZonesWithoutRR, float maxDetuneCents = 0.0f);
    float lorisRrDetuneCents { 4.0f };
    void openLorisResynthesisForSample(const juce::File& file);
    void applyResynthesizedZones(const std::vector<ResynthesizedZone>& generatedZones);

    SampleMapState getState() const;
    void setState(const SampleMapState& state);
    void syncFromRackSlotState(const SampleMapState& state);

    const std::vector<SampleMapZone>& getZones() const { return zones; }

    std::function<void()> onSliceToSamplerStarted;
    std::function<void()> onStateChanged;
    std::function<void()> onOpenFxRackRequested;
    std::function<void()> onPresetRackEffectsApplied;
    std::function<void()> onFoldToRackRequested;
    std::function<void(int slotIndex)> onSwitchRackSlotRequested;
    std::function<void()> onCreateNewRackSlotRequested;
    std::function<void()> onOpenSamplerRackRequested;
    std::function<void(const juce::String& targetSlotId, const SampleMapState& capturedState)> onAutoSampleCompletedForSlot;
    bool isDragOver { false };
    std::function<void()> onOpenAiKitBuilderRequested;

private:
    juce::Rectangle<float> getGridBounds() const;
    juce::Rectangle<float> getKeybedBounds() const;
    juce::Rectangle<float> getInspectorBounds() const;

    int noteNumberAtX(float x, juce::Rectangle<float> gridArea) const;
    float xForNoteNumber(int noteNum, juce::Rectangle<float> gridArea) const;
    int velocityAtY(float y, juce::Rectangle<float> gridArea) const;
    float yForVelocity(int vel, juce::Rectangle<float> gridArea) const;

    int parseRootNoteFromFilename(const juce::String& filename) const;
    juce::String midiNoteToName(int noteNum) const;

    void paintKeybed(juce::Graphics& g, juce::Rectangle<float> area) const;
    void paintZoneGrid(juce::Graphics& g, juce::Rectangle<float> area) const;
    void triggerKeybedNote(int note, float velocity, int velInt);

    AudioEngine& audioEngine;
    std::vector<SampleMapZone> zones;
    int selectedZoneIndex { -1 };
    int roundRobinMode { 0 }; // 0 = Cycle, 1 = Random, 2 = Off
    std::array<int, 128> rrCounters {};
    std::array<int, 128> lastRandomRrGroup {};
    bool suppressNextKeyboardStateUi { false };

    // Action Toolbar
    juce::TextButton addSampleButton { "Add Sample" };
    juce::TextButton lorisResynthButton { "Loris Resynth" };
    juce::TextButton deleteSelectedButton { "Delete Selected" };
    juce::TextButton autoMapPitchButton { "Auto Pitch" };
    juce::TextButton autoMapChromaticButton { "Auto Chromatic" };
    juce::TextButton autoMapVelButton { "Auto Velocity" };
    juce::TextButton autoMapRRButton { "Auto RR" };
    juce::TextButton clearMapButton { "Clear Map" };
    juce::TextButton saveMapButton { "Save Map" };
    juce::TextButton loadMapButton { "Load Map" };
    juce::TextButton urlImportButton { "Load URL" };
    juce::TextButton exportZipButton { "Export ZIP" };
    juce::TextButton roundRobinButton { "RR: Cycle" };
    juce::TextButton pitchTrackButton { "Pitch Track: ON" };
    juce::TextButton oneShotButton { "One Shot: OFF" };
    juce::TextButton loopButton { "Loop: OFF" };
    juce::TextButton randomLoopButton { "Rand Loop: OFF" };
    juce::TextButton openFxRackButton { "FX Rack" };
    juce::TextButton instrumentModeButton { "Instrument" };
    juce::TextButton autoSampleButton { "Auto Sample" };
    juce::TextButton aiKitButton { "AI Kit" };
    juce::TextButton velCurveButton { "Vel: 100%" };
    juce::TextButton midiChannelButton { "MIDI: Omni" };
    juce::TextButton outputBusButton { "Out: 1-2" };

    // Grouped text dropdown menus replacing row of icon-only buttons
    juce::TextButton samplesMenuBtn { "Samples" };
    juce::TextButton autoMapMenuBtn { "Auto Map" };
    juce::TextButton fileMenuBtn { "File" };
    juce::TextButton playbackMenuBtn { "Playback" };
    juce::TextButton toolsMenuBtn { "Tools" };

    void showSamplesMenu();
    void showAutoMapMenu();
    void showFileMenu();
    void showPlaybackMenu();
    void showToolsMenu();

    bool instrumentModeActive { false };
    InstrumentViewComponent instrumentView;

    void updateMidiChannelButtonText();
    void updateOutputBusButtonText();
    int getTopToolbarOffset() const;
    void updateVelocityCurveButtonText();
    void applyVelocityPreset(int mode);
    void updateVelocityCurveUI();
    float computeEffectiveVelocity(float inVelocity, const SampleMapZone* zone = nullptr) const;
    bool isZoneVisibleInGrid(const SampleMapZone& z) const;
    void rebuildZoneFilterOptions();
    void showInstrumentPresetMenu();

    juce::ComboBox zoneFilterBox;
    juce::TextButton instrumentPresetButton { "Presets" };
    juce::TextButton noteOffTriggerButton { "Note-Off" };
    juce::TextButton foldToRackButton { "Fold to Rack" };

    // Per-Instance Sampler Context Bar & Lock Overlay
    int activeRackSlotIndex { -1 };
    juce::String activeRackSlotId;
    juce::String activeRackSlotName;
    juce::Colour activeRackSlotAccent { 0xFF00D4FF };
    std::vector<RackSlotSummary> rackSlotsSummary;
    bool editingLockedNoInstance { false };
    bool isUpdatingInstanceSelector { false };
    bool isApplyingState { false };

    juce::ComboBox instanceSwitcherBox;
    juce::Rectangle<int> instanceBannerBounds;

    class InstanceLockOverlay : public juce::Component
    {
    public:
        explicit InstanceLockOverlay(SampleMapComponent& ownerComp);
        void refreshSlots(const std::vector<RackSlotSummary>& slots);
        void paint(juce::Graphics& g) override;
        void resized() override;
    private:
        SampleMapComponent& owner;
        juce::ComboBox slotCombo;
        juce::TextButton editSlotBtn { "Edit Selected Sampler" };
        juce::TextButton newSlotBtn { "+ New Sampler" };
        juce::TextButton openRackBtn { "Open Sampler Rack" };
    };
    InstanceLockOverlay instanceLockOverlay;

    bool pitchTrackingSetting { true };
    bool oneShotSetting { false };
    bool loopingSetting { false };
    bool randomLoopSetting { false };
    bool triggerOnNoteOffSetting { false };
    bool useLoopPointsSetting { false };

    int midiChannelSetting { 0 };
    int instrumentOutputBus { 0 };
    float globalVelocitySensitivity { 1.0f };
    float globalVelocityCurve { 0.0f };
    int globalVelocityCurveMode { 0 };
    int globalVelocityMinFloor { 0 };
    bool velocityScopeIsZone { false };

    // Inspector Tab Switcher
    juce::TextButton inspectorTabZonesBtn { "Zones" };
    juce::TextButton inspectorTabVelBtn { "Vel Curve" };
    int inspectorActiveTab { 0 }; // 0 = Zones, 1 = Velocity Curve

    // Visual Velocity Curve Studio Controls
    VelocityCurveComponent velocityCurveView;
    juce::TextButton velLinBtn { "Lin" };
    juce::TextButton velSoftBtn { "Soft" };
    juce::TextButton velHardBtn { "Hard" };
    juce::TextButton velSCurveBtn { "S-Curv" };
    juce::TextButton velFixedBtn { "Fixed" };

    juce::Label velSensitivityLabel { {}, "Sens:" };
    juce::Slider velSensitivitySlider;
    juce::Label velCurveLabel { {}, "Curve:" };
    juce::Slider velCurveSlider;
    juce::Label velFloorLabel { {}, "Floor:" };
    juce::Slider velFloorSlider;
    juce::TextButton velScopeButton { "Scope: Global" };
    juce::Label velReadoutLabel { {}, "In: --  Out: --" };
    juce::TextButton velTestAuditionBtn { "Test Hit" };

    juce::TextButton inspectorDeleteButton { "Delete Selected Zone" };

    float globalAttackMs { 5.0f };
    float globalDecayMs { 100.0f };
    float globalSustainLevel { 1.0f };
    float globalReleaseMs { 200.0f };

    // Inspector Panel Controls
    juce::Label inspectorTitle { {}, "Zone Parameters" };
    juce::Label sampleNameValue { {}, "No Zone Selected" };
    juce::Label rootNoteTitle { {}, "Root Note:" };
    juce::Slider rootNoteSlider;
    juce::Label keyLowTitle { {}, "Key Low:" };
    juce::Slider keyLowSlider;
    juce::Label keyHighTitle { {}, "Key High:" };
    juce::Slider keyHighSlider;
    juce::Label velLowTitle { {}, "Vel Low:" };
    juce::Slider velLowSlider;
    juce::Label velHighTitle { {}, "Vel High:" };
    juce::Slider velHighSlider;
    juce::Label rrTitle { {}, "Round Robin:" };
    juce::Slider rrSlider;
    juce::Label tuneTitle { {}, "Fine Tune:" };
    juce::Slider tuneSlider;
    juce::Label gainTitle { {}, "Gain (dB):" };
    juce::Slider gainSlider;
    juce::Label triggerModeTitle { {}, "Trigger:" };
    juce::ComboBox triggerModeBox;

    bool isZoneSelected(int index) const { return selectedZoneIndices.count(index) > 0; }
    void selectZone(int index, bool addToSelection = false);
    void deselectAllZones();

    // Mouse Interaction State
    enum class DragTarget
    {
        None,
        MoveZone,
        ResizeKeyLow,
        ResizeKeyHigh,
        ResizeVelLow,
        ResizeVelHigh,
        KeybedAudition,
        BoxSelect
    };
    struct HitDot
    {
        int note { -1 };
        int vel { 100 };
        uint32_t timestampMs { 0 };
    };

    DragTarget activeDragTarget { DragTarget::None };
    int activeDragZone { -1 };
    int auditionNote { -1 };
    int auditionVelocity { 100 };
    int auditionKeyUnderMouse { -1 };
    std::array<bool, 128> activeMidiNotes {};
    std::array<int, 128> activeNoteVelocities {};
    std::vector<HitDot> recentHitDots;

    std::set<int> selectedZoneIndices;
    juce::Rectangle<float> lassoRect;
    juce::Point<float> boxSelectStartPos;
    int dragStartNote { -1 };
    int dragStartVel { -1 };
    std::map<int, SampleMapZone> dragStartZones;
    bool currentHasPresetRackEffects { false };
    std::vector<RackEffectState> currentPresetRackEffects;

    mutable juce::Image cachedZoneGridImage;
    mutable int cachedGridW { 0 };
    mutable int cachedGridH { 0 };
    mutable float cachedGridScale { 1.0f };
    mutable int cachedZoneFilterId { -1 };
    mutable bool zoneGridCacheDirty { true };
    void invalidateZoneGridCache() const { zoneGridCacheDirty = true; }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleMapComponent)
};

} // namespace openwav
