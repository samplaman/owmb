#include "VerticalNavRailComponent.h"
#include "OpenWavLookAndFeel.h"

namespace openwav
{

VerticalNavRailComponent::VerticalNavRailComponent()
{
    // Browse group
    setupViewButton(btnListView, "List", "List View", ViewMode::List);
    setupViewButton(btnCloudView, "Cloud", "3D Cloud View", ViewMode::Cloud);
    setupViewButton(btnCommunityView, "Community", "OWMB Community Libraries", ViewMode::Community);

    // Edit / Create group
    setupViewButton(btnRecordView, "Record", "Recorder", ViewMode::Record);
    setupViewButton(btnAnalysisView, "Analysis", "Acoustic Analysis", ViewMode::Analysis);
    setupViewButton(btnEditView, "Edit", "Waveform & Spectral Editor", ViewMode::Edit);
    setupViewButton(btnSampleMapView, "Sample Map", "Sample Map Editor", ViewMode::SampleMap);

    // Play / Mix group
    setupViewButton(btnSamplerRackView, "Sampler Rack", "Sampler Rack", ViewMode::SamplerRack);
    setupViewButton(btnPerformanceView, "Rack", "FX Rack", ViewMode::Performance);
    setupViewButton(btnMixerView, "Mixer", "Multi-Out Mixer", ViewMode::Mixer);
    setupViewButton(btnCueSheetView, "Cue Sheet", "Cue Sheet / Used Samples", ViewMode::CueSheet);

    // Bottom utility icons
    setupUtilButton(panicButton, "Panic", "Panic: Kill all sounds, voices & stuck MIDI",
                    [this] { if (onPanicRequested) onPanicRequested(); });
    setupUtilButton(addFolderButton, "+ Add Folder", "Add Folder to Library",
                    [this] { if (onAddFolderRequested) onAddFolderRequested(); });
    setupUtilButton(rescanButton, "Rescan", "Rescan Library Folders",
                    [this] { if (onRescanRequested) onRescanRequested(); });
    setupUtilButton(settingsButton, "Settings", "Settings",
                    [this] { if (onSettingsRequested) onSettingsRequested(); });

    setViewMode(ViewMode::List);
}

void VerticalNavRailComponent::setupViewButton(juce::TextButton& btn,
                                               const juce::String& name,
                                               const juce::String& tooltip,
                                               ViewMode mode)
{
    btn.setComponentID("headerViewBtn");
    btn.getProperties().set("roundNavBtn", true);
    btn.setName(name);
    btn.setButtonText(name);
    btn.setTooltip(tooltip);
    btn.onClick = [this, mode] {
        setViewMode(mode);
        if (onViewModeSelected)
            onViewModeSelected(mode);
    };
    addAndMakeVisible(btn);
}

void VerticalNavRailComponent::setupUtilButton(juce::TextButton& btn,
                                               const juce::String& name,
                                               const juce::String& tooltip,
                                               std::function<void()> cb)
{
    btn.setComponentID("iconOnlyBtn");
    btn.getProperties().set("roundNavBtn", true);
    btn.setName(name);
    btn.setButtonText(name);
    btn.setTooltip(tooltip);
    btn.onClick = std::move(cb);
    addAndMakeVisible(btn);
}

void VerticalNavRailComponent::setViewMode(ViewMode mode)
{
    currentMode = mode;

    btnListView.setToggleState(mode == ViewMode::List, juce::dontSendNotification);
    btnCloudView.setToggleState(mode == ViewMode::Cloud, juce::dontSendNotification);
    btnCommunityView.setToggleState(mode == ViewMode::Community, juce::dontSendNotification);
    btnRecordView.setToggleState(mode == ViewMode::Record, juce::dontSendNotification);
    btnAnalysisView.setToggleState(mode == ViewMode::Analysis, juce::dontSendNotification);
    btnEditView.setToggleState(mode == ViewMode::Edit, juce::dontSendNotification);
    btnSampleMapView.setToggleState(mode == ViewMode::SampleMap, juce::dontSendNotification);
    btnSamplerRackView.setToggleState(mode == ViewMode::SamplerRack, juce::dontSendNotification);
    btnPerformanceView.setToggleState(mode == ViewMode::Performance, juce::dontSendNotification);
    btnMixerView.setToggleState(mode == ViewMode::Mixer, juce::dontSendNotification);
    btnCueSheetView.setToggleState(mode == ViewMode::CueSheet, juce::dontSendNotification);

    juce::TextButton* activeBtn = &btnListView;
    switch (mode)
    {
        case ViewMode::List:        activeBtn = &btnListView; break;
        case ViewMode::Folders:     activeBtn = &btnListView; break;
        case ViewMode::Cloud:       activeBtn = &btnCloudView; break;
        case ViewMode::Libraries:   activeBtn = &btnCommunityView; break;
        case ViewMode::Community:   activeBtn = &btnCommunityView; break;
        case ViewMode::Record:      activeBtn = &btnRecordView; break;
        case ViewMode::Analysis:    activeBtn = &btnAnalysisView; break;
        case ViewMode::Edit:        activeBtn = &btnEditView; break;
        case ViewMode::SampleMap:   activeBtn = &btnSampleMapView; break;
        case ViewMode::SamplerRack: activeBtn = &btnSamplerRackView; break;
        case ViewMode::Performance: activeBtn = &btnPerformanceView; break;
        case ViewMode::Mixer:       activeBtn = &btnMixerView; break;
        case ViewMode::CueSheet:    activeBtn = &btnCueSheetView; break;
    }

    activeIndicatorBounds = juce::Rectangle<int>(0, activeBtn->getY() + 4, 2, activeBtn->getHeight() - 8);
    repaint();
}

void VerticalNavRailComponent::lookAndFeelChanged()
{
    repaint();
}

void VerticalNavRailComponent::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgHeader);

    // Crisp right divider matching the ADSR vertical rail aesthetic
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawRect(getLocalBounds().removeFromRight(1));

    // Subtle horizontal group dividers
    g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.65f));
    if (divider1Y > 0)
        g.drawHorizontalLine(divider1Y, 10.0f, static_cast<float>(getWidth() - 10));
    if (divider2Y > 0)
        g.drawHorizontalLine(divider2Y, 10.0f, static_cast<float>(getWidth() - 10));
    if (bottomDividerY > 0)
        g.drawHorizontalLine(bottomDividerY, 10.0f, static_cast<float>(getWidth() - 10));

    // Active view left accent bar
    if (!activeIndicatorBounds.isEmpty())
    {
        g.setColour(OpenWavLookAndFeel::accentCyan);
        g.fillRoundedRectangle(activeIndicatorBounds.toFloat(), 1.0f);
    }
}

void VerticalNavRailComponent::resized()
{
    auto area = getLocalBounds().reduced(10, 10);
    const int btnSize = area.getWidth();
    const int gap = 7;
    const int divPad = 8;

    // Bottom utility icons anchored at the bottom (just like the reference screenshot)
    auto bottomArea = area.removeFromBottom(4 * btnSize + 3 * gap);
    settingsButton.setBounds(bottomArea.removeFromBottom(btnSize));
    bottomArea.removeFromBottom(gap);
    rescanButton.setBounds(bottomArea.removeFromBottom(btnSize));
    bottomArea.removeFromBottom(gap);
    addFolderButton.setBounds(bottomArea.removeFromBottom(btnSize));
    bottomArea.removeFromBottom(gap);
    panicButton.setBounds(bottomArea.removeFromBottom(btnSize));
    bottomDividerY = panicButton.getY() - divPad;

    // Top view icons (shrink slightly if window height is very compact)
    const int availTopH = area.getHeight() - 16;
    const int idealH = 11 * btnSize + 8 * gap + 2 * (divPad * 2 + 1);
    const int topBtnSize = (availTopH < idealH && availTopH > 200)
        ? juce::jlimit(22, btnSize, (availTopH - 8 * 2 - 20) / 11)
        : btnSize;
    const int topGap = (availTopH < idealH) ? 4 : gap;
    const int topXOffset = (btnSize - topBtnSize) / 2;

    auto placeTop = [&](juce::TextButton& b) {
        auto row = area.removeFromTop(topBtnSize);
        b.setBounds(row.getX() + topXOffset, row.getY(), topBtnSize, topBtnSize);
        area.removeFromTop(topGap);
    };

    placeTop(btnListView);
    placeTop(btnCloudView);
    placeTop(btnCommunityView);

    divider1Y = area.getY() + divPad - topGap;
    area.removeFromTop(divPad * 2 - topGap);

    placeTop(btnRecordView);
    placeTop(btnAnalysisView);
    placeTop(btnEditView);
    placeTop(btnSampleMapView);

    divider2Y = area.getY() + divPad - topGap;
    area.removeFromTop(divPad * 2 - topGap);

    placeTop(btnSamplerRackView);
    placeTop(btnPerformanceView);
    placeTop(btnMixerView);
    placeTop(btnCueSheetView);

    setViewMode(currentMode);
}

} // namespace openwav
