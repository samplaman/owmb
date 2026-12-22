#include "RecallPadsComponent.h"
#include "OpenWavLookAndFeel.h"
#include "ToastOverlay.h"

#include <algorithm>
#include <cmath>

namespace openwav
{

// ─────────────────────────────────────────────────────────────────────────────
//  RecallPadsComponent::PadsGrid
// ─────────────────────────────────────────────────────────────────────────────
RecallPadsComponent::PadsGrid::PadsGrid(RecallPadsComponent& ownerRef)
    : owner(ownerRef)
{
}

juce::Rectangle<float> RecallPadsComponent::PadsGrid::getPadBounds(int index) const
{
    constexpr float kPadWidth = 116.0f;
    constexpr float kPadGap = 8.0f;
    const float h = std::max(44.0f, static_cast<float>(getHeight()) - 6.0f);
    const float x = 4.0f + static_cast<float>(index) * (kPadWidth + kPadGap);
    return juce::Rectangle<float>(x, 3.0f, kPadWidth, h);
}

int RecallPadsComponent::PadsGrid::getPadIndexAt(juce::Point<float> pos) const
{
    for (int i = 0; i < kNumPads; ++i)
        if (getPadBounds(i).contains(pos))
            return i;
    return -1;
}

void RecallPadsComponent::PadsGrid::updateSize(int /*viewportWidth*/, int viewportHeight)
{
    constexpr int kPadWidth = 116;
    constexpr int kPadGap = 8;
    const int totalW = 8 + kNumPads * kPadWidth + (kNumPads - 1) * kPadGap;
    setSize(totalW, std::max(52, viewportHeight));
}

void RecallPadsComponent::PadsGrid::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark);

    for (int i = 0; i < kNumPads; ++i)
    {
        const auto& slot = owner.pads[static_cast<size_t>(i)];
        const auto rect = getPadBounds(i);
        const bool isHovered = (owner.hoveredPad == i);
        const bool isActive = (owner.activePad == i);
        const bool isDragTarget = (owner.dragOverPad == i);
        const bool filled = slot.hasAudio();

        // Subtle outer glow on active or drag-target pad
        if (isDragTarget || (isActive && filled))
        {
            g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(isDragTarget ? 0.22f : 0.14f));
            g.fillRoundedRectangle(rect.expanded(1.5f), 7.5f);
        }

        // Hardware-style subtle vertical gradient fill
        juce::Colour topCol = filled ? OpenWavLookAndFeel::bgHeader.brighter(0.06f)
                                     : OpenWavLookAndFeel::bgDark.brighter(0.04f);
        juce::Colour botCol = filled ? OpenWavLookAndFeel::bgHeader.darker(0.18f)
                                     : OpenWavLookAndFeel::bgDark.darker(0.10f);
        if (isDragTarget)
        {
            topCol = OpenWavLookAndFeel::accentCyan.withAlpha(0.28f);
            botCol = OpenWavLookAndFeel::accentCyan.withAlpha(0.12f);
        }
        else if (isActive && filled)
        {
            topCol = topCol.interpolatedWith(OpenWavLookAndFeel::accentCyan, 0.22f);
            botCol = botCol.interpolatedWith(OpenWavLookAndFeel::accentCyan, 0.08f);
        }
        else if (isHovered)
        {
            topCol = topCol.brighter(0.09f);
            botCol = botCol.brighter(0.05f);
        }

        juce::ColourGradient grad(topCol, rect.getX(), rect.getY(),
                                  botCol, rect.getX(), rect.getBottom(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(rect, 6.0f);

        // Top inner specular highlight on filled pads
        if (filled)
        {
            g.setColour(juce::Colours::white.withAlpha(isHovered ? 0.12f : 0.07f));
            g.drawHorizontalLine(static_cast<int>(rect.getY() + 1.0f),
                                 rect.getX() + 6.0f, rect.getRight() - 6.0f);
        }

        // Border
        if (isDragTarget)
        {
            g.setColour(OpenWavLookAndFeel::accentCyan);
            g.drawRoundedRectangle(rect.reduced(0.5f), 6.0f, 1.8f);
        }
        else if (isActive && filled)
        {
            g.setColour(OpenWavLookAndFeel::accentCyan);
            g.drawRoundedRectangle(rect.reduced(0.5f), 6.0f, 1.5f);
        }
        else if (filled)
        {
            g.setColour(isHovered ? OpenWavLookAndFeel::accentCyan.withAlpha(0.8f)
                                  : OpenWavLookAndFeel::borderColour.brighter(0.2f));
            g.drawRoundedRectangle(rect.reduced(0.5f), 6.0f, 1.0f);
        }
        else
        {
            juce::Path p;
            p.addRoundedRectangle(rect.reduced(0.75f), 6.0f);
            float dashes[2] = { 4.0f, 3.0f };
            juce::Path dashed;
            juce::PathStrokeType(1.0f).createDashedStroke(dashed, p, dashes, 2);
            g.setColour(isHovered ? OpenWavLookAndFeel::accentCyan.withAlpha(0.65f)
                                  : OpenWavLookAndFeel::borderColour.withAlpha(0.65f));
            g.fillPath(dashed);
        }

        // Top-left pad number pill (01..16)
        auto badge = juce::Rectangle<float>(rect.getX() + 5.0f, rect.getY() + 4.0f, 18.0f, 12.0f);
        g.setColour((filled && isActive) ? OpenWavLookAndFeel::accentCyan
                                         : (filled ? OpenWavLookAndFeel::accentCyan.withAlpha(0.18f)
                                                   : OpenWavLookAndFeel::bgHeader.withAlpha(0.55f)));
        g.fillRoundedRectangle(badge, 3.0f);
        g.setFont(OpenWavLookAndFeel::getMonoFont(8.0f, true));
        g.setColour((filled && isActive) ? OpenWavLookAndFeel::bgDark
                                         : (filled ? OpenWavLookAndFeel::accentCyan
                                                   : OpenWavLookAndFeel::textSecondary.withAlpha(0.55f)));
        g.drawText(juce::String(i + 1).paddedLeft('0', 2), badge.toNearestInt(),
                   juce::Justification::centred, false);

        if (filled)
        {
            // Top-right duration readout
            if (slot.durationSecs > 0.0)
            {
                const juce::String durTxt = (slot.durationSecs >= 10.0)
                                                ? (juce::String(slot.durationSecs, 1) + "s")
                                                : (juce::String(slot.durationSecs, 2) + "s");
                g.setFont(OpenWavLookAndFeel::getMonoFont(8.0f, false));
                g.setColour(OpenWavLookAndFeel::textSecondary.withAlpha(0.82f));
                g.drawText(durTxt,
                           juce::Rectangle<float>(rect.getRight() - 42.0f, rect.getY() + 4.0f, 36.0f, 12.0f).toNearestInt(),
                           juce::Justification::centredRight, false);
            }

            // Recessed waveform well
            const auto waveRect = juce::Rectangle<float>(rect.getX() + 5.0f, rect.getY() + 18.0f,
                                                         rect.getWidth() - 10.0f,
                                                         std::max(12.0f, rect.getHeight() - 35.0f));
            g.setColour(OpenWavLookAndFeel::bgDark.withAlpha(0.55f));
            g.fillRoundedRectangle(waveRect, 3.0f);

            const float midY = waveRect.getCentreY();
            g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.35f));
            g.drawHorizontalLine(static_cast<int>(midY), waveRect.getX() + 2.0f, waveRect.getRight() - 2.0f);

            const size_t n = slot.peaks.size();
            if (n > 0)
            {
                const float innerW = waveRect.getWidth() - 4.0f;
                const float stepX = innerW / static_cast<float>(n);
                const float halfH = waveRect.getHeight() * 0.44f;
                g.setColour(isActive ? OpenWavLookAndFeel::accentCyan
                                     : OpenWavLookAndFeel::accentCyan.withAlpha(isHovered ? 0.9f : 0.72f));
                for (size_t k = 0; k < n; ++k)
                {
                    const float barH = std::max(1.5f, slot.peaks[k] * halfH * 2.0f);
                    const float bx = waveRect.getX() + 2.0f + static_cast<float>(k) * stepX;
                    const float bw = std::max(1.0f, stepX - 0.5f);
                    g.fillRoundedRectangle(bx, midY - barH * 0.5f, bw, barH, 0.6f);
                }
            }

            // Translucent bottom caption bar for crisp filename readability
            auto footer = juce::Rectangle<float>(rect.getX() + 2.0f, rect.getBottom() - 15.0f,
                                                 rect.getWidth() - 4.0f, 13.0f);
            g.setColour(OpenWavLookAndFeel::bgDark.withAlpha(0.65f));
            g.fillRoundedRectangle(footer, 3.0f);
            g.setFont(OpenWavLookAndFeel::getCaptionFont(9.0f, true));
            g.setColour(OpenWavLookAndFeel::textPrimary.withAlpha(0.95f));
            g.drawText(slot.displayName, footer.reduced(4.0f, 0.0f).toNearestInt(),
                       juce::Justification::centred, true);
        }
        else
        {
            // Minimal centered + circle + subtle label
            const float cx = rect.getCentreX();
            const float cy = rect.getCentreY() - 2.0f;
            const juce::Colour plusCol = (isHovered || isDragTarget)
                                             ? OpenWavLookAndFeel::accentCyan
                                             : OpenWavLookAndFeel::textSecondary.withAlpha(0.38f);
            g.setColour(plusCol.withAlpha(isHovered ? 0.25f : 0.14f));
            g.fillEllipse(cx - 9.0f, cy - 9.0f, 18.0f, 18.0f);
            g.setColour(plusCol);
            g.drawLine(cx - 4.0f, cy, cx + 4.0f, cy, 1.3f);
            g.drawLine(cx, cy - 4.0f, cx, cy + 4.0f, 1.3f);

            g.setFont(OpenWavLookAndFeel::getCaptionFont(8.5f, false));
            g.setColour(OpenWavLookAndFeel::textSecondary.withAlpha(isHovered ? 0.85f : 0.42f));
            g.drawText("Drop sample",
                       juce::Rectangle<float>(rect.getX() + 4.0f, rect.getBottom() - 15.0f,
                                              rect.getWidth() - 8.0f, 12.0f).toNearestInt(),
                       juce::Justification::centred, false);
        }
    }
}

void RecallPadsComponent::PadsGrid::mouseMove(const juce::MouseEvent& e)
{
    const int idx = getPadIndexAt(e.position);
    if (idx != owner.hoveredPad)
    {
        owner.hoveredPad = idx;
        setMouseCursor((idx >= 0 && owner.pads[static_cast<size_t>(idx)].hasAudio())
                           ? juce::MouseCursor::PointingHandCursor
                           : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void RecallPadsComponent::PadsGrid::mouseExit(const juce::MouseEvent&)
{
    if (owner.hoveredPad != -1)
    {
        owner.hoveredPad = -1;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void RecallPadsComponent::PadsGrid::mouseDown(const juce::MouseEvent& e)
{
    const int idx = getPadIndexAt(e.position);
    if (idx < 0)
        return;

    if (e.mods.isPopupMenu())
    {
        owner.showPadContextMenu(idx, e.getScreenPosition());
        return;
    }

    clickedPad = idx;
    dragStartPos = e.position;
    dragInitiated = false;
}

void RecallPadsComponent::PadsGrid::mouseDrag(const juce::MouseEvent& e)
{
    if (clickedPad < 0 || dragInitiated)
        return;

    const auto& slot = owner.pads[static_cast<size_t>(clickedPad)];
    if (!slot.hasAudio())
        return;

    if (e.position.getDistanceFrom(dragStartPos) >= 6.0f)
    {
        dragInitiated = true;
        juce::StringArray files;
        files.add(slot.file.getFullPathName());
        juce::MessageManager::callAsync([files] {
            juce::DragAndDropContainer::performExternalDragDropOfFiles(files, false);
        });
    }
}

void RecallPadsComponent::PadsGrid::mouseUp(const juce::MouseEvent&)
{
    if (clickedPad >= 0 && !dragInitiated)
    {
        const auto& slot = owner.pads[static_cast<size_t>(clickedPad)];
        if (slot.hasAudio())
        {
            owner.activePad = clickedPad;
            // Load and play in main transport; Editor retains its cached target sample and selection
            owner.audioEngine.loadFile(slot.file, true);
            repaint();
        }
    }
    clickedPad = -1;
    dragInitiated = false;
}

void RecallPadsComponent::PadsGrid::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    // Support both trackpad horizontal swipe and normal vertical mouse-wheel scrolling
    const float delta = (std::abs(wheel.deltaX) > std::abs(wheel.deltaY)) ? wheel.deltaX : wheel.deltaY;
    if (std::abs(delta) > 0.0001f)
        owner.scrollPadsBy(static_cast<int>(-delta * 260.0f));
}

// ─────────────────────────────────────────────────────────────────────────────
//  RecallPadsComponent
// ─────────────────────────────────────────────────────────────────────────────
RecallPadsComponent::RecallPadsComponent(AudioEngine& engine)
    : audioEngine(engine), grid(*this)
{
    scrollLeftBtn.setTooltip("Scroll Recall Pads Left");
    scrollLeftBtn.onClick = [this] { scrollPadsBy(-248); };
    addAndMakeVisible(scrollLeftBtn);

    scrollRightBtn.setTooltip("Scroll Recall Pads Right");
    scrollRightBtn.onClick = [this] { scrollPadsBy(248); };
    addAndMakeVisible(scrollRightBtn);

    viewport.setScrollBarsShown(false, true, false, false);
    viewport.setViewedComponent(&grid, false);
    addAndMakeVisible(viewport);

    loadFromDisk();
}

void RecallPadsComponent::lookAndFeelChanged()
{
    repaint();
    grid.repaint();
}

void RecallPadsComponent::scrollPadsBy(int deltaX)
{
    const int maxScroll = std::max(0, grid.getWidth() - viewport.getMaximumVisibleWidth());
    const int newX = juce::jlimit(0, maxScroll, viewport.getViewPositionX() + deltaX);
    viewport.setViewPosition(newX, 0);
    updateScrollButtons();
}

void RecallPadsComponent::updateScrollButtons()
{
    const int curX = viewport.getViewPositionX();
    const int maxScroll = std::max(0, grid.getWidth() - viewport.getMaximumVisibleWidth());
    scrollLeftBtn.setEnabled(curX > 0);
    scrollRightBtn.setEnabled(curX < maxScroll);
}

void RecallPadsComponent::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark);

    // Subtle top border separating Recall Pads from the main transport bar
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));

    // Left vertical label strip ("RECALL PADS")
    auto labelArea = juce::Rectangle<float>(8.0f, 0.0f, 44.0f, static_cast<float>(getHeight()));
    g.setFont(OpenWavLookAndFeel::getSectionHeaderFont(9.0f));
    g.setColour(OpenWavLookAndFeel::textSecondary.withAlpha(0.78f));
    g.drawFittedText("RECALL\nPADS", labelArea.toNearestInt(), juce::Justification::centred, 2);
}

void RecallPadsComponent::resized()
{
    auto area = getLocalBounds();
    area.removeFromTop(1);
    area.removeFromLeft(56);
    area.reduce(4, 2);

    scrollLeftBtn.setBounds(area.removeFromLeft(22).withSizeKeepingCentre(22, 42));
    area.removeFromLeft(4);
    scrollRightBtn.setBounds(area.removeFromRight(22).withSizeKeepingCentre(22, 42));
    area.removeFromRight(4);

    viewport.setBounds(area);

    const int vpH = std::max(52, area.getHeight() - viewport.getScrollBarThickness());
    grid.updateSize(area.getWidth(), vpH);
    updateScrollButtons();
}

bool RecallPadsComponent::isSupportedAudioFile(const juce::File& f)
{
    if (!f.existsAsFile())
        return false;
    return f.hasFileExtension("wav;aif;aiff;aifc;flac;mp3;ogg;m4a;caf;aac;wma");
}

juce::File RecallPadsComponent::getStorageFile()
{
    const auto dir = juce::File::getSpecialLocation(juce::File::userMusicDirectory)
                         .getChildFile("OWMB");
    dir.createDirectory();
    return dir.getChildFile("recall_pads.json");
}

int RecallPadsComponent::padIndexFromParentPos(int x, int y) const
{
    const auto ptInGrid = grid.getLocalPoint(this, juce::Point<int>(x, y)).toFloat();
    return grid.getPadIndexAt(ptInGrid);
}

bool RecallPadsComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& path : files)
        if (isSupportedAudioFile(juce::File(path)))
            return true;
    return false;
}

void RecallPadsComponent::fileDragMove(const juce::StringArray& /*files*/, int x, int y)
{
    const int idx = padIndexFromParentPos(x, y);
    if (idx != dragOverPad)
    {
        dragOverPad = idx;
        grid.repaint();
    }
}

void RecallPadsComponent::fileDragExit(const juce::StringArray&)
{
    if (dragOverPad != -1)
    {
        dragOverPad = -1;
        grid.repaint();
    }
}

void RecallPadsComponent::filesDropped(const juce::StringArray& files, int x, int y)
{
    const int directTarget = padIndexFromParentPos(x, y);
    dragOverPad = -1;

    int assigned = 0;
    bool skippedFull = false;

    if (directTarget >= 0)
    {
        // Explicit drop directly onto a specific pad replaces that pad;
        // any additional dropped files only fill subsequent EMPTY pads.
        int idx = directTarget;
        for (int fi = 0; fi < files.size(); ++fi)
        {
            const juce::File f(files[fi]);
            if (!isSupportedAudioFile(f))
                continue;

            if (fi == 0)
            {
                assignFileToPad(idx, f, false);
                ++assigned;
                ++idx;
            }
            else
            {
                while (idx < kNumPads && pads[static_cast<size_t>(idx)].hasAudio())
                    ++idx;
                if (idx >= kNumPads)
                {
                    skippedFull = true;
                    break;
                }
                assignFileToPad(idx++, f, false);
                ++assigned;
            }
        }
    }
    else
    {
        // Drop onto strip background only fills empty pads — never overwrites filled pads.
        int idx = 0;
        for (const auto& path : files)
        {
            const juce::File f(path);
            if (!isSupportedAudioFile(f))
                continue;
            while (idx < kNumPads && pads[static_cast<size_t>(idx)].hasAudio())
                ++idx;
            if (idx >= kNumPads)
            {
                skippedFull = true;
                break;
            }
            assignFileToPad(idx++, f, false);
            ++assigned;
        }
    }

    if (assigned > 0)
    {
        saveToDisk();
        ToastOverlay::show("Stored " + juce::String(assigned) + " sample(s) in Recall Pads"
                           + (skippedFull ? " (some skipped - all pads full)" : ""));
    }
    else if (skippedFull)
    {
        ToastOverlay::show("All Recall Pads are full - clear a pad or drop directly onto one to replace", true);
    }
    grid.repaint();
}

bool RecallPadsComponent::isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& details)
{
    const juce::File f(details.description.toString());
    return isSupportedAudioFile(f);
}

void RecallPadsComponent::itemDragMove(const juce::DragAndDropTarget::SourceDetails& details)
{
    const int idx = padIndexFromParentPos(details.localPosition.x, details.localPosition.y);
    if (idx != dragOverPad)
    {
        dragOverPad = idx;
        grid.repaint();
    }
}

void RecallPadsComponent::itemDragExit(const juce::DragAndDropTarget::SourceDetails&)
{
    if (dragOverPad != -1)
    {
        dragOverPad = -1;
        grid.repaint();
    }
}

void RecallPadsComponent::itemDropped(const juce::DragAndDropTarget::SourceDetails& details)
{
    const juce::File f(details.description.toString());
    int idx = padIndexFromParentPos(details.localPosition.x, details.localPosition.y);
    dragOverPad = -1;

    if (!isSupportedAudioFile(f))
    {
        grid.repaint();
        return;
    }

    if (idx < 0)
    {
        for (int i = 0; i < kNumPads; ++i)
            if (!pads[static_cast<size_t>(i)].hasAudio()) { idx = i; break; }
        if (idx < 0)
        {
            ToastOverlay::show("All Recall Pads are full - clear a pad or drop directly onto one to replace", true);
            grid.repaint();
            return;
        }
    }
    if (idx >= 0 && idx < kNumPads)
    {
        assignFileToPad(idx, f, true);
        ToastOverlay::show("Stored " + f.getFileNameWithoutExtension()
                           + " on Pad " + juce::String(idx + 1).paddedLeft('0', 2));
    }
    grid.repaint();
}

void RecallPadsComponent::assignFileToPad(int padIndex, const juce::File& file, bool save)
{
    if (padIndex < 0 || padIndex >= kNumPads || !file.existsAsFile())
        return;

    auto& slot = pads[static_cast<size_t>(padIndex)];
    slot.file = file;
    slot.displayName = file.getFileNameWithoutExtension();
    computePeaks(slot);

    if (save)
        saveToDisk();
    grid.repaint();
}

void RecallPadsComponent::clearPad(int padIndex, bool save)
{
    if (padIndex < 0 || padIndex >= kNumPads)
        return;

    pads[static_cast<size_t>(padIndex)] = PadSlot {};
    if (activePad == padIndex)
        activePad = -1;
    if (save)
        saveToDisk();
    grid.repaint();
}

void RecallPadsComponent::clearAllPads()
{
    for (auto& slot : pads)
        slot = PadSlot {};
    activePad = -1;
    saveToDisk();
    grid.repaint();
}

void RecallPadsComponent::computePeaks(PadSlot& slot) const
{
    constexpr int kBuckets = 64;
    slot.peaks.assign(kBuckets, 0.0f);
    slot.durationSecs = 0.0;
    if (!slot.file.existsAsFile())
        return;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader { fm.createReaderFor(slot.file) };
    if (!reader || reader->lengthInSamples <= 0)
        return;

    const int64_t total = reader->lengthInSamples;
    if (reader->sampleRate > 0.0)
        slot.durationSecs = static_cast<double>(total) / reader->sampleRate;

    const int64_t bucketLen = std::max<int64_t>(1, total / kBuckets);
    const int numCh = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));

    for (int b = 0; b < kBuckets; ++b)
    {
        const int64_t start = static_cast<int64_t>(b) * bucketLen;
        if (start >= total)
            break;
        const int toRead = static_cast<int>(std::min<int64_t>(std::min<int64_t>(bucketLen, 2048), total - start));
        float minL = 0.0f, maxL = 0.0f, minR = 0.0f, maxR = 0.0f;
        reader->readMaxLevels(start, toRead, minL, maxL, minR, maxR);
        float peak = std::max(std::abs(minL), std::abs(maxL));
        if (numCh > 1)
            peak = std::max({ peak, std::abs(minR), std::abs(maxR) });
        slot.peaks[static_cast<size_t>(b)] = juce::jlimit(0.0f, 1.0f, peak);
    }
}

void RecallPadsComponent::showPadContextMenu(int padIndex, juce::Point<int> screenPos)
{
    if (padIndex < 0 || padIndex >= kNumPads)
        return;

    const auto& slot = pads[static_cast<size_t>(padIndex)];
    const bool filled = slot.hasAudio();
    bool anyFilled = false;
    for (const auto& p : pads)
        if (p.hasAudio()) { anyFilled = true; break; }

    juce::PopupMenu menu;
    menu.addSectionHeader("Recall Pad " + juce::String(padIndex + 1).paddedLeft('0', 2));
    if (filled)
    {
        menu.addItem(1, "Play / Audition");
        menu.addItem(2, "Send to Editor");
        menu.addItem(3, "Send to Sample Map");
        menu.addItem(4, "Reveal in Finder");
        menu.addSeparator();
        menu.addItem(5, "Replace Audio File...");
        menu.addItem(6, "Clear Pad");
    }
    else
    {
        menu.addItem(5, "Load Audio File...");
    }
    if (anyFilled)
    {
        menu.addSeparator();
        menu.addItem(7, "Clear All Pads");
    }

    juce::Component::SafePointer<RecallPadsComponent> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({ screenPos.x, screenPos.y, 1, 1 }),
        [safeThis, padIndex](int result) {
            if (safeThis == nullptr)
                return;
            const auto file = safeThis->pads[static_cast<size_t>(padIndex)].file;
            switch (result)
            {
                case 1:
                    if (file.existsAsFile())
                    {
                        safeThis->activePad = padIndex;
                        // Load and play in main transport; Editor retains its cached target sample and selection
                        safeThis->audioEngine.loadFile(file, true);
                        safeThis->grid.repaint();
                    }
                    break;
                case 2:
                    if (file.existsAsFile() && safeThis->onSendToEditor)
                        safeThis->onSendToEditor(file);
                    break;
                case 3:
                    if (file.existsAsFile() && safeThis->onSendToSampleMap)
                        safeThis->onSendToSampleMap(file);
                    break;
                case 4:
                    if (file.existsAsFile())
                        file.revealToUser();
                    break;
                case 5:
                    safeThis->openFileChooserForPad(padIndex);
                    break;
                case 6:
                    safeThis->clearPad(padIndex, true);
                    break;
                case 7:
                    safeThis->clearAllPads();
                    break;
                default:
                    break;
            }
        });
}

void RecallPadsComponent::openFileChooserForPad(int padIndex)
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Select Audio Sample for Recall Pad",
        juce::File::getSpecialLocation(juce::File::userMusicDirectory),
        "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a");
    juce::Component::SafePointer<RecallPadsComponent> safeThis(this);
    fileChooser->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis, padIndex](const juce::FileChooser& fc) {
            if (safeThis == nullptr)
                return;
            const auto f = fc.getResult();
            if (isSupportedAudioFile(f))
                safeThis->assignFileToPad(padIndex, f, true);
        });
}

void RecallPadsComponent::saveToDisk() const
{
    juce::Array<juce::var> arr;
    for (int i = 0; i < kNumPads; ++i)
        arr.add(pads[static_cast<size_t>(i)].file.existsAsFile()
                    ? juce::var(pads[static_cast<size_t>(i)].file.getFullPathName())
                    : juce::var(""));

    juce::DynamicObject::Ptr root = new juce::DynamicObject();
    root->setProperty("version", 1);
    root->setProperty("pads", arr);
    getStorageFile().replaceWithText(juce::JSON::toString(juce::var(root.get()), false));
}

void RecallPadsComponent::loadFromDisk()
{
    const auto file = getStorageFile();
    if (!file.existsAsFile())
        return;

    const auto parsed = juce::JSON::parse(file);
    auto* root = parsed.getDynamicObject();
    if (root == nullptr)
        return;

    if (auto* arr = root->getProperty("pads").getArray())
    {
        const int count = std::min(kNumPads, arr->size());
        for (int i = 0; i < count; ++i)
        {
            const juce::String path = (*arr)[i].toString();
            if (path.isNotEmpty())
            {
                const juce::File f(path);
                if (f.existsAsFile())
                    assignFileToPad(i, f, false);
            }
        }
    }
}

} // namespace openwav
