#include "PerformanceComponent.h"
#include "WaveScriptEditorDialog.h"
#include <cmath>
#include <algorithm>

#if __has_include(<BinaryData.h>)
 #include <BinaryData.h>
#endif

namespace openwav
{

// ─────────────────────────────────────────────────────────────────────────────
//  SampleSonics Brand Logo Resource Loader
// ─────────────────────────────────────────────────────────────────────────────
static juce::Image getSampleSonicsLogo()
{
    static juce::Image cachedLogo;
    static bool attemptedLoad = false;

    if (attemptedLoad)
        return cachedLogo;

    attemptedLoad = true;
    juce::Image rawImage;

#if defined(JUCE_BINARYDATA_H_INCLUDED) || __has_include(<BinaryData.h>)
    int dataSize = 0;
    const char* data = BinaryData::getNamedResource("samplesonics_com_png", dataSize);
    if (data == nullptr)
        data = BinaryData::getNamedResource("samplesonics.com.png", dataSize);

    if (data != nullptr && dataSize > 0)
        rawImage = juce::ImageFileFormat::loadFrom(data, static_cast<size_t>(dataSize));
#endif

    if (!rawImage.isValid())
    {
        const juce::String filename = "samplesonics.com.png";
        const juce::File searchPaths[] = {
            juce::File::getCurrentWorkingDirectory().getChildFile(filename),
            juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory().getChildFile(filename),
            juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory().getParentDirectory().getChildFile("Resources").getChildFile(filename),
            juce::File("/Users/eoinodowd/Desktop/owmb latest").getChildFile(filename)
        };

        for (const auto& f : searchPaths)
        {
            if (f.existsAsFile())
            {
                rawImage = juce::ImageFileFormat::loadFrom(f);
                if (rawImage.isValid())
                    break;
            }
        }
    }

    if (!rawImage.isValid())
        return {};

    // Convert to ARGB with transparent background so the white soundwave mark
    // floats cleanly onto any metallic chassis gradient with crisp anti-aliasing
    int w = rawImage.getWidth();
    int h = rawImage.getHeight();
    cachedLogo = juce::Image(juce::Image::ARGB, w, h, true);

    juce::Image::BitmapData srcData(rawImage, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData dstData(cachedLogo, juce::Image::BitmapData::writeOnly);

    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            auto c = srcData.getPixelColour(x, y);
            float lum = c.getBrightness();
            // Background is ~54/255 (0.21), foreground white soundwave is ~241/255 (0.945)
            float alpha = juce::jlimit(0.0f, 1.0f, (lum - 0.21f) / (0.94f - 0.21f));
            dstData.setPixelColour(x, y, juce::Colours::white.withAlpha(alpha));
        }
    }

    return cachedLogo;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Rack Overlay Texture Resource Loader
// ─────────────────────────────────────────────────────────────────────────────
static juce::Image getRackOverlayTexture()
{
    static juce::Image cachedOverlay;
    static bool attemptedLoad = false;

    if (attemptedLoad && cachedOverlay.isValid())
        return cachedOverlay;

    attemptedLoad = true;

#if defined(JUCE_BINARYDATA_H_INCLUDED) || __has_include(<BinaryData.h>)
    int dataSize = 0;
    const char* data = BinaryData::getNamedResource("overlay_png", dataSize);
    if (data == nullptr)
        data = BinaryData::getNamedResource("overlay.png", dataSize);

    if (data != nullptr && dataSize > 0)
    {
        cachedOverlay = juce::ImageFileFormat::loadFrom(data, static_cast<size_t>(dataSize));
        if (cachedOverlay.isValid())
            return cachedOverlay;
    }
#endif

    const juce::String filename = "overlay.png";
    const juce::File searchPaths[] = {
        juce::File::getCurrentWorkingDirectory().getChildFile(filename),
        juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory().getChildFile(filename),
        juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory().getParentDirectory().getChildFile("Resources").getChildFile(filename),
        juce::File("/Users/eoinodowd/Desktop/owmb latest").getChildFile(filename)
    };

    for (const auto& f : searchPaths)
    {
        if (f.existsAsFile())
        {
            cachedOverlay = juce::ImageFileFormat::loadFrom(f);
            if (cachedOverlay.isValid())
                return cachedOverlay;
        }
    }

    return cachedOverlay;
}

// ─────────────────────────────────────────────────────────────────────────────
//  RackKnobLookAndFeel Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackKnobLookAndFeel::RackKnobLookAndFeel()
{
}

void RackKnobLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                           float sliderPosProportional, float rotaryStartAngle,
                                           float rotaryEndAngle, juce::Slider& /*slider*/)
{
    auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat().reduced(4.0f);
    float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) / 2.0f;
    float centreX = bounds.getCentreX();
    float centreY = bounds.getCentreY();
    float rx = centreX - radius;
    float ry = centreY - radius;
    float rw = radius * 2.0f;
    float angle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

    // 1. Drop shadow / recess
    g.setColour(juce::Colour(10, 12, 14).withAlpha(0.7f));
    g.fillEllipse(rx + 1.0f, ry + 2.0f, rw, rw);

    // 2. Dial body metallic gradient
    juce::ColourGradient dialGrad(juce::Colour(46, 50, 58), centreX, ry,
                                 juce::Colour(24, 26, 30), centreX, ry + rw, false);
    g.setGradientFill(dialGrad);
    g.fillEllipse(rx, ry, rw, rw);

    // 3. Dial outer metallic rim with vintage knurling/weathering
    g.setColour(juce::Colour(72, 78, 90));
    g.drawEllipse(rx, ry, rw, rw, 1.2f);
    g.setColour(juce::Colour(22, 24, 28));
    g.drawEllipse(rx + 1.0f, ry + 1.0f, rw - 2.0f, rw - 2.0f, 0.8f);

    // 4. Background Track Arc
    juce::Path bgArc;
    bgArc.addCentredArc(centreX, centreY, radius - 4.5f, radius - 4.5f, 0.0f,
                        rotaryStartAngle, rotaryEndAngle, true);
    g.setColour(juce::Colour(36, 40, 48));
    g.strokePath(bgArc, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // 5. Active Value Track Arc (accent coloured)
    if (sliderPosProportional > 0.001f)
    {
        juce::Path valArc;
        valArc.addCentredArc(centreX, centreY, radius - 4.5f, radius - 4.5f, 0.0f,
                            rotaryStartAngle, angle, true);
        g.setColour(accent);
        g.strokePath(valArc, juce::PathStrokeType(3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 6. Inner dial cap
    float innerR = radius * 0.72f;
    juce::ColourGradient capGrad(juce::Colour(34, 38, 44), centreX, centreY - innerR,
                                juce::Colour(18, 20, 24), centreX, centreY + innerR, false);
    g.setGradientFill(capGrad);
    g.fillEllipse(centreX - innerR, centreY - innerR, innerR * 2.0f, innerR * 2.0f);
    g.setColour(juce::Colour(55, 60, 70));
    g.drawEllipse(centreX - innerR, centreY - innerR, innerR * 2.0f, innerR * 2.0f, 1.0f);
    // Subtle inner aged groove
    g.setColour(juce::Colour(16, 18, 22).withAlpha(0.85f));
    g.drawEllipse(centreX - innerR + 1.0f, centreY - innerR + 1.0f, (innerR - 1.0f) * 2.0f, (innerR - 1.0f) * 2.0f, 0.7f);

    // 7. Rotary Pointer needle
    juce::Path p;
    float pointerLength = radius * 0.65f;
    float pointerThickness = 2.2f;
    p.addRoundedRectangle(-pointerThickness * 0.5f, -pointerLength, pointerThickness, pointerLength * 0.75f, 1.0f);
    p.applyTransform(juce::AffineTransform::rotation(angle).translated(centreX, centreY));
    g.setColour(juce::Colours::white);
    g.fillPath(p);
}

// ─────────────────────────────────────────────────────────────────────────────
//  RackKnobControl Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackKnobControl::RackKnobControl(const EffectParamInfo& info,
                                 float initialValue,
                                 juce::Colour accentColour,
                                 std::function<void(float)> onParamChange)
    : paramInfo(info), onChange(std::move(onParamChange))
{
    knobLnf.setAccentColour(accentColour);

    // Title
    titleLabel.setText(info.name.toUpperCase(), juce::dontSendNotification);
    titleLabel.setFont(juce::Font(juce::FontOptions(10.0f).withStyle("Bold")));
    titleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    titleLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(titleLabel);

    if (!info.choiceLabels.isEmpty())
    {
        isChoice = true;
        choiceCombo = std::make_unique<juce::ComboBox>();
        for (int i = 0; i < info.choiceLabels.size(); ++i)
            choiceCombo->addItem(info.choiceLabels[i], i + 1);

        int selectedId = juce::jlimit(1, info.choiceLabels.size(), static_cast<int>(std::round(initialValue)) + 1);
        choiceCombo->setSelectedId(selectedId, juce::dontSendNotification);
        choiceCombo->addListener(this);
        addAndMakeVisible(*choiceCombo);
    }
    else
    {
        isChoice = false;
        knobSlider.setLookAndFeel(&knobLnf);
        knobSlider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        knobSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);

        if (info.isInt)
            knobSlider.setRange(info.minValue, info.maxValue, 1.0);
        else
            knobSlider.setRange(info.minValue, info.maxValue, (info.maxValue - info.minValue) / 200.0);

        knobSlider.setValue(initialValue, juce::dontSendNotification);
        knobSlider.addListener(this);
        knobSlider.addMouseListener(this, false);
        addAndMakeVisible(knobSlider);

        // Value readout label
        valueLabel.setFont(juce::Font(juce::FontOptions(11.0f)));
        valueLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
        valueLabel.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(valueLabel);

        setValue(initialValue, false);
    }
}

RackKnobControl::~RackKnobControl()
{
    knobSlider.setLookAndFeel(nullptr);
}

void RackKnobControl::resized()
{
    auto area = getLocalBounds();
    titleLabel.setBounds(area.removeFromTop(16));

    if (isChoice && choiceCombo)
    {
        area.reduce(4, 8);
        choiceCombo->setBounds(area.withHeight(24).withY(area.getCentreY() - 12));
    }
    else
    {
        valueLabel.setBounds(area.removeFromBottom(16));
        knobSlider.setBounds(area.reduced(2));
    }
}

void RackKnobControl::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && onRightClick)
        onRightClick();
}

void RackKnobControl::sliderValueChanged(juce::Slider* slider)
{
    if (slider == &knobSlider)
    {
        float val = static_cast<float>(knobSlider.getValue());
        setValue(val, false);
        if (onChange)
            onChange(val);
    }
}

void RackKnobControl::comboBoxChanged(juce::ComboBox* comboBox)
{
    if (comboBox == choiceCombo.get())
    {
        float val = static_cast<float>(choiceCombo->getSelectedId() - 1);
        if (onChange)
            onChange(val);
    }
}

void RackKnobControl::setValue(float val, bool sendNotification)
{
    if (isChoice && choiceCombo)
    {
        int id = static_cast<int>(std::round(val)) + 1;
        choiceCombo->setSelectedId(id, sendNotification ? juce::sendNotificationAsync : juce::dontSendNotification);
    }
    else
    {
        knobSlider.setValue(val, sendNotification ? juce::sendNotificationAsync : juce::dontSendNotification);

        juce::String str;
        if (paramInfo.isInt)
        {
            str = juce::String(static_cast<int>(std::round(val)));
        }
        else
        {
            if (std::abs(val) >= 100.0f)
                str = juce::String(static_cast<int>(std::round(val)));
            else if (std::abs(val) >= 10.0f)
                str = juce::String(val, 1);
            else
                str = juce::String(val, 2);
        }

        if (paramInfo.suffix.isNotEmpty())
            str += " " + paramInfo.suffix;

        valueLabel.setText(str, juce::dontSendNotification);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  RackUnitComponent Implementation
// ─────────────────────────────────────────────────────────────────────────────
RackUnitComponent::RackUnitComponent(std::shared_ptr<RackEffectBase> fx,
                                     int unitIndex,
                                     int totalUnits,
                                     std::function<void(int)> onMoveUp,
                                     std::function<void(int)> onMoveDown,
                                     std::function<void(int)> onDelete,
                                     std::function<void()> onParamsChanged,
                                     std::function<void(int, const EffectParamInfo&)> onKnobRightClick)
    : effect(std::move(fx)),
      index(unitIndex),
      totalCount(totalUnits),
      moveUpCallback(std::move(onMoveUp)),
      moveDownCallback(std::move(onMoveDown)),
      deleteCallback(std::move(onDelete)),
      paramsChangedCallback(std::move(onParamsChanged)),
      knobRightClickCallback(std::move(onKnobRightClick))
{
    // Slot label
    slotLabel.setText(juce::String::formatted("#%02d", index + 1), juce::dontSendNotification);
    slotLabel.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    slotLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    slotLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(slotLabel);

    // Power / Bypass toggle button
    bool bypassed = effect ? effect->getBypassed() : false;
    powerButton.setButtonText(bypassed ? "BYPASS" : "ACTIVE");
    powerButton.setClickingTogglesState(true);
    powerButton.setToggleState(!bypassed, juce::dontSendNotification);
    powerButton.addListener(this);
    addAndMakeVisible(powerButton);

    // Effect title badge
    titleBadge.setText(effect ? effect->getName().toUpperCase() : "MODULE", juce::dontSendNotification);
    titleBadge.setFont(juce::Font(juce::FontOptions(12.0f).withStyle("Bold")));
    titleBadge.setColour(juce::Label::textColourId, juce::Colours::white);
    titleBadge.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(titleBadge);

    // Presets combo
    if (effect)
    {
        if (auto scriptFx = std::dynamic_pointer_cast<RackScriptDSP>(effect))
        {
            presetCombo.setTextWhenNothingSelected("Custom WaveScript");
            const auto& wsPresets = WaveScriptCompiler::getFactoryPresets();
            std::vector<juce::String> catOrder;
            std::map<juce::String, juce::PopupMenu> catMenus;

            for (size_t i = 0; i < wsPresets.size(); ++i)
            {
                const juce::String cat = wsPresets[i].category.isNotEmpty() ? wsPresets[i].category : "General";
                if (catMenus.find(cat) == catMenus.end())
                    catOrder.push_back(cat);
                catMenus[cat].addItem(static_cast<int>(i) + 1, wsPresets[i].name);
            }
            for (const auto& cat : catOrder)
                presetCombo.getRootMenu()->addSubMenu(cat, catMenus[cat]);

            const int activeIdx = scriptFx->getActivePresetIndex();
            if (activeIdx >= 0)
                presetCombo.setSelectedId(activeIdx + 1, juce::dontSendNotification);
        }
        else
        {
            auto presets = effect->getPresetNames();
            for (int i = 0; i < presets.size(); ++i)
                presetCombo.addItem("Preset: " + presets[i], i + 1);

            if (!presets.isEmpty())
                presetCombo.setSelectedId(1, juce::dontSendNotification);
        }

        presetCombo.addListener(this);
        addAndMakeVisible(presetCombo);
    }

    // Reorder and Delete buttons
    btnMoveUp.setComponentID("iconOnlyBtn");
    btnMoveUp.setTooltip("Move Effect Up");
    btnMoveUp.addListener(this);
    btnMoveDown.setComponentID("iconOnlyBtn");
    btnMoveDown.setTooltip("Move Effect Down");
    btnMoveDown.addListener(this);
    btnDelete.setComponentID("iconOnlyBtn");
    btnDelete.setTooltip("Remove Effect");
    btnDelete.addListener(this);
    OpenWavLookAndFeel::groupButtons({ &btnMoveUp, &btnMoveDown, &btnDelete });

    btnMoveUp.setEnabled(index > 0);
    btnMoveDown.setEnabled(index < totalCount - 1);

    addAndMakeVisible(btnMoveUp);
    addAndMakeVisible(btnMoveDown);
    addAndMakeVisible(btnDelete);

    if (effect && effect->getType() == PerformanceEffectType::ScriptDSP)
    {
        btnEditScript.setColour(juce::TextButton::buttonColourId, juce::Colour(16, 185, 129).withAlpha(0.26f));
        btnEditScript.setColour(juce::TextButton::textColourOffId, juce::Colour(52, 211, 153));
        btnEditScript.setTooltip("Open Live WaveScript DSP Code Editor (write real-time @init / @block / @sample audio code)");
        btnEditScript.addListener(this);
        addAndMakeVisible(btnEditScript);
    }
    else
    {
        addChildComponent(btnEditScript);
    }

    if (effect && effect->getType() == PerformanceEffectType::MidiLFO)
    {
        btnMapLfo.setColour(juce::TextButton::buttonColourId, juce::Colour(168, 85, 247).withAlpha(0.26f));
        btnMapLfo.setColour(juce::TextButton::textColourOffId, juce::Colour(216, 180, 254));
        btnMapLfo.setTooltip("Map this MIDI LFO to any Effect Rack parameter or MIDI CC / Pitch Bend");
        btnMapLfo.addListener(this);
        addAndMakeVisible(btnMapLfo);
        updateLfoMapButtonText();
    }
    else
    {
        addChildComponent(btnMapLfo);
    }

    if (effect && effect->getType() == PerformanceEffectType::ConvolutionReverb)
    {
        btnLoadIr.setColour(juce::TextButton::buttonColourId, juce::Colour(45, 212, 191).withAlpha(0.24f));
        btnLoadIr.setColour(juce::TextButton::textColourOffId, juce::Colour(94, 234, 212));
        btnLoadIr.setTooltip("Load an Impulse Response (.wav, .aif, .flac) file for Convolution Reverb");
        btnLoadIr.addListener(this);
        addAndMakeVisible(btnLoadIr);
        updateIrButtonText();
    }
    else
    {
        addChildComponent(btnLoadIr);
    }

    if (effect && effect->getType() == PerformanceEffectType::WavetableSynth)
    {
        btnLoadWavetable.setColour(juce::TextButton::buttonColourId, juce::Colour(56, 189, 248).withAlpha(0.24f));
        btnLoadWavetable.setColour(juce::TextButton::textColourOffId, juce::Colour(125, 211, 252));
        btnLoadWavetable.setTooltip("Click or drop any audio sample (.wav, .aif, .flac, .ogg, .mp3) onto this card to build a wavetable");
        btnLoadWavetable.addListener(this);
        addAndMakeVisible(btnLoadWavetable);
        updateWavetableButtonText();
    }
    else
    {
        addChildComponent(btnLoadWavetable);
    }

    if (effect && effect->getType() == PerformanceEffectType::TinySoundFont)
    {
        btnLoadSf2.setColour(juce::TextButton::buttonColourId, juce::Colour(168, 85, 247).withAlpha(0.24f));
        btnLoadSf2.setColour(juce::TextButton::textColourOffId, juce::Colour(216, 180, 254));
        btnLoadSf2.setTooltip("Click or drop any SoundFont 2 (.sf2) file onto this card for instant zero-extraction playback");
        btnLoadSf2.addListener(this);
        addAndMakeVisible(btnLoadSf2);
        updateSf2ButtonText();
    }
    else
    {
        addChildComponent(btnLoadSf2);
    }

    rebuildParameterControls();
}

void RackUnitComponent::rebuildParameterControls()
{
    controls.clear();
    if (!effect)
        return;

    titleBadge.setText(effect->getName().toUpperCase(), juce::dontSendNotification);
    if (auto scriptFx = std::dynamic_pointer_cast<RackScriptDSP>(effect))
    {
        const int activeIdx = scriptFx->getActivePresetIndex();
        presetCombo.setSelectedId(activeIdx >= 0 ? (activeIdx + 1) : 0, juce::dontSendNotification);
    }

    auto paramInfos = effect->getParameterInfos();
    auto accent = effect->getAccentColour();

    for (const auto& info : paramInfos)
    {
        float initVal = effect->getParameter(info.id);
        auto* ctrl = new RackKnobControl(info, initVal, accent, [this, id = info.id](float val) {
            if (effect)
                effect->setParameter(id, val);
            if (paramsChangedCallback)
                paramsChangedCallback();
        });
        if (knobRightClickCallback)
        {
            ctrl->onRightClick = [this, info]() {
                knobRightClickCallback(index, info);
            };
        }
        controls.add(ctrl);
        addAndMakeVisible(ctrl);
    }
}

RackUnitComponent::~RackUnitComponent()
{
}

void RackUnitComponent::paint(juce::Graphics& g)
{
    auto fullBounds = getLocalBounds().toFloat();
    auto bounds = fullBounds.withTrimmedBottom(4.0f);
    bool isBypassed = effect ? effect->getBypassed() : false;
    const juce::Colour accent = effect ? effect->getAccentColour() : OpenWavLookAndFeel::accentCyan;
    const juce::Colour effectiveAccent = isBypassed ? accent.withSaturation(0.25f).withAlpha(0.30f) : accent;
    constexpr float earWidth = 38.0f;
    const auto faceArea = bounds.withTrimmedLeft(earWidth).withTrimmedRight(earWidth);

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

    // Deterministic grunge wear (seeded per effect instance so it never flickers)
    {
        g.saveState();
        juce::Path clipPath;
        clipPath.addRoundedRectangle(bounds, 5.0f);
        g.reduceClipRegion(clipPath);

        const juce::int64 seed = effect ? (effect->getName().hashCode64() ^ static_cast<juce::int64>(reinterpret_cast<uintptr_t>(this) & 0xFFFF))
                                        : static_cast<juce::int64>(0x2B7E1516LL);
        juce::Random rng(seed);

        // Scuffed brushed metal grain
        for (float y = bounds.getY() + 2.0f; y < bounds.getBottom(); y += 3.0f)
        {
            const float a = 0.015f + rng.nextFloat() * 0.025f;
            g.setColour(rng.nextBool() ? juce::Colours::white.withAlpha(a)
                                       : juce::Colours::black.withAlpha(a * 1.4f));
            g.fillRect(bounds.getX(), y, bounds.getWidth(), 1.0f);
        }

        // Grime / dust / oil smudges
        for (int i = 0; i < 8; ++i)
        {
            const float sx = bounds.getX() + rng.nextFloat() * bounds.getWidth();
            const float sy = bounds.getY() + rng.nextFloat() * bounds.getHeight();
            const float sr = 26.0f + rng.nextFloat() * 64.0f;
            const juce::Colour grimeCol = rng.nextBool()
                ? juce::Colour(10, 9, 8).withAlpha(0.16f + rng.nextFloat() * 0.14f)
                : juce::Colour(70, 56, 38).withAlpha(0.06f + rng.nextFloat() * 0.08f);
            juce::ColourGradient smudge(grimeCol, sx, sy, grimeCol.withAlpha(0.0f), sx + sr, sy + sr * 0.6f, true);
            g.setGradientFill(smudge);
            g.fillEllipse(sx - sr, sy - sr * 0.6f, sr * 2.0f, sr * 1.2f);
        }

        // Fine surface scratches
        for (int i = 0; i < 16; ++i)
        {
            const float x1 = bounds.getX() + rng.nextFloat() * bounds.getWidth();
            const float y1 = bounds.getY() + rng.nextFloat() * bounds.getHeight();
            const float len = 10.0f + rng.nextFloat() * 48.0f;
            const float angle = (rng.nextFloat() - 0.5f) * 0.35f;
            const float x2 = x1 + std::cos(angle) * len;
            const float y2 = y1 + std::sin(angle) * len;
            g.setColour(juce::Colour(195, 190, 178).withAlpha(0.05f + rng.nextFloat() * 0.08f));
            g.drawLine(x1, y1, x2, y2, 0.7f + rng.nextFloat() * 0.4f);
        }

        // Paint chips & worn bare-metal flecks along top & bottom edges
        for (int i = 0; i < 20; ++i)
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
        for (int i = 0; i < 75; ++i)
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

    // Chassis Overlay Texture (50% opacity)
    drawRackOverlay(g, bounds);

    // Soft vertical accent glow wash along the top of the faceplate
    if (effect && !isBypassed)
    {
        const float washH = std::min(38.0f, bounds.getHeight() * 0.65f);
        juce::ColourGradient washGrad(accent.withAlpha(0.18f), 0.0f, bounds.getY(),
                                      accent.withAlpha(0.0f), 0.0f, bounds.getY() + washH, false);
        g.setGradientFill(washGrad);
        g.fillRect(faceArea.withHeight(washH));
    }

    // Deeply Recessed Stamped Control Well behind the knob row
    if (bounds.getHeight() > 74.0f)
    {
        auto wellRect = faceArea.withTrimmedTop(38.0f).withTrimmedBottom(8.0f).reduced(10.0f, 0.0f);
        g.setColour(juce::Colours::black.withAlpha(0.48f));
        g.fillRoundedRectangle(wellRect, 5.0f);
        // Inner top shadow inside recessed well
        juce::ColourGradient wellShadow(juce::Colours::black.withAlpha(0.65f), 0.0f, wellRect.getY(),
                                        juce::Colours::transparentBlack, 0.0f, wellRect.getY() + 10.0f, false);
        g.setGradientFill(wellShadow);
        g.fillRoundedRectangle(wellRect.withHeight(10.0f), 5.0f);
        // Lower rim catch-light
        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.drawHorizontalLine(static_cast<int>(wellRect.getBottom()), wellRect.getX() + 4.0f, wellRect.getRight() - 4.0f);
        g.setColour(juce::Colours::black.withAlpha(0.75f));
        g.drawRoundedRectangle(wellRect, 5.0f, 1.0f);
    }

    // Hard-lit 3D top chamfer highlight + bottom shadow bevel
    g.setColour(juce::Colours::white.withAlpha(0.17f));
    g.fillRect(faceArea.getX() + 1.0f, bounds.getY() + 3.0f, faceArea.getWidth() - 2.0f, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.05f));
    g.fillRect(faceArea.getX() + 1.0f, bounds.getY() + 4.0f, faceArea.getWidth() - 2.0f, 2.0f);
    g.setColour(juce::Colours::black.withAlpha(0.85f));
    g.fillRect(faceArea.getX(), bounds.getBottom() - 2.0f, faceArea.getWidth(), 2.0f);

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

    // 3. Recessed Seams separating rack ears from module faceplate
    g.setColour(juce::Colours::black.withAlpha(0.85f));
    g.drawVerticalLine(static_cast<int>(leftEar.getRight()), bounds.getY(), bounds.getBottom());
    g.drawVerticalLine(static_cast<int>(rightEar.getX()), bounds.getY(), bounds.getBottom());
    g.setColour(juce::Colours::white.withAlpha(0.11f));
    g.drawVerticalLine(static_cast<int>(leftEar.getRight()) + 1, bounds.getY() + 2.0f, bounds.getBottom() - 2.0f);
    g.drawVerticalLine(static_cast<int>(rightEar.getX()) - 1, bounds.getY() + 2.0f, bounds.getBottom() - 2.0f);

    // 4. Precision Metallic Rack Mount Screws
    auto drawScrew = [&g](float cx, float cy) {
        const float r = 5.4f;
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillEllipse(cx - r - 1.0f, cy - r - 0.5f, (r + 1.0f) * 2.0f, (r + 1.0f) * 2.0f);
        juce::ColourGradient sGrad(juce::Colour(88, 96, 108), cx - r * 0.4f, cy - r * 0.6f,
                                   juce::Colour(24, 27, 32), cx + r * 0.6f, cy + r * 0.7f, true);
        g.setGradientFill(sGrad);
        g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
        g.setColour(juce::Colours::white.withAlpha(0.18f));
        g.drawEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f, 0.8f);
        g.setColour(juce::Colour(14, 16, 20));
        g.drawLine(cx - 2.8f, cy - 2.8f, cx + 2.8f, cy + 2.8f, 1.25f);
        g.drawLine(cx - 2.8f, cy + 2.8f, cx + 2.8f, cy - 2.8f, 1.25f);
    };

    drawScrew(leftEar.getCentreX(), bounds.getY() + 18.0f);
    drawScrew(leftEar.getCentreX(), bounds.getBottom() - 18.0f);
    drawScrew(rightEar.getCentreX(), bounds.getY() + 18.0f);
    drawScrew(rightEar.getCentreX(), bounds.getBottom() - 18.0f);

    // 5. Glowing Top Accent Color Strip
    if (effect)
    {
        g.setColour(effectiveAccent);
        g.fillRoundedRectangle(faceArea.getX(), bounds.getY(), faceArea.getWidth(), 3.0f, 1.5f);
    }

    // 6. SampleSonics Brand Logo
    drawSampleSonicsLogo(g, bounds, earWidth);

    // 7. If bypassed, draw subtle cool darkening overlay
    if (isBypassed)
    {
        g.setColour(juce::Colour(8, 10, 14).withAlpha(0.38f));
        g.fillRect(faceArea);
    }

    // 8. Outer Crisp Bevel / Border (subtle accent tint when active)
    g.setColour(isBypassed ? juce::Colour(48, 54, 62) : accent.withAlpha(0.45f));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 5.0f, 1.1f);

    // 9. Drop highlight overlay for Wavetable / TinySoundFont drag-and-drop
    if (isFileDragHovering)
    {
        const bool isSf2 = (effect && effect->getType() == PerformanceEffectType::TinySoundFont);
        const auto dropArea = bounds.reduced(earWidth, 1.0f);
        const auto col = isSf2 ? juce::Colour(168, 85, 247) : juce::Colour(56, 189, 248);
        g.setColour(col.withAlpha(0.18f));
        g.fillRoundedRectangle(dropArea, 4.0f);
        g.setColour(col.brighter(0.35f));
        g.drawRoundedRectangle(dropArea.reduced(1.0f), 4.0f, 2.0f);
        g.setFont(juce::Font(juce::FontOptions(14.0f).withStyle("Bold")));
        g.drawText(isSf2 ? "Drop SoundFont 2 (.sf2) File to Load" : "Drop Audio Sample to Build Wavetable",
                   dropArea, juce::Justification::centred, false);
    }
}

void RackUnitComponent::drawRackOverlay(juce::Graphics& g, const juce::Rectangle<float>& bounds)
{
    auto overlayImg = getRackOverlayTexture();
    if (!overlayImg.isValid())
        return;

    int mw = overlayImg.getWidth();
    int mh = overlayImg.getHeight();
    if (mw <= 0 || mh <= 0)
        return;

    g.saveState();
    juce::Path chassisClip;
    chassisClip.addRoundedRectangle(bounds, 5.0f);
    g.reduceClipRegion(chassisClip);
    g.setOpacity(0.50f);

    float scale = static_cast<float>(mh) / std::max(1.0f, bounds.getHeight());
    int srcW = std::min(mw, juce::roundToInt(bounds.getWidth() * scale));
    int srcH = mh;
    int maxShift = std::max(0, mw - srcW);
    int srcX = maxShift > 0 ? (index * 211) % maxShift : 0;

    g.drawImage(overlayImg,
                juce::roundToInt(bounds.getX()), juce::roundToInt(bounds.getY()),
                juce::roundToInt(bounds.getWidth()), juce::roundToInt(bounds.getHeight()),
                srcX, 0, srcW, srcH);
    g.restoreState();
}

void RackUnitComponent::drawSampleSonicsLogo(juce::Graphics& g, const juce::Rectangle<float>& bounds, float earWidth)
{
    auto logoImg = getSampleSonicsLogo();
    if (!logoImg.isValid())
        return;

    bool isBypassed = effect ? effect->getBypassed() : false;
    float alpha = isBypassed ? 0.35f : 0.90f;

    // 1. Header Bar Brand Badge (between preset combo and action buttons)
    float headerY = bounds.getY() + 9.0f;
    float headerH = 24.0f;
    float rightActionX = bounds.getRight() - earWidth - 96.0f;
    float presetRightX = btnEditScript.isVisible()
        ? btnEditScript.getBounds().toFloat().getRight() + 14.0f
        : (presetCombo.isVisible() ? presetCombo.getBounds().toFloat().getRight() + 14.0f
                                   : titleBadge.getBounds().toFloat().getRight() + 14.0f);

    float availableWidth = rightActionX - presetRightX;
    if (availableWidth >= 110.0f)
    {
        // Draw Logo Icon + SAMPLESONICS text
        float iconSize = 20.0f;
        float iconX = rightActionX - 116.0f;
        float iconY = headerY + (headerH - iconSize) * 0.5f;

        g.saveState();
        g.setOpacity(alpha);
        g.drawImage(logoImg,
                    iconX, iconY, iconSize, iconSize,
                    0, 0, logoImg.getWidth(), logoImg.getHeight());
        g.restoreState();

        g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultSansSerifFontName(), 10.0f, juce::Font::bold)));
        g.setColour(juce::Colour(215, 220, 230).withAlpha(alpha));
        g.drawText("SAMPLESONICS", iconX + iconSize + 6.0f, headerY, 90.0f, headerH,
                   juce::Justification::centredLeft, false);
    }
    else if (availableWidth >= 30.0f)
    {
        // Just the logo icon if space is tight
        float iconSize = 20.0f;
        float iconX = rightActionX - iconSize - 8.0f;
        float iconY = headerY + (headerH - iconSize) * 0.5f;

        g.saveState();
        g.setOpacity(alpha);
        g.drawImage(logoImg,
                    iconX, iconY, iconSize, iconSize,
                    0, 0, logoImg.getWidth(), logoImg.getHeight());
        g.restoreState();
    }

    // 2. Subtle Precision Studio Hardware Emblem in Bottom-Right Corner
    float cornerSize = 20.0f;
    float cornerX = bounds.getRight() - earWidth - cornerSize - 14.0f;
    float cornerY = bounds.getBottom() - cornerSize - 10.0f;

    g.saveState();
    g.setOpacity(isBypassed ? 0.20f : 0.65f);
    g.drawImage(logoImg,
                cornerX, cornerY, cornerSize, cornerSize,
                0, 0, logoImg.getWidth(), logoImg.getHeight());
    g.restoreState();
}

void RackUnitComponent::resized()
{
    auto area = getLocalBounds().reduced(38, 6); // Exclude rack ears

    // Top Header Bar
    auto headerArea = area.removeFromTop(30);

    // Left items: Slot badge, Power LED button, Title badge
    slotLabel.setBounds(headerArea.removeFromLeft(36));
    headerArea.removeFromLeft(4);

    powerButton.setBounds(headerArea.removeFromLeft(68).reduced(0, 3));
    headerArea.removeFromLeft(8);

    titleBadge.setBounds(headerArea.removeFromLeft(150).reduced(0, 2));
    headerArea.removeFromLeft(12);

    // Right items: Delete, Down, Up
    btnDelete.setBounds(headerArea.removeFromRight(26).reduced(0, 3));
    headerArea.removeFromRight(4);
    btnMoveDown.setBounds(headerArea.removeFromRight(26).reduced(0, 3));
    headerArea.removeFromRight(4);
    btnMoveUp.setBounds(headerArea.removeFromRight(26).reduced(0, 3));
    headerArea.removeFromRight(12);

    // Center preset combo (+ optional Edit Code, Map LFO, Load IR, or Load/Drop WT button)
    const int extraBtnSpace = btnEditScript.isVisible() ? 106
        : ((btnMapLfo.isVisible() || btnLoadIr.isVisible() || btnLoadWavetable.isVisible() || btnLoadSf2.isVisible()) ? 172 : 0);
    int presetWidth = juce::jlimit(110, 210, headerArea.getWidth() - extraBtnSpace - 16);
    presetCombo.setBounds(headerArea.removeFromLeft(presetWidth).reduced(0, 3));
    if (btnEditScript.isVisible())
    {
        headerArea.removeFromLeft(8);
        btnEditScript.setBounds(headerArea.removeFromLeft(98).reduced(0, 3));
    }
    else if (btnMapLfo.isVisible())
    {
        headerArea.removeFromLeft(8);
        btnMapLfo.setBounds(headerArea.removeFromLeft(164).reduced(0, 3));
    }
    else if (btnLoadIr.isVisible())
    {
        headerArea.removeFromLeft(8);
        btnLoadIr.setBounds(headerArea.removeFromLeft(164).reduced(0, 3));
    }
    else if (btnLoadWavetable.isVisible())
    {
        headerArea.removeFromLeft(8);
        btnLoadWavetable.setBounds(headerArea.removeFromLeft(164).reduced(0, 3));
    }
    else if (btnLoadSf2.isVisible())
    {
        headerArea.removeFromLeft(8);
        btnLoadSf2.setBounds(headerArea.removeFromLeft(164).reduced(0, 3));
    }

    // Parameter Knobs Row
    area.removeFromTop(6);
    int numKnobs = controls.size();
    if (numKnobs > 0)
    {
        int knobWidth = juce::jlimit(54, 96, area.getWidth() / numKnobs);
        int totalWidth = knobWidth * numKnobs;
        int startX = area.getX() + (area.getWidth() - totalWidth) / 2;

        for (int i = 0; i < numKnobs; ++i)
        {
            controls[i]->setBounds(startX + i * knobWidth, area.getY(), knobWidth, area.getHeight());
        }
    }
}

void RackUnitComponent::buttonClicked(juce::Button* button)
{
    if (button == &powerButton)
    {
        bool active = powerButton.getToggleState();
        if (effect)
            effect->setBypassed(!active);

        powerButton.setButtonText(active ? "ACTIVE" : "BYPASS");
        repaint();
        if (paramsChangedCallback)
            paramsChangedCallback();
    }
    else if (button == &btnMoveUp)
    {
        if (moveUpCallback)
            moveUpCallback(index);
    }
    else if (button == &btnMoveDown)
    {
        if (moveDownCallback)
            moveDownCallback(index);
    }
    else if (button == &btnDelete)
    {
        if (deleteCallback)
            deleteCallback(index);
    }
    else if (button == &btnEditScript)
    {
        if (auto scriptFx = std::dynamic_pointer_cast<RackScriptDSP>(effect))
        {
            juce::Component::SafePointer<RackUnitComponent> safeUnit(this);
            WaveScriptEditorDialog::showDialog(this, scriptFx, [safeUnit]() {
                if (safeUnit == nullptr)
                    return;
                safeUnit->rebuildParameterControls();
                safeUnit->resized();
                safeUnit->repaint();
                if (safeUnit->paramsChangedCallback)
                    safeUnit->paramsChangedCallback();
            });
        }
    }
    else if (button == &btnMapLfo)
    {
        if (auto lfoFx = std::dynamic_pointer_cast<RackMidiLFO>(effect))
        {
            if (mapLfoCallback)
                mapLfoCallback(this, lfoFx);
        }
    }
    else if (button == &btnLoadIr)
    {
        if (auto convFx = std::dynamic_pointer_cast<RackConvolutionReverb>(effect))
        {
            irFileChooser = std::make_unique<juce::FileChooser>(
                "Select Impulse Response (.wav, .aif, .flac)",
                juce::File(),
                "*.wav;*.aiff;*.aif;*.flac");

            juce::Component::SafePointer<RackUnitComponent> safeUnit(this);
            irFileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [safeUnit, convFx](const juce::FileChooser& chooser) {
                    const auto file = chooser.getResult();
                    if (file.existsAsFile() && convFx->loadIrFromFile(file))
                    {
                        if (safeUnit != nullptr)
                        {
                            safeUnit->updateIrButtonText();
                            if (safeUnit->paramsChangedCallback)
                                safeUnit->paramsChangedCallback();
                        }
                    }
                });
        }
    }
    else if (button == &btnLoadWavetable)
    {
        if (auto wtFx = std::dynamic_pointer_cast<RackWavetableSynth>(effect))
        {
            wtFileChooser = std::make_unique<juce::FileChooser>(
                "Select Audio Sample for Wavetable (.wav, .aif, .flac, .ogg, .mp3)",
                juce::File(),
                "*.wav;*.aiff;*.aif;*.flac;*.ogg;*.mp3");

            juce::Component::SafePointer<RackUnitComponent> safeUnit(this);
            wtFileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [safeUnit, wtFx](const juce::FileChooser& chooser) {
                    const auto file = chooser.getResult();
                    if (file.existsAsFile() && wtFx->loadWavetableFromFile(file))
                    {
                        if (safeUnit != nullptr)
                        {
                            safeUnit->updateWavetableButtonText();
                            if (safeUnit->paramsChangedCallback)
                                safeUnit->paramsChangedCallback();
                        }
                    }
                });
        }
    }
    else if (button == &btnLoadSf2)
    {
        if (auto tsfFx = std::dynamic_pointer_cast<RackTinySoundFont>(effect))
        {
            sf2FileChooser = std::make_unique<juce::FileChooser>(
                "Select SoundFont 2 (.sf2)",
                juce::File(),
                "*.sf2");

            juce::Component::SafePointer<RackUnitComponent> safeUnit(this);
            sf2FileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [safeUnit, tsfFx](const juce::FileChooser& chooser) {
                    const auto file = chooser.getResult();
                    if (file.existsAsFile() && tsfFx->loadSf2FromFile(file))
                    {
                        if (safeUnit != nullptr)
                        {
                            safeUnit->updateSf2ButtonText();
                            if (safeUnit->paramsChangedCallback)
                                safeUnit->paramsChangedCallback();
                        }
                    }
                });
        }
    }
}

void RackUnitComponent::updateIrButtonText()
{
    if (auto convFx = std::dynamic_pointer_cast<RackConvolutionReverb>(effect))
    {
        const juce::String irName = convFx->getIrDisplayName();
        btnLoadIr.setButtonText("IR: " + (irName.isNotEmpty() ? irName : "Load WAV..."));
    }
}

void RackUnitComponent::updateWavetableButtonText()
{
    if (auto wtFx = std::dynamic_pointer_cast<RackWavetableSynth>(effect))
    {
        const juce::String wtName = wtFx->getSampleDisplayName();
        btnLoadWavetable.setButtonText("WT: " + (wtName.isNotEmpty() ? wtName : "Drop Audio..."));
    }
}

void RackUnitComponent::updateSf2ButtonText()
{
    if (auto tsfFx = std::dynamic_pointer_cast<RackTinySoundFont>(effect))
    {
        const juce::String sfName = tsfFx->getSf2DisplayName();
        btnLoadSf2.setButtonText("SF2: " + (sfName.isNotEmpty() ? sfName : "Drop .sf2..."));

        presetCombo.clear(juce::dontSendNotification);
        const auto presets = tsfFx->getPresetNames();
        for (int i = 0; i < presets.size(); ++i)
            presetCombo.addItem(presets[i], i + 1);
        if (presets.size() > 0)
            presetCombo.setSelectedId(1, juce::dontSendNotification);
    }
}

bool RackUnitComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    if (!effect)
        return false;
    if (effect->getType() == PerformanceEffectType::TinySoundFont)
    {
        for (const auto& path : files)
            if (juce::File(path).hasFileExtension("sf2"))
                return true;
        return false;
    }
    if (effect->getType() == PerformanceEffectType::WavetableSynth)
    {
        for (const auto& path : files)
            if (juce::File(path).hasFileExtension("wav;aiff;aif;flac;ogg;mp3;m4a;caf"))
                return true;
    }
    return false;
}

void RackUnitComponent::fileDragEnter(const juce::StringArray& files, int /*x*/, int /*y*/)
{
    if (isInterestedInFileDrag(files))
    {
        isFileDragHovering = true;
        repaint();
    }
}

void RackUnitComponent::fileDragExit(const juce::StringArray& /*files*/)
{
    if (isFileDragHovering)
    {
        isFileDragHovering = false;
        repaint();
    }
}

void RackUnitComponent::filesDropped(const juce::StringArray& files, int /*x*/, int /*y*/)
{
    isFileDragHovering = false;
    if (auto wtFx = std::dynamic_pointer_cast<RackWavetableSynth>(effect))
    {
        for (const auto& path : files)
        {
            juce::File f(path);
            if (f.existsAsFile() && f.hasFileExtension("wav;aiff;aif;flac;ogg;mp3;m4a;caf"))
            {
                if (wtFx->loadWavetableFromFile(f))
                {
                    updateWavetableButtonText();
                    if (paramsChangedCallback)
                        paramsChangedCallback();
                }
                break;
            }
        }
    }
    else if (auto tsfFx = std::dynamic_pointer_cast<RackTinySoundFont>(effect))
    {
        for (const auto& path : files)
        {
            juce::File f(path);
            if (f.existsAsFile() && f.hasFileExtension("sf2"))
            {
                if (tsfFx->loadSf2FromFile(f))
                {
                    updateSf2ButtonText();
                    if (paramsChangedCallback)
                        paramsChangedCallback();
                }
                break;
            }
        }
    }
    repaint();
}

void RackUnitComponent::updateLfoMapButtonText()
{
    if (auto lfoFx = std::dynamic_pointer_cast<RackMidiLFO>(effect))
    {
        const juce::String lbl = lfoFx->getTargetDisplayLabel();
        btnMapLfo.setButtonText("Map: " + (lbl.isNotEmpty() ? lbl : "Unmapped"));
    }
}

void RackUnitComponent::comboBoxChanged(juce::ComboBox* comboBox)
{
    if (comboBox == &presetCombo && effect)
    {
        int presetIdx = presetCombo.getSelectedId() - 1;
        if (presetIdx >= 0)
        {
            effect->loadPreset(presetIdx);
            if (effect->getType() == PerformanceEffectType::ScriptDSP)
            {
                rebuildParameterControls();
                resized();
                repaint();
            }
            else
            {
                syncKnobValues();
                if (effect->getType() == PerformanceEffectType::ConvolutionReverb)
                    updateIrButtonText();
                else if (effect->getType() == PerformanceEffectType::WavetableSynth)
                    updateWavetableButtonText();
            }
            if (paramsChangedCallback)
                paramsChangedCallback();
        }
    }
}

void RackUnitComponent::syncKnobValues()
{
    if (!effect) return;
    auto pInfos = effect->getParameterInfos();
    for (int i = 0; i < controls.size() && i < static_cast<int>(pInfos.size()); ++i)
    {
        float val = effect->getParameter(pInfos[i].id);
        controls[i]->setValue(val, false);
    }
}

void RackUnitComponent::updateTelemetry()
{
    if (effect)
    {
        float t = effect->getTelemetryMeter();
        if (std::abs(t - telemetryValue) > 0.05f)
        {
            telemetryValue = t;
            repaint();
        }
        if (effect->getType() == PerformanceEffectType::ConvolutionReverb)
        {
            if (auto convFx = std::dynamic_pointer_cast<RackConvolutionReverb>(effect))
            {
                const juce::String irName = convFx->getIrDisplayName();
                const juce::String expected = "IR: " + (irName.isNotEmpty() ? irName : "Load WAV...");
                if (btnLoadIr.getButtonText() != expected)
                    btnLoadIr.setButtonText(expected);
            }
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  PerformanceComponent Implementation
// ─────────────────────────────────────────────────────────────────────────────
PerformanceComponent::PerformanceComponent(AudioEngine& engine)
    : audioEngine(engine), rackBay(*this)
{
    // Rack Title & Count
    rackTitleLabel.setText("SAMPLE MAP FX RACK", juce::dontSendNotification);
    rackTitleLabel.setFont(juce::Font(juce::FontOptions(14.0f).withStyle("Bold")));
    rackTitleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    addAndMakeVisible(rackTitleLabel);

    targetSubtitleLabel.setText("Zones & MIDI Instrument", juce::dontSendNotification);
    targetSubtitleLabel.setFont(juce::Font(juce::FontOptions(10.5f).withStyle("Italic")));
    targetSubtitleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(targetSubtitleLabel);

    unitCountLabel.setText("0 Units Active", juce::dontSendNotification);
    unitCountLabel.setFont(juce::Font(juce::FontOptions(11.0f)));
    unitCountLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(unitCountLabel);

    // Add Effect Button
    btnAddEffect.setComponentID("iconOnlyBtn");
    btnAddEffect.setTooltip("Add Effect to Rack");
    btnAddEffect.onClick = [this] { showAddEffectMenu(); };
    addAndMakeVisible(btnAddEffect);

    // Rack Presets Button
    btnPresets.setComponentID("iconOnlyBtn");
    btnPresets.setTooltip("Load / Save Rack Presets");
    btnPresets.onClick = [this] { showPresetsMenu(); };
    addAndMakeVisible(btnPresets);

    // Clear All Button
    btnClearAll.setComponentID("iconOnlyBtn");
    btnClearAll.setTooltip("Clear All Effects");
    btnClearAll.onClick = [this] {
        audioEngine.getPerformanceRack().clearEffects();
        refreshRack();
    };
    addAndMakeVisible(btnClearAll);

    OpenWavLookAndFeel::groupButtons({ &btnAddEffect, &btnPresets, &btnClearAll });

    // Master Bypass Button
    btnMasterBypass.setComponentID("iconOnlyBtn");
    btnMasterBypass.setTooltip("Toggle Master Bypass");
    btnMasterBypass.setClickingTogglesState(true);
    btnMasterBypass.setToggleState(false, juce::dontSendNotification);
    btnMasterBypass.onClick = [this] {
        bool bypass = btnMasterBypass.getToggleState();
        audioEngine.getPerformanceRack().setMasterBypassed(bypass);
        btnMasterBypass.setButtonText(bypass ? "Bypassed" : "Master Active");
        repaint();
    };
    btnMasterBypass.setButtonText("Master Active");
    addAndMakeVisible(btnMasterBypass);

    // Master Gain
    masterGainLabel.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    masterGainLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    masterGainLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(masterGainLabel);

    masterGainSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    masterGainSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, 18);
    masterGainSlider.setRange(0.0, 2.0, 0.01);
    masterGainSlider.setValue(1.0, juce::dontSendNotification);
    masterGainSlider.textFromValueFunction = [](double val) {
        if (val <= 0.0001) return juce::String("-inf dB");
        double db = 20.0 * std::log10(val);
        return juce::String(db, 1) + " dB";
    };
    masterGainSlider.addListener(this);
    addAndMakeVisible(masterGainSlider);

    // Viewport & Rack Bay
    rackViewport.setViewedComponent(&rackBay, false);
    rackViewport.setScrollBarsShown(true, false);
    addAndMakeVisible(rackViewport);

    startTimerHz(25);
    refreshRack();
}

PerformanceComponent::~PerformanceComponent()
{
    stopTimer();
}

void PerformanceComponent::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark);

    // Toolbar bottom divider
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawHorizontalLine(52, 0.0f, static_cast<float>(getWidth()));
}

void PerformanceComponent::resized()
{
    auto area = getLocalBounds();

    // Top Toolbar (height 52px)
    auto topBar = area.removeFromTop(52).reduced(12, 8);
    int btnH = 32;

    auto titleArea = topBar.removeFromLeft(175);
    rackTitleLabel.setBounds(titleArea.removeFromTop(18));
    targetSubtitleLabel.setBounds(titleArea.removeFromTop(14));

    unitCountLabel.setBounds(topBar.removeFromLeft(95).withHeight(btnH));
    topBar.removeFromLeft(6);

    btnAddEffect.setBounds(topBar.removeFromLeft(34).withHeight(btnH));
    topBar.removeFromLeft(6);
    btnPresets.setBounds(topBar.removeFromLeft(34).withHeight(btnH));
    topBar.removeFromLeft(6);
    btnClearAll.setBounds(topBar.removeFromLeft(34).withHeight(btnH));

    // Right-aligned master controls
    masterGainSlider.setBounds(topBar.removeFromRight(150).withHeight(btnH));
    masterGainLabel.setBounds(topBar.removeFromRight(50).withHeight(btnH));
    topBar.removeFromRight(12);
    btnMasterBypass.setBounds(topBar.removeFromRight(34).withHeight(btnH));

    // Remaining area for rack bay viewport
    rackViewport.setBounds(area);

    // Trigger rack bay resized to calculate required height
    rackBay.resized();
}

void PerformanceComponent::buttonClicked(juce::Button* /*button*/)
{
}

void PerformanceComponent::sliderValueChanged(juce::Slider* slider)
{
    if (slider == &masterGainSlider)
    {
        float g = static_cast<float>(masterGainSlider.getValue());
        audioEngine.getPerformanceRack().setMasterGain(g);
    }
}

void PerformanceComponent::comboBoxChanged(juce::ComboBox* /*comboBox*/)
{
}

void PerformanceComponent::timerCallback()
{
    for (auto* unit : rackUnits)
    {
        if (unit)
        {
            unit->updateTelemetry();
            unit->syncKnobValues();
        }
    }
}

void PerformanceComponent::showAddEffectMenu()
{
    juce::PopupMenu m;

    juce::PopupMenu spatialMenu;
    spatialMenu.addItem(1, "Studio Reverb");
    spatialMenu.addItem(19, "Shimmer Reverb");
    spatialMenu.addItem(25, "IR Convolution Reverb");
    spatialMenu.addItem(2, "Stereo Delay");
    spatialMenu.addItem(11, "Tape & BBD Flanger");
    spatialMenu.addItem(12, "Stereo Width & Imager");
    m.addSubMenu("Spatial & Time", spatialMenu);

    juce::PopupMenu dynamicsMenu;
    dynamicsMenu.addItem(17, "Global ADSR Envelope");
    dynamicsMenu.addItem(21, "Transient Shaper");
    dynamicsMenu.addItem(3, "Analog Saturation");
    dynamicsMenu.addItem(4, "VCA Compressor");
    dynamicsMenu.addItem(5, "3-Band Parametric EQ");
    dynamicsMenu.addItem(6, "Multi-Mode SVF Filter");
    dynamicsMenu.addItem(13, "Dynamic Auto-Wah");
    dynamicsMenu.addItem(14, "Amp & Cabinet Simulator");
    m.addSubMenu("Dynamics & Tone", dynamicsMenu);

    juce::PopupMenu modMenu;
    modMenu.addItem(7, "Stereo Chorus");
    modMenu.addItem(15, "Analog Phaser");
    modMenu.addItem(8, "Pitch Harmonizer");
    modMenu.addItem(9, "Tremolo & Auto-Panner");
    modMenu.addItem(16, "Metallic Ring Modulator");
    m.addSubMenu("Modulation & Pitch", modMenu);

    juce::PopupMenu lofiMenu;
    lofiMenu.addItem(18, "Live Granulator");
    lofiMenu.addItem(20, "Tape Wow & Flutter");
    lofiMenu.addItem(10, "Vintage Bitcrusher");
    m.addSubMenu("Lo-Fi & Creative", lofiMenu);

    juce::PopupMenu midiMenu;
    midiMenu.addItem(23, "MIDI Chord Progression");
    midiMenu.addItem(26, "MIDI Arpeggiator");
    midiMenu.addItem(24, "MIDI LFO (Mappable)");
    m.addSubMenu("MIDI Effects", midiMenu);

    juce::PopupMenu genMenu;
    genMenu.addItem(27, "SFX & Foley Generator (MIDI)");
    genMenu.addItem(28, "Wavetable Synth (MIDI / Drop Audio)");
    genMenu.addItem(29, "DaisySP Physical Model & Drums (MIDI)");
    genMenu.addItem(30, "TinySoundFont SF2 Player (Drop .sf2)");
    m.addSubMenu("Generators & SFX", genMenu);

    m.addSeparator();
    m.addItem(22, "WaveScript DSP (User Code Module)");

    // Direct 1-click access to all 100 categorized WaveScript DSP Examples
    {
        juce::PopupMenu wsExamplesMenu;
        const auto& wsList = WaveScriptCompiler::getFactoryPresets();
        std::vector<juce::String> catOrder;
        std::map<juce::String, juce::PopupMenu> catMenus;

        for (size_t i = 0; i < wsList.size(); ++i)
        {
            const juce::String cat = wsList[i].category.isNotEmpty() ? wsList[i].category : "General";
            if (catMenus.find(cat) == catMenus.end())
                catOrder.push_back(cat);
            catMenus[cat].addItem(1000 + static_cast<int>(i), wsList[i].name);
        }
        for (const auto& cat : catOrder)
            wsExamplesMenu.addSubMenu(cat, catMenus[cat]);

        m.addSubMenu("WaveScript DSP Examples (" + juce::String(wsList.size()) + ")", wsExamplesMenu);
    }

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&btnAddEffect),
                    [this](int result) {
        if (result <= 0) return;

        if (result >= 1000)
        {
            const int presetIdx = result - 1000;
            auto fx = audioEngine.getPerformanceRack().addEffect(PerformanceEffectType::ScriptDSP);
            if (fx)
                fx->loadPreset(presetIdx);
            refreshRack();
            return;
        }

        PerformanceEffectType type = PerformanceEffectType::Reverb;
        switch (result)
        {
            case 1: type = PerformanceEffectType::Reverb; break;
            case 2: type = PerformanceEffectType::Delay; break;
            case 3: type = PerformanceEffectType::Distortion; break;
            case 4: type = PerformanceEffectType::Compressor; break;
            case 5: type = PerformanceEffectType::ParametricEQ; break;
            case 6: type = PerformanceEffectType::Filter; break;
            case 7: type = PerformanceEffectType::Chorus; break;
            case 8: type = PerformanceEffectType::PitchShifter; break;
            case 9: type = PerformanceEffectType::Tremolo; break;
            case 10: type = PerformanceEffectType::Bitcrusher; break;
            case 11: type = PerformanceEffectType::Flanger; break;
            case 12: type = PerformanceEffectType::StereoImager; break;
            case 13: type = PerformanceEffectType::AutoWah; break;
            case 14: type = PerformanceEffectType::AmpCabinet; break;
            case 15: type = PerformanceEffectType::Phaser; break;
            case 16: type = PerformanceEffectType::RingModulator; break;
            case 17: type = PerformanceEffectType::ADSREnvelope; break;
            case 18: type = PerformanceEffectType::Granulator; break;
            case 19: type = PerformanceEffectType::ShimmerReverb; break;
            case 20: type = PerformanceEffectType::TapeFlutter; break;
            case 21: type = PerformanceEffectType::TransientShaper; break;
            case 22: type = PerformanceEffectType::ScriptDSP; break;
            case 23: type = PerformanceEffectType::MidiChordProgression; break;
            case 24: type = PerformanceEffectType::MidiLFO; break;
            case 25: type = PerformanceEffectType::ConvolutionReverb; break;
            case 26: type = PerformanceEffectType::MidiArpeggiator; break;
            case 27: type = PerformanceEffectType::SfxGenerator; break;
            case 28: type = PerformanceEffectType::WavetableSynth; break;
            case 29: type = PerformanceEffectType::DaisySynth; break;
            case 30: type = PerformanceEffectType::TinySoundFont; break;
            default: return;
        }

        audioEngine.getPerformanceRack().addEffect(type);
        refreshRack();
    });
}

void PerformanceComponent::showPresetsMenu()
{
    juce::PopupMenu m;
    auto templates = audioEngine.getPerformanceRack().getRackTemplateNames();

    std::vector<juce::String> catOrder;
    std::map<juce::String, juce::PopupMenu> catMenus;

    for (int i = 0; i < templates.size(); ++i)
    {
        const juce::String full = templates[i];
        const int colonIdx = full.indexOf(":");
        if (i == 0 || colonIdx < 0)
        {
            m.addItem(i + 1, full);
            if (i == 0)
                m.addSeparator();
        }
        else
        {
            const juce::String cat = full.substring(0, colonIdx).trim();
            const juce::String itemName = full.substring(colonIdx + 1).trim();
            if (catMenus.find(cat) == catMenus.end())
                catOrder.push_back(cat);
            catMenus[cat].addItem(i + 1, itemName);
        }
    }

    for (const auto& cat : catOrder)
        m.addSubMenu(cat, catMenus[cat]);

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&btnPresets),
                    [this](int result) {
        if (result <= 0) return;
        audioEngine.getPerformanceRack().loadRackTemplate(result - 1);
        refreshRack();
    });
}

void PerformanceComponent::refreshRack()
{
    rackUnits.clear();

    auto snapshot = audioEngine.getPerformanceRack().getEffectsSnapshot();
    int total = static_cast<int>(snapshot.size());

    for (int i = 0; i < total; ++i)
    {
        auto* unit = new RackUnitComponent(
            snapshot[i],
            i,
            total,
            [this](int idx) {
                audioEngine.getPerformanceRack().moveEffect(idx, idx - 1);
                refreshRack();
            },
            [this](int idx) {
                audioEngine.getPerformanceRack().moveEffect(idx, idx + 1);
                refreshRack();
            },
            [this](int idx) {
                audioEngine.getPerformanceRack().removeEffect(idx);
                refreshRack();
            },
            [this]() {
                // Params tweaked
            },
            [this](int fxIdx, const EffectParamInfo& info) {
                juce::PopupMenu menu;
                const int learnedCc = getLearnedCcCallback ? getLearnedCcCallback(fxIdx, info.id) : -1;
                menu.addItem(1, "MIDI Learn (CC): " + info.name);
                if (learnedCc >= 0)
                    menu.addItem(2, "Clear MIDI CC (" + juce::String(learnedCc) + ")");

                menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(),
                    [this, fxIdx, info](int res) {
                        if (res == 1 && onMidiLearnRequested)
                            onMidiLearnRequested(fxIdx, info);
                        else if (res == 2 && onClearMidiLearnRequested)
                            onClearMidiLearnRequested(fxIdx, info.id);
                    });
            }
        );

        unit->setMapLfoCallback([this](RackUnitComponent* senderUnit, std::shared_ptr<RackMidiLFO> lfoFx) {
            if (!lfoFx || !senderUnit)
                return;

            struct MapChoice
            {
                juce::String effectId;
                juce::String paramId;
                float minVal { 0.0f };
                float maxVal { 1.0f };
                bool isInt { false };
                juce::String label;
            };

            std::vector<MapChoice> choices;
            juce::PopupMenu m;
            m.addItem(1, "Unmap (Clear Target)");

            juce::PopupMenu midiOutMenu;
            choices.push_back({ "__midi__", "cc", 0.0f, 127.0f, true, "MIDI CC #" + juce::String(lfoFx->getMidiCcNumber()) });
            midiOutMenu.addItem(100 + static_cast<int>(choices.size()) - 1, "MIDI CC (CC# knob)");
            choices.push_back({ "__midi__", "pitch", 0.0f, 16383.0f, true, "MIDI Pitch Bend" });
            midiOutMenu.addItem(100 + static_cast<int>(choices.size()) - 1, "MIDI Pitch Bend");
            m.addSubMenu("MIDI Output", midiOutMenu);

            auto rackFx = audioEngine.getPerformanceRack().getEffectsSnapshot();
            bool addedRackSection = false;
            for (size_t fxIdx = 0; fxIdx < rackFx.size(); ++fxIdx)
            {
                const auto& targetFx = rackFx[fxIdx];
                if (!targetFx || targetFx.get() == lfoFx.get())
                    continue;
                if (targetFx->getType() == PerformanceEffectType::MidiLFO)
                    continue;

                auto pInfos = targetFx->getParameterInfos();
                if (pInfos.empty())
                    continue;

                if (!addedRackSection)
                {
                    m.addSeparator();
                    addedRackSection = true;
                }

                juce::PopupMenu fxSub;
                for (const auto& p : pInfos)
                {
                    const int itemId = 100 + static_cast<int>(choices.size());
                    choices.push_back({ targetFx->getId(), p.id, p.minValue, p.maxValue, p.isInt,
                                        targetFx->getName() + " > " + p.name });
                    fxSub.addItem(itemId, p.name);
                }
                m.addSubMenu("Slot " + juce::String(static_cast<int>(fxIdx) + 1) + ": " + targetFx->getName(), fxSub);
            }

            juce::Component::SafePointer<RackUnitComponent> safeUnit(senderUnit);
            m.showMenuAsync(juce::PopupMenu::Options().withMousePosition(),
                            [lfoFx, choices = std::move(choices), safeUnit](int res) {
                                if (res == 1)
                                {
                                    lfoFx->clearMappingTarget();
                                }
                                else if (res >= 100)
                                {
                                    const size_t idx = static_cast<size_t>(res - 100);
                                    if (idx < choices.size())
                                    {
                                        const auto& c = choices[idx];
                                        lfoFx->setMappingTarget(c.effectId, c.paramId, c.minVal, c.maxVal, c.isInt, c.label);
                                    }
                                }
                                if (safeUnit != nullptr)
                                    safeUnit->updateLfoMapButtonText();
                            });
        });
        rackUnits.add(unit);
        rackBay.addAndMakeVisible(unit);
    }

    unitCountLabel.setText(juce::String(total) + (total == 1 ? " Unit Active" : " Units Active"),
                           juce::dontSendNotification);

    // Sync master bypass toggle
    bool bypass = audioEngine.getPerformanceRack().isMasterBypassed();
    btnMasterBypass.setToggleState(bypass, juce::dontSendNotification);
    btnMasterBypass.setButtonText(bypass ? "Bypassed" : "Master Active");

    // Sync master gain
    masterGainSlider.setValue(audioEngine.getPerformanceRack().getMasterGain(), juce::dontSendNotification);

    rackBay.resized();
    rackBay.repaint();
}

PerformanceRackState PerformanceComponent::getState() const
{
    PerformanceRackState state;
    state.masterBypass = audioEngine.getPerformanceRack().isMasterBypassed();
    state.masterGain = audioEngine.getPerformanceRack().getMasterGain();

    auto snapshot = audioEngine.getPerformanceRack().getEffectsSnapshot();
    for (const auto& fx : snapshot)
    {
        if (!fx) continue;
        RackEffectState res;
        res.instanceId = fx->getId();
        res.effectType = static_cast<int>(fx->getType());
        res.enabled = !fx->getBypassed();
        if (auto scriptFx = std::dynamic_pointer_cast<RackScriptDSP>(fx))
            res.scriptCode = scriptFx->getScriptSourceCode();
        if (auto lfoFx = std::dynamic_pointer_cast<RackMidiLFO>(fx))
        {
            res.lfoTargetEffectId = lfoFx->getTargetEffectId();
            res.lfoTargetParamId = lfoFx->getTargetParamId();
            res.lfoTargetLabel = lfoFx->getTargetDisplayLabel();
            res.lfoTargetMin = lfoFx->getTargetMinVal();
            res.lfoTargetMax = lfoFx->getTargetMaxVal();
            res.lfoTargetIsInt = lfoFx->getTargetIsInt();
        }
        if (auto convFx = std::dynamic_pointer_cast<RackConvolutionReverb>(fx))
            res.irFilePath = convFx->getIrFilePath();
        if (auto wtFx = std::dynamic_pointer_cast<RackWavetableSynth>(fx))
            res.irFilePath = wtFx->getSampleFilePath();
        if (auto tsfFx = std::dynamic_pointer_cast<RackTinySoundFont>(fx))
            res.irFilePath = tsfFx->getSf2FilePath();
        for (const auto& p : fx->getParameterInfos())
        {
            float val = fx->getParameter(p.id);
            res.parameters.push_back(val);
            if (p.id == "mix")
                res.wetDry = val;
        }
        state.effects.push_back(res);
    }
    return state;
}

void PerformanceComponent::setState(const PerformanceRackState& state)
{
    auto& rack = audioEngine.getPerformanceRack();
    rack.setMasterBypassed(state.masterBypass);
    rack.setMasterGain(state.masterGain);
    rack.clearEffects();

    for (const auto& es : state.effects)
    {
        auto fx = rack.addEffect(static_cast<PerformanceEffectType>(es.effectType));
        if (fx)
        {
            if (es.instanceId.isNotEmpty())
                fx->setId(es.instanceId);
            fx->setBypassed(!es.enabled);
            if (auto scriptFx = std::dynamic_pointer_cast<RackScriptDSP>(fx))
            {
                if (es.scriptCode.isNotEmpty())
                    scriptFx->compileAndSetScript(es.scriptCode, es.parameters.empty());
            }
            if (auto lfoFx = std::dynamic_pointer_cast<RackMidiLFO>(fx))
            {
                if (es.lfoTargetEffectId.isNotEmpty() && es.lfoTargetParamId.isNotEmpty())
                {
                    lfoFx->setMappingTarget(es.lfoTargetEffectId, es.lfoTargetParamId,
                                            es.lfoTargetMin, es.lfoTargetMax,
                                            es.lfoTargetIsInt, es.lfoTargetLabel);
                }
            }
            if (auto convFx = std::dynamic_pointer_cast<RackConvolutionReverb>(fx))
            {
                if (es.irFilePath.isNotEmpty())
                    convFx->loadIrFromFile(juce::File(es.irFilePath));
            }
            if (auto wtFx = std::dynamic_pointer_cast<RackWavetableSynth>(fx))
            {
                if (es.irFilePath.isNotEmpty())
                    wtFx->loadWavetableFromFile(juce::File(es.irFilePath));
            }
            if (auto tsfFx = std::dynamic_pointer_cast<RackTinySoundFont>(fx))
            {
                if (es.irFilePath.isNotEmpty())
                    tsfFx->loadSf2FromFile(juce::File(es.irFilePath));
            }
            auto pInfos = fx->getParameterInfos();
            for (size_t i = 0; i < pInfos.size() && i < es.parameters.size(); ++i)
            {
                fx->setParameter(pInfos[i].id, es.parameters[i]);
            }
        }
    }

    refreshRack();
}

// ─────────────────────────────────────────────────────────────────────────────
//  RackBayComponent Implementation
// ─────────────────────────────────────────────────────────────────────────────
void PerformanceComponent::RackBayComponent::paint(juce::Graphics& g)
{
    auto area = getLocalBounds();
    g.fillAll(juce::Colour(14, 16, 18));

    // Draw full-height 19" rack rails on left and right
    int railWidth = 38;
    auto leftRail = area.removeFromLeft(railWidth);
    auto rightRail = area.removeFromRight(railWidth);

    g.setColour(juce::Colour(22, 25, 29));
    g.fillRect(leftRail);
    g.fillRect(rightRail);

    // Inner rail borders
    g.setColour(juce::Colour(42, 46, 54));
    g.drawVerticalLine(leftRail.getRight(), 0.0f, static_cast<float>(getHeight()));
    g.drawVerticalLine(rightRail.getX(), 0.0f, static_cast<float>(getHeight()));

    // Draw regular rack screw hole guides every 44px (1U height)
    int uHeight = 44;
    g.setColour(juce::Colour(34, 38, 44));
    for (int y = 22; y < getHeight(); y += uHeight)
    {
        g.fillEllipse(leftRail.getCentreX() - 3.5f, static_cast<float>(y) - 3.5f, 7.0f, 7.0f);
        g.fillEllipse(rightRail.getCentreX() - 3.5f, static_cast<float>(y) - 3.5f, 7.0f, 7.0f);
    }

    // If rack is empty, draw empty state placeholder
    if (ownerComp.rackUnits.isEmpty())
    {
        ownerComp.drawEmptyRackPlaceholder(g, getLocalBounds().reduced(railWidth + 20, 20));
    }
}

void PerformanceComponent::RackBayComponent::resized()
{
    int total = ownerComp.rackUnits.size();
    int unitH = 132;
    int gap = 6;
    int topPad = 12;

    int requiredHeight = topPad + total * (unitH + gap) + 24;
    int viewportHeight = ownerComp.rackViewport.getHeight();
    int targetHeight = std::max(requiredHeight, viewportHeight);

    int targetWidth = ownerComp.rackViewport.getWidth();
    if (targetWidth > 0 && (getWidth() != targetWidth || getHeight() != targetHeight))
    {
        setSize(targetWidth, targetHeight);
        return;
    }

    int y = topPad;
    for (auto* u : ownerComp.rackUnits)
    {
        u->setBounds(12, y, getWidth() - 24, unitH);
        y += unitH + gap;
    }
}

void PerformanceComponent::drawEmptyRackPlaceholder(juce::Graphics& g, const juce::Rectangle<int>& area)
{
    auto center = area.toFloat();
    float boxW = juce::jmin(520.0f, center.getWidth());
    float boxH = 200.0f;
    auto box = juce::Rectangle<float>(center.getCentreX() - boxW * 0.5f,
                                      center.getCentreY() - boxH * 0.5f,
                                      boxW, boxH);

    // Dashed outline
    g.setColour(juce::Colour(45, 50, 60));
    float dashPattern[] = { 6.0f, 4.0f };
    g.drawDashedLine(juce::Line<float>(box.getTopLeft(), box.getTopRight()), dashPattern, 2, 1.5f);
    g.drawDashedLine(juce::Line<float>(box.getTopRight(), box.getBottomRight()), dashPattern, 2, 1.5f);
    g.drawDashedLine(juce::Line<float>(box.getBottomRight(), box.getBottomLeft()), dashPattern, 2, 1.5f);
    g.drawDashedLine(juce::Line<float>(box.getBottomLeft(), box.getTopLeft()), dashPattern, 2, 1.5f);

    // Text instructions
    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(juce::FontOptions(16.0f).withStyle("Bold")));
    g.drawText("Effects Rack is Empty", box.removeFromTop(70), juce::Justification::centred);

    g.setColour(OpenWavLookAndFeel::textSecondary);
    g.setFont(juce::Font(juce::FontOptions(13.0f)));
    g.drawText("Click '+ Add Effect' above or select a Rack Preset to insert studio DSP modules.",
               box.removeFromTop(40), juce::Justification::centred);

    g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.8f));
    g.setFont(juce::Font(juce::FontOptions(12.0f).withStyle("Italic")));
    g.drawText("Supports up to 16 real-time modules with zero latency.",
               box.removeFromTop(30), juce::Justification::centred);
}

} // namespace openwav
