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

class VerticalNavRailComponent : public juce::Component
{
public:
    VerticalNavRailComponent();
    ~VerticalNavRailComponent() override = default;

    void paint(juce::Graphics& g) override;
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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VerticalNavRailComponent)
};

} // namespace openwav
