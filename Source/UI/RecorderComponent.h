#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
#endif

#include "../Audio/AudioEngine.h"
#include "../Database/TagDatabaseManager.h"
#include <vector>
#include <memory>
#include <functional>

namespace openwav
{

/**
 * Full-height DAW-style Multi-Lane Instrument Recorder & Sample Mapper.
 * Each take lives in its own independent scrollable lane with:
 *   - Independent Arm / Play / Mute / Delete controls
 *   - Per-lane waveform preview with draggable Start/End trim handles
 *   - Inline Root Note (+ Auto pitch detect), Key Range (Lo-Hi), Vel Range (Lo-Hi), and RR group
 *   - One-click per-lane or batch export directly into Sample Map
 */
class RecorderComponent : public juce::Component,
                          public juce::Timer
{
public:
    struct ExportedRegionMapping
    {
        MediaItem item;
        int rootNote { 60 };
        int keyLow { 60 };
        int keyHigh { 60 };
        int velLow { 0 };
        int velHigh { 127 };
        int roundRobinIndex { 1 };
    };

    RecorderComponent(AudioEngine& engine, TagDatabaseManager& db);
    ~RecorderComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void visibilityChanged() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void timerCallback() override;

    std::function<void(const MediaItem&)> onRecordingSaved;
    std::function<void(const MediaItem&)> onSendToEditor;
    std::function<void(const MediaItem&)> onSendToSampleMap;
    std::function<void(const std::vector<ExportedRegionMapping>&)> onSendRegionsToSampleMap;
    std::function<void()> onOpenAudioSettings;

    // Reflect edits made in the Waveform Editor back into the matching recording lane
    void syncEditedLanesFromEngine();
    void notifyFileEditedInEditor(const juce::File& editedFile);

private:
    struct RecordingLaneData
    {
        juce::String label;
        juce::AudioBuffer<float> buffer;
        double sampleRate { 44100.0 };
        std::vector<float> peaks;
        double trimStartRatio { 0.0 };
        double trimEndRatio { 1.0 };
        int rootNote { 60 };
        int keyLow { 60 };
        int keyHigh { 60 };
        int velLow { 0 };
        int velHigh { 127 };
        int roundRobinIndex { 1 };
        bool muted { false };
        juce::File lastExportedFile;     // File sent to Editor/Library for round-trip sync
        bool editedInEditor { false };   // Shows "Edited" badge after syncing back from Editor
        bool hasBeenSentToEditor { false };
    };

    class LaneRowComponent;

    // Transport / recording actions
    void toggleRecording();
    void togglePauseRecording();
    void stopAndCaptureIntoLane();
    void updateInputState();
    void beginCountdownOrRecord();
    void playLane(int laneIndex);
    void detectLanePitch(int laneIndex);
    void autoTrimBufferSilence(juce::AudioBuffer<float>& buf, double sr) const;

    // Lane management
    int addNewLane(int suggestedRootNote = -1, int suggestedRr = 1);
    void deleteLane(int laneIndex);
    void armLane(int laneIndex);
    void rebuildLaneRows();
    void refreshHeaderStats();
    void computeLanePeaks(RecordingLaneData& lane) const;

    // Export to Disk / DB / Sample Map
    bool exportSingleLaneToDiskAndDb(const RecordingLaneData& lane,
                                     const juce::File& outDir,
                                     int laneNumber,
                                     ExportedRegionMapping& outMapping);
    void mapSingleLaneToSampleMap(int laneIndex);
    void mapAllLanesToSampleMap();
    void saveSelectedLaneToLibrary();
    void sendSelectedLaneToEditor();
    void sendLaneToEditor(int laneIndex);
    void duplicateLane(int laneIndex);

    // Project persistence (.owmbrec manifest + sibling _audio/ WAV folder)
    void promptNewOrOpenProject();
    void startNewProject(bool clearNameToDefault = true);
    void openProjectDialog();
    void saveProjectDialog(bool forceSaveAs = false);
    bool saveProjectToFile(const juce::File& projectFile);
    bool loadProjectFromFile(const juce::File& projectFile);
    void updateProjectTitleLabel();
    void markProjectDirty();

    // Live Chromatic Tuner
    void updateLiveTuner();
    void applyTunerNoteToSelectedLane();

    AudioEngine& audioEngine;
    TagDatabaseManager& dbManager;

    // ── Project Bar ──
    juce::Label projectTitleLabel;
    juce::TextButton newProjectButton { "New" };
    juce::TextButton openProjectButton { "Open" };
    juce::TextButton saveProjectButton { "Save Project" };
    juce::TextButton saveAsProjectButton { "Save As" };
    juce::File currentProjectFile;
    bool projectDirty { false };
    bool hasPromptedForProject { false };
    std::unique_ptr<juce::FileChooser> projectFileChooser;

    // ── Top Transport Bar ──
    juce::TextButton recordButton { "REC" };
    juce::TextButton pauseButton { "PAUSE" };
    juce::TextButton stopButton { "STOP" };
    juce::Label timeLabel;
    juce::Label formatInfoLabel;
    juce::ToggleButton monitorButton { "Monitor" };
    juce::ToggleButton waitSignalButton { "Wait" };
    juce::ToggleButton metronomeButton { "Click" };
    juce::Slider bpmSlider;
    juce::Label bpmLabel { {}, "120 BPM" };
    juce::Label countInLabel { {}, "Count:" };
    juce::ComboBox countInSelector;
    juce::TextButton addLaneButton { "+ Lane" };
    juce::TextButton mapAllButton { "Map All (0)" };

    // ── Input & Capture Strip ──
    juce::TextButton audioSetupButton { "Audio" };
    juce::ComboBox channelSelector;
    juce::Label inputGainLabel { {}, "0.0 dB" };
    juce::Slider inputGainSlider;
    juce::Label nameLabel { {}, "Name:" };
    juce::TextEditor nameEditor;
    juce::ToggleButton autoTrimButton { "Trim" };
    juce::ToggleButton normalizeButton { "Norm" };
    juce::TextButton saveSelectedButton { "Save" };
    juce::TextButton toEditorButton { "Edit" };
    juce::TextButton clearAllButton { "Clear" };
    juce::Label statusLabel;

    // ── Full-Height Scrollable Lanes Area ──
    juce::Viewport lanesViewport;
    juce::Component lanesContainer;
    std::vector<std::unique_ptr<RecordingLaneData>> lanes;
    juce::OwnedArray<LaneRowComponent> laneRows;
    int armedLaneIndex { -1 };
    int selectedLaneIndex { -1 };
    int lastSentToEditorLaneIndex { -1 };

    // Metering & Clip Hold
    juce::Rectangle<float> projectCardBounds;
    juce::Rectangle<float> transportCardBounds;
    juce::Rectangle<float> inputCardBounds;
    juce::Rectangle<float> tunerCardBounds;
    juce::Rectangle<float> tunerGaugeBounds;
    juce::TextButton tunerUseRootButton { "Use Root" };
    float tunerDetectedHz { 0.0f };
    int tunerDetectedMidi { -1 };
    float tunerSmoothedCents { 0.0f };
    int tunerHoldFrames { 0 };
    bool tunerHasPitch { false };
    std::array<float, 2048> tunerSampleScratch {};
    std::array<float, 1024> tunerYinDiff {};
    juce::Rectangle<float> lanesCardBounds;
    juce::Rectangle<float> columnHeaderBounds;
    int lastViewportScrollX { -1 };
    juce::Rectangle<float> meterBounds;
    float smoothLeftLevel { 0.0f };
    float smoothRightLevel { 0.0f };
    float peakHoldLeft { 0.0f };
    float peakHoldRight { 0.0f };
    bool clipLeft { false };
    bool clipRight { false };

    // Countdown / Metronome / Auto-Threshold State
    bool isCountingDown { false };
    bool isPausedRecording { false };
    bool isArmedWaitSignal { false };
    int countdownValue { 3 };
    int beatCounter { 0 };
    uint32_t lastBeatMs { 0 };

    juce::File lastPreviewTempFile;
    int previewTempCounter { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RecorderComponent)
};

} // namespace openwav
