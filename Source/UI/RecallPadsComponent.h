#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
 #include <juce_audio_formats/juce_audio_formats.h>
#endif

#include "../Audio/AudioEngine.h"
#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace openwav
{

/**
 * Horizontal strip of persistent Recall Pads placed directly below the main transport bar.
 * Users can drag audio files from Finder or from OWMB views onto any pad to store them
 * for quick auditioning, editing, mapping, or dragging out later (persisted across restarts).
 */
class RecallPadsComponent : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            public juce::DragAndDropTarget
{
public:
    static constexpr int kNumPads = 16;

    explicit RecallPadsComponent(AudioEngine& engine);
    ~RecallPadsComponent() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

    // External file drag-and-drop
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragMove(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

    // Internal JUCE drag-and-drop
    bool isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& details) override;
    void itemDragMove(const juce::DragAndDropTarget::SourceDetails& details) override;
    void itemDragExit(const juce::DragAndDropTarget::SourceDetails& details) override;
    void itemDropped(const juce::DragAndDropTarget::SourceDetails& details) override;

    // Callbacks into main editor
    std::function<void(const juce::File&)> onSendToEditor;
    std::function<void(const juce::File&)> onSendToSampleMap;

    void assignFileToPad(int padIndex, const juce::File& file, bool save = true);
    void clearPad(int padIndex, bool save = true);
    void clearAllPads();
    void loadFromDisk();
    void saveToDisk() const;

private:
    struct PadSlot
    {
        juce::File file;
        juce::String displayName;
        double durationSecs { 0.0 };
        std::vector<float> peaks;
        bool hasAudio() const { return file.existsAsFile(); }
    };

    class PadsGrid : public juce::Component
    {
    public:
        explicit PadsGrid(RecallPadsComponent& ownerRef);

        void paint(juce::Graphics& g) override;
        void mouseMove(const juce::MouseEvent& e) override;
        void mouseExit(const juce::MouseEvent& e) override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseUp(const juce::MouseEvent& e) override;
        void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

        juce::Rectangle<float> getPadBounds(int index) const;
        int getPadIndexAt(juce::Point<float> pos) const;
        void updateSize(int viewportWidth, int viewportHeight);

    private:
        RecallPadsComponent& owner;
        int clickedPad { -1 };
        juce::Point<float> dragStartPos;
        bool dragInitiated { false };
    };

    static bool isSupportedAudioFile(const juce::File& f);
    static juce::File getStorageFile();
    void computePeaks(PadSlot& slot) const;
    void showPadContextMenu(int padIndex, juce::Point<int> screenPos);
    void openFileChooserForPad(int padIndex);
    int padIndexFromParentPos(int x, int y) const;

    void scrollPadsBy(int deltaX);
    void updateScrollButtons();

    AudioEngine& audioEngine;
    std::array<PadSlot, kNumPads> pads;
    int hoveredPad { -1 };
    int activePad { -1 };
    int dragOverPad { -1 };

    juce::TextButton scrollLeftBtn { "<" };
    juce::TextButton scrollRightBtn { ">" };
    juce::Viewport viewport;
    PadsGrid grid;
    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RecallPadsComponent)
};

} // namespace openwav
