#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
 #include <juce_audio_formats/juce_audio_formats.h>
#endif
#include "../Audio/AudioEngine.h"
#include "../Models/PluginState.h"

namespace openwav
{

class EditComponent : public juce::Component,
                      public AudioEngineListener,
                      public juce::Timer,
                      public juce::ScrollBar::Listener,
                      public juce::FileDragAndDropTarget
{
public:
    explicit EditComponent(AudioEngine& engine);
    ~EditComponent() override;

    EditComponentState getState() const;
    void setState(const EditComponentState& state);

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;

    // FileDragAndDropTarget
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    std::function<void(const juce::File&)> onSavedToLibrary;
    std::function<void(const juce::File&)> onSendToSampleMap;

    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void lookAndFeelChanged() override;

    void visibilityChanged() override;

    // AudioEngineListener
    void playbackStateChanged(bool isPlaying) override;
    void playbackPositionChanged(double currentSeconds, double totalSeconds) override {}
    void sampleLoaded(const juce::String& filePath) override;
    void loopingStateChanged(bool enabled) override;

    // Timer
    void timerCallback() override;

    // ScrollBar::Listener
    void scrollBarMoved(juce::ScrollBar* scrollBarThatHasMoved, double newRangeStart) override;

    void loadSliceForEditing(int sliceIndex, double startRatio, double endRatio);
    void saveChangesAndUpdateSlice();
    bool hasAudioToEdit() const;
    void deleteSelectedRegion();
    void setEditorTargetFile(const juce::String& filePath, bool fromRecorder = false);
    void clearEditorTarget();
    juce::String getEditorTargetFile() const { return explicitlySentEditorFilePath; }
    std::function<void(const juce::File&)> onSendBackToRecorder;

private:
    int activeEditingSliceIndex { -1 };
    double activeEditingStartRatio { 0.0 };
    double activeEditingEndRatio { 1.0 };
    bool isSliceEditingActive { false };
    // Layout helpers
    juce::Rectangle<float> getWaveformBounds() const;
    juce::Rectangle<int> getControlPanelBounds() const;
    void updateControlVisibility();
    void pushUndoState();
    void performUndo();
    void performRedo();
    void updateUndoRedoButtons();
    void updateSelectionStats();
    void saveEditedCopyToLibrary();
    void sendEditedToSampleMap();
    void previewLoopSeam();
    void showMoreDspMenu();
    void showFileMenu();
    void showSelectMenu();
    void showProcessMenu();
    void showLoopMenu();
    void showSpectralShapeMenu();
    void showSpectralToolsMenu();

    struct EditUndoEntry
    {
        juce::AudioBuffer<float> buffer;
        double sampleRate { 44100.0 };
        double startRatio { 0.0 };
        double endRatio { 1.0 };
        double loopInRatio { 0.0 };
        double loopOutRatio { 1.0 };
        bool loopMarkersSet { false };
    };
    std::vector<EditUndoEntry> undoStack;
    std::vector<EditUndoEntry> redoStack;

    // Painting sub-routines
    void paintTimeRuler(juce::Graphics& g, juce::Rectangle<float> bounds) const;
    void paintWaveform(juce::Graphics& g, juce::Rectangle<float> bounds) const;
    void paintMarkers(juce::Graphics& g, juce::Rectangle<float> bounds) const;
    void paintFadeEnvelopes(juce::Graphics& g, juce::Rectangle<float> bounds) const;
    void paintFadeHandles(juce::Graphics& g, juce::Rectangle<float> bounds) const;
    void paintPlayhead(juce::Graphics& g, juce::Rectangle<float> bounds) const;
    void paintSelectionInfoOverlay(juce::Graphics& g, juce::Rectangle<float> bounds) const;

    // Zero-crossing search helper
    double findNearestZeroCrossing(double ratio) const;

    // Coordinate conversions
    float ratioToX(double ratio, juce::Rectangle<float> bounds) const;
    double xToRatio(float x, juce::Rectangle<float> bounds) const;

    // Export & Editing Actions
    void exportEdited();
    void selectAllRegion();
    void deselectAllRegion();
    void cropToSelection();
    juce::File exportSelectionToRecallClip();
    bool isEngineHoldingEditorTarget() const;
    void refreshEditorCachedWaveform();
    void rebuildEditorCachedPeaksFromBuffer();
    void resetSelection();
    void silenceSelectedRegion();
    void reverseSelectedRegion();
    void normalizeAudioPeak();
    void deverbSelectedRegion();
    void bakeFadesIntoBuffer();
    void playSelectionOnly();
    void applyFadeToBuffer(juce::AudioBuffer<float>& buffer, double sampleRate) const;

    // Fade curve evaluation
    float evaluateFadeCurve(float t, int curveType) const;

    AudioEngine& audioEngine;
    std::unique_ptr<juce::TooltipWindow> tooltipWindow;

    // Transport & editing buttons
    juce::TextButton playPauseButton { "Play" };
    juce::TextButton stopButton { "Stop" };
    juce::TextButton playSelButton { "Play Sel" };
    juce::TextButton loopToggleButton { "Loop" };
    juce::TextButton randomLoopToggleButton { "Rand" };
    juce::TextButton selectAllButton { "Select All" };
    juce::TextButton deselectAllButton { "Deselect All" };
    juce::TextButton cropButton { "Crop" };
    juce::TextButton resetSelectionButton { "Reset" };
    juce::TextButton snapZeroCrossingButton { "Snap 0-X" };

    // DSP Actions bar buttons
    juce::TextButton silenceButton { "Silence" };
    juce::TextButton reverseButton { "Reverse" };
    juce::TextButton normalizeButton { "Normalize" };
    juce::TextButton gainBoostButton { "+3dB" };
    juce::TextButton gainCutButton { "-3dB" };
    juce::TextButton autoTrimButton { "Auto-Trim" };
    juce::TextButton hpFilterButton { "Low Cut" };
    juce::TextButton invertPhaseButton { "Invert Phase" };
    juce::TextButton speed2xButton { "2x Speed" };
    juce::TextButton speedHalfButton { "0.5x Speed" };
    juce::TextButton deverbButton { "Deverb" };
    juce::TextButton bakeFadesButton { "Bake Fades" };
    juce::TextButton loopToSelectionButton { "Loop Sel" };
    juce::TextButton snapLoopZeroButton { "0-X Loop" };
    juce::TextButton dcOffsetButton { "DC Fix" };
    juce::TextButton lpFilterButton { "Hi Cut" };
    juce::TextButton monoSumButton { "Mono Sum" };
    juce::TextButton exportButton { "Export" };
    juce::TextButton saveToLibraryButton { "Save to Library" };
    juce::TextButton sendToSamplerButton { "To Sampler" };
    juce::TextButton undoButton { "Undo" };
    juce::TextButton redoButton { "Redo" };
    juce::TextButton fileMenuButton { "File" };
    juce::TextButton selectMenuButton { "Select" };
    juce::TextButton processMenuButton { "Process" };
    juce::TextButton loopMenuButton { "Loop" };
    juce::TextButton spectralShapeMenuButton { "Shape" };
    juce::TextButton spectralToolsMenuButton { "Spectral Tools" };
    juce::TextButton moreDspButton { "More DSP" };
    juce::TextButton deleteRegionButton { "Delete Selection" };
    juce::TextButton sendBackToRecorderButton { "Send to Recorder" };
    bool cameFromRecorder { false };

    class DragSelectionHandle : public juce::Component,
                                public juce::SettableTooltipClient
    {
    public:
        explicit DragSelectionHandle(EditComponent& ownerRef);
        void paint(juce::Graphics& g) override;
        void mouseEnter(const juce::MouseEvent&) override;
        void mouseExit(const juce::MouseEvent&) override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent& e) override;
    private:
        EditComponent& owner;
        bool hovered { false };
        juce::Point<float> dragStart;
        bool dragStarted { false };
    };
    DragSelectionHandle dragSelectionHandle { *this };
    juce::TextButton previewLoopSeamButton { "Loop Seam" };
    juce::TextButton revertOriginalButton { "Revert" };

    // Fine loop nudge controls
    juce::TextButton loopInNudgeLeft { "<" };
    juce::TextButton loopInNudgeRight { ">" };
    juce::TextButton loopOutNudgeLeft { "<" };
    juce::TextButton loopOutNudgeRight { ">" };

    // Time display labels
    juce::Label startLabel { {}, "Start:" };
    juce::Label endLabel { {}, "End:" };
    juce::Label loopInLabel { {}, "Loop In:" };
    juce::Label loopOutLabel { {}, "Loop Out:" };
    juce::Label startTimeLabel;
    juce::Label endTimeLabel;
    juce::Label loopInTimeLabel;
    juce::Label loopOutTimeLabel;
    juce::Label selectionStatsLabel;
    bool isFileDragOver { false };
    juce::Label sampleNameLabel;
    juce::String lastLoadedFilePath;
    juce::String explicitlySentEditorFilePath;
    WaveformPeaks editorCachedPeaks;
    juce::AudioBuffer<float> editorCachedBuffer;
    double editorCachedSampleRate { 44100.0 };
    double editorCachedStartRatio { 0.0 };
    double editorCachedEndRatio { 1.0 };
    bool editorLoopEnabled { false };

    // Fade controls
    juce::Slider fadeInSlider;
    juce::Slider fadeOutSlider;
    juce::ComboBox fadeInCurveBox;
    juce::ComboBox fadeOutCurveBox;
    juce::Label fadeInLabel { {}, "Fade In" };
    juce::Label fadeOutLabel { {}, "Fade Out" };
    juce::Label fadeInMsLabel;
    juce::Label fadeOutMsLabel;

    // Loop crossfade
    juce::Slider crossfadeSlider;
    juce::Label crossfadeLabel { {}, "X-Fade" };
    juce::Label crossfadeMsLabel;

    // Zoom
    juce::Slider zoomSlider;
    juce::TextButton zoomInButton { "+" };
    juce::TextButton zoomOutButton { "-" };
    juce::Label zoomLabel { {}, "Zoom" };

    // Scroll
    juce::ScrollBar hScrollBar { false };

    // State
    double zoomLevel { 1.0 };      // 1.0 = full view, higher = zoomed in
    double scrollOffset { 0.0 };   // 0.0–1.0 visible start ratio when zoomed
    double totalDurationSecs { 0.0 };
    double currentPositionSecs { 0.0 };
    bool snapToZeroCrossing { false };

    // Loop markers (ratios 0–1)
    double loopInRatio { 0.0 };
    double loopOutRatio { 1.0 };
    bool loopMarkersSet { false };

    // Fade durations in milliseconds
    double fadeInMs { 0.0 };
    double fadeOutMs { 0.0 };
    int fadeInCurveType { 0 };   // 0=Linear, 1=EqualPower, 2=Exponential
    int fadeOutCurveType { 0 };
    double crossfadeMs { 0.0 };

    // Drag state
    enum class DragTarget
    {
        None,
        StartMarker,
        EndMarker,
        LoopInMarker,
        LoopOutMarker,
        LoopRegion,
        CrossfadeHandle,
        FadeInHandle,
        FadeOutHandle,
        DragSelectionOut,
        SelectingRange,
        SelectingSpectralBox,
        SpectralMove,
        SpectralResizeLeft,
        SpectralResizeRight,
        SpectralResizeTop,
        SpectralResizeBottom,
        ScrubbingPlayhead
    };
    DragTarget dragTarget { DragTarget::None };
    DragTarget hoverTarget { DragTarget::None };
    double dragLoopSpan { 0.0 };
    double dragLoopGrabOffset { 0.0 };
    double dragStartRatio { 0.0 };
    double spectralMoveStartT0 { 0.0 };
    double spectralMoveStartT1 { 0.0 };
    float spectralMoveStartNormY0 { 0.0f };
    float spectralMoveStartNormY1 { 1.0f };
    juce::Point<float> lastLassoPixelPos;
    juce::Rectangle<float> getSpectralSelectionRect(juce::Rectangle<float> bounds) const;

    // Spectrogram State & Controls
    enum class SpectralSelectionShape
    {
        Box,
        Time,
        Frequency,
        Lasso,
        Ellipse
    };
    SpectralSelectionShape currentSpectralShape { SpectralSelectionShape::Box };

    juce::TextButton spectralBoxSelectBtn { "Box" };
    juce::TextButton spectralTimeSelectBtn { "Time" };
    juce::TextButton spectralFreqSelectBtn { "Freq" };
    juce::TextButton spectralLassoSelectBtn { "Lasso" };
    juce::TextButton spectralEllipseSelectBtn { "Oval" };

    std::vector<juce::Point<float>> lassoScreenPoints;

    juce::MouseCursor spectralBoxCursor;
    juce::MouseCursor spectralTimeCursor;
    juce::MouseCursor spectralFreqCursor;
    juce::MouseCursor spectralLassoCursor;
    juce::MouseCursor spectralEllipseCursor;
    bool spectralCursorsInitialized { false };

    juce::MouseCursor getSpectralCursor(SpectralSelectionShape shape);
    void initSpectralCursors();
    static juce::MouseCursor createSpectralCursor(SpectralSelectionShape shape);
    void updateShapeButtonStates();

    juce::TextButton spectralToggleButton { "Spectral: OFF" };
    juce::TextButton repairSpectralButton { "Heal / Inpaint" };
    juce::TextButton deHarmonicButton { "De-Harmonic" };
    juce::TextButton denoiseSpectralButton { "Spectral Denoise" };
    juce::TextButton widenSpectralButton { "Stereo Spread" };
    juce::TextButton warmthSpectralButton { "Warmth" };
    juce::TextButton removeSpectralElementButton { "Remove" };
    juce::TextButton boostSpectralButton { "+6dB" };
    juce::TextButton attenuateSpectralButton { "-6dB" };
    juce::TextButton isolateSpectralButton { "Isolate" };

    bool isSpectralView { false };
    juce::Image spectrogramImage;
    bool spectrogramGenerated { false };

    double spectralTimeStart { 0.0 };
    double spectralTimeEnd { 1.0 };
    float spectralFreqLow { 20.0f };
    float spectralFreqHigh { 20000.0f };
    bool hasSpectralBoxSelection { false };
    juce::Point<float> spectralDragStartPos;
    juce::Rectangle<float> spectralDragRect;

    void generateSpectrogram();
    void paintSpectrogram(juce::Graphics& g, juce::Rectangle<float> bounds);
    void repairSpectralSelection();
    void deHarmonicSelection();
    void denoiseSpectralSelection();
    void widenSpectralSelection();
    void warmthSpectralSelection();
    void removeSpectralSelection();
    void boostSpectralSelection();
    void attenuateSpectralSelection();
    void isolateSpectralSelection();
    juce::Rectangle<float> getSelectionDragPillBounds(juce::Rectangle<float> wfBounds) const;
    void exportSelectionAndStartDrag();
    void restartPlaybackFromStart();
};

} // namespace openwav
