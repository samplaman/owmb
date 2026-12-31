#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
#endif

#include "HeaderBarComponent.h"

#include <functional>

namespace openwav
{

class VerticalNavRailComponent : public juce::Component,
                                 private juce::Timer
{
public:
    VerticalNavRailComponent();
    ~VerticalNavRailComponent() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

    void setViewMode(ViewMode mode);
    ViewMode getViewMode() const { return currentMode; }
    juce::TextButton& getSettingsButton() { return settingsButton; }

    std::function<void(ViewMode)> onViewModeSelected;
    std::function<void()> onPanicRequested;
    std::function<void()> onAddFolderRequested;
    std::function<void()> onRescanRequested;
    std::function<void()> onSettingsRequested;

    static constexpr int RailWidth = 54;

private:
    void setupViewButton(juce::TextButton& btn, const juce::String& name,
                         const juce::String& tooltip, ViewMode mode);
    void setupUtilButton(juce::TextButton& btn, const juce::String& name,
                         const juce::String& tooltip, std::function<void()> cb);
    void triggerPressAnimation(juce::TextButton& btn, bool isDanger = false);
    void timerCallback() override;
    juce::TextButton* buttonForMode(ViewMode mode);

    ViewMode currentMode { ViewMode::List };

    // Top view navigation icons
    juce::TextButton btnListView { "List" };
    juce::TextButton btnCloudView { "Cloud" };
    juce::TextButton btnCommunityView { "Community" };

    juce::TextButton btnRecordView { "Record" };
    juce::TextButton btnAnalysisView { "Analysis" };
    juce::TextButton btnEditView { "Edit" };
    juce::TextButton btnSampleMapView { "Sample Map" };

    juce::TextButton btnSamplerRackView { "Sampler Rack" };
    juce::TextButton btnPerformanceView { "Rack" };
    juce::TextButton btnMixerView { "Mixer" };
    juce::TextButton btnCueSheetView { "Cue Sheet" };

    // Bottom utility icons
    juce::TextButton panicButton { "Panic" };
    juce::TextButton addFolderButton { "+ Add Folder" };
    juce::TextButton rescanButton { "Rescan" };
    juce::TextButton settingsButton { "Settings" };

    int divider1Y { -1 };
    int divider2Y { -1 };
    int bottomDividerY { -1 };
    juce::Rectangle<int> activeIndicatorBounds;

    // Sliding active indicator bar state
    float indicatorY { -1.0f };
    float indicatorTargetY { -1.0f };
    float indicatorHeight { 0.0f };

    // Brief press pop + expanding ripple ring state
    struct PressAnim
    {
        juce::TextButton* button { nullptr };
        float progress { 1.0f }; // 0.0 -> 1.0
        bool isDanger { false };
    };
    PressAnim pressAnim;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VerticalNavRailComponent)
};

} // namespace openwav
