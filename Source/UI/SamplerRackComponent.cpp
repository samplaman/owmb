#include "SamplerRackComponent.h"
#include "SampleMapComponent.h"
#include "ToastOverlay.h"
#include "../Models/SoundFont2Format.h"
#include <cmath>
#include <algorithm>

namespace openwav
{

namespace
{
static const char* kSlotAccentPalette[8] = {
    "FF00D4FF", "FF10B981", "FFF59E0B", "FFA855F7",
    "FFEC4899", "FF3B82F6", "FF14B8A6", "FFF97316"
};

juce::String makeUniqueSlotId()
{
    return "slot_" + juce::Uuid().toString().substring(0, 8);
}

juce::String inferMapDisplayName(const SampleMapState& map, const juce::String& fallback)
{
    if (map.instrument.instrumentName.isNotEmpty()
        && map.instrument.instrumentName != "Custom Instrument")
    {
        return map.instrument.instrumentName;
    }
    if (!map.zones.empty())
    {
        const auto& z0 = map.zones.front();
        juce::String base = z0.sampleName.isNotEmpty()
            ? juce::File(z0.sampleName).getFileNameWithoutExtension()
            : juce::File(z0.filePath).getFileNameWithoutExtension();
        if (base.isNotEmpty())
            return (map.zones.size() > 1) ? (base + " (" + juce::String(map.zones.size()) + "z)") : base;
    }
    return fallback;
}
} // namespace

// ─────────────────────────────────────────────────────────────────────────────
//  SamplerRackUnitComponent
// ─────────────────────────────────────────────────────────────────────────────
SamplerRackUnitComponent::SamplerRackUnitComponent(SamplerRackComponent& ownerRack,
                                                   OpenWavAudioProcessor& processor,
                                                   AudioEngine& engine,
                                                   int unitIndex,
                                                   int totalUnits,
                                                   bool isEditingActiveSlot)
    : owner(ownerRack),
      audioProcessor(processor),
      audioEngine(engine),
      slotIdx(unitIndex),
      totalCount(totalUnits),
      activeInEditor(isEditingActiveSlot)
{
    foldBtn.setComponentID("iconOnlyBtn");
    foldBtn.setTooltip("Fold / Expand this SampleMap instrument in the Sampler Rack");
    foldBtn.onClick = [this] {
        if (isSyncing) return;
        currentSlot.collapsed = !currentSlot.collapsed;
        foldBtn.setButtonText(currentSlot.collapsed ? "Expand Unit" : "Collapse Unit");
        owner.updateSlotState(slotIdx, currentSlot, true);
    };
    addAndMakeVisible(foldBtn);

    slotIndexLabel.setJustificationType(juce::Justification::centred);
    slotIndexLabel.setFont(OpenWavLookAndFeel::getMonoFont(11.0f));
    slotIndexLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(slotIndexLabel);

    nameEditor.setEditable(false, true, false);
    nameEditor.setJustificationType(juce::Justification::centredLeft);
    nameEditor.setFont(OpenWavLookAndFeel::getBodyFont(12.5f, true));
    nameEditor.setColour(juce::Label::textColourId, juce::Colours::white);
    nameEditor.setColour(juce::Label::backgroundColourId, OpenWavLookAndFeel::bgDark.withAlpha(0.55f));
    nameEditor.setTooltip("Double-click to rename this Sampler Rack instrument");
    nameEditor.onTextChange = [this] {
        if (isSyncing) return;
        juce::String txt = nameEditor.getText().trim();
        if (txt.isEmpty())
            txt = "Sampler " + juce::String(slotIdx + 1);
        currentSlot.name = txt;
        nameEditor.setText(txt, juce::dontSendNotification);
        owner.updateSlotState(slotIdx, currentSlot, false);
    };
    addAndMakeVisible(nameEditor);

    bundledPresetCombo.setTooltip("Switch between presets bundled inside this SF2 / DecentSampler / ZIP instrument");
    bundledPresetCombo.onChange = [this] {
        if (isSyncing) return;
        const int chosenIdx = bundledPresetCombo.getSelectedId() - 1;
        if (chosenIdx >= 0 && chosenIdx < currentSlot.sampleMap.instrument.bundledPresetPaths.size()
            && chosenIdx != currentSlot.sampleMap.instrument.activeBundledPresetIndex)
        {
            owner.switchSlotBundledPreset(slotIdx, chosenIdx);
        }
    };
    addChildComponent(bundledPresetCombo);

    // MIDI Input Channel Selector (Omni or Ch 1..16)
    midiChannelCombo.addItem("MIDI: Omni", 1);
    for (int ch = 1; ch <= 16; ++ch)
        midiChannelCombo.addItem("MIDI: Ch " + juce::String(ch), ch + 1);
    midiChannelCombo.setTooltip("Select which incoming MIDI Channel triggers this instrument");
    midiChannelCombo.onChange = [this] {
        if (isSyncing) return;
        const int id = midiChannelCombo.getSelectedId();
        if (id >= 1 && id <= 17)
        {
            currentSlot.midiChannel = id - 1;
            currentSlot.sampleMap.midiChannel = currentSlot.midiChannel;
            owner.updateSlotState(slotIdx, currentSlot, false);
        }
    };
    addAndMakeVisible(midiChannelCombo);

    // Per-Instrument DAW Stereo Output Track Selector (Out 1-2 .. Out 15-16)
    outputBusCombo.setTooltip("Route this entire instrument to a stereo output track (Out 1-2 through Out 15-16)");
    outputBusCombo.onChange = [this] {
        if (isSyncing) return;
        const int id = outputBusCombo.getSelectedId();
        if (id >= 1 && id <= AudioEngine::MaxOutputBuses)
        {
            currentSlot.outputBus = id - 1;
            currentSlot.sampleMap.outputBus = currentSlot.outputBus;
            owner.updateSlotState(slotIdx, currentSlot, false);
        }
    };
    addAndMakeVisible(outputBusCombo);

    muteBtn.setClickingTogglesState(true);
    muteBtn.setTooltip("Mute this instrument");
    muteBtn.setColour(juce::TextButton::buttonOnColourId, OpenWavLookAndFeel::favoriteRed.withAlpha(0.85f));
    muteBtn.onClick = [this] {
        if (isSyncing) return;
        currentSlot.muted = muteBtn.getToggleState();
        owner.updateSlotState(slotIdx, currentSlot, false);
        repaint();
    };
    addAndMakeVisible(muteBtn);

    soloBtn.setClickingTogglesState(true);
    soloBtn.setTooltip("Solo this instrument");
    soloBtn.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xFFD97706));
    soloBtn.onClick = [this] {
        if (isSyncing) return;
        currentSlot.soloed = soloBtn.getToggleState();
        owner.updateSlotState(slotIdx, currentSlot, false);
        repaint();
    };
    addAndMakeVisible(soloBtn);

    noteOffBtn.setClickingTogglesState(true);
    noteOffBtn.setTooltip("Trigger on Note-Off Only: when enabled, this sampler plays only when keys are released (default: OFF)");
    noteOffBtn.setColour(juce::TextButton::buttonOnColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.75f));
    noteOffBtn.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
    noteOffBtn.onClick = [this] {
        if (isSyncing) return;
        currentSlot.triggerOnNoteOff = noteOffBtn.getToggleState();
        currentSlot.sampleMap.triggerOnNoteOff = currentSlot.triggerOnNoteOff;
        owner.updateSlotState(slotIdx, currentSlot, false);
        repaint();
    };
    addAndMakeVisible(noteOffBtn);

    loopPtsBtn.setClickingTogglesState(true);
    loopPtsBtn.setTooltip("Loop Points: enable or disable embedded WAV/SFZ/zone loop points for this sampler (default: OFF)");
    loopPtsBtn.setColour(juce::TextButton::buttonOnColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.75f));
    loopPtsBtn.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
    loopPtsBtn.onClick = [this] {
        if (isSyncing) return;
        currentSlot.useLoopPoints = loopPtsBtn.getToggleState();
        currentSlot.sampleMap.useLoopPoints = currentSlot.useLoopPoints;
        owner.updateSlotState(slotIdx, currentSlot, false);
        repaint();
    };
    addAndMakeVisible(loopPtsBtn);

    loadMapBtn.setTooltip("Load a .owmap, .dspreset, .sfz, .sf2, .exs, .adv, .xpm, .multisample, or .zip instrument into this slot");
    loadMapBtn.onClick = [this] { owner.loadMapFileIntoSlot(slotIdx); };
    addAndMakeVisible(loadMapBtn);

    editMapBtn.setTooltip("Unfold into the Sample Map Editor to edit keyzones, velocity layers, and round-robins");
    editMapBtn.onClick = [this] { owner.openSlotInSampleMapEditor(slotIdx); };
    addAndMakeVisible(editMapBtn);

    moveUpBtn.setComponentID("iconOnlyBtn");
    moveUpBtn.setTooltip("Move Instrument Up");
    moveUpBtn.onClick = [this] { owner.moveSlot(slotIdx, slotIdx - 1); };
    addAndMakeVisible(moveUpBtn);

    moveDownBtn.setComponentID("iconOnlyBtn");
    moveDownBtn.setTooltip("Move Instrument Down");
    moveDownBtn.onClick = [this] { owner.moveSlot(slotIdx, slotIdx + 1); };
    addAndMakeVisible(moveDownBtn);

    deleteBtn.setComponentID("iconOnlyBtn");
    deleteBtn.setTooltip("Remove Instrument from Rack");
    deleteBtn.onClick = [this] { owner.removeSlot(slotIdx); };
    addAndMakeVisible(deleteBtn);

    OpenWavLookAndFeel::groupButtons({ &moveUpBtn, &moveDownBtn, &deleteBtn });

    // Setup 5 Studio Rotary Knobs (matching PerformanceComponent Effects Rack)
    auto initRotary = [this](int idx, const juce::String& name, double minV, double maxV, double stepV, double defV) {
        auto& k = paramKnobs[static_cast<size_t>(idx)];
        k.title.setText(name, juce::dontSendNotification);
        k.title.setJustificationType(juce::Justification::centred);
        k.title.setFont(OpenWavLookAndFeel::getBodyFont(9.5f, true));
        k.title.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
        addAndMakeVisible(k.title);

        k.knob.setLookAndFeel(&unitKnobLnf);
        k.knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k.knob.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        k.knob.setRange(minV, maxV, stepV);
        k.knob.setDoubleClickReturnValue(true, defV);
        addAndMakeVisible(k.knob);

        k.readout.setJustificationType(juce::Justification::centred);
        k.readout.setFont(OpenWavLookAndFeel::getMonoFont(10.0f));
        k.readout.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
        addAndMakeVisible(k.readout);
    };

    initRotary(0, "GAIN", -36.0, 12.0, 0.5, 0.0);
    paramKnobs[0].knob.onValueChange = [this] {
        if (isSyncing) return;
        const float v = static_cast<float>(paramKnobs[0].knob.getValue());
        currentSlot.gainDb = v;
        paramKnobs[0].readout.setText((v >= 0.05f ? "+" : "") + juce::String(v, 1) + " dB", juce::dontSendNotification);
        owner.updateSlotState(slotIdx, currentSlot, false);
    };

    initRotary(1, "PAN", -100.0, 100.0, 1.0, 0.0);
    paramKnobs[1].knob.onValueChange = [this] {
        if (isSyncing) return;
        const int pct = juce::roundToInt(paramKnobs[1].knob.getValue());
        currentSlot.pan = juce::jlimit(-1.0f, 1.0f, static_cast<float>(pct) / 100.0f);
        paramKnobs[1].readout.setText(pct == 0 ? "C" : (pct < 0 ? "L" + juce::String(-pct) : "R" + juce::String(pct)),
                                      juce::dontSendNotification);
        owner.updateSlotState(slotIdx, currentSlot, false);
    };

    initRotary(2, "TRANSPOSE", -24.0, 24.0, 1.0, 0.0);
    paramKnobs[2].knob.onValueChange = [this] {
        if (isSyncing) return;
        const int st = juce::roundToInt(paramKnobs[2].knob.getValue());
        currentSlot.transposeSemitones = st;
        paramKnobs[2].readout.setText((st > 0 ? "+" : "") + juce::String(st) + " st", juce::dontSendNotification);
        owner.updateSlotState(slotIdx, currentSlot, false);
    };

    initRotary(3, "ATTACK", 0.0, 2000.0, 1.0, 5.0);
    paramKnobs[3].knob.setSkewFactorFromMidPoint(120.0);
    paramKnobs[3].knob.onValueChange = [this] {
        if (isSyncing) return;
        const float atk = static_cast<float>(paramKnobs[3].knob.getValue());
        currentSlot.sampleMap.globalAttackMs = atk;
        for (auto& z : currentSlot.sampleMap.zones)
            if (!z.isReleaseTrigger) z.attackMs = atk;
        const float mappedNorm = juce::jlimit(0.0f, 1.0f, (atk - 1.0f) / 1999.0f);
        for (auto& k : currentSlot.sampleMap.instrument.knobs)
        {
            for (const auto& t : k.targets)
            {
                if (t.targetKind == 0 && t.paramId == "attackMs" && std::abs(t.maxRange - t.minRange) > 1e-5f)
                {
                    const float eff = juce::jlimit(0.0f, 1.0f, (mappedNorm - t.minRange) / (t.maxRange - t.minRange));
                    k.value = t.inverted ? (1.0f - eff) : eff;
                    break;
                }
            }
        }
        paramKnobs[3].readout.setText(juce::String(juce::roundToInt(atk)) + " ms", juce::dontSendNotification);
        owner.updateSlotState(slotIdx, currentSlot, false);
    };

    initRotary(4, "RELEASE", 5.0, 5000.0, 5.0, 200.0);
    paramKnobs[4].knob.setSkewFactorFromMidPoint(400.0);
    paramKnobs[4].knob.onValueChange = [this] {
        if (isSyncing) return;
        const float rel = static_cast<float>(paramKnobs[4].knob.getValue());
        currentSlot.sampleMap.globalReleaseMs = rel;
        for (auto& z : currentSlot.sampleMap.zones)
            if (!z.isReleaseTrigger) z.releaseMs = rel;
        const float mappedNorm = juce::jlimit(0.0f, 1.0f, (rel - 5.0f) / 4995.0f);
        for (auto& k : currentSlot.sampleMap.instrument.knobs)
        {
            for (const auto& t : k.targets)
            {
                if (t.targetKind == 0 && t.paramId == "releaseMs" && std::abs(t.maxRange - t.minRange) > 1e-5f)
                {
                    const float eff = juce::jlimit(0.0f, 1.0f, (mappedNorm - t.minRange) / (t.maxRange - t.minRange));
                    k.value = t.inverted ? (1.0f - eff) : eff;
                    break;
                }
            }
        }
        paramKnobs[4].readout.setText(juce::String(juce::roundToInt(rel)) + " ms", juce::dontSendNotification);
        owner.updateSlotState(slotIdx, currentSlot, false);
    };
}

SamplerRackUnitComponent::~SamplerRackUnitComponent()
{
    for (auto& k : paramKnobs)
        k.knob.setLookAndFeel(nullptr);
}

juce::Colour SamplerRackUnitComponent::getSlotAccent() const
{
    if (currentSlot.accentHex.isNotEmpty())
    {
        auto c = juce::Colour::fromString(currentSlot.accentHex);
        if (c.getAlpha() > 0)
            return c;
    }
    return OpenWavLookAndFeel::accentCyan;
}

void SamplerRackUnitComponent::syncFromSlot(const SamplerRackSlotState& slotState,
                                            int unitIndex,
                                            int totalUnits,
                                            bool isEditingActiveSlot,
                                            int layeredCount)
{
    isSyncing = true;
    currentSlot = slotState;
    currentSlot.outputBus = juce::jlimit(0, AudioEngine::MaxOutputBuses - 1, currentSlot.outputBus);
    slotIdx = unitIndex;
    totalCount = totalUnits;
    layeredPeerCount = std::max(1, layeredCount);
    activeInEditor = isEditingActiveSlot;

    unitKnobLnf.setAccentColour(getSlotAccent());

    foldBtn.setButtonText(currentSlot.collapsed ? "Expand Unit" : "Collapse Unit");
    slotIndexLabel.setText(juce::String::formatted("#%02d", slotIdx + 1), juce::dontSendNotification);
    nameEditor.setText(currentSlot.name, juce::dontSendNotification);

    bundledPresetCombo.clear(juce::dontSendNotification);
    const auto& bundledPresets = currentSlot.sampleMap.instrument.bundledPresetPaths;
    if (bundledPresets.size() > 1)
    {
        const int activePreset = juce::jlimit(0, bundledPresets.size() - 1, currentSlot.sampleMap.instrument.activeBundledPresetIndex);
        for (int pi = 0; pi < bundledPresets.size(); ++pi)
        {
            const juce::String& ref = bundledPresets[pi];
            const juce::String presetLabel = SoundFont2Format::isPresetRef(ref)
                                                 ? SoundFont2Format::getDisplayNameForPresetRef(ref)
                                                 : juce::File(ref).getFileNameWithoutExtension();
            bundledPresetCombo.addItem(juce::String(pi + 1) + "/" + juce::String(bundledPresets.size())
                                       + ": " + presetLabel, pi + 1);
        }
        bundledPresetCombo.setSelectedId(activePreset + 1, juce::dontSendNotification);
        bundledPresetCombo.setVisible(true);
    }
    else
    {
        bundledPresetCombo.setVisible(false);
    }

    midiChannelCombo.setSelectedId(juce::jlimit(0, 16, currentSlot.midiChannel) + 1, juce::dontSendNotification);
    if (layeredPeerCount > 1)
    {
        midiChannelCombo.setTooltip("Layered with " + juce::String(layeredPeerCount - 1)
                                    + " other sampler(s) on the same MIDI channel — notes trigger all layered samplers together");
    }
    else
    {
        midiChannelCombo.setTooltip("Select which incoming MIDI Channel triggers this instrument (set multiple samplers to the same channel to layer them)");
    }

    outputBusCombo.clear(juce::dontSendNotification);
    for (int b = 0; b < AudioEngine::MaxOutputBuses; ++b)
        outputBusCombo.addItem(owner.getOutputBusLabel(b), b + 1);
    outputBusCombo.setSelectedId(currentSlot.outputBus + 1, juce::dontSendNotification);

    muteBtn.setToggleState(currentSlot.muted, juce::dontSendNotification);
    soloBtn.setToggleState(currentSlot.soloed, juce::dontSendNotification);
    noteOffBtn.setToggleState(currentSlot.triggerOnNoteOff, juce::dontSendNotification);
    loopPtsBtn.setToggleState(currentSlot.useLoopPoints, juce::dontSendNotification);
    editMapBtn.setToggleState(activeInEditor, juce::dontSendNotification);

    moveUpBtn.setEnabled(slotIdx > 0);
    moveDownBtn.setEnabled(slotIdx < totalCount - 1);

    paramKnobs[0].knob.setValue(currentSlot.gainDb, juce::dontSendNotification);
    paramKnobs[0].readout.setText((currentSlot.gainDb >= 0.05f ? "+" : "") + juce::String(currentSlot.gainDb, 1) + " dB", juce::dontSendNotification);

    const int panPct = juce::roundToInt(currentSlot.pan * 100.0f);
    paramKnobs[1].knob.setValue(panPct, juce::dontSendNotification);
    paramKnobs[1].readout.setText(panPct == 0 ? "C" : (panPct < 0 ? "L" + juce::String(-panPct) : "R" + juce::String(panPct)), juce::dontSendNotification);

    paramKnobs[2].knob.setValue(currentSlot.transposeSemitones, juce::dontSendNotification);
    paramKnobs[2].readout.setText((currentSlot.transposeSemitones > 0 ? "+" : "") + juce::String(currentSlot.transposeSemitones) + " st", juce::dontSendNotification);

    const float safeAtk = std::isfinite(currentSlot.sampleMap.globalAttackMs)
                              ? juce::jlimit(0.0f, 2000.0f, currentSlot.sampleMap.globalAttackMs)
                              : 5.0f;
    const float safeRel = std::isfinite(currentSlot.sampleMap.globalReleaseMs)
                              ? juce::jlimit(5.0f, 5000.0f, currentSlot.sampleMap.globalReleaseMs)
                              : 200.0f;
    paramKnobs[3].knob.setValue(safeAtk, juce::dontSendNotification);
    paramKnobs[3].readout.setText(juce::String(juce::roundToInt(safeAtk)) + " ms", juce::dontSendNotification);

    paramKnobs[4].knob.setValue(safeRel, juce::dontSendNotification);
    paramKnobs[4].readout.setText(juce::String(juce::roundToInt(safeRel)) + " ms", juce::dontSendNotification);

    const bool showBody = !currentSlot.collapsed;
    for (auto& k : paramKnobs)
    {
        k.title.setVisible(showBody);
        k.knob.setVisible(showBody);
        k.readout.setVisible(showBody);
    }

    isSyncing = false;
    resized();
    repaint();
}

void SamplerRackUnitComponent::updatePeakMeter(float newPeak)
{
    const float next = std::max(newPeak, activityLevel * 0.80f);
    const float clamped = (next < 0.002f) ? 0.0f : juce::jlimit(0.0f, 1.2f, next);
    if (std::abs(clamped - activityLevel) > 0.004f)
    {
        activityLevel = clamped;
        repaint();
    }
}

int SamplerRackUnitComponent::noteAtMiniMapX(float x) const
{
    if (miniMapBounds.isEmpty())
        return 60;
    const float norm = juce::jlimit(0.0f, 1.0f, (x - miniMapBounds.getX()) / std::max(1.0f, miniMapBounds.getWidth()));
    return juce::jlimit(24, 96, 24 + juce::roundToInt(norm * 72.0f));
}

void SamplerRackUnitComponent::mouseDown(const juce::MouseEvent& e)
{
    if (!currentSlot.collapsed && miniMapBounds.contains(e.position))
    {
        if (currentSlot.sampleMap.zones.empty())
        {
            owner.loadMapFileIntoSlot(slotIdx);
            return;
        }
        previewNoteHeld = noteAtMiniMapX(e.position.x);
        audioProcessor.triggerRackSlotNoteOn(slotIdx, previewNoteHeld, 0.85f, false);
        repaint();
    }
}

void SamplerRackUnitComponent::mouseDrag(const juce::MouseEvent& e)
{
    if (previewNoteHeld >= 0 && !currentSlot.collapsed && miniMapBounds.contains(e.position))
    {
        const int newNote = noteAtMiniMapX(e.position.x);
        if (newNote != previewNoteHeld)
        {
            audioProcessor.triggerRackSlotNoteOff(slotIdx, previewNoteHeld, false);
            previewNoteHeld = newNote;
            audioProcessor.triggerRackSlotNoteOn(slotIdx, previewNoteHeld, 0.85f, false);
            repaint();
        }
    }
}

void SamplerRackUnitComponent::mouseUp(const juce::MouseEvent&)
{
    if (previewNoteHeld >= 0)
    {
        audioProcessor.triggerRackSlotNoteOff(slotIdx, previewNoteHeld, false);
        previewNoteHeld = -1;
        repaint();
    }
}

void SamplerRackUnitComponent::paint(juce::Graphics& g)
{
    auto fullBounds = getLocalBounds().toFloat();
    auto bounds = fullBounds.withTrimmedBottom(4.0f);
    const auto accent = getSlotAccent();
    const bool isMuted = currentSlot.muted || !currentSlot.enabled;
    const auto effectiveAccent = isMuted ? accent.withSaturation(0.25f).withAlpha(0.32f) : accent;

    // 0. Deep Multi-Layer 3D Drop Shadow + Extruded Bottom Thickness Lip
    g.setColour(juce::Colours::black.withAlpha(0.68f));
    g.fillRoundedRectangle(bounds.translated(0.0f, 3.5f), 5.0f);
    g.setColour(juce::Colour(6, 6, 7));
    g.fillRoundedRectangle(bounds.translated(0.0f, 2.0f), 5.0f);

    // 1. Dark Sculpted Gunmetal Chassis Gradient (strong overhead 3D lighting)
    juce::ColourGradient chassisGrad(juce::Colour(29, 29, 27), 0.0f, bounds.getY(),
                                     juce::Colour(10, 10, 9), 0.0f, bounds.getBottom(), false);
    chassisGrad.addColour(0.18, juce::Colour(22, 22, 20));
    chassisGrad.addColour(0.75, juce::Colour(13, 13, 12));
    g.setGradientFill(chassisGrad);
    g.fillRoundedRectangle(bounds, 5.0f);

    // Deterministic grunge wear (seeded per slot so it never flickers)
    constexpr float earWidth = 38.0f;
    const auto faceArea = bounds.withTrimmedLeft(earWidth).withTrimmedRight(earWidth);
    {
        g.saveState();
        juce::Path clipPath;
        clipPath.addRoundedRectangle(bounds, 5.0f);
        g.reduceClipRegion(clipPath);

        juce::Random rng(static_cast<juce::int64>(currentSlot.id.hashCode64() ^ 0x5A3C9E21LL));

        // Scuffed brushed metal grain
        for (float y = bounds.getY() + 2.0f; y < bounds.getBottom(); y += 3.0f)
        {
            const float a = 0.015f + rng.nextFloat() * 0.025f;
            g.setColour(rng.nextBool() ? juce::Colours::white.withAlpha(a)
                                       : juce::Colours::black.withAlpha(a * 1.4f));
            g.fillRect(bounds.getX(), y, bounds.getWidth(), 1.0f);
        }

        // Grime / dust / oil smudges
        const int smudgeCount = 7;
        for (int i = 0; i < smudgeCount; ++i)
        {
            const float sx = bounds.getX() + rng.nextFloat() * bounds.getWidth();
            const float sy = bounds.getY() + rng.nextFloat() * bounds.getHeight();
            const float sr = 24.0f + rng.nextFloat() * 58.0f;
            const juce::Colour grimeCol = rng.nextBool()
                ? juce::Colour(10, 9, 8).withAlpha(0.16f + rng.nextFloat() * 0.14f)
                : juce::Colour(68, 56, 40).withAlpha(0.06f + rng.nextFloat() * 0.07f);
            juce::ColourGradient smudge(grimeCol, sx, sy, grimeCol.withAlpha(0.0f), sx + sr, sy + sr * 0.6f, true);
            g.setGradientFill(smudge);
            g.fillEllipse(sx - sr, sy - sr * 0.6f, sr * 2.0f, sr * 1.2f);
        }

        // Fine surface scratches
        const int scratchCount = 14;
        for (int i = 0; i < scratchCount; ++i)
        {
            const float x1 = bounds.getX() + rng.nextFloat() * bounds.getWidth();
            const float y1 = bounds.getY() + rng.nextFloat() * bounds.getHeight();
            const float len = 10.0f + rng.nextFloat() * 44.0f;
            const float angle = (rng.nextFloat() - 0.5f) * 0.35f;
            const float x2 = x1 + std::cos(angle) * len;
            const float y2 = y1 + std::sin(angle) * len;
            g.setColour(juce::Colour(195, 190, 178).withAlpha(0.05f + rng.nextFloat() * 0.08f));
            g.drawLine(x1, y1, x2, y2, 0.7f + rng.nextFloat() * 0.4f);
        }

        // Paint chips & worn bare-metal flecks along top & bottom edges
        const int chipCount = 18;
        for (int i = 0; i < chipCount; ++i)
        {
            const bool onTop = rng.nextBool();
            const float cx = bounds.getX() + rng.nextFloat() * bounds.getWidth();
            const float cy = onTop ? (bounds.getY() + rng.nextFloat() * 3.5f)
                                   : (bounds.getBottom() - rng.nextFloat() * 3.5f);
            const float cw = 1.5f + rng.nextFloat() * 5.0f;
            const float ch = 1.0f + rng.nextFloat() * 2.0f;
            g.setColour(juce::Colour(156, 152, 142).withAlpha(0.16f + rng.nextFloat() * 0.22f));
            g.fillRect(cx, cy, cw, ch);
        }

        // Fine dark grit speckle
        for (int i = 0; i < 65; ++i)
        {
            const float px = bounds.getX() + rng.nextFloat() * bounds.getWidth();
            const float py = bounds.getY() + rng.nextFloat() * bounds.getHeight();
            const float sz = 1.0f + rng.nextFloat() * 1.4f;
            g.setColour(rng.nextBool()
                ? juce::Colour(8, 7, 6).withAlpha(0.18f + rng.nextFloat() * 0.20f)
                : juce::Colour(160, 150, 132).withAlpha(0.04f + rng.nextFloat() * 0.07f));
            g.fillRect(px, py, sz, sz);
        }

        // Corner/edge grime vignette
        juce::ColourGradient edgeTop(juce::Colour(8, 7, 6).withAlpha(0.32f), 0.0f, bounds.getY(),
                                     juce::Colours::transparentBlack, 0.0f, bounds.getY() + 14.0f, false);
        g.setGradientFill(edgeTop);
        g.fillRect(bounds.withHeight(14.0f));
        juce::ColourGradient edgeBot(juce::Colours::transparentBlack, 0.0f, bounds.getBottom() - 16.0f,
                                     juce::Colour(8, 7, 6).withAlpha(0.38f), 0.0f, bounds.getBottom(), false);
        g.setGradientFill(edgeBot);
        g.fillRect(bounds.withTop(bounds.getBottom() - 16.0f));

        g.restoreState();
    }

    // Soft vertical accent glow wash along the top of the faceplate
    if (!isMuted)
    {
        const float washH = std::min(38.0f, bounds.getHeight() * 0.7f);
        juce::ColourGradient washGrad(accent.withAlpha(activeInEditor ? 0.20f : 0.11f), 0.0f, bounds.getY(),
                                      accent.withAlpha(0.0f), 0.0f, bounds.getY() + washH, false);
        g.setGradientFill(washGrad);
        g.fillRect(faceArea.withHeight(washH));
    }

    // Hard-lit 3D top chamfer highlight + bottom shadow bevel
    g.setColour(juce::Colours::white.withAlpha(0.17f));
    g.fillRect(faceArea.getX() + 1.0f, bounds.getY() + 3.0f, faceArea.getWidth() - 2.0f, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.05f));
    g.fillRect(faceArea.getX() + 1.0f, bounds.getY() + 4.0f, faceArea.getWidth() - 2.0f, 2.0f);
    g.setColour(juce::Colours::black.withAlpha(0.85f));
    g.fillRect(faceArea.getX(), bounds.getBottom() - 2.0f, faceArea.getWidth(), 2.0f);

    // Etched horizontal divider below header row
    if (!currentSlot.collapsed)
    {
        const float divY = bounds.getY() + 42.0f;
        g.setColour(juce::Colours::black.withAlpha(0.75f));
        g.fillRect(faceArea.getX() + 8.0f, divY, faceArea.getWidth() - 16.0f, 1.5f);
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.fillRect(faceArea.getX() + 8.0f, divY + 1.5f, faceArea.getWidth() - 16.0f, 1.0f);
    }

    // 2. Sunken Dark 19" Rack Mounting Ears (Left & Right 38px)
    juce::Rectangle<float> leftEar(bounds.getX(), bounds.getY(), earWidth, bounds.getHeight());
    juce::Rectangle<float> rightEar(bounds.getRight() - earWidth, bounds.getY(), earWidth, bounds.getHeight());

    juce::ColourGradient earGrad(juce::Colour(14, 14, 13), 0.0f, bounds.getY(),
                                 juce::Colour(5, 5, 5), 0.0f, bounds.getBottom(), false);
    g.setGradientFill(earGrad);
    g.fillRect(leftEar);
    g.fillRect(rightEar);

    // Deep vertical shadow grooves so faceplate protrudes forward from ears
    juce::ColourGradient leftGroove(juce::Colours::black.withAlpha(0.80f), leftEar.getRight(), 0.0f,
                                    juce::Colours::transparentBlack, leftEar.getRight() + 9.0f, 0.0f, false);
    g.setGradientFill(leftGroove);
    g.fillRect(leftEar.getRight(), bounds.getY(), 9.0f, bounds.getHeight());
    juce::ColourGradient rightGroove(juce::Colours::transparentBlack, rightEar.getX() - 9.0f, 0.0f,
                                     juce::Colours::black.withAlpha(0.80f), rightEar.getX(), 0.0f, false);
    g.setGradientFill(rightGroove);
    g.fillRect(rightEar.getX() - 9.0f, bounds.getY(), 9.0f, bounds.getHeight());

    g.setColour(juce::Colours::black.withAlpha(0.85f));
    g.drawVerticalLine(static_cast<int>(leftEar.getRight()), bounds.getY(), bounds.getBottom());
    g.drawVerticalLine(static_cast<int>(rightEar.getX()), bounds.getY(), bounds.getBottom());
    g.setColour(juce::Colours::white.withAlpha(0.11f));
    g.drawVerticalLine(static_cast<int>(leftEar.getRight()) + 1, bounds.getY() + 2.0f, bounds.getBottom() - 2.0f);
    g.drawVerticalLine(static_cast<int>(rightEar.getX()) - 1, bounds.getY() + 2.0f, bounds.getBottom() - 2.0f);

    auto drawScrew = [&g](float cx, float cy) {
        const float r = 5.2f;
        // Soft outer recess shadow
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillEllipse(cx - r - 1.0f, cy - r - 0.5f, (r + 1.0f) * 2.0f, (r + 1.0f) * 2.0f);
        // Metallic screw head gradient
        juce::ColourGradient sGrad(juce::Colour(88, 96, 108), cx - r * 0.4f, cy - r * 0.6f,
                                   juce::Colour(24, 27, 32), cx + r * 0.6f, cy + r * 0.7f, true);
        g.setGradientFill(sGrad);
        g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
        g.setColour(juce::Colours::white.withAlpha(0.18f));
        g.drawEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f, 0.8f);
        // Precision cross slot
        g.setColour(juce::Colour(14, 16, 20));
        g.drawLine(cx - 2.6f, cy - 2.6f, cx + 2.6f, cy + 2.6f, 1.25f);
        g.drawLine(cx - 2.6f, cy + 2.6f, cx + 2.6f, cy - 2.6f, 1.25f);
    };

    if (currentSlot.collapsed)
    {
        drawScrew(leftEar.getCentreX(), bounds.getCentreY());
        drawScrew(rightEar.getCentreX(), bounds.getCentreY());
    }
    else
    {
        drawScrew(leftEar.getCentreX(), bounds.getY() + 18.0f);
        drawScrew(leftEar.getCentreX(), bounds.getBottom() - 18.0f);
        drawScrew(rightEar.getCentreX(), bounds.getY() + 18.0f);
        drawScrew(rightEar.getCentreX(), bounds.getBottom() - 18.0f);
    }

    // 3. Glowing Top Accent Strip
    g.setColour(effectiveAccent);
    g.fillRoundedRectangle(faceArea.getX(), bounds.getY(), faceArea.getWidth(), 3.0f, 1.5f);

    // 4. MIDI / Voice Activity LED with Radial Glow Halo + Zone Badge
    const float ledX = static_cast<float>(slotIndexLabel.getRight() + 3);
    const float ledY = static_cast<float>(slotIndexLabel.getBounds().getCentreY()) - 4.5f;
    const float ledIntensity = juce::jlimit(0.0f, 1.0f, activityLevel * 1.4f);
    const auto ledCol = juce::Colour(0xFF34D399).interpolatedWith(accent, 0.35f);
    if (ledIntensity > 0.02f)
    {
        g.setColour(ledCol.withAlpha(0.28f * ledIntensity));
        g.fillEllipse(ledX - 4.0f, ledY - 4.0f, 17.0f, 17.0f);
    }
    g.setColour(juce::Colour(10, 13, 18));
    g.fillEllipse(ledX - 1.2f, ledY - 1.2f, 11.4f, 11.4f);
    g.setColour(ledIntensity > 0.02f ? ledCol : OpenWavLookAndFeel::borderColour.withAlpha(0.55f));
    g.fillEllipse(ledX, ledY, 9.0f, 9.0f);
    if (ledIntensity > 0.02f)
    {
        g.setColour(juce::Colours::white.withAlpha(0.55f * ledIntensity));
        g.fillEllipse(ledX + 2.0f, ledY + 1.5f, 3.2f, 2.8f);
    }

    if (!zoneBadgeBounds.isEmpty())
    {
        auto zp = zoneBadgeBounds.toFloat().reduced(0.0f, 3.0f);
        g.setColour(effectiveAccent.withAlpha(isMuted ? 0.10f : 0.18f));
        g.fillRoundedRectangle(zp, 4.0f);
        g.setColour(effectiveAccent.withAlpha(isMuted ? 0.25f : 0.55f));
        g.drawRoundedRectangle(zp, 4.0f, 0.9f);
        g.setColour(isMuted ? OpenWavLookAndFeel::textSecondary : accent.brighter(0.25f));
        g.setFont(OpenWavLookAndFeel::getMonoFont(10.0f, true));
        g.drawText(juce::String(currentSlot.sampleMap.zones.size()) + "z", zp, juce::Justification::centred, false);
    }

    // 5. Expanded Mini Zone Map & Keybed Visualization (Recessed Well)
    if (!currentSlot.collapsed && !miniMapBounds.isEmpty())
    {
        g.setColour(juce::Colour(0xFF0A0D12));
        g.fillRoundedRectangle(miniMapBounds, 5.0f);
        g.setColour(juce::Colours::black.withAlpha(0.65f));
        g.drawRoundedRectangle(miniMapBounds.reduced(0.5f), 4.5f, 1.5f);
        g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.65f));
        g.drawRoundedRectangle(miniMapBounds, 5.0f, 1.0f);

        auto keyStrip = miniMapBounds.withHeight(15.0f).withBottomY(miniMapBounds.getBottom());
        auto zoneArea = miniMapBounds.withTrimmedBottom(15.0f).reduced(2.0f, 2.0f);

        constexpr int kMinNote = 24;
        constexpr int kMaxNote = 96;
        constexpr int kSpan = kMaxNote - kMinNote + 1;
        const float noteW = keyStrip.getWidth() / static_cast<float>(kSpan);

        for (int n = kMinNote; n <= kMaxNote; ++n)
        {
            const float nx = keyStrip.getX() + static_cast<float>(n - kMinNote) * noteW;
            const int pc = n % 12;
            const bool isBlack = (pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10);

            if (pc == 0)
            {
                g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.35f));
                g.drawVerticalLine(juce::roundToInt(nx), zoneArea.getY(), zoneArea.getBottom());
            }

            if (n == previewNoteHeld)
                g.setColour(accent.brighter(0.25f));
            else
                g.setColour(isBlack ? juce::Colour(0xFF1A202C) : juce::Colour(0xFFCBD5E1).withAlpha(0.76f));
            g.fillRect(nx, keyStrip.getY(), std::max(1.0f, noteW - 0.5f), keyStrip.getHeight() - 1.0f);
        }

        if (currentSlot.sampleMap.zones.empty())
        {
            g.setColour(OpenWavLookAndFeel::textSecondary);
            g.setFont(OpenWavLookAndFeel::getBodyFont(11.0f, false));
            g.drawText("Empty Instrument - Click to Load (.owmap / .sfz / .sf2 / .exs / .xpm / .adv / .multisample / .zip) or click Edit Map",
                       zoneArea.reduced(8.0f, 0.0f), juce::Justification::centred, true);
        }
        else
        {
            for (const auto& z : currentSlot.sampleMap.zones)
            {
                const int lo = juce::jlimit(kMinNote, kMaxNote, z.keyLow);
                const int hi = juce::jlimit(kMinNote, kMaxNote, std::max(z.keyLow, z.keyHigh));
                const float x1 = zoneArea.getX() + (static_cast<float>(lo - kMinNote) / kSpan) * zoneArea.getWidth();
                const float x2 = zoneArea.getX() + (static_cast<float>(hi - kMinNote + 1) / kSpan) * zoneArea.getWidth();

                const float yTop = zoneArea.getY() + (1.0f - static_cast<float>(juce::jlimit(0, 127, z.velHigh)) / 127.0f) * zoneArea.getHeight();
                const float yBot = zoneArea.getY() + (1.0f - static_cast<float>(juce::jlimit(0, 127, z.velLow)) / 127.0f) * zoneArea.getHeight();

                juce::Rectangle<float> zr(x1, yTop, std::max(2.0f, x2 - x1 - 0.5f), std::max(4.0f, yBot - yTop));
                juce::Colour zCol = z.isReleaseTrigger ? juce::Colour(0xFFF59E0B) : accent;
                g.setColour(zCol.withAlpha(isMuted ? 0.16f : 0.36f));
                g.fillRoundedRectangle(zr, 2.0f);
                g.setColour(zCol.withAlpha(isMuted ? 0.35f : 0.90f));
                g.drawRoundedRectangle(zr, 2.0f, 0.9f);
            }
        }

        if (layeredPeerCount > 1 && !isMuted)
        {
            const juce::String layerTag = "LAYER x" + juce::String(layeredPeerCount);
            auto tagRect = juce::Rectangle<float>(miniMapBounds.getRight() - 64.0f, miniMapBounds.getY() + 4.0f, 60.0f, 15.0f);
            g.setColour(OpenWavLookAndFeel::bgDark.withAlpha(0.88f));
            g.fillRoundedRectangle(tagRect, 4.0f);
            g.setColour(accent.withAlpha(0.88f));
            g.drawRoundedRectangle(tagRect, 4.0f, 0.9f);
            g.setFont(OpenWavLookAndFeel::getMonoFont(8.5f, true));
            g.drawText(layerTag, tagRect, juce::Justification::centred, false);
        }
    }

    OpenWavLookAndFeel::drawButtonGroup(g, { &moveUpBtn, &moveDownBtn, &deleteBtn });

    // Subtle dim overlay when muted/disabled for clear active vs muted contrast
    if (isMuted)
    {
        g.setColour(juce::Colour(8, 10, 14).withAlpha(0.32f));
        g.fillRect(faceArea);
    }

    // Outer crisp border (glowing accent border when active in editor)
    if (activeInEditor)
    {
        g.setColour(accent.withAlpha(0.28f));
        g.drawRoundedRectangle(bounds.reduced(1.5f), 4.5f, 2.5f);
    }
    g.setColour(activeInEditor ? accent.withAlpha(0.95f) : juce::Colour(58, 65, 76));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 5.0f, activeInEditor ? 1.5f : 1.0f);
}

void SamplerRackUnitComponent::resized()
{
    auto area = getLocalBounds().reduced(38, 7);
    auto header = area.removeFromTop(32);

    foldBtn.setBounds(header.removeFromLeft(26).reduced(0, 3));
    header.removeFromLeft(2);
    slotIndexLabel.setBounds(header.removeFromLeft(30));
    header.removeFromLeft(15); // Space for MIDI Activity LED

    // Right-side controls in header (adaptively sized so nothing ever overlaps!)
    deleteBtn.setBounds(header.removeFromRight(26).reduced(0, 3));
    header.removeFromRight(3);
    moveDownBtn.setBounds(header.removeFromRight(26).reduced(0, 3));
    header.removeFromRight(3);
    moveUpBtn.setBounds(header.removeFromRight(26).reduced(0, 3));
    header.removeFromRight(6);

    editMapBtn.setBounds(header.removeFromRight(64).reduced(0, 3));
    header.removeFromRight(4);

    if (header.getWidth() >= 360)
    {
        loadMapBtn.setVisible(true);
        loadMapBtn.setBounds(header.removeFromRight(44).reduced(0, 3));
        header.removeFromRight(5);
    }
    else
    {
        loadMapBtn.setVisible(false);
    }

    soloBtn.setBounds(header.removeFromRight(26).reduced(0, 3));
    header.removeFromRight(3);
    muteBtn.setBounds(header.removeFromRight(26).reduced(0, 3));
    header.removeFromRight(4);
    noteOffBtn.setBounds(header.removeFromRight(42).reduced(0, 3));
    header.removeFromRight(4);
    loopPtsBtn.setBounds(header.removeFromRight(58).reduced(0, 3));
    header.removeFromRight(6);

    const int outW = juce::jlimit(100, 146, header.getWidth() / 3);
    outputBusCombo.setBounds(header.removeFromRight(outW).reduced(0, 3));
    header.removeFromRight(5);

    const int midiW = juce::jlimit(88, 114, header.getWidth() / 3);
    midiChannelCombo.setBounds(header.removeFromRight(midiW).reduced(0, 3));
    header.removeFromRight(5);

    if (header.getWidth() >= 110)
    {
        zoneBadgeBounds = header.removeFromRight(42);
        header.removeFromRight(5);
    }
    else
    {
        zoneBadgeBounds = {};
    }

    if (currentSlot.sampleMap.instrument.bundledPresetPaths.size() > 1 && header.getWidth() >= 210)
    {
        bundledPresetCombo.setVisible(true);
        const int presetW = juce::jlimit(124, 190, header.getWidth() / 2);
        bundledPresetCombo.setBounds(header.removeFromRight(presetW).reduced(0, 3));
        header.removeFromRight(5);
    }
    else
    {
        bundledPresetCombo.setVisible(false);
    }

    nameEditor.setBounds(header.reduced(0, 4));

    if (currentSlot.collapsed)
    {
        miniMapBounds = {};
        return;
    }

    area.removeFromTop(8);
    auto body = area;

    // Right side: 5 clean Hardware Rotary Knobs (matching Effects Rack!)
    const int paramsW = juce::jlimit(290, 410, static_cast<int>(body.getWidth() * 0.48f));
    auto paramsArea = body.removeFromRight(paramsW);
    body.removeFromRight(10);

    miniMapBounds = body.toFloat();

    constexpr int numKnobs = 5;
    const int knobColW = paramsArea.getWidth() / numKnobs;

    for (int i = 0; i < numKnobs; ++i)
    {
        auto col = juce::Rectangle<int>(paramsArea.getX() + i * knobColW,
                                        paramsArea.getY(),
                                        knobColW,
                                        paramsArea.getHeight());
        auto& k = paramKnobs[static_cast<size_t>(i)];
        k.title.setBounds(col.removeFromTop(15));
        k.readout.setBounds(col.removeFromBottom(15));
        k.knob.setBounds(col.reduced(2));
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  SamplerRackComponent
// ─────────────────────────────────────────────────────────────────────────────
SamplerRackComponent::SamplerRackComponent(OpenWavAudioProcessor& processor, AudioEngine& engine)
    : audioProcessor(processor), audioEngine(engine), rackBay(*this)
{
    rackTitleLabel.setText("SAMPLER RACK", juce::dontSendNotification);
    rackTitleLabel.setFont(OpenWavLookAndFeel::getTitleFont(14.0f));
    rackTitleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    addAndMakeVisible(rackTitleLabel);

    rackSubtitleLabel.setText("Multi-Instrument MIDI & DAW Stem Router", juce::dontSendNotification);
    rackSubtitleLabel.setFont(OpenWavLookAndFeel::getBodyFont(10.5f, false));
    rackSubtitleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(rackSubtitleLabel);

    slotCountLabel.setText("0 Instruments", juce::dontSendNotification);
    slotCountLabel.setFont(OpenWavLookAndFeel::getBodyFont(11.0f, true));
    slotCountLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(slotCountLabel);

    addSamplerBtn.setTooltip("Add a new SampleMap instrument to the Sampler Rack");
    addSamplerBtn.onClick = [this] { showAddSamplerMenu(); };
    addAndMakeVisible(addSamplerBtn);

    loadMapFilesBtn.setComponentID("iconOnlyBtn");
    loadMapFilesBtn.setTooltip("Load one or more .owmap, .dspreset, .sfz, .sf2, .exs, .adv, .xpm, .multisample, or .zip instruments into the Sampler Rack");
    loadMapFilesBtn.onClick = [this] { promptLoadMultipleMapFiles(); };
    addAndMakeVisible(loadMapFilesBtn);

    expandAllBtn.setComponentID("iconOnlyBtn");
    expandAllBtn.setTooltip("Expand all Sampler Rack instruments");
    expandAllBtn.onClick = [this] { setAllCollapsed(false); };
    addAndMakeVisible(expandAllBtn);

    foldAllBtn.setComponentID("iconOnlyBtn");
    foldAllBtn.setTooltip("Fold all SampleMaps into compact 1U rack strips");
    foldAllBtn.onClick = [this] { setAllCollapsed(true); };
    addAndMakeVisible(foldAllBtn);

    openMixerBtn.setComponentID("iconOnlyBtn");
    openMixerBtn.setTooltip("Open the Multi-Out & Console Mixer");
    openMixerBtn.onClick = [this] {
        if (onOpenMixerRequested)
            onOpenMixerRequested();
    };
    addAndMakeVisible(openMixerBtn);

    clearAllBtn.setComponentID("iconOnlyBtn");
    clearAllBtn.setTooltip("Clear all Sampler Rack instruments");
    clearAllBtn.onClick = [this] {
        bool anyHadPresetFx = false;
        for (const auto& sl : rackState.slots)
        {
            if (sl.sampleMap.hasPresetRackEffects)
            {
                anyHadPresetFx = true;
                break;
            }
        }
        audioEngine.stopAllZoneVoices(true);
        rackState.slots.clear();
        rackState.activeEditSlotIndex = -1;
        audioProcessor.setSampleMapState({});
        audioProcessor.setSamplerRackState(rackState, false);
        refreshUnits();
        if (onAllSlotsCleared) onAllSlotsCleared(anyHadPresetFx);
        if (onActiveSlotContextChanged) onActiveSlotContextChanged(-1, nullptr);
        if (onStateChanged) onStateChanged();
    };
    addAndMakeVisible(clearAllBtn);

    OpenWavLookAndFeel::groupButtons({ &loadMapFilesBtn, &expandAllBtn, &foldAllBtn, &openMixerBtn, &clearAllBtn });

    rackViewport.setViewedComponent(&rackBay, false);
    rackViewport.setScrollBarsShown(true, false);
    addAndMakeVisible(rackViewport);

    startTimerHz(25);
    refreshUnits();
}

SamplerRackComponent::~SamplerRackComponent()
{
    stopTimer();
}

juce::String SamplerRackComponent::getOutputBusLabel(int busIdx) const
{
    const auto mixer = audioProcessor.getMixerState();
    const int idx = juce::jlimit(0, AudioEngine::MaxOutputBuses - 1, busIdx);
    const juce::String hwName = (idx == 0) ? "Out 1-2" : AudioEngine::getDefaultOutputBusName(idx);
    const juce::String custom = mixer.strips[static_cast<size_t>(idx)].name.trim();
    const juce::String defName = (idx == 0) ? "Main 1-2" : AudioEngine::getDefaultOutputBusName(idx);
    if (custom.isNotEmpty() && !custom.equalsIgnoreCase(hwName) && !custom.equalsIgnoreCase(defName))
        return hwName + " (" + custom + ")";
    return (idx == 0) ? "Out 1-2 (Main)" : hwName;
}

SamplerRackState SamplerRackComponent::getState() const
{
    return rackState;
}

const SamplerRackSlotState* SamplerRackComponent::getActiveEditSlot() const
{
    if (rackState.activeEditSlotIndex >= 0
        && rackState.activeEditSlotIndex < static_cast<int>(rackState.slots.size()))
    {
        return &rackState.slots[static_cast<size_t>(rackState.activeEditSlotIndex)];
    }
    return nullptr;
}

void SamplerRackComponent::setState(const SamplerRackState& state)
{
    rackState = state;
    for (auto& sl : rackState.slots)
    {
        if (sl.id.isEmpty())
            sl.id = makeUniqueSlotId();
        sl.midiChannel = juce::jlimit(0, 16, sl.midiChannel);
        sl.outputBus = juce::jlimit(0, AudioEngine::MaxOutputBuses - 1, sl.outputBus);
        sl.sampleMap.midiChannel = sl.midiChannel;
        sl.sampleMap.outputBus = sl.outputBus;
        sl.sampleMap.triggerOnNoteOff = sl.triggerOnNoteOff;
        sl.sampleMap.useLoopPoints = sl.useLoopPoints;
    }
    if (rackState.slots.empty()
        || rackState.activeEditSlotIndex < 0
        || rackState.activeEditSlotIndex >= static_cast<int>(rackState.slots.size()))
    {
        rackState.activeEditSlotIndex = -1;
    }
    audioProcessor.setSamplerRackState(rackState, true);
    refreshUnits();
}

int SamplerRackComponent::foldSampleMapIntoRack(const SampleMapState& mapState, const juce::String& preferredName)
{
    int foldedIdx = -1;
    if (rackState.activeEditSlotIndex >= 0
        && rackState.activeEditSlotIndex < static_cast<int>(rackState.slots.size()))
    {
        foldedIdx = rackState.activeEditSlotIndex;
        auto& sl = rackState.slots[static_cast<size_t>(foldedIdx)];
        sl.sampleMap = mapState;
        sl.midiChannel = juce::jlimit(0, 16, mapState.midiChannel);
        sl.outputBus = juce::jlimit(0, AudioEngine::MaxOutputBuses - 1, mapState.outputBus);
        sl.triggerOnNoteOff = mapState.triggerOnNoteOff;
        sl.useLoopPoints = mapState.useLoopPoints;
        sl.sampleMap.midiChannel = sl.midiChannel;
        sl.sampleMap.outputBus = sl.outputBus;
        sl.sampleMap.triggerOnNoteOff = sl.triggerOnNoteOff;
        sl.sampleMap.useLoopPoints = sl.useLoopPoints;
        if (preferredName.isNotEmpty())
            sl.name = preferredName;
        else if (sl.name.startsWith("Sampler ") && !mapState.zones.empty())
            sl.name = inferMapDisplayName(mapState, sl.name);
        sl.collapsed = true;
    }
    else if (static_cast<int>(rackState.slots.size()) < AudioEngine::MaxSamplerRackSlots)
    {
        foldedIdx = static_cast<int>(rackState.slots.size());
        SamplerRackSlotState sl;
        sl.id = makeUniqueSlotId();
        sl.name = preferredName.isNotEmpty()
            ? preferredName
            : inferMapDisplayName(mapState, "Sampler " + juce::String(foldedIdx + 1));
        sl.midiChannel = juce::jlimit(0, 16, mapState.midiChannel);
        sl.outputBus = juce::jlimit(0, AudioEngine::MaxOutputBuses - 1, mapState.outputBus);
        sl.triggerOnNoteOff = mapState.triggerOnNoteOff;
        sl.useLoopPoints = mapState.useLoopPoints;
        sl.collapsed = true;
        sl.accentHex = kSlotAccentPalette[foldedIdx % 8];
        sl.sampleMap = mapState;
        sl.sampleMap.midiChannel = sl.midiChannel;
        sl.sampleMap.outputBus = sl.outputBus;
        sl.sampleMap.triggerOnNoteOff = sl.triggerOnNoteOff;
        sl.sampleMap.useLoopPoints = sl.useLoopPoints;
        rackState.slots.push_back(std::move(sl));
    }

    // Folding closes the editing session in Sample Map View so no slot is accidentally modified
    // until the user explicitly opens a sampler instance again.
    rackState.activeEditSlotIndex = -1;
    audioProcessor.setSamplerRackState(rackState, true);
    refreshUnits();
    if (onActiveSlotContextChanged) onActiveSlotContextChanged(-1, nullptr);
    if (onStateChanged) onStateChanged();
    return foldedIdx;
}

int SamplerRackComponent::createNewSlotAndOpenForEditing(const SampleMapState& initialMap, const juce::String& customName)
{
    if (static_cast<int>(rackState.slots.size()) >= AudioEngine::MaxSamplerRackSlots)
        return -1;

    addEmptySlot(initialMap, customName);
    const int newIdx = static_cast<int>(rackState.slots.size()) - 1;
    if (newIdx >= 0)
        openSlotInSampleMapEditor(newIdx);
    return newIdx;
}

void SamplerRackComponent::updateActiveSlotSampleMap(const SampleMapState& mapState, const juce::String& expectedSlotId)
{
    if (rackState.activeEditSlotIndex < 0
        || rackState.activeEditSlotIndex >= static_cast<int>(rackState.slots.size()))
    {
        return;
    }

    auto& sl = rackState.slots[static_cast<size_t>(rackState.activeEditSlotIndex)];
    if (expectedSlotId.isNotEmpty() && sl.id != expectedSlotId)
        return;

    sl.sampleMap = mapState;
    sl.midiChannel = juce::jlimit(0, 16, mapState.midiChannel);
    sl.outputBus = juce::jlimit(0, AudioEngine::MaxOutputBuses - 1, mapState.outputBus);
    sl.triggerOnNoteOff = mapState.triggerOnNoteOff;
    sl.useLoopPoints = mapState.useLoopPoints;
    sl.sampleMap.midiChannel = sl.midiChannel;
    sl.sampleMap.outputBus = sl.outputBus;
    sl.sampleMap.triggerOnNoteOff = sl.triggerOnNoteOff;
    sl.sampleMap.useLoopPoints = sl.useLoopPoints;
    if (mapState.instrument.bundledPresetPaths.size() > 1
        && mapState.instrument.instrumentName.isNotEmpty()
        && mapState.instrument.instrumentName != "Custom Instrument")
    {
        sl.name = mapState.instrument.instrumentName;
    }
    audioProcessor.setSamplerRackState(rackState, false);
    if (isShowing())
        refreshUnits();
    if (onActiveSlotContextChanged)
        onActiveSlotContextChanged(rackState.activeEditSlotIndex, getActiveEditSlot());
}

bool SamplerRackComponent::updateSlotSampleMapById(const juce::String& slotId, const SampleMapState& mapState)
{
    if (slotId.isEmpty())
        return false;

    for (size_t i = 0; i < rackState.slots.size(); ++i)
    {
        auto& sl = rackState.slots[i];
        if (sl.id == slotId)
        {
            sl.sampleMap = mapState;
            sl.sampleMap.midiChannel = juce::jlimit(0, 16, sl.midiChannel);
            sl.sampleMap.outputBus = juce::jlimit(0, AudioEngine::MaxOutputBuses - 1, sl.outputBus);
            sl.sampleMap.triggerOnNoteOff = sl.triggerOnNoteOff;
            sl.sampleMap.useLoopPoints = sl.useLoopPoints;
            for (auto& z : sl.sampleMap.zones)
                z.outputBus = sl.sampleMap.outputBus;

            if (sl.name.startsWith("Sampler ") && !mapState.zones.empty())
                sl.name = inferMapDisplayName(mapState, sl.name);

            audioProcessor.setSamplerRackState(rackState, true);
            refreshUnits();
            if (onActiveSlotContextChanged)
                onActiveSlotContextChanged(rackState.activeEditSlotIndex, getActiveEditSlot());
            if (onStateChanged)
                onStateChanged();
            return true;
        }
    }
    return false;
}

void SamplerRackComponent::addEmptySlot(const SampleMapState& initialMap, const juce::String& customName)
{
    if (static_cast<int>(rackState.slots.size()) >= AudioEngine::MaxSamplerRackSlots)
        return;

    const int newIdx = static_cast<int>(rackState.slots.size());
    SamplerRackSlotState sl;
    sl.id = makeUniqueSlotId();
    sl.name = customName.isNotEmpty() ? customName : inferMapDisplayName(initialMap, "Sampler " + juce::String(newIdx + 1));
    sl.midiChannel = 0; // Always default to Omni
    sl.outputBus = 0;   // Always default to Out 1-2 (Main)
    sl.accentHex = kSlotAccentPalette[newIdx % 8];
    sl.triggerOnNoteOff = initialMap.triggerOnNoteOff;
    sl.useLoopPoints = initialMap.useLoopPoints;
    sl.sampleMap = initialMap;
    sl.sampleMap.midiChannel = sl.midiChannel;
    sl.sampleMap.outputBus = sl.outputBus;
    sl.sampleMap.triggerOnNoteOff = sl.triggerOnNoteOff;
    sl.sampleMap.useLoopPoints = sl.useLoopPoints;

    rackState.slots.push_back(std::move(sl));
    // Keep activeEditSlotIndex untouched so adding a new independent sampler
    // never silently hijacks Sample Map View or overwrites the newly added slot.
    audioProcessor.setSamplerRackState(rackState, true);
    refreshUnits();
    if (onActiveSlotContextChanged) onActiveSlotContextChanged(rackState.activeEditSlotIndex, getActiveEditSlot());
    if (onStateChanged) onStateChanged();
}

bool SamplerRackComponent::createSlotFromFile(const juce::File& file)
{
    if (!file.existsAsFile() || static_cast<int>(rackState.slots.size()) >= AudioEngine::MaxSamplerRackSlots)
        return false;

    if (file.hasFileExtension("owmap;samplemap;xml;dspreset;dslibrary;sfz;sf2;exs;adv;adg;xpm;multisample;sbpack;sbp;zip"))
    {
        SampleMapState parsed;
        juce::String err;
        if (!SampleMapComponent::parseSampleMapFromFile(file, parsed, err))
            return false;

        if (parsed.hasPresetRackEffects)
        {
            SampleMapComponent::applyPresetRackEffectsToEngine(parsed, audioEngine);
            if (onPresetRackEffectsApplied)
                onPresetRackEffectsApplied();
        }

        const juce::String slotTitle = (parsed.instrument.bundledPresetPaths.size() > 1
                                        && parsed.instrument.instrumentName.isNotEmpty()
                                        && parsed.instrument.instrumentName != "Custom Instrument")
            ? parsed.instrument.instrumentName
            : file.getFileNameWithoutExtension();
        addEmptySlot(parsed, slotTitle);
        return true;
    }

    if (file.hasFileExtension("wav;mp3;flac;aif;aiff;aifc;ogg;m4a;caf;aac"))
    {
        SampleMapState singleMap;
        SampleMapZoneState z;
        z.filePath = file.getFullPathName();
        z.sampleName = file.getFileName();
        z.rootNote = 60;
        z.keyLow = 24;
        z.keyHigh = 96;
        z.velLow = 0;
        z.velHigh = 127;
        singleMap.zones.push_back(z);
        addEmptySlot(singleMap, file.getFileNameWithoutExtension());
        return true;
    }

    return false;
}

void SamplerRackComponent::showAddSamplerMenu()
{
    juce::PopupMenu m;
    m.addItem(1, "New Empty Sampler Instrument");
    m.addItem(2, "Load Instrument Preset (.owmap / .sfz / .sf2 / .exs / .adv / .xpm / .multisample / .zip)...");
    m.addItem(3, "Import Current Sample Map Editor");
    m.addItem(4, "Create Instrument from Loaded Audio File", audioEngine.getCurrentFile().existsAsFile());

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&addSamplerBtn),
                    [this](int res) {
        if (res == 1)
        {
            addEmptySlot();
        }
        else if (res == 2)
        {
            promptLoadMultipleMapFiles();
        }
        else if (res == 3)
        {
            SampleMapState cur = getCurrentEditorSampleMapCallback ? getCurrentEditorSampleMapCallback()
                                                                   : audioProcessor.getSampleMapState();
            addEmptySlot(cur, inferMapDisplayName(cur, "Sample Map " + juce::String(rackState.slots.size() + 1)));
        }
        else if (res == 4)
        {
            auto curFile = audioEngine.getCurrentFile();
            if (curFile.existsAsFile())
                createSlotFromFile(curFile);
        }
    });
}

void SamplerRackComponent::promptLoadMultipleMapFiles()
{
    auto chooser = std::make_shared<juce::FileChooser>(
        "Load Instruments into Sampler Rack",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        "*.owmap;*.samplemap;*.dspreset;*.dslibrary;*.sfz;*.sf2;*.exs;*.adv;*.adg;*.xpm;*.multisample;*.sbpack;*.sbp;*.xml;*.zip;*.wav;*.flac;*.aiff;*.mp3");

    juce::Component::SafePointer<SamplerRackComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::canSelectMultipleItems,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        for (const auto& f : fc.getResults())
            safeThis->createSlotFromFile(f);
    });
}

void SamplerRackComponent::loadMapFileIntoSlot(int index)
{
    if (index < 0 || index >= static_cast<int>(rackState.slots.size()))
        return;

    auto chooser = std::make_shared<juce::FileChooser>(
        "Load Instrument Preset into Slot #" + juce::String(index + 1),
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        "*.owmap;*.samplemap;*.dspreset;*.dslibrary;*.sfz;*.sf2;*.exs;*.adv;*.adg;*.xpm;*.multisample;*.sbpack;*.sbp;*.xml;*.zip;*.wav;*.flac;*.aiff;*.mp3");

    juce::Component::SafePointer<SamplerRackComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safeThis, chooser, index](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto file = fc.getResult();
        if (!file.existsAsFile() || index >= static_cast<int>(safeThis->rackState.slots.size()))
            return;

        auto& sl = safeThis->rackState.slots[static_cast<size_t>(index)];
        if (file.hasFileExtension("owmap;samplemap;dspreset;dslibrary;sfz;sf2;exs;adv;adg;xpm;multisample;sbpack;sbp;xml;zip"))
        {
            SampleMapState parsed;
            juce::String err;
            if (SampleMapComponent::parseSampleMapFromFile(file, parsed, err))
            {
                if (parsed.hasPresetRackEffects)
                {
                    SampleMapComponent::applyPresetRackEffectsToEngine(parsed, safeThis->audioEngine);
                    if (safeThis->onPresetRackEffectsApplied)
                        safeThis->onPresetRackEffectsApplied();
                }
                parsed.midiChannel = sl.midiChannel;
                parsed.outputBus = sl.outputBus;
                parsed.triggerOnNoteOff = sl.triggerOnNoteOff;
                parsed.useLoopPoints = sl.useLoopPoints;
                sl.sampleMap = parsed;
                sl.name = file.getFileNameWithoutExtension();
                safeThis->audioProcessor.setSamplerRackState(safeThis->rackState, true);
                safeThis->refreshUnits();
                if (index == safeThis->rackState.activeEditSlotIndex && safeThis->onActiveSlotSyncedFromRack)
                    safeThis->onActiveSlotSyncedFromRack(index, sl);
                if (safeThis->onActiveSlotContextChanged)
                    safeThis->onActiveSlotContextChanged(safeThis->rackState.activeEditSlotIndex, safeThis->getActiveEditSlot());
                if (safeThis->onStateChanged) safeThis->onStateChanged();
            }
        }
        else
        {
            SampleMapState singleMap;
            singleMap.midiChannel = sl.midiChannel;
            singleMap.outputBus = sl.outputBus;
            singleMap.triggerOnNoteOff = sl.triggerOnNoteOff;
            singleMap.useLoopPoints = sl.useLoopPoints;
            SampleMapZoneState z;
            z.filePath = file.getFullPathName();
            z.sampleName = file.getFileName();
            z.rootNote = 60;
            z.keyLow = 24;
            z.keyHigh = 96;
            singleMap.zones.push_back(z);
            sl.sampleMap = singleMap;
            sl.name = file.getFileNameWithoutExtension();
            safeThis->audioProcessor.setSamplerRackState(safeThis->rackState, true);
            safeThis->refreshUnits();
            if (index == safeThis->rackState.activeEditSlotIndex && safeThis->onActiveSlotSyncedFromRack)
                safeThis->onActiveSlotSyncedFromRack(index, sl);
            if (safeThis->onActiveSlotContextChanged)
                safeThis->onActiveSlotContextChanged(safeThis->rackState.activeEditSlotIndex, safeThis->getActiveEditSlot());
            if (safeThis->onStateChanged) safeThis->onStateChanged();
        }
    });
}

void SamplerRackComponent::switchSlotBundledPreset(int index, int presetIndex)
{
    if (index < 0 || index >= static_cast<int>(rackState.slots.size()))
        return;

    auto& sl = rackState.slots[static_cast<size_t>(index)];
    const juce::StringArray existingPaths = sl.sampleMap.instrument.bundledPresetPaths;
    if (presetIndex < 0 || presetIndex >= existingPaths.size())
        return;

    const juce::String presetRef = existingPaths[presetIndex];
    const bool isSf2Ref = SoundFont2Format::isPresetRef(presetRef);
    const juce::File presetFile(presetRef);
    if (!isSf2Ref && !presetFile.existsAsFile())
        return;

    SampleMapState parsed;
    juce::String err;
    const bool ok = isSf2Ref
                        ? SoundFont2Format::parsePresetRefFile(presetRef, parsed, err)
                        : SampleMapComponent::parseSampleMapFromFile(presetFile, parsed, err);
    if (!ok)
    {
        const juce::String failName = isSf2Ref ? SoundFont2Format::getDisplayNameForPresetRef(presetRef)
                                               : presetFile.getFileName();
        ToastOverlay::show(err.isNotEmpty() ? err : "Failed to load preset: " + failName, true);
        return;
    }

    audioEngine.stopAllZoneVoices(true);
    if (parsed.hasPresetRackEffects)
    {
        SampleMapComponent::applyPresetRackEffectsToEngine(parsed, audioEngine);
        if (onPresetRackEffectsApplied)
            onPresetRackEffectsApplied();
    }

    parsed.midiChannel = sl.midiChannel;
    parsed.outputBus = sl.outputBus;
    parsed.triggerOnNoteOff = sl.triggerOnNoteOff;
    parsed.useLoopPoints = sl.useLoopPoints;
    parsed.instrument.bundledPresetPaths = existingPaths;
    parsed.instrument.activeBundledPresetIndex = presetIndex;

    sl.sampleMap = parsed;
    sl.name = (isSf2Ref && parsed.instrument.instrumentName.isNotEmpty())
                  ? parsed.instrument.instrumentName
                  : presetFile.getFileNameWithoutExtension();

    audioProcessor.setSamplerRackState(rackState, true);
    refreshUnits();

    if (index == rackState.activeEditSlotIndex && onActiveSlotSyncedFromRack)
        onActiveSlotSyncedFromRack(index, sl);
    if (onActiveSlotContextChanged)
        onActiveSlotContextChanged(rackState.activeEditSlotIndex, getActiveEditSlot());
    if (onStateChanged)
        onStateChanged();

    ToastOverlay::show("Slot #" + juce::String(index + 1) + " Preset: " + sl.name);
}

void SamplerRackComponent::openSlotInSampleMapEditor(int index)
{
    if (index < 0 || index >= static_cast<int>(rackState.slots.size()))
        return;

    auto& sl = rackState.slots[static_cast<size_t>(index)];
    sl.sampleMap.midiChannel = juce::jlimit(0, 16, sl.midiChannel);
    sl.sampleMap.outputBus = juce::jlimit(0, AudioEngine::MaxOutputBuses - 1, sl.outputBus);
    sl.sampleMap.triggerOnNoteOff = sl.triggerOnNoteOff;
    sl.sampleMap.useLoopPoints = sl.useLoopPoints;
    rackState.activeEditSlotIndex = index;
    audioProcessor.setSamplerRackState(rackState, false);
    refreshUnits();
    if (onEditSlotInSampleMapRequested)
        onEditSlotInSampleMapRequested(index, sl);
}

int SamplerRackComponent::countLayeredPeersForSlot(int index) const
{
    if (index < 0 || index >= static_cast<int>(rackState.slots.size()))
        return 1;

    const auto& target = rackState.slots[static_cast<size_t>(index)];
    if (!target.enabled || target.muted)
        return 1;

    int count = 0;
    for (size_t i = 0; i < rackState.slots.size(); ++i)
    {
        const auto& other = rackState.slots[i];
        if (!other.enabled || other.muted)
            continue;
        if (static_cast<int>(i) == index
            || target.midiChannel == 0
            || other.midiChannel == 0
            || other.midiChannel == target.midiChannel)
            ++count;
    }
    return std::max(1, count);
}

void SamplerRackComponent::updateSlotState(int index, const SamplerRackSlotState& updated, bool rebuildLayout)
{
    if (index < 0 || index >= static_cast<int>(rackState.slots.size()))
        return;

    const bool midiOrMuteChanged =
        (rackState.slots[static_cast<size_t>(index)].midiChannel != updated.midiChannel)
        || (rackState.slots[static_cast<size_t>(index)].muted != updated.muted)
        || (rackState.slots[static_cast<size_t>(index)].enabled != updated.enabled);

    rackState.slots[static_cast<size_t>(index)] = updated;
    auto& sl = rackState.slots[static_cast<size_t>(index)];
    sl.midiChannel = juce::jlimit(0, 16, sl.midiChannel);
    sl.outputBus = juce::jlimit(0, AudioEngine::MaxOutputBuses - 1, sl.outputBus);
    sl.sampleMap.midiChannel = sl.midiChannel;
    sl.sampleMap.outputBus = sl.outputBus;
    sl.sampleMap.triggerOnNoteOff = sl.triggerOnNoteOff;
    sl.sampleMap.useLoopPoints = sl.useLoopPoints;
    audioProcessor.setSamplerRackState(rackState, false);

    if (rebuildLayout)
    {
        if (index < unitComponents.size())
            unitComponents[index]->syncFromSlot(sl, index, static_cast<int>(rackState.slots.size()),
                                                index == rackState.activeEditSlotIndex,
                                                countLayeredPeersForSlot(index));
        rackBay.resized();
        rackBay.repaint();
    }
    else if (midiOrMuteChanged)
    {
        for (int i = 0; i < unitComponents.size() && i < static_cast<int>(rackState.slots.size()); ++i)
        {
            unitComponents[i]->syncFromSlot(rackState.slots[static_cast<size_t>(i)],
                                            i,
                                            static_cast<int>(rackState.slots.size()),
                                            i == rackState.activeEditSlotIndex,
                                            countLayeredPeersForSlot(i));
        }
    }

    if (index == rackState.activeEditSlotIndex && onActiveSlotSyncedFromRack)
        onActiveSlotSyncedFromRack(index, sl);
    if (onActiveSlotContextChanged)
        onActiveSlotContextChanged(rackState.activeEditSlotIndex, getActiveEditSlot());

    if (onStateChanged)
        onStateChanged();
}

void SamplerRackComponent::moveSlot(int fromIdx, int toIdx)
{
    const int n = static_cast<int>(rackState.slots.size());
    if (fromIdx < 0 || fromIdx >= n || toIdx < 0 || toIdx >= n || fromIdx == toIdx)
        return;

    std::swap(rackState.slots[static_cast<size_t>(fromIdx)], rackState.slots[static_cast<size_t>(toIdx)]);
    if (rackState.activeEditSlotIndex == fromIdx)
        rackState.activeEditSlotIndex = toIdx;
    else if (rackState.activeEditSlotIndex == toIdx)
        rackState.activeEditSlotIndex = fromIdx;

    audioProcessor.setSamplerRackState(rackState, false);
    refreshUnits();
    if (onActiveSlotContextChanged)
        onActiveSlotContextChanged(rackState.activeEditSlotIndex, getActiveEditSlot());
    if (onStateChanged) onStateChanged();
}

void SamplerRackComponent::removeSlot(int index)
{
    const int n = static_cast<int>(rackState.slots.size());
    if (index < 0 || index >= n)
        return;

    const SamplerRackSlotState removedSlot = rackState.slots[static_cast<size_t>(index)];
    const bool wasActiveEditSlot = (rackState.activeEditSlotIndex == index);

    audioEngine.stopAllZoneVoices(true);
    rackState.slots.erase(rackState.slots.begin() + index);
    if (wasActiveEditSlot)
        rackState.activeEditSlotIndex = -1;
    else if (rackState.activeEditSlotIndex > index)
        --rackState.activeEditSlotIndex;

    if (wasActiveEditSlot || rackState.slots.empty() || rackState.activeEditSlotIndex < 0)
        audioProcessor.setSampleMapState({});

    audioProcessor.setSamplerRackState(rackState, false);
    refreshUnits();
    if (onSlotRemoved)
        onSlotRemoved(index, removedSlot, wasActiveEditSlot, rackState.slots.empty());
    if (onActiveSlotContextChanged)
        onActiveSlotContextChanged(rackState.activeEditSlotIndex, getActiveEditSlot());
    if (onStateChanged) onStateChanged();
}

void SamplerRackComponent::setAllCollapsed(bool shouldCollapse)
{
    for (auto& sl : rackState.slots)
        sl.collapsed = shouldCollapse;
    audioProcessor.setSamplerRackState(rackState, false);
    refreshUnits();
    if (onStateChanged) onStateChanged();
}

void SamplerRackComponent::refreshUnits()
{
    const int total = static_cast<int>(rackState.slots.size());
    while (unitComponents.size() > total)
        unitComponents.removeLast();

    while (unitComponents.size() < total)
    {
        const int idx = unitComponents.size();
        auto* u = new SamplerRackUnitComponent(*this, audioProcessor, audioEngine, idx, total, idx == rackState.activeEditSlotIndex);
        unitComponents.add(u);
        rackBay.addAndMakeVisible(u);
    }

    for (int i = 0; i < total; ++i)
    {
        unitComponents[i]->syncFromSlot(rackState.slots[static_cast<size_t>(i)],
                                        i,
                                        total,
                                        i == rackState.activeEditSlotIndex,
                                        countLayeredPeersForSlot(i));
    }

    slotCountLabel.setText(juce::String(total) + (total == 1 ? " Instrument" : " Instruments"),
                           juce::dontSendNotification);

    rackBay.resized();
    rackBay.repaint();
    repaint();
}

void SamplerRackComponent::timerCallback()
{
    if (!isShowing())
        return;

    const int n = std::min(unitComponents.size(), AudioEngine::MaxSamplerRackSlots);
    for (int i = 0; i < n; ++i)
    {
        const float pk = audioEngine.consumeRackSlotPeak(i);
        unitComponents[i]->updatePeakMeter(pk);
    }
}

bool SamplerRackComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        juce::File file(f);
        if (file.hasFileExtension("owmap;samplemap;dspreset;dslibrary;sfz;sf2;exs;adv;adg;xpm;multisample;sbpack;sbp;xml;zip;wav;mp3;flac;aif;aiff;aifc;ogg;m4a;caf;aac"))
            return true;
    }
    return false;
}

void SamplerRackComponent::fileDragEnter(const juce::StringArray&, int, int)
{
    isFileDragOver = true;
    repaint();
}

void SamplerRackComponent::fileDragExit(const juce::StringArray&)
{
    isFileDragOver = false;
    repaint();
}

void SamplerRackComponent::filesDropped(const juce::StringArray& files, int, int)
{
    isFileDragOver = false;
    for (const auto& f : files)
        createSlotFromFile(juce::File(f));
    repaint();
}

void SamplerRackComponent::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark);
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawHorizontalLine(52, 0.0f, static_cast<float>(getWidth()));
    OpenWavLookAndFeel::drawButtonGroup(g, { &loadMapFilesBtn, &expandAllBtn, &foldAllBtn, &openMixerBtn, &clearAllBtn });
}

void SamplerRackComponent::paintOverChildren(juce::Graphics& g)
{
    if (isFileDragOver)
        OpenWavLookAndFeel::drawDropOverlay(g, getLocalBounds(), "Drop Instrument (.owmap / .sfz / .sf2 / .exs / .adv / .xpm / .multisample / .zip) or Audio Files");
}

void SamplerRackComponent::resized()
{
    auto area = getLocalBounds();

    auto topBar = area.removeFromTop(52).reduced(12, 10);
    const int btnH = 30;

    auto titleArea = topBar.removeFromLeft(210);
    rackTitleLabel.setBounds(titleArea.removeFromTop(18));
    rackSubtitleLabel.setBounds(titleArea);

    slotCountLabel.setBounds(topBar.removeFromLeft(96).withHeight(btnH));
    topBar.removeFromLeft(6);

    addSamplerBtn.setBounds(topBar.removeFromLeft(118).withHeight(btnH));
    topBar.removeFromLeft(8);

    loadMapFilesBtn.setBounds(topBar.removeFromLeft(32).withHeight(btnH));
    topBar.removeFromLeft(4);
    expandAllBtn.setBounds(topBar.removeFromLeft(32).withHeight(btnH));
    topBar.removeFromLeft(4);
    foldAllBtn.setBounds(topBar.removeFromLeft(32).withHeight(btnH));
    topBar.removeFromLeft(4);
    openMixerBtn.setBounds(topBar.removeFromLeft(32).withHeight(btnH));
    topBar.removeFromLeft(4);
    clearAllBtn.setBounds(topBar.removeFromLeft(32).withHeight(btnH));

    rackViewport.setBounds(area);
    rackBay.resized();
}

void SamplerRackComponent::RackBayComponent::paint(juce::Graphics& g)
{
    auto area = getLocalBounds();
    g.fillAll(juce::Colour(14, 16, 18));

    constexpr int railWidth = 38;
    auto leftRail = area.removeFromLeft(railWidth);
    auto rightRail = area.removeFromRight(railWidth);

    g.setColour(juce::Colour(22, 25, 29));
    g.fillRect(leftRail);
    g.fillRect(rightRail);

    g.setColour(juce::Colour(42, 46, 54));
    g.drawVerticalLine(leftRail.getRight(), 0.0f, static_cast<float>(getHeight()));
    g.drawVerticalLine(rightRail.getX(), 0.0f, static_cast<float>(getHeight()));

    constexpr int uHeight = 44;
    g.setColour(juce::Colour(34, 38, 44));
    for (int y = 22; y < getHeight(); y += uHeight)
    {
        g.fillEllipse(leftRail.getCentreX() - 3.5f, static_cast<float>(y) - 3.5f, 7.0f, 7.0f);
        g.fillEllipse(rightRail.getCentreX() - 3.5f, static_cast<float>(y) - 3.5f, 7.0f, 7.0f);
    }

    if (owner.unitComponents.isEmpty())
        owner.drawEmptyRackPlaceholder(g, getLocalBounds().reduced(railWidth + 20, 20));
}

void SamplerRackComponent::RackBayComponent::resized()
{
    constexpr int gap = 6;
    constexpr int topPad = 12;

    int requiredHeight = topPad + 24;
    for (auto* u : owner.unitComponents)
        requiredHeight += u->getDesiredHeight() + gap;

    const int viewportHeight = owner.rackViewport.getHeight();
    const int targetHeight = std::max(requiredHeight, viewportHeight);
    const int targetWidth = owner.rackViewport.getWidth();

    if (targetWidth > 0 && (getWidth() != targetWidth || getHeight() != targetHeight))
    {
        setSize(targetWidth, targetHeight);
        return;
    }

    int y = topPad;
    for (auto* u : owner.unitComponents)
    {
        const int h = u->getDesiredHeight();
        u->setBounds(12, y, getWidth() - 24, h);
        y += h + gap;
    }
}

void SamplerRackComponent::drawEmptyRackPlaceholder(juce::Graphics& g, const juce::Rectangle<int>& area)
{
    auto center = area.toFloat();
    const float boxW = juce::jmin(560.0f, center.getWidth());
    const float boxH = 205.0f;
    auto box = juce::Rectangle<float>(center.getCentreX() - boxW * 0.5f,
                                      center.getCentreY() - boxH * 0.5f,
                                      boxW, boxH);

    g.setColour(juce::Colour(45, 50, 60));
    float dashPattern[] = { 6.0f, 4.0f };
    g.drawDashedLine(juce::Line<float>(box.getTopLeft(), box.getTopRight()), dashPattern, 2, 1.5f);
    g.drawDashedLine(juce::Line<float>(box.getTopRight(), box.getBottomRight()), dashPattern, 2, 1.5f);
    g.drawDashedLine(juce::Line<float>(box.getBottomRight(), box.getBottomLeft()), dashPattern, 2, 1.5f);
    g.drawDashedLine(juce::Line<float>(box.getBottomLeft(), box.getTopLeft()), dashPattern, 2, 1.5f);

    g.setColour(juce::Colours::white);
    g.setFont(OpenWavLookAndFeel::getTitleFont(16.0f));
    g.drawText("Sampler Rack is Empty", box.removeFromTop(66), juce::Justification::centred);

    g.setColour(OpenWavLookAndFeel::textSecondary);
    g.setFont(OpenWavLookAndFeel::getBodyFont(12.5f, false));
    g.drawFittedText("Click '+ Add Sampler', drop .owmap / .sfz / .sf2 / .exs / .adv / .xpm / .multisample / .zip instruments here, or click 'Fold to Rack' inside the Sample Map Editor.",
                     box.removeFromTop(46).reduced(24.0f, 0.0f).toNearestInt(),
                     juce::Justification::centred, 2);

    g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.85f));
    g.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, false));
    g.drawText("Each loaded instrument can be folded into the rack and routed by MIDI Channel (1-16) to its own DAW stereo output (Out 1-16).",
               box.removeFromTop(34), juce::Justification::centred);
}

} // namespace openwav
