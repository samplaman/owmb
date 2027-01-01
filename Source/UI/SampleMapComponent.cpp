#include "SampleMapComponent.h"
#include "OpenWavLookAndFeel.h"
#include "LorisResynthesisDialog.h"
#include "../Audio/WavetableConverter.h"
#include "ShortcutManager.h"
#include "../Models/SfzParser.h"
#include "../Models/DecentSamplerFormat.h"
#include "../Models/Exs24Format.h"
#include "../Models/SoundFont2Format.h"
#include "../Models/AbletonAdvFormat.h"
#include "../Models/MpcXpmFormat.h"
#include "../Models/BitwigMultisampleFormat.h"
#include "../Models/SoundboxFormat.h"
#include "../Models/HiseSampleMapFormat.h"
#include "AutoSamplerDialog.h"
#include "ToastOverlay.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <regex>
#include <set>
#include <thread>
// Rebuild trigger

namespace openwav
{

// ─────────────────────────────────────────────────────────
//  VelocityCurveComponent Implementation
// ─────────────────────────────────────────────────────────
VelocityCurveComponent::VelocityCurveComponent()
{
    setOpaque(false);
}

void VelocityCurveComponent::setSensitivity(float s)
{
    sensitivity = juce::jlimit(0.0f, 1.0f, s);
    repaint();
}

void VelocityCurveComponent::setCurve(float c)
{
    curve = juce::jlimit(-1.0f, 1.0f, c);
    repaint();
}

void VelocityCurveComponent::setCurveMode(int mode)
{
    curveMode = mode;
    repaint();
}

void VelocityCurveComponent::setMinFloor(int floorVal)
{
    minFloor = juce::jlimit(0, 127, floorVal);
    repaint();
}

float VelocityCurveComponent::computeResponse(float inVel) const
{
    if (inVel <= 0.0001f) return 0.0f;
    float v = juce::jlimit(0.0f, 1.0f, inVel);

    float curved = v;
    if (curveMode == 4) // Fixed
    {
        curved = 1.0f;
    }
    else if (curveMode == 3) // S-Curve
    {
        curved = v * v * (3.0f - 2.0f * v);
        if (std::abs(curve) > 0.01f)
        {
            float c = juce::jlimit(-1.0f, 1.0f, curve);
            if (c > 0.0f) curved = std::pow(curved, 1.0f + 2.5f * c);
            else curved = std::pow(curved, 1.0f / (1.0f - 2.5f * c));
        }
    }
    else
    {
        float c = juce::jlimit(-1.0f, 1.0f, curve);
        if (curveMode == 1 && c <= 0.0f) c = 0.5f;
        else if (curveMode == 2 && c >= 0.0f) c = -0.5f;

        if (c > 0.001f)
            curved = std::pow(v, 1.0f + 2.5f * c);
        else if (c < -0.001f)
            curved = std::pow(v, 1.0f / (1.0f - 2.5f * c));
        else
            curved = v;
    }

    float out = (1.0f - sensitivity) + sensitivity * curved;
    if (minFloor > 0)
    {
        float fNorm = static_cast<float>(minFloor) / 127.0f;
        out = fNorm + (1.0f - fNorm) * out;
    }
    return juce::jlimit(0.0f, 1.0f, out);
}

void VelocityCurveComponent::triggerHit(int velInt)
{
    lastHitVel = juce::jlimit(0, 127, velInt);
    float inNorm = static_cast<float>(lastHitVel) / 127.0f;
    lastHitResponse = computeResponse(inNorm);
    lastHitTimeMs = juce::Time::getMillisecondCounter();

    if (onVelocityHit)
    {
        int outVel = juce::jlimit(0, 127, static_cast<int>(lastHitResponse * 127.0f + 0.5f));
        float db = (lastHitResponse > 0.001f) ? (20.0f * std::log10(lastHitResponse)) : -60.0f;
        onVelocityHit(lastHitVel, outVel, db);
    }

    repaint();
}

void VelocityCurveComponent::updateHitFade()
{
    if (lastHitVel >= 0)
    {
        uint32_t now = juce::Time::getMillisecondCounter();
        if (now - lastHitTimeMs > 1200)
        {
            lastHitVel = -1;
        }
        repaint();
    }
}

juce::Rectangle<float> VelocityCurveComponent::getGraphArea() const
{
    return getLocalBounds().toFloat().reduced(14.0f, 12.0f);
}

juce::Point<float> VelocityCurveComponent::getNodePosition(const juce::Rectangle<float>& graphArea) const
{
    float inNorm = 0.5f;
    float outNorm = computeResponse(inNorm);
    float x = graphArea.getX() + inNorm * graphArea.getWidth();
    float y = graphArea.getBottom() - outNorm * graphArea.getHeight();
    return { x, y };
}

void VelocityCurveComponent::paint(juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    auto graphArea = getGraphArea();

    // Background card
    g.setColour(OpenWavLookAndFeel::bgDark.withAlpha(0.75f));
    g.fillRoundedRectangle(area, 6.0f);
    g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.35f));
    g.drawRoundedRectangle(area, 6.0f, 1.0f);

    // Inner graph grid background
    g.setColour(juce::Colour(0xff101318));
    g.fillRect(graphArea);

    // Grid lines at 32, 64, 96 (25%, 50%, 75%)
    g.setFont(juce::Font(juce::FontOptions(8.0f)));
    for (int v : { 32, 64, 96 })
    {
        float ratio = static_cast<float>(v) / 127.0f;
        float x = graphArea.getX() + ratio * graphArea.getWidth();
        float y = graphArea.getBottom() - ratio * graphArea.getHeight();

        g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.2f));
        g.drawVerticalLine(static_cast<int>(x), graphArea.getY(), graphArea.getBottom());
        g.drawHorizontalLine(static_cast<int>(y), graphArea.getX(), graphArea.getRight());

        g.setColour(OpenWavLookAndFeel::textSecondary.withAlpha(0.4f));
        g.drawText(juce::String(v), x - 10.0f, graphArea.getBottom() + 1.0f, 20.0f, 9.0f, juce::Justification::centred);
        g.drawText(juce::String(v), graphArea.getX() - 14.0f, y - 5.0f, 12.0f, 10.0f, juce::Justification::right);
    }

    // Diagonal 1:1 reference line (linear baseline)
    {
        g.setColour(OpenWavLookAndFeel::textSecondary.withAlpha(0.18f));
        juce::Line<float> diag(graphArea.getX(), graphArea.getBottom(), graphArea.getRight(), graphArea.getY());
        float dashes[] = { 3.0f, 3.0f };
        g.drawDashedLine(diag, dashes, 2, 1.0f);
    }

    // Build the curve path
    juce::Path curvePath;
    juce::Path fillPath;

    int steps = 64;
    for (int i = 0; i <= steps; ++i)
    {
        float inNorm = static_cast<float>(i) / static_cast<float>(steps);
        float outNorm = computeResponse(inNorm);
        float px = graphArea.getX() + inNorm * graphArea.getWidth();
        float py = graphArea.getBottom() - outNorm * graphArea.getHeight();

        if (i == 0)
        {
            curvePath.startNewSubPath(px, py);
            fillPath.startNewSubPath(px, graphArea.getBottom());
            fillPath.lineTo(px, py);
        }
        else
        {
            curvePath.lineTo(px, py);
            fillPath.lineTo(px, py);
        }
    }
    fillPath.lineTo(graphArea.getRight(), graphArea.getBottom());
    fillPath.closeSubPath();

    // Fill under curve with glowing cyan gradient
    juce::ColourGradient fillGrad(OpenWavLookAndFeel::accentCyan.withAlpha(0.28f), graphArea.getX(), graphArea.getY(),
                                  OpenWavLookAndFeel::accentCyan.withAlpha(0.02f), graphArea.getX(), graphArea.getBottom(), false);
    g.setGradientFill(fillGrad);
    g.fillPath(fillPath);

    // Glowing stroke for curve
    g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.35f));
    g.strokePath(curvePath, juce::PathStrokeType(4.0f));
    g.setColour(OpenWavLookAndFeel::accentCyan);
    g.strokePath(curvePath, juce::PathStrokeType(2.0f));

    // Interactive Control Node at Center
    auto nodePos = getNodePosition(graphArea);
    float nodeRadius = (isHoveringNode || isDraggingNode) ? 6.5f : 5.0f;

    // Node outer glow
    g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.4f));
    g.fillEllipse(nodePos.x - nodeRadius - 3.0f, nodePos.y - nodeRadius - 3.0f, (nodeRadius + 3.0f) * 2.0f, (nodeRadius + 3.0f) * 2.0f);
    // Node body
    g.setColour(juce::Colours::white);
    g.fillEllipse(nodePos.x - nodeRadius, nodePos.y - nodeRadius, nodeRadius * 2.0f, nodeRadius * 2.0f);
    g.setColour(OpenWavLookAndFeel::accentCyan.darker(0.3f));
    g.drawEllipse(nodePos.x - nodeRadius, nodePos.y - nodeRadius, nodeRadius * 2.0f, nodeRadius * 2.0f, 1.5f);

    // Live Audition / Hit Dot animation
    if (lastHitVel >= 0)
    {
        uint32_t now = juce::Time::getMillisecondCounter();
        float ageMs = static_cast<float>(now - lastHitTimeMs);
        float alpha = juce::jlimit(0.0f, 1.0f, 1.0f - (ageMs / 1200.0f));

        if (alpha > 0.01f)
        {
            float inNorm = static_cast<float>(lastHitVel) / 127.0f;
            float hitX = graphArea.getX() + inNorm * graphArea.getWidth();
            float hitY = graphArea.getBottom() - lastHitResponse * graphArea.getHeight();

            // Animated pulsing halo
            g.setColour(juce::Colours::white.withAlpha(0.25f * alpha));
            g.fillEllipse(hitX - 9.0f, hitY - 9.0f, 18.0f, 18.0f);

            g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.85f * alpha));
            g.fillEllipse(hitX - 5.0f, hitY - 5.0f, 10.0f, 10.0f);

            g.setColour(juce::Colours::white.withAlpha(alpha));
            g.fillEllipse(hitX - 2.5f, hitY - 2.5f, 5.0f, 5.0f);

            // Small badge showing input and output
            int outV = juce::jlimit(0, 127, static_cast<int>(lastHitResponse * 127.0f + 0.5f));
            juce::String badge = juce::String(lastHitVel) + " -> " + juce::String(outV);
            g.setFont(juce::Font(juce::FontOptions(8.5f).withStyle("Bold")));
            g.setColour(OpenWavLookAndFeel::bgDark.withAlpha(0.85f * alpha));
            float badgeW = 38.0f;
            float badgeX = juce::jlimit(graphArea.getX(), graphArea.getRight() - badgeW, hitX - badgeW * 0.5f);
            float badgeY = (hitY - 18.0f < graphArea.getY()) ? (hitY + 8.0f) : (hitY - 17.0f);
            g.fillRoundedRectangle(badgeX, badgeY, badgeW, 12.0f, 3.0f);
            g.setColour(juce::Colours::white.withAlpha(alpha));
            g.drawText(badge, badgeX, badgeY, badgeW, 12.0f, juce::Justification::centred);
        }
    }

    // Border around graph
    g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.4f));
    g.drawRect(graphArea, 1.0f);

    // Coordinate axis tags
    g.setFont(juce::Font(juce::FontOptions(7.5f)));
    g.setColour(OpenWavLookAndFeel::textSecondary.withAlpha(0.5f));
    g.drawText("IN: 0", graphArea.getX(), graphArea.getBottom() + 1.0f, 24.0f, 9.0f, juce::Justification::left);
    g.drawText("127", graphArea.getRight() - 18.0f, graphArea.getBottom() + 1.0f, 18.0f, 9.0f, juce::Justification::right);
    g.drawText("OUT: 127", graphArea.getX() + 2.0f, graphArea.getY() + 2.0f, 40.0f, 8.0f, juce::Justification::left);
}

void VelocityCurveComponent::mouseDown(const juce::MouseEvent& e)
{
    auto graphArea = getGraphArea();
    auto nodePos = getNodePosition(graphArea);
    if (e.position.getDistanceFrom(nodePos) <= 12.0f)
    {
        isDraggingNode = true;
    }
    else if (graphArea.contains(e.position))
    {
        isDraggingNode = true;
        mouseDrag(e);
    }
}

void VelocityCurveComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (isDraggingNode)
    {
        auto graphArea = getGraphArea();
        float normX = juce::jlimit(0.0f, 1.0f, (e.position.x - graphArea.getX()) / graphArea.getWidth());
        float normY = juce::jlimit(0.0f, 1.0f, 1.0f - (e.position.y - graphArea.getY()) / graphArea.getHeight());

        float expectedLinear = normX;
        float diff = normY - expectedLinear;
        float newCurve = juce::jlimit(-1.0f, 1.0f, diff * 3.5f);
        curve = newCurve;
        curveMode = 0;

        if (e.mods.isShiftDown())
        {
            sensitivity = juce::jlimit(0.0f, 1.0f, normY);
        }

        repaint();
        if (onCurveChanged)
            onCurveChanged(sensitivity, curve, curveMode);
    }
}

void VelocityCurveComponent::mouseUp(const juce::MouseEvent&)
{
    isDraggingNode = false;
    repaint();
}

void VelocityCurveComponent::mouseMove(const juce::MouseEvent& e)
{
    auto graphArea = getGraphArea();
    auto nodePos = getNodePosition(graphArea);
    bool nearNode = (e.position.getDistanceFrom(nodePos) <= 10.0f);
    if (nearNode != isHoveringNode)
    {
        isHoveringNode = nearNode;
        repaint();
    }
    hoverPos = e.position;
}

void VelocityCurveComponent::mouseExit(const juce::MouseEvent&)
{
    isHoveringNode = false;
    repaint();
}

namespace
{
SampleEditSettings makeZoneEditSettings(const SampleMapZone& z, bool allowLoopPoints)
{
    SampleEditSettings es;
    es.sampleStartRatio = z.sampleStartRatio;
    es.sampleEndRatio = z.sampleEndRatio;
    if (allowLoopPoints)
    {
        es.loopInRatio = z.loopInRatio;
        es.loopOutRatio = z.loopOutRatio;
        es.loopCrossfadeMs = z.loopCrossfadeMs;
        es.loopMarkersSet = z.loopMarkersSet;
        es.isLooping = z.isLooping;
    }
    es.fadeInMs = z.fadeInMs;
    es.fadeOutMs = z.fadeOutMs;
    es.fadeInCurveType = z.fadeInCurveType;
    es.fadeOutCurveType = z.fadeOutCurveType;
    return es;
}
} // namespace

// ─────────────────────────────────────────────────────────
//  InstanceLockOverlay Implementation
// ─────────────────────────────────────────────────────────
SampleMapComponent::InstanceLockOverlay::InstanceLockOverlay(SampleMapComponent& ownerComp)
    : owner(ownerComp)
{
    setInterceptsMouseClicks(true, true);

    slotCombo.setTooltip("Choose which independent Sampler Rack instance to open in Sample Map View");
    addAndMakeVisible(slotCombo);

    editSlotBtn.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.28f));
    editSlotBtn.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    editSlotBtn.onClick = [this] {
        const int idx = slotCombo.getSelectedId() - 1;
        if (idx >= 0 && owner.onSwitchRackSlotRequested)
            owner.onSwitchRackSlotRequested(idx);
    };
    addAndMakeVisible(editSlotBtn);

    newSlotBtn.onClick = [this] {
        if (owner.onCreateNewRackSlotRequested)
            owner.onCreateNewRackSlotRequested();
    };
    addAndMakeVisible(newSlotBtn);

    openRackBtn.onClick = [this] {
        if (owner.onOpenSamplerRackRequested)
            owner.onOpenSamplerRackRequested();
    };
    addAndMakeVisible(openRackBtn);
}

void SampleMapComponent::InstanceLockOverlay::refreshSlots(const std::vector<RackSlotSummary>& slots)
{
    slotCombo.clear(juce::dontSendNotification);
    for (size_t i = 0; i < slots.size(); ++i)
    {
        const auto& s = slots[i];
        slotCombo.addItem("#" + juce::String(s.index + 1) + "  " + s.name, static_cast<int>(i) + 1);
    }
    if (!slots.empty())
        slotCombo.setSelectedId(1, juce::dontSendNotification);
    editSlotBtn.setEnabled(!slots.empty());
}

void SampleMapComponent::InstanceLockOverlay::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark.withAlpha(0.88f));

    const float cardW = juce::jmin(480.0f, static_cast<float>(getWidth()) - 40.0f);
    const float cardH = 210.0f;
    auto card = juce::Rectangle<float>((getWidth() - cardW) * 0.5f, (getHeight() - cardH) * 0.5f, cardW, cardH);

    g.setColour(OpenWavLookAndFeel::bgCard);
    g.fillRoundedRectangle(card, 10.0f);
    g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.45f));
    g.drawRoundedRectangle(card, 10.0f, 1.4f);

    auto inner = card.reduced(22.0f, 18.0f);
    g.setColour(juce::Colours::white);
    g.setFont(OpenWavLookAndFeel::getTitleFont(16.0f));
    g.drawText("Select a Sampler Instance to Edit", inner.removeFromTop(26.0f), juce::Justification::centred);

    g.setColour(OpenWavLookAndFeel::textSecondary);
    g.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, false));
    g.drawFittedText("Each Sampler Rack instance is independent. Sample Map editing is locked until you select a specific sampler instance so edits never affect other samplers.",
                     inner.removeFromTop(44.0f).toNearestInt(),
                     juce::Justification::centred, 3);
}

void SampleMapComponent::InstanceLockOverlay::resized()
{
    const int cardW = juce::jmin(480, getWidth() - 40);
    const int cardH = 210;
    auto card = juce::Rectangle<int>((getWidth() - cardW) / 2, (getHeight() - cardH) / 2, cardW, cardH);
    auto inner = card.reduced(22, 18);
    inner.removeFromTop(80);

    auto pickerRow = inner.removeFromTop(30);
    editSlotBtn.setBounds(pickerRow.removeFromRight(155));
    pickerRow.removeFromRight(8);
    slotCombo.setBounds(pickerRow);

    inner.removeFromTop(14);
    auto btnRow = inner.removeFromTop(30);
    const int halfW = (btnRow.getWidth() - 10) / 2;
    newSlotBtn.setBounds(btnRow.removeFromLeft(halfW));
    btnRow.removeFromLeft(10);
    openRackBtn.setBounds(btnRow);
}

// ─────────────────────────────────────────────────────────
//  SampleMapComponent Implementation
// ─────────────────────────────────────────────────────────
SampleMapComponent::SampleMapComponent(AudioEngine& engine)
    : audioEngine(engine),
      instrumentView(engine),
      instanceLockOverlay(*this)
{
    setOpaque(true);
    setWantsKeyboardFocus(true);
    audioEngine.getKeyboardState().addListener(this);
    audioEngine.addListener(this);

    // ── Action Toolbar Buttons (Icon-Only with Tooltips) ─
    auto setupIconBtn = [](juce::TextButton& btn, const juce::String& tip) {
        btn.setComponentID("iconOnlyBtn");
        btn.setTooltip(tip);
    };

    setupIconBtn(addSampleButton, "Add Sample(s) to Map");
    addAndMakeVisible(addSampleButton);
    addSampleButton.addListener(this);

    setupIconBtn(lorisResynthButton, "Loris Resynth: Resynthesize a sample across notes using Additive Modeling");
    addAndMakeVisible(lorisResynthButton);
    lorisResynthButton.addListener(this);
    lorisResynthButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan.brighter(0.2f));

    setupIconBtn(deleteSelectedButton, "Delete Selected Zones (Delete/Backspace)");
    addAndMakeVisible(deleteSelectedButton);
    deleteSelectedButton.addListener(this);
    deleteSelectedButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::favoriteRed.brighter(0.2f));

    setupIconBtn(autoMapPitchButton, "Auto Map by Pitch");
    addAndMakeVisible(autoMapPitchButton);
    autoMapPitchButton.addListener(this);

    setupIconBtn(autoMapChromaticButton, "Auto Map Chromatically");
    addAndMakeVisible(autoMapChromaticButton);
    autoMapChromaticButton.addListener(this);

    setupIconBtn(autoMapVelButton, "Auto Map Velocity Layers");
    addAndMakeVisible(autoMapVelButton);
    autoMapVelButton.addListener(this);

    setupIconBtn(autoMapRRButton, "Auto Map Round Robin Groups");
    addAndMakeVisible(autoMapRRButton);
    autoMapRRButton.addListener(this);

    setupIconBtn(clearMapButton, "Clear All Zones");
    addAndMakeVisible(clearMapButton);
    clearMapButton.addListener(this);

    setupIconBtn(saveMapButton, "Save Sample Map (.owmap) or Export SFZ / SF2 / EXS24 / Ableton / MPC / Bitwig / DecentSampler");
    addAndMakeVisible(saveMapButton);
    saveMapButton.addListener(this);

    setupIconBtn(loadMapButton, "Load Sample Map (.owmap, .dspreset, .sfz, .sf2, .exs, .adv, .xpm, .multisample, .zip)");
    addAndMakeVisible(loadMapButton);
    loadMapButton.addListener(this);

    setupIconBtn(urlImportButton, "Download Instrument (SFZ / SF2 / EXS24 / DecentSampler / MPC / Ableton / Bitwig / ZIP) from URL or GitHub");
    addAndMakeVisible(urlImportButton);
    urlImportButton.addListener(this);

    setupIconBtn(exportZipButton, "Export Instrument Bundle (.zip, .dslibrary, .sf2, .multisample, .sfz, .exs, .adv, .xpm)");
    addAndMakeVisible(exportZipButton);
    exportZipButton.addListener(this);

    roundRobinButton.setComponentID("iconOnlyBtn");
    roundRobinButton.setClickingTogglesState(false);
    roundRobinButton.setButtonText(roundRobinMode == 0 ? "RR: Cycle" : (roundRobinMode == 1 ? "RR: Random" : "RR: OFF"));
    roundRobinButton.setTooltip("Round Robin Mode: " + roundRobinButton.getButtonText() + " (click to cycle)");
    roundRobinButton.onClick = [this] {
        roundRobinMode = (roundRobinMode + 1) % 3;
        rrCounters.fill(0);
        lastRandomRrGroup.fill(0);
        roundRobinButton.setButtonText(roundRobinMode == 0 ? "RR: Cycle" : (roundRobinMode == 1 ? "RR: Random" : "RR: OFF"));
        roundRobinButton.setTooltip("Round Robin Mode: " + roundRobinButton.getButtonText() + " (click to cycle)");
        if (onStateChanged) onStateChanged();
    };
    addAndMakeVisible(roundRobinButton);

    pitchTrackButton.setComponentID("iconOnlyBtn");
    pitchTrackButton.setClickingTogglesState(true);
    pitchTrackingSetting = audioEngine.isPitchTrackingEnabled();
    pitchTrackButton.setToggleState(pitchTrackingSetting, juce::dontSendNotification);
    pitchTrackButton.setButtonText(pitchTrackingSetting ? "Pitch Track: ON" : "Pitch Track: OFF");
    pitchTrackButton.setTooltip(pitchTrackButton.getButtonText());
    pitchTrackButton.onClick = [this] {
        bool enabled = pitchTrackButton.getToggleState();
        pitchTrackingSetting = enabled;
        if (activeRackSlotIndex < 0)
            audioEngine.setPitchTrackingEnabled(enabled);
        pitchTrackButton.setButtonText(enabled ? "Pitch Track: ON" : "Pitch Track: OFF");
        pitchTrackButton.setTooltip(pitchTrackButton.getButtonText());
        if (onStateChanged) onStateChanged();
    };
    addAndMakeVisible(pitchTrackButton);

    oneShotButton.setComponentID("iconOnlyBtn");
    oneShotButton.setClickingTogglesState(true);
    oneShotSetting = audioEngine.isOneShotEnabled();
    oneShotButton.setToggleState(oneShotSetting, juce::dontSendNotification);
    oneShotButton.setButtonText(oneShotSetting ? "One Shot: ON" : "One Shot: OFF");
    oneShotButton.setTooltip(oneShotButton.getButtonText());
    oneShotButton.onClick = [this] {
        bool enabled = oneShotButton.getToggleState();
        oneShotSetting = enabled;
        if (activeRackSlotIndex < 0)
            audioEngine.setOneShotEnabled(enabled);
        oneShotButton.setButtonText(enabled ? "One Shot: ON" : "One Shot: OFF");
        oneShotButton.setTooltip(oneShotButton.getButtonText());
        if (onStateChanged) onStateChanged();
    };
    addAndMakeVisible(oneShotButton);

    loopButton.setComponentID("iconOnlyBtn");
    loopButton.setClickingTogglesState(true);
    loopingSetting = audioEngine.isLooping();
    loopButton.setToggleState(loopingSetting, juce::dontSendNotification);
    loopButton.setButtonText(loopingSetting ? "Loop: ON" : "Loop: OFF");
    loopButton.setTooltip(loopButton.getButtonText());
    loopButton.onClick = [this] {
        bool enabled = loopButton.getToggleState();
        loopingSetting = enabled;
        if (activeRackSlotIndex < 0)
            audioEngine.setLooping(enabled);
        loopButton.setButtonText(enabled ? "Loop: ON" : "Loop: OFF");
        loopButton.setTooltip(loopButton.getButtonText());
        if (onStateChanged) onStateChanged();
    };
    addAndMakeVisible(loopButton);

    randomLoopButton.setComponentID("iconOnlyBtn");
    randomLoopButton.setClickingTogglesState(true);
    randomLoopSetting = audioEngine.isRandomLoopPositionEnabled();
    randomLoopButton.setToggleState(randomLoopSetting, juce::dontSendNotification);
    randomLoopButton.setButtonText(randomLoopSetting ? "Rand Loop: ON" : "Rand Loop: OFF");
    randomLoopButton.setTooltip("Randomize Loop Region Position Every Pass (Keeps Loop Length & Crossfades)");
    randomLoopButton.onClick = [this] {
        bool enabled = randomLoopButton.getToggleState();
        randomLoopSetting = enabled;
        if (activeRackSlotIndex < 0)
            audioEngine.setRandomLoopPositionEnabled(enabled);
        randomLoopButton.setButtonText(enabled ? "Rand Loop: ON" : "Rand Loop: OFF");
        if (enabled)
        {
            if (oneShotSetting)
            {
                oneShotSetting = false;
                oneShotButton.setToggleState(false, juce::dontSendNotification);
                oneShotButton.setButtonText("One Shot: OFF");
                if (activeRackSlotIndex < 0)
                    audioEngine.setOneShotEnabled(false);
            }
            if (!loopingSetting)
            {
                loopingSetting = true;
                loopButton.setToggleState(true, juce::dontSendNotification);
                loopButton.setButtonText("Loop: ON");
                if (activeRackSlotIndex < 0)
                    audioEngine.setLooping(true);
            }
        }
        if (onStateChanged) onStateChanged();
    };
    addAndMakeVisible(randomLoopButton);

    openFxRackButton.setComponentID("iconOnlyBtn");
    openFxRackButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.25f));
    openFxRackButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    openFxRackButton.setTooltip("Open Performance FX Rack for Sample Mapped Items");
    openFxRackButton.onClick = [this] {
        if (onOpenFxRackRequested)
            onOpenFxRackRequested();
    };
    addAndMakeVisible(openFxRackButton);

    instrumentModeButton.setComponentID("iconOnlyBtn");
    instrumentModeButton.setClickingTogglesState(true);
    instrumentModeButton.setColour(juce::TextButton::buttonOnColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.32f));
    instrumentModeButton.setColour(juce::TextButton::textColourOnId, OpenWavLookAndFeel::accentCyan);
    instrumentModeButton.setTooltip("Switch between Zone Map and Custom Instrument Panel");
    instrumentModeButton.onClick = [this] {
        instrumentModeActive = instrumentModeButton.getToggleState();
        instrumentView.setVisible(instrumentModeActive);
        resized();
        repaint();
    };
    addAndMakeVisible(instrumentModeButton);

    autoSampleButton.setComponentID("iconOnlyBtn");
    autoSampleButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.22f));
    autoSampleButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    autoSampleButton.setTooltip("Auto-Sample a VST3 / AU Instrument into the Sampler (Standalone)");
    autoSampleButton.onClick = [this] {
        if (editingLockedNoInstance)
            return;

        juce::Component::SafePointer<SampleMapComponent> safeThis(this);
        const juce::String targetSlotId = activeRackSlotId;
        const int targetSlotIndex = activeRackSlotIndex;
        const int preservedMidiCh = midiChannelSetting;
        const int preservedOutputBus = instrumentOutputBus;
        const bool preservedTriggerOnNoteOff = triggerOnNoteOffSetting;
        const bool preservedUseLoopPoints = useLoopPointsSetting;
        const juce::String targetLabel = (targetSlotIndex >= 0)
            ? ("Sampler #" + juce::String(targetSlotIndex + 1)
               + (activeRackSlotName.isNotEmpty() ? (": " + activeRackSlotName) : ""))
            : juce::String();

        AutoSamplerDialog::showAsync(this,
            [safeThis, targetSlotId, preservedMidiCh, preservedOutputBus, preservedTriggerOnNoteOff, preservedUseLoopPoints](const SampleMapState& capturedState) {
                if (safeThis == nullptr)
                    return;

                SampleMapState scopedState = capturedState;
                scopedState.midiChannel = juce::jlimit(0, 16, preservedMidiCh);
                scopedState.outputBus = juce::jlimit(0, AudioEngine::MaxOutputBuses - 1, preservedOutputBus);
                scopedState.triggerOnNoteOff = preservedTriggerOnNoteOff;
                scopedState.useLoopPoints = preservedUseLoopPoints;
                for (auto& z : scopedState.zones)
                    z.outputBus = scopedState.outputBus;

                if (targetSlotId.isNotEmpty() && safeThis->onAutoSampleCompletedForSlot)
                {
                    safeThis->onAutoSampleCompletedForSlot(targetSlotId, scopedState);
                }
                else
                {
                    safeThis->setState(scopedState);
                    if (safeThis->onStateChanged)
                        safeThis->onStateChanged();
                }
            },
            targetLabel);
    };
    if (juce::JUCEApplicationBase::isStandaloneApp())
        addAndMakeVisible(autoSampleButton);
    else
        addChildComponent(autoSampleButton);

    aiKitButton.setComponentID("iconOnlyBtn");
    aiKitButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.25f));
    aiKitButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    aiKitButton.setTooltip("AI Kit & Preset Builder: generate a Sample Map + FX Rack from a text prompt");
    aiKitButton.onClick = [this] {
        if (onOpenAiKitBuilderRequested)
            onOpenAiKitBuilderRequested();
    };
    addAndMakeVisible(aiKitButton);

    OpenWavLookAndFeel::groupButtons({ &samplesMenuBtn, &autoMapMenuBtn, &fileMenuBtn, &playbackMenuBtn, &toolsMenuBtn });
    OpenWavLookAndFeel::groupButtons({ &velCurveButton, &midiChannelButton });
    OpenWavLookAndFeel::groupButtons({ &inspectorTabZonesBtn, &inspectorTabVelBtn });
    OpenWavLookAndFeel::groupButtons({ &velLinBtn, &velSoftBtn, &velHardBtn, &velSCurveBtn, &velFixedBtn });

    auto setupDropdownBtn = [this](juce::TextButton& btn, const juce::String& tip, std::function<void()> onOpen) {
        btn.setComponentID("textOnlyMenuBtn");
        btn.setTooltip(tip);
        btn.onClick = std::move(onOpen);
        addAndMakeVisible(btn);
    };
    setupDropdownBtn(samplesMenuBtn, "Samples: Add, Loris Resynth, Delete Selected", [this] { showSamplesMenu(); });
    setupDropdownBtn(autoMapMenuBtn, "Auto Map: Pitch, Chromatic, Velocity Layers, Round Robin", [this] { showAutoMapMenu(); });
    setupDropdownBtn(fileMenuBtn, "File: Load, Load URL, Save Map, Export ZIP, Clear Map", [this] { showFileMenu(); });
    setupDropdownBtn(playbackMenuBtn, "Playback: Round Robin, Pitch Track, One Shot, Loop, Random Loop", [this] { showPlaybackMenu(); });
    setupDropdownBtn(toolsMenuBtn, "Tools: FX Rack, Instrument View, Auto Sample, AI Kit", [this] { showToolsMenu(); });

    // Keep the 21 legacy icon buttons hidden as backing controls for the menus
    for (auto* b : { &addSampleButton, &lorisResynthButton, &deleteSelectedButton,
                     &autoMapPitchButton, &autoMapChromaticButton, &autoMapVelButton, &autoMapRRButton,
                     &clearMapButton, &saveMapButton, &loadMapButton, &urlImportButton, &exportZipButton,
                     &roundRobinButton, &pitchTrackButton, &oneShotButton, &loopButton, &randomLoopButton,
                     &openFxRackButton, &instrumentModeButton, &autoSampleButton, &aiKitButton })
    {
        b->setVisible(false);
    }

    instrumentView.onStateChanged = [this] {
        if (onStateChanged) onStateChanged();
    };
    instrumentView.onOpenFxRackRequested = [this] {
        if (onOpenFxRackRequested) onOpenFxRackRequested();
    };
    instrumentView.onBundledPresetSelected = [this](int presetIdx, const juce::File& presetFile) {
        switchBundledPreset(presetIdx, presetFile);
    };
    instrumentView.onSamplerParamMacroChanged = [this](const juce::String& paramId, float normVal) {
        if (paramId == "attackMs")
        {
            globalAttackMs = 1.0f + normVal * 1999.0f;
            for (auto& z : zones) z.attackMs = globalAttackMs;
        }
        else if (paramId == "decayMs")
        {
            globalDecayMs = 1.0f + normVal * 1999.0f;
            for (auto& z : zones) z.decayMs = globalDecayMs;
        }
        else if (paramId == "sustain")
        {
            globalSustainLevel = normVal;
            for (auto& z : zones) z.sustainLevel = globalSustainLevel;
        }
        else if (paramId == "releaseMs")
        {
            globalReleaseMs = 5.0f + normVal * 4995.0f;
            for (auto& z : zones) z.releaseMs = globalReleaseMs;
        }
        else if (paramId == "samplerReverb")
        {
            audioEngine.setSamplerReverbAmount(normVal);
        }
        else if (paramId == "velSensitivity")
        {
            globalVelocitySensitivity = juce::jlimit(0.0f, 1.0f, normVal);
            updateVelocityCurveUI();
        }
        else if (paramId == "globalTuning")
        {
            const float cents = (normVal * 24.0f - 12.0f) * 100.0f;
            for (auto& z : zones) z.fineTuneCents = cents;
            if (selectedZoneIndex >= 0 && selectedZoneIndex < static_cast<int>(zones.size()))
                tuneSlider.setValue(cents, juce::dontSendNotification);
        }
        if (!isApplyingState && onStateChanged) onStateChanged();
    };
    addChildComponent(instrumentView);

    midiChannelButton.setComponentID("iconOnlyBtn");
    midiChannelButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.25f));
    midiChannelButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    midiChannelButton.setTooltip("Select incoming MIDI Channel for the Sample Mapper (Default: Omni)");
    updateMidiChannelButtonText();
    midiChannelButton.onClick = [this] {
        juce::PopupMenu m;
        m.addItem(100, "Omni (All Channels)", true, midiChannelSetting == 0);
        m.addSeparator();
        for (int ch = 1; ch <= 16; ++ch)
        {
            juce::String label = "Channel " + juce::String(ch);
            if (ch == 2)
                label += " (Default)";
            else if (ch == 1)
                label += " (Master Sample)";
            m.addItem(ch, label, true, midiChannelSetting == ch);
        }
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&midiChannelButton),
            [this](int result) {
                if (result == 100)
                {
                    midiChannelSetting = 0; // Omni
                    updateMidiChannelButtonText();
                    if (onStateChanged) onStateChanged();
                }
                else if (result >= 1 && result <= 16)
                {
                    midiChannelSetting = result;
                    updateMidiChannelButtonText();
                    if (onStateChanged) onStateChanged();
                }
            });
    };
    addAndMakeVisible(midiChannelButton);

    // ── Inspector Labels & Sliders ─────────────────────
    inspectorTitle.setFont(juce::Font(juce::FontOptions(14.0f).withStyle("Bold")));
    inspectorTitle.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    addAndMakeVisible(inspectorTitle);

    sampleNameValue.setFont(juce::Font(juce::FontOptions(12.0f).withStyle("Bold")));
    sampleNameValue.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
    addAndMakeVisible(sampleNameValue);

    auto setupSlider = [this](juce::Slider& s, juce::Label& lbl, const juce::String& text, double minV, double maxV, double stepV, double defV) {
        lbl.setFont(juce::Font(juce::FontOptions(11.0f)));
        lbl.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
        addAndMakeVisible(lbl);

        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 45, 18);
        s.setRange(minV, maxV, stepV);
        s.setValue(defV, juce::dontSendNotification);
        s.addListener(this);
        addAndMakeVisible(s);
    };

    setupSlider(rootNoteSlider, rootNoteTitle, "Root Note:", 0.0, 127.0, 1.0, 60.0);
    setupSlider(keyLowSlider, keyLowTitle, "Key Low:", 0.0, 127.0, 1.0, 36.0);
    setupSlider(keyHighSlider, keyHighTitle, "Key High:", 0.0, 127.0, 1.0, 84.0);
    setupSlider(velLowSlider, velLowTitle, "Vel Low:", 0.0, 127.0, 1.0, 0.0);
    setupSlider(velHighSlider, velHighTitle, "Vel High:", 0.0, 127.0, 1.0, 127.0);
    setupSlider(rrSlider, rrTitle, "Round Robin:", 1.0, 32.0, 1.0, 1.0);
    setupSlider(tuneSlider, tuneTitle, "Fine Tune:", -100.0, 100.0, 1.0, 0.0);
    setupSlider(gainSlider, gainTitle, "Gain (dB):", -24.0, 12.0, 0.5, 0.0);

    triggerModeTitle.setFont(juce::Font(juce::FontOptions(11.0f)));
    triggerModeTitle.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addChildComponent(triggerModeTitle);

    triggerModeBox.addItem("Note-On", 1);
    triggerModeBox.addItem("Note-Off (Release)", 2);
    triggerModeBox.setSelectedId(1, juce::dontSendNotification);
    triggerModeBox.onChange = [this] {
        if (selectedZoneIndex >= 0 && selectedZoneIndex < static_cast<int>(zones.size()))
        {
            const bool isRel = (triggerModeBox.getSelectedId() == 2);
            for (int idx : selectedZoneIndices)
            {
                if (idx >= 0 && idx < static_cast<int>(zones.size()))
                    zones[static_cast<size_t>(idx)].isReleaseTrigger = isRel;
            }
            rebuildZoneFilterOptions();
            if (onStateChanged) onStateChanged();
            repaint();
        }
    };
    addChildComponent(triggerModeBox);

    outputBusButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.18f));
    outputBusButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    updateOutputBusButtonText();
    outputBusButton.onClick = [this] {
        juce::PopupMenu m;
        m.addSectionHeader("Instrument Output Track (Whole Instrument)");
        for (int b = 0; b < AudioEngine::MaxOutputBuses; ++b)
            m.addItem(b + 1, AudioEngine::getDefaultOutputBusName(b), true, instrumentOutputBus == b);

        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&outputBusButton),
            [this](int res) {
                if (res >= 1 && res <= AudioEngine::MaxOutputBuses)
                {
                    instrumentOutputBus = res - 1;
                    for (auto& z : zones)
                        z.outputBus = instrumentOutputBus;
                    updateOutputBusButtonText();
                    if (onStateChanged)
                        onStateChanged();
                    repaint();
                }
            });
    };
    addAndMakeVisible(outputBusButton);

    zoneFilterBox.setTooltip("Filter visible zones in the Sample Map grid (All, Note-On, Release, or Round Robin group)");
    zoneFilterBox.onChange = [this] {
        // Deselect any zones hidden by the new filter
        std::set<int> remaining;
        for (int idx : selectedZoneIndices)
        {
            if (idx >= 0 && idx < static_cast<int>(zones.size()) && isZoneVisibleInGrid(zones[static_cast<size_t>(idx)]))
                remaining.insert(idx);
        }
        selectedZoneIndices = std::move(remaining);
        selectedZoneIndex = selectedZoneIndices.empty() ? -1 : *selectedZoneIndices.begin();
        for (size_t i = 0; i < zones.size(); ++i)
            zones[i].isSelected = (selectedZoneIndices.count(static_cast<int>(i)) > 0);
        resized();
        repaint();
    };
    addAndMakeVisible(zoneFilterBox);
    rebuildZoneFilterOptions();

    instrumentPresetButton.setComponentID("iconOnlyBtn");
    instrumentPresetButton.setTooltip("Quick Instrument Presets (Piano, Drum Kit, Synth Lead, Lush Pad)");
    instrumentPresetButton.onClick = [this] { showInstrumentPresetMenu(); };
    addAndMakeVisible(instrumentPresetButton);

    foldToRackButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.20f));
    foldToRackButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    foldToRackButton.setTooltip("Fold this Sample Map into the Multi-SampleMap Sampler Rack (with per-slot MIDI Channel & DAW Multi-Out)");
    foldToRackButton.onClick = [this] {
        if (onFoldToRackRequested)
            onFoldToRackRequested();
    };
    addAndMakeVisible(foldToRackButton);

    noteOffTriggerButton.setClickingTogglesState(true);
    noteOffTriggerButton.setToggleState(false, juce::dontSendNotification);
    noteOffTriggerButton.setColour(juce::TextButton::buttonOnColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.75f));
    noteOffTriggerButton.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
    noteOffTriggerButton.setTooltip("Trigger on Note-Off Only: when enabled, this sampler plays only when keys are released (default: OFF)");
    noteOffTriggerButton.onClick = [this] {
        triggerOnNoteOffSetting = noteOffTriggerButton.getToggleState();
        if (onStateChanged) onStateChanged();
    };
    addAndMakeVisible(noteOffTriggerButton);

    inspectorDeleteButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::favoriteRed.darker(0.3f));
    inspectorDeleteButton.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
    inspectorDeleteButton.onClick = [this] {
        deleteSelectedZones();
    };
    addChildComponent(inspectorDeleteButton);

    // ── Velocity Curve Button & Studio Controls ──────────────
    velCurveButton.setComponentID("iconOnlyBtn");
    velCurveButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.20f));
    velCurveButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    velCurveButton.setTooltip("Toggle Visual Velocity Curve & Sensitivity Editor");
    updateVelocityCurveButtonText();
    velCurveButton.onClick = [this] {
        if (inspectorActiveTab == 1)
            inspectorActiveTab = 0;
        else
            inspectorActiveTab = 1;
        inspectorTabZonesBtn.setToggleState(inspectorActiveTab == 0, juce::dontSendNotification);
        inspectorTabVelBtn.setToggleState(inspectorActiveTab == 1, juce::dontSendNotification);
        resized();
        repaint();
    };
    addAndMakeVisible(velCurveButton);

    // Inspector Tab Switchers
    inspectorTabZonesBtn.setRadioGroupId(9901);
    inspectorTabZonesBtn.setClickingTogglesState(true);
    inspectorTabZonesBtn.setToggleState(true, juce::dontSendNotification);
    inspectorTabZonesBtn.onClick = [this] {
        inspectorActiveTab = 0;
        inspectorTabZonesBtn.setToggleState(true, juce::dontSendNotification);
        inspectorTabVelBtn.setToggleState(false, juce::dontSendNotification);
        resized();
        repaint();
    };
    addAndMakeVisible(inspectorTabZonesBtn);

    inspectorTabVelBtn.setRadioGroupId(9901);
    inspectorTabVelBtn.setClickingTogglesState(true);
    inspectorTabVelBtn.onClick = [this] {
        inspectorActiveTab = 1;
        inspectorTabZonesBtn.setToggleState(false, juce::dontSendNotification);
        inspectorTabVelBtn.setToggleState(true, juce::dontSendNotification);
        resized();
        repaint();
    };
    addAndMakeVisible(inspectorTabVelBtn);

    // Visual Velocity Curve View
    addAndMakeVisible(velocityCurveView);
    velocityCurveView.onCurveChanged = [this](float newSens, float newCurve, int newMode) {
        if (velocityScopeIsZone && selectedZoneIndex >= 0 && selectedZoneIndex < (int)zones.size())
        {
            zones[selectedZoneIndex].velocitySensitivity = newSens;
        }
        else
        {
            globalVelocitySensitivity = newSens;
            globalVelocityCurve = newCurve;
            globalVelocityCurveMode = newMode;
        }
        velSensitivitySlider.setValue(newSens * 100.0, juce::dontSendNotification);
        velCurveSlider.setValue(newCurve * 100.0, juce::dontSendNotification);
        updateVelocityCurveButtonText();
        if (onStateChanged) onStateChanged();
    };

    velocityCurveView.onVelocityHit = [this](int inV, int outV, float dbGain) {
        velReadoutLabel.setText("In: " + juce::String(inV) + "  ->  Out: " + juce::String(outV) +
                                " (" + (dbGain >= 0.0f ? "+" : "") + juce::String(dbGain, 1) + " dB)",
                                juce::dontSendNotification);
    };

    // Preset Buttons
    auto setupPresetBtn = [this](juce::TextButton& btn, int mode, const juce::String& tooltip) {
        btn.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::bgDark);
        btn.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::textPrimary);
        btn.setTooltip(tooltip);
        btn.onClick = [this, mode] { applyVelocityPreset(mode); };
        addAndMakeVisible(btn);
    };
    setupPresetBtn(velLinBtn, 0, "Linear 1:1 dynamic response");
    setupPresetBtn(velSoftBtn, 1, "Soft / Exponential curve (requires harder strike for loud volume)");
    setupPresetBtn(velHardBtn, 2, "Hard / Logarithmic curve (reaches loud volume easily)");
    setupPresetBtn(velSCurveBtn, 3, "S-Curve dynamic transfer response");
    setupPresetBtn(velFixedBtn, 4, "Fixed volume (0 velocity sensitivity / constant output)");

    // Sliders
    velSensitivityLabel.setFont(juce::Font(juce::FontOptions(10.5f)));
    velSensitivityLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(velSensitivityLabel);

    velSensitivitySlider.setSliderStyle(juce::Slider::LinearHorizontal);
    velSensitivitySlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 42, 18);
    velSensitivitySlider.setTextValueSuffix("%");
    velSensitivitySlider.setRange(0.0, 100.0, 1.0);
    velSensitivitySlider.setValue(100.0, juce::dontSendNotification);
    velSensitivitySlider.addListener(this);
    addAndMakeVisible(velSensitivitySlider);

    velCurveLabel.setFont(juce::Font(juce::FontOptions(10.5f)));
    velCurveLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(velCurveLabel);

    velCurveSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    velCurveSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 42, 18);
    velCurveSlider.setTextValueSuffix("%");
    velCurveSlider.setRange(-100.0, 100.0, 1.0);
    velCurveSlider.setValue(0.0, juce::dontSendNotification);
    velCurveSlider.addListener(this);
    addAndMakeVisible(velCurveSlider);

    velFloorLabel.setFont(juce::Font(juce::FontOptions(10.5f)));
    velFloorLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(velFloorLabel);

    velFloorSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    velFloorSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 42, 18);
    velFloorSlider.setRange(0.0, 127.0, 1.0);
    velFloorSlider.setValue(0.0, juce::dontSendNotification);
    velFloorSlider.addListener(this);
    addAndMakeVisible(velFloorSlider);

    velScopeButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::bgDark);
    velScopeButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    velScopeButton.setTooltip("Toggle whether velocity sensitivity applies globally or to selected zone");
    velScopeButton.onClick = [this] {
        velocityScopeIsZone = !velocityScopeIsZone;
        velScopeButton.setButtonText(velocityScopeIsZone ? "Scope: Zone" : "Scope: Global");
        updateVelocityCurveUI();
    };
    addAndMakeVisible(velScopeButton);

    velReadoutLabel.setFont(juce::Font(juce::FontOptions(10.0f)));
    velReadoutLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    velReadoutLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(velReadoutLabel);

    velTestAuditionBtn.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.25f));
    velTestAuditionBtn.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    velTestAuditionBtn.setTooltip("Play a test note at velocity 100 to audition the curve response");
    velTestAuditionBtn.onClick = [this] {
        int noteToPlay = (selectedZoneIndex >= 0 && selectedZoneIndex < (int)zones.size()) ? zones[selectedZoneIndex].rootNote : 60;
        triggerKeybedNote(noteToPlay, 100.0f / 127.0f, 100);
    };
    addAndMakeVisible(velTestAuditionBtn);

    instanceSwitcherBox.setTooltip("Switch which independent Sampler Rack instance is open in Sample Map View");
    instanceSwitcherBox.onChange = [this] {
        if (isUpdatingInstanceSelector)
            return;
        const int idx = instanceSwitcherBox.getSelectedId() - 1;
        if (idx >= 0 && idx != activeRackSlotIndex && onSwitchRackSlotRequested)
            onSwitchRackSlotRequested(idx);
    };
    addChildComponent(instanceSwitcherBox);

    addChildComponent(instanceLockOverlay);

    activeNoteVelocities.fill(-1);

    lookAndFeelChanged();
}

void SampleMapComponent::updateVelocityCurveButtonText()
{
    int sensPercent = juce::roundToInt(globalVelocitySensitivity * 100.0f);
    juce::String modeName;
    switch (globalVelocityCurveMode)
    {
        case 0: modeName = (std::abs(globalVelocityCurve) < 0.02f) ? "Lin" : (globalVelocityCurve > 0 ? "Exp" : "Log"); break;
        case 1: modeName = "Soft"; break;
        case 2: modeName = "Hard"; break;
        case 3: modeName = "S-Curv"; break;
        case 4: modeName = "Fixed"; break;
        default: modeName = "Custom"; break;
    }

    velCurveButton.setButtonText("Vel: " + juce::String(sensPercent) + "% (" + modeName + ")");
}

void SampleMapComponent::applyVelocityPreset(int mode)
{
    globalVelocityCurveMode = mode;
    velocityCurveView.setCurveMode(mode);

    if (mode == 0) // Linear
    {
        globalVelocityCurve = 0.0f;
        globalVelocitySensitivity = 1.0f;
        globalVelocityMinFloor = 0;
    }
    else if (mode == 1) // Soft (Exp)
    {
        globalVelocityCurve = 0.5f;
        globalVelocitySensitivity = 1.0f;
    }
    else if (mode == 2) // Hard (Log)
    {
        globalVelocityCurve = -0.5f;
        globalVelocitySensitivity = 1.0f;
    }
    else if (mode == 3) // S-Curve
    {
        globalVelocityCurve = 0.0f;
        globalVelocitySensitivity = 1.0f;
    }
    else if (mode == 4) // Fixed (Flat)
    {
        globalVelocityCurve = 0.0f;
        globalVelocitySensitivity = 0.0f;
    }

    velSensitivitySlider.setValue(globalVelocitySensitivity * 100.0, juce::dontSendNotification);
    velCurveSlider.setValue(globalVelocityCurve * 100.0, juce::dontSendNotification);
    velFloorSlider.setValue(globalVelocityMinFloor, juce::dontSendNotification);

    velocityCurveView.setSensitivity(globalVelocitySensitivity);
    velocityCurveView.setCurve(globalVelocityCurve);
    velocityCurveView.setMinFloor(globalVelocityMinFloor);

    updateVelocityCurveButtonText();
    if (onStateChanged) onStateChanged();
    repaint();
}

void SampleMapComponent::updateVelocityCurveUI()
{
    float currentSens = globalVelocitySensitivity;
    if (velocityScopeIsZone && selectedZoneIndex >= 0 && selectedZoneIndex < static_cast<int>(zones.size()))
    {
        float zSens = zones[selectedZoneIndex].velocitySensitivity;
        currentSens = (zSens >= 0.0f) ? zSens : globalVelocitySensitivity;
        velScopeButton.setButtonText("Scope: Zone " + juce::String(selectedZoneIndex + 1));
    }
    else if (velocityScopeIsZone)
    {
        velScopeButton.setButtonText("Scope: Zone");
    }
    else
    {
        velScopeButton.setButtonText("Scope: Global");
    }

    velSensitivitySlider.setValue(currentSens * 100.0, juce::dontSendNotification);
    velCurveSlider.setValue(globalVelocityCurve * 100.0, juce::dontSendNotification);
    velFloorSlider.setValue(globalVelocityMinFloor, juce::dontSendNotification);

    velocityCurveView.setSensitivity(currentSens);
    velocityCurveView.setCurve(globalVelocityCurve);
    velocityCurveView.setCurveMode(globalVelocityCurveMode);
    velocityCurveView.setMinFloor(globalVelocityMinFloor);

    updateVelocityCurveButtonText();
}

float SampleMapComponent::computeEffectiveVelocity(float inVelocity, const SampleMapZone* zone) const
{
    float zoneSens = -1.0f;
    if (zone != nullptr)
        zoneSens = zone->velocitySensitivity;

    SampleMapState s;
    s.velocitySensitivity = globalVelocitySensitivity;
    s.velocityCurve = globalVelocityCurve;
    s.velocityCurveMode = globalVelocityCurveMode;
    s.velocityMinFloor = globalVelocityMinFloor;
    return s.computeVelocityResponse(inVelocity, zoneSens);
}

void SampleMapComponent::lookAndFeelChanged()
{
    // Sliders & buttons inherit LookAndFeel automatically
}

SampleMapComponent::~SampleMapComponent()
{
    AutoSamplerDialog::closeActiveWindow();
    stopTimer();
    audioEngine.getKeyboardState().removeListener(this);
    audioEngine.removeListener(this);

    velSensitivitySlider.removeListener(this);
    velCurveSlider.removeListener(this);
    velFloorSlider.removeListener(this);
    rootNoteSlider.removeListener(this);
    keyLowSlider.removeListener(this);
    keyHighSlider.removeListener(this);
    velLowSlider.removeListener(this);
    velHighSlider.removeListener(this);
    rrSlider.removeListener(this);
    tuneSlider.removeListener(this);
    gainSlider.removeListener(this);

    addSampleButton.removeListener(this);
    lorisResynthButton.removeListener(this);
    deleteSelectedButton.removeListener(this);
    autoMapPitchButton.removeListener(this);
    autoMapChromaticButton.removeListener(this);
    autoMapVelButton.removeListener(this);
    autoMapRRButton.removeListener(this);
    clearMapButton.removeListener(this);
    saveMapButton.removeListener(this);
    loadMapButton.removeListener(this);
    urlImportButton.removeListener(this);
    exportZipButton.removeListener(this);
    roundRobinButton.removeListener(this);
    pitchTrackButton.removeListener(this);
    oneShotButton.removeListener(this);
    loopButton.removeListener(this);
    randomLoopButton.removeListener(this);
    openFxRackButton.removeListener(this);
    velCurveButton.removeListener(this);
    midiChannelButton.removeListener(this);
    outputBusButton.removeListener(this);
    velScopeButton.removeListener(this);
    velTestAuditionBtn.removeListener(this);
    inspectorDeleteButton.removeListener(this);
    inspectorTabZonesBtn.removeListener(this);
    inspectorTabVelBtn.removeListener(this);
}

void SampleMapComponent::sampleLoaded(const juce::String& /*filePath*/)
{
    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis] {
        if (safeThis == nullptr) return;
        safeThis->resized();
        safeThis->repaint();
    });
}

void SampleMapComponent::pitchTrackingStateChanged(bool enabled)
{
    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis, enabled] {
        if (safeThis == nullptr || safeThis->activeRackSlotIndex >= 0) return;
        safeThis->pitchTrackingSetting = enabled;
        safeThis->pitchTrackButton.setToggleState(enabled, juce::dontSendNotification);
        safeThis->pitchTrackButton.setButtonText(enabled ? "Pitch Track: ON" : "Pitch Track: OFF");
    });
}

void SampleMapComponent::oneShotStateChanged(bool enabled)
{
    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis, enabled] {
        if (safeThis == nullptr || safeThis->activeRackSlotIndex >= 0) return;
        safeThis->oneShotSetting = enabled;
        safeThis->oneShotButton.setToggleState(enabled, juce::dontSendNotification);
        safeThis->oneShotButton.setButtonText(enabled ? "One Shot: ON" : "One Shot: OFF");
    });
}

void SampleMapComponent::loopingStateChanged(bool enabled)
{
    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis, enabled] {
        if (safeThis == nullptr || safeThis->activeRackSlotIndex >= 0) return;
        safeThis->loopingSetting = enabled;
        safeThis->loopButton.setToggleState(enabled, juce::dontSendNotification);
        safeThis->loopButton.setButtonText(enabled ? "Loop: ON" : "Loop: OFF");
    });
}

void SampleMapComponent::randomLoopStateChanged(bool enabled)
{
    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis, enabled] {
        if (safeThis == nullptr || safeThis->activeRackSlotIndex >= 0) return;
        safeThis->randomLoopSetting = enabled;
        safeThis->randomLoopButton.setToggleState(enabled, juce::dontSendNotification);
        safeThis->randomLoopButton.setButtonText(enabled ? "Rand Loop: ON" : "Rand Loop: OFF");
    });
}

void SampleMapComponent::updateMidiChannelButtonText()
{
    if (midiChannelSetting == 0)
        midiChannelButton.setButtonText("MIDI: Omni");
    else
        midiChannelButton.setButtonText("MIDI Ch: " + juce::String(midiChannelSetting));
}

void SampleMapComponent::updateOutputBusButtonText()
{
    const int ch1 = instrumentOutputBus * 2 + 1;
    const int ch2 = ch1 + 1;
    outputBusButton.setButtonText("Out: " + juce::String(ch1) + "-" + juce::String(ch2));
    outputBusButton.setTooltip("Instrument Output Track: " + AudioEngine::getDefaultOutputBusName(instrumentOutputBus)
                               + " (routes this entire Sample Map instrument to the selected stereo output)");
}

int SampleMapComponent::getTopToolbarOffset() const
{
    const int contentW = getLocalBounds().reduced(20, 16).getWidth();
    const int bannerH = rackSlotsSummary.empty() ? 0 : 34;
    return bannerH + ((contentW < 1260) ? 78 : 44);
}

void SampleMapComponent::handleNoteOn(juce::MidiKeyboardState*, int midiChannel, int midiNoteNumber, float velocity)
{
    if (suppressNextKeyboardStateUi)
        return;

    int targetCh = midiChannelSetting;
    if (targetCh > 0 && midiChannel > 0 && midiChannel != targetCh)
        return;

    if (midiNoteNumber < 0 || midiNoteNumber >= 128)
        return;

    int velInt = juce::jlimit(0, 127, static_cast<int>(std::round(velocity * 127.0f)));
    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis, midiNoteNumber, velInt] {
        if (safeThis == nullptr)
            return;

        std::vector<int> matchingIndices;
        for (size_t i = 0; i < safeThis->zones.size(); ++i)
        {
            const auto& z = safeThis->zones[i];
            if (midiNoteNumber >= z.keyLow && midiNoteNumber <= z.keyHigh
                && velInt >= z.velLow && velInt <= z.velHigh && z.filePath.isNotEmpty())
            {
                matchingIndices.push_back(static_cast<int>(i));
            }
        }

        // Update keybed highlight even when no zone is mapped at this note/velocity
        safeThis->activeMidiNotes[static_cast<size_t>(midiNoteNumber)] = true;
        safeThis->activeNoteVelocities[static_cast<size_t>(midiNoteNumber)] = velInt;

        if (!safeThis->zones.empty() && matchingIndices.empty())
        {
            if (safeThis->isShowing())
            {
                if (!safeThis->isTimerRunning())
                    safeThis->startTimerHz(30);
                safeThis->repaint(safeThis->getGridBounds().toNearestInt().expanded(2));
                safeThis->repaint(safeThis->getKeybedBounds().toNearestInt());
            }
            return;
        }

        int chosenZoneIdx = -1;
        juce::File fileToLoad;
        if (!matchingIndices.empty())
        {
            std::vector<int> distinctRrGroups;
            for (int idx : matchingIndices)
            {
                int rr = safeThis->zones[static_cast<size_t>(idx)].roundRobinIndex;
                if (std::find(distinctRrGroups.begin(), distinctRrGroups.end(), rr) == distinctRrGroups.end())
                    distinctRrGroups.push_back(rr);
            }
            std::sort(distinctRrGroups.begin(), distinctRrGroups.end());

            int chosenRr = distinctRrGroups[0];
            if (distinctRrGroups.size() > 1 && safeThis->roundRobinMode != 2)
            {
                if (safeThis->roundRobinMode == 1)
                {
                    int lastGroup = safeThis->lastRandomRrGroup[static_cast<size_t>(midiNoteNumber)];
                    int pick = juce::Random::getSystemRandom().nextInt(static_cast<int>(distinctRrGroups.size()));
                    if (distinctRrGroups[static_cast<size_t>(pick)] == lastGroup)
                        pick = (pick + 1) % static_cast<int>(distinctRrGroups.size());
                    chosenRr = distinctRrGroups[static_cast<size_t>(pick)];
                    safeThis->lastRandomRrGroup[static_cast<size_t>(midiNoteNumber)] = chosenRr;
                }
                else
                {
                    int count = safeThis->rrCounters[static_cast<size_t>(midiNoteNumber)]++;
                    chosenRr = distinctRrGroups[static_cast<size_t>(count) % distinctRrGroups.size()];
                }
            }

            safeThis->selectedZoneIndices.clear();
            for (int idx : matchingIndices)
            {
                if (safeThis->zones[static_cast<size_t>(idx)].roundRobinIndex == chosenRr)
                {
                    if (chosenZoneIdx < 0)
                        chosenZoneIdx = idx;
                    safeThis->selectedZoneIndices.insert(idx);
                }
            }
            if (chosenZoneIdx >= 0)
            {
                safeThis->selectedZoneIndex = chosenZoneIdx;
                fileToLoad = juce::File(safeThis->zones[static_cast<size_t>(chosenZoneIdx)].filePath);
            }
        }

        safeThis->activeMidiNotes[static_cast<size_t>(midiNoteNumber)] = true;
        safeThis->activeNoteVelocities[static_cast<size_t>(midiNoteNumber)] = velInt;

        uint32_t now = juce::Time::getMillisecondCounter();
        safeThis->recentHitDots.erase(
            std::remove_if(safeThis->recentHitDots.begin(), safeThis->recentHitDots.end(), [midiNoteNumber](const HitDot& d) {
                return d.note == midiNoteNumber;
            }),
            safeThis->recentHitDots.end()
        );
        safeThis->recentHitDots.push_back({ midiNoteNumber, velInt, now });
        safeThis->velocityCurveView.triggerHit(velInt);

        if (safeThis->isShowing())
        {
            if (!safeThis->isTimerRunning())
                safeThis->startTimerHz(30);
            safeThis->repaint(safeThis->getGridBounds().toNearestInt().expanded(2));
            safeThis->repaint(safeThis->getKeybedBounds().toNearestInt());
        }
    });
}

void SampleMapComponent::handleNoteOff(juce::MidiKeyboardState*, int midiChannel, int midiNoteNumber, float /*velocity*/)
{
    int targetCh = midiChannelSetting;
    if (targetCh > 0 && midiChannel > 0 && midiChannel != targetCh)
        return;

    if (midiNoteNumber >= 0 && midiNoteNumber < 128)
    {
        juce::Component::SafePointer<SampleMapComponent> safeThis(this);
        juce::MessageManager::callAsync([safeThis, midiNoteNumber] {
            if (safeThis == nullptr) return;
            safeThis->activeMidiNotes[static_cast<size_t>(midiNoteNumber)] = false;
            safeThis->activeNoteVelocities[static_cast<size_t>(midiNoteNumber)] = -1;
            if (safeThis->isShowing())
            {
                if (!safeThis->isTimerRunning())
                    safeThis->startTimerHz(30);
                safeThis->repaint(safeThis->getGridBounds().toNearestInt().expanded(2));
                safeThis->repaint(safeThis->getKeybedBounds().toNearestInt());
            }
        });
    }
}

void SampleMapComponent::timerCallback()
{
    uint32_t now = juce::Time::getMillisecondCounter();
    bool hasHeld = false;
    for (int note = 0; note < 128; ++note)
    {
        if (activeNoteVelocities[static_cast<size_t>(note)] >= 0)
        {
            hasHeld = true;
            break;
        }
    }

    recentHitDots.erase(
        std::remove_if(recentHitDots.begin(), recentHitDots.end(), [now, this](const HitDot& dot) {
            bool isHeld = (dot.note >= 0 && dot.note < 128 && activeNoteVelocities[static_cast<size_t>(dot.note)] >= 0);
            return !isHeld && (now - dot.timestampMs > 1200);
        }),
        recentHitDots.end()
    );

    velocityCurveView.updateHitFade();

    if ((recentHitDots.empty() && !hasHeld) || !isShowing())
    {
        stopTimer();
    }
    if (isShowing())
    {
        repaint(getGridBounds().toNearestInt().expanded(2));
        repaint(getKeybedBounds().toNearestInt());
    }
}

bool SampleMapComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    if (editingLockedNoInstance)
        return false;
    for (const auto& f : files)
    {
        juce::File file(f);
        if (file.hasFileExtension("wav") || file.hasFileExtension("mp3") ||
            file.hasFileExtension("flac") || file.hasFileExtension("aiff") ||
            file.hasFileExtension("aif") || file.hasFileExtension("aifc") ||
            file.hasFileExtension("ogg") || file.hasFileExtension("m4a") ||
            file.hasFileExtension("caf") || file.hasFileExtension("aac") ||
            file.hasFileExtension("xml") ||
            file.hasFileExtension("samplemap") || file.hasFileExtension("owmap") ||
            file.hasFileExtension("dspreset") || file.hasFileExtension("dslibrary") ||
            file.hasFileExtension("sfz") || file.hasFileExtension("sf2") ||
            file.hasFileExtension("sbpack") || file.hasFileExtension("sbp") || file.hasFileExtension("sbset") ||
            file.hasFileExtension("exs") || file.hasFileExtension("adv") ||
            file.hasFileExtension("adg") || file.hasFileExtension("xpm") ||
            file.hasFileExtension("multisample") || file.hasFileExtension("zip"))
            return true;
    }
    return false;
}

void SampleMapComponent::fileDragEnter(const juce::StringArray&, int, int)
{
    isDragOver = true;
    repaint();
}

void SampleMapComponent::fileDragExit(const juce::StringArray&)
{
    isDragOver = false;
    repaint();
}

void SampleMapComponent::filesDropped(const juce::StringArray& files, int /*x*/, int /*y*/)
{
    isDragOver = false;
    if (editingLockedNoInstance)
        return;
    for (const auto& f : files)
    {
        juce::File file(f);
        if (file.existsAsFile())
        {
            if (file.hasFileExtension("xml") || file.hasFileExtension("samplemap") || file.hasFileExtension("owmap")
                || file.hasFileExtension("dspreset") || file.hasFileExtension("dslibrary")
                || file.hasFileExtension("sfz") || file.hasFileExtension("sf2")
                || file.hasFileExtension("exs") || file.hasFileExtension("adv")
                || file.hasFileExtension("adg") || file.hasFileExtension("xpm")
                || file.hasFileExtension("multisample") || file.hasFileExtension("zip"))
            {
                if (loadSampleMapFile(file))
                {
                    repaint();
                    return;
                }
            }
            addSampleFile(file);
        }
    }
    repaint();
}

bool SampleMapComponent::isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& /*dragSourceDetails*/)
{
    return !editingLockedNoInstance;
}

void SampleMapComponent::itemDragEnter(const juce::DragAndDropTarget::SourceDetails&)
{
    if (editingLockedNoInstance) return;
    isDragOver = true;
    repaint();
}

void SampleMapComponent::itemDragExit(const juce::DragAndDropTarget::SourceDetails&)
{
    isDragOver = false;
    repaint();
}

void SampleMapComponent::itemDropped(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails)
{
    isDragOver = false;
    if (editingLockedNoInstance)
        return;
    juce::String description = dragSourceDetails.description.toString();
    if (description.isNotEmpty())
    {
        juce::File file(description);
        if (file.existsAsFile())
        {
            if (file.hasFileExtension("xml") || file.hasFileExtension("samplemap") || file.hasFileExtension("owmap")
                || file.hasFileExtension("dspreset") || file.hasFileExtension("dslibrary")
                || file.hasFileExtension("sfz") || file.hasFileExtension("sf2")
                || file.hasFileExtension("exs") || file.hasFileExtension("adv")
                || file.hasFileExtension("adg") || file.hasFileExtension("xpm")
                || file.hasFileExtension("multisample") || file.hasFileExtension("zip"))
            {
                if (loadSampleMapFile(file))
                {
                    repaint();
                    return;
                }
            }
            addSampleFile(file);
        }
    }
    repaint();
}

juce::Rectangle<float> SampleMapComponent::getGridBounds() const
{
    auto area = getLocalBounds().reduced(20, 16);
    area.removeFromTop(getTopToolbarOffset()); // Top toolbar gap (1 or 2 rows)
    area.removeFromBottom(50);                 // Keybed height
    int inspectorW = 240;
    area.removeFromRight(inspectorW + 16);     // Inspector sidebar
    return area.toFloat();
}

juce::Rectangle<float> SampleMapComponent::getKeybedBounds() const
{
    auto grid = getGridBounds();
    return juce::Rectangle<float>(grid.getX(), grid.getBottom() + 4.0f, grid.getWidth(), 44.0f);
}

juce::Rectangle<float> SampleMapComponent::getInspectorBounds() const
{
    auto area = getLocalBounds().reduced(20, 16);
    area.removeFromTop(getTopToolbarOffset());
    int inspectorW = 240;
    return area.removeFromRight(inspectorW).toFloat();
}

int SampleMapComponent::noteNumberAtX(float x, juce::Rectangle<float> gridArea) const
{
    float relX = (x - gridArea.getX()) / gridArea.getWidth();
    int note = juce::jlimit(0, 127, static_cast<int>(relX * 128.0f));
    return note;
}

float SampleMapComponent::xForNoteNumber(int noteNum, juce::Rectangle<float> gridArea) const
{
    float norm = static_cast<float>(juce::jlimit(0, 127, noteNum)) / 128.0f;
    return gridArea.getX() + norm * gridArea.getWidth();
}

int SampleMapComponent::velocityAtY(float y, juce::Rectangle<float> gridArea) const
{
    float relY = 1.0f - (y - gridArea.getY()) / gridArea.getHeight();
    return juce::jlimit(0, 127, static_cast<int>(relY * 128.0f));
}

float SampleMapComponent::yForVelocity(int vel, juce::Rectangle<float> gridArea) const
{
    float norm = 1.0f - static_cast<float>(juce::jlimit(0, 127, vel)) / 128.0f;
    return gridArea.getY() + norm * gridArea.getHeight();
}

juce::String SampleMapComponent::midiNoteToName(int noteNum) const
{
    static const char* noteNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    int octave = (noteNum / 12) - 1;
    int nameIdx = noteNum % 12;
    return juce::String(noteNames[nameIdx]) + juce::String(octave);
}

int SampleMapComponent::parseRootNoteFromFilename(const juce::String& filename) const
{
    try
    {
        // Search for note patterns e.g. C3, F#2, Db4, A-1
        std::string name = filename.toStdString();
        std::regex noteRegex("([A-Ga-g])(#|b|s)?(-?[0-9]+)");
        std::smatch match;

        if (std::regex_search(name, match, noteRegex))
        {
            std::string noteStr = match[1].str();
            std::string accStr = match[2].str();
            std::string octStr = match[3].str();

            char noteChar = static_cast<char>(std::toupper(static_cast<unsigned char>(noteStr[0])));
            int baseNote = 0;
            switch (noteChar)
            {
                case 'C': baseNote = 0; break;
                case 'D': baseNote = 2; break;
                case 'E': baseNote = 4; break;
                case 'F': baseNote = 5; break;
                case 'G': baseNote = 7; break;
                case 'A': baseNote = 9; break;
                case 'B': baseNote = 11; break;
            }

            if (accStr == "#" || accStr == "s") baseNote += 1;
            else if (accStr == "b") baseNote -= 1;

            int octave = std::stoi(octStr);
            int midiNote = (octave + 1) * 12 + baseNote;
            return juce::jlimit(0, 127, midiNote);
        }
    }
    catch (...)
    {
    }

    return 60; // Default C4
}

static int parseRoundRobinFromFilename(const juce::String& filename)
{
    try
    {
        std::string name = filename.toStdString();
        std::regex rrRegex("(?:_|-|\\s)(?:rr|take|r)([1-9][0-9]?)", std::regex_constants::icase);
        std::smatch match;
        if (std::regex_search(name, match, rrRegex))
        {
            return std::stoi(match[1].str());
        }
    }
    catch (...)
    {
    }
    return 1;
}

// ─────────────────────────────────────────────────────────
//  Zone Actions & Operations
// ─────────────────────────────────────────────────────────
void SampleMapComponent::addSampleWithMapping(const MediaItem& item,
                                              int rootNote,
                                              int keyLow,
                                              int keyHigh,
                                              int velLow,
                                              int velHigh,
                                              int roundRobinIndex)
{
    SampleMapZone z;
    z.filePath = item.filePath;
    z.sampleName = item.fileName;
    z.rootNote = juce::jlimit(0, 127, rootNote);
    z.keyLow = juce::jlimit(0, 127, keyLow);
    z.keyHigh = juce::jlimit(z.keyLow, 127, keyHigh);
    z.velLow = juce::jlimit(0, 127, velLow);
    z.velHigh = juce::jlimit(z.velLow, 127, velHigh);
    z.roundRobinIndex = juce::jmax(1, roundRobinIndex);
    z.outputBus = instrumentOutputBus;
    z.attackMs = globalAttackMs;
    z.decayMs = globalDecayMs;
    z.sustainLevel = globalSustainLevel;
    z.releaseMs = globalReleaseMs;

    juce::File itemFile(item.filePath);
    if (itemFile.existsAsFile())
        audioEngine.loadFile(itemFile, false, true);

    zones.push_back(std::move(z));
    selectedZoneIndex = static_cast<int>(zones.size()) - 1;
    selectedZoneIndices.clear();
    selectedZoneIndices.insert(selectedZoneIndex);
    resized();
    repaint();
    if (onStateChanged) onStateChanged();
}

void SampleMapComponent::addSample(const MediaItem& item)
{
    SampleMapZone z;
    z.filePath = item.filePath;
    z.sampleName = item.fileName;
    z.rootNote = parseRootNoteFromFilename(item.fileName);
    z.velLow = 0;
    z.velHigh = 127;
    z.roundRobinIndex = parseRoundRobinFromFilename(item.fileName);

    juce::File itemFile(item.filePath);
    if (itemFile.existsAsFile())
    {
        SampleEditSettings saved;
        if (audioEngine.getSampleEditSettings(item.filePath, saved) && (saved.loopMarkersSet || saved.isLooping))
        {
            z.loopInRatio = saved.loopInRatio;
            z.loopOutRatio = saved.loopOutRatio;
            z.loopCrossfadeMs = saved.loopCrossfadeMs;
            z.loopMarkersSet = saved.loopMarkersSet;
            z.isLooping = saved.isLooping;
        }
        else
        {
            double loopIn = 0.0, loopOut = 1.0, loopXfadeMs = 0.0;
            bool hasLoopPts = false;
            int metaRoot = -1;
            if (audioEngine.extractMetadataLoopAndRoot(itemFile, nullptr, loopIn, loopOut, loopXfadeMs, hasLoopPts, metaRoot))
            {
                if (z.rootNote == 60 && metaRoot >= 0 && metaRoot <= 127)
                    z.rootNote = metaRoot;
                if (hasLoopPts)
                {
                    z.loopInRatio = loopIn;
                    z.loopOutRatio = loopOut;
                    z.loopCrossfadeMs = loopXfadeMs;
                    z.loopMarkersSet = true;
                    z.isLooping = true;

                    SampleEditSettings seeded;
                    seeded.loopInRatio = loopIn;
                    seeded.loopOutRatio = loopOut;
                    seeded.loopCrossfadeMs = loopXfadeMs;
                    seeded.loopMarkersSet = true;
                    seeded.isLooping = true;
                    audioEngine.setSampleEditSettings(item.filePath, seeded);
                }
            }
        }
    }

    z.keyLow = z.rootNote;
    z.keyHigh = z.rootNote;

    zones.push_back(z);
    selectedZoneIndex = static_cast<int>(zones.size()) - 1;
    selectedZoneIndices.clear();
    selectedZoneIndices.insert(selectedZoneIndex);

    if (itemFile.existsAsFile())
    {
        audioEngine.loadFile(itemFile, false, true);
    }
    resized();
    repaint();
    if (onStateChanged) onStateChanged();
}

void SampleMapComponent::addSampleFile(const juce::File& file)
{
    if (!file.existsAsFile()) return;

    const juce::String fullPath = file.getFullPathName();
    SampleMapZone z;
    z.filePath = fullPath;
    z.sampleName = file.getFileName();
    z.rootNote = parseRootNoteFromFilename(file.getFileName());
    z.velLow = 0;
    z.velHigh = 127;
    z.roundRobinIndex = parseRoundRobinFromFilename(file.getFileName());

    SampleEditSettings saved;
    if (audioEngine.getSampleEditSettings(fullPath, saved) && (saved.loopMarkersSet || saved.isLooping))
    {
        z.loopInRatio = saved.loopInRatio;
        z.loopOutRatio = saved.loopOutRatio;
        z.loopCrossfadeMs = saved.loopCrossfadeMs;
        z.loopMarkersSet = saved.loopMarkersSet;
        z.isLooping = saved.isLooping;
    }
    else
    {
        double loopIn = 0.0, loopOut = 1.0, loopXfadeMs = 0.0;
        bool hasLoopPts = false;
        int metaRoot = -1;
        if (audioEngine.extractMetadataLoopAndRoot(file, nullptr, loopIn, loopOut, loopXfadeMs, hasLoopPts, metaRoot))
        {
            if (z.rootNote == 60 && metaRoot >= 0 && metaRoot <= 127)
                z.rootNote = metaRoot;
            if (hasLoopPts)
            {
                z.loopInRatio = loopIn;
                z.loopOutRatio = loopOut;
                z.loopCrossfadeMs = loopXfadeMs;
                z.loopMarkersSet = true;
                z.isLooping = true;

                SampleEditSettings seeded;
                seeded.loopInRatio = loopIn;
                seeded.loopOutRatio = loopOut;
                seeded.loopCrossfadeMs = loopXfadeMs;
                seeded.loopMarkersSet = true;
                seeded.isLooping = true;
                audioEngine.setSampleEditSettings(fullPath, seeded);
            }
        }
    }

    z.keyLow = z.rootNote;
    z.keyHigh = z.rootNote;

    zones.push_back(z);
    selectedZoneIndex = static_cast<int>(zones.size()) - 1;
    selectedZoneIndices.clear();
    selectedZoneIndices.insert(selectedZoneIndex);

    audioEngine.loadFile(file, false, true);
    resized();
    repaint();
    if (onStateChanged) onStateChanged();
}

void SampleMapComponent::sliceFileToZones(const juce::File& audioFile, const juce::AudioBuffer<float>& buffer, double sampleRate, const std::vector<double>& sliceRatios)
{
    clearAllZones();

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || numChannels <= 0 || sampleRate <= 0.0) return;

    int numSlices = static_cast<int>(sliceRatios.size());

    juce::File tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("OWMB_Temp");
    tempDir.createDirectory();

    static int sliceCounter = 0;
    auto timestamp = juce::Time::currentTimeMillis();
    juce::String baseName = audioFile.getFileNameWithoutExtension();

    for (int i = 0; i < numSlices; ++i)
    {
        double startR = sliceRatios[i];
        double endR = (i + 1 < numSlices) ? sliceRatios[i + 1] : 1.0;

        int startSample = static_cast<int>(startR * numSamples);
        int endSample = static_cast<int>(endR * numSamples);
        int sliceLen = endSample - startSample;
        if (sliceLen <= 0) continue;

        juce::File sliceFile = tempDir.getChildFile(baseName + "_Slice_" + juce::String(i + 1) + "_" + juce::String(timestamp) + "_" + juce::String(++sliceCounter) + ".wav");
        sliceFile.deleteFile();

        auto* rawStream = sliceFile.createOutputStream().release();
        if (rawStream != nullptr)
        {
            juce::WavAudioFormat wavFormat;
            std::unique_ptr<juce::AudioFormatWriter> writer(wavFormat.createWriterFor(rawStream, sampleRate, numChannels, 16, {}, 0));
            if (writer != nullptr)
            {
                writer->writeFromAudioSampleBuffer(buffer, startSample, sliceLen);
                writer.reset(); // Flush and close file handle immediately
            }
            else
            {
                delete rawStream;
            }
        }

        if (sliceFile.existsAsFile() && sliceFile.getSize() > 44)
        {
            juce::AudioBuffer<float> sliceBuf(numChannels, sliceLen);
            for (int ch = 0; ch < numChannels; ++ch)
                sliceBuf.copyFrom(ch, 0, buffer, ch, startSample, sliceLen);

            audioEngine.putSampleInCache(sliceFile.getFullPathName(), sampleRate, sliceBuf);

            SampleMapZone z;
            z.filePath = sliceFile.getFullPathName();
            z.sampleName = sliceFile.getFileName();

            int mappedKey = juce::jmin(127, 36 + i);
            z.rootNote = mappedKey;
            z.keyLow = mappedKey;
            z.keyHigh = mappedKey;
            z.velLow = 0;
            z.velHigh = 127;
            z.fineTuneCents = 0.0f;
            z.gainDb = 0.0f;

            zones.push_back(z);
        }
    }

    if (!zones.empty())
    {
        selectedZoneIndex = 0;
        selectedZoneIndices.insert(0);
        juce::File firstSlice(zones[0].filePath);
        if (firstSlice.existsAsFile())
        {
            audioEngine.loadFile(firstSlice, false, true);
        }
    }

    resized();
    repaint();
    if (onStateChanged)
        onStateChanged();
}

void SampleMapComponent::sliceLoadedSample(const std::vector<double>& sliceRatios)
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
    if (!audioEngine.getAudioBufferCopy(buffer, sampleRate))
        return;

    juce::File currentFile = audioEngine.getCurrentFile();
    if (!currentFile.existsAsFile())
    {
        juce::File tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("OWMB_Temp");
        tempDir.createDirectory();
        currentFile = tempDir.getChildFile("LoadedSample.wav");
    }

    sliceFileToZones(currentFile, buffer, sampleRate, sliceRatios);
}

void SampleMapComponent::autoSliceToSampler(const MediaItem& item, const std::vector<double>& customSliceRatios)
{
    try
    {
        if (onSliceToSamplerStarted)
            onSliceToSamplerStarted();

        juce::File audioFile(item.filePath);
        if (!audioFile.existsAsFile()) return;

        std::unique_ptr<juce::AudioFormatReader> reader(audioEngine.getFormatManager().createReaderFor(audioFile));
        if (reader == nullptr) return;

        int numChannels = static_cast<int>(reader->numChannels);
        int numSamples = static_cast<int>(reader->lengthInSamples);
        double sampleRate = reader->sampleRate;

        if (numSamples <= 0 || numChannels <= 0 || sampleRate <= 0.0) return;
        if (numSamples > 192000 * 600) return;

        juce::AudioBuffer<float> buffer(numChannels, numSamples);
        reader->read(&buffer, 0, numSamples, 0, true, true);

        if (!customSliceRatios.empty())
        {
            sliceFileToZones(audioFile, buffer, sampleRate, customSliceRatios);
            return;
        }

        int blockSize = 256;
        int numBlocks = numSamples / blockSize;

        std::vector<double> sliceRatios;
        sliceRatios.push_back(0.0);

        if (numBlocks > 4)
        {
            std::vector<float> energy(numBlocks, 0.0f);
            for (int b = 0; b < numBlocks; ++b)
            {
                float sum = 0.0f;
                for (int ch = 0; ch < numChannels; ++ch)
                {
                    for (int s = 0; s < blockSize; ++s)
                    {
                        int idx = b * blockSize + s;
                        if (idx < numSamples)
                        {
                            float val = buffer.getSample(ch, idx);
                            sum += val * val;
                        }
                    }
                }
                energy[b] = std::sqrt(sum / static_cast<float>(blockSize * numChannels));
            }

            std::vector<float> onset(numBlocks, 0.0f);
            float sumOnset = 0.0f;
            for (int b = 1; b < numBlocks; ++b)
            {
                float diff = energy[b] - energy[b - 1];
                if (diff > 0.0f)
                {
                    onset[b] = diff;
                    sumOnset += diff;
                }
            }

            float meanOnset = sumOnset / static_cast<float>(numBlocks);
            float sqDiffSum = 0.0f;
            for (int b = 1; b < numBlocks; ++b)
            {
                float diff = onset[b] - meanOnset;
                sqDiffSum += diff * diff;
            }
            float stdOnset = std::sqrt(sqDiffSum / static_cast<float>(numBlocks));

            float threshold = std::max(0.005f, meanOnset + 0.35f * stdOnset);
            int minDistanceBlocks = static_cast<int>(0.05 * sampleRate / static_cast<double>(blockSize));
            if (minDistanceBlocks < 1) minDistanceBlocks = 1;
            int lastOnsetBlock = -minDistanceBlocks;

            struct OnsetCandidate
            {
                int blockIdx { 0 };
                float strength { 0.0f };
            };
            std::vector<OnsetCandidate> candidates;

            for (int b = 1; b < numBlocks - 1; ++b)
            {
                if (onset[b] > threshold && onset[b] >= onset[b - 1] && onset[b] >= onset[b + 1])
                {
                    if (b - lastOnsetBlock >= minDistanceBlocks)
                    {
                        candidates.push_back({ b, onset[b] });
                        lastOnsetBlock = b;
                    }
                }
            }

            const size_t maxOnsets = 39; // 39 onsets + 0.0 start = max 40 slices
            if (candidates.size() > maxOnsets)
            {
                std::sort(candidates.begin(), candidates.end(), [](const OnsetCandidate& a, const OnsetCandidate& b) {
                    return a.strength > b.strength;
                });
                candidates.resize(maxOnsets);
                std::sort(candidates.begin(), candidates.end(), [](const OnsetCandidate& a, const OnsetCandidate& b) {
                    return a.blockIdx < b.blockIdx;
                });
            }

            for (const auto& c : candidates)
            {
                double ratio = static_cast<double>(c.blockIdx * blockSize) / static_cast<double>(numSamples);
                sliceRatios.push_back(ratio);
            }
        }

        if (sliceRatios.size() <= 1)
        {
            sliceRatios.clear();
            for (int i = 0; i < 8; ++i)
            {
                sliceRatios.push_back(static_cast<double>(i) / 8.0);
            }
        }

        std::sort(sliceRatios.begin(), sliceRatios.end());
        sliceRatios.erase(std::unique(sliceRatios.begin(), sliceRatios.end()), sliceRatios.end());

        sliceFileToZones(audioFile, buffer, sampleRate, sliceRatios);
    }
    catch (...)
    {
    }
}

void SampleMapComponent::selectZone(int index, bool addToSelection)
{
    if (!addToSelection)
    {
        selectedZoneIndices.clear();
    }
    if (index >= 0 && index < static_cast<int>(zones.size()))
    {
        selectedZoneIndices.insert(index);
        selectedZoneIndex = index;

        const auto& z = zones[index];
        juce::File f(z.filePath);
        if (f.existsAsFile())
        {
            audioEngine.loadFile(f, false, true);
        }
    }
    else
    {
        selectedZoneIndex = -1;
    }
    updateVelocityCurveUI();
    invalidateZoneGridCache();
    resized();
    repaint(getGridBounds().toNearestInt().expanded(2));
}

void SampleMapComponent::deselectAllZones()
{
    selectedZoneIndices.clear();
    selectedZoneIndex = -1;
    updateVelocityCurveUI();
    invalidateZoneGridCache();
    resized();
    repaint(getGridBounds().toNearestInt().expanded(2));
}

void SampleMapComponent::deleteSelectedZones()
{
    if (selectedZoneIndices.empty())
    {
        if (selectedZoneIndex >= 0 && selectedZoneIndex < static_cast<int>(zones.size()))
        {
            selectedZoneIndices.insert(selectedZoneIndex);
        }
        else
        {
            return;
        }
    }

    std::vector<SampleMapZone> remainingZones;
    for (int i = 0; i < static_cast<int>(zones.size()); ++i)
    {
        if (selectedZoneIndices.count(i) == 0)
        {
            remainingZones.push_back(zones[i]);
        }
    }

    zones = std::move(remainingZones);
    invalidateZoneGridCache();
    selectedZoneIndices.clear();

    if (zones.empty())
    {
        selectedZoneIndex = -1;
        audioEngine.clearMasterSample();
    }
    else
    {
        selectedZoneIndex = juce::jlimit(0, static_cast<int>(zones.size()) - 1, selectedZoneIndex);
        selectedZoneIndices.insert(selectedZoneIndex);
        juce::File f(zones[selectedZoneIndex].filePath);
        if (f.existsAsFile())
        {
            audioEngine.loadFile(f, false, true);
        }
    }

    rebuildZoneFilterOptions();
    resized();
    repaint();
    if (onStateChanged) onStateChanged();
}

void SampleMapComponent::clearSampleMapAndGui(bool notifyStateChanged)
{
    audioEngine.stopAllZoneVoices(true);

    const juce::File currentEngineFile = audioEngine.getCurrentFile();
    bool loadedFromThisMap = audioEngine.isCurrentSampleInSampler();
    if (!loadedFromThisMap && currentEngineFile != juce::File())
    {
        for (const auto& z : zones)
        {
            if (z.filePath.isNotEmpty() && juce::File(z.filePath) == currentEngineFile)
            {
                loadedFromThisMap = true;
                break;
            }
        }
    }
    if (loadedFromThisMap)
        audioEngine.clearMasterSample();

    zones.clear();
    invalidateZoneGridCache();
    selectedZoneIndex = -1;
    selectedZoneIndices.clear();
    activeMidiNotes.fill(false);
    activeNoteVelocities.fill(-1);
    recentHitDots.clear();
    rrCounters.fill(0);
    lastRandomRrGroup.fill(0);

    currentHasPresetRackEffects = false;
    currentPresetRackEffects.clear();

    globalAttackMs = 5.0f;
    globalDecayMs = 100.0f;
    globalSustainLevel = 1.0f;
    globalReleaseMs = 200.0f;
    audioEngine.setSamplerReverbAmount(0.0f);

    pitchTrackingSetting = true;
    oneShotSetting = false;
    loopingSetting = false;
    randomLoopSetting = false;
    triggerOnNoteOffSetting = false;
    useLoopPointsSetting = false;

    if (activeRackSlotIndex < 0)
    {
        audioEngine.setPitchTrackingEnabled(true);
        audioEngine.setOneShotEnabled(false);
        audioEngine.setLooping(false);
        audioEngine.setRandomLoopPositionEnabled(false);
    }

    pitchTrackButton.setToggleState(true, juce::dontSendNotification);
    pitchTrackButton.setButtonText("Pitch Track: ON");
    oneShotButton.setToggleState(false, juce::dontSendNotification);
    oneShotButton.setButtonText("One Shot: OFF");
    loopButton.setToggleState(false, juce::dontSendNotification);
    loopButton.setButtonText("Loop: OFF");
    randomLoopButton.setToggleState(false, juce::dontSendNotification);
    randomLoopButton.setButtonText("Rand Loop: OFF");
    noteOffTriggerButton.setToggleState(false, juce::dontSendNotification);

    roundRobinMode = 0;
    roundRobinButton.setButtonText("RR: Cycle");
    roundRobinButton.setTooltip("Round Robin Mode: RR: Cycle (click to cycle)");

    midiChannelSetting = 0;
    updateMidiChannelButtonText();
    instrumentOutputBus = 0;
    updateOutputBusButtonText();

    globalVelocitySensitivity = 1.0f;
    globalVelocityCurve = 0.0f;
    globalVelocityCurveMode = 0;
    globalVelocityMinFloor = 0;
    updateVelocityCurveUI();

    instrumentModeActive = false;
    instrumentModeButton.setToggleState(false, juce::dontSendNotification);
    instrumentView.setVisible(false);
    instrumentView.clearGui();

    rebuildZoneFilterOptions();
    resized();
    repaint();

    if (notifyStateChanged && onStateChanged)
        onStateChanged();
}

void SampleMapComponent::clearAllZones()
{
    clearSampleMapAndGui(true);
}

void SampleMapComponent::autoMapByPitch()
{
    if (zones.empty()) return;

    // Sort zones by root note
    std::sort(zones.begin(), zones.end(), [](const SampleMapZone& a, const SampleMapZone& b) {
        return a.rootNote < b.rootNote;
    });

    int numZones = static_cast<int>(zones.size());
    for (int i = 0; i < numZones; ++i)
    {
        int prevRoot = (i > 0) ? zones[i - 1].rootNote : 0;
        int nextRoot = (i + 1 < numZones) ? zones[i + 1].rootNote : 127;

        zones[i].keyLow = (i == 0) ? 0 : (zones[i].rootNote + prevRoot) / 2;
        zones[i].keyHigh = (i == numZones - 1) ? 127 : (zones[i].rootNote + nextRoot) / 2 - 1;
        zones[i].keyHigh = juce::jmax(zones[i].keyLow, zones[i].keyHigh);
    }

    if (selectedZoneIndex >= 0 && selectedZoneIndex < static_cast<int>(zones.size()))
    {
        audioEngine.getKeyboardState().noteOn(1, zones[selectedZoneIndex].rootNote, 0.8f);
    }
    else if (!zones.empty())
    {
        selectedZoneIndex = 0;
        selectedZoneIndices.clear();
        selectedZoneIndices.insert(0);
        audioEngine.getKeyboardState().noteOn(1, zones[0].rootNote, 0.8f);
    }

    resized();
    repaint();
    if (onStateChanged) onStateChanged();
}

void SampleMapComponent::autoMapChromatic()
{
    if (zones.empty()) return;

    int currentKey = 36; // C2
    for (auto& z : zones)
    {
        z.rootNote = currentKey;
        z.keyLow = currentKey;
        z.keyHigh = currentKey;
        z.velLow = 0;
        z.velHigh = 127;
        currentKey = juce::jmin(127, currentKey + 1);
    }

    if (selectedZoneIndex >= 0 && selectedZoneIndex < static_cast<int>(zones.size()))
    {
        audioEngine.getKeyboardState().noteOn(1, zones[selectedZoneIndex].rootNote, 0.8f);
    }
    else if (!zones.empty())
    {
        selectedZoneIndex = 0;
        selectedZoneIndices.clear();
        selectedZoneIndices.insert(0);
        audioEngine.getKeyboardState().noteOn(1, zones[0].rootNote, 0.8f);
    }

    resized();
    repaint();
    if (onStateChanged) onStateChanged();
}

void SampleMapComponent::autoMapVelocityLayers()
{
    if (zones.empty()) return;

    // Group zones that share the same key span or rootNote
    std::map<std::pair<int, int>, std::vector<int>> keyGroups;
    for (size_t i = 0; i < zones.size(); ++i)
    {
        keyGroups[{ zones[i].keyLow, zones[i].keyHigh }].push_back(static_cast<int>(i));
    }

    for (const auto& [keyRange, indices] : keyGroups)
    {
        if (indices.size() <= 1) continue;

        int numLayers = static_cast<int>(indices.size());
        int velStep = 128 / numLayers;
        for (int l = 0; l < numLayers; ++l)
        {
            int idx = indices[static_cast<size_t>(l)];
            zones[idx].velLow = l * velStep;
            zones[idx].velHigh = (l == numLayers - 1) ? 127 : ((l + 1) * velStep - 1);
        }
    }

    resized();
    repaint();
    if (onStateChanged) onStateChanged();
}

void SampleMapComponent::autoMapRoundRobin()
{
    if (zones.empty()) return;

    // Group zones that share the same key span (keyLow, keyHigh)
    std::map<std::pair<int, int>, std::vector<int>> keyGroups;
    for (size_t i = 0; i < zones.size(); ++i)
    {
        keyGroups[{ zones[i].keyLow, zones[i].keyHigh }].push_back(static_cast<int>(i));
    }

    for (const auto& [keyRange, indices] : keyGroups)
    {
        // Further sub-group by velocity tier
        std::map<std::pair<int, int>, std::vector<int>> velGroups;
        for (int idx : indices)
        {
            velGroups[{ zones[idx].velLow, zones[idx].velHigh }].push_back(idx);
        }

        for (auto& [velRange, rrIndices] : velGroups)
        {
            std::stable_sort(rrIndices.begin(), rrIndices.end(), [this](int a, int b) {
                int rrA = parseRoundRobinFromFilename(zones[static_cast<size_t>(a)].sampleName);
                int rrB = parseRoundRobinFromFilename(zones[static_cast<size_t>(b)].sampleName);
                if (rrA != rrB)
                    return rrA < rrB;
                return zones[static_cast<size_t>(a)].roundRobinIndex < zones[static_cast<size_t>(b)].roundRobinIndex;
            });

            for (size_t rr = 0; rr < rrIndices.size(); ++rr)
            {
                zones[rrIndices[rr]].roundRobinIndex = static_cast<int>(rr + 1);
            }
        }
    }

    rrCounters.fill(0);
    lastRandomRrGroup.fill(0);
    resized();
    repaint();
    if (onStateChanged) onStateChanged();
}

void SampleMapComponent::showSaveMapMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader("Save / Export Sample Map");
    m.addItem(1, "Save OWMB Sample Map (.owmap / .xml)...");
    m.addSeparator();
    m.addItem(2, "Export DecentSampler Preset (.dspreset + Samples/)...", !zones.empty());
    m.addItem(3, "Export DecentSampler Library Package (.dslibrary)...", !zones.empty());
    m.addSeparator();
    m.addItem(5, "Export SFZ Instrument (.sfz + Samples/)...", !zones.empty());
    m.addItem(6, "Export SoundFont 2 (.sf2)...", !zones.empty());
    m.addItem(4, "Export Logic EXS24 Instrument (.exs + Samples/)...", !zones.empty());
    m.addItem(7, "Export Ableton Sampler Preset (.adv + Samples/)...", !zones.empty());
    m.addItem(8, "Export Akai MPC Keygroup (.xpm + WAVs)...", !zones.empty());
    m.addItem(9, "Export Bitwig / Studio One Multisample (.multisample)...", !zones.empty());
    m.addItem(10, "Export Soundbox Pack (.sbpack, unencrypted)...", !zones.empty());
    m.addItem(11, "Export HISE SampleMap (.xml + Samples/)...", !zones.empty());
    m.addSeparator();
    juce::PopupMenu wtSub;
    wtSub.addItem(20, "Combined Morphing Wavetable (.wav, By Pitch)...", !zones.empty());
    wtSub.addItem(21, "Combined Morphing Wavetable (.wav, By Velocity)...", !zones.empty());
    wtSub.addItem(22, "Per-Sample Wavetables (Folder of .wav)...", !zones.empty());
    m.addSubMenu("Convert Map to Wavetable (2048 smp/frame)", wtSub, !zones.empty());

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&saveMapButton),
        [this](int res) {
            if (res == 1) saveSampleMapToFile();
            else if (res == 2) exportDecentSamplerPreset();
            else if (res == 3) exportDecentSamplerLibrary();
            else if (res == 4) exportExs24Preset();
            else if (res == 5) exportSfzPreset();
            else if (res == 6) exportSoundFont2Preset();
            else if (res == 7) exportAbletonAdvPreset();
            else if (res == 8) exportMpcXpmPreset();
            else if (res == 9) exportBitwigMultisamplePreset();
            else if (res == 10) exportSoundboxPack();
            else if (res == 11) exportHiseSampleMap();
            else if (res == 20) convertMapToWavetable(0);
            else if (res == 21) convertMapToWavetable(1);
            else if (res == 22) convertMapToWavetable(2);
        });
}

void SampleMapComponent::showExportBundleMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader("Export Self-Contained Instrument Bundle");
    m.addItem(1, "Export Universal .zip Bundle (OWMB + DecentSampler .dspreset + Samples/)...", !zones.empty());
    m.addItem(2, "Export DecentSampler Library Package (.dslibrary)...", !zones.empty());
    m.addItem(3, "Export DecentSampler Folder Preset (.dspreset + Samples/)...", !zones.empty());
    m.addSeparator();
    m.addItem(5, "Export SFZ Instrument (.sfz + Samples/)...", !zones.empty());
    m.addItem(6, "Export SoundFont 2 (.sf2)...", !zones.empty());
    m.addItem(4, "Export Logic EXS24 Instrument (.exs + Samples/)...", !zones.empty());
    m.addItem(7, "Export Ableton Sampler Preset (.adv + Samples/)...", !zones.empty());
    m.addItem(8, "Export Akai MPC Keygroup (.xpm + WAVs)...", !zones.empty());
    m.addItem(9, "Export Bitwig / Studio One Multisample (.multisample)...", !zones.empty());
    m.addItem(10, "Export Soundbox Pack (.sbpack, unencrypted)...", !zones.empty());
    m.addItem(11, "Export HISE SampleMap (.xml + Samples/)...", !zones.empty());
    m.addSeparator();
    juce::PopupMenu wtSub;
    wtSub.addItem(20, "Combined Morphing Wavetable (.wav, By Pitch)...", !zones.empty());
    wtSub.addItem(21, "Combined Morphing Wavetable (.wav, By Velocity)...", !zones.empty());
    wtSub.addItem(22, "Per-Sample Wavetables (Folder of .wav)...", !zones.empty());
    m.addSubMenu("Convert Map to Wavetable (2048 smp/frame)", wtSub, !zones.empty());

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&exportZipButton),
        [this](int res) {
            if (res == 1) exportSampleMapToZip();
            else if (res == 2) exportDecentSamplerLibrary();
            else if (res == 3) exportDecentSamplerPreset();
            else if (res == 4) exportExs24Preset();
            else if (res == 5) exportSfzPreset();
            else if (res == 6) exportSoundFont2Preset();
            else if (res == 7) exportAbletonAdvPreset();
            else if (res == 8) exportMpcXpmPreset();
            else if (res == 9) exportBitwigMultisamplePreset();
            else if (res == 10) exportSoundboxPack();
            else if (res == 11) exportHiseSampleMap();
            else if (res == 20) convertMapToWavetable(0);
            else if (res == 21) convertMapToWavetable(1);
            else if (res == 22) convertMapToWavetable(2);
        });
}

void SampleMapComponent::convertMapToWavetable(int mode)
{
    if (zones.empty())
    {
        ToastOverlay::show("Add samples to the map before converting to wavetable", true);
        return;
    }

    std::vector<WavetableZoneInput> inputs;
    inputs.reserve(zones.size());
    for (const auto& z : zones)
    {
        if (z.filePath.isEmpty())
            continue;
        const juce::File f(z.filePath);
        if (!f.existsAsFile())
            continue;
        WavetableZoneInput in;
        in.audioFile = f;
        in.name = z.sampleName.isNotEmpty() ? z.sampleName : f.getFileNameWithoutExtension();
        in.rootNote = z.rootNote;
        in.keyLow = z.keyLow;
        in.keyHigh = z.keyHigh;
        in.velLow = z.velLow;
        in.velHigh = z.velHigh;
        inputs.push_back(std::move(in));
    }

    if (inputs.empty())
    {
        ToastOverlay::show("No readable audio files in this sample map", true);
        return;
    }

    if (mode == 2) // Per-sample folder export
    {
        auto chooser = std::make_shared<juce::FileChooser>(
            "Select Folder for Per-Sample Wavetables",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory));

        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [chooser, inputs = std::move(inputs)](const juce::FileChooser& fc) mutable {
                const juce::File outDir = fc.getResult();
                if (outDir == juce::File())
                    return;
                ToastOverlay::show("Converting " + juce::String(inputs.size()) + " sample(s) to wavetables...");
                std::thread([inputs = std::move(inputs), outDir]() mutable {
                    int exportedCount = 0;
                    juce::String err;
                    const bool ok = WavetableConverter::exportPerSampleWavetables(inputs, outDir, 16, exportedCount, err);
                    juce::MessageManager::callAsync([ok, exportedCount, err, outDir]() {
                        if (ok)
                            ToastOverlay::show("Exported " + juce::String(exportedCount) + " wavetable(s) to " + outDir.getFileName());
                        else
                            ToastOverlay::show("Wavetable export failed: " + err, true);
                    });
                }).detach();
            });
    }
    else // Combined morphing wavetable (0 = by pitch, 1 = by velocity)
    {
        const bool sortByVel = (mode == 1);
        const juce::String defName = sortByVel ? "OWMB_Map_Velocity_WT.wav" : "OWMB_Map_Pitch_WT.wav";
        auto chooser = std::make_shared<juce::FileChooser>(
            "Save Combined Morphing Wavetable (.wav)",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(defName),
            "*.wav");

        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [chooser, inputs = std::move(inputs), sortByVel](const juce::FileChooser& fc) mutable {
                juce::File target = fc.getResult();
                if (target == juce::File())
                    return;
                if (!target.hasFileExtension(".wav"))
                    target = target.withFileExtension(".wav");

                ToastOverlay::show("Building morphing wavetable from " + juce::String(inputs.size()) + " sample(s)...");
                std::thread([inputs = std::move(inputs), target, sortByVel]() mutable {
                    int totalFrames = 0;
                    juce::String err;
                    const bool ok = WavetableConverter::exportCombinedWavetable(inputs, target, 8, sortByVel, 4, totalFrames, err);
                    juce::MessageManager::callAsync([ok, totalFrames, err, target]() {
                        if (ok)
                            ToastOverlay::show("Exported wavetable: " + target.getFileName() + " (" + juce::String(totalFrames) + " frames x 2048)");
                        else
                            ToastOverlay::show("Wavetable export failed: " + err, true);
                    });
                }).detach();
            });
    }
}

void SampleMapComponent::exportHiseSampleMap()
{
    if (zones.empty())
    {
        ToastOverlay::show("Add samples to the map before exporting", true);
        return;
    }

    auto chooser = std::make_shared<juce::FileChooser>(
        "Export HISE SampleMap (.xml + Samples/)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("OWMB_SampleMap.xml"),
        "*.xml");

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [safeThis, chooser](const juce::FileChooser& fc) {
            if (safeThis == nullptr) return;
            juce::File target = fc.getResult();
            if (target == juce::File()) return;
            if (!target.hasFileExtension(".xml"))
                target = target.withFileExtension(".xml");

            juce::String error;
            if (HiseSampleMapFormat::exportPresetWithSamples(safeThis->getState(), target, &safeThis->audioEngine, error))
                ToastOverlay::show("Exported HISE SampleMap: " + target.getFileName());
            else
                ToastOverlay::show("HISE export failed: " + error, true);
        });
}

void SampleMapComponent::exportSoundboxPack()
{
    if (zones.empty())
    {
        ToastOverlay::show("Add samples to the map before exporting", true);
        return;
    }

    auto chooser = std::make_shared<juce::FileChooser>(
        "Export Unencrypted Soundbox Pack (.sbpack)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("OWMB_Instrument.sbpack"),
        "*.sbpack");

    auto safeThis = juce::Component::SafePointer<SampleMapComponent>(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                         | juce::FileBrowserComponent::warnAboutOverwriting,
        [safeThis, chooser](const juce::FileChooser& fc) {
            if (safeThis == nullptr) return;
            auto target = fc.getResult();
            if (target == juce::File()) return;
            if (!target.hasFileExtension(".sbpack"))
                target = target.withFileExtension(".sbpack");

            juce::String error;
            if (SoundboxFormat::exportToPack(safeThis->getState(), target, error))
                ToastOverlay::show("Exported Soundbox pack: " + target.getFileName());
            else
                ToastOverlay::show("Soundbox export failed: " + error, true);
        });
}

void SampleMapComponent::exportDecentSamplerPreset()
{
    if (zones.empty())
    {
        ToastOverlay::show("No zones mapped to export as .dspreset", true);
        return;
    }

    juce::String defaultBase = "MyInstrument";
    if (activeRackSlotName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(activeRackSlotName);
    else if (instrumentView.getState().instrumentName.isNotEmpty()
             && instrumentView.getState().instrumentName != "Custom Instrument")
        defaultBase = juce::File::createLegalFileName(instrumentView.getState().instrumentName);
    else if (zones[0].sampleName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(juce::File(zones[0].sampleName).getFileNameWithoutExtension());
    if (defaultBase.isEmpty())
        defaultBase = "MyInstrument";

    auto chooser = std::make_shared<juce::FileChooser>(
        "Export DecentSampler Preset (.dspreset + Samples/)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(defaultBase + ".dspreset"),
        "*.dspreset");

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto target = fc.getResult();
        if (target == juce::File()) return;
        if (!target.hasFileExtension("dspreset"))
            target = target.withFileExtension("dspreset");

        auto capturedState = safeThis->getState();
        AudioEngine* enginePtr = &safeThis->audioEngine;
        ToastOverlay::show("Exporting DecentSampler .dspreset & Samples...");

        juce::Thread::launch([target, capturedState, enginePtr]() mutable {
            juce::String err;
            const bool ok = DecentSamplerFormat::exportPresetWithSamples(capturedState, target, enginePtr, err);
            const int zoneCount = static_cast<int>(capturedState.zones.size());
            juce::MessageManager::callAsync([ok, target, zoneCount, err] {
                if (ok)
                {
                    ToastOverlay::show("Exported DecentSampler preset: " + target.getFileName());
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::InfoIcon,
                        "DecentSampler Export Complete",
                        "Successfully exported " + juce::String(zoneCount)
                            + " zone(s) (including all Round-Robin groups, velocity layers, loops, crossfades, ADSR, UI knobs, and OWMB metadata) to:\n"
                            + target.getFullPathName());
                }
                else
                {
                    ToastOverlay::show("DecentSampler export failed: " + err, true);
                }
            });
        });
    });
}

void SampleMapComponent::exportDecentSamplerLibrary()
{
    if (zones.empty())
    {
        ToastOverlay::show("No zones mapped to export as .dslibrary", true);
        return;
    }

    juce::String defaultBase = "MyInstrument";
    if (activeRackSlotName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(activeRackSlotName);
    else if (instrumentView.getState().instrumentName.isNotEmpty()
             && instrumentView.getState().instrumentName != "Custom Instrument")
        defaultBase = juce::File::createLegalFileName(instrumentView.getState().instrumentName);
    else if (zones[0].sampleName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(juce::File(zones[0].sampleName).getFileNameWithoutExtension());
    if (defaultBase.isEmpty())
        defaultBase = "MyInstrument";

    auto chooser = std::make_shared<juce::FileChooser>(
        "Export DecentSampler Library Package (.dslibrary)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(defaultBase + ".dslibrary"),
        "*.dslibrary");

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto target = fc.getResult();
        if (target == juce::File()) return;
        if (!target.hasFileExtension("dslibrary"))
            target = target.withFileExtension("dslibrary");

        auto capturedState = safeThis->getState();
        AudioEngine* enginePtr = &safeThis->audioEngine;
        ToastOverlay::show("Packaging DecentSampler .dslibrary...");

        juce::Thread::launch([target, capturedState, enginePtr]() mutable {
            juce::String err;
            const bool ok = DecentSamplerFormat::exportDsLibrary(capturedState, target, enginePtr, err);
            const int zoneCount = static_cast<int>(capturedState.zones.size());
            juce::MessageManager::callAsync([ok, target, zoneCount, err] {
                if (ok)
                {
                    ToastOverlay::show("Exported .dslibrary: " + target.getFileName());
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::InfoIcon,
                        "DecentSampler Library Export Complete",
                        "Successfully packaged " + juce::String(zoneCount)
                            + " zone(s) with all Round-Robin groups, loops, UI, and audio samples into:\n"
                            + target.getFullPathName());
                }
                else
                {
                    ToastOverlay::show("DecentSampler library export failed: " + err, true);
                }
            });
        });
    });
}

void SampleMapComponent::exportExs24Preset()
{
    if (zones.empty())
    {
        ToastOverlay::show("No zones mapped to export as .exs", true);
        return;
    }

    juce::String defaultBase = "MyInstrument";
    if (activeRackSlotName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(activeRackSlotName);
    else if (instrumentView.getState().instrumentName.isNotEmpty()
             && instrumentView.getState().instrumentName != "Custom Instrument")
        defaultBase = juce::File::createLegalFileName(instrumentView.getState().instrumentName);
    else if (zones[0].sampleName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(juce::File(zones[0].sampleName).getFileNameWithoutExtension());
    if (defaultBase.isEmpty())
        defaultBase = "MyInstrument";

    auto chooser = std::make_shared<juce::FileChooser>(
        "Export Logic EXS24 Instrument (.exs + Samples/)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(defaultBase + ".exs"),
        "*.exs");

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto target = fc.getResult();
        if (target == juce::File()) return;
        if (!target.hasFileExtension("exs"))
            target = target.withFileExtension("exs");

        auto capturedState = safeThis->getState();
        AudioEngine* enginePtr = &safeThis->audioEngine;
        ToastOverlay::show("Exporting Logic EXS24 .exs & WAV samples...");

        juce::Thread::launch([target, capturedState, enginePtr]() mutable {
            juce::String err;
            const bool ok = Exs24Format::exportPresetWithSamples(capturedState, target, enginePtr, err);
            const int zoneCount = static_cast<int>(capturedState.zones.size());
            juce::MessageManager::callAsync([ok, target, zoneCount, err] {
                if (ok)
                {
                    ToastOverlay::show("Exported EXS24 instrument: " + target.getFileName());
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::InfoIcon,
                        "EXS24 Export Complete",
                        "Successfully exported " + juce::String(zoneCount)
                            + " zone(s) (with key/velocity ranges, Round-Robin groups, tuning, loops, and ADSR) to:\n"
                            + target.getFullPathName());
                }
                else
                {
                    ToastOverlay::show("EXS24 export failed: " + err, true);
                }
            });
        });
    });
}

void SampleMapComponent::exportSfzPreset()
{
    if (zones.empty())
    {
        ToastOverlay::show("No zones mapped to export as .sfz", true);
        return;
    }

    juce::String defaultBase = "MyInstrument";
    if (activeRackSlotName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(activeRackSlotName);
    else if (instrumentView.getState().instrumentName.isNotEmpty()
             && instrumentView.getState().instrumentName != "Custom Instrument")
        defaultBase = juce::File::createLegalFileName(instrumentView.getState().instrumentName);
    else if (zones[0].sampleName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(juce::File(zones[0].sampleName).getFileNameWithoutExtension());
    if (defaultBase.isEmpty())
        defaultBase = "MyInstrument";

    auto chooser = std::make_shared<juce::FileChooser>(
        "Export SFZ Instrument (.sfz + Samples/)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(defaultBase + ".sfz"),
        "*.sfz");

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto target = fc.getResult();
        if (target == juce::File()) return;
        if (!target.hasFileExtension("sfz"))
            target = target.withFileExtension("sfz");

        auto capturedState = safeThis->getState();
        AudioEngine* enginePtr = &safeThis->audioEngine;
        ToastOverlay::show("Exporting SFZ instrument & samples...");

        juce::Thread::launch([target, capturedState, enginePtr]() mutable {
            juce::String err;
            const bool ok = SfzParser::exportPresetWithSamples(capturedState, target, enginePtr, err);
            const int zoneCount = static_cast<int>(capturedState.zones.size());
            juce::MessageManager::callAsync([ok, target, zoneCount, err] {
                if (ok)
                {
                    ToastOverlay::show("Exported SFZ instrument: " + target.getFileName());
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::InfoIcon,
                        "SFZ Export Complete",
                        "Successfully exported " + juce::String(zoneCount)
                            + " zone(s) (with key/velocity layers, Round-Robin, loops, release triggers, and ADSR) to:\n"
                            + target.getFullPathName());
                }
                else
                {
                    ToastOverlay::show("SFZ export failed: " + err, true);
                }
            });
        });
    });
}

void SampleMapComponent::exportSoundFont2Preset()
{
    if (zones.empty())
    {
        ToastOverlay::show("No zones mapped to export as .sf2", true);
        return;
    }

    juce::String defaultBase = "MyInstrument";
    if (activeRackSlotName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(activeRackSlotName);
    else if (instrumentView.getState().instrumentName.isNotEmpty()
             && instrumentView.getState().instrumentName != "Custom Instrument")
        defaultBase = juce::File::createLegalFileName(instrumentView.getState().instrumentName);
    else if (zones[0].sampleName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(juce::File(zones[0].sampleName).getFileNameWithoutExtension());
    if (defaultBase.isEmpty())
        defaultBase = "MyInstrument";

    auto chooser = std::make_shared<juce::FileChooser>(
        "Export SoundFont 2 (.sf2)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(defaultBase + ".sf2"),
        "*.sf2");

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto target = fc.getResult();
        if (target == juce::File()) return;
        if (!target.hasFileExtension("sf2"))
            target = target.withFileExtension("sf2");

        auto capturedState = safeThis->getState();
        AudioEngine* enginePtr = &safeThis->audioEngine;
        ToastOverlay::show("Building SoundFont 2 (.sf2)...");

        juce::Thread::launch([target, capturedState, enginePtr]() mutable {
            juce::String err;
            const bool ok = SoundFont2Format::exportPresetWithSamples(capturedState, target, enginePtr, err);
            const int zoneCount = static_cast<int>(capturedState.zones.size());
            juce::MessageManager::callAsync([ok, target, zoneCount, err] {
                if (ok)
                {
                    ToastOverlay::show("Exported SoundFont 2: " + target.getFileName());
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::InfoIcon,
                        "SoundFont 2 Export Complete",
                        "Successfully exported " + juce::String(zoneCount)
                            + " zone(s) into self-contained SoundFont 2.01 bank:\n"
                            + target.getFullPathName());
                }
                else
                {
                    ToastOverlay::show("SoundFont 2 export failed: " + err, true);
                }
            });
        });
    });
}

void SampleMapComponent::exportAbletonAdvPreset()
{
    if (zones.empty())
    {
        ToastOverlay::show("No zones mapped to export as .adv", true);
        return;
    }

    juce::String defaultBase = "MyInstrument";
    if (activeRackSlotName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(activeRackSlotName);
    else if (instrumentView.getState().instrumentName.isNotEmpty()
             && instrumentView.getState().instrumentName != "Custom Instrument")
        defaultBase = juce::File::createLegalFileName(instrumentView.getState().instrumentName);
    else if (zones[0].sampleName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(juce::File(zones[0].sampleName).getFileNameWithoutExtension());
    if (defaultBase.isEmpty())
        defaultBase = "MyInstrument";

    auto chooser = std::make_shared<juce::FileChooser>(
        "Export Ableton Live Sampler Preset (.adv + Samples/)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(defaultBase + ".adv"),
        "*.adv");

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto target = fc.getResult();
        if (target == juce::File()) return;
        if (!target.hasFileExtension("adv"))
            target = target.withFileExtension("adv");

        auto capturedState = safeThis->getState();
        AudioEngine* enginePtr = &safeThis->audioEngine;
        ToastOverlay::show("Exporting Ableton Sampler .adv & WAV samples...");

        juce::Thread::launch([target, capturedState, enginePtr]() mutable {
            juce::String err;
            const bool ok = AbletonAdvFormat::exportPresetWithSamples(capturedState, target, enginePtr, err);
            const int zoneCount = static_cast<int>(capturedState.zones.size());
            juce::MessageManager::callAsync([ok, target, zoneCount, err] {
                if (ok)
                {
                    ToastOverlay::show("Exported Ableton .adv preset: " + target.getFileName());
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::InfoIcon,
                        "Ableton Sampler Export Complete",
                        "Successfully exported " + juce::String(zoneCount)
                            + " zone(s) to Ableton Live Sampler preset:\n"
                            + target.getFullPathName());
                }
                else
                {
                    ToastOverlay::show("Ableton .adv export failed: " + err, true);
                }
            });
        });
    });
}

void SampleMapComponent::exportMpcXpmPreset()
{
    if (zones.empty())
    {
        ToastOverlay::show("No zones mapped to export as .xpm", true);
        return;
    }

    juce::String defaultBase = "MyInstrument";
    if (activeRackSlotName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(activeRackSlotName);
    else if (instrumentView.getState().instrumentName.isNotEmpty()
             && instrumentView.getState().instrumentName != "Custom Instrument")
        defaultBase = juce::File::createLegalFileName(instrumentView.getState().instrumentName);
    else if (zones[0].sampleName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(juce::File(zones[0].sampleName).getFileNameWithoutExtension());
    if (defaultBase.isEmpty())
        defaultBase = "MyInstrument";

    auto chooser = std::make_shared<juce::FileChooser>(
        "Export Akai MPC Keygroup Program (.xpm + WAVs)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(defaultBase + ".xpm"),
        "*.xpm");

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto target = fc.getResult();
        if (target == juce::File()) return;
        if (!target.hasFileExtension("xpm"))
            target = target.withFileExtension("xpm");

        auto capturedState = safeThis->getState();
        AudioEngine* enginePtr = &safeThis->audioEngine;
        ToastOverlay::show("Exporting Akai MPC .xpm & WAV files...");

        juce::Thread::launch([target, capturedState, enginePtr]() mutable {
            juce::String err;
            const bool ok = MpcXpmFormat::exportPresetWithSamples(capturedState, target, enginePtr, err);
            const int zoneCount = static_cast<int>(capturedState.zones.size());
            juce::MessageManager::callAsync([ok, target, zoneCount, err] {
                if (ok)
                {
                    ToastOverlay::show("Exported MPC Keygroup: " + target.getFileName());
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::InfoIcon,
                        "Akai MPC Export Complete",
                        "Successfully exported " + juce::String(zoneCount)
                            + " zone(s) to Akai MPC Keygroup program:\n"
                            + target.getFullPathName());
                }
                else
                {
                    ToastOverlay::show("MPC .xpm export failed: " + err, true);
                }
            });
        });
    });
}

void SampleMapComponent::exportBitwigMultisamplePreset()
{
    if (zones.empty())
    {
        ToastOverlay::show("No zones mapped to export as .multisample", true);
        return;
    }

    juce::String defaultBase = "MyInstrument";
    if (activeRackSlotName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(activeRackSlotName);
    else if (instrumentView.getState().instrumentName.isNotEmpty()
             && instrumentView.getState().instrumentName != "Custom Instrument")
        defaultBase = juce::File::createLegalFileName(instrumentView.getState().instrumentName);
    else if (zones[0].sampleName.isNotEmpty())
        defaultBase = juce::File::createLegalFileName(juce::File(zones[0].sampleName).getFileNameWithoutExtension());
    if (defaultBase.isEmpty())
        defaultBase = "MyInstrument";

    auto chooser = std::make_shared<juce::FileChooser>(
        "Export Bitwig / Studio One Multisample (.multisample)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(defaultBase + ".multisample"),
        "*.multisample");

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto target = fc.getResult();
        if (target == juce::File()) return;
        if (!target.hasFileExtension("multisample"))
            target = target.withFileExtension("multisample");

        auto capturedState = safeThis->getState();
        AudioEngine* enginePtr = &safeThis->audioEngine;
        ToastOverlay::show("Packaging Bitwig .multisample archive...");

        juce::Thread::launch([target, capturedState, enginePtr]() mutable {
            juce::String err;
            const bool ok = BitwigMultisampleFormat::exportPresetWithSamples(capturedState, target, enginePtr, err);
            const int zoneCount = static_cast<int>(capturedState.zones.size());
            juce::MessageManager::callAsync([ok, target, zoneCount, err] {
                if (ok)
                {
                    ToastOverlay::show("Exported .multisample: " + target.getFileName());
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::InfoIcon,
                        "Multisample Export Complete",
                        "Successfully packaged " + juce::String(zoneCount)
                            + " zone(s) into self-contained Bitwig / Studio One archive:\n"
                            + target.getFullPathName());
                }
                else
                {
                    ToastOverlay::show("Multisample export failed: " + err, true);
                }
            });
        });
    });
}

void SampleMapComponent::saveSampleMapToFile()
{
    auto chooser = std::make_shared<juce::FileChooser>(
        "Save Sample Map",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("MySampleMap.owmap"),
        "*.owmap;*.samplemap;*.xml;*.dspreset;*.dslibrary;*.sfz;*.sf2;*.exs;*.adv;*.xpm;*.multisample");

    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this, chooser](const juce::FileChooser& fc) {
        auto result = fc.getResult();
        if (result == juce::File())
            return;

        if (result.getFileExtension().isEmpty())
            result = result.withFileExtension("owmap");

        auto currentState = getState();
        if (result.hasFileExtension("dspreset"))
        {
            juce::String err;
            if (DecentSamplerFormat::exportPresetWithSamples(currentState, result, &audioEngine, err))
                ToastOverlay::show("Exported DecentSampler preset: " + result.getFileName());
            else
                ToastOverlay::show("Export failed: " + err, true);
            return;
        }
        if (result.hasFileExtension("dslibrary"))
        {
            juce::String err;
            if (DecentSamplerFormat::exportDsLibrary(currentState, result, &audioEngine, err))
                ToastOverlay::show("Exported DecentSampler library: " + result.getFileName());
            else
                ToastOverlay::show("Export failed: " + err, true);
            return;
        }
        if (result.hasFileExtension("exs"))
        {
            juce::String err;
            if (Exs24Format::exportPresetWithSamples(currentState, result, &audioEngine, err))
                ToastOverlay::show("Exported EXS24 instrument: " + result.getFileName());
            else
                ToastOverlay::show("EXS24 export failed: " + err, true);
            return;
        }
        if (result.hasFileExtension("sfz"))
        {
            juce::String err;
            if (SfzParser::exportPresetWithSamples(currentState, result, &audioEngine, err))
                ToastOverlay::show("Exported SFZ instrument: " + result.getFileName());
            else
                ToastOverlay::show("SFZ export failed: " + err, true);
            return;
        }
        if (result.hasFileExtension("sf2"))
        {
            juce::String err;
            if (SoundFont2Format::exportPresetWithSamples(currentState, result, &audioEngine, err))
                ToastOverlay::show("Exported SoundFont 2: " + result.getFileName());
            else
                ToastOverlay::show("SoundFont 2 export failed: " + err, true);
            return;
        }
        if (result.hasFileExtension("adv"))
        {
            juce::String err;
            if (AbletonAdvFormat::exportPresetWithSamples(currentState, result, &audioEngine, err))
                ToastOverlay::show("Exported Ableton .adv preset: " + result.getFileName());
            else
                ToastOverlay::show("Ableton export failed: " + err, true);
            return;
        }
        if (result.hasFileExtension("xpm"))
        {
            juce::String err;
            if (MpcXpmFormat::exportPresetWithSamples(currentState, result, &audioEngine, err))
                ToastOverlay::show("Exported MPC .xpm Keygroup: " + result.getFileName());
            else
                ToastOverlay::show("MPC export failed: " + err, true);
            return;
        }
        if (result.hasFileExtension("multisample"))
        {
            juce::String err;
            if (BitwigMultisampleFormat::exportPresetWithSamples(currentState, result, &audioEngine, err))
                ToastOverlay::show("Exported Bitwig .multisample: " + result.getFileName());
            else
                ToastOverlay::show("Multisample export failed: " + err, true);
            return;
        }

        currentState.saveToFile(result);
        ToastOverlay::show("Saved Sample Map: " + result.getFileName());
    });
}

void SampleMapComponent::loadSampleMapFromFile()
{
    auto chooser = std::make_shared<juce::FileChooser>(
        "Load Sample Map / Instrument Preset",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        "*.owmap;*.samplemap;*.dspreset;*.dslibrary;*.sfz;*.sf2;*.exs;*.adv;*.adg;*.xpm;*.multisample;*.sbpack;*.sbp;*.sbset;*.xml;*.zip");

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto result = fc.getResult();
        if (result.existsAsFile())
        {
            safeThis->loadSampleMapFile(result);
        }
    });
}

namespace
{
juce::File getSavedReposFile()
{
    auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("OpenWav");
    dir.createDirectory();
    return dir.getChildFile("saved_instrument_repos.txt");
}

juce::StringArray loadSavedRepos()
{
    juce::StringArray list;
    auto f = getSavedReposFile();
    if (f.existsAsFile())
    {
        juce::StringArray lines;
        f.readLines(lines);
        for (const auto& line : lines)
        {
            auto trimmed = line.trim();
            if (trimmed.isNotEmpty() && !list.contains(trimmed))
                list.add(trimmed);
        }
    }
    return list;
}

void saveRepoHistory(const juce::String& entry)
{
    auto trimmed = entry.trim();
    if (trimmed.isEmpty()) return;

    auto list = loadSavedRepos();
    list.removeString(trimmed);
    list.insert(0, trimmed);
    while (list.size() > 15)
        list.remove(list.size() - 1);

    getSavedReposFile().replaceWithText(list.joinIntoString("\n"));
}

juce::URL::InputStreamOptions makeDownloadOptions(int timeoutMs = 20000)
{
    return juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
        .withConnectionTimeoutMs(timeoutMs)
        .withNumRedirectsToFollow(5)
        .withExtraHeaders("User-Agent: OWMB-SampleMapper/1.0\r\n");
}
} // namespace

void SampleMapComponent::loadSampleMapFromUrlDialog()
{
    auto* aw = new juce::AlertWindow(
        "Download Instrument from URL / Repo",
        "Enter a direct instrument .zip URL (web, CDN, Dropbox, Google Drive, GitHub Releases),\n"
        "a .sfz / .sf2 / .exs / .adv / .xpm / .multisample / .owmap URL, or a GitHub repo (owner/repo):",
        juce::AlertWindow::NoIcon);

    auto saved = loadSavedRepos();
    aw->addTextEditor("urlInput", saved.isEmpty() ? "" : saved[0], "Instrument URL or Repo:");
    if (!saved.isEmpty())
    {
        aw->addComboBox("savedRepos", saved, "Recent / Saved URLs:");
        if (auto* combo = aw->getComboBoxComponent("savedRepos"))
        {
            combo->onChange = [aw, combo] {
                if (auto* ed = aw->getTextEditor("urlInput"))
                    if (combo->getSelectedId() > 0)
                        ed->setText(combo->getText(), false);
            };
        }
    }

    aw->addButton("Download & Load", 1, juce::KeyPress(juce::KeyPress::returnKey));
    aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    aw->enterModalState(true, juce::ModalCallbackFunction::create([safeThis, aw](int result) {
        if (safeThis == nullptr || result != 1)
            return;

        if (auto* ed = aw->getTextEditor("urlInput"))
        {
            const juce::String input = ed->getText().trim();
            if (input.isNotEmpty())
                safeThis->downloadAndImportInstrument(input);
        }
    }), true);
}

void SampleMapComponent::downloadAndImportInstrument(const juce::String& rawInput)
{
    juce::String input = rawInput.trim();
    if (input.isEmpty())
        return;

    saveRepoHistory(input);
    ToastOverlay::show("Downloading instrument from " + input + "...");

    // Normalize shorthand: "owner/repo" -> GitHub, "domain.com/file.zip" -> https://domain.com/file.zip
    if (!input.contains("://") && input.containsChar('/') && !input.containsChar(' '))
    {
        const juce::String firstSeg = input.upToFirstOccurrenceOf("/", false, false);
        if (firstSeg.containsChar('.'))
            input = "https://" + input;
        else
            input = "https://github.com/" + input;
    }

    // Normalize Dropbox share links (?dl=0 -> ?dl=1)
    if (input.containsIgnoreCase("dropbox.com/"))
    {
        if (input.contains("dl=0"))
            input = input.replace("dl=0", "dl=1");
        else if (!input.contains("dl=1"))
            input += (input.containsChar('?') ? "&dl=1" : "?dl=1");
    }

    // Normalize Google Drive file share links (/file/d/<ID>/view -> uc?export=download&id=<ID>)
    if (input.containsIgnoreCase("drive.google.com/file/d/"))
    {
        juce::String id = input.fromFirstOccurrenceOf("/file/d/", false, true)
                               .upToFirstOccurrenceOf("/", false, false);
        if (id.isNotEmpty())
            input = "https://drive.google.com/uc?export=download&id=" + id;
    }

    // Convert github.com/.../blob/... -> raw.githubusercontent.com/...
    if (input.containsIgnoreCase("github.com/") && input.contains("/blob/"))
    {
        input = input.replace("https://github.com/", "https://raw.githubusercontent.com/")
                     .replace("http://github.com/", "https://raw.githubusercontent.com/")
                     .replace("/blob/", "/");
    }

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    std::thread([safeThis, input]() mutable
    {
        auto importsRoot = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                               .getChildFile("OpenWav")
                               .getChildFile("ImportedMaps");
        auto downloadsDir = importsRoot.getChildFile("Downloads");
        downloadsDir.createDirectory();

        // Check if this is a GitHub repository URL (not a direct file link)
        const bool isDirectAsset = input.endsWithIgnoreCase(".zip")
                                || input.endsWithIgnoreCase(".dslibrary")
                                || input.endsWithIgnoreCase(".dspreset")
                                || input.endsWithIgnoreCase(".sfz")
                                || input.endsWithIgnoreCase(".sf2")
                                || input.endsWithIgnoreCase(".exs")
                                || input.endsWithIgnoreCase(".adv")
                                || input.endsWithIgnoreCase(".adg")
                                || input.endsWithIgnoreCase(".xpm")
                                || input.endsWithIgnoreCase(".multisample")
                                || input.endsWithIgnoreCase(".owmap")
                                || input.endsWithIgnoreCase(".samplemap")
                                || input.endsWithIgnoreCase(".xml");

        const bool isGitHubRepo = input.containsIgnoreCase("github.com/") && !isDirectAsset
                               && !input.contains("/releases/download/") && !input.contains("/archive/");

        if (isGitHubRepo)
        {
            juce::String pathPart = input.fromFirstOccurrenceOf("github.com/", false, true);
            if (pathPart.containsChar('?')) pathPart = pathPart.upToFirstOccurrenceOf("?", false, false);
            if (pathPart.containsChar('#')) pathPart = pathPart.upToFirstOccurrenceOf("#", false, false);
            while (pathPart.endsWithChar('/')) pathPart = pathPart.dropLastCharacters(1);

            juce::StringArray segs;
            segs.addTokens(pathPart, "/", "");
            segs.removeEmptyStrings();
            if (segs.size() < 2)
            {
                juce::MessageManager::callAsync([] {
                    ToastOverlay::show("Invalid GitHub repository URL (expected owner/repo)", true);
                });
                return;
            }

            const juce::String owner = segs[0];
            juce::String repo = segs[1];
            if (repo.endsWithIgnoreCase(".git"))
                repo = repo.dropLastCharacters(4);

            juce::String branch;
            juce::String subPath;
            if (segs.size() >= 4 && segs[2] == "tree")
            {
                branch = segs[3];
                for (int i = 4; i < segs.size(); ++i)
                    subPath += (subPath.isEmpty() ? "" : "/") + segs[i];
            }

            if (branch.isEmpty())
            {
                juce::URL apiUrl("https://api.github.com/repos/" + owner + "/" + repo);
                if (auto apiStream = apiUrl.createInputStream(makeDownloadOptions(10000)))
                {
                    auto json = juce::JSON::parse(apiStream->readEntireStreamAsString());
                    if (auto* obj = json.getDynamicObject())
                        branch = obj->getProperty("default_branch").toString();
                }
            }

            juce::StringArray branchesToTry;
            if (branch.isNotEmpty()) branchesToTry.add(branch);
            else { branchesToTry.add("main"); branchesToTry.add("master"); }

            juce::File zipFile = downloadsDir.getChildFile(owner + "_" + repo + ".zip");
            bool downloaded = false;
            for (const auto& br : branchesToTry)
            {
                juce::URL archiveUrl("https://github.com/" + owner + "/" + repo + "/archive/refs/heads/" + br + ".zip");
                if (auto stream = archiveUrl.createInputStream(makeDownloadOptions(30000)))
                {
                    zipFile.deleteFile();
                    juce::FileOutputStream out(zipFile);
                    if (out.openedOk() && out.writeFromInputStream(*stream, -1) > 0)
                    {
                        downloaded = true;
                        break;
                    }
                }
            }

            if (!downloaded || !zipFile.existsAsFile())
            {
                juce::MessageManager::callAsync([owner, repo] {
                    ToastOverlay::show("Failed to download GitHub repo: " + owner + "/" + repo, true);
                });
                return;
            }

            juce::File extractDir = importsRoot.getChildFile(owner + "_" + repo);
            extractDir.deleteRecursively();
            extractDir.createDirectory();

            juce::ZipFile zip(zipFile);
            if (zip.getNumEntries() == 0)
            {
                juce::MessageManager::callAsync([] {
                    ToastOverlay::show("Downloaded archive was empty or invalid", true);
                });
                return;
            }
            for (int i = 0; i < zip.getNumEntries(); ++i)
                zip.uncompressEntry(i, extractDir, true);

            juce::File searchRoot = extractDir;
            if (subPath.isNotEmpty())
            {
                juce::Array<juce::File> topDirs;
                extractDir.findChildFiles(topDirs, juce::File::findDirectories, false);
                if (!topDirs.isEmpty())
                {
                    auto sub = topDirs.getFirst().getChildFile(subPath);
                    if (sub.isDirectory())
                        searchRoot = sub;
                }
            }

            juce::Array<juce::File> instrumentFiles;
            searchRoot.findChildFiles(instrumentFiles, juce::File::findFiles, true, "*.sfz;*.sf2;*.exs;*.adv;*.adg;*.xpm;*.multisample;*.sbpack;*.sbp;*.sbset;*.dspreset;*.dslibrary;*.owmap;*.samplemap;*.xml");

            // Filter out non-instrument XMLs like pom.xml if .sfz/.owmap/.samplemap exist
            juce::Array<juce::File> preferred;
            for (const auto& f : instrumentFiles)
            {
                if (!f.hasFileExtension("xml") || f.getFileName().equalsIgnoreCase("SampleMap.xml")
                    || f.loadFileAsString().containsIgnoreCase("<SampleMap"))
                {
                    preferred.add(f);
                }
            }

            if (preferred.isEmpty())
            {
                // Fallback: raw audio files in the repo -> chromatic auto-map
                juce::Array<juce::File> audioFiles;
                searchRoot.findChildFiles(audioFiles, juce::File::findFiles, true, "*.wav;*.flac;*.aif;*.aiff;*.mp3;*.ogg");
                if (audioFiles.isEmpty())
                {
                    juce::MessageManager::callAsync([] {
                        ToastOverlay::show("No SFZ, SampleMap, or audio files found in repository", true);
                    });
                    return;
                }

                juce::MessageManager::callAsync([safeThis, audioFiles, owner, repo] {
                    if (safeThis == nullptr) return;
                    safeThis->clearAllZones();
                    for (const auto& af : audioFiles)
                        safeThis->addSampleFile(af);
                    safeThis->autoMapChromatic();
                    ToastOverlay::show("Imported " + juce::String(audioFiles.size()) + " audio samples from " + owner + "/" + repo);
                });
                return;
            }

            juce::MessageManager::callAsync([safeThis, preferred, owner, repo] {
                if (safeThis == nullptr) return;
                if (preferred.size() == 1)
                {
                    if (safeThis->loadSampleMapFile(preferred.getFirst()))
                        ToastOverlay::show("Loaded instrument: " + preferred.getFirst().getFileName());
                    else
                        ToastOverlay::show("Failed to parse instrument file", true);
                    return;
                }

                juce::PopupMenu menu;
                for (int i = 0; i < preferred.size(); ++i)
                    menu.addItem(i + 1, preferred[i].getFileName());

                menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&safeThis->urlImportButton),
                    [safeThis, preferred](int chosen) {
                        if (safeThis == nullptr || chosen <= 0 || chosen > preferred.size())
                            return;
                        const auto& f = preferred[chosen - 1];
                        if (safeThis->loadSampleMapFile(f))
                            ToastOverlay::show("Loaded instrument: " + f.getFileName());
                    });
            });
            return;
        }

        // Direct URL (.zip from any host, or .sfz / .owmap / .samplemap / .xml)
        juce::URL url(input);
        juce::String fileName = juce::URL::removeEscapeChars(input.fromLastOccurrenceOf("/", false, false));
        if (fileName.containsChar('?')) fileName = fileName.upToFirstOccurrenceOf("?", false, false);
        if (fileName.isEmpty() || !fileName.containsChar('.'))
            fileName = "downloaded_instrument.zip";

        juce::File outFile = downloadsDir.getChildFile(fileName);
        if (auto stream = url.createInputStream(makeDownloadOptions(30000)))
        {
            outFile.deleteFile();
            {
                juce::FileOutputStream out(outFile);
                if (!out.openedOk() || out.writeFromInputStream(*stream, -1) <= 0)
                {
                    juce::MessageManager::callAsync([input] {
                        ToastOverlay::show("Failed to download from URL: " + input, true);
                    });
                    return;
                }
            }

            // Detect ZIP magic bytes (PK\x03\x04) even if URL had no .zip extension
            if (!outFile.hasFileExtension("zip;dslibrary;multisample"))
            {
                juce::FileInputStream fin(outFile);
                char magic[4] = {};
                if (fin.openedOk() && fin.read(magic, 4) == 4
                    && magic[0] == 'P' && magic[1] == 'K' && magic[2] == 3 && magic[3] == 4)
                {
                    juce::File zipTarget = outFile.withFileExtension("zip").getNonexistentSibling();
                    if (outFile.moveFileTo(zipTarget))
                        outFile = zipTarget;
                }
            }

            if (outFile.hasFileExtension("zip"))
            {
                juce::File extractDir = importsRoot.getChildFile(outFile.getFileNameWithoutExtension());
                extractDir.deleteRecursively();
                extractDir.createDirectory();

                juce::ZipFile zip(outFile);
                if (zip.getNumEntries() == 0)
                {
                    juce::MessageManager::callAsync([] {
                        ToastOverlay::show("Downloaded .zip archive was empty or invalid", true);
                    });
                    return;
                }
                for (int i = 0; i < zip.getNumEntries(); ++i)
                    zip.uncompressEntry(i, extractDir, true);

                juce::Array<juce::File> instrumentFiles;
                extractDir.findChildFiles(instrumentFiles, juce::File::findFiles, true, "*.sfz;*.sf2;*.exs;*.adv;*.adg;*.xpm;*.multisample;*.sbpack;*.sbp;*.sbset;*.dspreset;*.dslibrary;*.owmap;*.samplemap;*.xml");
                juce::Array<juce::File> preferred;
                for (const auto& f : instrumentFiles)
                {
                    if (!f.hasFileExtension("xml") || f.getFileName().equalsIgnoreCase("SampleMap.xml")
                        || f.loadFileAsString().containsIgnoreCase("<SampleMap")
                        || f.loadFileAsString().containsIgnoreCase("<DecentSampler"))
                    {
                        preferred.add(f);
                    }
                }

                if (preferred.isEmpty())
                {
                    juce::Array<juce::File> audioFiles;
                    extractDir.findChildFiles(audioFiles, juce::File::findFiles, true, "*.wav;*.flac;*.aif;*.aiff;*.mp3;*.ogg");
                    if (audioFiles.isEmpty())
                    {
                        juce::MessageManager::callAsync([] {
                            ToastOverlay::show("No SFZ, SampleMap, or audio files found in ZIP", true);
                        });
                        return;
                    }

                    juce::MessageManager::callAsync([safeThis, audioFiles, outFile] {
                        if (safeThis == nullptr) return;
                        safeThis->clearAllZones();
                        for (const auto& af : audioFiles)
                            safeThis->addSampleFile(af);
                        safeThis->autoMapChromatic();
                        ToastOverlay::show("Imported " + juce::String(audioFiles.size()) + " samples from " + outFile.getFileName());
                    });
                    return;
                }

                juce::MessageManager::callAsync([safeThis, preferred] {
                    if (safeThis == nullptr) return;
                    if (preferred.size() == 1)
                    {
                        if (safeThis->loadSampleMapFile(preferred.getFirst()))
                            ToastOverlay::show("Loaded instrument: " + preferred.getFirst().getFileName());
                        else
                            ToastOverlay::show("Failed to parse instrument file", true);
                        return;
                    }

                    juce::PopupMenu menu;
                    for (int i = 0; i < preferred.size(); ++i)
                        menu.addItem(i + 1, preferred[i].getFileName());

                    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&safeThis->urlImportButton),
                        [safeThis, preferred](int chosen) {
                            if (safeThis == nullptr || chosen <= 0 || chosen > preferred.size())
                                return;
                            const auto& f = preferred[chosen - 1];
                            if (safeThis->loadSampleMapFile(f))
                                ToastOverlay::show("Loaded instrument: " + f.getFileName());
                        });
                });
                return;
            }

            juce::MessageManager::callAsync([safeThis, outFile] {
                if (safeThis == nullptr) return;
                if (safeThis->loadSampleMapFile(outFile))
                    ToastOverlay::show("Loaded instrument from URL: " + outFile.getFileName());
                else
                    ToastOverlay::show("Downloaded file could not be loaded as a Sample Map", true);
            });
            return;
        }

        juce::MessageManager::callAsync([input] {
            ToastOverlay::show("Failed to download from URL: " + input, true);
        });
    }).detach();
}

bool SampleMapComponent::parseSampleMapFromFile(const juce::File& file, SampleMapState& outState, juce::String& outError)
{
    if (!file.existsAsFile())
    {
        outError = "File does not exist.";
        return false;
    }

    if (file.hasFileExtension("sfz"))
    {
        return SfzParser::parseFile(file, outState, outError);
    }

    if (file.hasFileExtension("sf2"))
    {
        return SoundFont2Format::parseFile(file, outState, outError);
    }

    if (file.hasFileExtension("exs"))
    {
        return Exs24Format::parseFile(file, outState, outError);
    }

    if (file.hasFileExtension("adv") || file.hasFileExtension("adg"))
    {
        return AbletonAdvFormat::parseFile(file, outState, outError);
    }

    if (file.hasFileExtension("xpm"))
    {
        return MpcXpmFormat::parseFile(file, outState, outError);
    }

    if (file.hasFileExtension("multisample"))
    {
        return BitwigMultisampleFormat::parseFile(file, outState, outError);
    }

    if (file.hasFileExtension("sbpack;sbp;sbset"))
    {
        return SoundboxFormat::parseFile(file, outState, outError);
    }

    if (file.hasFileExtension("dspreset") || file.hasFileExtension("dslibrary"))
    {
        return DecentSamplerFormat::parseFile(file, outState, outError);
    }

    if (file.hasFileExtension("zip"))
    {
        juce::File importBaseDir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                                        .getChildFile("OpenWav")
                                        .getChildFile("ImportedMaps")
                                        .getChildFile(file.getFileNameWithoutExtension());
        importBaseDir.deleteRecursively();
        importBaseDir.createDirectory();

        juce::ZipFile zip(file);
        if (zip.getNumEntries() == 0)
        {
            outError = "ZIP archive is empty.";
            return false;
        }

        for (int i = 0; i < zip.getNumEntries(); ++i)
            zip.uncompressEntry(i, importBaseDir, true);

        // If the .zip wraps one or more .dslibrary archives, unpack them into importBaseDir so all .dspresets are available
        juce::Array<juce::File> nestedLibs;
        importBaseDir.findChildFiles(nestedLibs, juce::File::findFiles, true, "*.dslibrary");
        for (const auto& lib : nestedLibs)
        {
            if (lib.getFileName().startsWith("._") || lib.getFullPathName().contains("__MACOSX"))
                continue;
            juce::ZipFile innerZip(lib);
            for (int i = 0; i < innerZip.getNumEntries(); ++i)
                innerZip.uncompressEntry(i, importBaseDir, true);
        }

        auto isJunkEntry = [](const juce::File& f) {
            const auto fn = f.getFileName();
            return fn.startsWith("._") || fn.startsWith(".") || f.getFullPathName().contains("__MACOSX");
        };

        // 1. Check for all DecentSampler .dspreset files in the bundle (supports multi-preset DS ZIPs)
        const auto dsPresets = DecentSamplerFormat::discoverBundlePresets({}, importBaseDir);
        if (!dsPresets.isEmpty())
        {
            juce::File chosenDs = dsPresets.getFirst();
            for (const auto& dp : dsPresets)
            {
                if (dp.getFileNameWithoutExtension().equalsIgnoreCase(file.getFileNameWithoutExtension()))
                {
                    chosenDs = dp;
                    break;
                }
            }
            if (!DecentSamplerFormat::parseFile(chosenDs, outState, outError))
                return false;

            if (dsPresets.size() > 1)
            {
                outState.instrument.bundledPresetPaths.clear();
                outState.instrument.activeBundledPresetIndex = 0;
                for (int i = 0; i < dsPresets.size(); ++i)
                {
                    outState.instrument.bundledPresetPaths.add(dsPresets[i].getFullPathName());
                    if (dsPresets[i] == chosenDs)
                        outState.instrument.activeBundledPresetIndex = i;
                }
            }
            return true;
        }

        // 2. Check .owmap / .samplemap / .sfz / .exs / .sf2 / .adv / .xpm / .multisample / .sbpack / .sbp / valid SampleMap XML
        juce::Array<juce::File> candidateFiles;
        importBaseDir.findChildFiles(candidateFiles, juce::File::findFiles, true,
                                     "*.owmap;*.samplemap;*.sfz;*.exs;*.sf2;*.adv;*.adg;*.xpm;*.multisample;*.sbpack;*.sbp;*.sbset;*.xml");
        juce::Array<juce::File> sfzPresets;
        juce::Array<juce::File> exsPresets;
        juce::Array<juce::File> otherPresets;
        juce::File chosenFile;

        for (const auto& cf : candidateFiles)
        {
            if (isJunkEntry(cf) || cf.getFileName().equalsIgnoreCase("DSInfo.xml"))
                continue;

            if (cf.hasFileExtension("sfz"))
                sfzPresets.add(cf);
            else if (cf.hasFileExtension("exs"))
                exsPresets.add(cf);
            else if (cf.hasFileExtension("sf2;adv;adg;xpm;multisample;sbpack;sbp;sbset"))
                otherPresets.add(cf);
            else if (cf.hasFileExtension("xml") && HiseSampleMapFormat::isHiseSampleMapFile(cf))
                otherPresets.add(cf);

            if (cf.hasFileExtension("owmap") || cf.hasFileExtension("samplemap") || cf.getFileName().equalsIgnoreCase("SampleMap.xml"))
            {
                chosenFile = cf;
                break;
            }
        }

        auto sortNatural = [](juce::Array<juce::File>& arr) {
            std::sort(arr.begin(), arr.end(), [](const juce::File& a, const juce::File& b) {
                return a.getFileNameWithoutExtension().compareNatural(b.getFileNameWithoutExtension()) < 0;
            });
        };
        sortNatural(sfzPresets);
        sortNatural(exsPresets);
        sortNatural(otherPresets);

        if (chosenFile == juce::File() && !sfzPresets.isEmpty())
            chosenFile = sfzPresets.getFirst();
        if (chosenFile == juce::File() && !exsPresets.isEmpty())
            chosenFile = exsPresets.getFirst();
        if (chosenFile == juce::File() && !otherPresets.isEmpty())
            chosenFile = otherPresets.getFirst();

        if (chosenFile == juce::File())
        {
            for (const auto& cf : candidateFiles)
            {
                if (isJunkEntry(cf) || cf.getFileName().equalsIgnoreCase("DSInfo.xml"))
                    continue;
                const auto content = cf.loadFileAsString();
                if (content.containsIgnoreCase("<SampleMap") || content.containsIgnoreCase("<DecentSampler"))
                {
                    chosenFile = cf;
                    break;
                }
            }
        }

        if (chosenFile == juce::File())
        {
            outError = "No supported instrument preset (.owmap, .dspreset, .sfz, .sf2, .exs, .adv, .xpm, .multisample, .sbpack, .sbp) found in ZIP archive.";
            return false;
        }

        if (!parseSampleMapFromFile(chosenFile, outState, outError))
            return false;

        auto attachBundled = [&](const juce::Array<juce::File>& list) {
            if (list.size() <= 1)
                return;
            outState.instrument.bundledPresetPaths.clear();
            outState.instrument.activeBundledPresetIndex = 0;
            for (int i = 0; i < list.size(); ++i)
            {
                outState.instrument.bundledPresetPaths.add(list[i].getFullPathName());
                if (list[i] == chosenFile)
                    outState.instrument.activeBundledPresetIndex = i;
            }
        };

        if (chosenFile.hasFileExtension("sfz"))
            attachBundled(sfzPresets);
        else if (chosenFile.hasFileExtension("exs"))
            attachBundled(exsPresets);
        else if (chosenFile.hasFileExtension("sf2;adv;adg;xpm;multisample;sbpack;sbp;sbset"))
            attachBundled(otherPresets);
        return true;
    }

    if (auto probeXml = juce::XmlDocument::parse(file))
    {
        if (DecentSamplerFormat::isDecentSamplerXml(*probeXml))
            return DecentSamplerFormat::parseFile(file, outState, outError);
        if (HiseSampleMapFormat::isHiseSampleMapXml(*probeXml))
            return HiseSampleMapFormat::parseFile(file, outState, outError);
    }

    outState = SampleMapState::loadFromFile(file);
    if (outState.zones.empty() && !file.loadFileAsString().containsIgnoreCase("<SampleMap"))
    {
        outError = "Invalid SampleMap file.";
        return false;
    }
    return true;
}

void SampleMapComponent::setRackEditingContext(int slotIndex,
                                               const juce::String& slotName,
                                               const juce::String& slotId,
                                               const juce::String& accentHex,
                                               const std::vector<RackSlotSummary>& allSlots)
{
    rackSlotsSummary = allSlots;
    activeRackSlotIndex = (slotIndex >= 0 && (allSlots.empty() || slotIndex < static_cast<int>(allSlots.size())))
                              ? slotIndex
                              : -1;
    activeRackSlotId = (activeRackSlotIndex >= 0) ? slotId : juce::String();
    activeRackSlotName = (activeRackSlotIndex >= 0) ? slotName : juce::String();

    activeRackSlotAccent = OpenWavLookAndFeel::accentCyan;
    if (accentHex.isNotEmpty())
    {
        auto c = juce::Colour::fromString(accentHex);
        if (c.getAlpha() > 0)
            activeRackSlotAccent = c;
    }

    editingLockedNoInstance = (!rackSlotsSummary.empty() && activeRackSlotIndex < 0);

    isUpdatingInstanceSelector = true;
    instanceSwitcherBox.clear(juce::dontSendNotification);
    for (size_t i = 0; i < rackSlotsSummary.size(); ++i)
    {
        const auto& s = rackSlotsSummary[i];
        instanceSwitcherBox.addItem("#" + juce::String(s.index + 1) + "  " + s.name, static_cast<int>(i) + 1);
    }
    if (activeRackSlotIndex >= 0 && activeRackSlotIndex < static_cast<int>(rackSlotsSummary.size()))
        instanceSwitcherBox.setSelectedId(activeRackSlotIndex + 1, juce::dontSendNotification);
    isUpdatingInstanceSelector = false;

    instanceSwitcherBox.setVisible(!rackSlotsSummary.empty() && !editingLockedNoInstance);
    instanceLockOverlay.refreshSlots(rackSlotsSummary);
    instanceLockOverlay.setVisible(editingLockedNoInstance);
    if (editingLockedNoInstance)
        instanceLockOverlay.toFront(false);

    if (activeRackSlotIndex >= 0)
    {
        foldToRackButton.setButtonText("Fold #" + juce::String(activeRackSlotIndex + 1));
        foldToRackButton.setTooltip("Fold '" + activeRackSlotName + "' back into Sampler Rack Slot #" + juce::String(activeRackSlotIndex + 1));
    }
    else
    {
        foldToRackButton.setButtonText("Fold to Rack");
        foldToRackButton.setTooltip("Fold this Sample Map into the Multi-SampleMap Sampler Rack");
    }

    invalidateZoneGridCache();
    resized();
    repaint(getGridBounds().toNearestInt().expanded(2));
}

void SampleMapComponent::applyPresetRackEffectsToEngine(const SampleMapState& state, AudioEngine& engine)
{
    if (!state.hasPresetRackEffects)
        return;

    auto& rack = engine.getPerformanceRack();
    rack.clearEffects();
    rack.setMasterBypassed(false);

    for (const auto& es : state.presetRackEffects)
    {
        auto fx = rack.addEffect(static_cast<PerformanceEffectType>(es.effectType));
        if (!fx)
            continue;

        if (es.instanceId.isNotEmpty())
            fx->setId(es.instanceId);
        fx->setBypassed(!es.enabled);

        if (auto scriptFx = std::dynamic_pointer_cast<RackScriptDSP>(fx))
        {
            if (es.scriptCode.isNotEmpty())
                scriptFx->compileAndSetScript(es.scriptCode, es.parameters.empty());
        }

        const auto pInfos = fx->getParameterInfos();
        for (size_t i = 0; i < pInfos.size() && i < es.parameters.size(); ++i)
            fx->setParameter(pInfos[i].id, es.parameters[i]);
    }
}

bool SampleMapComponent::switchBundledPreset(int presetIndex, const juce::File& presetFile)
{
    const juce::StringArray existingPaths = instrumentView.getState().bundledPresetPaths;
    const bool hasValidRef = (presetIndex >= 0 && presetIndex < existingPaths.size());
    const juce::String presetRef = hasValidRef ? existingPaths[presetIndex] : juce::String();
    const bool isSf2Ref = hasValidRef && SoundFont2Format::isPresetRef(presetRef);

    if (!isSf2Ref && !presetFile.existsAsFile())
        return false;

    const int savedMidiCh = midiChannelSetting;
    const int savedOutBus = instrumentOutputBus;
    const bool savedNoteOff = triggerOnNoteOffSetting;
    const bool savedUseLoopPoints = useLoopPointsSetting;

    SampleMapState parsedState;
    juce::String parseErr;
    const bool ok = isSf2Ref
                        ? SoundFont2Format::parsePresetRefFile(presetRef, parsedState, parseErr)
                        : parseSampleMapFromFile(presetFile, parsedState, parseErr);
    if (!ok)
    {
        const juce::String failName = isSf2Ref ? SoundFont2Format::getDisplayNameForPresetRef(presetRef)
                                               : presetFile.getFileName();
        ToastOverlay::show(parseErr.isNotEmpty() ? parseErr : "Failed to load preset: " + failName, true);
        return false;
    }

    parsedState.midiChannel = savedMidiCh;
    parsedState.outputBus = savedOutBus;
    parsedState.triggerOnNoteOff = savedNoteOff;
    parsedState.useLoopPoints = savedUseLoopPoints;

    if (existingPaths.size() > 1)
    {
        parsedState.instrument.bundledPresetPaths = existingPaths;
        parsedState.instrument.activeBundledPresetIndex = juce::jlimit(0, existingPaths.size() - 1, presetIndex);
    }

    audioEngine.stopAllZoneVoices(true);
    if (parsedState.hasPresetRackEffects)
        applyPresetRackEffectsToEngine(parsedState, audioEngine);

    setState(parsedState);

    if (parsedState.hasPresetRackEffects && onPresetRackEffectsApplied)
        onPresetRackEffectsApplied();
    if (onStateChanged)
        onStateChanged();

    const juce::String toastName = (isSf2Ref && parsedState.instrument.instrumentName.isNotEmpty())
                                       ? parsedState.instrument.instrumentName
                                       : presetFile.getFileNameWithoutExtension();
    ToastOverlay::show("Preset: " + toastName);
    return true;
}

bool SampleMapComponent::extractArchiveToDirectory(const juce::File& archiveFile,
                                                   const juce::File& destDir,
                                                   juce::String& outError)
{
    if (!archiveFile.existsAsFile())
    {
        outError = "Archive file does not exist.";
        return false;
    }

    destDir.createDirectory();

    // Detect archive magic bytes so files without standard extensions still extract cleanly
    unsigned char magic[6] = {};
    int magicRead = 0;
    {
        juce::FileInputStream fin(archiveFile);
        if (fin.openedOk())
            magicRead = fin.read(magic, 6);
    }

    const bool isZipMagic = (magicRead >= 4 && magic[0] == 'P' && magic[1] == 'K' && magic[2] == 3 && magic[3] == 4);
    const bool is7zMagic  = (magicRead >= 6 && magic[0] == '7' && magic[1] == 'z'
                             && magic[2] == 0xBC && magic[3] == 0xAF && magic[4] == 0x27 && magic[5] == 0x1C);
    const bool isZipExt   = archiveFile.hasFileExtension("zip;dslibrary");
    const bool is7zExt    = archiveFile.hasFileExtension("7z");
    const bool isTarExt   = archiveFile.hasFileExtension("tar;gz;tgz;xz;bz2");

    if (isZipMagic || isZipExt)
    {
        juce::ZipFile zip(archiveFile);
        if (zip.getNumEntries() <= 0)
        {
            outError = "ZIP archive is empty or corrupted.";
            return false;
        }

        for (int i = 0; i < zip.getNumEntries(); ++i)
            zip.uncompressEntry(i, destDir, true);

        // Unpack any nested DecentSampler .dslibrary archives inside the bundle
        juce::Array<juce::File> nestedLibs;
        destDir.findChildFiles(nestedLibs, juce::File::findFiles, true, "*.dslibrary");
        for (const auto& lib : nestedLibs)
        {
            if (lib.getFileName().startsWith("._") || lib.getFullPathName().contains("__MACOSX"))
                continue;
            juce::ZipFile innerZip(lib);
            for (int i = 0; i < innerZip.getNumEntries(); ++i)
                innerZip.uncompressEntry(i, destDir, true);
        }
        return true;
    }

    if (is7zMagic || is7zExt || isTarExt)
    {
        auto runExtractCmd = [](const juce::StringArray& args) -> bool {
            juce::ChildProcess proc;
            if (!proc.start(args))
                return false;
            if (!proc.waitForProcessToFinish(120000))
            {
                proc.kill();
                return false;
            }
            return proc.getExitCode() == 0;
        };

        const juce::String archivePath = archiveFile.getFullPathName();
        const juce::String destPath = destDir.getFullPathName();

        // Try native bsdtar/tar first (built-in on macOS & Windows 11 with libarchive .7z support), then 7z/7zz
        auto makeCmd = [](std::initializer_list<juce::String> parts) {
            juce::StringArray arr;
            for (const auto& p : parts)
                arr.add(p);
            return arr;
        };

        std::vector<juce::StringArray> attempts = {
            makeCmd({ "tar", "-xf", archivePath, "-C", destPath }),
            makeCmd({ "bsdtar", "-xf", archivePath, "-C", destPath }),
            makeCmd({ "7z", "x", "-y", "-o" + destPath, archivePath }),
            makeCmd({ "7zz", "x", "-y", "-o" + destPath, archivePath })
        };

        for (const auto& cmd : attempts)
        {
            if (runExtractCmd(cmd))
            {
                juce::Array<juce::File> extracted;
                destDir.findChildFiles(extracted, juce::File::findFiles, true);
                if (!extracted.isEmpty())
                    return true;
            }
        }

        outError = "Could not extract .7z / archive file. Ensure 'tar' (libarchive) or '7z' is available on your system.";
        return false;
    }

    outError = "Unsupported archive format: " + archiveFile.getFileExtension();
    return false;
}

bool SampleMapComponent::parseSampleMapFromDirectory(const juce::File& dir,
                                                     const juce::String& preferredName,
                                                     SampleMapState& outState,
                                                     juce::String& outSummary,
                                                     juce::String& outError)
{
    if (!dir.isDirectory())
    {
        outError = "Library directory does not exist.";
        return false;
    }

    auto isJunkEntry = [](const juce::File& f) {
        const auto fn = f.getFileName();
        return fn.startsWith("._") || fn.startsWith(".") || f.getFullPathName().contains("__MACOSX");
    };

    // 1. DecentSampler .dspreset files (supports multi-preset DS bundles)
    const auto dsPresets = DecentSamplerFormat::discoverBundlePresets({}, dir);
    if (!dsPresets.isEmpty())
    {
        juce::File chosenDs = dsPresets.getFirst();
        if (preferredName.isNotEmpty())
        {
            for (const auto& dp : dsPresets)
            {
                if (dp.getFileNameWithoutExtension().equalsIgnoreCase(preferredName))
                {
                    chosenDs = dp;
                    break;
                }
            }
        }

        if (DecentSamplerFormat::parseFile(chosenDs, outState, outError))
        {
            if (dsPresets.size() > 1)
            {
                outState.instrument.bundledPresetPaths.clear();
                outState.instrument.activeBundledPresetIndex = 0;
                for (int i = 0; i < dsPresets.size(); ++i)
                {
                    outState.instrument.bundledPresetPaths.add(dsPresets[i].getFullPathName());
                    if (dsPresets[i] == chosenDs)
                        outState.instrument.activeBundledPresetIndex = i;
                }
            }
            outSummary = chosenDs.getFileName() + " (" + juce::String(outState.zones.size()) + " zones)";
            return true;
        }
    }

    // 2. OWMB .owmap / .samplemap / .sfz / .exs / .sf2 / .adv / .xpm / .multisample / .sbpack / .sbp / SampleMap XML
    juce::Array<juce::File> candidateFiles;
    dir.findChildFiles(candidateFiles, juce::File::findFiles, true,
                       "*.owmap;*.samplemap;*.sfz;*.exs;*.sf2;*.adv;*.adg;*.xpm;*.multisample;*.sbpack;*.sbp;*.sbset;*.xml");

    juce::Array<juce::File> sfzPresets;
    juce::Array<juce::File> exsPresets;
    juce::Array<juce::File> otherPresets;
    juce::File chosenFile;

    for (const auto& cf : candidateFiles)
    {
        if (isJunkEntry(cf) || cf.getFileName().equalsIgnoreCase("DSInfo.xml"))
            continue;

        if (cf.hasFileExtension("sfz"))
            sfzPresets.add(cf);
        else if (cf.hasFileExtension("exs"))
            exsPresets.add(cf);
        else if (cf.hasFileExtension("sf2;adv;adg;xpm;multisample;sbpack;sbp;sbset"))
            otherPresets.add(cf);

        if (cf.hasFileExtension("owmap") || cf.hasFileExtension("samplemap") || cf.getFileName().equalsIgnoreCase("SampleMap.xml"))
        {
            chosenFile = cf;
            break;
        }
    }

    auto sortNatural = [](juce::Array<juce::File>& arr) {
        std::sort(arr.begin(), arr.end(), [](const juce::File& a, const juce::File& b) {
            return a.getFileNameWithoutExtension().compareNatural(b.getFileNameWithoutExtension()) < 0;
        });
    };
    sortNatural(sfzPresets);
    sortNatural(exsPresets);
    sortNatural(otherPresets);

    if (chosenFile == juce::File() && !sfzPresets.isEmpty())
        chosenFile = sfzPresets.getFirst();
    if (chosenFile == juce::File() && !exsPresets.isEmpty())
        chosenFile = exsPresets.getFirst();
    if (chosenFile == juce::File() && !otherPresets.isEmpty())
        chosenFile = otherPresets.getFirst();

    if (chosenFile == juce::File())
    {
        for (const auto& cf : candidateFiles)
        {
            if (isJunkEntry(cf) || cf.getFileName().equalsIgnoreCase("DSInfo.xml"))
                continue;
            const auto content = cf.loadFileAsString();
            if (content.containsIgnoreCase("<SampleMap") || content.containsIgnoreCase("<DecentSampler"))
            {
                chosenFile = cf;
                break;
            }
        }
    }

    if (chosenFile.existsAsFile())
    {
        if (parseSampleMapFromFile(chosenFile, outState, outError))
        {
            auto attachBundled = [&](const juce::Array<juce::File>& list) {
                if (list.size() <= 1)
                    return;
                outState.instrument.bundledPresetPaths.clear();
                outState.instrument.activeBundledPresetIndex = 0;
                for (int i = 0; i < list.size(); ++i)
                {
                    outState.instrument.bundledPresetPaths.add(list[i].getFullPathName());
                    if (list[i] == chosenFile)
                        outState.instrument.activeBundledPresetIndex = i;
                }
            };
            if (chosenFile.hasFileExtension("sfz"))
                attachBundled(sfzPresets);
            else if (chosenFile.hasFileExtension("exs"))
                attachBundled(exsPresets);
            else if (chosenFile.hasFileExtension("sf2;adv;adg;xpm;multisample;sbpack;sbp;sbset"))
                attachBundled(otherPresets);
            outSummary = chosenFile.getFileName() + " (" + juce::String(outState.zones.size()) + " zones)";
            return true;
        }
    }

    // 3. Fallback: Raw audio files -> first check if any misnamed .wav is actually a SoundFont 2 (RIFF/sfbk)
    juce::Array<juce::File> rawAudio;
    dir.findChildFiles(rawAudio, juce::File::findFiles, true, "*.wav;*.flac;*.aif;*.aiff;*.mp3;*.ogg;*.m4a;*.caf");

    for (const auto& f : rawAudio)
    {
        if (isJunkEntry(f) || !f.hasFileExtension("wav"))
            continue;
        unsigned char hdr[16] = {};
        int n = 0;
        {
            juce::FileInputStream fin(f);
            if (fin.openedOk())
                n = fin.read(hdr, sizeof(hdr));
        }
        if (n >= 12
            && hdr[0] == 'R' && hdr[1] == 'I' && hdr[2] == 'F' && hdr[3] == 'F'
            && hdr[8] == 's' && hdr[9] == 'f' && hdr[10] == 'b' && hdr[11] == 'k')
        {
            juce::File sf2File = f.withFileExtension(".sf2");
            if (!sf2File.existsAsFile())
                f.moveFileTo(sf2File);
            const juce::File targetSf2 = sf2File.existsAsFile() ? sf2File : f;
            if (parseSampleMapFromFile(targetSf2, outState, outError))
            {
                outSummary = targetSf2.getFileName() + " (" + juce::String(outState.zones.size()) + " zones)";
                return true;
            }
        }
    }

    juce::Array<juce::File> audioFiles;
    for (const auto& f : rawAudio)
    {
        if (!isJunkEntry(f))
            audioFiles.add(f);
    }

    if (audioFiles.isEmpty())
    {
        outError = "No instrument preset (.sfz, .sf2, .exs, .adv, .xpm, .multisample, .sbpack, .sbp, .owmap, .dspreset) or audio samples found in library.";
        return false;
    }

    std::sort(audioFiles.begin(), audioFiles.end(), [](const juce::File& a, const juce::File& b) {
        return a.getFileName().compareNatural(b.getFileName()) < 0;
    });

    auto tryDetectPitchNote = [](const juce::String& fileName) -> int {
        try
        {
            std::string name = fileName.toStdString();
            std::regex noteRegex("(?:^|[^A-Za-z])([A-Ga-g])(#|b|s)?(-?[0-8])(?:$|[^0-9A-Za-z])");
            std::smatch match;
            if (std::regex_search(name, match, noteRegex))
            {
                char noteChar = static_cast<char>(std::toupper(static_cast<unsigned char>(match[1].str()[0])));
                int baseNote = 0;
                switch (noteChar)
                {
                    case 'C': baseNote = 0; break;
                    case 'D': baseNote = 2; break;
                    case 'E': baseNote = 4; break;
                    case 'F': baseNote = 5; break;
                    case 'G': baseNote = 7; break;
                    case 'A': baseNote = 9; break;
                    case 'B': baseNote = 11; break;
                }
                const std::string acc = match[2].str();
                if (acc == "#" || acc == "s") baseNote += 1;
                else if (acc == "b") baseNote -= 1;

                int octave = std::stoi(match[3].str());
                int midiNote = (octave + 1) * 12 + baseNote;
                if (midiNote >= 0 && midiNote <= 127)
                    return midiNote;
            }
        }
        catch (...) {}
        return -1;
    };

    struct ParsedRawSample
    {
        juce::File file;
        int detectedNote { -1 };
        bool hasLoopPoints { false };
        double loopInRatio { 0.0 };
        double loopOutRatio { 1.0 };
        double loopCrossfadeMs { 0.0 };
    };

    std::set<int> detectedNotes;
    int pitchedCount = 0;
    std::vector<ParsedRawSample> parsedFiles;
    parsedFiles.reserve(static_cast<size_t>(audioFiles.size()));

    for (const auto& af : audioFiles)
    {
        ParsedRawSample entry;
        entry.file = af;
        int note = tryDetectPitchNote(af.getFileNameWithoutExtension());

        // Inspect embedded WAV/AIFF/media metadata; only apply loop points if they genuinely exist in the file
        double metaLoopIn = 0.0, metaLoopOut = 1.0, metaLoopXfadeMs = 0.0;
        bool metaHasLoopPts = false;
        int metaRoot = -1;
        if (AudioEngine::extractMetadataLoopAndRoot(af, nullptr, metaLoopIn, metaLoopOut, metaLoopXfadeMs, metaHasLoopPts, metaRoot))
        {
            if (note < 0 && metaRoot >= 0 && metaRoot <= 127)
                note = metaRoot;
            if (metaHasLoopPts)
            {
                entry.hasLoopPoints = true;
                entry.loopInRatio = metaLoopIn;
                entry.loopOutRatio = metaLoopOut;
                entry.loopCrossfadeMs = metaLoopXfadeMs;
            }
        }

        entry.detectedNote = note;
        if (note >= 0)
        {
            ++pitchedCount;
            detectedNotes.insert(note);
        }
        parsedFiles.push_back(std::move(entry));
    }

    outState = SampleMapState{};
    outState.pitchTrackingEnabled = true;
    outState.oneShotEnabled = false;
    outState.loopingEnabled = false;

    const bool usePitchMapping = (pitchedCount > 0 && detectedNotes.size() >= 2 && pitchedCount * 2 >= audioFiles.size());

    if (usePitchMapping)
    {
        for (const auto& entry : parsedFiles)
        {
            SampleMapZoneState z;
            z.filePath = entry.file.getFullPathName();
            z.sampleName = entry.file.getFileName();
            z.rootNote = (entry.detectedNote >= 0) ? entry.detectedNote : 60;
            z.keyLow = z.rootNote;
            z.keyHigh = z.rootNote;
            z.velLow = 0;
            z.velHigh = 127;
            z.roundRobinIndex = juce::jlimit(1, 8, parseRoundRobinFromFilename(entry.file.getFileNameWithoutExtension()));
            if (entry.hasLoopPoints)
            {
                z.loopInRatio = entry.loopInRatio;
                z.loopOutRatio = entry.loopOutRatio;
                z.loopCrossfadeMs = entry.loopCrossfadeMs;
                z.loopMarkersSet = true;
                z.isLooping = true;
            }
            outState.zones.push_back(std::move(z));
        }

        std::sort(outState.zones.begin(), outState.zones.end(), [](const SampleMapZoneState& a, const SampleMapZoneState& b) {
            if (a.rootNote != b.rootNote) return a.rootNote < b.rootNote;
            return a.roundRobinIndex < b.roundRobinIndex;
        });

        // Compute unique sorted root notes so RR layers on the same pitch share the same key span
        std::vector<int> uniqueRoots(detectedNotes.begin(), detectedNotes.end());
        if (std::find(uniqueRoots.begin(), uniqueRoots.end(), 60) == uniqueRoots.end())
        {
            for (const auto& z : outState.zones)
                if (z.rootNote == 60) { uniqueRoots.push_back(60); std::sort(uniqueRoots.begin(), uniqueRoots.end()); break; }
        }

        for (auto& z : outState.zones)
        {
            auto it = std::find(uniqueRoots.begin(), uniqueRoots.end(), z.rootNote);
            int idx = (it != uniqueRoots.end()) ? static_cast<int>(std::distance(uniqueRoots.begin(), it)) : 0;
            int prevRoot = (idx > 0) ? uniqueRoots[static_cast<size_t>(idx - 1)] : 0;
            int nextRoot = (idx + 1 < static_cast<int>(uniqueRoots.size())) ? uniqueRoots[static_cast<size_t>(idx + 1)] : 127;

            z.keyLow = (idx == 0) ? 0 : (z.rootNote + prevRoot) / 2;
            z.keyHigh = (idx == static_cast<int>(uniqueRoots.size()) - 1) ? 127 : (z.rootNote + nextRoot) / 2 - 1;
            z.keyHigh = juce::jmax(z.keyLow, z.keyHigh);
        }

        outSummary = juce::String(outState.zones.size()) + " pitched samples auto-mapped";
    }
    else
    {
        int currentKey = (parsedFiles.size() == 1) ? 60 : 36; // Single sample across full range, multi-sample chromatic from C2
        for (const auto& entry : parsedFiles)
        {
            SampleMapZoneState z;
            z.filePath = entry.file.getFullPathName();
            z.sampleName = entry.file.getFileName();
            z.rootNote = currentKey;
            z.keyLow = (parsedFiles.size() == 1) ? 0 : currentKey;
            z.keyHigh = (parsedFiles.size() == 1) ? 127 : currentKey;
            z.velLow = 0;
            z.velHigh = 127;
            z.roundRobinIndex = 1;
            if (entry.hasLoopPoints)
            {
                z.loopInRatio = entry.loopInRatio;
                z.loopOutRatio = entry.loopOutRatio;
                z.loopCrossfadeMs = entry.loopCrossfadeMs;
                z.loopMarkersSet = true;
                z.isLooping = true;
            }
            outState.zones.push_back(std::move(z));
            currentKey = juce::jmin(127, currentKey + 1);
        }

        outSummary = juce::String(outState.zones.size()) + " samples mapped chromatically";
    }

    return true;
}

bool SampleMapComponent::loadSampleMapState(const SampleMapState& parsedState)
{
    if (parsedState.hasPresetRackEffects)
    {
        applyPresetRackEffectsToEngine(parsedState, audioEngine);
    }

    setState(parsedState);

    // If an imported preset carries a custom DecentSampler UI / filmstrips / background, present Instrument View immediately!
    const bool hasDsCustomUi = (parsedState.instrument.dsCanvasWidth >= 200)
                            || !parsedState.instrument.decorImages.empty()
                            || (!parsedState.instrument.knobs.empty() && parsedState.instrument.backgroundImagePath.isNotEmpty());
    if (hasDsCustomUi && !instrumentModeActive)
    {
        instrumentModeActive = true;
        instrumentModeButton.setToggleState(true, juce::dontSendNotification);
        instrumentView.setVisible(true);
        resized();
        repaint();
    }

    if (parsedState.hasPresetRackEffects && onPresetRackEffectsApplied)
        onPresetRackEffectsApplied();

    if (onStateChanged)
        onStateChanged();
    return true;
}

bool SampleMapComponent::loadSampleMapFile(const juce::File& file)
{
    SampleMapState parsedState;
    juce::String parseErr;
    if (!parseSampleMapFromFile(file, parsedState, parseErr))
    {
        if (file.hasFileExtension("sfz;sf2;exs;adv;adg;xpm;multisample;sbpack;sbp;sbset;dspreset;dslibrary"))
        {
            juce::AlertWindow::showMessageBoxAsync(
                juce::AlertWindow::WarningIcon,
                "Instrument Import Failed",
                parseErr.isNotEmpty() ? parseErr : "Could not parse instrument preset file.");
        }
        return false;
    }

    return loadSampleMapState(parsedState);
}

bool SampleMapComponent::loadExtractedDirectoryIntoSampler(const juce::File& dir,
                                                             const juce::String& preferredName,
                                                             juce::String& outSummary,
                                                             juce::String& outError)
{
    SampleMapState parsedState;
    if (!parseSampleMapFromDirectory(dir, preferredName, parsedState, outSummary, outError))
        return false;

    return loadSampleMapState(parsedState);
}

void SampleMapComponent::exportSampleMapToZip()
{
    if (zones.empty())
    {
        juce::AlertWindow::showMessageBoxAsync(
            juce::AlertWindow::WarningIcon,
            "Export Sample Map",
            "There are no sample zones mapped to export. Please map or slice some samples first.");
        return;
    }

    juce::String defaultBundleName = "MySampleMapBundle.zip";
    if (!zones.empty() && zones[0].sampleName.isNotEmpty())
    {
        auto base = juce::File::createLegalFileName(juce::File(zones[0].sampleName).getFileNameWithoutExtension());
        if (base.isNotEmpty())
            defaultBundleName = base + "_Bundle.zip";
    }

    auto chooser = std::make_shared<juce::FileChooser>(
        "Export Sample Map Bundle (.zip)",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(defaultBundleName),
        "*.zip");

    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this, chooser](const juce::FileChooser& fc) {
        auto targetZip = fc.getResult();
        if (targetZip == juce::File())
            return;

        if (!targetZip.hasFileExtension("zip"))
            targetZip = targetZip.withFileExtension("zip");

        auto capturedZones = this->zones;
        auto capturedState = getState();
        AudioEngine* enginePtr = &this->audioEngine;
        juce::Component::SafePointer<SampleMapComponent> safeThis(this);

        juce::Thread::launch([safeThis, enginePtr, targetZip, capturedZones, capturedState]() mutable {
            juce::File tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                     .getChildFile("OWMB_ZipExport_" + juce::String(juce::Time::currentTimeMillis()));
            tempDir.createDirectory();
            juce::File samplesDir = tempDir.getChildFile("Samples");
            samplesDir.createDirectory();

            SampleMapState exportState = capturedState;
            exportState.zones.clear();
            std::vector<DecentSamplerFormat::ResolvedZoneAsset> dsResolvedAssets;

            std::set<juce::String> usedNames;

            for (size_t i = 0; i < capturedZones.size(); ++i)
            {
                const auto& z = capturedZones[i];
                const SampleMapZoneState origZoneState = (i < capturedState.zones.size())
                    ? capturedState.zones[i]
                    : SampleMapZoneState{};

                juce::String rawName = juce::File(z.filePath).getFileName();
                if (rawName.isEmpty())
                    rawName = z.sampleName;
                if (rawName.isEmpty())
                    rawName = "Zone_" + juce::String(i + 1);

                if (!rawName.endsWithIgnoreCase(".wav"))
                {
                    rawName = juce::File(rawName).getFileNameWithoutExtension() + ".wav";
                }
                rawName = juce::File::createLegalFileName(rawName);

                juce::String uniqueName = rawName;
                int dup = 1;
                while (usedNames.count(uniqueName.toLowerCase()) > 0)
                {
                    uniqueName = juce::File(rawName).getFileNameWithoutExtension() + "_" + juce::String(++dup) + ".wav";
                }
                usedNames.insert(uniqueName.toLowerCase());

                juce::File targetWav = samplesDir.getChildFile(uniqueName);

                // Retrieve audio data (from engine cache, disk file, or loaded master buffer)
                juce::AudioBuffer<float> zoneBuffer;
                double sampleRate = 44100.0;
                juce::int64 exportedFrames = 0;
                bool gotBuffer = enginePtr->getCachedSampleCopy(z.filePath, zoneBuffer, sampleRate);

                if (!gotBuffer)
                {
                    juce::File srcFile(z.filePath);
                    if (srcFile.existsAsFile())
                    {
                        std::unique_ptr<juce::AudioFormatReader> reader(enginePtr->getFormatManager().createReaderFor(srcFile));
                        if (reader != nullptr && reader->lengthInSamples > 0 && reader->numChannels > 0)
                        {
                            sampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
                            zoneBuffer.setSize(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
                            reader->read(&zoneBuffer, 0, static_cast<int>(reader->lengthInSamples), 0, true, true);
                            gotBuffer = true;
                        }
                    }
                }

                if (!gotBuffer && enginePtr->getCurrentFile().getFullPathName() == z.filePath)
                {
                    gotBuffer = enginePtr->getAudioBufferCopy(zoneBuffer, sampleRate);
                }

                if (gotBuffer && zoneBuffer.getNumSamples() > 0)
                {
                    exportedFrames = zoneBuffer.getNumSamples();
                    targetWav.deleteFile();
                    auto* outStream = targetWav.createOutputStream().release();
                    if (outStream != nullptr)
                    {
                        juce::WavAudioFormat wavFormat;
                        std::unique_ptr<juce::AudioFormatWriter> writer(wavFormat.createWriterFor(outStream, sampleRate, zoneBuffer.getNumChannels(), 24, {}, 0));
                        if (writer != nullptr)
                        {
                            writer->writeFromAudioSampleBuffer(zoneBuffer, 0, zoneBuffer.getNumSamples());
                        }
                    }
                }
                else if (juce::File(z.filePath).existsAsFile())
                {
                    juce::File srcF(z.filePath);
                    if (std::unique_ptr<juce::AudioFormatReader> r = std::unique_ptr<juce::AudioFormatReader>(enginePtr->getFormatManager().createReaderFor(srcF)))
                    {
                        exportedFrames = r->lengthInSamples;
                        sampleRate = (r->sampleRate > 0.0) ? r->sampleRate : 44100.0;
                    }
                    srcF.copyFileTo(targetWav);
                }

                SampleMapZoneState zoneState = origZoneState;
                zoneState.filePath = "Samples/" + uniqueName;
                zoneState.sampleName = uniqueName;
                zoneState.rootNote = z.rootNote;
                zoneState.keyLow = z.keyLow;
                zoneState.keyHigh = z.keyHigh;
                zoneState.velLow = z.velLow;
                zoneState.velHigh = z.velHigh;
                zoneState.roundRobinIndex = z.roundRobinIndex;
                zoneState.fineTuneCents = z.fineTuneCents;
                zoneState.gainDb = z.gainDb;
                zoneState.attackMs = z.attackMs;
                zoneState.decayMs = z.decayMs;
                zoneState.sustainLevel = z.sustainLevel;
                zoneState.releaseMs = z.releaseMs;
                exportState.zones.push_back(zoneState);

                DecentSamplerFormat::ResolvedZoneAsset dsAsset;
                dsAsset.zone = zoneState;
                dsAsset.relativeSamplePath = "Samples/" + uniqueName;
                dsAsset.totalFrames = exportedFrames;
                dsAsset.sampleRate = sampleRate;
                dsResolvedAssets.push_back(std::move(dsAsset));
            }

            juce::File xmlFile = tempDir.getChildFile("SampleMap.xml");
            exportState.saveToFile(xmlFile);

            // Also create a named xml AND a ready-to-load DecentSampler .dspreset inside the universal bundle!
            juce::String bundleBase = targetZip.getFileNameWithoutExtension();
            if (bundleBase != "SampleMap")
            {
                juce::File namedXml = tempDir.getChildFile(bundleBase + ".xml");
                exportState.saveToFile(namedXml);
            }
            juce::File dspresetFile = tempDir.getChildFile(bundleBase + ".dspreset");
            if (auto dsXml = DecentSamplerFormat::buildPresetXml(exportState, dsResolvedAssets, bundleBase))
                dsXml->writeTo(dspresetFile);

            // Build the zip archive
            juce::ZipFile::Builder zipBuilder;
            zipBuilder.addFile(xmlFile, 9, "SampleMap.xml");
            if (bundleBase != "SampleMap")
            {
                juce::File namedXml = tempDir.getChildFile(bundleBase + ".xml");
                if (namedXml.existsAsFile())
                    zipBuilder.addFile(namedXml, 9, bundleBase + ".xml");
            }
            if (dspresetFile.existsAsFile())
                zipBuilder.addFile(dspresetFile, 9, bundleBase + ".dspreset");

            juce::Array<juce::File> sampleFiles;
            samplesDir.findChildFiles(sampleFiles, juce::File::findFiles, false);
            for (const auto& sf : sampleFiles)
            {
                zipBuilder.addFile(sf, 9, "Samples/" + sf.getFileName());
            }

            targetZip.deleteFile();
            bool success = false;
            auto* zipOut = targetZip.createOutputStream().release();
            if (zipOut != nullptr)
            {
                success = zipBuilder.writeToStream(*zipOut, nullptr);
                delete zipOut;
            }

            tempDir.deleteRecursively();

            int numExported = static_cast<int>(capturedZones.size());
            juce::MessageManager::callAsync([safeThis, success, targetZip, numExported] {
                if (success && targetZip.existsAsFile())
                {
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::InfoIcon,
                        "Export Successful",
                        "Successfully exported " + juce::String(numExported) + " sample zone(s) and map definition to:\n" + targetZip.getFullPathName());
                }
                else
                {
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::WarningIcon,
                        "Export Failed",
                        "Failed to write zip archive to:\n" + targetZip.getFullPathName());
                }
            });
        });
    });
}

// ─────────────────────────────────────────────────────────
//  Paint
// ─────────────────────────────────────────────────────────
void SampleMapComponent::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark);

    if (!rackSlotsSummary.empty() && !instanceBannerBounds.isEmpty() && activeRackSlotIndex >= 0)
    {
        auto b = instanceBannerBounds.toFloat();
        g.setColour(OpenWavLookAndFeel::bgCard);
        g.fillRoundedRectangle(b, 6.0f);
        g.setColour(activeRackSlotAccent.withAlpha(0.55f));
        g.drawRoundedRectangle(b, 6.0f, 1.0f);

        // Left colored accent bar & dot
        g.setColour(activeRackSlotAccent);
        g.fillRoundedRectangle(b.getX(), b.getY(), 4.0f, b.getHeight(), 2.0f);
        g.fillEllipse(b.getX() + 12.0f, b.getCentreY() - 4.0f, 8.0f, 8.0f);

        auto textArea = instanceBannerBounds;
        textArea.removeFromLeft(28);
        if (instanceSwitcherBox.isVisible())
            textArea.setRight(instanceSwitcherBox.getX() - 10);

        g.setColour(juce::Colours::white);
        g.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, true));
        const juce::String headerText = "SAMPLER #" + juce::String(activeRackSlotIndex + 1) + ": "
                                      + (activeRackSlotName.isNotEmpty() ? activeRackSlotName : ("Sampler " + juce::String(activeRackSlotIndex + 1)))
                                      + "   |   Isolated Instance (edits apply only to this sampler)";
        g.drawText(headerText, textArea, juce::Justification::centredLeft, true);
    }

    OpenWavLookAndFeel::drawButtonGroup(g, { &addSampleButton, &lorisResynthButton, &deleteSelectedButton });
    OpenWavLookAndFeel::drawButtonGroup(g, { &autoMapPitchButton, &autoMapChromaticButton, &autoMapVelButton, &autoMapRRButton });
    OpenWavLookAndFeel::drawButtonGroup(g, { &clearMapButton, &saveMapButton, &loadMapButton, &urlImportButton, &exportZipButton });
    OpenWavLookAndFeel::drawButtonGroup(g, { &roundRobinButton, &pitchTrackButton, &oneShotButton, &loopButton, &randomLoopButton });
    OpenWavLookAndFeel::drawButtonGroup(g, { &openFxRackButton, &instrumentModeButton, &autoSampleButton, &aiKitButton });
    OpenWavLookAndFeel::drawButtonGroup(g, { &velCurveButton, &midiChannelButton });

    auto keybedArea = getKeybedBounds();
    paintKeybed(g, keybedArea);

    if (instrumentModeActive)
        return;

    auto gridArea = getGridBounds();
    auto inspectorArea = getInspectorBounds();

    paintZoneGrid(g, gridArea);

    // Inspector card background
    g.setColour(OpenWavLookAndFeel::bgCard);
    g.fillRoundedRectangle(inspectorArea, 8.0f);
    g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.4f));
    g.drawRoundedRectangle(inspectorArea, 8.0f, 1.0f);

    OpenWavLookAndFeel::drawButtonGroup(g, { &inspectorTabZonesBtn, &inspectorTabVelBtn });
    OpenWavLookAndFeel::drawButtonGroup(g, { &velLinBtn, &velSoftBtn, &velHardBtn, &velSCurveBtn, &velFixedBtn });
}

void SampleMapComponent::paintOverChildren(juce::Graphics& g)
{
    if (isDragOver)
        OpenWavLookAndFeel::drawDropOverlay(g, getLocalBounds(), "Drop audio or map file to add to Sample Map");
}

void SampleMapComponent::paintZoneGrid(juce::Graphics& g, juce::Rectangle<float> area) const
{
    const int cacheW = std::max(1, juce::roundToInt(area.getWidth()));
    const int cacheH = std::max(1, juce::roundToInt(area.getHeight()));
    const float physScale = juce::jlimit(1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int curFilterId = zoneFilterBox.getSelectedId();

    auto packStackKey = [](const SampleMapZone& z) -> uint32_t {
        return (static_cast<uint32_t>(z.keyLow & 0x7F) << 21)
             | (static_cast<uint32_t>(z.keyHigh & 0x7F) << 14)
             | (static_cast<uint32_t>(z.velLow & 0x7F) << 7)
             | static_cast<uint32_t>(z.velHigh & 0x7F);
    };

    struct StackInfo { int count = 0; int topIndex = -1; };
    std::unordered_map<uint32_t, StackInfo> stackMap;
    stackMap.reserve(zones.size());
    for (size_t i = 0; i < zones.size(); ++i)
    {
        const auto& z = zones[i];
        if (!isZoneVisibleInGrid(z))
            continue;
        auto& info = stackMap[packStackKey(z)];
        info.count++;
        if (isZoneSelected(static_cast<int>(i)) || !isZoneSelected(info.topIndex))
            info.topIndex = static_cast<int>(i);
    }

    const juce::Rectangle<float> localArea(0.0f, 0.0f, area.getWidth(), area.getHeight());
    const juce::Rectangle<float> localInner = localArea.reduced(2.0f);
    const juce::Font gridFont(juce::FontOptions(9.0f));
    const juce::Font zoneFont(juce::FontOptions(10.0f).withStyle("Bold"));

    if (zoneGridCacheDirty || cachedZoneGridImage.isNull()
        || cachedGridW != cacheW || cachedGridH != cacheH
        || std::abs(cachedGridScale - physScale) > 0.01f
        || cachedZoneFilterId != curFilterId)
    {
        const int imgW = std::max(1, juce::roundToInt(static_cast<float>(cacheW) * physScale));
        const int imgH = std::max(1, juce::roundToInt(static_cast<float>(cacheH) * physScale));
        cachedZoneGridImage = juce::Image(juce::Image::ARGB, imgW, imgH, true);
        cachedGridW = cacheW;
        cachedGridH = cacheH;
        cachedGridScale = physScale;
        cachedZoneFilterId = curFilterId;
        zoneGridCacheDirty = false;

        juce::Graphics cg(cachedZoneGridImage);
        cg.addTransform(juce::AffineTransform::scale(physScale));

        // Background card
        cg.setColour(OpenWavLookAndFeel::bgCard);
        cg.fillRoundedRectangle(localArea, 8.0f);
        cg.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.4f));
        cg.drawRoundedRectangle(localArea, 8.0f, 1.0f);

        // Grid octaves (every 12 notes)
        cg.setFont(gridFont);
        cg.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.15f));
        for (int note = 0; note <= 128; note += 12)
        {
            float x = xForNoteNumber(note, localInner);
            cg.drawVerticalLine(static_cast<int>(x), localInner.getY(), localInner.getBottom());
            cg.setColour(OpenWavLookAndFeel::textSecondary.withAlpha(0.5f));
            cg.drawText("C" + juce::String((note / 12) - 1), x + 2.0f, localInner.getY() + 2.0f, 30.0f, 12.0f, juce::Justification::left);
            cg.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.15f));
        }

        // Velocity grid lines and labels (0, 32, 64, 96, 127)
        for (int vel : { 32, 64, 96 })
        {
            float y = yForVelocity(vel, localInner);
            cg.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.2f));
            cg.drawHorizontalLine(static_cast<int>(y), localInner.getX(), localInner.getRight());
            cg.setColour(OpenWavLookAndFeel::textSecondary.withAlpha(0.45f));
            cg.drawText("v" + juce::String(vel), localInner.getRight() - 24.0f, y - 10.0f, 22.0f, 10.0f, juce::Justification::right);
        }

        cg.setFont(zoneFont);
        for (size_t i = 0; i < zones.size(); ++i)
        {
            const auto& z = zones[i];
            if (!isZoneVisibleInGrid(z))
                continue;

            const float x1 = xForNoteNumber(z.keyLow, localInner);
            const float x2 = xForNoteNumber(z.keyHigh + 1, localInner);
            const float y1 = yForVelocity(z.velHigh, localInner);
            const float y2 = yForVelocity(z.velLow, localInner);
            const juce::Rectangle<float> zRect(x1, y1, std::max(6.0f, x2 - x1), std::max(6.0f, y2 - y1));

            const auto& stack = stackMap[packStackKey(z)];
            const bool isTopOfStack = (stack.topIndex == static_cast<int>(i));

            const float hueShift = (z.roundRobinIndex > 1) ? (0.07f * (z.roundRobinIndex - 1)) : 0.0f;
            const juce::Colour baseAccent = z.isReleaseTrigger
                ? juce::Colour(255, 165, 50).withRotatedHue(hueShift * 0.5f)
                : OpenWavLookAndFeel::accentCyan.withRotatedHue(hueShift);
            const juce::Colour zoneCol = baseAccent.withAlpha(0.65f);

            if (isTopOfStack || stack.count == 1)
            {
                cg.setColour(zoneCol.withAlpha(0.16f));
                cg.fillRoundedRectangle(zRect, 4.0f);
            }

            cg.setColour(zoneCol);
            cg.drawRoundedRectangle(zRect, 4.0f, 1.0f);

            if (isTopOfStack || stack.count == 1)
            {
                const float rx = xForNoteNumber(z.rootNote, localInner) + (xForNoteNumber(z.rootNote + 1, localInner) - xForNoteNumber(z.rootNote, localInner)) * 0.5f;
                if (rx >= zRect.getX() && rx <= zRect.getRight())
                {
                    cg.setColour(OpenWavLookAndFeel::favoriteRed.withAlpha(0.8f));
                    cg.drawLine(rx, zRect.getY(), rx, zRect.getBottom(), 1.5f);
                }

                if (zRect.getWidth() >= 18.0f && zRect.getHeight() >= 12.0f)
                {
                    cg.setColour(OpenWavLookAndFeel::textPrimary);
                    juce::String labelText = z.isReleaseTrigger ? ("[REL] " + z.sampleName) : z.sampleName;
                    juce::String tag;
                    if (stack.count > 1)
                        tag += "RR" + juce::String(z.roundRobinIndex) + "/" + juce::String(stack.count);
                    else if (z.roundRobinIndex > 1)
                        tag += "RR" + juce::String(z.roundRobinIndex);
                    if (z.velLow > 0 || z.velHigh < 127)
                    {
                        if (tag.isNotEmpty()) tag += " ";
                        tag += "v:" + juce::String(z.velLow) + "-" + juce::String(z.velHigh);
                    }
                    if (tag.isNotEmpty() && zRect.getHeight() > 24.0f)
                        labelText += " [" + tag + "]";

                    cg.drawText(labelText, zRect.reduced(4.0f, 2.0f), juce::Justification::centred, true);
                }
            }
        }
    }

    // Blit cached grid + unselected zones in one fast draw
    g.drawImage(cachedZoneGridImage,
                area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                0, 0, cachedZoneGridImage.getWidth(), cachedZoneGridImage.getHeight());

    auto inner = area.reduced(2.0f);

    // Draw only selected zones on top (usually 0-8 zones)
    if (!selectedZoneIndices.empty())
    {
        g.setFont(zoneFont);
        for (int selIdx : selectedZoneIndices)
        {
            if (selIdx < 0 || selIdx >= static_cast<int>(zones.size()))
                continue;
            const auto& z = zones[static_cast<size_t>(selIdx)];
            if (!isZoneVisibleInGrid(z))
                continue;

            float x1 = xForNoteNumber(z.keyLow, inner);
            float x2 = xForNoteNumber(z.keyHigh + 1, inner);
            float y1 = yForVelocity(z.velHigh, inner);
            float y2 = yForVelocity(z.velLow, inner);
            juce::Rectangle<float> zRect(x1, y1, std::max(6.0f, x2 - x1), std::max(6.0f, y2 - y1));

            const auto& stack = stackMap[packStackKey(z)];
            float hueShift = (z.roundRobinIndex > 1) ? (0.07f * (z.roundRobinIndex - 1)) : 0.0f;
            juce::Colour baseAccent = z.isReleaseTrigger
                ? juce::Colour(255, 165, 50).withRotatedHue(hueShift * 0.5f)
                : OpenWavLookAndFeel::accentCyan.withRotatedHue(hueShift);

            g.setColour(baseAccent.withAlpha(0.28f));
            g.fillRoundedRectangle(zRect, 4.0f);
            g.setColour(baseAccent);
            g.drawRoundedRectangle(zRect, 4.0f, 2.0f);

            float rx = xForNoteNumber(z.rootNote, inner) + (xForNoteNumber(z.rootNote + 1, inner) - xForNoteNumber(z.rootNote, inner)) * 0.5f;
            if (rx >= zRect.getX() && rx <= zRect.getRight())
            {
                g.setColour(OpenWavLookAndFeel::favoriteRed.withAlpha(0.85f));
                g.drawLine(rx, zRect.getY(), rx, zRect.getBottom(), 1.5f);
            }

            g.setColour(OpenWavLookAndFeel::textPrimary);
            float handleSize = 8.0f;
            g.fillRect(juce::Rectangle<float>(zRect.getX() - 2.0f, zRect.getCentreY() - handleSize * 0.5f, 4.0f, handleSize));
            g.fillRect(juce::Rectangle<float>(zRect.getRight() - 2.0f, zRect.getCentreY() - handleSize * 0.5f, 4.0f, handleSize));
            g.fillRect(juce::Rectangle<float>(zRect.getCentreX() - handleSize * 0.5f, zRect.getY() - 2.0f, handleSize, 4.0f));
            g.fillRect(juce::Rectangle<float>(zRect.getCentreX() - handleSize * 0.5f, zRect.getBottom() - 2.0f, handleSize, 4.0f));

            if ((stack.topIndex == selIdx || stack.count == 1) && zRect.getWidth() >= 18.0f && zRect.getHeight() >= 12.0f)
            {
                juce::String labelText = z.isReleaseTrigger ? ("[REL] " + z.sampleName) : z.sampleName;
                juce::String tag;
                if (stack.count > 1)
                    tag += "RR" + juce::String(z.roundRobinIndex) + "/" + juce::String(stack.count);
                else if (z.roundRobinIndex > 1)
                    tag += "RR" + juce::String(z.roundRobinIndex);
                if (z.velLow > 0 || z.velHigh < 127)
                {
                    if (tag.isNotEmpty()) tag += " ";
                    tag += "v:" + juce::String(z.velLow) + "-" + juce::String(z.velHigh);
                }
                if (tag.isNotEmpty() && zRect.getHeight() > 24.0f)
                    labelText += " [" + tag + "]";

                g.drawText(labelText, zRect.reduced(4.0f, 2.0f), juce::Justification::centred, true);
            }
        }
    }

    // ── Velocity Recorded Hit Dots ──
    uint32_t nowTime = juce::Time::getMillisecondCounter();
    for (const auto& dot : recentHitDots)
    {
        if (dot.note < 0 || dot.note > 127) continue;

        bool isHeld = (activeNoteVelocities[static_cast<size_t>(dot.note)] >= 0);
        float alpha = 1.0f;
        if (!isHeld)
        {
            float ageMs = static_cast<float>(nowTime - dot.timestampMs);
            alpha = juce::jlimit(0.0f, 1.0f, 1.0f - (ageMs / 1200.0f));
        }

        if (alpha <= 0.01f) continue;

        float dotX = xForNoteNumber(dot.note, inner) + (xForNoteNumber(dot.note + 1, inner) - xForNoteNumber(dot.note, inner)) * 0.5f;
        float dotY = yForVelocity(dot.vel, inner);

        // Outer ambient glow
        g.setColour(juce::Colours::white.withAlpha(0.22f * alpha));
        g.fillEllipse(dotX - 9.0f, dotY - 9.0f, 18.0f, 18.0f);

        // Middle halo
        g.setColour(juce::Colours::white.withAlpha(0.55f * alpha));
        g.fillEllipse(dotX - 5.5f, dotY - 5.5f, 11.0f, 11.0f);

        // Core bright white dot
        g.setColour(juce::Colours::white.withAlpha(0.98f * alpha));
        g.fillEllipse(dotX - 3.0f, dotY - 3.0f, 6.0f, 6.0f);

        // Little velocity label badge beside dot
        g.setFont(juce::Font(juce::FontOptions(9.0f).withStyle("Bold")));
        g.setColour(juce::Colours::white.withAlpha(0.9f * alpha));
        g.drawText("v" + juce::String(dot.vel), dotX + 6.0f, dotY - 7.0f, 32.0f, 14.0f, juce::Justification::left);
    }

    // Rubber-band lasso selection box
    if (activeDragTarget == DragTarget::BoxSelect && !lassoRect.isEmpty())
    {
        g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.2f));
        g.fillRect(lassoRect);
        g.setColour(OpenWavLookAndFeel::accentCyan);
        g.drawRect(lassoRect, 1.5f);
    }
}

void SampleMapComponent::triggerKeybedNote(int note, float velocity, int velInt)
{
    if (note < 0 || note > 127)
        return;

    // Strictly match BOTH note AND velocity within mapped Note-On zones
    std::vector<int> matchingZoneIndices;
    for (size_t i = 0; i < zones.size(); ++i)
    {
        const auto& z = zones[i];
        if (!z.isReleaseTrigger && note >= z.keyLow && note <= z.keyHigh && velInt >= z.velLow && velInt <= z.velHigh && z.filePath.isNotEmpty())
        {
            matchingZoneIndices.push_back(static_cast<int>(i));
        }
    }

    const int effCh = (midiChannelSetting > 0) ? midiChannelSetting : 1;

    // Only play mapped areas of THIS sampler instance! If no zone matches at that velocity, do not trigger other instances.
    if (matchingZoneIndices.empty())
    {
        auditionNote = -1;
        return;
    }

    if (triggerOnNoteOffSetting)
    {
        // Note-Off Only mode: highlight key while held and trigger only on release (mouseUp / drag off).
        auditionNote = note;
        suppressNextKeyboardStateUi = true;
        audioEngine.getKeyboardState().noteOn(effCh, note, velocity);
        suppressNextKeyboardStateUi = false;
        repaint();
        return;
    }

    std::vector<int> distinctRrGroups;
    for (int idx : matchingZoneIndices)
    {
        int rr = zones[static_cast<size_t>(idx)].roundRobinIndex;
        if (std::find(distinctRrGroups.begin(), distinctRrGroups.end(), rr) == distinctRrGroups.end())
            distinctRrGroups.push_back(rr);
    }
    std::sort(distinctRrGroups.begin(), distinctRrGroups.end());

    int chosenRrGroup = distinctRrGroups[0];
    if (distinctRrGroups.size() > 1 && roundRobinMode != 2)
    {
        const int noteIdx = juce::jlimit(0, 127, note);
        if (roundRobinMode == 1) // Random RR
        {
            int lastGroup = lastRandomRrGroup[static_cast<size_t>(noteIdx)];
            int pick = juce::Random::getSystemRandom().nextInt(static_cast<int>(distinctRrGroups.size()));
            if (distinctRrGroups[static_cast<size_t>(pick)] == lastGroup)
                pick = (pick + 1) % static_cast<int>(distinctRrGroups.size());
            chosenRrGroup = distinctRrGroups[static_cast<size_t>(pick)];
            lastRandomRrGroup[static_cast<size_t>(noteIdx)] = chosenRrGroup;
        }
        else // Cycle RR
        {
            int count = rrCounters[static_cast<size_t>(noteIdx)]++;
            chosenRrGroup = distinctRrGroups[static_cast<size_t>(count) % distinctRrGroups.size()];
        }
    }

    std::vector<int> chosenIndices;
    for (int idx : matchingZoneIndices)
    {
        if (zones[static_cast<size_t>(idx)].roundRobinIndex == chosenRrGroup)
            chosenIndices.push_back(idx);
    }

    if (!chosenIndices.empty())
    {
        int primaryIdx = chosenIndices[0];
        selectedZoneIndex = primaryIdx;
        selectedZoneIndices.clear();
        for (int idx : chosenIndices)
            selectedZoneIndices.insert(idx);

        bool loadedPrimary = false;
        float primaryEffectiveVel = velocity;
        for (int idx : chosenIndices)
        {
            const auto& z = zones[static_cast<size_t>(idx)];
            juce::File fileToLoad(z.filePath);
            if (fileToLoad.existsAsFile())
            {
                float effectiveVelocity = computeEffectiveVelocity(velocity, &z);
                if (!loadedPrimary)
                {
                    if (audioEngine.getCurrentFile() != fileToLoad)
                        audioEngine.loadFile(fileToLoad, false, true);
                    primaryEffectiveVel = effectiveVelocity;
                    loadedPrimary = true;
                }

                const SampleEditSettings zoneEdit = makeZoneEditSettings(z, useLoopPointsSetting);
                audioEngine.playZoneVoice(fileToLoad, note, z.rootNote, z.fineTuneCents, z.gainDb, effectiveVelocity,
                                          z.attackMs / 1000.0f, z.decayMs / 1000.0f, z.sustainLevel, z.releaseMs / 1000.0f,
                                          oneShotSetting,
                                          (useLoopPointsSetting && z.isLooping) || loopingSetting,
                                          true, instrumentOutputBus, activeRackSlotIndex, 0.0f,
                                          &zoneEdit,
                                          pitchTrackingSetting ? 1 : 0,
                                          randomLoopSetting ? 1 : 0,
                                          true);
            }
        }

        if (loadedPrimary)
        {
            velocityCurveView.triggerHit(velInt);
            auditionNote = note;
            suppressNextKeyboardStateUi = true;
            audioEngine.getKeyboardState().noteOn(effCh, note, primaryEffectiveVel);
            suppressNextKeyboardStateUi = false;
            repaint(getGridBounds().toNearestInt().expanded(2));
            repaint(getKeybedBounds().toNearestInt());
        }
        else
        {
            auditionNote = -1;
        }
    }
    else
    {
        auditionNote = -1;
    }
}

void SampleMapComponent::paintKeybed(juce::Graphics& g, juce::Rectangle<float> area) const
{
    g.setColour(OpenWavLookAndFeel::bgHeader);
    g.fillRoundedRectangle(area, 4.0f);

    float noteWidth = area.getWidth() / 128.0f;

    // Draw 128 keys (white & black)
    for (int note = 0; note < 128; ++note)
    {
        float kx = area.getX() + note * noteWidth;
        int noteInOctave = note % 12;
        bool isBlackKey = (noteInOctave == 1 || noteInOctave == 3 || noteInOctave == 6 || noteInOctave == 8 || noteInOctave == 10);

        juce::Rectangle<float> keyRect(kx, area.getY(), noteWidth, area.getHeight());

        bool hasZone = false;
        for (const auto& z : zones)
        {
            if (note >= z.keyLow && note <= z.keyHigh && z.filePath.isNotEmpty())
            {
                hasZone = true;
                break;
            }
        }

        bool isMidiPressed = activeMidiNotes[static_cast<size_t>(note)];
        if (note == auditionNote || isMidiPressed)
        {
            int vel = (note == auditionNote) ? auditionVelocity : activeNoteVelocities[static_cast<size_t>(note)];
            if (vel <= 0) vel = 100;
            float velNorm = juce::jlimit(0.01f, 1.0f, static_cast<float>(vel) / 127.0f);

            float maxH = isBlackKey ? (area.getHeight() * 0.65f) : area.getHeight();
            g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.35f));
            g.fillRect(keyRect.withHeight(maxH));

            float fillH = maxH * velNorm;
            g.setColour(OpenWavLookAndFeel::accentCyan);
            g.fillRect(keyRect.withHeight(fillH));

            g.setColour(juce::Colours::white);
            g.fillRect(keyRect.getX(), keyRect.getY() + fillH - 1.5f, keyRect.getWidth(), 2.0f);
        }
        else if (isBlackKey)
        {
            g.setColour(juce::Colours::black.withAlpha(0.85f));
            g.fillRect(keyRect.withHeight(area.getHeight() * 0.65f));

            if (hasZone)
            {
                g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.6f));
                g.fillRect(keyRect.getX() + 0.5f, area.getY() + area.getHeight() * 0.65f - 2.5f, keyRect.getWidth() - 1.0f, 2.0f);
            }
        }
        else
        {
            if (hasZone)
            {
                g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.08f));
                g.fillRect(keyRect);
                g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.35f));
                g.drawRect(keyRect, 0.5f);
                g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.65f));
                g.fillRect(keyRect.getX() + 0.5f, keyRect.getBottom() - 3.0f, keyRect.getWidth() - 1.0f, 2.5f);
            }
            else
            {
                g.setColour(OpenWavLookAndFeel::textSecondary.withAlpha(0.15f));
                g.fillRect(keyRect);
                g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.3f));
                g.drawRect(keyRect, 0.5f);
            }

            if (note % 12 == 0)
            {
                g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.45f));
                g.fillRect(keyRect.getX() + keyRect.getWidth() * 0.15f, keyRect.getBottom() - 3.0f, keyRect.getWidth() * 0.7f, 2.0f);
            }
        }
    }
}

// ─────────────────────────────────────────────────────────
//  Mouse Interaction
// ─────────────────────────────────────────────────────────
void SampleMapComponent::mouseDown(const juce::MouseEvent& e)
{
    if (editingLockedNoInstance)
        return;

    auto gridArea = getGridBounds();
    auto keybedArea = getKeybedBounds();

    if (keybedArea.contains(e.position))
    {
        int targetNote = noteNumberAtX(e.x, keybedArea);
        activeDragTarget = DragTarget::KeybedAudition;
        auditionKeyUnderMouse = targetNote;

        int noteInOctave = targetNote % 12;
        bool isBlackKey = (noteInOctave == 1 || noteInOctave == 3 || noteInOctave == 6 || noteInOctave == 8 || noteInOctave == 10);
        float keyH = isBlackKey ? (keybedArea.getHeight() * 0.65f) : keybedArea.getHeight();

        float relY = juce::jlimit(0.0f, 1.0f, (e.position.y - keybedArea.getY()) / keyH);
        // Bottom of key (relY = 1.0) is 127, top of key (relY = 0.0) is lowest velocity (1)
        int velInt = juce::jlimit(1, 127, static_cast<int>(std::round(1.0f + relY * 126.0f)));
        float floatVelocity = static_cast<float>(velInt) / 127.0f;
        auditionVelocity = velInt;

        triggerKeybedNote(targetNote, floatVelocity, velInt);
        return;
    }

    if (gridArea.contains(e.position))
    {
        auto inner = gridArea.reduced(2.0f);
        float edgeThreshold = 8.0f;
        bool isMulti = e.mods.isCommandDown() || e.mods.isCtrlDown() || e.mods.isShiftDown();

        for (int i = static_cast<int>(zones.size()) - 1; i >= 0; --i)
        {
            const auto& z = zones[i];
            if (!isZoneVisibleInGrid(z))
                continue;
            float x1 = xForNoteNumber(z.keyLow, inner);
            float x2 = xForNoteNumber(z.keyHigh + 1, inner);
            float y1 = yForVelocity(z.velHigh, inner);
            float y2 = yForVelocity(z.velLow, inner);

            juce::Rectangle<float> zRect(x1, y1, std::max(8.0f, x2 - x1), std::max(8.0f, y2 - y1));

            if (zRect.expanded(edgeThreshold).contains(e.position))
            {
                if (e.mods.isPopupMenu())
                {
                    if (!isZoneSelected(i) && !isMulti)
                    {
                        selectZone(i, false);
                    }
                    juce::PopupMenu menu;
                    menu.addItem(1, "Delete Selected Zone(s)");
                    menu.addSeparator();
                    menu.addItem(2, "Auto Pitch Map");
                    menu.addItem(3, "Auto Chromatic Map");
                    menu.addItem(5, "Export Zones as .mid Pattern...");
                    juce::PopupMenu exportSub;
                    exportSub.addItem(6, "DecentSampler Preset (.dspreset)...");
                    exportSub.addItem(7, "DecentSampler Library (.dslibrary)...");
                    exportSub.addSeparator();
                    exportSub.addItem(9, "SFZ Instrument (.sfz + Samples/)...");
                    exportSub.addItem(10, "SoundFont 2 (.sf2)...");
                    exportSub.addItem(8, "Logic EXS24 Instrument (.exs)...");
                    exportSub.addItem(11, "Ableton Sampler Preset (.adv)...");
                    exportSub.addItem(12, "Akai MPC Keygroup (.xpm)...");
                    exportSub.addItem(13, "Bitwig / Studio One Multisample (.multisample)...");
                    menu.addSubMenu("Export Instrument As", exportSub);
                    menu.addSeparator();
                    menu.addItem(4, "Reveal in Finder");

                    menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), [this, z](int result) {
                        if (result == 1)
                        {
                            deleteSelectedZones();
                        }
                        else if (result == 2)
                        {
                            autoMapByPitch();
                        }
                        else if (result == 3)
                        {
                            autoMapChromatic();
                        }
                        else if (result == 5)
                        {
                            exportZonesAsMidiPattern();
                        }
                        else if (result == 6)
                        {
                            exportDecentSamplerPreset();
                        }
                        else if (result == 7)
                        {
                            exportDecentSamplerLibrary();
                        }
                        else if (result == 8)
                        {
                            exportExs24Preset();
                        }
                        else if (result == 9)
                        {
                            exportSfzPreset();
                        }
                        else if (result == 10)
                        {
                            exportSoundFont2Preset();
                        }
                        else if (result == 11)
                        {
                            exportAbletonAdvPreset();
                        }
                        else if (result == 12)
                        {
                            exportMpcXpmPreset();
                        }
                        else if (result == 13)
                        {
                            exportBitwigMultisamplePreset();
                        }
                        else if (result == 4)
                        {
                            juce::File f(z.filePath);
                            if (f.existsAsFile())
                            {
                                f.revealToUser();
                            }
                        }
                    });
                    return;
                }

                int targetIdx = i;
                if (isMulti)
                {
                    if (isZoneSelected(i))
                        selectedZoneIndices.erase(i);
                    else
                        selectedZoneIndices.insert(i);
                    selectedZoneIndex = i;
                }
                else
                {
                    // Collect any stacked RR zones sharing these exact bounds
                    std::vector<int> stackIndices;
                    for (int k = 0; k < static_cast<int>(zones.size()); ++k)
                    {
                        const auto& zk = zones[static_cast<size_t>(k)];
                        if (zk.keyLow == z.keyLow && zk.keyHigh == z.keyHigh
                            && zk.velLow == z.velLow && zk.velHigh == z.velHigh)
                        {
                            stackIndices.push_back(k);
                        }
                    }

                    if (stackIndices.size() > 1 && isZoneSelected(selectedZoneIndex)
                        && std::find(stackIndices.begin(), stackIndices.end(), selectedZoneIndex) != stackIndices.end())
                    {
                        auto it = std::find(stackIndices.begin(), stackIndices.end(), selectedZoneIndex);
                        ++it;
                        targetIdx = (it != stackIndices.end()) ? *it : stackIndices.front();
                        selectZone(targetIdx, false);
                    }
                    else if (!isZoneSelected(i))
                    {
                        selectZone(i, false);
                    }
                    else
                    {
                        targetIdx = selectedZoneIndex;
                    }
                }

                activeDragZone = targetIdx;
                const auto& activeZone = zones[static_cast<size_t>(targetIdx)];

                dragStartNote = noteNumberAtX(e.x, gridArea);
                dragStartVel = velocityAtY(e.y, gridArea);
                dragStartZones.clear();
                for (int sIdx : selectedZoneIndices)
                {
                    if (sIdx >= 0 && sIdx < static_cast<int>(zones.size()))
                        dragStartZones[sIdx] = zones[sIdx];
                }

                juce::File fileToLoad(activeZone.filePath);
                if (fileToLoad.existsAsFile())
                {
                    audioEngine.loadFile(fileToLoad, false, true);
                    const SampleEditSettings zoneEdit = makeZoneEditSettings(activeZone, useLoopPointsSetting);
                    audioEngine.playZoneVoice(fileToLoad, activeZone.rootNote, activeZone.rootNote, activeZone.fineTuneCents, activeZone.gainDb, 0.8f,
                                              activeZone.attackMs / 1000.0f, activeZone.decayMs / 1000.0f, activeZone.sustainLevel, activeZone.releaseMs / 1000.0f,
                                              oneShotSetting,
                                              (useLoopPointsSetting && activeZone.isLooping) || loopingSetting,
                                              true, instrumentOutputBus, activeRackSlotIndex, 0.0f,
                                              &zoneEdit,
                                              pitchTrackingSetting ? 1 : 0,
                                              randomLoopSetting ? 1 : 0,
                                              true);
                }
                auditionNote = activeZone.rootNote;
                auditionVelocity = 100;
                int ch = midiChannelSetting > 0 ? midiChannelSetting : 1;
                suppressNextKeyboardStateUi = true;
                audioEngine.getKeyboardState().noteOn(ch, auditionNote, 0.8f);
                suppressNextKeyboardStateUi = false;

                float zoneW = zRect.getWidth();
                float effectiveEdgeThreshold = (zoneW < 24.0f) ? std::min(3.0f, zoneW * 0.25f) : edgeThreshold;

                float dLeft = std::abs(e.x - zRect.getX());
                float dRight = std::abs(e.x - zRect.getRight());
                float dTop = std::abs(e.y - zRect.getY());
                float dBottom = std::abs(e.y - zRect.getBottom());

                if (e.mods.isAltDown())
                {
                    activeDragTarget = DragTarget::MoveZone;
                }
                else if (zoneW < 24.0f && e.x > zRect.getX() + effectiveEdgeThreshold && e.x < zRect.getRight() - effectiveEdgeThreshold)
                {
                    activeDragTarget = DragTarget::MoveZone;
                }
                else if (dLeft <= effectiveEdgeThreshold)
                {
                    activeDragTarget = DragTarget::ResizeKeyLow;
                }
                else if (dRight <= effectiveEdgeThreshold)
                {
                    activeDragTarget = DragTarget::ResizeKeyHigh;
                }
                else if (dTop <= edgeThreshold)
                {
                    activeDragTarget = DragTarget::ResizeVelHigh;
                }
                else if (dBottom <= edgeThreshold)
                {
                    activeDragTarget = DragTarget::ResizeVelLow;
                }
                else
                {
                    activeDragTarget = DragTarget::MoveZone;
                }

                resized();
                repaint();
                return;
            }
        }

        // Click on empty grid background -> Start rubber-band lasso box-selection
        activeDragTarget = DragTarget::BoxSelect;
        boxSelectStartPos = e.position;
        lassoRect = juce::Rectangle<float>();
        if (!isMulti)
        {
            selectedZoneIndices.clear();
            selectedZoneIndex = -1;
        }
        resized();
        repaint();
    }
}

void SampleMapComponent::mouseMove(const juce::MouseEvent& e)
{
    auto keybedArea = getKeybedBounds();
    if (keybedArea.contains(e.position))
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        return;
    }

    auto gridArea = getGridBounds();
    if (!gridArea.contains(e.position))
    {
        setMouseCursor(juce::MouseCursor::NormalCursor);
        return;
    }

    auto inner = gridArea.reduced(2.0f);
    float edgeThreshold = 8.0f;

    for (int i = static_cast<int>(zones.size()) - 1; i >= 0; --i)
    {
        const auto& z = zones[i];
        float x1 = xForNoteNumber(z.keyLow, inner);
        float x2 = xForNoteNumber(z.keyHigh + 1, inner);
        float y1 = yForVelocity(z.velHigh, inner);
        float y2 = yForVelocity(z.velLow, inner);

        juce::Rectangle<float> zRect(x1, y1, std::max(8.0f, x2 - x1), std::max(8.0f, y2 - y1));

        if (zRect.expanded(edgeThreshold).contains(e.position))
        {
            float zoneW = zRect.getWidth();
            float effectiveEdgeThreshold = (zoneW < 24.0f) ? std::min(3.0f, zoneW * 0.25f) : edgeThreshold;

            float dLeft = std::abs(e.x - zRect.getX());
            float dRight = std::abs(e.x - zRect.getRight());
            float dTop = std::abs(e.y - zRect.getY());
            float dBottom = std::abs(e.y - zRect.getBottom());

            if (dLeft <= effectiveEdgeThreshold || dRight <= effectiveEdgeThreshold)
            {
                setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
                return;
            }
            if (dTop <= edgeThreshold || dBottom <= edgeThreshold)
            {
                setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
                return;
            }
            setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            return;
        }
    }

    setMouseCursor(juce::MouseCursor::NormalCursor);
}

void SampleMapComponent::mouseDrag(const juce::MouseEvent& e)
{
    auto keybedArea = getKeybedBounds();
    if (activeDragTarget == DragTarget::KeybedAudition)
    {
        int newNote = noteNumberAtX(e.x, keybedArea);
        int noteInOctave = newNote % 12;
        bool isBlackKey = (noteInOctave == 1 || noteInOctave == 3 || noteInOctave == 6 || noteInOctave == 8 || noteInOctave == 10);
        float keyH = isBlackKey ? (keybedArea.getHeight() * 0.65f) : keybedArea.getHeight();

        float relY = juce::jlimit(0.0f, 1.0f, (e.position.y - keybedArea.getY()) / keyH);
        int newVelInt = juce::jlimit(1, 127, static_cast<int>(std::round(1.0f + relY * 126.0f)));
        float newVelocity = static_cast<float>(newVelInt) / 127.0f;

        if (newNote != auditionKeyUnderMouse)
        {
            if (auditionNote >= 0)
            {
                audioEngine.stopZoneVoice(auditionNote, activeRackSlotIndex);
                const float relVel = juce::jlimit(0.05f, 1.0f, static_cast<float>(auditionVelocity) / 127.0f);
                for (const auto& z : zones)
                {
                    const bool shouldPlayOnRelease = z.isReleaseTrigger || triggerOnNoteOffSetting;
                    if (shouldPlayOnRelease && auditionNote >= z.keyLow && auditionNote <= z.keyHigh
                        && auditionVelocity >= z.velLow && auditionVelocity <= z.velHigh && z.filePath.isNotEmpty())
                    {
                        juce::File fileToLoad(z.filePath);
                        if (fileToLoad.existsAsFile())
                        {
                            float effectiveVelocity = computeEffectiveVelocity(relVel, &z);
                            const SampleEditSettings relEdit = makeZoneEditSettings(z, false);
                            audioEngine.playZoneVoice(fileToLoad, auditionNote, z.rootNote, z.fineTuneCents, z.gainDb, effectiveVelocity,
                                                      z.attackMs / 1000.0f, z.decayMs / 1000.0f, z.sustainLevel, z.releaseMs / 1000.0f,
                                                      true, false, true, instrumentOutputBus, activeRackSlotIndex, 0.0f,
                                                      &relEdit,
                                                      pitchTrackingSetting ? 1 : 0,
                                                      0,
                                                      true);
                        }
                    }
                }
                int ch = midiChannelSetting > 0 ? midiChannelSetting : 1;
                audioEngine.getKeyboardState().noteOff(ch, auditionNote, 0.0f);
                auditionNote = -1;
            }
            auditionKeyUnderMouse = newNote;
            auditionVelocity = newVelInt;
            triggerKeybedNote(newNote, newVelocity, newVelInt);
        }
        return;
    }

    auto gridArea = getGridBounds();

    if (activeDragTarget == DragTarget::BoxSelect)
    {
        float curX = juce::jlimit(gridArea.getX(), gridArea.getRight(), e.position.x);
        float curY = juce::jlimit(gridArea.getY(), gridArea.getBottom(), e.position.y);
        float startX = juce::jlimit(gridArea.getX(), gridArea.getRight(), boxSelectStartPos.x);
        float startY = juce::jlimit(gridArea.getY(), gridArea.getBottom(), boxSelectStartPos.y);

        float lx = std::min(startX, curX);
        float ly = std::min(startY, curY);
        float lw = std::abs(curX - startX);
        float lh = std::abs(curY - startY);
        lassoRect = juce::Rectangle<float>(lx, ly, lw, lh).getIntersection(gridArea);

        auto inner = gridArea.reduced(2.0f);
        if (!e.mods.isCommandDown() && !e.mods.isCtrlDown() && !e.mods.isShiftDown())
            selectedZoneIndices.clear();

        for (int i = 0; i < static_cast<int>(zones.size()); ++i)
        {
            const auto& z = zones[i];
            if (!isZoneVisibleInGrid(z))
                continue;
            float x1 = xForNoteNumber(z.keyLow, inner);
            float x2 = xForNoteNumber(z.keyHigh + 1, inner);
            float y1 = yForVelocity(z.velHigh, inner);
            float y2 = yForVelocity(z.velLow, inner);

            juce::Rectangle<float> zRect(x1, y1, std::max(8.0f, x2 - x1), std::max(8.0f, y2 - y1));
            if (lassoRect.intersects(zRect))
            {
                selectedZoneIndices.insert(i);
                selectedZoneIndex = i;
            }
        }
        repaint(gridArea.toNearestInt().expanded(2));
        return;
    }

    if (activeDragZone < 0 || activeDragZone >= static_cast<int>(zones.size())) return;

    int currentNote = noteNumberAtX(e.x, gridArea);
    int currentVel = velocityAtY(e.y, gridArea);
    int noteDelta = currentNote - dragStartNote;
    int velDelta = currentVel - dragStartVel;

    if (activeDragTarget == DragTarget::MoveZone)
    {
        for (int sIdx : selectedZoneIndices)
        {
            if (sIdx >= 0 && sIdx < static_cast<int>(zones.size()) && dragStartZones.count(sIdx) > 0)
            {
                const auto& startZ = dragStartZones[sIdx];
                int span = startZ.keyHigh - startZ.keyLow;
                int newLow = juce::jlimit(0, 127 - span, startZ.keyLow + noteDelta);

                auto& z = zones[sIdx];
                z.keyLow = newLow;
                z.keyHigh = newLow + span;
                z.rootNote = juce::jlimit(z.keyLow, z.keyHigh, startZ.rootNote + noteDelta);

                int vSpan = startZ.velHigh - startZ.velLow;
                int newVelLow = juce::jlimit(0, 127 - vSpan, startZ.velLow + velDelta);
                z.velLow = newVelLow;
                z.velHigh = newVelLow + vSpan;
            }
        }
    }
    else if (activeDragTarget == DragTarget::ResizeKeyLow)
    {
        for (int sIdx : selectedZoneIndices)
        {
            if (sIdx >= 0 && sIdx < static_cast<int>(zones.size()) && dragStartZones.count(sIdx) > 0)
            {
                const auto& startZ = dragStartZones[sIdx];
                auto& z = zones[sIdx];
                z.keyLow = juce::jmin(z.keyHigh, juce::jlimit(0, 127, startZ.keyLow + noteDelta));
                z.rootNote = juce::jlimit(z.keyLow, z.keyHigh, z.rootNote);
            }
        }
    }
    else if (activeDragTarget == DragTarget::ResizeKeyHigh)
    {
        for (int sIdx : selectedZoneIndices)
        {
            if (sIdx >= 0 && sIdx < static_cast<int>(zones.size()) && dragStartZones.count(sIdx) > 0)
            {
                const auto& startZ = dragStartZones[sIdx];
                auto& z = zones[sIdx];
                z.keyHigh = juce::jmax(z.keyLow, juce::jlimit(0, 127, startZ.keyHigh + noteDelta));
                z.rootNote = juce::jlimit(z.keyLow, z.keyHigh, z.rootNote);
            }
        }
    }
    else if (activeDragTarget == DragTarget::ResizeVelLow)
    {
        for (int sIdx : selectedZoneIndices)
        {
            if (sIdx >= 0 && sIdx < static_cast<int>(zones.size()) && dragStartZones.count(sIdx) > 0)
            {
                const auto& startZ = dragStartZones[sIdx];
                auto& z = zones[sIdx];
                z.velLow = juce::jmin(z.velHigh, juce::jlimit(0, 127, startZ.velLow + velDelta));
            }
        }
    }
    else if (activeDragTarget == DragTarget::ResizeVelHigh)
    {
        for (int sIdx : selectedZoneIndices)
        {
            if (sIdx >= 0 && sIdx < static_cast<int>(zones.size()) && dragStartZones.count(sIdx) > 0)
            {
                const auto& startZ = dragStartZones[sIdx];
                auto& z = zones[sIdx];
                z.velHigh = juce::jmax(z.velLow, juce::jlimit(0, 127, startZ.velHigh + velDelta));
            }
        }
    }

    invalidateZoneGridCache();
    resized();
    repaint(getGridBounds().toNearestInt().expanded(2));
}

void SampleMapComponent::mouseUp(const juce::MouseEvent& /*e*/)
{
    if (auditionNote >= 0)
    {
        int ch = midiChannelSetting > 0 ? midiChannelSetting : 1;
        audioEngine.stopZoneVoice(auditionNote, activeRackSlotIndex);
        const float relVel = juce::jlimit(0.05f, 1.0f, static_cast<float>(auditionVelocity) / 127.0f);
        for (const auto& z : zones)
        {
            const bool shouldPlayOnRelease = z.isReleaseTrigger || triggerOnNoteOffSetting;
            if (shouldPlayOnRelease && auditionNote >= z.keyLow && auditionNote <= z.keyHigh
                && auditionVelocity >= z.velLow && auditionVelocity <= z.velHigh && z.filePath.isNotEmpty())
            {
                juce::File fileToLoad(z.filePath);
                if (fileToLoad.existsAsFile())
                {
                    float effectiveVelocity = computeEffectiveVelocity(relVel, &z);
                    const SampleEditSettings relEdit = makeZoneEditSettings(z, false);
                    audioEngine.playZoneVoice(fileToLoad, auditionNote, z.rootNote, z.fineTuneCents, z.gainDb, effectiveVelocity,
                                              z.attackMs / 1000.0f, z.decayMs / 1000.0f, z.sustainLevel, z.releaseMs / 1000.0f,
                                              true, false, true, instrumentOutputBus, activeRackSlotIndex, 0.0f,
                                              &relEdit,
                                              pitchTrackingSetting ? 1 : 0,
                                              0,
                                              true);
                }
            }
        }
        audioEngine.getKeyboardState().noteOff(ch, auditionNote, 0.0f);
        audioEngine.triggerNoteOff(auditionNote);
    }

    bool wasDraggingZone = (activeDragTarget == DragTarget::MoveZone ||
                            activeDragTarget == DragTarget::ResizeKeyLow ||
                            activeDragTarget == DragTarget::ResizeKeyHigh ||
                            activeDragTarget == DragTarget::ResizeVelLow ||
                            activeDragTarget == DragTarget::ResizeVelHigh);

    activeDragTarget = DragTarget::None;
    activeDragZone = -1;
    auditionNote = -1;
    auditionKeyUnderMouse = -1;
    auditionVelocity = 100;
    lassoRect = juce::Rectangle<float>();
    dragStartZones.clear();
    repaint();

    if (wasDraggingZone && onStateChanged)
    {
        onStateChanged();
    }
}

// ─────────────────────────────────────────────────────────
//  Layout
// ─────────────────────────────────────────────────────────
void SampleMapComponent::resized()
{
    invalidateZoneGridCache();
    auto area = getLocalBounds().reduced(20, 16);
    const bool wrapToolbar = (area.getWidth() < 1260);

    if (!rackSlotsSummary.empty())
    {
        instanceBannerBounds = area.removeFromTop(28);
        area.removeFromTop(6);
        auto bannerInner = instanceBannerBounds.reduced(8, 3);
        instanceSwitcherBox.setBounds(bannerInner.removeFromRight(210));
        instanceSwitcherBox.setVisible(!editingLockedNoInstance);
    }
    else
    {
        instanceBannerBounds = {};
        instanceSwitcherBox.setVisible(false);
    }

    // ── Top Toolbar (Grouped Text Dropdown Menus + Right Controls) ──
    auto topRow = area.removeFromTop(28);
    int gap = 4;
    const int iconBtnW = 30;

    samplesMenuBtn.setBounds(topRow.removeFromLeft(78));
    topRow.removeFromLeft(gap);
    autoMapMenuBtn.setBounds(topRow.removeFromLeft(80));
    topRow.removeFromLeft(gap);
    fileMenuBtn.setBounds(topRow.removeFromLeft(62));
    topRow.removeFromLeft(gap);
    playbackMenuBtn.setBounds(topRow.removeFromLeft(78));
    topRow.removeFromLeft(gap);
    toolsMenuBtn.setBounds(topRow.removeFromLeft(64));

    for (auto* b : { &addSampleButton, &lorisResynthButton, &deleteSelectedButton,
                     &autoMapPitchButton, &autoMapChromaticButton, &autoMapVelButton, &autoMapRRButton,
                     &clearMapButton, &saveMapButton, &loadMapButton, &urlImportButton, &exportZipButton,
                     &roundRobinButton, &pitchTrackButton, &oneShotButton, &loopButton, &randomLoopButton,
                     &openFxRackButton, &instrumentModeButton, &autoSampleButton, &aiKitButton })
    {
        b->setVisible(false);
    }

    juce::Rectangle<int> rightToolbarRow = topRow;
    if (wrapToolbar)
    {
        area.removeFromTop(6);
        rightToolbarRow = area.removeFromTop(28);
    }

    midiChannelButton.setBounds(rightToolbarRow.removeFromRight(iconBtnW));
    rightToolbarRow.removeFromRight(gap);
    velCurveButton.setBounds(rightToolbarRow.removeFromRight(iconBtnW));
    rightToolbarRow.removeFromRight(6);
    outputBusButton.setBounds(rightToolbarRow.removeFromRight(88));
    rightToolbarRow.removeFromRight(6);
    zoneFilterBox.setBounds(rightToolbarRow.removeFromRight(124));
    rightToolbarRow.removeFromRight(gap);
    instrumentPresetButton.setBounds(rightToolbarRow.removeFromRight(56));
    rightToolbarRow.removeFromRight(gap);
    noteOffTriggerButton.setBounds(rightToolbarRow.removeFromRight(62));
    rightToolbarRow.removeFromRight(gap);
    foldToRackButton.setBounds(rightToolbarRow.removeFromRight(94));

    if (instrumentModeActive)
    {
        inspectorTabZonesBtn.setVisible(false);
        inspectorTabVelBtn.setVisible(false);
        inspectorTitle.setVisible(false);
        sampleNameValue.setVisible(false);
        rootNoteTitle.setVisible(false); rootNoteSlider.setVisible(false);
        keyLowTitle.setVisible(false); keyLowSlider.setVisible(false);
        keyHighTitle.setVisible(false); keyHighSlider.setVisible(false);
        velLowTitle.setVisible(false); velLowSlider.setVisible(false);
        velHighTitle.setVisible(false); velHighSlider.setVisible(false);
        rrTitle.setVisible(false); rrSlider.setVisible(false);
        tuneTitle.setVisible(false); tuneSlider.setVisible(false);
        gainTitle.setVisible(false); gainSlider.setVisible(false);
        triggerModeTitle.setVisible(false); triggerModeBox.setVisible(false);
        inspectorDeleteButton.setVisible(false);

        velocityCurveView.setVisible(false);
        velLinBtn.setVisible(false); velSoftBtn.setVisible(false); velHardBtn.setVisible(false);
        velSCurveBtn.setVisible(false); velFixedBtn.setVisible(false);
        velSensitivityLabel.setVisible(false); velSensitivitySlider.setVisible(false);
        velCurveLabel.setVisible(false); velCurveSlider.setVisible(false);
        velFloorLabel.setVisible(false); velFloorSlider.setVisible(false);
        velScopeButton.setVisible(false); velReadoutLabel.setVisible(false);
        velTestAuditionBtn.setVisible(false);

        auto instArea = getLocalBounds().reduced(20, 16);
        instArea.setTop(static_cast<int>(getInspectorBounds().getY()));
        auto keybed = getKeybedBounds();
        instArea.setBottom(static_cast<int>(keybed.getY()) - 10);
        instrumentView.setVisible(true);
        instrumentView.setBounds(instArea);
        instanceLockOverlay.setBounds(getLocalBounds());
        if (editingLockedNoInstance)
            instanceLockOverlay.toFront(false);
        return;
    }

    instrumentView.setVisible(false);
    inspectorTabZonesBtn.setVisible(true);
    inspectorTabVelBtn.setVisible(true);

    // ── Inspector Panel Layout ─────────────────────────
    auto inspectorArea = getInspectorBounds().reduced(12, 10);
    int rowH = 20;
    int labelW = 85;
    int rowGap = 4;

    // Inspector Tab Switchers: [ Zones ] [ Vel Curve ]
    auto tabRow = inspectorArea.removeFromTop(22);
    int tabW = (tabRow.getWidth() - 6) / 2;
    inspectorTabZonesBtn.setBounds(tabRow.removeFromLeft(tabW).toNearestInt());
    tabRow.removeFromLeft(6);
    inspectorTabVelBtn.setBounds(tabRow.toNearestInt());
    inspectorArea.removeFromTop(8);

    if (inspectorActiveTab == 1)
    {
        // ── VELOCITY RESPONSE CURVE TAB ──
        rootNoteTitle.setVisible(false); rootNoteSlider.setVisible(false);
        keyLowTitle.setVisible(false); keyLowSlider.setVisible(false);
        keyHighTitle.setVisible(false); keyHighSlider.setVisible(false);
        velLowTitle.setVisible(false); velLowSlider.setVisible(false);
        velHighTitle.setVisible(false); velHighSlider.setVisible(false);
        rrTitle.setVisible(false); rrSlider.setVisible(false);
        tuneTitle.setVisible(false); tuneSlider.setVisible(false);
        gainTitle.setVisible(false); gainSlider.setVisible(false);
        triggerModeTitle.setVisible(false); triggerModeBox.setVisible(false);
        inspectorDeleteButton.setVisible(false);
        sampleNameValue.setVisible(false);

        inspectorTitle.setVisible(true);
        inspectorTitle.setText("Velocity Response Curve", juce::dontSendNotification);
        inspectorTitle.setBounds(inspectorArea.removeFromTop(20).toNearestInt());
        inspectorArea.removeFromTop(4);

        // Scope & Audition row
        auto scopeRow = inspectorArea.removeFromTop(22);
        velScopeButton.setVisible(true);
        velScopeButton.setBounds(scopeRow.removeFromLeft(105).toNearestInt());
        scopeRow.removeFromLeft(6);
        velTestAuditionBtn.setVisible(true);
        velTestAuditionBtn.setBounds(scopeRow.toNearestInt());
        inspectorArea.removeFromTop(8);

        // Visual Curve Component
        velocityCurveView.setVisible(true);
        int curveH = std::min(130, static_cast<int>(inspectorArea.getHeight()) - 150);
        if (curveH < 90) curveH = 90;
        velocityCurveView.setBounds(inspectorArea.removeFromTop(curveH).toNearestInt());
        inspectorArea.removeFromTop(8);

        // Preset buttons row: Lin | Soft | Hard | S-Curv | Fixed
        auto presetRow = inspectorArea.removeFromTop(20);
        int btnW = (presetRow.getWidth() - 16) / 5;
        velLinBtn.setVisible(true); velLinBtn.setBounds(presetRow.removeFromLeft(btnW).toNearestInt()); presetRow.removeFromLeft(4);
        velSoftBtn.setVisible(true); velSoftBtn.setBounds(presetRow.removeFromLeft(btnW).toNearestInt()); presetRow.removeFromLeft(4);
        velHardBtn.setVisible(true); velHardBtn.setBounds(presetRow.removeFromLeft(btnW).toNearestInt()); presetRow.removeFromLeft(4);
        velSCurveBtn.setVisible(true); velSCurveBtn.setBounds(presetRow.removeFromLeft(btnW).toNearestInt()); presetRow.removeFromLeft(4);
        velFixedBtn.setVisible(true); velFixedBtn.setBounds(presetRow.toNearestInt());
        inspectorArea.removeFromTop(8);

        // Sliders
        auto setupSliderRow = [&](juce::Label& lbl, juce::Slider& sld) {
            lbl.setVisible(true);
            sld.setVisible(true);
            auto r = inspectorArea.removeFromTop(20);
            inspectorArea.removeFromTop(4);
            lbl.setBounds(r.removeFromLeft(70).toNearestInt());
            r.removeFromLeft(4);
            sld.setBounds(r.toNearestInt());
        };

        setupSliderRow(velSensitivityLabel, velSensitivitySlider);
        setupSliderRow(velCurveLabel, velCurveSlider);
        setupSliderRow(velFloorLabel, velFloorSlider);

        inspectorArea.removeFromTop(4);
        velReadoutLabel.setVisible(true);
        velReadoutLabel.setBounds(inspectorArea.removeFromTop(18).toNearestInt());
    }
    else
    {
        // ── ZONE PARAMETERS TAB ──
        velLinBtn.setVisible(false);
        velSoftBtn.setVisible(false);
        velHardBtn.setVisible(false);
        velSCurveBtn.setVisible(false);
        velFixedBtn.setVisible(false);
        velSensitivityLabel.setVisible(false); velSensitivitySlider.setVisible(false);
        velCurveLabel.setVisible(false); velCurveSlider.setVisible(false);
        velFloorLabel.setVisible(false); velFloorSlider.setVisible(false);
        velScopeButton.setVisible(false);
        velTestAuditionBtn.setVisible(false);
        velReadoutLabel.setVisible(false);

        inspectorTitle.setVisible(true);
        inspectorTitle.setText("Zone Parameters", juce::dontSendNotification);
        inspectorTitle.setBounds(inspectorArea.removeFromTop(20).toNearestInt());
        inspectorArea.removeFromTop(4);

        if (selectedZoneIndex >= 0 && selectedZoneIndex < static_cast<int>(zones.size()))
        {
            sampleNameValue.setVisible(true);
            const auto& z = zones[selectedZoneIndex];
            sampleNameValue.setText(z.sampleName, juce::dontSendNotification);
            inspectorArea.removeFromTop(rowH);

            auto setupRow = [&](juce::Label& lbl, juce::Slider& slider, double val) {
                lbl.setVisible(true);
                slider.setVisible(true);
                auto r = inspectorArea.removeFromTop(rowH);
                inspectorArea.removeFromTop(rowGap);
                lbl.setBounds(r.removeFromLeft(labelW).toNearestInt());
                r.removeFromLeft(4);
                slider.setBounds(r.toNearestInt());
                slider.setValue(val, juce::dontSendNotification);
            };

            setupRow(rootNoteTitle, rootNoteSlider, z.rootNote);
            setupRow(keyLowTitle, keyLowSlider, z.keyLow);
            setupRow(keyHighTitle, keyHighSlider, z.keyHigh);
            setupRow(velLowTitle, velLowSlider, z.velLow);
            setupRow(velHighTitle, velHighSlider, z.velHigh);
            setupRow(rrTitle, rrSlider, z.roundRobinIndex);
            setupRow(tuneTitle, tuneSlider, z.fineTuneCents);
            setupRow(gainTitle, gainSlider, z.gainDb);

            auto trigRow = inspectorArea.removeFromTop(rowH).toNearestInt();
            triggerModeTitle.setVisible(true);
            triggerModeBox.setVisible(true);
            triggerModeTitle.setBounds(trigRow.removeFromLeft(74));
            triggerModeBox.setBounds(trigRow);
            triggerModeBox.setSelectedId(z.isReleaseTrigger ? 2 : 1, juce::dontSendNotification);

            inspectorArea.removeFromTop(8);
            inspectorDeleteButton.setVisible(true);
            inspectorDeleteButton.setBounds(inspectorArea.removeFromTop(24).toNearestInt());

            if (inspectorArea.getHeight() >= 70)
            {
                inspectorArea.removeFromTop(8);
                velocityCurveView.setVisible(true);
                velocityCurveView.setBounds(inspectorArea.removeFromTop(std::min(110, static_cast<int>(inspectorArea.getHeight()))).toNearestInt());
            }
            else
            {
                velocityCurveView.setVisible(false);
            }
        }
        else
        {
            rootNoteTitle.setVisible(false); rootNoteSlider.setVisible(false);
            keyLowTitle.setVisible(false); keyLowSlider.setVisible(false);
            keyHighTitle.setVisible(false); keyHighSlider.setVisible(false);
            velLowTitle.setVisible(false); velLowSlider.setVisible(false);
            velHighTitle.setVisible(false); velHighSlider.setVisible(false);
            rrTitle.setVisible(false); rrSlider.setVisible(false);
            tuneTitle.setVisible(false); tuneSlider.setVisible(false);
            gainTitle.setVisible(false); gainSlider.setVisible(false);
            triggerModeTitle.setVisible(false); triggerModeBox.setVisible(false);
            inspectorDeleteButton.setVisible(false);

            sampleNameValue.setVisible(true);
            sampleNameValue.setText("No Zone Selected", juce::dontSendNotification);
            sampleNameValue.setBounds(inspectorArea.removeFromTop(rowH).toNearestInt());
            inspectorArea.removeFromTop(10);

            velocityCurveView.setVisible(true);
            int curveH = std::min(120, static_cast<int>(inspectorArea.getHeight()) - 40);
            if (curveH > 60)
            {
                velocityCurveView.setBounds(inspectorArea.removeFromTop(curveH).toNearestInt());
            }
        }
    }

    instanceLockOverlay.setBounds(getLocalBounds());
    if (editingLockedNoInstance)
        instanceLockOverlay.toFront(false);
}

// ─────────────────────────────────────────────────────────
//  Listeners
// ─────────────────────────────────────────────────────────
void SampleMapComponent::sliderValueChanged(juce::Slider* slider)
{
    if (slider == &velSensitivitySlider)
    {
        float val = static_cast<float>(slider->getValue() / 100.0);
        if (velocityScopeIsZone && selectedZoneIndex >= 0 && selectedZoneIndex < static_cast<int>(zones.size()))
            zones[selectedZoneIndex].velocitySensitivity = val;
        else
            globalVelocitySensitivity = val;

        velocityCurveView.setSensitivity(val);
        updateVelocityCurveButtonText();
        if (onStateChanged) onStateChanged();
        repaint();
        return;
    }
    else if (slider == &velCurveSlider)
    {
        float val = static_cast<float>(slider->getValue() / 100.0);
        globalVelocityCurve = val;
        globalVelocityCurveMode = 0;
        velocityCurveView.setCurve(val);
        velocityCurveView.setCurveMode(0);
        updateVelocityCurveButtonText();
        if (onStateChanged) onStateChanged();
        repaint();
        return;
    }
    else if (slider == &velFloorSlider)
    {
        int val = static_cast<int>(slider->getValue());
        globalVelocityMinFloor = val;
        velocityCurveView.setMinFloor(val);
        if (onStateChanged) onStateChanged();
        repaint();
        return;
    }

    if (selectedZoneIndex < 0 || selectedZoneIndex >= static_cast<int>(zones.size()))
        return;

    auto& z = zones[selectedZoneIndex];

    if (slider == &rootNoteSlider) z.rootNote = static_cast<int>(rootNoteSlider.getValue());
    else if (slider == &keyLowSlider) z.keyLow = juce::jmin(z.keyHigh, static_cast<int>(keyLowSlider.getValue()));
    else if (slider == &keyHighSlider) z.keyHigh = juce::jmax(z.keyLow, static_cast<int>(keyHighSlider.getValue()));
    else if (slider == &velLowSlider) z.velLow = juce::jmin(z.velHigh, static_cast<int>(velLowSlider.getValue()));
    else if (slider == &velHighSlider) z.velHigh = juce::jmax(z.velLow, static_cast<int>(velHighSlider.getValue()));
    else if (slider == &rrSlider) z.roundRobinIndex = static_cast<int>(rrSlider.getValue());
    else if (slider == &tuneSlider) z.fineTuneCents = static_cast<float>(tuneSlider.getValue());
    else if (slider == &gainSlider) z.gainDb = static_cast<float>(gainSlider.getValue());

    invalidateZoneGridCache();
    repaint(getGridBounds().toNearestInt().expanded(2));
    if (onStateChanged) onStateChanged();
}

void SampleMapComponent::buttonClicked(juce::Button* button)
{
    if (button == &addSampleButton)
    {
        auto chooser = std::make_shared<juce::FileChooser>(
            "Select Audio Samples to Map",
            juce::File::getSpecialLocation(juce::File::userDesktopDirectory),
            "*.wav;*.mp3;*.flac;*.ogg;*.aif;*.aiff;*.aifc;*.WAV;*.MP3;*.FLAC;*.OGG;*.AIF;*.AIFF;*.AIFC",
            true);

        juce::Component::SafePointer<SampleMapComponent> safeThis(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems, [safeThis, chooser](const juce::FileChooser& fc) {
            if (safeThis == nullptr) return;
            auto results = fc.getResults();
            if (results.isEmpty())
            {
                auto single = fc.getResult();
                if (single.existsAsFile())
                    results.add(single);
            }
            if (results.isEmpty()) return;

            for (const auto& file : results)
            {
                safeThis->addSampleFile(file);
            }
        });
    }
    else if (button == &lorisResynthButton) openLorisResynthesisDialog();
    else if (button == &deleteSelectedButton) deleteSelectedZones();
    else if (button == &autoMapPitchButton) autoMapByPitch();
    else if (button == &autoMapChromaticButton) autoMapChromatic();
    else if (button == &autoMapVelButton) autoMapVelocityLayers();
    else if (button == &autoMapRRButton) autoMapRoundRobin();
    else if (button == &clearMapButton) clearAllZones();
    else if (button == &saveMapButton) showSaveMapMenu();
    else if (button == &loadMapButton) loadSampleMapFromFile();
    else if (button == &urlImportButton) loadSampleMapFromUrlDialog();
    else if (button == &exportZipButton) showExportBundleMenu();
    else if (button == &velLinBtn) applyVelocityPreset(0);
    else if (button == &velSoftBtn) applyVelocityPreset(1);
    else if (button == &velHardBtn) applyVelocityPreset(2);
    else if (button == &velSCurveBtn) applyVelocityPreset(3);
    else if (button == &velFixedBtn) applyVelocityPreset(4);
    else if (button == &velScopeButton)
    {
        velocityScopeIsZone = !velocityScopeIsZone;
        velScopeButton.setButtonText(velocityScopeIsZone ? "Scope: Zone" : "Scope: Global");
        updateVelocityCurveUI();
    }
    else if (button == &velTestAuditionBtn)
    {
        int noteToPlay = (selectedZoneIndex >= 0 && selectedZoneIndex < static_cast<int>(zones.size())) ? zones[selectedZoneIndex].rootNote : 60;
        triggerKeybedNote(noteToPlay, 100.0f / 127.0f, 100);
    }
}

bool SampleMapComponent::keyPressed(const juce::KeyPress& key)
{
    auto& sm = ShortcutManager::getInstance();

    if (sm.matches("map.delete_zone", key))
    {
        if (!selectedZoneIndices.empty() || selectedZoneIndex >= 0)
        {
            deleteSelectedZones();
            return true;
        }
    }

    if (selectedZoneIndices.empty())
        return false;

    int deltaNote = 0;
    int deltaVel = 0;

    if (sm.matches("map.nudge_down", key)) deltaNote = -1;
    else if (sm.matches("map.nudge_up", key)) deltaNote = 1;
    else if (sm.matches("map.velocity_up", key)) deltaVel = 4;
    else if (sm.matches("map.velocity_down", key)) deltaVel = -4;

    if (deltaNote != 0 || deltaVel != 0)
    {
        for (int idx : selectedZoneIndices)
        {
            if (idx >= 0 && idx < static_cast<int>(zones.size()))
            {
                if (deltaNote != 0)
                {
                    int span = zones[idx].keyHigh - zones[idx].keyLow;
                    int newLow = juce::jlimit(0, 127 - span, zones[idx].keyLow + deltaNote);
                    zones[idx].keyLow = newLow;
                    zones[idx].keyHigh = newLow + span;
                    zones[idx].rootNote = juce::jlimit(zones[idx].keyLow, zones[idx].keyHigh, zones[idx].rootNote + deltaNote);
                }
                if (deltaVel != 0)
                {
                    int span = zones[idx].velHigh - zones[idx].velLow;
                    int newLow = juce::jlimit(0, 127 - span, zones[idx].velLow + deltaVel);
                    zones[idx].velLow = newLow;
                    zones[idx].velHigh = newLow + span;
                }
            }
        }
        resized();
        repaint();
        if (onStateChanged) onStateChanged();
        return true;
    }

    return false;
}

SampleMapState SampleMapComponent::getState() const
{
    SampleMapState s;
    for (const auto& z : zones)
    {
        SampleMapZoneState zs;
        zs.filePath = z.filePath;
        zs.sampleName = z.sampleName;
        zs.rootNote = z.rootNote;
        zs.keyLow = z.keyLow;
        zs.keyHigh = z.keyHigh;
        zs.velLow = z.velLow;
        zs.velHigh = z.velHigh;
        zs.roundRobinIndex = z.roundRobinIndex;
        zs.fineTuneCents = z.fineTuneCents;
        zs.gainDb = z.gainDb;
        zs.attackMs = z.attackMs;
        zs.decayMs = z.decayMs;
        zs.sustainLevel = z.sustainLevel;
        zs.releaseMs = z.releaseMs;
        zs.velocitySensitivity = z.velocitySensitivity;
        SampleEditSettings es;
        if (activeRackSlotIndex < 0 && audioEngine.getSampleEditSettings(z.filePath, es))
        {
            zs.sampleStartRatio = es.sampleStartRatio;
            zs.sampleEndRatio = es.sampleEndRatio;
            zs.loopInRatio = es.loopInRatio;
            zs.loopOutRatio = es.loopOutRatio;
            zs.loopCrossfadeMs = es.loopCrossfadeMs;
            zs.fadeInMs = es.fadeInMs;
            zs.fadeOutMs = es.fadeOutMs;
            zs.fadeInCurveType = es.fadeInCurveType;
            zs.fadeOutCurveType = es.fadeOutCurveType;
            zs.loopMarkersSet = es.loopMarkersSet;
            zs.isLooping = es.isLooping;
        }
        else
        {
            zs.sampleStartRatio = z.sampleStartRatio;
            zs.sampleEndRatio = z.sampleEndRatio;
            zs.loopInRatio = z.loopInRatio;
            zs.loopOutRatio = z.loopOutRatio;
            zs.loopCrossfadeMs = z.loopCrossfadeMs;
            zs.fadeInMs = z.fadeInMs;
            zs.fadeOutMs = z.fadeOutMs;
            zs.fadeInCurveType = z.fadeInCurveType;
            zs.fadeOutCurveType = z.fadeOutCurveType;
            zs.loopMarkersSet = z.loopMarkersSet;
            zs.isLooping = z.isLooping;
        }
        zs.isReleaseTrigger = z.isReleaseTrigger;
        zs.outputBus = instrumentOutputBus;
        s.zones.push_back(zs);
    }
    s.globalAttackMs = globalAttackMs;
    s.globalDecayMs = globalDecayMs;
    s.globalSustainLevel = globalSustainLevel;
    s.globalReleaseMs = globalReleaseMs;
    s.samplerReverbAmount = audioEngine.getSamplerReverbAmount();
    s.pitchTrackingEnabled = pitchTrackingSetting;
    s.oneShotEnabled = oneShotSetting;
    s.loopingEnabled = loopingSetting;
    s.randomLoopPosition = randomLoopSetting;
    s.triggerOnNoteOff = triggerOnNoteOffSetting;
    s.useLoopPoints = useLoopPointsSetting;
    s.roundRobinMode = roundRobinMode;
    s.midiChannel = midiChannelSetting;
    s.outputBus = instrumentOutputBus;
    s.velocitySensitivity = globalVelocitySensitivity;
    s.velocityCurve = globalVelocityCurve;
    s.velocityCurveMode = globalVelocityCurveMode;
    s.velocityMinFloor = globalVelocityMinFloor;
    s.instrument = instrumentView.getState();
    s.hasPresetRackEffects = currentHasPresetRackEffects;
    s.presetRackEffects = currentPresetRackEffects;
    return s;
}

void SampleMapComponent::setState(const SampleMapState& state)
{
    const juce::ScopedValueSetter<bool> applyingGuard(isApplyingState, true);
    currentHasPresetRackEffects = state.hasPresetRackEffects;
    currentPresetRackEffects = state.presetRackEffects;
    zones.clear();
    invalidateZoneGridCache();
    selectedZoneIndex = -1;
    selectedZoneIndices.clear();
    instrumentOutputBus = juce::jlimit(0, AudioEngine::MaxOutputBuses - 1, state.outputBus);
    updateOutputBusButtonText();

    for (const auto& zs : state.zones)
    {
        SampleMapZone z;
        z.filePath = zs.filePath;
        z.sampleName = zs.sampleName;
        z.rootNote = zs.rootNote;
        z.keyLow = zs.keyLow;
        z.keyHigh = zs.keyHigh;
        z.velLow = zs.velLow;
        z.velHigh = zs.velHigh;
        z.roundRobinIndex = zs.roundRobinIndex;
        z.fineTuneCents = zs.fineTuneCents;
        z.gainDb = zs.gainDb;
        z.attackMs = zs.attackMs;
        z.decayMs = zs.decayMs;
        z.sustainLevel = zs.sustainLevel;
        z.releaseMs = zs.releaseMs;
        z.velocitySensitivity = zs.velocitySensitivity;
        z.sampleStartRatio = zs.sampleStartRatio;
        z.sampleEndRatio = zs.sampleEndRatio;
        z.loopInRatio = zs.loopInRatio;
        z.loopOutRatio = zs.loopOutRatio;
        z.loopCrossfadeMs = zs.loopCrossfadeMs;
        z.fadeInMs = zs.fadeInMs;
        z.fadeOutMs = zs.fadeOutMs;
        z.fadeInCurveType = zs.fadeInCurveType;
        z.fadeOutCurveType = zs.fadeOutCurveType;
        z.loopMarkersSet = zs.loopMarkersSet;
        z.isLooping = zs.isLooping;
        z.isReleaseTrigger = zs.isReleaseTrigger;
        z.outputBus = instrumentOutputBus;
        z.isSelected = false;
        zones.push_back(z);

        const bool hasSavedEditSettings = zs.loopMarkersSet || zs.isLooping
            || zs.sampleStartRatio > 0.0001 || zs.sampleEndRatio < 0.9999
            || zs.loopInRatio > 0.0001 || zs.loopOutRatio < 0.9999
            || zs.loopCrossfadeMs > 0.0 || zs.fadeInMs > 0.0 || zs.fadeOutMs > 0.0;
        if (activeRackSlotIndex < 0 && z.filePath.isNotEmpty() && hasSavedEditSettings)
        {
            SampleEditSettings es;
            es.sampleStartRatio = zs.sampleStartRatio;
            es.sampleEndRatio = zs.sampleEndRatio;
            es.loopInRatio = zs.loopInRatio;
            es.loopOutRatio = zs.loopOutRatio;
            es.loopCrossfadeMs = zs.loopCrossfadeMs;
            es.fadeInMs = zs.fadeInMs;
            es.fadeOutMs = zs.fadeOutMs;
            es.fadeInCurveType = zs.fadeInCurveType;
            es.fadeOutCurveType = zs.fadeOutCurveType;
            es.loopMarkersSet = zs.loopMarkersSet;
            es.isLooping = zs.isLooping;
            audioEngine.setSampleEditSettings(z.filePath, es);
        }
    }

    globalAttackMs = std::isfinite(state.globalAttackMs) ? juce::jlimit(0.0f, 2000.0f, state.globalAttackMs) : 5.0f;
    globalDecayMs = std::isfinite(state.globalDecayMs) ? juce::jlimit(0.0f, 2000.0f, state.globalDecayMs) : 100.0f;
    globalSustainLevel = std::isfinite(state.globalSustainLevel) ? juce::jlimit(0.0f, 1.0f, state.globalSustainLevel) : 1.0f;
    globalReleaseMs = std::isfinite(state.globalReleaseMs) ? juce::jlimit(5.0f, 5000.0f, state.globalReleaseMs) : 200.0f;

    audioEngine.setSamplerReverbAmount(state.samplerReverbAmount);

    pitchTrackingSetting = state.pitchTrackingEnabled;
    oneShotSetting = state.oneShotEnabled;
    loopingSetting = state.loopingEnabled;
    randomLoopSetting = state.randomLoopPosition;
    triggerOnNoteOffSetting = state.triggerOnNoteOff;
    useLoopPointsSetting = state.useLoopPoints;

    if (activeRackSlotIndex < 0)
    {
        audioEngine.setPitchTrackingEnabled(pitchTrackingSetting);
        audioEngine.setOneShotEnabled(oneShotSetting);
        audioEngine.setLooping(loopingSetting);
        audioEngine.setRandomLoopPositionEnabled(randomLoopSetting);
    }

    pitchTrackButton.setToggleState(pitchTrackingSetting, juce::dontSendNotification);
    pitchTrackButton.setButtonText(pitchTrackingSetting ? "Pitch Track: ON" : "Pitch Track: OFF");
    oneShotButton.setToggleState(oneShotSetting, juce::dontSendNotification);
    oneShotButton.setButtonText(oneShotSetting ? "One Shot: ON" : "One Shot: OFF");
    loopButton.setToggleState(loopingSetting, juce::dontSendNotification);
    loopButton.setButtonText(loopingSetting ? "Loop: ON" : "Loop: OFF");
    randomLoopButton.setToggleState(randomLoopSetting, juce::dontSendNotification);
    randomLoopButton.setButtonText(randomLoopSetting ? "Rand Loop: ON" : "Rand Loop: OFF");
    noteOffTriggerButton.setToggleState(triggerOnNoteOffSetting, juce::dontSendNotification);

    roundRobinMode = state.roundRobinMode;
    rrCounters.fill(0);
    lastRandomRrGroup.fill(0);
    roundRobinButton.setButtonText(roundRobinMode == 0 ? "RR: Cycle" : (roundRobinMode == 1 ? "RR: Random" : "RR: OFF"));
    roundRobinButton.setTooltip("Round Robin Mode: " + roundRobinButton.getButtonText() + " (click to cycle)");

    midiChannelSetting = juce::jlimit(0, 16, state.midiChannel);
    updateMidiChannelButtonText();

    globalVelocitySensitivity = state.velocitySensitivity;
    globalVelocityCurve = state.velocityCurve;
    globalVelocityCurveMode = state.velocityCurveMode;
    globalVelocityMinFloor = state.velocityMinFloor;
    updateVelocityCurveUI();

    instrumentView.setState(state.instrument);
    instrumentView.syncSamplerKnobDisplays(globalAttackMs, globalDecayMs, globalSustainLevel, globalReleaseMs);
    instrumentView.applyAllMacros(false);

    if (!zones.empty())
    {
        // Skip heavy WAV preloading for sfizz (.sfz) and TinySoundFont (.sf2) instruments
        // since those engines handle streaming/memory directly (fixes UI freeze on large SFZ like Salamander).
        bool usesNativeEngine = false;
        if (!state.instrument.bundledPresetPaths.isEmpty())
        {
            const int bIdx = juce::jlimit(0, state.instrument.bundledPresetPaths.size() - 1,
                                          state.instrument.activeBundledPresetIndex);
            const juce::String& activeRef = state.instrument.bundledPresetPaths[bIdx];
            usesNativeEngine = SoundFont2Format::isPresetRef(activeRef)
                               || juce::File(activeRef).hasFileExtension("sfz");
        }

        if (!usesNativeEngine && zones.size() <= 128)
        {
            std::vector<juce::File> filesToPreload;
            for (const auto& z : zones)
            {
                if (z.filePath.isNotEmpty())
                {
                    juce::File f(z.filePath);
                    if (f.existsAsFile())
                        filesToPreload.push_back(f);
                }
            }
            if (!filesToPreload.empty())
            {
                audioEngine.preloadSampleFiles(filesToPreload);
            }
        }

        selectedZoneIndex = 0;
        selectedZoneIndices.insert(0);
        juce::File firstSlice(zones[0].filePath);
        if (firstSlice.existsAsFile())
        {
            audioEngine.loadFile(firstSlice, false, true);
        }
    }

    rebuildZoneFilterOptions();
    invalidateZoneGridCache();
    resized();
    repaint(getGridBounds().toNearestInt().expanded(2));
}

void SampleMapComponent::syncFromRackSlotState(const SampleMapState& state)
{
    bool sameZones = (zones.size() == state.zones.size());
    if (sameZones)
    {
        for (size_t i = 0; i < zones.size(); ++i)
        {
            if (zones[i].filePath != state.zones[i].filePath
                || zones[i].keyLow != state.zones[i].keyLow
                || zones[i].keyHigh != state.zones[i].keyHigh
                || zones[i].velLow != state.zones[i].velLow
                || zones[i].velHigh != state.zones[i].velHigh)
            {
                sameZones = false;
                break;
            }
        }
    }

    if (!sameZones)
    {
        setState(state);
        return;
    }

    const juce::ScopedValueSetter<bool> applyingGuard(isApplyingState, true);

    globalAttackMs = std::isfinite(state.globalAttackMs) ? juce::jlimit(0.0f, 2000.0f, state.globalAttackMs) : 5.0f;
    globalDecayMs = std::isfinite(state.globalDecayMs) ? juce::jlimit(0.0f, 2000.0f, state.globalDecayMs) : 100.0f;
    globalSustainLevel = std::isfinite(state.globalSustainLevel) ? juce::jlimit(0.0f, 1.0f, state.globalSustainLevel) : 1.0f;
    globalReleaseMs = std::isfinite(state.globalReleaseMs) ? juce::jlimit(5.0f, 5000.0f, state.globalReleaseMs) : 200.0f;

    for (size_t i = 0; i < zones.size(); ++i)
    {
        zones[i].attackMs = state.zones[i].attackMs;
        zones[i].decayMs = state.zones[i].decayMs;
        zones[i].sustainLevel = state.zones[i].sustainLevel;
        zones[i].releaseMs = state.zones[i].releaseMs;
        zones[i].outputBus = state.zones[i].outputBus;
    }

    triggerOnNoteOffSetting = state.triggerOnNoteOff;
    useLoopPointsSetting = state.useLoopPoints;
    noteOffTriggerButton.setToggleState(triggerOnNoteOffSetting, juce::dontSendNotification);
    midiChannelSetting = juce::jlimit(0, 16, state.midiChannel);
    updateMidiChannelButtonText();
    instrumentOutputBus = juce::jlimit(0, AudioEngine::MaxOutputBuses - 1, state.outputBus);
    updateOutputBusButtonText();

    instrumentView.syncSamplerKnobDisplays(globalAttackMs, globalDecayMs, globalSustainLevel, globalReleaseMs);
}

void SampleMapComponent::generateLorisRoundRobinGroups(int additionalTakes, bool onlyZonesWithoutRR, float maxDetuneCents)
{
    if (zones.empty())
    {
        ToastOverlay::show("Add samples to the map before generating Round-Robin groups", true);
        return;
    }

    // Group zones by (keyLow, keyHigh, velLow, velHigh, isReleaseTrigger) so we process
    // once per unique sample cell and never exponentially multiply existing RR takes.
    struct CellKey
    {
        int keyLow, keyHigh, velLow, velHigh;
        bool isRel;
        bool operator<(const CellKey& o) const
        {
            return std::tie(keyLow, keyHigh, velLow, velHigh, isRel)
                 < std::tie(o.keyLow, o.keyHigh, o.velLow, o.velHigh, o.isRel);
        }
    };

    struct CellInfo
    {
        int count { 0 };
        int maxRr { 1 };
        int baseZoneIdx { -1 };
    };

    std::map<CellKey, CellInfo> cells;
    for (int i = 0; i < static_cast<int>(zones.size()); ++i)
    {
        const auto& z = zones[static_cast<size_t>(i)];
        if (z.filePath.isEmpty() || !juce::File(z.filePath).existsAsFile())
            continue;

        CellKey key { z.keyLow, z.keyHigh, z.velLow, z.velHigh, z.isReleaseTrigger };
        auto& info = cells[key];
        info.count++;
        info.maxRr = std::max(info.maxRr, std::max(1, z.roundRobinIndex));
        if (info.baseZoneIdx < 0 || z.roundRobinIndex == 1)
            info.baseZoneIdx = i;
    }

    struct WorkItem
    {
        RoundRobinSourceZone src;
        int startRr { 2 };
    };
    std::vector<WorkItem> work;
    for (const auto& kv : cells)
    {
        const auto& info = kv.second;
        if (info.baseZoneIdx < 0)
            continue;
        if (onlyZonesWithoutRR && info.count > 1)
            continue;

        const auto& z = zones[static_cast<size_t>(info.baseZoneIdx)];
        RoundRobinSourceZone src;
        src.sourceFile = juce::File(z.filePath);
        src.sampleName = z.sampleName;
        src.rootNote = z.rootNote;
        src.keyLow = z.keyLow;
        src.keyHigh = z.keyHigh;
        src.velLow = z.velLow;
        src.velHigh = z.velHigh;
        src.existingRoundRobinIndex = std::max(1, z.roundRobinIndex);
        src.isReleaseTrigger = z.isReleaseTrigger;
        src.isLooping = z.isLooping;
        src.loopMarkersSet = z.loopMarkersSet;
        src.loopInRatio = z.loopInRatio;
        src.loopOutRatio = z.loopOutRatio;
        src.loopCrossfadeMs = z.loopCrossfadeMs;

        work.push_back({ std::move(src), std::max(2, info.maxRr + 1) });
    }

    if (work.empty())
    {
        ToastOverlay::show(onlyZonesWithoutRR
                               ? "All zones already have Round-Robin groups"
                               : "No valid audio zones found to process",
                           true);
        return;
    }

    const int numSources = static_cast<int>(work.size());
    const int numTakes = std::clamp(additionalTakes, 1, 6);
    ToastOverlay::show("Loris: generating " + juce::String(numTakes)
                       + " RR take(s) for " + juce::String(numSources) + " sample(s)...");

    juce::File outDir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                            .getChildFile("OpenWav")
                            .getChildFile("LorisBanks")
                            .getChildFile("RR_" + juce::String(juce::Time::currentTimeMillis()));
    outDir.createDirectory();

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    std::thread([safeThis, work = std::move(work), numTakes, outDir, maxDetuneCents]() mutable {
        std::vector<ResynthesizedZone> allGenerated;
        int failedCount = 0;
        juce::String lastError;

        for (const auto& item : work)
        {
            std::vector<ResynthesizedZone> zoneTakes;
            juce::String err;
            if (LorisResynthesizer::generateRoundRobinTakesForZone(
                    item.src, numTakes, item.startRr, outDir, zoneTakes, err, maxDetuneCents))
            {
                for (auto& g : zoneTakes)
                    allGenerated.push_back(std::move(g));
            }
            else
            {
                ++failedCount;
                lastError = err;
            }
        }

        juce::MessageManager::callAsync([safeThis,
                                         allGenerated = std::move(allGenerated),
                                         failedCount,
                                         lastError]() {
            if (safeThis == nullptr)
                return;
            if (!allGenerated.empty())
            {
                safeThis->applyResynthesizedZones(allGenerated);
                juce::String msg = "Loris added " + juce::String(allGenerated.size()) + " Round-Robin zone(s)";
                if (failedCount > 0)
                    msg += " (" + juce::String(failedCount) + " skipped)";
                ToastOverlay::show(msg);
            }
            else
            {
                ToastOverlay::show("Loris RR generation failed: " + lastError, true);
            }
        });
    }).detach();
}

void SampleMapComponent::openLorisResynthesisDialog()
{
    juce::File sourceFile;

    // 1. Check if a zone is currently selected
    if (selectedZoneIndex >= 0 && selectedZoneIndex < static_cast<int>(zones.size()))
    {
        sourceFile = juce::File(zones[selectedZoneIndex].filePath);
    }

    // 2. Otherwise check if AudioEngine has a loaded file
    if (!sourceFile.existsAsFile())
    {
        sourceFile = audioEngine.getCurrentFile();
    }

    if (sourceFile.existsAsFile())
    {
        openLorisResynthesisForSample(sourceFile);
    }
    else
    {
        // Prompt user to select an audio file to resynthesize
        auto chooser = std::make_shared<juce::FileChooser>(
            "Select Audio Sample for Loris Resynthesis",
            juce::File::getSpecialLocation(juce::File::userDesktopDirectory),
            "*.wav;*.mp3;*.flac;*.ogg;*.aif;*.aiff;*.aifc;*.WAV;*.MP3;*.FLAC;*.OGG;*.AIF;*.AIFF;*.AIFC",
            true);

        juce::Component::SafePointer<SampleMapComponent> safeThis(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safeThis, chooser](const juce::FileChooser& fc) {
            if (safeThis == nullptr) return;
            auto result = fc.getResult();
            if (result.existsAsFile())
            {
                safeThis->openLorisResynthesisForSample(result);
            }
        });
    }
}

void SampleMapComponent::openLorisResynthesisForSample(const juce::File& file)
{
    if (!file.existsAsFile()) return;

    juce::AudioFormatManager formatMgr;
    formatMgr.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formatMgr.createReaderFor(file));
    if (reader == nullptr) return;

    juce::AudioBuffer<float> buf((int)reader->numChannels, (int)reader->lengthInSamples);
    reader->read(&buf, 0, (int)reader->lengthInSamples, 0, true, true);
    double sr = reader->sampleRate;
    int detectedRoot = LorisResynthesizer::detectRootMidiNote(buf, sr);

    bool initLoop = false;
    bool hasLoopRegion = false;
    double loopIn = 0.0, loopOut = 1.0, xfadeMs = -1.0;

    // Check active zone or saved SampleEditSettings first, then embedded WAV/AIFF metadata
    if (selectedZoneIndex >= 0 && selectedZoneIndex < static_cast<int>(zones.size()) &&
        juce::File(zones[selectedZoneIndex].filePath) == file &&
        (zones[selectedZoneIndex].isLooping || zones[selectedZoneIndex].loopMarkersSet))
    {
        const auto& sz = zones[selectedZoneIndex];
        initLoop = true;
        hasLoopRegion = true;
        loopIn = sz.loopInRatio;
        loopOut = sz.loopOutRatio;
        xfadeMs = (sz.loopCrossfadeMs > 0.0) ? sz.loopCrossfadeMs : 25.0;
    }
    else
    {
        SampleEditSettings saved;
        if (audioEngine.getSampleEditSettings(file.getFullPathName(), saved) && (saved.isLooping || saved.loopMarkersSet))
        {
            initLoop = true;
            hasLoopRegion = true;
            loopIn = saved.loopInRatio;
            loopOut = saved.loopOutRatio;
            xfadeMs = (saved.loopCrossfadeMs > 0.0) ? saved.loopCrossfadeMs : 25.0;
        }
        else
        {
            double metaIn = 0.0, metaOut = 1.0, metaXf = 0.0;
            bool metaHasLoop = false;
            int metaRoot = -1;
            if (audioEngine.extractMetadataLoopAndRoot(file, reader.get(), metaIn, metaOut, metaXf, metaHasLoop, metaRoot))
            {
                if (metaHasLoop)
                {
                    initLoop = true;
                    hasLoopRegion = true;
                    loopIn = metaIn;
                    loopOut = metaOut;
                    xfadeMs = (metaXf > 0.0) ? metaXf : 25.0;
                }
            }
        }
    }

    LorisResynthesisDialog::showDialog(this, file, buf, sr, detectedRoot, [this](const std::vector<ResynthesizedZone>& generatedZones) {
        applyResynthesizedZones(generatedZones);
    }, initLoop, hasLoopRegion, loopIn, loopOut, xfadeMs, &audioEngine);
}

void SampleMapComponent::applyResynthesizedZones(const std::vector<ResynthesizedZone>& generatedZones)
{
    if (generatedZones.empty()) return;

    const int placementMode = generatedZones.front().mapPlacementMode;
    if (placementMode == 0)
        clearAllZones();

    bool anyLooped = false;
    const size_t firstInsertedIdx = zones.size();

    for (const auto& gz : generatedZones)
    {
        if (gz.audioFile.existsAsFile())
        {
            const juce::String gzPath = gz.audioFile.getFullPathName();
            if (gz.isLooping || gz.loopMarkersSet)
            {
                SampleEditSettings es;
                es.loopInRatio = gz.loopInRatio;
                es.loopOutRatio = gz.loopOutRatio;
                es.loopCrossfadeMs = gz.loopCrossfadeMs;
                es.loopMarkersSet = gz.loopMarkersSet;
                es.isLooping = gz.isLooping;
                audioEngine.setSampleEditSettings(gzPath, es);
                anyLooped = true;
            }

            audioEngine.loadFile(gz.audioFile, false, true);

            SampleMapZone z;
            z.filePath = gzPath;
            z.sampleName = gz.sampleName;
            z.rootNote = gz.rootNote;
            z.keyLow = gz.keyLow;
            z.keyHigh = gz.keyHigh;
            z.velLow = gz.velLow;
            z.velHigh = gz.velHigh;
            z.roundRobinIndex = std::max(1, gz.roundRobinIndex);
            z.isReleaseTrigger = gz.isReleaseTrigger;
            z.outputBus = instrumentOutputBus;
            z.fineTuneCents = juce::jlimit(-100.0f, 100.0f, gz.fineTuneCents);
            z.gainDb = gz.isReleaseTrigger ? -6.0f : 0.0f;
            z.attackMs = globalAttackMs;
            z.decayMs = globalDecayMs;
            z.sustainLevel = globalSustainLevel;
            z.releaseMs = globalReleaseMs;
            z.loopInRatio = gz.loopInRatio;
            z.loopOutRatio = gz.loopOutRatio;
            z.loopCrossfadeMs = gz.loopCrossfadeMs;
            z.loopMarkersSet = gz.loopMarkersSet;
            z.isLooping = gz.isLooping;
            z.isSelected = false;

            zones.push_back(z);
        }
    }

    if (anyLooped)
    {
        oneShotSetting = false;
        loopingSetting = true;
        oneShotButton.setToggleState(false, juce::dontSendNotification);
        oneShotButton.setButtonText("One Shot: OFF");
        loopButton.setToggleState(true, juce::dontSendNotification);
        loopButton.setButtonText("Loop: ON");
        if (activeRackSlotIndex < 0)
        {
            audioEngine.setOneShotEnabled(false);
            audioEngine.setLooping(true);
        }
    }

    if (firstInsertedIdx < zones.size())
    {
        selectedZoneIndex = static_cast<int>(firstInsertedIdx);
        selectedZoneIndices.clear();
        selectedZoneIndices.insert(selectedZoneIndex);
        zones[firstInsertedIdx].isSelected = true;
    }

    rebuildZoneFilterOptions();
    resized();
    repaint();
    if (onStateChanged) onStateChanged();
}

void SampleMapComponent::showInstrumentPresetMenu()
{
    juce::PopupMenu menu;
    const auto bundled = instrumentView.getState().bundledPresetPaths;
    const int activeBundledIdx = instrumentView.getState().activeBundledPresetIndex;
    if (bundled.size() > 1)
    {
        menu.addSectionHeader("Bundled Instrument Presets (" + juce::String(bundled.size()) + ")");
        for (int i = 0; i < bundled.size(); ++i)
        {
            const juce::String& ref = bundled[i];
            const bool isSf2Ref = SoundFont2Format::isPresetRef(ref);
            const juce::String label = isSf2Ref
                                           ? SoundFont2Format::getDisplayNameForPresetRef(ref)
                                           : juce::File(ref).getFileNameWithoutExtension();
            const bool exists = isSf2Ref
                                    ? SoundFont2Format::presetRefFileExists(ref)
                                    : juce::File(ref).existsAsFile();
            menu.addItem(1000 + i,
                         juce::String(i + 1) + ". " + label,
                         exists,
                         i == activeBundledIdx);
        }
        menu.addSeparator();
        menu.addSectionHeader("OWMB Envelope & Velocity Profiles");
    }

    menu.addItem(1, "Piano (Pitch Track, Soft Vel, 350ms Release, 18% Reverb)");
    menu.addItem(2, "Drum Kit (One-Shot, No Pitch Track, Punchy 5% Reverb)");
    menu.addItem(3, "Synth Lead / Bass (Pitch Track, Snappy 160ms Release)");
    menu.addItem(4, "Lush Pad / Strings (Pitch Track, 180ms Attack, 900ms Release, 30% Reverb)");

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&instrumentPresetButton),
        [this, bundled](int id)
        {
            if (id <= 0) return;

            if (id >= 1000 && (id - 1000) < bundled.size())
            {
                const int chosenIdx = id - 1000;
                switchBundledPreset(chosenIdx, juce::File(bundled[chosenIdx]));
                return;
            }

            bool pitchTrack = true;
            bool oneShot = false;
            float atk = 5.0f, dec = 200.0f, sus = 1.0f, rel = 200.0f, rev = 0.12f;
            int velPreset = 0;

            if (id == 1)      { pitchTrack = true;  oneShot = false; atk = 2.0f;   dec = 600.0f; sus = 0.85f; rel = 350.0f; rev = 0.18f; velPreset = 1; }
            else if (id == 2) { pitchTrack = false; oneShot = true;  atk = 0.0f;   dec = 100.0f; sus = 1.00f; rel = 150.0f; rev = 0.05f; velPreset = 0; }
            else if (id == 3) { pitchTrack = true;  oneShot = false; atk = 3.0f;   dec = 200.0f; sus = 1.00f; rel = 160.0f; rev = 0.10f; velPreset = 0; }
            else if (id == 4) { pitchTrack = true;  oneShot = false; atk = 180.0f; dec = 450.0f; sus = 0.90f; rel = 900.0f; rev = 0.30f; velPreset = 1; }

            pitchTrackingSetting = pitchTrack;
            oneShotSetting = oneShot;
            if (activeRackSlotIndex < 0)
            {
                audioEngine.setPitchTrackingEnabled(pitchTrack);
                audioEngine.setOneShotEnabled(oneShot);
            }
            pitchTrackButton.setToggleState(pitchTrack, juce::dontSendNotification);
            pitchTrackButton.setButtonText(pitchTrack ? "Pitch Track: ON" : "Pitch Track: OFF");

            oneShotButton.setToggleState(oneShot, juce::dontSendNotification);
            oneShotButton.setButtonText(oneShot ? "One Shot: ON" : "One Shot: OFF");

            globalAttackMs = atk;
            globalDecayMs = dec;
            globalSustainLevel = sus;
            globalReleaseMs = rel;
            audioEngine.setSamplerReverbAmount(rev);
            applyVelocityPreset(velPreset);

            for (auto& z : zones)
            {
                if (!z.isReleaseTrigger)
                {
                    z.attackMs = atk;
                    z.decayMs = dec;
                    z.sustainLevel = sus;
                    z.releaseMs = rel;
                }
            }

            if (onStateChanged) onStateChanged();
            repaint();
            ToastOverlay::show("Applied Instrument Preset");
        });
}

bool SampleMapComponent::isZoneVisibleInGrid(const SampleMapZone& z) const
{
    const int filterId = zoneFilterBox.getSelectedId();
    if (filterId <= 1) return true; // All
    if (filterId == 2) return !z.isReleaseTrigger; // Note-On Only
    if (filterId == 3) return z.isReleaseTrigger;  // Release Only
    if (filterId >= 100) return z.roundRobinIndex == (filterId - 100);
    return true;
}

void SampleMapComponent::rebuildZoneFilterOptions()
{
    const int prevId = zoneFilterBox.getSelectedId() > 0 ? zoneFilterBox.getSelectedId() : 1;

    std::set<int> rrGroups;
    int releaseCount = 0;
    for (const auto& z : zones)
    {
        rrGroups.insert(std::max(1, z.roundRobinIndex));
        if (z.isReleaseTrigger)
            ++releaseCount;
    }

    zoneFilterBox.clear(juce::dontSendNotification);
    zoneFilterBox.addItem("Show: All (" + juce::String(zones.size()) + ")", 1);
    zoneFilterBox.addItem("Show: Note-On Only", 2);
    zoneFilterBox.addItem("Show: Release Only (" + juce::String(releaseCount) + ")", 3);

    if (rrGroups.size() > 1 || (rrGroups.size() == 1 && *rrGroups.begin() > 1))
    {
        zoneFilterBox.addSeparator();
        for (int rr : rrGroups)
            zoneFilterBox.addItem("Show: RR " + juce::String(rr), 100 + rr);
    }

    if (zoneFilterBox.indexOfItemId(prevId) >= 0)
        zoneFilterBox.setSelectedId(prevId, juce::dontSendNotification);
    else
        zoneFilterBox.setSelectedId(1, juce::dontSendNotification);
}

void SampleMapComponent::exportZonesAsMidiPattern()
{
    if (zones.empty())
    {
        ToastOverlay::show("No zones mapped to export as MIDI", true);
        return;
    }

    auto chooser = std::make_shared<juce::FileChooser>(
        "Export Zones as MIDI Pattern",
        juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile("sample_map_pattern.mid"),
        "*.mid");

    juce::Component::SafePointer<SampleMapComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto target = fc.getResult();
        if (target == juce::File()) return;
        if (!target.hasFileExtension("mid") && !target.hasFileExtension("midi"))
            target = target.withFileExtension("mid");

        juce::MidiMessageSequence seq;
        const int tpq = 480;
        seq.addEvent(juce::MidiMessage::tempoMetaEvent(500000), 0.0); // 120 BPM

        const int stepTicks = tpq / 2; // 1/8th note per zone
        const int durTicks = tpq / 2 - 20;
        const int ch = safeThis->midiChannelSetting > 0 ? safeThis->midiChannelSetting : 1;

        int step = 0;
        for (const auto& z : safeThis->zones)
        {
            if (z.isReleaseTrigger || z.filePath.isEmpty())
                continue;
            const double onTick = static_cast<double>(step * stepTicks);
            const double offTick = onTick + static_cast<double>(durTicks);
            const int vel = juce::jlimit(1, 127, (z.velLow + z.velHigh) / 2);
            seq.addEvent(juce::MidiMessage::noteOn(ch, z.rootNote, static_cast<juce::uint8>(vel)), onTick);
            seq.addEvent(juce::MidiMessage::noteOff(ch, z.rootNote), offTick);
            ++step;
        }
        seq.updateMatchedPairs();

        juce::MidiFile mf;
        mf.setTicksPerQuarterNote(tpq);
        mf.addTrack(seq);

        target.deleteFile();
        juce::FileOutputStream fos(target);
        if (fos.openedOk() && mf.writeTo(fos))
            ToastOverlay::show("Exported MIDI pattern: " + target.getFileName());
        else
            ToastOverlay::show("Failed to write MIDI file", true);
    });
}

void SampleMapComponent::showSamplesMenu()
{
    juce::PopupMenu menu;
    const bool hasSelection = (selectedZoneIndex >= 0 && selectedZoneIndex < static_cast<int>(zones.size()));
    const bool hasZones = !zones.empty();
    menu.addItem(1, TRANS("Add Sample(s) to Map..."));
    menu.addItem(2, TRANS("Loris Resynthesis..."));

    juce::PopupMenu rrSub;
    rrSub.addItem(10, TRANS("+1 RR Take per Sample (All Zones)"), hasZones);
    rrSub.addItem(11, TRANS("+2 RR Takes per Sample (All Zones)"), hasZones);
    rrSub.addItem(12, TRANS("+3 RR Takes per Sample (All Zones)"), hasZones);
    rrSub.addSeparator();
    rrSub.addItem(13, TRANS("+1 RR Take (Only Zones Without RR)"), hasZones);
    rrSub.addItem(14, TRANS("+2 RR Takes (Only Zones Without RR)"), hasZones);
    rrSub.addSeparator();
    rrSub.addSectionHeader(TRANS("Pitch Detune (± cents)"));
    rrSub.addItem(20, TRANS("Off (0 cents)"), true, lorisRrDetuneCents < 0.5f);
    rrSub.addItem(21, TRANS("Subtle (±2 cents)"), true, std::abs(lorisRrDetuneCents - 2.0f) < 0.5f);
    rrSub.addItem(22, TRANS("Natural (±4 cents)"), true, std::abs(lorisRrDetuneCents - 4.0f) < 0.5f);
    rrSub.addItem(23, TRANS("Organic (±8 cents)"), true, std::abs(lorisRrDetuneCents - 8.0f) < 0.5f);
    rrSub.addItem(24, TRANS("Wide (±15 cents)"), true, std::abs(lorisRrDetuneCents - 15.0f) < 0.5f);
    menu.addSubMenu(TRANS("Generate RR Groups (Loris, per sample)"), rrSub, hasZones);

    juce::PopupMenu wtSub;
    wtSub.addItem(30, TRANS("Combined Morphing Wavetable (.wav, By Pitch)..."), hasZones);
    wtSub.addItem(31, TRANS("Combined Morphing Wavetable (.wav, By Velocity)..."), hasZones);
    wtSub.addItem(32, TRANS("Per-Sample Wavetables (Folder of .wav)..."), hasZones);
    menu.addSubMenu(TRANS("Convert Map to Wavetable (2048 smp/frame)"), wtSub, hasZones);

    menu.addSeparator();
    menu.addItem(3, TRANS("Delete Selected Zone"), hasSelection);

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&samplesMenuBtn),
        [this](int result)
        {
            switch (result)
            {
                case 1: addSampleButton.triggerClick(); break;
                case 2: lorisResynthButton.triggerClick(); break;
                case 3: deleteSelectedButton.triggerClick(); break;
                case 10: generateLorisRoundRobinGroups(1, false, lorisRrDetuneCents); break;
                case 11: generateLorisRoundRobinGroups(2, false, lorisRrDetuneCents); break;
                case 12: generateLorisRoundRobinGroups(3, false, lorisRrDetuneCents); break;
                case 13: generateLorisRoundRobinGroups(1, true, lorisRrDetuneCents); break;
                case 14: generateLorisRoundRobinGroups(2, true, lorisRrDetuneCents); break;
                case 20: lorisRrDetuneCents = 0.0f; break;
                case 21: lorisRrDetuneCents = 2.0f; break;
                case 22: lorisRrDetuneCents = 4.0f; break;
                case 23: lorisRrDetuneCents = 8.0f; break;
                case 24: lorisRrDetuneCents = 15.0f; break;
                case 30: convertMapToWavetable(0); break;
                case 31: convertMapToWavetable(1); break;
                case 32: convertMapToWavetable(2); break;
                default: break;
            }
        });
}

void SampleMapComponent::showAutoMapMenu()
{
    juce::PopupMenu menu;
    const bool hasZones = !zones.empty();
    menu.addItem(1, TRANS("Auto Map by Pitch"), hasZones);
    menu.addItem(2, TRANS("Auto Map Chromatically"), hasZones);
    menu.addItem(3, TRANS("Auto Map Velocity Layers"), hasZones);
    menu.addItem(4, TRANS("Auto Map Round Robin Groups"), hasZones);
    menu.addSeparator();
    juce::PopupMenu rrSub;
    rrSub.addItem(10, TRANS("+1 RR Take per Sample (All Zones)"), hasZones);
    rrSub.addItem(11, TRANS("+2 RR Takes per Sample (All Zones)"), hasZones);
    rrSub.addItem(12, TRANS("+3 RR Takes per Sample (All Zones)"), hasZones);
    rrSub.addSeparator();
    rrSub.addItem(13, TRANS("+1 RR Take (Only Zones Without RR)"), hasZones);
    rrSub.addItem(14, TRANS("+2 RR Takes (Only Zones Without RR)"), hasZones);
    rrSub.addSeparator();
    rrSub.addSectionHeader(TRANS("Pitch Detune (± cents)"));
    rrSub.addItem(20, TRANS("Off (0 cents)"), true, lorisRrDetuneCents < 0.5f);
    rrSub.addItem(21, TRANS("Subtle (±2 cents)"), true, std::abs(lorisRrDetuneCents - 2.0f) < 0.5f);
    rrSub.addItem(22, TRANS("Natural (±4 cents)"), true, std::abs(lorisRrDetuneCents - 4.0f) < 0.5f);
    rrSub.addItem(23, TRANS("Organic (±8 cents)"), true, std::abs(lorisRrDetuneCents - 8.0f) < 0.5f);
    rrSub.addItem(24, TRANS("Wide (±15 cents)"), true, std::abs(lorisRrDetuneCents - 15.0f) < 0.5f);
    menu.addSubMenu(TRANS("Generate RR Groups (Loris, per sample)"), rrSub, hasZones);

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&autoMapMenuBtn),
        [this](int result)
        {
            switch (result)
            {
                case 1: autoMapPitchButton.triggerClick(); break;
                case 2: autoMapChromaticButton.triggerClick(); break;
                case 3: autoMapVelButton.triggerClick(); break;
                case 4: autoMapRRButton.triggerClick(); break;
                case 10: generateLorisRoundRobinGroups(1, false, lorisRrDetuneCents); break;
                case 11: generateLorisRoundRobinGroups(2, false, lorisRrDetuneCents); break;
                case 12: generateLorisRoundRobinGroups(3, false, lorisRrDetuneCents); break;
                case 13: generateLorisRoundRobinGroups(1, true, lorisRrDetuneCents); break;
                case 14: generateLorisRoundRobinGroups(2, true, lorisRrDetuneCents); break;
                case 20: lorisRrDetuneCents = 0.0f; break;
                case 21: lorisRrDetuneCents = 2.0f; break;
                case 22: lorisRrDetuneCents = 4.0f; break;
                case 23: lorisRrDetuneCents = 8.0f; break;
                case 24: lorisRrDetuneCents = 15.0f; break;
                default: break;
            }
        });
}

void SampleMapComponent::showFileMenu()
{
    juce::PopupMenu menu;
    const bool hasZones = !zones.empty();
    menu.addItem(1, TRANS("Load Sample Map..."));
    menu.addItem(2, TRANS("Load Map from URL..."));
    menu.addSeparator();
    menu.addItem(3, TRANS("Save / Export Sample Map..."), hasZones);
    menu.addItem(4, TRANS("Export Bundle / ZIP..."), hasZones);
    juce::PopupMenu wtSub;
    wtSub.addItem(10, TRANS("Combined Morphing Wavetable (.wav, By Pitch)..."), hasZones);
    wtSub.addItem(11, TRANS("Combined Morphing Wavetable (.wav, By Velocity)..."), hasZones);
    wtSub.addItem(12, TRANS("Per-Sample Wavetables (Folder of .wav)..."), hasZones);
    menu.addSubMenu(TRANS("Convert Map to Wavetable (2048 smp/frame)"), wtSub, hasZones);
    menu.addSeparator();
    menu.addItem(5, TRANS("Clear All Zones"), hasZones);

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&fileMenuBtn),
        [this](int result)
        {
            switch (result)
            {
                case 1: loadMapButton.triggerClick(); break;
                case 2: urlImportButton.triggerClick(); break;
                case 3: saveMapButton.triggerClick(); break;
                case 4: exportZipButton.triggerClick(); break;
                case 5: clearMapButton.triggerClick(); break;
                case 10: convertMapToWavetable(0); break;
                case 11: convertMapToWavetable(1); break;
                case 12: convertMapToWavetable(2); break;
                default: break;
            }
        });
}

void SampleMapComponent::showPlaybackMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, roundRobinButton.getButtonText() + "  (Click to Cycle)");
    menu.addSeparator();
    menu.addItem(2, TRANS("Pitch Track"), true, pitchTrackButton.getToggleState());
    menu.addItem(3, TRANS("One Shot"), true, oneShotButton.getToggleState());
    menu.addItem(4, TRANS("Loop"), true, loopButton.getToggleState());
    menu.addItem(5, TRANS("Random Loop"), true, randomLoopButton.getToggleState());

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&playbackMenuBtn),
        [this](int result)
        {
            switch (result)
            {
                case 1: roundRobinButton.triggerClick(); break;
                case 2: pitchTrackButton.triggerClick(); break;
                case 3: oneShotButton.triggerClick(); break;
                case 4: loopButton.triggerClick(); break;
                case 5: randomLoopButton.triggerClick(); break;
                default: break;
            }
        });
}

void SampleMapComponent::showToolsMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, TRANS("FX Rack"));
    menu.addItem(2, TRANS("Instrument View"), true, instrumentModeActive);
    menu.addSeparator();
    if (juce::JUCEApplicationBase::isStandaloneApp())
        menu.addItem(3, TRANS("Auto Sample..."));
    menu.addItem(4, TRANS("AI Kit & Preset Builder..."));

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&toolsMenuBtn),
        [this](int result)
        {
            switch (result)
            {
                case 1: openFxRackButton.triggerClick(); break;
                case 2: instrumentModeButton.triggerClick(); break;
                case 3: autoSampleButton.triggerClick(); break;
                case 4: aiKitButton.triggerClick(); break;
                default: break;
            }
        });
}

} // namespace openwav


