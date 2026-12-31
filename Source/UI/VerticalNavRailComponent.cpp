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

VerticalNavRailComponent::~VerticalNavRailComponent()
{
    stopTimer();
    if (pressAnim.button != nullptr)
        pressAnim.button->setTransform(juce::AffineTransform());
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
    btn.onClick = [this, &btn, mode] {
        triggerPressAnimation(btn, false);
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
    const bool isDanger = (name == "Panic");
    btn.onClick = [this, &btn, isDanger, callback = std::move(cb)] {
        triggerPressAnimation(btn, isDanger);
        if (callback)
            callback();
    };
    addAndMakeVisible(btn);
}

juce::TextButton* VerticalNavRailComponent::buttonForMode(ViewMode mode)
{
    switch (mode)
    {
        case ViewMode::List:        return &btnListView;
        case ViewMode::Folders:     return &btnListView;
        case ViewMode::Cloud:       return &btnCloudView;
        case ViewMode::Libraries:   return &btnCommunityView;
        case ViewMode::Community:   return &btnCommunityView;
        case ViewMode::Record:      return &btnRecordView;
        case ViewMode::Analysis:    return &btnAnalysisView;
        case ViewMode::Edit:        return &btnEditView;
        case ViewMode::SampleMap:   return &btnSampleMapView;
        case ViewMode::SamplerRack: return &btnSamplerRackView;
        case ViewMode::Performance: return &btnPerformanceView;
        case ViewMode::Mixer:       return &btnMixerView;
        case ViewMode::CueSheet:    return &btnCueSheetView;
    }
    return &btnListView;
}

void VerticalNavRailComponent::triggerPressAnimation(juce::TextButton& btn, bool isDanger)
{
    if (pressAnim.button != nullptr && pressAnim.button != &btn)
        pressAnim.button->setTransform(juce::AffineTransform());

    pressAnim.button = &btn;
    pressAnim.progress = 0.0f;
    pressAnim.isDanger = isDanger;

    if (!isTimerRunning())
        startTimerHz(60);
    repaint();
}

void VerticalNavRailComponent::timerCallback()
{
    bool keepRunning = false;

    // 1. Brief spring pop + ripple ring (~220 ms)
    if (pressAnim.button != nullptr)
    {
        pressAnim.progress += 0.075f;
        if (pressAnim.progress >= 1.0f)
        {
            pressAnim.button->setTransform(juce::AffineTransform());
            pressAnim.button = nullptr;
            pressAnim.progress = 1.0f;
        }
        else
        {
            const float t = pressAnim.progress;
            float scale = 1.0f;
            if (t < 0.28f)
            {
                // Quick squash down: 1.0 -> 0.86
                const float u = t / 0.28f;
                scale = 1.0f - 0.14f * (u * u);
            }
            else if (t < 0.65f)
            {
                // Rebound overshoot: 0.86 -> 1.07
                const float u = (t - 0.28f) / 0.37f;
                const float ease = 1.0f - (1.0f - u) * (1.0f - u);
                scale = 0.86f + 0.21f * ease;
            }
            else
            {
                // Settle back: 1.07 -> 1.0
                const float u = (t - 0.65f) / 0.35f;
                const float ease = u * (2.0f - u);
                scale = 1.07f - 0.07f * ease;
            }

            const auto b = pressAnim.button->getBounds().toFloat();
            pressAnim.button->setTransform(
                juce::AffineTransform::scale(scale, scale, b.getCentreX(), b.getCentreY()));
            keepRunning = true;
        }
    }

    // 2. Smoothly slide active indicator bar toward target Y
    if (indicatorTargetY >= 0.0f)
    {
        if (indicatorY < 0.0f)
            indicatorY = indicatorTargetY;

        const float diff = indicatorTargetY - indicatorY;
        if (std::abs(diff) > 0.35f)
        {
            indicatorY += diff * 0.32f;
            keepRunning = true;
        }
        else
        {
            indicatorY = indicatorTargetY;
        }
    }

    repaint();
    if (!keepRunning)
        stopTimer();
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

    juce::TextButton* activeBtn = buttonForMode(mode);
    const float targetY = static_cast<float>(activeBtn->getY() + 4);
    const float targetH = static_cast<float>(juce::jmax(0, activeBtn->getHeight() - 8));
    activeIndicatorBounds = juce::Rectangle<int>(0, activeBtn->getY() + 4, 2, activeBtn->getHeight() - 8);
    indicatorTargetY = targetY;
    indicatorHeight = targetH;

    if (indicatorY < 0.0f || targetH <= 0.0f)
    {
        indicatorY = targetY;
    }
    else if (std::abs(indicatorTargetY - indicatorY) > 0.35f && !isTimerRunning())
    {
        startTimerHz(60);
    }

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

    // Sliding active view left accent bar
    if (indicatorHeight > 0.0f && indicatorY >= 0.0f)
    {
        g.setColour(OpenWavLookAndFeel::accentCyan);
        g.fillRoundedRectangle(0.0f, indicatorY, 2.0f, indicatorHeight, 1.0f);
    }
    else if (!activeIndicatorBounds.isEmpty())
    {
        g.setColour(OpenWavLookAndFeel::accentCyan);
        g.fillRoundedRectangle(activeIndicatorBounds.toFloat(), 1.0f);
    }
}

void VerticalNavRailComponent::paintOverChildren(juce::Graphics& g)
{
    if (pressAnim.button == nullptr || pressAnim.progress >= 1.0f)
        return;

    const float t = pressAnim.progress;
    const float easeOut = 1.0f - (1.0f - t) * (1.0f - t);
    const auto b = pressAnim.button->getBounds().toFloat();
    const float cx = b.getCentreX();
    const float cy = b.getCentreY();
    const float baseR = std::min(b.getWidth(), b.getHeight()) * 0.48f;
    const float r = baseR + easeOut * 8.0f;
    const float alpha = (1.0f - easeOut) * 0.60f;
    const float strokeW = 2.0f * (1.0f - easeOut * 0.55f);

    const auto ringCol = pressAnim.isDanger
        ? OpenWavLookAndFeel::favoriteRed
        : OpenWavLookAndFeel::accentCyan;

    g.setColour(ringCol.withAlpha(alpha));
    g.drawEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f, strokeW);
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
