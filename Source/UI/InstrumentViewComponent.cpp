#include "InstrumentViewComponent.h"
#include "OpenWavLookAndFeel.h"
#include "ToastOverlay.h"
#include "../Models/SoundFont2Format.h"
#include <cmath>

namespace openwav
{

namespace
{

juce::Colour parseHexColour(const juce::String& hex, juce::Colour fallback = OpenWavLookAndFeel::accentCyan)
{
    auto clean = hex.trim().replace("#", "");
    if (clean.length() == 6)
        clean = "FF" + clean;
    if (clean.length() == 8)
        return juce::Colour::fromString(clean);
    return fallback;
}

const char* effectTypeDisplayName(PerformanceEffectType type)
{
    switch (type)
    {
        case PerformanceEffectType::Reverb:          return "Studio Reverb";
        case PerformanceEffectType::ShimmerReverb:   return "Shimmer Reverb";
        case PerformanceEffectType::Delay:           return "Stereo Delay";
        case PerformanceEffectType::Filter:          return "Multi-Mode Filter";
        case PerformanceEffectType::Distortion:      return "Analog Saturation";
        case PerformanceEffectType::Chorus:          return "Stereo Chorus";
        case PerformanceEffectType::Compressor:      return "VCA Compressor";
        case PerformanceEffectType::Bitcrusher:      return "Vintage Bitcrusher";
        case PerformanceEffectType::ParametricEQ:    return "3-Band Parametric EQ";
        case PerformanceEffectType::PitchShifter:    return "Pitch Harmonizer";
        case PerformanceEffectType::Tremolo:         return "Tremolo & Auto-Panner";
        case PerformanceEffectType::Phaser:          return "Analog Phaser";
        case PerformanceEffectType::Flanger:         return "Tape & BBD Flanger";
        case PerformanceEffectType::StereoImager:    return "Stereo Width & Imager";
        case PerformanceEffectType::AutoWah:         return "Dynamic Auto-Wah";
        case PerformanceEffectType::RingModulator:   return "Metallic Ring Modulator";
        case PerformanceEffectType::AmpCabinet:      return "Amp & Cabinet";
        case PerformanceEffectType::ADSREnvelope:    return "Global ADSR Envelope";
        case PerformanceEffectType::Granulator:      return "Live Granulator";
        case PerformanceEffectType::TapeFlutter:     return "Tape Wow & Flutter";
        case PerformanceEffectType::TransientShaper: return "Transient Shaper";
        case PerformanceEffectType::ScriptDSP:       return "WaveScript DSP";
        default:                                     return "Effect";
    }
}

} // namespace

// ─────────────────────────────────────────────────────────────────────────────
//  InstrumentKnobWidget
// ─────────────────────────────────────────────────────────────────────────────
InstrumentKnobWidget::InstrumentKnobWidget(InstrumentKnobState state)
    : knobState(std::move(state))
{
    setRepaintsOnMouseActivity(true);
    refreshFilmstripImage();
}

void InstrumentKnobWidget::refreshFilmstripImage()
{
    if (knobState.filmstripImagePath == loadedFilmstripPath)
        return;

    loadedFilmstripPath = knobState.filmstripImagePath;
    filmstripImage = juce::Image();
    if (loadedFilmstripPath.isNotEmpty())
    {
        juce::File f(loadedFilmstripPath);
        if (f.existsAsFile())
            filmstripImage = juce::ImageCache::getFromFile(f);
    }
}

void InstrumentKnobWidget::setEditMode(bool editing)
{
    if (editMode != editing)
    {
        editMode = editing;
        setMouseCursor(editMode ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::PointingHandCursor);
        repaint();
    }
}

void InstrumentKnobWidget::setSelected(bool sel)
{
    if (selected != sel)
    {
        selected = sel;
        repaint();
    }
}

void InstrumentKnobWidget::setState(const InstrumentKnobState& newState)
{
    knobState = newState;
    refreshFilmstripImage();
    repaint();
}

juce::Rectangle<float> InstrumentKnobWidget::getResizeHandleBounds() const
{
    return juce::Rectangle<float>(static_cast<float>(getWidth()) - 14.0f,
                                  static_cast<float>(getHeight()) - 14.0f,
                                  12.0f, 12.0f);
}

void InstrumentKnobWidget::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    const bool drawCaption = knobState.showLabel || editMode || draggingValue;
    const float labelHeight = (knobState.showLabel || editMode) ? labelBandHeightPx : 0.0f;
    auto controlArea = bounds.withTrimmedBottom(labelHeight);

    juce::Colour accent = parseHexColour(knobState.colourHex);
    juce::Colour trackBg = parseHexColour(knobState.trackBgColourHex, juce::Colour(0xFF2A303C));
    juce::Colour txtCol = parseHexColour(knobState.textColourHex, juce::Colours::white);

    const float val = juce::jlimit(0.0f, 1.0f, knobState.value);

    if (editMode && selected)
    {
        g.setColour(accent.withAlpha(0.14f));
        g.fillRoundedRectangle(bounds.reduced(1.0f), 8.0f);
        g.setColour(accent.withAlpha(0.88f));
        g.drawRoundedRectangle(bounds.reduced(1.0f), 8.0f, 1.6f);
    }
    else if (editMode)
    {
        g.setColour(juce::Colours::white.withAlpha(0.18f));
        g.drawRoundedRectangle(bounds.reduced(1.0f), 8.0f, 1.0f);
    }

    // 1. Custom Filmstrip Sprite Sheet Rendering (DecentSampler customSkinImage / user filmstrip)
    if (filmstripImage.isValid())
    {
        const int imgW = filmstripImage.getWidth();
        const int imgH = filmstripImage.getHeight();
        bool horiz = knobState.filmstripHorizontal;
        int numFrames = knobState.filmstripNumFrames;

        if (numFrames <= 0)
        {
            if (!horiz && imgH >= imgW * 2)
                numFrames = std::max(1, imgH / std::max(1, imgW));
            else if (imgW >= imgH * 2)
            {
                horiz = true;
                numFrames = std::max(1, imgW / std::max(1, imgH));
            }
            else
                numFrames = 1;
        }

        const int frameIdx = juce::jlimit(0, std::max(0, numFrames - 1),
                                          juce::roundToInt(val * static_cast<float>(std::max(0, numFrames - 1))));
        const int srcW = horiz ? std::max(1, imgW / numFrames) : imgW;
        const int srcH = horiz ? imgH : std::max(1, imgH / numFrames);
        const int srcX = horiz ? (frameIdx * srcW) : 0;
        const int srcY = horiz ? 0 : (frameIdx * srcH);

        auto dest = controlArea.reduced(editMode ? 2.0f : 0.0f);
        const float scale = std::min(dest.getWidth() / static_cast<float>(srcW),
                                     dest.getHeight() / static_cast<float>(srcH));
        const float dw = static_cast<float>(srcW) * scale;
        const float dh = static_cast<float>(srcH) * scale;
        const int dx = juce::roundToInt(dest.getCentreX() - dw * 0.5f);
        const int dy = juce::roundToInt(dest.getCentreY() - dh * 0.5f);

        juce::Graphics::ScopedSaveState ss(g);
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(filmstripImage,
                    dx, dy, std::max(1, juce::roundToInt(dw)), std::max(1, juce::roundToInt(dh)),
                    srcX, srcY, srcW, srcH, false);
    }
    else if (knobState.controlType == 2) // Linear Vertical Slider / Bar
    {
        auto bar = controlArea.reduced(std::max(4.0f, controlArea.getWidth() * 0.22f), 4.0f);
        g.setColour(trackBg);
        g.fillRoundedRectangle(bar, 4.0f);
        const float fillH = bar.getHeight() * val;
        auto fillRect = bar.withTop(bar.getBottom() - fillH);
        g.setColour(accent);
        g.fillRoundedRectangle(fillRect, 4.0f);
        g.setColour(juce::Colours::white.withAlpha(0.28f));
        g.drawRoundedRectangle(bar, 4.0f, 1.0f);
    }
    else if (knobState.controlType == 3) // Linear Horizontal Slider / Bar
    {
        auto bar = controlArea.reduced(4.0f, std::max(4.0f, controlArea.getHeight() * 0.24f));
        g.setColour(trackBg);
        g.fillRoundedRectangle(bar, 4.0f);
        auto fillRect = bar.withWidth(bar.getWidth() * val);
        g.setColour(accent);
        g.fillRoundedRectangle(fillRect, 4.0f);
        g.setColour(juce::Colours::white.withAlpha(0.28f));
        g.drawRoundedRectangle(bar, 4.0f, 1.0f);
    }
    else if (knobState.controlType == 4) // Toggle Button
    {
        auto btn = controlArea.reduced(2.0f);
        const bool on = (val >= 0.5f);
        g.setColour(on ? accent.withAlpha(0.32f) : trackBg);
        g.fillRoundedRectangle(btn, 5.0f);
        g.setColour(on ? accent : juce::Colours::white.withAlpha(0.25f));
        g.drawRoundedRectangle(btn, 5.0f, 1.3f);
        g.setColour(on ? accent : txtCol.withAlpha(0.75f));
        g.setFont(OpenWavLookAndFeel::getBodyFont(juce::jlimit(8.0f, 36.0f, labelFontSizePx), true));
        juce::String btnText = knobState.label;
        if (knobState.optionNames.size() >= 2)
        {
            const int optIdx = juce::jlimit(0, knobState.optionNames.size() - 1,
                                            juce::roundToInt(val * static_cast<float>(knobState.optionNames.size() - 1)));
            btnText = knobState.optionNames[optIdx];
        }
        g.drawFittedText(btnText, btn.reduced(4.0f).toNearestInt(), juce::Justification::centred, 1);
    }
    else if (knobState.controlType == 5) // DecentSampler <menu> Dropdown Selector
    {
        auto box = controlArea.reduced(1.5f);
        g.setColour(trackBg.withAlpha(0.92f));
        g.fillRoundedRectangle(box, 5.0f);
        g.setColour(hovering ? accent.withAlpha(0.75f) : juce::Colours::white.withAlpha(0.24f));
        g.drawRoundedRectangle(box, 5.0f, 1.1f);

        juce::String displayOpt = knobState.label;
        if (!knobState.optionNames.isEmpty())
        {
            const int optIdx = juce::jlimit(0, knobState.optionNames.size() - 1,
                                            juce::roundToInt(val * static_cast<float>(std::max(1, knobState.optionNames.size() - 1))));
            displayOpt = knobState.optionNames[optIdx];
        }
        g.setColour(txtCol.withAlpha(0.94f));
        g.setFont(OpenWavLookAndFeel::getBodyFont(juce::jlimit(8.0f, 36.0f, labelFontSizePx), true));
        auto textArea = box.reduced(6.0f, 2.0f);
        auto arrowArea = textArea.removeFromRight(12.0f);
        g.drawFittedText(displayOpt, textArea.toNearestInt(), juce::Justification::centredLeft, 1);

        juce::Path chev;
        const float cx = arrowArea.getCentreX();
        const float cy = arrowArea.getCentreY();
        chev.startNewSubPath(cx - 3.5f, cy - 1.5f);
        chev.lineTo(cx, cy + 2.5f);
        chev.lineTo(cx + 3.5f, cy - 1.5f);
        g.setColour(accent);
        g.strokePath(chev, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else if (knobState.controlType == 6) // DecentSampler <xyPad>
    {
        auto pad = controlArea.reduced(2.0f);
        g.setColour(trackBg.withAlpha(0.92f));
        g.fillRoundedRectangle(pad, 6.0f);
        g.setColour(accent.withAlpha(0.35f));
        g.drawRoundedRectangle(pad, 6.0f, 1.2f);

        const float px = pad.getX() + val * pad.getWidth();
        const float py = pad.getBottom() - juce::jlimit(0.0f, 1.0f, knobState.secondaryValue) * pad.getHeight();
        g.setColour(accent.withAlpha(0.28f));
        g.drawVerticalLine(juce::roundToInt(px), pad.getY() + 2.0f, pad.getBottom() - 2.0f);
        g.drawHorizontalLine(juce::roundToInt(py), pad.getX() + 2.0f, pad.getRight() - 2.0f);
        g.setColour(accent);
        g.fillEllipse(px - 6.0f, py - 6.0f, 12.0f, 12.0f);
        g.setColour(juce::Colours::white);
        g.drawEllipse(px - 6.0f, py - 6.0f, 12.0f, 12.0f, 1.2f);
    }
    else if (knobState.controlType == 7) // DecentSampler <drawbars>
    {
        auto bank = controlArea.reduced(2.0f);
        g.setColour(trackBg.withAlpha(0.88f));
        g.fillRoundedRectangle(bank, 5.0f);
        constexpr int numBars = 9;
        const float barW = (bank.getWidth() - 8.0f) / static_cast<float>(numBars);
        for (int b = 0; b < numBars; ++b)
        {
            const float hFrac = juce::jlimit(0.1f, 1.0f, val * (0.45f + 0.55f * (1.0f - static_cast<float>(b) / static_cast<float>(numBars))));
            auto slot = juce::Rectangle<float>(bank.getX() + 4.0f + b * barW + 2.0f, bank.getY() + 4.0f,
                                               std::max(3.0f, barW - 4.0f), bank.getHeight() - 8.0f);
            g.setColour(juce::Colours::black.withAlpha(0.35f));
            g.fillRoundedRectangle(slot, 2.0f);
            g.setColour(accent.withAlpha(0.85f));
            g.fillRoundedRectangle(slot.withHeight(slot.getHeight() * hFrac), 2.0f);
        }
    }
    else // Vector Rotary Knob Styles (0..3)
    {
        auto dialArea = controlArea.reduced(4.0f);
        float diameter = std::min(dialArea.getWidth(), dialArea.getHeight());
        if (diameter >= 16.0f)
        {
            auto centre = dialArea.getCentre();
            float radius = diameter * 0.5f;
            const float startAngle = juce::MathConstants<float>::pi * 1.25f;
            const float endAngle = juce::MathConstants<float>::pi * 2.75f;
            const float angle = startAngle + val * (endAngle - startAngle);

            // Track arc
            {
                juce::Path trackArc;
                trackArc.addCentredArc(centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f, startAngle, endAngle, true);
                g.setColour(trackBg.withAlpha(0.85f));
                g.strokePath(trackArc, juce::PathStrokeType(knobState.style == 3 ? 4.5f : 3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }

            // Active value arc
            if (val > 0.002f)
            {
                juce::Path valArc;
                valArc.addCentredArc(centre.x, centre.y, radius - 2.0f, radius - 2.0f, 0.0f, startAngle, angle, true);
                if (knobState.style == 3)
                {
                    g.setColour(accent.withAlpha(0.30f));
                    g.strokePath(valArc, juce::PathStrokeType(8.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
                g.setColour(accent);
                g.strokePath(valArc, juce::PathStrokeType(knobState.style == 3 ? 4.2f : 3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }

            // Knob body
            float bodyRadius = std::max(4.0f, radius - 8.0f);
            auto bodyRect = juce::Rectangle<float>(centre.x - bodyRadius, centre.y - bodyRadius, bodyRadius * 2.0f, bodyRadius * 2.0f);

            if (knobState.style == 1) // Vintage Bakelite
            {
                juce::ColourGradient grad(juce::Colour(0xFF3A3532), centre.x, centre.y - bodyRadius,
                                          juce::Colour(0xFF161412), centre.x, centre.y + bodyRadius, false);
                g.setGradientFill(grad);
                g.fillEllipse(bodyRect);
                g.setColour(juce::Colour(0xFF554E48));
                g.drawEllipse(bodyRect, 1.5f);

                auto inner = bodyRect.reduced(bodyRadius * 0.25f);
                g.setColour(juce::Colour(0xFF24201E));
                g.fillEllipse(inner);
            }
            else if (knobState.style == 2) // Studio Minimal
            {
                g.setColour(juce::Colour(0xFF1A1E26));
                g.fillEllipse(bodyRect);
                g.setColour(hovering ? accent.withAlpha(0.8f) : juce::Colour(0xFF3B4354));
                g.drawEllipse(bodyRect, 1.5f);
            }
            else // 0 = Modern Arc, 3 = Neon Ring
            {
                juce::ColourGradient grad(juce::Colour(0xFF2B313C), centre.x, centre.y - bodyRadius,
                                          juce::Colour(0xFF14181F), centre.x, centre.y + bodyRadius, false);
                g.setGradientFill(grad);
                g.fillEllipse(bodyRect);
                g.setColour(hovering || selected ? accent.withAlpha(0.75f) : juce::Colour(0xFF424B5B));
                g.drawEllipse(bodyRect, 1.2f);
            }

            // Pointer / indicator line
            {
                float pointerLen = bodyRadius * 0.78f;
                float innerStart = (knobState.style == 1) ? 0.0f : bodyRadius * 0.30f;
                float sinA = std::sin(angle);
                float cosA = -std::cos(angle);
                juce::Point<float> p1(centre.x + sinA * innerStart, centre.y + cosA * innerStart);
                juce::Point<float> p2(centre.x + sinA * pointerLen, centre.y + cosA * pointerLen);
                g.setColour(knobState.style == 1 ? juce::Colours::ivory : accent);
                g.drawLine(p1.x, p1.y, p2.x, p2.y, 2.4f);
            }
        }
    }

    // Label below knob (or live % tooltip badge while dragging an unlabeled filmstrip knob)
    if (knobState.controlType != 4 && knobState.controlType != 5 && drawCaption)
    {
        if (labelHeight > 0.0f)
        {
            auto labelArea = bounds.withTop(bounds.getBottom() - labelHeight);
            g.setColour(txtCol.withAlpha(knobState.showLabel ? 0.94f : 0.65f));
            g.setFont(OpenWavLookAndFeel::getBodyFont(juce::jlimit(8.0f, 36.0f, labelFontSizePx), true));
            juce::String caption = knobState.label;
            if ((!editMode && (hovering || draggingValue)) || (editMode && draggingValue))
                caption = juce::String(juce::roundToInt(val * 100.0f)) + "%";
            g.drawFittedText(caption, labelArea.toNearestInt(), juce::Justification::centred, 1);
        }
        else if (draggingValue)
        {
            auto valPill = juce::Rectangle<float>(bounds.getCentreX() - 22.0f, bounds.getBottom() - 16.0f, 44.0f, 15.0f);
            g.setColour(juce::Colours::black.withAlpha(0.78f));
            g.fillRoundedRectangle(valPill, 4.0f);
            g.setColour(accent);
            g.setFont(OpenWavLookAndFeel::getMonoFont(10.0f));
            g.drawText(juce::String(juce::roundToInt(val * 100.0f)) + "%", valPill.toNearestInt(), juce::Justification::centred);
        }
    }

    // Edit Mode badges: binding count / warning & resize handle
    if (editMode)
    {
        const int macroCount = static_cast<int>(knobState.targets.size());
        juce::Rectangle<float> badge(bounds.getRight() - 28.0f, 3.0f, 25.0f, 14.0f);
        if (macroCount > 0)
        {
            g.setColour(accent.withAlpha(0.92f));
            g.fillRoundedRectangle(badge, 4.0f);
            g.setColour(juce::Colours::black);
            g.setFont(OpenWavLookAndFeel::getMonoFont(9.5f));
            g.drawText(juce::String(macroCount) + "FX", badge.toNearestInt(), juce::Justification::centred);
        }
        else
        {
            g.setColour(juce::Colour(0xFF475569).withAlpha(0.85f));
            g.fillRoundedRectangle(badge, 4.0f);
            g.setColour(juce::Colours::white.withAlpha(0.85f));
            g.setFont(OpenWavLookAndFeel::getMonoFont(9.0f));
            g.drawText("0FX", badge.toNearestInt(), juce::Justification::centred);
        }

        if (selected)
        {
            auto rh = getResizeHandleBounds();
            g.setColour(accent);
            g.fillRoundedRectangle(rh, 2.0f);
            g.setColour(juce::Colours::black);
            g.drawLine(rh.getX() + 3.0f, rh.getBottom() - 3.0f, rh.getRight() - 3.0f, rh.getY() + 3.0f, 1.3f);
        }
    }
}

void InstrumentKnobWidget::mouseEnter(const juce::MouseEvent&)
{
    hovering = true;
    repaint();
}

void InstrumentKnobWidget::mouseExit(const juce::MouseEvent&)
{
    hovering = false;
    repaint();
}

void InstrumentKnobWidget::mouseDown(const juce::MouseEvent& e)
{
    if (onSelected)
        onSelected(this);

    if (e.mods.isPopupMenu())
    {
        if (onRightClick)
            onRightClick(this);
        return;
    }

    dragStartScreenPos = e.getScreenPosition();
    draggingResizeHandle = false;
    draggingMove = false;
    draggingValue = false;

    if (editMode && !e.mods.isAltDown())
    {
        if (selected && getResizeHandleBounds().expanded(4.0f).contains(e.position))
        {
            draggingResizeHandle = true;
            dragStartSize = knobState.sizePx;
        }
        else
        {
            draggingMove = true;
        }
    }
    else
    {
        // Normal play mode OR Alt-drag in Edit Mode sweeps live value (or toggles button / opens menu / drags XY pad)!
        if (knobState.controlType == 4)
        {
            if (knobState.optionNames.size() >= 2)
            {
                const int nOpts = knobState.optionNames.size();
                const int curIdx = juce::jlimit(0, nOpts - 1, juce::roundToInt(knobState.value * static_cast<float>(nOpts - 1)));
                const int nextIdx = (curIdx + 1) % nOpts;
                knobState.value = static_cast<float>(nextIdx) / static_cast<float>(nOpts - 1);
            }
            else
            {
                knobState.value = (knobState.value >= 0.5f) ? 0.0f : 1.0f;
            }
            repaint();
            if (onValueChanged)
                onValueChanged(this, knobState.value);
            if (onInteractionFinished)
                onInteractionFinished();
            return;
        }
        if (knobState.controlType == 5)
        {
            juce::PopupMenu menu;
            const int nOpts = knobState.optionNames.size();
            const int curIdx = (nOpts >= 2)
                ? juce::jlimit(0, nOpts - 1, juce::roundToInt(knobState.value * static_cast<float>(nOpts - 1)))
                : 0;
            for (int oi = 0; oi < nOpts; ++oi)
                menu.addItem(oi + 1, knobState.optionNames[oi], true, oi == curIdx);
            if (nOpts == 0)
                menu.addItem(1, knobState.label, true, true);

            juce::Component::SafePointer<InstrumentKnobWidget> safeW(this);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                [safeW, nOpts](int chosen) {
                    if (safeW == nullptr || chosen <= 0)
                        return;
                    if (nOpts >= 2)
                        safeW->knobState.value = static_cast<float>(chosen - 1) / static_cast<float>(nOpts - 1);
                    safeW->repaint();
                    if (safeW->onValueChanged)
                        safeW->onValueChanged(safeW, safeW->knobState.value);
                    if (safeW->onInteractionFinished)
                        safeW->onInteractionFinished();
                });
            return;
        }
        if (knobState.controlType == 6)
        {
            draggingValue = true;
            const auto pad = getLocalBounds().toFloat().reduced(2.0f);
            knobState.value = juce::jlimit(0.0f, 1.0f, (e.position.x - pad.getX()) / std::max(1.0f, pad.getWidth()));
            knobState.secondaryValue = juce::jlimit(0.0f, 1.0f, (pad.getBottom() - e.position.y) / std::max(1.0f, pad.getHeight()));
            repaint();
            if (onValueChanged)
                onValueChanged(this, knobState.value);
            return;
        }
        draggingValue = true;
        dragStartValue = knobState.value;
    }
}

void InstrumentKnobWidget::mouseDrag(const juce::MouseEvent& e)
{
    auto delta = e.getScreenPosition() - dragStartScreenPos;
    if (editMode && !draggingValue)
    {
        if (draggingResizeHandle)
        {
            int d = std::max(delta.x, delta.y);
            int newSize = juce::jlimit(28, 180, dragStartSize + d);
            if (newSize != knobState.sizePx && onResizedInEdit)
                onResizedInEdit(this, newSize);
        }
        else if (draggingMove && onMovedInEdit)
        {
            onMovedInEdit(this, delta, e.mods.isShiftDown());
            dragStartScreenPos = e.getScreenPosition();
        }
    }
    else if (draggingValue)
    {
        if (knobState.controlType == 6)
        {
            const auto pad = getLocalBounds().toFloat().reduced(2.0f);
            knobState.value = juce::jlimit(0.0f, 1.0f, (e.position.x - pad.getX()) / std::max(1.0f, pad.getWidth()));
            knobState.secondaryValue = juce::jlimit(0.0f, 1.0f, (pad.getBottom() - e.position.y) / std::max(1.0f, pad.getHeight()));
            repaint();
            if (onValueChanged)
                onValueChanged(this, knobState.value);
            return;
        }
        float sensitivity = e.mods.isShiftDown() ? 0.0015f : 0.005f;
        const float axisDelta = (knobState.controlType == 3)
            ? static_cast<float>(delta.x)
            : static_cast<float>(-delta.y);
        float newVal = juce::jlimit(0.0f, 1.0f, dragStartValue + axisDelta * sensitivity);
        if (std::abs(newVal - knobState.value) > 0.0005f)
        {
            knobState.value = newVal;
            repaint();
            if (onValueChanged)
                onValueChanged(this, newVal);
        }
    }
}

void InstrumentKnobWidget::mouseUp(const juce::MouseEvent&)
{
    if ((draggingValue || draggingMove || draggingResizeHandle) && onInteractionFinished)
        onInteractionFinished();
    draggingResizeHandle = false;
    draggingMove = false;
    draggingValue = false;
    repaint();
}

void InstrumentKnobWidget::mouseDoubleClick(const juce::MouseEvent&)
{
    if (editMode)
        return;

    knobState.value = juce::jlimit(0.0f, 1.0f, knobState.defaultValue);
    repaint();
    if (onValueChanged)
        onValueChanged(this, knobState.value);
    if (onInteractionFinished)
        onInteractionFinished();
}

void InstrumentKnobWidget::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    float step = (e.mods.isShiftDown() ? 0.01f : 0.05f) * (wheel.deltaY >= 0.0f ? 1.0f : -1.0f);
    if (std::abs(wheel.deltaY) < 0.0001f)
        return;

    float newVal = juce::jlimit(0.0f, 1.0f, knobState.value + step);
    if (std::abs(newVal - knobState.value) > 0.0005f)
    {
        knobState.value = newVal;
        repaint();
        if (onValueChanged)
            onValueChanged(this, newVal);
        if (onInteractionFinished)
            onInteractionFinished();
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  MacroTargetRow
// ─────────────────────────────────────────────────────────────────────────────
InstrumentViewComponent::MacroTargetRow::MacroTargetRow(
    const InstrumentMacroTarget& target, int index,
    bool exportsToDecentSampler,
    std::function<void(int, juce::Component*)> onRetargetClicked,
    std::function<void(int, float, float, bool)> onEdit,
    std::function<void(int)> onRemove)
    : rowIndex(index),
      dsSupported(exportsToDecentSampler)
{
    juce::String caption = target.displayName.isNotEmpty() ? target.displayName : target.paramId;
    if (dsSupported)
        caption += "  [DS]";
    targetButton.setButtonText(caption);
    targetButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFF232A38));
    targetButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    targetButton.setTooltip("Click to change bound Effect / Parameter"
                            + juce::String(dsSupported ? " (Also exports natively to DecentSampler .dspreset!)" : ""));
    targetButton.onClick = [this, onRetargetClicked] {
        if (onRetargetClicked)
            onRetargetClicked(rowIndex, &targetButton);
    };
    addAndMakeVisible(targetButton);

    minLabel.setFont(OpenWavLookAndFeel::getBodyFont(10.0f, false));
    minLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(minLabel);

    maxLabel.setFont(OpenWavLookAndFeel::getBodyFont(10.0f, false));
    maxLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(maxLabel);

    auto setupRangeSlider = [this](juce::Slider& s, float val) {
        s.setSliderStyle(juce::Slider::LinearBar);
        s.setRange(0.0, 100.0, 1.0);
        s.setValue(val * 100.0, juce::dontSendNotification);
        s.setTextValueSuffix("%");
        s.setColour(juce::Slider::trackColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.42f));
        addAndMakeVisible(s);
    };

    setupRangeSlider(minSlider, target.minRange);
    setupRangeSlider(maxSlider, target.maxRange);

    auto emitChange = [this, onEdit] {
        if (onEdit)
            onEdit(rowIndex,
                   static_cast<float>(minSlider.getValue() / 100.0),
                   static_cast<float>(maxSlider.getValue() / 100.0),
                   invertButton.getToggleState());
    };

    minSlider.onValueChange = emitChange;
    maxSlider.onValueChange = emitChange;

    invertButton.setClickingTogglesState(true);
    invertButton.setToggleState(target.inverted, juce::dontSendNotification);
    invertButton.setColour(juce::TextButton::buttonOnColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.35f));
    invertButton.setTooltip("Invert knob direction for this binding");
    invertButton.onClick = emitChange;
    addAndMakeVisible(invertButton);

    removeButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFF4B1D24));
    removeButton.setTooltip("Remove this binding");
    removeButton.onClick = [this, onRemove] {
        if (onRemove)
            onRemove(rowIndex);
    };
    addAndMakeVisible(removeButton);
}

void InstrumentViewComponent::MacroTargetRow::paint(juce::Graphics& g)
{
    g.setColour(juce::Colour(0xFF1A1F29));
    g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 5.5f);
    g.setColour(dsSupported ? OpenWavLookAndFeel::accentCyan.withAlpha(0.32f) : juce::Colour(0xFF2D3545));
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 5.5f, 1.0f);
}

void InstrumentViewComponent::MacroTargetRow::resized()
{
    auto area = getLocalBounds().reduced(6, 5);
    auto top = area.removeFromTop(21);
    removeButton.setBounds(top.removeFromRight(22));
    top.removeFromRight(4);
    invertButton.setBounds(top.removeFromRight(34));
    top.removeFromRight(4);
    targetButton.setBounds(top);

    area.removeFromTop(5);
    int halfW = (area.getWidth() - 8) / 2;
    auto minRow = area.removeFromLeft(halfW);
    area.removeFromLeft(8);
    minLabel.setBounds(minRow.removeFromLeft(24));
    minSlider.setBounds(minRow);

    maxLabel.setBounds(area.removeFromLeft(26));
    maxSlider.setBounds(area);
}

// ─────────────────────────────────────────────────────────────────────────────
//  InstrumentViewComponent
// ─────────────────────────────────────────────────────────────────────────────
InstrumentViewComponent::InstrumentViewComponent(AudioEngine& engine)
    : audioEngine(engine)
{
    instrumentTitleLabel.setText(panelState.instrumentName, juce::dontSendNotification);
    instrumentTitleLabel.setFont(OpenWavLookAndFeel::getTitleFont(14.0f));
    instrumentTitleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
    instrumentTitleLabel.setEditable(false, true, false);
    instrumentTitleLabel.setTooltip("Double-click to rename this Instrument");
    instrumentTitleLabel.onTextChange = [this] {
        panelState.instrumentName = instrumentTitleLabel.getText().trim();
        if (panelState.instrumentName.isEmpty())
            panelState.instrumentName = "Custom Instrument";
        panelState.initialized = true;
        if (onStateChanged) onStateChanged();
    };
    addAndMakeVisible(instrumentTitleLabel);

    editLayoutButton.setClickingTogglesState(true);
    editLayoutButton.setColour(juce::TextButton::buttonOnColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.30f));
    editLayoutButton.setColour(juce::TextButton::textColourOnId, OpenWavLookAndFeel::accentCyan);
    editLayoutButton.setTooltip("Open Knob Edit View: place/resize knobs on the canvas and bind them to Effects & Sampler parameters");
    editLayoutButton.onClick = [this] {
        setEditModeActive(editLayoutButton.getToggleState());
    };
    addAndMakeVisible(editLayoutButton);

    addKnobButton.setTooltip("Place a new rotary knob on the Instrument canvas and open its Effect Bindings editor");
    addKnobButton.onClick = [this] {
        if (!editMode)
            setEditModeActive(true);
        addNewKnob();
    };
    addAndMakeVisible(addKnobButton);

    templatesButton.setTooltip("Auto-place & bind Studio Knob Strips, Grids, or align/distribute existing knobs");
    templatesButton.onClick = [this] { showKnobTemplatesMenu(); };
    addAndMakeVisible(templatesButton);

    setBgButton.setTooltip("Set custom background artwork (also exported into DecentSampler .dspreset / .dslibrary)");
    setBgButton.onClick = [this] { chooseBackgroundImage(); };
    addAndMakeVisible(setBgButton);

    clearBgButton.onClick = [this] { clearBackgroundImage(); };
    addAndMakeVisible(clearBgButton);

    bgDimLabel.setFont(OpenWavLookAndFeel::getBodyFont(11.0f, false));
    bgDimLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(bgDimLabel);

    bgDimSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    bgDimSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    bgDimSlider.setRange(0.0, 0.85, 0.01);
    bgDimSlider.setValue(panelState.backgroundDim, juce::dontSendNotification);
    bgDimSlider.onValueChange = [this] {
        panelState.backgroundDim = static_cast<float>(bgDimSlider.getValue());
        panelState.initialized = true;
        repaint();
        if (onStateChanged) onStateChanged();
    };
    addAndMakeVisible(bgDimSlider);

    bgFitCombo.addItem("Cover", 1);
    bgFitCombo.addItem("Contain", 2);
    bgFitCombo.addItem("Stretch", 3);
    bgFitCombo.setSelectedId(1, juce::dontSendNotification);
    bgFitCombo.onChange = [this] {
        panelState.backgroundFitMode = juce::jlimit(0, 2, bgFitCombo.getSelectedId() - 1);
        panelState.initialized = true;
        repaint();
        if (onStateChanged) onStateChanged();
    };
    addAndMakeVisible(bgFitCombo);

    prevPresetButton.setTooltip("Load previous preset in this DecentSampler / ZIP instrument bundle");
    prevPresetButton.onClick = [this] {
        const int n = panelState.bundledPresetPaths.size();
        if (n > 1)
            selectBundledPresetByIndex((panelState.activeBundledPresetIndex - 1 + n) % n);
    };
    addChildComponent(prevPresetButton);

    bundledPresetCombo.setTooltip("Switch between presets included in this DecentSampler / ZIP instrument bundle");
    bundledPresetCombo.onChange = [this] {
        if (isSyncingBundledPresets)
            return;
        const int idx = bundledPresetCombo.getSelectedId() - 1;
        if (idx >= 0 && idx < panelState.bundledPresetPaths.size() && idx != panelState.activeBundledPresetIndex)
            selectBundledPresetByIndex(idx);
    };
    addChildComponent(bundledPresetCombo);

    nextPresetButton.setTooltip("Load next preset in this DecentSampler / ZIP instrument bundle");
    nextPresetButton.onClick = [this] {
        const int n = panelState.bundledPresetPaths.size();
        if (n > 1)
            selectBundledPresetByIndex((panelState.activeBundledPresetIndex + 1) % n);
    };
    addChildComponent(nextPresetButton);

    fxRackButton.setTooltip("Open the Performance Effects Rack");
    fxRackButton.onClick = [this] {
        if (onOpenFxRackRequested)
            onOpenFxRackRequested();
    };
    addAndMakeVisible(fxRackButton);

    // ── Right-Side Knob Placement & Effect Bindings Inspector ──
    inspectorHeaderLabel.setFont(OpenWavLookAndFeel::getTitleFont(13.5f));
    inspectorHeaderLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    addAndMakeVisible(inspectorHeaderLabel);

    noSelectionLabel.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, false));
    noSelectionLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    noSelectionLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(noSelectionLabel);

    auto styleFieldLabel = [this](juce::Label& lbl) {
        lbl.setFont(OpenWavLookAndFeel::getBodyFont(11.5f, false));
        lbl.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
        addAndMakeVisible(lbl);
    };

    styleFieldLabel(knobNameLabel);
    knobNameEditor.onTextChange = [this] {
        if (selectedKnobIndex >= 0 && selectedKnobIndex < static_cast<int>(panelState.knobs.size()))
        {
            panelState.knobs[static_cast<size_t>(selectedKnobIndex)].label = knobNameEditor.getText();
            panelState.initialized = true;
            knobWidgets[selectedKnobIndex]->setState(panelState.knobs[static_cast<size_t>(selectedKnobIndex)]);
            if (onStateChanged) onStateChanged();
        }
    };
    addAndMakeVisible(knobNameEditor);

    styleFieldLabel(knobPosLabel);
    auto setupCoordSlider = [this](juce::Slider& s, const juce::String& prefix, bool isX) {
        s.setSliderStyle(juce::Slider::LinearBar);
        s.setRange(isX ? 4.0 : 18.0, isX ? 96.0 : 92.0, 0.5);
        s.setTextValueSuffix("%");
        s.setTooltip((isX ? "Horizontal X" : "Vertical Y") + juce::String(" placement on the Instrument & .dspreset canvas"));
        s.setColour(juce::Slider::trackColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.32f));
        s.onValueChange = [this, isX, &s] {
            if (selectedKnobIndex >= 0 && selectedKnobIndex < static_cast<int>(panelState.knobs.size()))
            {
                auto& k = panelState.knobs[static_cast<size_t>(selectedKnobIndex)];
                if (isX) k.xNorm = static_cast<float>(s.getValue() / 100.0);
                else     k.yNorm = static_cast<float>(s.getValue() / 100.0);
                if (k.hasDsCoords && panelState.dsCanvasWidth >= 200 && panelState.dsCanvasHeight >= 120)
                {
                    const float dsW = static_cast<float>(panelState.dsCanvasWidth);
                    const float dsH = static_cast<float>(panelState.dsCanvasHeight);
                    const int kw = (k.widthPx > 0) ? k.widthPx : k.sizePx;
                    const int kh = (k.heightPx > 0) ? k.heightPx : k.sizePx;
                    if (isX)
                        k.dsX = juce::jlimit(0.0f, std::max(0.0f, dsW - kw), k.xNorm * dsW - kw * 0.5f);
                    else
                        k.dsY = juce::jlimit(0.0f, std::max(0.0f, dsH - 40.0f - kh), k.yNorm * dsH - 40.0f - kh * 0.5f);
                }
                panelState.initialized = true;
                knobWidgets[selectedKnobIndex]->setState(k);
                layoutKnobs();
                if (onStateChanged) onStateChanged();
            }
        };
        (void)prefix;
        addAndMakeVisible(s);
    };
    setupCoordSlider(knobPosXSlider, "X ", true);
    setupCoordSlider(knobPosYSlider, "Y ", false);

    styleFieldLabel(knobStyleLabel);
    knobStyleCombo.addItem("Modern Arc", 1);
    knobStyleCombo.addItem("Vintage Bakelite", 2);
    knobStyleCombo.addItem("Studio Minimal", 3);
    knobStyleCombo.addItem("Neon Ring", 4);
    knobStyleCombo.addItem("Custom Filmstrip", 5);
    knobStyleCombo.addItem("Vertical Fader", 6);
    knobStyleCombo.addItem("Horizontal Fader", 7);
    knobStyleCombo.onChange = [this] {
        if (selectedKnobIndex >= 0 && selectedKnobIndex < static_cast<int>(panelState.knobs.size()))
        {
            auto& k = panelState.knobs[static_cast<size_t>(selectedKnobIndex)];
            const int id = knobStyleCombo.getSelectedId();
            if (id >= 1 && id <= 4)
            {
                k.style = id - 1;
                k.controlType = 0;
            }
            else if (id == 5)
            {
                k.style = 4;
                k.controlType = 1;
                if (k.filmstripImagePath.isEmpty())
                    chooseKnobFilmstripImage();
            }
            else if (id == 6)
            {
                k.controlType = 2;
            }
            else if (id == 7)
            {
                k.controlType = 3;
            }
            panelState.initialized = true;
            knobWidgets[selectedKnobIndex]->setState(k);
            layoutKnobs();
            if (onStateChanged) onStateChanged();
        }
    };
    addAndMakeVisible(knobStyleCombo);

    loadFilmstripButton.setTooltip("Load or clear a custom DecentSampler-compatible PNG/JPG knob filmstrip sprite sheet");
    loadFilmstripButton.onClick = [this] { chooseKnobFilmstripImage(); };
    addAndMakeVisible(loadFilmstripButton);

    showLabelToggle.setTooltip("Show or hide text label under this control (turn off when labels are baked into background artwork)");
    showLabelToggle.onClick = [this] {
        if (selectedKnobIndex >= 0 && selectedKnobIndex < static_cast<int>(panelState.knobs.size()))
        {
            auto& k = panelState.knobs[static_cast<size_t>(selectedKnobIndex)];
            k.showLabel = showLabelToggle.getToggleState();
            panelState.initialized = true;
            knobWidgets[selectedKnobIndex]->setState(k);
            layoutKnobs();
            if (onStateChanged) onStateChanged();
        }
    };
    addAndMakeVisible(showLabelToggle);

    styleFieldLabel(knobSizeLabel);
    knobSizeSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    knobSizeSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 18);
    knobSizeSlider.setRange(48.0, 150.0, 2.0);
    knobSizeSlider.setTextValueSuffix(" px");
    knobSizeSlider.onValueChange = [this] {
        if (selectedKnobIndex >= 0 && selectedKnobIndex < static_cast<int>(panelState.knobs.size()))
        {
            panelState.knobs[static_cast<size_t>(selectedKnobIndex)].sizePx = static_cast<int>(knobSizeSlider.getValue());
            panelState.initialized = true;
            knobWidgets[selectedKnobIndex]->setState(panelState.knobs[static_cast<size_t>(selectedKnobIndex)]);
            layoutKnobs();
            if (onStateChanged) onStateChanged();
        }
    };
    addAndMakeVisible(knobSizeSlider);

    styleFieldLabel(knobDefaultLabel);
    knobDefaultSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    knobDefaultSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 18);
    knobDefaultSlider.setRange(0.0, 100.0, 1.0);
    knobDefaultSlider.setTextValueSuffix("%");
    knobDefaultSlider.setTooltip("Set current & default knob value (live-sweeps bound Effects & Sampler parameters)");
    knobDefaultSlider.onValueChange = [this] {
        if (selectedKnobIndex >= 0 && selectedKnobIndex < static_cast<int>(panelState.knobs.size()))
        {
            auto& k = panelState.knobs[static_cast<size_t>(selectedKnobIndex)];
            const float norm = static_cast<float>(knobDefaultSlider.getValue() / 100.0);
            k.value = norm;
            k.defaultValue = norm;
            panelState.initialized = true;
            knobWidgets[selectedKnobIndex]->setState(k);
            applyKnobMacros(k);
            if (onStateChanged) onStateChanged();
        }
    };
    addAndMakeVisible(knobDefaultSlider);

    styleFieldLabel(knobColourLabel);
    swatchHexes = { "FF00D4FF", "FFFFB800", "FF2EE59D", "FFFF5A6E", "FFA855F7", "FFF59E0B", "FFE2E8F0", "FFEC4899" };
    for (int i = 0; i < static_cast<int>(swatchHexes.size()); ++i)
    {
        auto* btn = new juce::TextButton();
        juce::Colour c = parseHexColour(swatchHexes[static_cast<size_t>(i)]);
        btn->setColour(juce::TextButton::buttonColourId, c);
        btn->onClick = [this, i] {
            if (selectedKnobIndex >= 0 && selectedKnobIndex < static_cast<int>(panelState.knobs.size()))
            {
                panelState.knobs[static_cast<size_t>(selectedKnobIndex)].colourHex = swatchHexes[static_cast<size_t>(i)];
                panelState.initialized = true;
                knobWidgets[selectedKnobIndex]->setState(panelState.knobs[static_cast<size_t>(selectedKnobIndex)]);
                if (onStateChanged) onStateChanged();
            }
        };
        addAndMakeVisible(btn);
        colourSwatches.add(btn);
    }

    duplicateKnobButton.setTooltip("Duplicate selected knob with all its effect bindings");
    duplicateKnobButton.onClick = [this] { duplicateSelectedKnob(); };
    addAndMakeVisible(duplicateKnobButton);

    deleteKnobButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFF4B1D24));
    deleteKnobButton.onClick = [this] { deleteSelectedKnob(); };
    addAndMakeVisible(deleteKnobButton);

    macrosHeaderLabel.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, true));
    macrosHeaderLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
    addAndMakeVisible(macrosHeaderLabel);

    addMacroButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.24f));
    addMacroButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    addMacroButton.setTooltip("Bind this knob to Sampler Envelopes, Reverb, Pitch, or any Effect parameter (also exported to .dspreset!)");
    addMacroButton.onClick = [this] { showBindingMenu(-1, &addMacroButton); };
    addAndMakeVisible(addMacroButton);

    macroListViewport.setViewedComponent(&macroListContainer, false);
    macroListViewport.setScrollBarsShown(true, false);
    addAndMakeVisible(macroListViewport);

    if (!panelState.initialized && panelState.knobs.empty())
    {
        panelState.knobs = InstrumentPanelState::createDefaultStarterKnobs();
        panelState.initialized = true;
    }

    rebuildKnobsFromState();
    updateToolbarVisibility();
    startTimerHz(15);
}

InstrumentViewComponent::~InstrumentViewComponent()
{
    stopTimer();
}

void InstrumentViewComponent::timerCallback()
{
    if (isShowing())
        syncKnobsFromBackend();
}

void InstrumentViewComponent::setEditModeActive(bool shouldEdit)
{
    editMode = shouldEdit;
    editLayoutButton.setToggleState(editMode, juce::dontSendNotification);
    for (auto* kw : knobWidgets)
        kw->setEditMode(editMode);
    if (editMode && selectedKnobIndex < 0 && !knobWidgets.isEmpty())
        selectKnob(0);
    updateToolbarVisibility();
    resized();
    repaint();
}

void InstrumentViewComponent::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (!editMode && getCanvasBounds().contains(e.getPosition()))
        setEditModeActive(true);
}

InstrumentPanelState InstrumentViewComponent::getState() const
{
    return panelState;
}

void InstrumentViewComponent::setState(const InstrumentPanelState& state)
{
    panelState = state;
    if (!panelState.initialized && panelState.knobs.empty())
    {
        panelState.knobs = InstrumentPanelState::createDefaultStarterKnobs();
        panelState.initialized = true;
    }

    instrumentTitleLabel.setText(panelState.instrumentName, juce::dontSendNotification);
    bgDimSlider.setValue(panelState.backgroundDim, juce::dontSendNotification);
    bgFitCombo.setSelectedId(juce::jlimit(0, 2, panelState.backgroundFitMode) + 1, juce::dontSendNotification);
    loadBackgroundImageFromPath(panelState.backgroundImagePath);
    selectedKnobIndex = (editMode && !panelState.knobs.empty()) ? 0 : -1;
    rebuildKnobsFromState();
    syncBundledPresetControls();
    syncInspectorFromSelectedKnob();
    updateToolbarVisibility();
    resized();
    repaint();
}

void InstrumentViewComponent::clearGui()
{
    panelState = InstrumentPanelState {};
    panelState.initialized = true; // Keep empty rather than auto-spawning default starter knobs
    editMode = false;
    editLayoutButton.setToggleState(false, juce::dontSendNotification);
    selectedKnobIndex = -1;
    bgImage = juce::Image();

    instrumentTitleLabel.setText(panelState.instrumentName, juce::dontSendNotification);
    bgDimSlider.setValue(panelState.backgroundDim, juce::dontSendNotification);
    bgFitCombo.setSelectedId(juce::jlimit(0, 2, panelState.backgroundFitMode) + 1, juce::dontSendNotification);
    knobWidgets.clear();
    macroRows.clear();
    syncBundledPresetControls();
    syncInspectorFromSelectedKnob();
    updateToolbarVisibility();
    resized();
    repaint();
}

void InstrumentViewComponent::syncBundledPresetControls()
{
    isSyncingBundledPresets = true;
    bundledPresetCombo.clear(juce::dontSendNotification);
    const int n = panelState.bundledPresetPaths.size();
    if (n > 1)
    {
        panelState.activeBundledPresetIndex = juce::jlimit(0, n - 1, panelState.activeBundledPresetIndex);
        for (int i = 0; i < n; ++i)
        {
            const juce::String& ref = panelState.bundledPresetPaths[i];
            const juce::String itemName = SoundFont2Format::isPresetRef(ref)
                                              ? SoundFont2Format::getDisplayNameForPresetRef(ref)
                                              : juce::File(ref).getFileNameWithoutExtension();
            juce::String label = juce::String(i + 1) + "/" + juce::String(n) + ": " + itemName;
            bundledPresetCombo.addItem(label, i + 1);
        }
        bundledPresetCombo.setSelectedId(panelState.activeBundledPresetIndex + 1, juce::dontSendNotification);
    }
    isSyncingBundledPresets = false;
}

void InstrumentViewComponent::selectBundledPresetByIndex(int newIndex)
{
    const int n = panelState.bundledPresetPaths.size();
    if (newIndex < 0 || newIndex >= n)
        return;
    const juce::String& ref = panelState.bundledPresetPaths[newIndex];
    const bool isSf2Ref = SoundFont2Format::isPresetRef(ref);
    juce::File pf(ref);
    if (isSf2Ref)
    {
        uint16_t bank = 0, program = 0;
        juce::String name;
        if (!SoundFont2Format::parsePresetRef(ref, pf, bank, program, name) || !pf.existsAsFile())
            return;
    }
    else if (!pf.existsAsFile())
    {
        return;
    }

    panelState.activeBundledPresetIndex = newIndex;
    syncBundledPresetControls();
    if (onBundledPresetSelected)
        onBundledPresetSelected(newIndex, pf);
}

void InstrumentViewComponent::applyAllMacros(bool includeSamplerAdsr)
{
    for (const auto& k : panelState.knobs)
        applyKnobMacros(k, includeSamplerAdsr);
}

void InstrumentViewComponent::syncSamplerKnobDisplays(float attackMs, float decayMs, float sustainLevel, float releaseMs)
{
    for (size_t i = 0; i < panelState.knobs.size(); ++i)
    {
        auto& k = panelState.knobs[i];
        bool updated = false;
        for (const auto& t : k.targets)
        {
            if (t.targetKind != 0)
                continue;

            float mappedNorm = -1.0f;
            if (t.paramId == "attackMs")
                mappedNorm = juce::jlimit(0.0f, 1.0f, (attackMs - 1.0f) / 1999.0f);
            else if (t.paramId == "decayMs")
                mappedNorm = juce::jlimit(0.0f, 1.0f, (decayMs - 1.0f) / 1999.0f);
            else if (t.paramId == "sustain")
                mappedNorm = juce::jlimit(0.0f, 1.0f, sustainLevel);
            else if (t.paramId == "releaseMs")
                mappedNorm = juce::jlimit(0.0f, 1.0f, (releaseMs - 5.0f) / 4995.0f);

            if (mappedNorm >= 0.0f)
            {
                const float span = t.maxRange - t.minRange;
                if (std::abs(span) > 1e-5f)
                {
                    float eff = juce::jlimit(0.0f, 1.0f, (mappedNorm - t.minRange) / span);
                    k.value = t.inverted ? (1.0f - eff) : eff;
                    updated = true;
                }
                break;
            }
        }

        if (updated && static_cast<int>(i) < knobWidgets.size())
            knobWidgets[static_cast<int>(i)]->setState(k);
    }
}

juce::Rectangle<int> InstrumentViewComponent::getCanvasBounds() const
{
    auto area = getLocalBounds();
    area.removeFromTop(38);
    if (editMode)
        area.removeFromRight(312);
    return area.reduced(8);
}

juce::Rectangle<float> InstrumentViewComponent::getActivePanelBounds() const
{
    auto canvas = getCanvasBounds().toFloat();
    if (canvas.isEmpty())
        return canvas;

    if (panelState.dsCanvasWidth >= 200 && panelState.dsCanvasHeight >= 120)
    {
        const float dsW = static_cast<float>(panelState.dsCanvasWidth);
        const float dsH = static_cast<float>(panelState.dsCanvasHeight);
        const float scale = std::min(canvas.getWidth() / dsW, canvas.getHeight() / dsH);
        const float w = dsW * scale;
        const float h = dsH * scale;
        return juce::Rectangle<float>(canvas.getCentreX() - w * 0.5f,
                                      canvas.getCentreY() - h * 0.5f,
                                      w, h);
    }
    return canvas;
}

juce::Rectangle<int> InstrumentViewComponent::getInspectorBounds() const
{
    if (!editMode)
        return {};
    auto area = getLocalBounds();
    area.removeFromTop(38);
    return area.removeFromRight(312).reduced(4, 8);
}

void InstrumentViewComponent::paint(juce::Graphics& g)
{
    auto full = getLocalBounds();

    // Top control strip background
    g.setColour(juce::Colour(0xFF141820));
    g.fillRect(full.removeFromTop(38));
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawHorizontalLine(37, 0.0f, static_cast<float>(getWidth()));

    // Instrument Canvas
    auto canvas = getCanvasBounds();
    auto panelRect = getActivePanelBounds();
    g.setColour(juce::Colour(0xFF0A0D12));
    g.fillRoundedRectangle(canvas.toFloat(), 10.0f);

    {
        juce::Graphics::ScopedSaveState ss(g);
        juce::Path clipPath;
        clipPath.addRoundedRectangle(canvas.toFloat(), 10.0f);
        g.reduceClipRegion(clipPath);

        const bool hasDsCanvas = (panelState.dsCanvasWidth >= 200 && panelState.dsCanvasHeight >= 120);
        const float dsHeaderH = hasDsCanvas
            ? (panelRect.getHeight() * (40.0f / static_cast<float>(panelState.dsCanvasHeight)))
            : 0.0f;
        const auto destFaceplateRect = panelRect.withTrimmedTop(dsHeaderH);

        if (hasDsCanvas)
        {
            g.setColour(parseHexColour(panelState.bgColourHex, juce::Colour(0xFF12151C)));
            g.fillRoundedRectangle(panelRect, 6.0f);
        }

        if (bgImage.isValid())
        {
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            if (hasDsCanvas && panelRect.getWidth() > 1.0f && panelRect.getHeight() > 1.0f)
            {
                // Draw bgImage starting at (0, 0) of panelRect (BEHIND the translucent 40px DS header bar)
                // matching real DecentSampler Player's bgMode behavior:
                //   - "stretch": fill dsCanvasWidth x dsCanvasHeight
                //   - "top_left" / "center": 1:1 DS pixels (or exact 2x/3x/4x Retina multiple)
                const double dsW = static_cast<double>(panelState.dsCanvasWidth);
                const double dsH = static_cast<double>(panelState.dsCanvasHeight);
                const double fullUiDsH = (panelState.dsSourceFullHeight > 0)
                    ? static_cast<double>(panelState.dsSourceFullHeight)
                    : dsH;

                const int imgW = bgImage.getWidth();
                const int imgH = bgImage.getHeight();
                const double dsToPx = panelRect.getWidth() / std::max(1.0, dsW);

                if (panelState.dsBgMode == "stretch")
                {
                    const int srcH = juce::jlimit(1, imgH,
                                                  juce::roundToInt(static_cast<double>(imgH) * std::min(1.0, dsH / std::max(1.0, fullUiDsH))));
                    g.drawImage(bgImage,
                                juce::roundToInt(panelRect.getX()),
                                juce::roundToInt(panelRect.getY()),
                                std::max(1, juce::roundToInt(panelRect.getWidth())),
                                std::max(1, juce::roundToInt(panelRect.getHeight())),
                                0, 0, imgW, srcH, false);
                }
                else
                {
                    // Detect exact integer Retina backgrounds (e.g. 1624x750 for 812x375 -> 2x)
                    double pxPerDsUnit = 1.0;
                    for (int mult = 2; mult <= 4; ++mult)
                    {
                        if (std::abs(imgW - static_cast<int>(std::round(dsW * mult))) <= 2
                            && std::abs(imgH - static_cast<int>(std::round(fullUiDsH * mult))) <= 2)
                        {
                            pxPerDsUnit = static_cast<double>(mult);
                            break;
                        }
                    }

                    int srcX = 0;
                    int srcY = 0;
                    double destOffsetX = 0.0;
                    double destOffsetY = 0.0;
                    const double imgDsW = static_cast<double>(imgW) / pxPerDsUnit;
                    const double imgDsH = static_cast<double>(imgH) / pxPerDsUnit;

                    if (panelState.dsBgMode == "center")
                    {
                        if (imgDsW > dsW)
                            srcX = juce::roundToInt((imgDsW - dsW) * 0.5 * pxPerDsUnit);
                        else
                            destOffsetX = (dsW - imgDsW) * 0.5 * dsToPx;

                        if (imgDsH > fullUiDsH)
                            srcY = juce::roundToInt((imgDsH - fullUiDsH) * 0.5 * pxPerDsUnit);
                        else
                            destOffsetY = (fullUiDsH - imgDsH) * 0.5 * dsToPx;
                    }

                    const double visibleDsW = std::min(dsW, imgDsW);
                    const double visibleDsH = std::max(1.0, std::min(dsH, imgDsH - (static_cast<double>(srcY) / pxPerDsUnit)));
                    const int srcW = juce::jlimit(1, imgW - srcX, juce::roundToInt(visibleDsW * pxPerDsUnit));
                    const int srcH = juce::jlimit(1, imgH - srcY, juce::roundToInt(visibleDsH * pxPerDsUnit));
                    const int destW = std::max(1, juce::roundToInt(visibleDsW * dsToPx));
                    const int destH = std::max(1, juce::roundToInt(visibleDsH * dsToPx));

                    g.drawImage(bgImage,
                                juce::roundToInt(panelRect.getX() + destOffsetX),
                                juce::roundToInt(panelRect.getY() + destOffsetY),
                                destW, destH,
                                srcX, srcY, srcW, srcH, false);
                }
            }
            else
            {
                juce::RectanglePlacement placement = juce::RectanglePlacement::centred;
                if (panelState.backgroundFitMode == 0)
                    placement = juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination;
                else if (panelState.backgroundFitMode == 1)
                    placement = juce::RectanglePlacement::centred;
                else
                    placement = juce::RectanglePlacement::stretchToFit;

                g.drawImageWithin(bgImage, canvas.getX(), canvas.getY(), canvas.getWidth(), canvas.getHeight(), placement, false);
            }

            if (panelState.backgroundDim > 0.001f)
            {
                g.setColour(juce::Colours::black.withAlpha(juce::jlimit(0.0f, 0.9f, panelState.backgroundDim)));
                g.fillRect(canvas);
            }
        }
        else if (!hasDsCanvas)
        {
            juce::ColourGradient plateGrad(juce::Colour(0xFF181D26), static_cast<float>(canvas.getX()), static_cast<float>(canvas.getY()),
                                           juce::Colour(0xFF0F131A), static_cast<float>(canvas.getX()), static_cast<float>(canvas.getBottom()), false);
            g.setGradientFill(plateGrad);
            g.fillRoundedRectangle(canvas.toFloat(), 10.0f);
        }

        // Render translucent DecentSampler header bar across y = 0..40 of the DS canvas (on top of bgImage)
        if (hasDsCanvas)
        {
            juce::Rectangle<float> dsHeaderBar(panelRect.getX(), panelRect.getY(), panelRect.getWidth(), dsHeaderH);
            g.setColour(juce::Colour(0x880D1117));
            g.fillRect(dsHeaderBar);
            g.setColour(juce::Colours::white.withAlpha(0.12f));
            g.drawHorizontalLine(juce::roundToInt(dsHeaderBar.getBottom()) - 1,
                                 dsHeaderBar.getX(), dsHeaderBar.getRight());
            if (!editMode)
            {
                g.setColour(OpenWavLookAndFeel::textPrimary.withAlpha(0.85f));
                g.setFont(OpenWavLookAndFeel::getMonoFont(10.0f));
                g.drawText("DS INSTRUMENT  |  " + panelState.instrumentName,
                           dsHeaderBar.reduced(12.0f, 0.0f).toNearestInt(),
                           juce::Justification::centredLeft, true);
            }
        }

        // Render imported DecentSampler decorative <image> overlays
        const float dsScale = hasDsCanvas
            ? (panelRect.getWidth() / static_cast<float>(panelState.dsCanvasWidth))
            : 1.0f;
        for (const auto& di : panelState.decorImages)
        {
            if (di.imagePath.isEmpty())
                continue;
            juce::Image overlay = juce::ImageCache::getFromFile(juce::File(di.imagePath));
            if (!overlay.isValid())
                continue;
            juce::Rectangle<float> r = (di.hasDsCoords && hasDsCanvas)
                ? juce::Rectangle<float>(destFaceplateRect.getX() + di.dsX * dsScale,
                                         destFaceplateRect.getY() + di.dsY * dsScale,
                                         di.dsW * dsScale,
                                         di.dsH * dsScale)
                : juce::Rectangle<float>(panelRect.getX() + di.xNorm * panelRect.getWidth(),
                                         panelRect.getY() + di.yNorm * panelRect.getHeight(),
                                         di.wNorm * panelRect.getWidth(),
                                         di.hNorm * panelRect.getHeight());
            g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
            g.drawImage(overlay, r, di.maintainAspect ? juce::RectanglePlacement::centred : juce::RectanglePlacement::stretchToFit);
        }

        // Render imported DecentSampler decorative <label> elements
        const float fontScale = (panelState.dsCanvasHeight >= 120)
            ? (panelRect.getHeight() / static_cast<float>(panelState.dsCanvasHeight))
            : 1.0f;
        for (const auto& dl : panelState.decorLabels)
        {
            if (dl.text.isEmpty())
                continue;
            juce::Rectangle<float> r = (dl.hasDsCoords && hasDsCanvas)
                ? juce::Rectangle<float>(destFaceplateRect.getX() + dl.dsX * dsScale,
                                         destFaceplateRect.getY() + dl.dsY * dsScale,
                                         dl.dsW * dsScale,
                                         dl.dsH * dsScale)
                : juce::Rectangle<float>(panelRect.getX() + dl.xNorm * panelRect.getWidth(),
                                         panelRect.getY() + dl.yNorm * panelRect.getHeight(),
                                         dl.wNorm * panelRect.getWidth(),
                                         dl.hNorm * panelRect.getHeight());
            g.setColour(parseHexColour(dl.colourHex, juce::Colours::white));
            g.setFont(OpenWavLookAndFeel::getBodyFont(juce::jlimit(8.0f, 48.0f, dl.fontSize * fontScale), true));
            const int hFlag = (dl.hAlign == 0) ? juce::Justification::left
                            : ((dl.hAlign == 2) ? juce::Justification::right : juce::Justification::horizontallyCentred);
            const int vFlag = (dl.vAlign == 0) ? juce::Justification::top
                            : ((dl.vAlign == 2) ? juce::Justification::bottom : juce::Justification::verticallyCentred);
            g.drawFittedText(dl.text, r.toNearestInt(), juce::Justification(hFlag | vFlag), 2);
        }
    }

    if (editMode)
    {
        // Show DecentSampler Top Header Overlay Safe-Zone Guide on the DS canvas
        const bool hasDsCanvas = (panelState.dsCanvasWidth >= 200 && panelState.dsCanvasHeight >= 120);
        const int topBarGuideH = hasDsCanvas
            ? std::max(20, juce::roundToInt(panelRect.getHeight() * (40.0f / static_cast<float>(panelState.dsCanvasHeight))))
            : std::max(24, juce::roundToInt(panelRect.getHeight() * 0.14f));
        auto dsTopBarRect = juce::Rectangle<int>(juce::roundToInt(panelRect.getX()),
                                                 juce::roundToInt(panelRect.getY()),
                                                 juce::roundToInt(panelRect.getWidth()),
                                                 topBarGuideH);
        g.setColour(juce::Colour(0xFFF59E0B).withAlpha(0.09f));
        g.fillRect(dsTopBarRect);
        g.setColour(juce::Colour(0xFFF59E0B).withAlpha(0.42f));
        float dash[] = { 5.0f, 4.0f };
        g.drawDashedLine(juce::Line<float>(static_cast<float>(dsTopBarRect.getX()), static_cast<float>(dsTopBarRect.getBottom()),
                                           static_cast<float>(dsTopBarRect.getRight()), static_cast<float>(dsTopBarRect.getBottom())),
                         dash, 2, 1.1f);

        g.setColour(juce::Colours::white.withAlpha(0.055f));
        const int step = 28;
        for (int x = canvas.getX() + step; x < canvas.getRight(); x += step)
            g.drawVerticalLine(x, static_cast<float>(canvas.getY()), static_cast<float>(canvas.getBottom()));
        for (int y = canvas.getY() + step; y < canvas.getBottom(); y += step)
            g.drawHorizontalLine(y, static_cast<float>(canvas.getX()), static_cast<float>(canvas.getRight()));

        // Helpful subtle hint inside top safe-zone guide in Edit Mode
        g.setColour(juce::Colour(0xFFFCD34D).withAlpha(0.85f));
        g.setFont(OpenWavLookAndFeel::getMonoFont(10.0f));
        g.drawText("DS TOP OVERLAY BAR ZONE (Keep knobs below line)  |  Drag to place  |  Shift: snap  |  Alt-drag: test  |  Right-click: bind FX",
                   dsTopBarRect.reduced(12, 4), juce::Justification::centredLeft, true);
    }

    g.setColour(editMode ? OpenWavLookAndFeel::accentCyan.withAlpha(0.45f) : OpenWavLookAndFeel::borderColour);
    g.drawRoundedRectangle(canvas.toFloat(), 10.0f, 1.2f);

    if (knobWidgets.isEmpty())
    {
        g.setColour(OpenWavLookAndFeel::textSecondary);
        g.setFont(OpenWavLookAndFeel::getBodyFont(13.5f, false));
        g.drawText("No knobs placed on this Instrument. Click '+ Add Knob' or 'Knob Layouts' to place & bind controls.",
                   canvas, juce::Justification::centred);
    }

    if (editMode)
    {
        auto insp = getInspectorBounds();
        g.setColour(juce::Colour(0xFF151922));
        g.fillRoundedRectangle(insp.toFloat(), 8.0f);
        g.setColour(OpenWavLookAndFeel::borderColour);
        g.drawRoundedRectangle(insp.toFloat(), 8.0f, 1.0f);
    }
}

void InstrumentViewComponent::resized()
{
    auto top = getLocalBounds().removeFromTop(38).reduced(8, 6);
    fxRackButton.setBounds(top.removeFromRight(76));
    top.removeFromRight(6);

    const bool hasMultiPresets = (panelState.bundledPresetPaths.size() > 1);
    const bool hasDsCanvas = (panelState.dsCanvasWidth >= 200 && panelState.dsCanvasHeight >= 120);
    const bool placePresetsOnDsHeader = (hasMultiPresets && hasDsCanvas && !editMode);

    if (hasMultiPresets && !placePresetsOnDsHeader && top.getWidth() > 380)
    {
        nextPresetButton.setBounds(top.removeFromRight(24));
        top.removeFromRight(3);
        const int comboW = juce::jlimit(130, 220, top.getWidth() / 3);
        bundledPresetCombo.setBounds(top.removeFromRight(comboW));
        top.removeFromRight(3);
        prevPresetButton.setBounds(top.removeFromRight(24));
        top.removeFromRight(8);
    }

    instrumentTitleLabel.setBounds(top.removeFromLeft(165));
    top.removeFromLeft(6);
    editLayoutButton.setBounds(top.removeFromLeft(88));
    top.removeFromLeft(6);
    addKnobButton.setBounds(top.removeFromLeft(86));
    top.removeFromLeft(6);
    templatesButton.setBounds(top.removeFromLeft(98));
    top.removeFromLeft(8);
    setBgButton.setBounds(top.removeFromLeft(76));
    top.removeFromLeft(4);

    if (clearBgButton.isVisible() && top.getWidth() > 140)
    {
        clearBgButton.setBounds(top.removeFromLeft(68));
        top.removeFromLeft(4);
        if (top.getWidth() > 90)
        {
            bgFitCombo.setBounds(top.removeFromLeft(74));
            top.removeFromLeft(4);
        }
        if (top.getWidth() > 95)
        {
            bgDimLabel.setBounds(top.removeFromLeft(30));
            bgDimSlider.setBounds(top.removeFromLeft(std::min(75, top.getWidth())));
        }
    }

    if (placePresetsOnDsHeader)
    {
        auto panelRect = getActivePanelBounds();
        const float dsHeaderH = std::max(22.0f, panelRect.getHeight() * (40.0f / static_cast<float>(panelState.dsCanvasHeight)));
        auto hdr = juce::Rectangle<int>(juce::roundToInt(panelRect.getX()),
                                        juce::roundToInt(panelRect.getY()),
                                        juce::roundToInt(panelRect.getWidth()),
                                        juce::roundToInt(dsHeaderH)).reduced(8, 3);
        const int btnH = juce::jlimit(18, 24, hdr.getHeight());
        auto rightHdr = hdr.removeFromRight(std::min(hdr.getWidth() - 120, 290)).withSizeKeepingCentre(
            std::min(hdr.getWidth() - 120, 290), btnH);
        nextPresetButton.setBounds(rightHdr.removeFromRight(24));
        rightHdr.removeFromRight(3);
        prevPresetButton.setBounds(rightHdr.removeFromLeft(24));
        rightHdr.removeFromLeft(3);
        bundledPresetCombo.setBounds(rightHdr);
        prevPresetButton.toFront(false);
        bundledPresetCombo.toFront(false);
        nextPresetButton.toFront(false);
    }

    layoutKnobs();

    auto insp = getInspectorBounds().reduced(10, 10);
    if (editMode && !insp.isEmpty())
    {
        inspectorHeaderLabel.setBounds(insp.removeFromTop(20));
        insp.removeFromTop(6);

        bool hasSel = (selectedKnobIndex >= 0 && selectedKnobIndex < static_cast<int>(panelState.knobs.size()));
        noSelectionLabel.setVisible(!hasSel);
        if (!hasSel)
        {
            noSelectionLabel.setBounds(insp);
            return;
        }

        auto layoutRow = [&](juce::Label& lbl, juce::Component& comp, int h = 21) {
            auto r = insp.removeFromTop(h);
            lbl.setBounds(r.removeFromLeft(50));
            r.removeFromLeft(4);
            comp.setBounds(r);
            insp.removeFromTop(4);
        };

        layoutRow(knobNameLabel, knobNameEditor);

        // Placement X% & Y% row
        {
            auto r = insp.removeFromTop(21);
            knobPosLabel.setBounds(r.removeFromLeft(50));
            r.removeFromLeft(4);
            const int half = (r.getWidth() - 6) / 2;
            knobPosXSlider.setBounds(r.removeFromLeft(half));
            r.removeFromLeft(6);
            knobPosYSlider.setBounds(r);
            insp.removeFromTop(4);
        }

        // Style + Filmstrip + Show Label row
        {
            auto r = insp.removeFromTop(21);
            knobStyleLabel.setBounds(r.removeFromLeft(50));
            r.removeFromLeft(4);
            showLabelToggle.setBounds(r.removeFromRight(54));
            r.removeFromRight(4);
            loadFilmstripButton.setBounds(r.removeFromRight(72));
            r.removeFromRight(4);
            knobStyleCombo.setBounds(r);
            insp.removeFromTop(4);
        }

        layoutRow(knobSizeLabel, knobSizeSlider);
        layoutRow(knobDefaultLabel, knobDefaultSlider);

        auto colRow = insp.removeFromTop(20);
        knobColourLabel.setBounds(colRow.removeFromLeft(50));
        colRow.removeFromLeft(4);
        int sw = std::max(14, (colRow.getWidth() - 7 * 3) / 8);
        for (int i = 0; i < colourSwatches.size(); ++i)
        {
            colourSwatches[i]->setBounds(colRow.removeFromLeft(sw).reduced(0, 1));
            colRow.removeFromLeft(3);
        }
        insp.removeFromTop(5);

        {
            auto actionRow = insp.removeFromTop(22);
            const int half = (actionRow.getWidth() - 6) / 2;
            duplicateKnobButton.setBounds(actionRow.removeFromLeft(half));
            actionRow.removeFromLeft(6);
            deleteKnobButton.setBounds(actionRow);
            insp.removeFromTop(8);
        }

        macrosHeaderLabel.setBounds(insp.removeFromTop(17));
        insp.removeFromTop(3);
        addMacroButton.setBounds(insp.removeFromTop(24));
        insp.removeFromTop(5);

        macroListViewport.setBounds(insp);
        const int rowH = 58;
        const int totalH = std::max(insp.getHeight(), macroRows.size() * rowH);
        macroListContainer.setSize(std::max(100, insp.getWidth() - 10), totalH);
        int y = 0;
        for (auto* row : macroRows)
        {
            row->setBounds(0, y, macroListContainer.getWidth(), rowH - 4);
            y += rowH;
        }
    }
}

void InstrumentViewComponent::updateToolbarVisibility()
{
    bool hasBg = bgImage.isValid();
    clearBgButton.setVisible(hasBg);
    bgFitCombo.setVisible(hasBg);
    bgDimLabel.setVisible(hasBg);
    bgDimSlider.setVisible(hasBg);

    const bool hasMultiPresets = (panelState.bundledPresetPaths.size() > 1);
    prevPresetButton.setVisible(hasMultiPresets);
    bundledPresetCombo.setVisible(hasMultiPresets);
    nextPresetButton.setVisible(hasMultiPresets);

    bool hasSel = editMode && (selectedKnobIndex >= 0 && selectedKnobIndex < static_cast<int>(panelState.knobs.size()));
    inspectorHeaderLabel.setVisible(editMode);
    noSelectionLabel.setVisible(editMode && !hasSel);

    knobNameLabel.setVisible(hasSel);
    knobNameEditor.setVisible(hasSel);
    knobPosLabel.setVisible(hasSel);
    knobPosXSlider.setVisible(hasSel);
    knobPosYSlider.setVisible(hasSel);
    knobStyleLabel.setVisible(hasSel);
    knobStyleCombo.setVisible(hasSel);
    loadFilmstripButton.setVisible(hasSel);
    showLabelToggle.setVisible(hasSel);
    knobSizeLabel.setVisible(hasSel);
    knobSizeSlider.setVisible(hasSel);
    knobDefaultLabel.setVisible(hasSel);
    knobDefaultSlider.setVisible(hasSel);
    knobColourLabel.setVisible(hasSel);
    for (auto* s : colourSwatches)
        s->setVisible(hasSel);
    duplicateKnobButton.setVisible(hasSel);
    deleteKnobButton.setVisible(hasSel);
    macrosHeaderLabel.setVisible(hasSel);
    addMacroButton.setVisible(hasSel);
    macroListViewport.setVisible(hasSel);
}

void InstrumentViewComponent::rebuildKnobsFromState()
{
    knobWidgets.clear();
    for (int i = 0; i < static_cast<int>(panelState.knobs.size()); ++i)
    {
        auto* kw = new InstrumentKnobWidget(panelState.knobs[static_cast<size_t>(i)]);
        kw->setEditMode(editMode);
        kw->setSelected(i == selectedKnobIndex);

        kw->onSelected = [this](InstrumentKnobWidget* w) {
            int idx = knobWidgets.indexOf(w);
            if (idx >= 0)
                selectKnob(idx);
        };

        kw->onRightClick = [this](InstrumentKnobWidget* w) {
            int idx = knobWidgets.indexOf(w);
            if (idx >= 0)
            {
                if (!editMode)
                    setEditModeActive(true);
                selectKnob(idx);
                showBindingMenu(-1, w);
            }
        };

        kw->onValueChanged = [this](InstrumentKnobWidget* w, float newVal) {
            int idx = knobWidgets.indexOf(w);
            if (idx >= 0 && idx < static_cast<int>(panelState.knobs.size()))
            {
                panelState.knobs[static_cast<size_t>(idx)].value = newVal;
                if (idx == selectedKnobIndex)
                    knobDefaultSlider.setValue(newVal * 100.0, juce::dontSendNotification);
                applyKnobMacros(panelState.knobs[static_cast<size_t>(idx)]);
            }
        };

        kw->onMovedInEdit = [this](InstrumentKnobWidget* w, juce::Point<int> delta, bool snapToGrid) {
            int idx = knobWidgets.indexOf(w);
            auto panel = getActivePanelBounds();
            if (idx < 0 || idx >= static_cast<int>(panelState.knobs.size()) || panel.getWidth() <= 1.0f || panel.getHeight() <= 1.0f)
                return;

            auto& k = panelState.knobs[static_cast<size_t>(idx)];
            const bool hasDsScale = (panelState.dsCanvasWidth >= 200 && panelState.dsCanvasHeight >= 120);
            if (k.hasDsCoords && hasDsScale)
            {
                const float scale = panel.getWidth() / static_cast<float>(panelState.dsCanvasWidth);
                const float maxDsX = std::max(0.0f, static_cast<float>(panelState.dsCanvasWidth - std::max(14, k.widthPx)));
                const float maxDsY = std::max(0.0f, static_cast<float>(panelState.dsCanvasHeight) - 40.0f - static_cast<float>(std::max(14, k.heightPx)));
                k.dsX = juce::jlimit(0.0f, maxDsX, k.dsX + static_cast<float>(delta.x) / scale);
                k.dsY = juce::jlimit(0.0f, maxDsY, k.dsY + static_cast<float>(delta.y) / scale);
                if (snapToGrid)
                {
                    k.dsX = std::round(k.dsX / 4.0f) * 4.0f;
                    k.dsY = std::round(k.dsY / 4.0f) * 4.0f;
                }
                k.xNorm = juce::jlimit(0.0f, 1.0f, (k.dsX + k.widthPx * 0.5f) / static_cast<float>(panelState.dsCanvasWidth));
                k.yNorm = juce::jlimit(0.0f, 1.0f, (40.0f + k.dsY + k.heightPx * 0.5f) / static_cast<float>(panelState.dsCanvasHeight));
            }
            else
            {
                k.xNorm = juce::jlimit(0.04f, 0.96f, k.xNorm + static_cast<float>(delta.x) / panel.getWidth());
                // Keep knobs below the ~16% DecentSampler top overlay menu bar safe line
                k.yNorm = juce::jlimit(0.18f, 0.92f, k.yNorm + static_cast<float>(delta.y) / panel.getHeight());
                if (snapToGrid)
                {
                    k.xNorm = std::round(k.xNorm * 20.0f) / 20.0f;
                    k.yNorm = std::round(k.yNorm * 20.0f) / 20.0f;
                }
            }
            panelState.initialized = true;
            w->setState(k);
            if (idx == selectedKnobIndex)
            {
                knobPosXSlider.setValue(k.xNorm * 100.0, juce::dontSendNotification);
                knobPosYSlider.setValue(k.yNorm * 100.0, juce::dontSendNotification);
            }
            layoutKnobs();
        };

        kw->onResizedInEdit = [this](InstrumentKnobWidget* w, int newSizePx) {
            int idx = knobWidgets.indexOf(w);
            if (idx >= 0 && idx < static_cast<int>(panelState.knobs.size()))
            {
                auto& k = panelState.knobs[static_cast<size_t>(idx)];
                k.sizePx = newSizePx;
                k.widthPx = 0;
                k.heightPx = 0;
                panelState.initialized = true;
                w->setState(k);
                knobSizeSlider.setValue(newSizePx, juce::dontSendNotification);
                layoutKnobs();
            }
        };

        kw->onInteractionFinished = [this] {
            if (onStateChanged)
                onStateChanged();
        };

        addAndMakeVisible(kw);
        knobWidgets.add(kw);
    }
    layoutKnobs();
}

void InstrumentViewComponent::layoutKnobs()
{
    auto panel = getActivePanelBounds();
    if (panel.getWidth() <= 1.0f || panel.getHeight() <= 1.0f)
        return;

    const bool hasDsScale = (panelState.dsCanvasWidth >= 200 && panelState.dsCanvasHeight >= 120);
    const float scale = hasDsScale ? (panel.getWidth() / static_cast<float>(panelState.dsCanvasWidth)) : 1.0f;
    const float dsHeaderOffsetPx = hasDsScale
        ? (panel.getHeight() * (40.0f / static_cast<float>(panelState.dsCanvasHeight)))
        : 0.0f;
    const int minTopWithHeader = juce::roundToInt(panel.getY() + dsHeaderOffsetPx);

    for (int i = 0; i < knobWidgets.size() && i < static_cast<int>(panelState.knobs.size()); ++i)
    {
        const auto& k = panelState.knobs[static_cast<size_t>(i)];
        const float dsLabelBand = std::max(14.0f, k.textSize * 1.45f);
        const float scaledLabelBand = k.showLabel ? (dsLabelBand * scale) : 20.0f;
        const int w = (k.widthPx > 0)
            ? std::max(4, juce::roundToInt(static_cast<float>(k.widthPx) * scale))
            : juce::jlimit(24, 240, juce::roundToInt(static_cast<float>(k.sizePx) * scale));
        const int baseH = (k.heightPx > 0)
            ? std::max(4, juce::roundToInt(static_cast<float>(k.heightPx) * scale))
            : (w + (k.showLabel ? juce::roundToInt(scaledLabelBand) : 0));
        const int extraEditCaptionH = (editMode && !k.showLabel) ? 20 : 0;
        const int h = baseH + extraEditCaptionH;

        knobWidgets[i]->setLabelBandHeight(scaledLabelBand);
        knobWidgets[i]->setLabelFontSize((hasDsScale ? k.textSize : 11.5f) * scale);

        int x = 0;
        int y = 0;
        if (k.hasDsCoords && hasDsScale)
        {
            x = juce::jlimit(juce::roundToInt(panel.getX()),
                             std::max(juce::roundToInt(panel.getX()), juce::roundToInt(panel.getRight()) - w),
                             juce::roundToInt(panel.getX() + k.dsX * scale));
            y = juce::jlimit(minTopWithHeader,
                             std::max(minTopWithHeader, juce::roundToInt(panel.getBottom()) - baseH),
                             juce::roundToInt(panel.getY() + dsHeaderOffsetPx + k.dsY * scale));
        }
        else
        {
            const int cx = juce::roundToInt(panel.getX() + k.xNorm * panel.getWidth());
            const int cy = juce::roundToInt(panel.getY() + k.yNorm * panel.getHeight());
            x = juce::jlimit(juce::roundToInt(panel.getX()),
                             std::max(juce::roundToInt(panel.getX()), juce::roundToInt(panel.getRight()) - w),
                             cx - w / 2);
            y = juce::jlimit(minTopWithHeader,
                             std::max(minTopWithHeader, juce::roundToInt(panel.getBottom()) - baseH),
                             cy - baseH / 2);
        }
        knobWidgets[i]->setBounds(x, y, w, h);
    }
}

void InstrumentViewComponent::selectKnob(int index)
{
    selectedKnobIndex = index;
    for (int i = 0; i < knobWidgets.size(); ++i)
        knobWidgets[i]->setSelected(i == selectedKnobIndex);
    syncInspectorFromSelectedKnob();
    updateToolbarVisibility();
    resized();
    repaint();
}

void InstrumentViewComponent::addNewKnob()
{
    InstrumentKnobState k;
    k.id = juce::Uuid().toString();
    k.label = "Knob " + juce::String(panelState.knobs.size() + 1);
    int col = static_cast<int>(panelState.knobs.size()) % 4;
    int row = static_cast<int>(panelState.knobs.size()) / 4;
    k.xNorm = juce::jlimit(0.14f, 0.86f, 0.18f + col * 0.21f);
    k.yNorm = juce::jlimit(0.26f, 0.86f, 0.48f + (row % 2) * 0.30f);
    k.sizePx = 86;
    k.style = 0;
    k.colourHex = swatchHexes.empty() ? juce::String("FF00D4FF") : swatchHexes[panelState.knobs.size() % swatchHexes.size()];

    panelState.initialized = true;
    panelState.knobs.push_back(k);
    rebuildKnobsFromState();
    selectKnob(static_cast<int>(panelState.knobs.size()) - 1);
    if (onStateChanged) onStateChanged();
}

void InstrumentViewComponent::duplicateSelectedKnob()
{
    if (selectedKnobIndex < 0 || selectedKnobIndex >= static_cast<int>(panelState.knobs.size()))
        return;

    InstrumentKnobState copy = panelState.knobs[static_cast<size_t>(selectedKnobIndex)];
    copy.id = juce::Uuid().toString();
    copy.label += " 2";
    if (copy.hasDsCoords && panelState.dsCanvasWidth >= 200 && panelState.dsCanvasHeight >= 120)
    {
        const int kw = (copy.widthPx > 0) ? copy.widthPx : copy.sizePx;
        const int kh = (copy.heightPx > 0) ? copy.heightPx : copy.sizePx;
        copy.dsX = juce::jlimit(0.0f, std::max(0.0f, static_cast<float>(panelState.dsCanvasWidth - kw)), copy.dsX + 24.0f);
        copy.dsY = juce::jlimit(0.0f, std::max(0.0f, static_cast<float>(panelState.dsCanvasHeight) - 40.0f - kh), copy.dsY + 16.0f);
        copy.xNorm = (copy.dsX + kw * 0.5f) / static_cast<float>(panelState.dsCanvasWidth);
        copy.yNorm = (40.0f + copy.dsY + kh * 0.5f) / static_cast<float>(panelState.dsCanvasHeight);
    }
    else
    {
        copy.xNorm = juce::jlimit(0.08f, 0.92f, copy.xNorm + 0.08f);
        copy.yNorm = juce::jlimit(0.12f, 0.88f, copy.yNorm + 0.04f);
    }

    panelState.initialized = true;
    panelState.knobs.push_back(std::move(copy));
    rebuildKnobsFromState();
    selectKnob(static_cast<int>(panelState.knobs.size()) - 1);
    if (onStateChanged) onStateChanged();
}

void InstrumentViewComponent::deleteSelectedKnob()
{
    if (selectedKnobIndex < 0 || selectedKnobIndex >= static_cast<int>(panelState.knobs.size()))
        return;

    panelState.initialized = true;
    panelState.knobs.erase(panelState.knobs.begin() + selectedKnobIndex);
    if (panelState.knobs.empty())
        selectedKnobIndex = -1;
    else
        selectedKnobIndex = std::min(selectedKnobIndex, static_cast<int>(panelState.knobs.size()) - 1);

    rebuildKnobsFromState();
    syncInspectorFromSelectedKnob();
    updateToolbarVisibility();
    resized();
    repaint();
    if (onStateChanged) onStateChanged();
}

std::shared_ptr<RackEffectBase> InstrumentViewComponent::ensureRackEffectOfType(PerformanceEffectType type)
{
    auto snapshot = audioEngine.getPerformanceRack().getEffectsSnapshot();
    for (const auto& fx : snapshot)
    {
        if (fx && fx->getType() == type)
            return fx;
    }
    return audioEngine.getPerformanceRack().addEffect(type);
}

void InstrumentViewComponent::showKnobTemplatesMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader("Auto-Place & Bind Instrument Knobs");
    m.addItem(1, "Studio 6-Knob Strip (Attack, Decay, Sustain, Release, Cutoff, Reverb)");
    m.addItem(2, "Essential 4-Knob Strip (Attack, Release, Filter Cutoff, Reverb)");
    m.addItem(3, "FX Sculptor 6-Knob Grid (Cutoff, Resonance, Drive, Chorus, Delay, Reverb)");
    m.addSeparator();
    m.addSectionHeader("Arrange Existing Knobs");
    m.addItem(10, "Distribute Evenly in Single Horizontal Row", !panelState.knobs.empty());
    m.addItem(11, "Arrange in 2-Row Balanced Grid", !panelState.knobs.empty());
    m.addItem(12, "Snap All Knobs to 5% Grid", !panelState.knobs.empty());
    m.addSeparator();
    m.addItem(20, "Clear All Knobs", !panelState.knobs.empty());

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&templatesButton),
                    [this](int res) {
        if (res > 0)
            applyStudioLayoutPreset(res);
    });
}

void InstrumentViewComponent::applyStudioLayoutPreset(int presetId)
{
    if (!editMode)
        setEditModeActive(true);

    auto makeSamplerKnob = [](const juce::String& lbl, float x, float y, int sz, const juce::String& hex,
                              const juce::String& paramId, const juce::String& disp, float val, float minR = 0.0f, float maxR = 1.0f) {
        InstrumentKnobState k;
        k.id = juce::Uuid().toString();
        k.label = lbl;
        k.xNorm = x;
        k.yNorm = y;
        k.sizePx = sz;
        k.colourHex = hex;
        k.value = val;
        k.defaultValue = val;
        InstrumentMacroTarget t;
        t.targetKind = 0;
        t.paramId = paramId;
        t.displayName = disp;
        t.minRange = minR;
        t.maxRange = maxR;
        k.targets.push_back(t);
        return k;
    };

    auto makeFxKnob = [this](const juce::String& lbl, float x, float y, int sz, const juce::String& hex,
                             PerformanceEffectType fxType, const juce::String& paramId, const juce::String& paramDisp,
                             float val, float minR = 0.0f, float maxR = 1.0f) {
        auto fx = ensureRackEffectOfType(fxType);
        InstrumentKnobState k;
        k.id = juce::Uuid().toString();
        k.label = lbl;
        k.xNorm = x;
        k.yNorm = y;
        k.sizePx = sz;
        k.colourHex = hex;
        k.value = val;
        k.defaultValue = val;
        InstrumentMacroTarget t;
        t.targetKind = 1;
        t.effectType = static_cast<int>(fxType);
        if (fx) t.effectId = fx->getId();
        t.paramId = paramId;
        t.displayName = juce::String(effectTypeDisplayName(fxType)) + ": " + paramDisp;
        t.minRange = minR;
        t.maxRange = maxR;
        k.targets.push_back(t);
        return k;
    };

    if (presetId == 1) // Studio 6-Knob Strip
    {
        panelState.knobs.clear();
        panelState.knobs.push_back(makeSamplerKnob("Attack",  0.11f, 0.60f, 80, "FF00D4FF", "attackMs",      "Sampler: Attack",  0.02f, 0.0f, 0.60f));
        panelState.knobs.push_back(makeSamplerKnob("Decay",   0.27f, 0.60f, 80, "FF00D4FF", "decayMs",       "Sampler: Decay",   0.12f, 0.0f, 0.75f));
        panelState.knobs.push_back(makeSamplerKnob("Sustain", 0.42f, 0.60f, 80, "FF2EE59D", "sustain",       "Sampler: Sustain", 0.90f, 0.0f, 1.00f));
        panelState.knobs.push_back(makeSamplerKnob("Release", 0.58f, 0.60f, 80, "FF2EE59D", "releaseMs",     "Sampler: Release", 0.15f, 0.0f, 0.85f));
        panelState.knobs.push_back(makeFxKnob     ("Tone",    0.73f, 0.60f, 80, "FFFFB800", PerformanceEffectType::Filter, "cutoff", "Cutoff", 0.88f, 0.05f, 1.0f));
        panelState.knobs.push_back(makeFxKnob     ("Reverb",  0.89f, 0.60f, 80, "FFA855F7", PerformanceEffectType::Reverb, "mix",    "Mix",    0.25f, 0.0f, 1.00f));
    }
    else if (presetId == 2) // Essential 4-Knob Strip
    {
        panelState.knobs.clear();
        panelState.knobs.push_back(makeSamplerKnob("Attack",  0.18f, 0.58f, 88, "FF00D4FF", "attackMs",      "Sampler: Attack",  0.02f, 0.0f, 0.60f));
        panelState.knobs.push_back(makeSamplerKnob("Release", 0.39f, 0.58f, 88, "FF2EE59D", "releaseMs",     "Sampler: Release", 0.14f, 0.0f, 0.85f));
        panelState.knobs.push_back(makeFxKnob     ("Cutoff",  0.61f, 0.58f, 88, "FFFFB800", PerformanceEffectType::Filter, "cutoff", "Cutoff", 0.88f, 0.05f, 1.0f));
        panelState.knobs.push_back(makeFxKnob     ("Reverb",  0.82f, 0.58f, 88, "FFA855F7", PerformanceEffectType::Reverb, "mix",    "Mix",    0.25f, 0.0f, 1.00f));
    }
    else if (presetId == 3) // FX Sound Design 6-Knob Grid
    {
        panelState.knobs.clear();
        panelState.knobs.push_back(makeFxKnob("Cutoff",    0.22f, 0.42f, 74, "FF2EE59D", PerformanceEffectType::Filter,     "cutoff",    "Cutoff",    0.85f, 0.05f, 1.0f));
        panelState.knobs.push_back(makeFxKnob("Resonance", 0.50f, 0.42f, 74, "FF2EE59D", PerformanceEffectType::Filter,     "resonance", "Resonance", 0.22f, 0.0f,  0.8f));
        panelState.knobs.push_back(makeFxKnob("Drive",     0.78f, 0.42f, 74, "FFF59E0B", PerformanceEffectType::Distortion, "drive",     "Drive",     0.25f, 0.0f,  0.85f));
        panelState.knobs.push_back(makeFxKnob("Chorus",    0.22f, 0.78f, 74, "FFEC4899", PerformanceEffectType::Chorus,     "mix",       "Mix",       0.30f, 0.0f,  1.0f));
        panelState.knobs.push_back(makeFxKnob("Delay",     0.50f, 0.78f, 74, "FF00D4FF", PerformanceEffectType::Delay,      "mix",       "Mix",       0.25f, 0.0f,  0.85f));
        panelState.knobs.push_back(makeFxKnob("Reverb",    0.78f, 0.78f, 74, "FFA855F7", PerformanceEffectType::Reverb,     "mix",       "Mix",       0.35f, 0.0f,  1.0f));
    }
    else if (presetId == 10 && !panelState.knobs.empty())
    {
        const size_t n = panelState.knobs.size();
        for (size_t i = 0; i < n; ++i)
        {
            panelState.knobs[i].xNorm = (n == 1) ? 0.5f : (0.12f + 0.76f * (static_cast<float>(i) / static_cast<float>(n - 1)));
            panelState.knobs[i].yNorm = 0.60f;
        }
    }
    else if (presetId == 11 && !panelState.knobs.empty())
    {
        const size_t n = panelState.knobs.size();
        const size_t cols = std::max<size_t>(1, (n + 1) / 2);
        for (size_t i = 0; i < n; ++i)
        {
            const size_t r = i / cols;
            const size_t c = i % cols;
            panelState.knobs[i].xNorm = (cols == 1) ? 0.5f : (0.18f + 0.64f * (static_cast<float>(c) / static_cast<float>(cols - 1)));
            panelState.knobs[i].yNorm = (n <= cols) ? 0.58f : (r == 0 ? 0.42f : 0.78f);
        }
    }
    else if (presetId == 12)
    {
        for (auto& k : panelState.knobs)
        {
            k.xNorm = std::round(k.xNorm * 20.0f) / 20.0f;
            k.yNorm = std::round(k.yNorm * 20.0f) / 20.0f;
        }
    }
    else if (presetId == 20)
    {
        panelState.knobs.clear();
        selectedKnobIndex = -1;
    }

    panelState.initialized = true;
    selectedKnobIndex = panelState.knobs.empty() ? -1 : 0;
    rebuildKnobsFromState();
    applyAllMacros();
    syncInspectorFromSelectedKnob();
    updateToolbarVisibility();
    resized();
    repaint();
    if (onStateChanged) onStateChanged();
}

bool InstrumentViewComponent::isTargetExportableToDecentSampler(const InstrumentMacroTarget& t)
{
    if (t.targetKind == 0)
    {
        return t.paramId == "attackMs" || t.paramId == "decayMs" || t.paramId == "sustain"
            || t.paramId == "releaseMs" || t.paramId == "samplerReverb"
            || t.paramId == "masterGain" || t.paramId == "globalTuning";
    }

    const auto type = static_cast<PerformanceEffectType>(t.effectType);
    return type == PerformanceEffectType::Filter
        || type == PerformanceEffectType::AutoWah
        || type == PerformanceEffectType::ParametricEQ
        || type == PerformanceEffectType::Reverb
        || type == PerformanceEffectType::ShimmerReverb
        || type == PerformanceEffectType::Delay
        || type == PerformanceEffectType::Chorus
        || type == PerformanceEffectType::Flanger
        || type == PerformanceEffectType::TapeFlutter
        || type == PerformanceEffectType::Phaser
        || type == PerformanceEffectType::Distortion
        || type == PerformanceEffectType::AmpCabinet
        || type == PerformanceEffectType::Bitcrusher;
}

void InstrumentViewComponent::syncInspectorFromSelectedKnob()
{
    if (selectedKnobIndex < 0 || selectedKnobIndex >= static_cast<int>(panelState.knobs.size()))
    {
        macroRows.clear();
        return;
    }

    const auto& k = panelState.knobs[static_cast<size_t>(selectedKnobIndex)];
    knobNameEditor.setText(k.label, juce::dontSendNotification);
    knobPosXSlider.setValue(k.xNorm * 100.0, juce::dontSendNotification);
    knobPosYSlider.setValue(k.yNorm * 100.0, juce::dontSendNotification);

    int styleComboId = juce::jlimit(0, 3, k.style) + 1;
    if (k.controlType == 1 || k.filmstripImagePath.isNotEmpty())
        styleComboId = 5;
    else if (k.controlType == 2)
        styleComboId = 6;
    else if (k.controlType == 3)
        styleComboId = 7;

    knobStyleCombo.setSelectedId(styleComboId, juce::dontSendNotification);
    loadFilmstripButton.setButtonText(k.filmstripImagePath.isNotEmpty() ? "Strip*" : "Filmstrip");
    showLabelToggle.setToggleState(k.showLabel, juce::dontSendNotification);
    knobSizeSlider.setValue(k.sizePx, juce::dontSendNotification);
    knobDefaultSlider.setValue(k.value * 100.0, juce::dontSendNotification);
    rebuildMacroRows();
}

void InstrumentViewComponent::rebuildMacroRows()
{
    macroRows.clear();
    if (selectedKnobIndex < 0 || selectedKnobIndex >= static_cast<int>(panelState.knobs.size()))
        return;

    const auto& targets = panelState.knobs[static_cast<size_t>(selectedKnobIndex)].targets;
    for (int i = 0; i < static_cast<int>(targets.size()); ++i)
    {
        const auto& t = targets[static_cast<size_t>(i)];
        auto* row = new MacroTargetRow(
            t, i,
            isTargetExportableToDecentSampler(t),
            [this](int idx, juce::Component* btn) {
                showBindingMenu(idx, btn);
            },
            [this](int idx, float minR, float maxR, bool inv) {
                if (selectedKnobIndex < 0 || selectedKnobIndex >= static_cast<int>(panelState.knobs.size()))
                    return;
                auto& k = panelState.knobs[static_cast<size_t>(selectedKnobIndex)];
                if (idx >= 0 && idx < static_cast<int>(k.targets.size()))
                {
                    k.targets[static_cast<size_t>(idx)].minRange = minR;
                    k.targets[static_cast<size_t>(idx)].maxRange = maxR;
                    k.targets[static_cast<size_t>(idx)].inverted = inv;
                    panelState.initialized = true;
                    applyKnobMacros(k);
                    if (onStateChanged) onStateChanged();
                }
            },
            [this](int idx) {
                if (selectedKnobIndex < 0 || selectedKnobIndex >= static_cast<int>(panelState.knobs.size()))
                    return;
                auto& k = panelState.knobs[static_cast<size_t>(selectedKnobIndex)];
                if (idx >= 0 && idx < static_cast<int>(k.targets.size()))
                {
                    k.targets.erase(k.targets.begin() + idx);
                    panelState.initialized = true;
                    knobWidgets[selectedKnobIndex]->setState(k);
                    rebuildMacroRows();
                    resized();
                    if (onStateChanged) onStateChanged();
                }
            });
        macroListContainer.addAndMakeVisible(row);
        macroRows.add(row);
    }
    resized();
}

void InstrumentViewComponent::applyKnobMacros(const InstrumentKnobState& knob, bool includeSamplerAdsr)
{
    auto rackEffects = audioEngine.getPerformanceRack().getEffectsSnapshot();
    const float v = juce::jlimit(0.0f, 1.0f, knob.value);

    // Handle DS <menu> IR dropdown selection -> live switch Convolution Reverb WAV IR
    if (!knob.optionIrPaths.isEmpty())
    {
        const int optIdx = (knob.optionIrPaths.size() >= 2)
            ? juce::jlimit(0, knob.optionIrPaths.size() - 1,
                           juce::roundToInt(v * static_cast<float>(knob.optionIrPaths.size() - 1)))
            : 0;
        const juce::String chosenIr = knob.optionIrPaths[optIdx];
        if (chosenIr.isNotEmpty())
        {
            std::shared_ptr<RackConvolutionReverb> targetConv;
            for (const auto& fx : rackEffects)
            {
                if (fx && knob.irTargetEffectId.isNotEmpty() && fx->getId() == knob.irTargetEffectId)
                {
                    targetConv = std::dynamic_pointer_cast<RackConvolutionReverb>(fx);
                    if (targetConv) break;
                }
            }
            if (!targetConv)
            {
                for (const auto& fx : rackEffects)
                {
                    if ((targetConv = std::dynamic_pointer_cast<RackConvolutionReverb>(fx)) != nullptr)
                        break;
                }
            }
            if (targetConv && targetConv->getIrFilePath() != chosenIr)
                targetConv->loadIrFromFile(juce::File(chosenIr));
        }
    }

    if (knob.targets.empty())
        return;

    for (const auto& t : knob.targets)
    {
        float effectiveV = t.inverted ? (1.0f - v) : v;
        float mappedNorm = juce::jlimit(0.0f, 1.0f, t.minRange + effectiveV * (t.maxRange - t.minRange));

        if (t.targetKind == 0)
        {
            if (t.paramId == "masterGain")
            {
                audioEngine.getPerformanceRack().setMasterGain(mappedNorm * 1.5f);
            }
            else if (t.paramId == "samplerReverb")
            {
                audioEngine.setSamplerReverbAmount(mappedNorm);
                if (onSamplerParamMacroChanged)
                    onSamplerParamMacroChanged(t.paramId, mappedNorm);
            }
            else if (onSamplerParamMacroChanged)
            {
                if (!includeSamplerAdsr
                    && (t.paramId == "attackMs" || t.paramId == "decayMs"
                        || t.paramId == "sustain" || t.paramId == "releaseMs"))
                {
                    continue;
                }
                onSamplerParamMacroChanged(t.paramId, mappedNorm);
            }
        }
        else
        {
            std::shared_ptr<RackEffectBase> targetFx;
            for (const auto& fx : rackEffects)
            {
                if (fx && t.effectId.isNotEmpty() && fx->getId() == t.effectId)
                {
                    targetFx = fx;
                    break;
                }
            }
            if (targetFx == nullptr)
            {
                for (const auto& fx : rackEffects)
                {
                    if (fx && static_cast<int>(fx->getType()) == t.effectType)
                    {
                        targetFx = fx;
                        break;
                    }
                }
            }

            if (targetFx != nullptr)
            {
                for (const auto& pInfo : targetFx->getParameterInfos())
                {
                    if (pInfo.id == t.paramId)
                    {
                        float actual = pInfo.minValue + mappedNorm * (pInfo.maxValue - pInfo.minValue);
                        if (pInfo.isInt)
                            actual = std::round(actual);
                        targetFx->setParameter(pInfo.id, actual);
                        break;
                    }
                }
            }
        }
    }
}

void InstrumentViewComponent::showBindingMenu(int replaceTargetIndex, juce::Component* anchorComp)
{
    if (selectedKnobIndex < 0 || selectedKnobIndex >= static_cast<int>(panelState.knobs.size()))
        return;

    juce::PopupMenu menu;
    menu.addSectionHeader("Sampler, Envelope & Built-In FX  [Exports to .dspreset]");

    juce::PopupMenu samplerMenu;
    samplerMenu.addItem(1001, "Master Volume  [DS: AMP_VOLUME]");
    samplerMenu.addItem(1006, "Global Pitch / Tune (-12..+12 st)  [DS: GLOBAL_TUNING]");
    samplerMenu.addItem(1007, "Velocity Sensitivity (0..100%)");
    samplerMenu.addSeparator();
    samplerMenu.addItem(1002, "Envelope: Attack  [DS: ENV_ATTACK]");
    samplerMenu.addItem(1003, "Envelope: Decay  [DS: ENV_DECAY]");
    samplerMenu.addItem(1004, "Envelope: Sustain  [DS: ENV_SUSTAIN]");
    samplerMenu.addItem(1005, "Envelope: Release  [DS: ENV_RELEASE]");
    samplerMenu.addSeparator();
    samplerMenu.addItem(1008, "Sampler Built-In Reverb  [DS: FX_REVERB_WET_LEVEL]");
    menu.addSubMenu("Sampler & Envelope Parameters", samplerMenu);

    auto rackEffects = audioEngine.getPerformanceRack().getEffectsSnapshot();
    struct ExistingRackChoice
    {
        juce::String effectId;
        int effectType;
        juce::String effectName;
        EffectParamInfo param;
    };
    std::vector<ExistingRackChoice> existingRackChoices;

    if (!rackEffects.empty())
    {
        menu.addSeparator();
        menu.addSectionHeader("Active Effects Rack Modules");
        int nextId = 2000;
        for (int fxIdx = 0; fxIdx < static_cast<int>(rackEffects.size()); ++fxIdx)
        {
            const auto& fx = rackEffects[static_cast<size_t>(fxIdx)];
            if (!fx) continue;

            juce::PopupMenu fxSub;
            for (const auto& p : fx->getParameterInfos())
            {
                int itemId = nextId++;
                fxSub.addItem(itemId, p.name + (p.suffix.isNotEmpty() ? " (" + p.suffix.trim() + ")" : ""));
                existingRackChoices.push_back({ fx->getId(), static_cast<int>(fx->getType()), fx->getName(), p });
            }
            menu.addSubMenu("Rack #" + juce::String(fxIdx + 1) + ": " + fx->getName(), fxSub);
        }
    }

    // Build "+ Add / Bind Effect Parameter..." submenus for all 22 Rack Effects with EVERY parameter selectable!
    struct NewEffectParamChoice
    {
        PerformanceEffectType type;
        juce::String effectLabel;
        EffectParamInfo param;
    };
    std::vector<NewEffectParamChoice> newFxChoices;

    menu.addSeparator();
    menu.addSectionHeader("Add / Bind Effect & Choose Parameter");
    juce::PopupMenu addFxRoot;

    const PerformanceEffectType allTypes[] = {
        PerformanceEffectType::Filter,
        PerformanceEffectType::Reverb,
        PerformanceEffectType::ShimmerReverb,
        PerformanceEffectType::Delay,
        PerformanceEffectType::Chorus,
        PerformanceEffectType::Phaser,
        PerformanceEffectType::Flanger,
        PerformanceEffectType::Distortion,
        PerformanceEffectType::AmpCabinet,
        PerformanceEffectType::Bitcrusher,
        PerformanceEffectType::ParametricEQ,
        PerformanceEffectType::Compressor,
        PerformanceEffectType::TransientShaper,
        PerformanceEffectType::StereoImager,
        PerformanceEffectType::AutoWah,
        PerformanceEffectType::PitchShifter,
        PerformanceEffectType::Tremolo,
        PerformanceEffectType::RingModulator,
        PerformanceEffectType::Granulator,
        PerformanceEffectType::TapeFlutter,
        PerformanceEffectType::ADSREnvelope,
        PerformanceEffectType::ScriptDSP
    };

    int nextNewId = 5000;
    for (auto type : allTypes)
    {
        auto proto = PerformanceRackDSP::createEffect(type);
        if (!proto) continue;

        juce::PopupMenu paramSub;
        const juce::String fxTitle = effectTypeDisplayName(type);
        for (const auto& p : proto->getParameterInfos())
        {
            const int id = nextNewId++;
            InstrumentMacroTarget probe;
            probe.targetKind = 1;
            probe.effectType = static_cast<int>(type);
            probe.paramId = p.id;
            const juce::String dsBadge = isTargetExportableToDecentSampler(probe) ? "  [DS]" : "";
            paramSub.addItem(id, p.name + dsBadge);
            newFxChoices.push_back({ type, fxTitle, p });
        }
        addFxRoot.addSubMenu(fxTitle, paramSub);
    }
    menu.addSubMenu("+ Add Effect & Bind Parameter...", addFxRoot);

    juce::Component::SafePointer<InstrumentViewComponent> safeThis(this);
    auto opts = juce::PopupMenu::Options();
    if (anchorComp != nullptr)
        opts = opts.withTargetComponent(anchorComp);
    else
        opts = opts.withMousePosition();

    menu.showMenuAsync(opts, [safeThis, replaceTargetIndex, existingRackChoices, newFxChoices](int result) {
        if (safeThis == nullptr || result <= 0)
            return;
        if (safeThis->selectedKnobIndex < 0 || safeThis->selectedKnobIndex >= static_cast<int>(safeThis->panelState.knobs.size()))
            return;

        auto& k = safeThis->panelState.knobs[static_cast<size_t>(safeThis->selectedKnobIndex)];
        InstrumentMacroTarget target;
        if (replaceTargetIndex >= 0 && replaceTargetIndex < static_cast<int>(k.targets.size()))
        {
            target.minRange = k.targets[static_cast<size_t>(replaceTargetIndex)].minRange;
            target.maxRange = k.targets[static_cast<size_t>(replaceTargetIndex)].maxRange;
            target.inverted = k.targets[static_cast<size_t>(replaceTargetIndex)].inverted;
        }

        juce::String suggestedLabel;

        if (result >= 1001 && result <= 1008)
        {
            target.targetKind = 0;
            switch (result)
            {
                case 1001: target.paramId = "masterGain";     target.displayName = "Sampler: Master Volume"; suggestedLabel = "Volume"; break;
                case 1002: target.paramId = "attackMs";       target.displayName = "Sampler: Attack";        suggestedLabel = "Attack"; break;
                case 1003: target.paramId = "decayMs";        target.displayName = "Sampler: Decay";         suggestedLabel = "Decay"; break;
                case 1004: target.paramId = "sustain";        target.displayName = "Sampler: Sustain";       suggestedLabel = "Sustain"; break;
                case 1005: target.paramId = "releaseMs";      target.displayName = "Sampler: Release";       suggestedLabel = "Release"; break;
                case 1006: target.paramId = "globalTuning";   target.displayName = "Sampler: Global Tune";   suggestedLabel = "Tune"; break;
                case 1007: target.paramId = "velSensitivity"; target.displayName = "Sampler: Vel Sens";      suggestedLabel = "Velocity"; break;
                case 1008: target.paramId = "samplerReverb";  target.displayName = "Sampler: Reverb";        suggestedLabel = "Reverb"; break;
                default: break;
            }
        }
        else if (result >= 2000 && result < 2000 + static_cast<int>(existingRackChoices.size()))
        {
            const auto& choice = existingRackChoices[static_cast<size_t>(result - 2000)];
            target.targetKind = 1;
            target.effectId = choice.effectId;
            target.effectType = choice.effectType;
            target.paramId = choice.param.id;
            target.displayName = choice.effectName + ": " + choice.param.name;
            suggestedLabel = (choice.param.name.equalsIgnoreCase("Mix")) ? choice.effectName : choice.param.name;
        }
        else if (result >= 5000 && result < 5000 + static_cast<int>(newFxChoices.size()))
        {
            const auto& choice = newFxChoices[static_cast<size_t>(result - 5000)];
            auto fx = safeThis->ensureRackEffectOfType(choice.type);
            if (!fx) return;

            target.targetKind = 1;
            target.effectId = fx->getId();
            target.effectType = static_cast<int>(choice.type);
            target.paramId = choice.param.id;
            target.displayName = choice.effectLabel + ": " + choice.param.name;
            suggestedLabel = (choice.param.name.equalsIgnoreCase("Mix")) ? choice.effectLabel : choice.param.name;
        }
        else
        {
            return;
        }

        // Auto-label generic "Knob N" / "Macro N" when assigning its first binding
        if ((k.label.startsWithIgnoreCase("Knob ") || k.label.startsWithIgnoreCase("Macro")) && suggestedLabel.isNotEmpty())
        {
            k.label = suggestedLabel;
            safeThis->knobNameEditor.setText(k.label, juce::dontSendNotification);
        }

        if (replaceTargetIndex >= 0 && replaceTargetIndex < static_cast<int>(k.targets.size()))
            k.targets[static_cast<size_t>(replaceTargetIndex)] = target;
        else
            k.targets.push_back(target);

        safeThis->panelState.initialized = true;
        safeThis->knobWidgets[safeThis->selectedKnobIndex]->setState(k);
        safeThis->applyKnobMacros(k);
        safeThis->rebuildMacroRows();
        if (safeThis->onStateChanged)
            safeThis->onStateChanged();
    });
}

void InstrumentViewComponent::syncKnobsFromBackend()
{
    for (auto* kw : knobWidgets)
    {
        if (kw != nullptr && kw->isInteracting())
            return;
    }

    auto rackEffects = audioEngine.getPerformanceRack().getEffectsSnapshot();
    if (rackEffects.empty())
        return;

    for (size_t i = 0; i < panelState.knobs.size() && i < static_cast<size_t>(knobWidgets.size()); ++i)
    {
        auto& k = panelState.knobs[i];
        if (k.targets.empty())
            continue;

        // Read primary Rack Effect binding back onto the front-end knob!
        const auto& t = k.targets[0];
        if (t.targetKind != 1)
            continue;

        const float spanRange = t.maxRange - t.minRange;
        if (std::abs(spanRange) < 0.02f)
            continue;

        std::shared_ptr<RackEffectBase> targetFx;
        for (const auto& fx : rackEffects)
        {
            if (fx && t.effectId.isNotEmpty() && fx->getId() == t.effectId)
            {
                targetFx = fx;
                break;
            }
        }
        if (targetFx == nullptr)
        {
            for (const auto& fx : rackEffects)
            {
                if (fx && static_cast<int>(fx->getType()) == t.effectType)
                {
                    targetFx = fx;
                    break;
                }
            }
        }
        if (targetFx == nullptr)
            continue;

        for (const auto& pInfo : targetFx->getParameterInfos())
        {
            if (pInfo.id == t.paramId)
            {
                const float pSpan = pInfo.maxValue - pInfo.minValue;
                if (std::abs(pSpan) < 1e-5f)
                    break;
                const float actual = targetFx->getParameter(pInfo.id);
                const float mappedNorm = juce::jlimit(0.0f, 1.0f, (actual - pInfo.minValue) / pSpan);
                float effectiveV = juce::jlimit(0.0f, 1.0f, (mappedNorm - t.minRange) / spanRange);
                float reverseKnobVal = t.inverted ? (1.0f - effectiveV) : effectiveV;

                if (std::abs(reverseKnobVal - k.value) > 0.008f)
                {
                    k.value = reverseKnobVal;
                    knobWidgets[static_cast<int>(i)]->setState(k);
                    if (static_cast<int>(i) == selectedKnobIndex && !knobDefaultSlider.isMouseButtonDown())
                        knobDefaultSlider.setValue(k.value * 100.0, juce::dontSendNotification);
                }
                break;
            }
        }
    }
}

void InstrumentViewComponent::chooseKnobFilmstripImage()
{
    if (selectedKnobIndex < 0 || selectedKnobIndex >= static_cast<int>(panelState.knobs.size()))
        return;

    const auto& curK = panelState.knobs[static_cast<size_t>(selectedKnobIndex)];
    if (curK.filmstripImagePath.isNotEmpty())
    {
        juce::PopupMenu m;
        m.addItem(1, "Load New Filmstrip Sprite Sheet...");
        m.addItem(2, curK.filmstripHorizontal ? "Orientation: Horizontal (Switch to Vertical)" : "Orientation: Vertical (Switch to Horizontal)");
        m.addSeparator();
        m.addItem(3, "Clear Custom Filmstrip");

        juce::Component::SafePointer<InstrumentViewComponent> safeThis(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&loadFilmstripButton),
                        [safeThis](int res) {
            if (safeThis == nullptr || res <= 0) return;
            if (safeThis->selectedKnobIndex < 0 || safeThis->selectedKnobIndex >= static_cast<int>(safeThis->panelState.knobs.size()))
                return;
            auto& k = safeThis->panelState.knobs[static_cast<size_t>(safeThis->selectedKnobIndex)];
            if (res == 2)
            {
                k.filmstripHorizontal = !k.filmstripHorizontal;
                safeThis->panelState.initialized = true;
                safeThis->knobWidgets[safeThis->selectedKnobIndex]->setState(k);
                if (safeThis->onStateChanged) safeThis->onStateChanged();
                return;
            }
            if (res == 3)
            {
                k.filmstripImagePath.clear();
                k.filmstripNumFrames = 0;
                k.controlType = 0;
                k.style = 0;
                safeThis->panelState.initialized = true;
                safeThis->knobWidgets[safeThis->selectedKnobIndex]->setState(k);
                safeThis->syncInspectorFromSelectedKnob();
                if (safeThis->onStateChanged) safeThis->onStateChanged();
                return;
            }
            // Fall through to file chooser for res == 1
            k.filmstripImagePath.clear();
            safeThis->chooseKnobFilmstripImage();
        });
        return;
    }

    auto chooser = std::make_shared<juce::FileChooser>(
        "Select Knob Filmstrip Sprite Sheet (Vertical or Horizontal PNG/JPG)",
        juce::File::getSpecialLocation(juce::File::userPicturesDirectory),
        "*.png;*.jpg;*.jpeg",
        true);

    juce::Component::SafePointer<InstrumentViewComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        if (safeThis->selectedKnobIndex < 0 || safeThis->selectedKnobIndex >= static_cast<int>(safeThis->panelState.knobs.size()))
            return;
        auto file = fc.getResult();
        if (file.existsAsFile())
        {
            auto& k = safeThis->panelState.knobs[static_cast<size_t>(safeThis->selectedKnobIndex)];
            k.filmstripImagePath = file.getFullPathName();
            k.filmstripNumFrames = 0; // Auto-detect from image aspect ratio
            juce::Image img = juce::ImageCache::getFromFile(file);
            k.filmstripHorizontal = (img.isValid() && img.getWidth() > img.getHeight() * 2);
            k.controlType = 1;
            k.style = 4;
            safeThis->panelState.initialized = true;
            safeThis->knobWidgets[safeThis->selectedKnobIndex]->setState(k);
            safeThis->syncInspectorFromSelectedKnob();
            if (safeThis->onStateChanged) safeThis->onStateChanged();
        }
    });
}

void InstrumentViewComponent::chooseBackgroundImage()
{
    auto chooser = std::make_shared<juce::FileChooser>(
        "Select Instrument Background Image",
        juce::File::getSpecialLocation(juce::File::userPicturesDirectory),
        "*.png;*.jpg;*.jpeg;*.bmp;*.gif",
        true);

    juce::Component::SafePointer<InstrumentViewComponent> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr)
            return;
        auto file = fc.getResult();
        if (file.existsAsFile())
        {
            safeThis->panelState.backgroundImagePath = file.getFullPathName();
            safeThis->panelState.initialized = true;
            safeThis->loadBackgroundImageFromPath(safeThis->panelState.backgroundImagePath);
            safeThis->updateToolbarVisibility();
            safeThis->resized();
            safeThis->repaint();
            if (safeThis->onStateChanged)
                safeThis->onStateChanged();
        }
    });
}

void InstrumentViewComponent::clearBackgroundImage()
{
    panelState.backgroundImagePath.clear();
    panelState.initialized = true;
    bgImage = juce::Image();
    updateToolbarVisibility();
    resized();
    repaint();
    if (onStateChanged)
        onStateChanged();
}

void InstrumentViewComponent::loadBackgroundImageFromPath(const juce::String& path)
{
    bgImage = juce::Image();
    if (path.isNotEmpty())
    {
        juce::File f(path);
        if (f.existsAsFile())
            bgImage = juce::ImageFileFormat::loadFrom(f);
    }
}

} // namespace openwav
