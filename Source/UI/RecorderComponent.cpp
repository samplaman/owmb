#include "RecorderComponent.h"
#include "OpenWavLookAndFeel.h"
#include "ToastOverlay.h"
#include "../Audio/LorisResynthesizer.h"

#include <algorithm>
#include <cmath>

namespace openwav
{

namespace
{
void populateMidiNoteBox(juce::ComboBox& box, int selectedMidi)
{
    box.clear(juce::dontSendNotification);
    for (int midi = 24; midi <= 96; ++midi) // C1 .. C7
        box.addItem(LorisResynthesizer::getMidiNoteName(midi), midi + 1);
    box.setSelectedId(juce::jlimit(24, 96, selectedMidi) + 1, juce::dontSendNotification);
}
} // namespace

// ─────────────────────────────────────────────────────────────────────────────
//  LaneRowComponent: One independent DAW recording lane with inline mapping
// ─────────────────────────────────────────────────────────────────────────────
class RecorderComponent::LaneRowComponent : public juce::Component
{
public:
    LaneRowComponent(RecorderComponent& ownerRef, int idx, RecordingLaneData& laneData)
        : owner(ownerRef), laneIndex(idx), data(laneData)
    {
        nameEdit.setText(data.label, juce::dontSendNotification);
        nameEdit.setFont(juce::Font(juce::FontOptions(12.0f).withStyle("Bold")));
        nameEdit.setJustification(juce::Justification::centredLeft);
        nameEdit.setIndents(4, 0);
        nameEdit.onTextChange = [this] { data.label = nameEdit.getText(); };
        addAndMakeVisible(nameEdit);

        armBtn.setClickingTogglesState(false);
        armBtn.setTooltip("Arm this lane for the next recording");
        armBtn.onClick = [this] { owner.armLane(laneIndex); };
        addAndMakeVisible(armBtn);

        playBtn.setTooltip("Audition this lane (respects S/E trim)");
        playBtn.onClick = [this] { owner.playLane(laneIndex); };
        addAndMakeVisible(playBtn);

        muteBtn.setTooltip("Mute/exclude this lane from Map All");
        muteBtn.onClick = [this] {
            data.muted = !data.muted;
            refreshVisualState();
            owner.refreshHeaderStats();
        };
        addAndMakeVisible(muteBtn);

        delBtn.setTooltip("Delete this lane");
        delBtn.onClick = [this] { owner.deleteLane(laneIndex); };
        addAndMakeVisible(delBtn);

        mapBtn.setTooltip("Export and map this lane directly to Sample Map");
        mapBtn.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.18f));
        mapBtn.onClick = [this] { owner.mapSingleLaneToSampleMap(laneIndex); };
        addAndMakeVisible(mapBtn);

        editLaneBtn.setTooltip("Open this lane in Waveform Editor (edits sync back automatically)");
        editLaneBtn.onClick = [this] { owner.sendLaneToEditor(laneIndex); };
        addAndMakeVisible(editLaneBtn);

        dupLaneBtn.setTooltip("Duplicate this lane");
        dupLaneBtn.onClick = [this] { owner.duplicateLane(laneIndex); };
        addAndMakeVisible(dupLaneBtn);

        // Right mapping panel controls
        auto styleLbl = [](juce::Label& l) {
            l.setFont(OpenWavLookAndFeel::getCaptionFont(10.0f, false));
            l.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
            l.setJustificationType(juce::Justification::centredLeft);
        };
        styleLbl(rootLbl); addAndMakeVisible(rootLbl);
        styleLbl(keyLbl);  addAndMakeVisible(keyLbl);
        styleLbl(velLbl);  addAndMakeVisible(velLbl);
        styleLbl(rrLbl);   addAndMakeVisible(rrLbl);

        populateMidiNoteBox(rootBox, data.rootNote);
        rootBox.setTooltip("Root note (embedded as WAV MidiUnityNote)");
        rootBox.onChange = [this] {
            const int prevRoot = data.rootNote;
            data.rootNote = juce::jlimit(24, 96, rootBox.getSelectedId() - 1);
            // If key range was locked to root, move it together cleanly
            if (data.keyLow == prevRoot && data.keyHigh == prevRoot)
            {
                data.keyLow = data.keyHigh = data.rootNote;
                keyLoBox.setSelectedId(data.keyLow + 1, juce::dontSendNotification);
                keyHiBox.setSelectedId(data.keyHigh + 1, juce::dontSendNotification);
            }
        };
        addAndMakeVisible(rootBox);

        autoPitchBtn.setTooltip("Auto-detect pitch of this lane's audio");
        autoPitchBtn.onClick = [this] { owner.detectLanePitch(laneIndex); };
        addAndMakeVisible(autoPitchBtn);

        populateMidiNoteBox(keyLoBox, data.keyLow);
        keyLoBox.onChange = [this] {
            data.keyLow = juce::jlimit(24, 96, keyLoBox.getSelectedId() - 1);
            if (data.keyHigh < data.keyLow)
            {
                data.keyHigh = data.keyLow;
                keyHiBox.setSelectedId(data.keyHigh + 1, juce::dontSendNotification);
            }
        };
        addAndMakeVisible(keyLoBox);

        populateMidiNoteBox(keyHiBox, data.keyHigh);
        keyHiBox.onChange = [this] {
            data.keyHigh = juce::jlimit(24, 96, keyHiBox.getSelectedId() - 1);
            if (data.keyLow > data.keyHigh)
            {
                data.keyLow = data.keyHigh;
                keyLoBox.setSelectedId(data.keyLow + 1, juce::dontSendNotification);
            }
        };
        addAndMakeVisible(keyHiBox);

        velLoBox.setRange(0, 127, 1);
        velLoBox.setValue(data.velLow, juce::dontSendNotification);
        velLoBox.setSliderStyle(juce::Slider::LinearBar);
        velLoBox.setTooltip("Low Velocity (0-127)");
        velLoBox.onValueChange = [this] {
            data.velLow = static_cast<int>(velLoBox.getValue());
            if (data.velHigh < data.velLow)
            {
                data.velHigh = data.velLow;
                velHiBox.setValue(data.velHigh, juce::dontSendNotification);
            }
        };
        addAndMakeVisible(velLoBox);

        velHiBox.setRange(0, 127, 1);
        velHiBox.setValue(data.velHigh, juce::dontSendNotification);
        velHiBox.setSliderStyle(juce::Slider::LinearBar);
        velHiBox.setTooltip("High Velocity (0-127)");
        velHiBox.onValueChange = [this] {
            data.velHigh = static_cast<int>(velHiBox.getValue());
            if (data.velLow > data.velHigh)
            {
                data.velLow = data.velHigh;
                velLoBox.setValue(data.velLow, juce::dontSendNotification);
            }
        };
        addAndMakeVisible(velHiBox);

        for (int rr = 1; rr <= 8; ++rr)
            rrBox.addItem("RR" + juce::String(rr), rr);
        rrBox.setSelectedId(juce::jlimit(1, 8, data.roundRobinIndex), juce::dontSendNotification);
        rrBox.onChange = [this] { data.roundRobinIndex = juce::jlimit(1, 8, rrBox.getSelectedId()); };
        addAndMakeVisible(rrBox);

        refreshVisualState();
    }

    bool needsPlayStateRefresh(bool currentlyPlaying) const { return wasPlaying != currentlyPlaying; }

    void refreshVisualState()
    {
        const bool isArmed = (owner.armedLaneIndex == laneIndex);
        const bool isRecHere = isArmed && owner.audioEngine.isRecording();
        const bool hasAudio = (data.buffer.getNumSamples() > 0);

        armBtn.setButtonText(isRecHere ? "REC" : "ARM");
        armBtn.setColour(juce::TextButton::buttonColourId,
                         isArmed ? OpenWavLookAndFeel::favoriteRed.withAlpha(isRecHere ? 0.85f : 0.30f)
                                 : OpenWavLookAndFeel::bgCard);
        armBtn.setColour(juce::TextButton::textColourOffId,
                         isArmed ? juce::Colours::white : OpenWavLookAndFeel::textSecondary);

        muteBtn.setColour(juce::TextButton::buttonColourId,
                          data.muted ? OpenWavLookAndFeel::favoriteRed.withAlpha(0.75f)
                                     : OpenWavLookAndFeel::bgCard);
        muteBtn.setColour(juce::TextButton::textColourOffId,
                          data.muted ? juce::Colours::white : OpenWavLookAndFeel::textSecondary);

        const bool isLanePlaying = owner.audioEngine.isLanePreviewPlaying(laneIndex);
        wasPlaying = isLanePlaying;
        playBtn.setButtonText(isLanePlaying ? "Stop" : "Play");
        playBtn.setColour(juce::TextButton::buttonColourId,
                          isLanePlaying ? OpenWavLookAndFeel::accentCyan.withAlpha(0.32f)
                                        : OpenWavLookAndFeel::bgCard);
        playBtn.setEnabled(hasAudio);
        mapBtn.setEnabled(hasAudio);
        editLaneBtn.setEnabled(hasAudio);
        dupLaneBtn.setEnabled(hasAudio);
        autoPitchBtn.setEnabled(hasAudio);
        rootBox.setSelectedId(juce::jlimit(24, 96, data.rootNote) + 1, juce::dontSendNotification);
        keyLoBox.setSelectedId(juce::jlimit(24, 96, data.keyLow) + 1, juce::dontSendNotification);
        keyHiBox.setSelectedId(juce::jlimit(24, 96, data.keyHigh) + 1, juce::dontSendNotification);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const bool isArmed = (owner.armedLaneIndex == laneIndex);
        const bool isSelected = (owner.selectedLaneIndex == laneIndex);
        const bool isRecHere = isArmed && owner.audioEngine.isRecording();
        auto b = getLocalBounds().toFloat().reduced(0.5f);

        g.setColour(isSelected ? OpenWavLookAndFeel::bgCard.brighter(0.05f) : OpenWavLookAndFeel::bgHeader);
        g.fillRoundedRectangle(b, 8.0f);

        const auto borderCol = isRecHere ? OpenWavLookAndFeel::favoriteRed
                                         : (isArmed ? OpenWavLookAndFeel::favoriteRed.withAlpha(0.55f)
                                                    : (isSelected ? OpenWavLookAndFeel::accentCyan.withAlpha(0.75f)
                                                                  : OpenWavLookAndFeel::borderColour));
        g.setColour(borderCol);
        g.drawRoundedRectangle(b, 8.0f, (isArmed || isSelected) ? 1.4f : 1.0f);

        // Left vertical state stripe
        g.setColour(isArmed ? OpenWavLookAndFeel::favoriteRed
                            : (isSelected ? OpenWavLookAndFeel::accentCyan
                                          : OpenWavLookAndFeel::borderColour));
        g.fillRoundedRectangle(b.getX() + 1.0f, b.getY() + 6.0f, 3.5f, b.getHeight() - 12.0f, 1.5f);

        // Vertical separators
        g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.65f));
        g.drawVerticalLine(304, b.getY() + 8.0f, b.getBottom() - 8.0f);
        g.drawVerticalLine(getWidth() - 330, b.getY() + 8.0f, b.getBottom() - 8.0f);

        // Waveform well
        g.setColour(OpenWavLookAndFeel::bgDark);
        g.fillRoundedRectangle(waveArea, 5.0f);
        g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.5f));
        g.drawRoundedRectangle(waveArea, 5.0f, 0.8f);

        // Center zero line
        const float midY = waveArea.getCentreY();
        g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.35f));
        g.drawHorizontalLine(static_cast<int>(midY), waveArea.getX() + 2.0f, waveArea.getRight() - 2.0f);

        if (isRecHere)
        {
            const float pulse = 0.55f + 0.45f * std::sin(juce::Time::getMillisecondCounter() * 0.012f);
            g.setColour(OpenWavLookAndFeel::favoriteRed.withAlpha(pulse));
            g.setFont(juce::Font(juce::FontOptions(12.0f).withStyle("Bold")));
            g.drawText("RECORDING LIVE INTO THIS LANE...", waveArea.toNearestInt(), juce::Justification::centred, true);
        }
        else if (data.buffer.getNumSamples() <= 0)
        {
            g.setColour(OpenWavLookAndFeel::textSecondary.withAlpha(0.65f));
            g.setFont(OpenWavLookAndFeel::getCaptionFont(11.0f, false));
            g.drawText(isArmed ? "Armed - press REC to record into this lane" : "Empty lane - click ARM to record here",
                       waveArea.toNearestInt(), juce::Justification::centred, true);
        }
        else
        {
            // Waveform peak bars
            const size_t n = data.peaks.size();
            const float halfH = waveArea.getHeight() * 0.44f;
            const auto waveCol = data.muted ? OpenWavLookAndFeel::textSecondary.withAlpha(0.30f)
                                            : OpenWavLookAndFeel::accentCyan;
            g.setColour(waveCol);
            if (n > 0)
            {
                const float stepX = waveArea.getWidth() / static_cast<float>(n);
                for (size_t i = 0; i < n; ++i)
                {
                    const float h = std::max(1.0f, data.peaks[i] * halfH * 2.0f);
                    const float x = waveArea.getX() + static_cast<float>(i) * stepX;
                    g.fillRect(x, midY - h * 0.5f, std::max(1.0f, stepX - 0.5f), h);
                }
            }

            // Trim shading & draggable S / E handles
            const float sx = waveArea.getX() + static_cast<float>(data.trimStartRatio) * waveArea.getWidth();
            const float ex = waveArea.getX() + static_cast<float>(data.trimEndRatio) * waveArea.getWidth();
            if (data.trimStartRatio > 0.002)
            {
                g.setColour(juce::Colours::black.withAlpha(0.5f));
                g.fillRect(waveArea.getX(), waveArea.getY(), sx - waveArea.getX(), waveArea.getHeight());
            }
            if (data.trimEndRatio < 0.998)
            {
                g.setColour(juce::Colours::black.withAlpha(0.5f));
                g.fillRect(ex, waveArea.getY(), waveArea.getRight() - ex, waveArea.getHeight());
            }

            g.setColour(juce::Colours::orange);
            g.drawLine(sx, waveArea.getY(), sx, waveArea.getBottom(), 2.0f);
            g.drawLine(ex, waveArea.getY(), ex, waveArea.getBottom(), 2.0f);
            g.fillRoundedRectangle(sx - 1.0f, waveArea.getY(), 13.0f, 13.0f, 2.0f);
            g.fillRoundedRectangle(ex - 12.0f, waveArea.getY(), 13.0f, 13.0f, 2.0f);
            g.setColour(juce::Colours::black);
            g.setFont(juce::Font(juce::FontOptions(8.5f).withStyle("Bold")));
            g.drawText("S", sx - 1.0f, waveArea.getY(), 13.0f, 13.0f, juce::Justification::centred, false);
            g.drawText("E", ex - 12.0f, waveArea.getY(), 13.0f, 13.0f, juce::Justification::centred, false);

            // Independent per-lane playhead while this lane is playing
            if (owner.audioEngine.isLanePreviewPlaying(laneIndex))
            {
                const double posR = owner.audioEngine.getLanePreviewPositionRatio(laneIndex);
                const float px = waveArea.getX() + static_cast<float>(posR) * waveArea.getWidth();
                g.setColour(juce::Colours::white.withAlpha(0.92f));
                g.drawLine(px, waveArea.getY(), px, waveArea.getBottom(), 1.8f);
            }

            // Duration badge + optional "Edited" badge
            const double durSec = static_cast<double>(data.buffer.getNumSamples()) / std::max(1.0, data.sampleRate);
            const double selSec = durSec * (data.trimEndRatio - data.trimStartRatio);
            g.setColour(OpenWavLookAndFeel::textSecondary);
            g.setFont(OpenWavLookAndFeel::getMonoFont(9.5f, false));
            g.drawText(juce::String(selSec, 2) + "s",
                       waveArea.reduced(6.0f, 3.0f).toNearestInt(),
                       juce::Justification::bottomRight, false);

            if (data.editedInEditor)
            {
                auto badge = juce::Rectangle<float>(waveArea.getX() + 6.0f, waveArea.getBottom() - 18.0f, 44.0f, 13.0f);
                g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.22f));
                g.fillRoundedRectangle(badge, 3.0f);
                g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.85f));
                g.drawRoundedRectangle(badge, 3.0f, 0.8f);
                g.setFont(juce::Font(juce::FontOptions(8.5f).withStyle("Bold")));
                g.drawText("EDITED", badge.toNearestInt(), juce::Justification::centred, false);
            }
        }
    }

    void resized() override
    {
        // Left header (304px total, 284px inner) - vertically centered
        auto left = getLocalBounds().removeFromLeft(304);
        const int leftTop = (getHeight() - 62) / 2;
        left = left.withTrimmedTop(leftTop).withHeight(62).reduced(10, 0);
        auto topRow = left.removeFromTop(26);
        mapBtn.setBounds(topRow.removeFromRight(48));
        topRow.removeFromRight(4);
        nameEdit.setBounds(topRow);
        left.removeFromTop(8);
        auto btnRow = left.removeFromTop(28);
        armBtn.setBounds(btnRow.removeFromLeft(46));
        btnRow.removeFromLeft(4);
        playBtn.setBounds(btnRow.removeFromLeft(58));
        btnRow.removeFromLeft(4);
        editLaneBtn.setBounds(btnRow.removeFromLeft(56));
        btnRow.removeFromLeft(4);
        dupLaneBtn.setBounds(btnRow.removeFromLeft(42));
        btnRow.removeFromLeft(4);
        muteBtn.setBounds(btnRow.removeFromLeft(28));
        btnRow.removeFromLeft(4);
        delBtn.setBounds(btnRow.removeFromLeft(28));

        // Right Sample Map assignment panel (330px total, 310px inner) - vertically centered
        auto right = getLocalBounds().removeFromRight(330);
        const int rightTop = (getHeight() - 60) / 2;
        right = right.withTrimmedTop(rightTop).withHeight(60).reduced(10, 0);
        auto r1 = right.removeFromTop(26);
        rootLbl.setBounds(r1.removeFromLeft(30));
        rootBox.setBounds(r1.removeFromLeft(76));
        r1.removeFromLeft(6);
        autoPitchBtn.setBounds(r1.removeFromLeft(62));
        r1.removeFromLeft(10);
        rrLbl.setBounds(r1.removeFromLeft(24));
        rrBox.setBounds(r1);

        right.removeFromTop(8);
        auto r2 = right.removeFromTop(26);
        keyLbl.setBounds(r2.removeFromLeft(30));
        keyLoBox.setBounds(r2.removeFromLeft(72));
        r2.removeFromLeft(4);
        keyHiBox.setBounds(r2.removeFromLeft(72));
        r2.removeFromLeft(10);
        velLbl.setBounds(r2.removeFromLeft(24));
        velLoBox.setBounds(r2.removeFromLeft(46));
        r2.removeFromLeft(4);
        velHiBox.setBounds(r2);

        // Center waveform area
        waveArea = juce::Rectangle<float>(314.0f, 10.0f,
                                          std::max(100.0f, static_cast<float>(getWidth() - 314 - 340)),
                                          static_cast<float>(getHeight() - 20));
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        owner.selectedLaneIndex = laneIndex;
        owner.armLane(laneIndex);

        if (data.buffer.getNumSamples() > 0 && waveArea.contains(e.position))
        {
            const float sx = waveArea.getX() + static_cast<float>(data.trimStartRatio) * waveArea.getWidth();
            const float ex = waveArea.getX() + static_cast<float>(data.trimEndRatio) * waveArea.getWidth();
            if (std::abs(e.position.x - sx) <= 8.0f)
                trimDrag = 1;
            else if (std::abs(e.position.x - ex) <= 8.0f)
                trimDrag = 2;
            else
                trimDrag = 0;
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (trimDrag == 0 || waveArea.getWidth() <= 1.0f)
            return;

        const double ratio = juce::jlimit(0.0, 1.0,
            static_cast<double>((e.position.x - waveArea.getX()) / waveArea.getWidth()));
        if (trimDrag == 1)
            data.trimStartRatio = juce::jlimit(0.0, data.trimEndRatio - 0.01, ratio);
        else if (trimDrag == 2)
            data.trimEndRatio = juce::jlimit(data.trimStartRatio + 0.01, 1.0, ratio);
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        trimDrag = 0;
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        if (data.buffer.getNumSamples() > 0 && waveArea.contains(e.position))
        {
            const float sx = waveArea.getX() + static_cast<float>(data.trimStartRatio) * waveArea.getWidth();
            const float ex = waveArea.getX() + static_cast<float>(data.trimEndRatio) * waveArea.getWidth();
            if (std::abs(e.position.x - sx) <= 8.0f || std::abs(e.position.x - ex) <= 8.0f)
            {
                setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
                return;
            }
        }
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }

private:
    RecorderComponent& owner;
    int laneIndex;
    RecordingLaneData& data;

    juce::TextEditor nameEdit;
    juce::TextButton armBtn { "ARM" };
    juce::TextButton playBtn { "Play" };
    juce::TextButton muteBtn { "M" };
    juce::TextButton delBtn { "X" };
    juce::TextButton mapBtn { "Map" };
    juce::TextButton editLaneBtn { "Edit" };
    juce::TextButton dupLaneBtn { "Dup" };

    juce::Label rootLbl { {}, "Root" };
    juce::ComboBox rootBox;
    juce::TextButton autoPitchBtn { "Auto" };
    juce::Label keyLbl { {}, "Keys" };
    juce::ComboBox keyLoBox;
    juce::ComboBox keyHiBox;
    juce::Label velLbl { {}, "Vel" };
    juce::Slider velLoBox;
    juce::Slider velHiBox;
    juce::Label rrLbl { {}, "RR" };
    juce::ComboBox rrBox;

    bool wasPlaying { false };
    juce::Rectangle<float> waveArea;
    int trimDrag { 0 }; // 0=none, 1=start, 2=end
};

// ─────────────────────────────────────────────────────────────────────────────
//  RecorderComponent Implementation
// ─────────────────────────────────────────────────────────────────────────────
RecorderComponent::RecorderComponent(AudioEngine& engine, TagDatabaseManager& db)
    : audioEngine(engine), dbManager(db)
{
    setWantsKeyboardFocus(true);

    // ── Project Bar ──
    projectTitleLabel.setFont(OpenWavLookAndFeel::getBodyFont(11.5f, true));
    projectTitleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
    projectTitleLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(projectTitleLabel);

    newProjectButton.setTooltip("Start a new empty recording project");
    newProjectButton.onClick = [this] { startNewProject(true); };
    addAndMakeVisible(newProjectButton);

    openProjectButton.setTooltip("Open an existing .owmbrec recording project from disk");
    openProjectButton.onClick = [this] { openProjectDialog(); };
    addAndMakeVisible(openProjectButton);

    saveProjectButton.setTooltip("Save current recording project and lane WAVs to disk");
    saveProjectButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.18f));
    saveProjectButton.onClick = [this] { saveProjectDialog(false); };
    addAndMakeVisible(saveProjectButton);

    saveAsProjectButton.setTooltip("Save current recording project to a new location on disk");
    saveAsProjectButton.onClick = [this] { saveProjectDialog(true); };
    addAndMakeVisible(saveAsProjectButton);

    OpenWavLookAndFeel::groupButtons({ &newProjectButton, &openProjectButton, &saveProjectButton, &saveAsProjectButton });
    updateProjectTitleLabel();

    // ── Transport Bar ──
    recordButton.setTooltip("Record into Armed Lane (or auto-create a new lane)");
    recordButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::favoriteRed.withAlpha(0.24f));
    recordButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::favoriteRed);
    recordButton.onClick = [this] { toggleRecording(); };
    addAndMakeVisible(recordButton);

    pauseButton.setTooltip("Pause / Resume Recording");
    pauseButton.setEnabled(false);
    pauseButton.onClick = [this] { togglePauseRecording(); };
    addAndMakeVisible(pauseButton);

    stopButton.setTooltip("Stop Recording & Store in Armed Lane");
    stopButton.setEnabled(false);
    stopButton.onClick = [this] { stopAndCaptureIntoLane(); };
    addAndMakeVisible(stopButton);

    OpenWavLookAndFeel::groupButtons({ &recordButton, &pauseButton, &stopButton });

    timeLabel.setFont(OpenWavLookAndFeel::getMonoFont(18.0f, true));
    timeLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
    timeLabel.setJustificationType(juce::Justification::centredLeft);
    timeLabel.setBorderSize(juce::BorderSize<int>(0));
    timeLabel.setText("00:00.0", juce::dontSendNotification);
    addAndMakeVisible(timeLabel);

    formatInfoLabel.setFont(OpenWavLookAndFeel::getCaptionFont(10.5f, false));
    formatInfoLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    formatInfoLabel.setJustificationType(juce::Justification::centredLeft);
    formatInfoLabel.setBorderSize(juce::BorderSize<int>(0));
    formatInfoLabel.setText("24-bit | Stereo", juce::dontSendNotification);
    addAndMakeVisible(formatInfoLabel);

    monitorButton.setTooltip("Live Input Monitoring");
    monitorButton.onClick = [this] { updateInputState(); };
    addAndMakeVisible(monitorButton);

    waitSignalButton.setTooltip("Threshold Recording: wait for signal above -36 dB");
    addAndMakeVisible(waitSignalButton);

    metronomeButton.setTooltip("Metronome Click");
    addAndMakeVisible(metronomeButton);

    bpmSlider.setRange(60.0, 200.0, 1.0);
    bpmSlider.setValue(120.0, juce::dontSendNotification);
    bpmSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    bpmSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    bpmSlider.onValueChange = [this] {
        bpmLabel.setText(juce::String(juce::roundToInt(bpmSlider.getValue())) + " BPM", juce::dontSendNotification);
    };
    addAndMakeVisible(bpmSlider);

    bpmLabel.setFont(OpenWavLookAndFeel::getMonoFont(11.0f, true));
    bpmLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(bpmLabel);

    countInLabel.setFont(OpenWavLookAndFeel::getCaptionFont(11.0f, false));
    countInLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(countInLabel);

    countInSelector.addItem("Off", 1);
    countInSelector.addItem("1 Bar", 2);
    countInSelector.addItem("3s", 3);
    countInSelector.setSelectedId(1, juce::dontSendNotification);
    countInSelector.setTooltip("Count-in before recording");
    addAndMakeVisible(countInSelector);
    countInLabel.setVisible(false);

    addLaneButton.setTooltip("Add a new empty recording lane (auto-advances root note)");
    addLaneButton.onClick = [this] { addNewLane(); };
    addAndMakeVisible(addLaneButton);

    mapAllButton.setTooltip("Export all unmuted lanes and map them directly onto their assigned keys in Sample Map");
    mapAllButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.24f));
    mapAllButton.setEnabled(false);
    mapAllButton.onClick = [this] { mapAllLanesToSampleMap(); };
    addAndMakeVisible(mapAllButton);

    // ── Input & Global Strip ──
    audioSetupButton.setTooltip("Audio / Microphone Input Settings");
    audioSetupButton.onClick = [this] { if (onOpenAudioSettings) onOpenAudioSettings(); };
    addAndMakeVisible(audioSetupButton);

    channelSelector.addItem("Stereo (1+2)", 1);
    channelSelector.addItem("Mono (L / 1)", 2);
    channelSelector.addItem("Mono (R / 2)", 3);
    channelSelector.setSelectedId(1, juce::dontSendNotification);
    channelSelector.onChange = [this] {
        const int id = channelSelector.getSelectedId();
        if (id == 2)
        {
            audioEngine.setRecordingChannelMode(AudioEngine::RecordingChannelMode::MonoLeft);
            formatInfoLabel.setText("24-bit | Mono L", juce::dontSendNotification);
        }
        else if (id == 3)
        {
            audioEngine.setRecordingChannelMode(AudioEngine::RecordingChannelMode::MonoRight);
            formatInfoLabel.setText("24-bit | Mono R", juce::dontSendNotification);
        }
        else
        {
            audioEngine.setRecordingChannelMode(AudioEngine::RecordingChannelMode::Stereo);
            formatInfoLabel.setText("24-bit | Stereo", juce::dontSendNotification);
        }
    };
    addAndMakeVisible(channelSelector);

    inputGainLabel.setFont(OpenWavLookAndFeel::getMonoFont(11.0f, true));
    inputGainLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(inputGainLabel);

    inputGainSlider.setRange(-24.0, 24.0, 0.5);
    inputGainSlider.setValue(0.0, juce::dontSendNotification);
    inputGainSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    inputGainSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    inputGainSlider.onValueChange = [this] {
        const float db = static_cast<float>(inputGainSlider.getValue());
        audioEngine.setInputGainDb(db);
        inputGainLabel.setText(juce::String(db, 1) + " dB", juce::dontSendNotification);
    };
    addAndMakeVisible(inputGainSlider);

    nameLabel.setFont(OpenWavLookAndFeel::getCaptionFont(11.0f, false));
    nameLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(nameLabel);

    nameEditor.setText("MyInstrument", juce::dontSendNotification);
    nameEditor.setJustification(juce::Justification::centredLeft);
    nameEditor.setIndents(6, 0);
    addAndMakeVisible(nameEditor);

    autoTrimButton.setToggleState(true, juce::dontSendNotification);
    autoTrimButton.setTooltip("Auto-trim silence (-48 dB) on export");
    addAndMakeVisible(autoTrimButton);

    normalizeButton.setToggleState(true, juce::dontSendNotification);
    normalizeButton.setTooltip("Peak normalize to -0.2 dB on export");
    addAndMakeVisible(normalizeButton);

    saveSelectedButton.setTooltip("Save the selected lane to Library");
    saveSelectedButton.onClick = [this] { saveSelectedLaneToLibrary(); };
    saveSelectedButton.setEnabled(false);
    addAndMakeVisible(saveSelectedButton);

    toEditorButton.setTooltip("Save selected lane and open in Waveform Editor");
    toEditorButton.onClick = [this] { sendSelectedLaneToEditor(); };
    toEditorButton.setEnabled(false);
    addAndMakeVisible(toEditorButton);

    clearAllButton.setTooltip("Remove all recording lanes");
    clearAllButton.onClick = [this] {
        if (audioEngine.isRecording())
            audioEngine.stopRecording();
        lanes.clear();
        armedLaneIndex = -1;
        selectedLaneIndex = -1;
        rebuildLaneRows();
        refreshHeaderStats();
        repaint();
    };
    clearAllButton.setEnabled(false);
    addAndMakeVisible(clearAllButton);

    OpenWavLookAndFeel::groupButtons({ &saveSelectedButton, &toEditorButton, &clearAllButton });

    statusLabel.setFont(OpenWavLookAndFeel::getCaptionFont(11.0f, false));
    statusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    statusLabel.setText("Ready - click '+ Lane' or press REC.", juce::dontSendNotification);
    addAndMakeVisible(statusLabel);

    // ── Live Chromatic Tuner ──
    tunerUseRootButton.setTooltip("Assign the live detected tuner note as the selected lane's root note");
    tunerUseRootButton.setEnabled(false);
    tunerUseRootButton.onClick = [this] { applyTunerNoteToSelectedLane(); };
    addAndMakeVisible(tunerUseRootButton);

    // ── Scrollable Multi-Lane Viewport ──
    lanesViewport.setViewedComponent(&lanesContainer, false);
    lanesViewport.setScrollBarsShown(true, true);
    addAndMakeVisible(lanesViewport);

    audioEngine.setInputGainDb(0.0f);
    startTimerHz(30);
}

RecorderComponent::~RecorderComponent()
{
    stopTimer();
    audioEngine.stopAllLanePreviews();
    audioEngine.setInputListeningEnabled(false);
    if (audioEngine.isRecording())
        audioEngine.stopRecording();
    if (lastPreviewTempFile.existsAsFile())
        lastPreviewTempFile.deleteFile();
}

void RecorderComponent::lookAndFeelChanged()
{
    repaint();
}

void RecorderComponent::visibilityChanged()
{
    if (!isVisible())
    {
        isCountingDown = false;
        isArmedWaitSignal = false;
        if (audioEngine.isRecording())
            audioEngine.stopRecording();
        audioEngine.setInputListeningEnabled(false);
        monitorButton.setToggleState(false, juce::dontSendNotification);
    }
    else
    {
        updateInputState();
        syncEditedLanesFromEngine();
        if (!hasPromptedForProject)
        {
            hasPromptedForProject = true;
            juce::MessageManager::callAsync([safeThis = juce::Component::SafePointer<RecorderComponent>(this)] {
                if (safeThis != nullptr && safeThis->isVisible())
                    safeThis->promptNewOrOpenProject();
            });
        }
    }
}

bool RecorderComponent::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)
    {
        if (audioEngine.isRecording())
            stopAndCaptureIntoLane();
        else if (selectedLaneIndex >= 0 && selectedLaneIndex < static_cast<int>(lanes.size()))
            playLane(selectedLaneIndex);
        return true;
    }
    return false;
}

void RecorderComponent::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark);

    // Project Bar Card
    if (!projectCardBounds.isEmpty())
    {
        g.setColour(OpenWavLookAndFeel::bgHeader);
        g.fillRoundedRectangle(projectCardBounds, 8.0f);
        g.setColour(OpenWavLookAndFeel::borderColour);
        g.drawRoundedRectangle(projectCardBounds.reduced(0.5f), 8.0f, 1.0f);
    }

    // Top Transport Card
    if (!transportCardBounds.isEmpty())
    {
        g.setColour(OpenWavLookAndFeel::bgHeader);
        g.fillRoundedRectangle(transportCardBounds, 8.0f);
        g.setColour(OpenWavLookAndFeel::borderColour);
        g.drawRoundedRectangle(transportCardBounds.reduced(0.5f), 8.0f, 1.0f);
    }

    // Input Strip Card
    if (!inputCardBounds.isEmpty())
    {
        g.setColour(OpenWavLookAndFeel::bgHeader);
        g.fillRoundedRectangle(inputCardBounds, 8.0f);
        g.setColour(OpenWavLookAndFeel::borderColour);
        g.drawRoundedRectangle(inputCardBounds.reduced(0.5f), 8.0f, 1.0f);
    }

    // Live stereo input meter inside input card
    if (!meterBounds.isEmpty())
    {
        g.setColour(OpenWavLookAndFeel::bgDark);
        g.fillRoundedRectangle(meterBounds, 4.0f);

        auto drawBar = [&](juce::Rectangle<float> r, float level, bool clip) {
            const float w = r.getWidth() * juce::jlimit(0.0f, 1.0f, level);
            const auto col = clip ? OpenWavLookAndFeel::favoriteRed
                                  : (level > 0.85f ? juce::Colours::orange : OpenWavLookAndFeel::accentCyan);
            g.setColour(col);
            g.fillRoundedRectangle(r.getX(), r.getY(), w, r.getHeight(), 2.0f);
        };

        auto innerM = meterBounds.reduced(3.0f, 3.0f);
        const float halfH = (innerM.getHeight() - 2.0f) * 0.5f;
        drawBar(innerM.removeFromTop(halfH), smoothLeftLevel, clipLeft);
        innerM.removeFromTop(2.0f);
        drawBar(innerM.removeFromTop(halfH), smoothRightLevel, clipRight);
    }

    // Live Chromatic Tuner Strip
    if (!tunerCardBounds.isEmpty())
    {
        g.setColour(OpenWavLookAndFeel::bgHeader);
        g.fillRoundedRectangle(tunerCardBounds, 8.0f);
        g.setColour(OpenWavLookAndFeel::borderColour);
        g.drawRoundedRectangle(tunerCardBounds.reduced(0.5f), 8.0f, 1.0f);

        const float y = tunerCardBounds.getY();
        const float h = tunerCardBounds.getHeight();
        float lx = tunerCardBounds.getX() + 12.0f;

        // "TUNER" label
        g.setFont(OpenWavLookAndFeel::getSectionHeaderFont(10.0f));
        g.setColour(OpenWavLookAndFeel::textSecondary);
        g.drawText("TUNER", juce::Rectangle<float>(lx, y, 44.0f, h).toNearestInt(),
                   juce::Justification::centredLeft, false);
        lx += 48.0f;

        // Tuning color based on cents deviation
        const float absCents = std::abs(tunerSmoothedCents);
        const bool inTune = tunerHasPitch && (absCents <= 5.0f);
        const bool close = tunerHasPitch && (absCents <= 18.0f);
        const juce::Colour tuneCol = !tunerHasPitch
                                         ? OpenWavLookAndFeel::textSecondary.withAlpha(0.55f)
                                         : (inTune ? juce::Colour(0xFF34D399)
                                                   : (close ? juce::Colours::orange : OpenWavLookAndFeel::favoriteRed));

        // Note pill
        const juce::Rectangle<float> notePill(lx, y + 6.0f, 52.0f, h - 12.0f);
        g.setColour(tunerHasPitch ? tuneCol.withAlpha(0.18f) : OpenWavLookAndFeel::bgDark);
        g.fillRoundedRectangle(notePill, 5.0f);
        g.setColour(tunerHasPitch ? tuneCol.withAlpha(0.8f) : OpenWavLookAndFeel::borderColour);
        g.drawRoundedRectangle(notePill, 5.0f, 1.0f);
        g.setFont(OpenWavLookAndFeel::getMonoFont(14.0f, true));
        g.setColour(tunerHasPitch ? tuneCol : OpenWavLookAndFeel::textSecondary.withAlpha(0.6f));
        const juce::String noteTxt = (tunerHasPitch && tunerDetectedMidi >= 12 && tunerDetectedMidi <= 120)
                                         ? LorisResynthesizer::getMidiNoteName(tunerDetectedMidi)
                                         : "--";
        g.drawText(noteTxt, notePill.toNearestInt(), juce::Justification::centred, false);

        // Cents gauge track (-50 .. 0 .. +50)
        if (!tunerGaugeBounds.isEmpty())
        {
            g.setColour(OpenWavLookAndFeel::bgDark);
            g.fillRoundedRectangle(tunerGaugeBounds, 5.0f);
            g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.6f));
            g.drawRoundedRectangle(tunerGaugeBounds, 5.0f, 0.8f);

            const float cx = tunerGaugeBounds.getCentreX();
            const float halfW = tunerGaugeBounds.getWidth() * 0.5f - 8.0f;

            // Tick marks every 10 cents
            for (int c = -50; c <= 50; c += 10)
            {
                const float tx = cx + (static_cast<float>(c) / 50.0f) * halfW;
                const bool isCenter = (c == 0);
                const float tickH = isCenter ? (tunerGaugeBounds.getHeight() - 4.0f) : 7.0f;
                const float ty = isCenter ? (tunerGaugeBounds.getY() + 2.0f) : (tunerGaugeBounds.getCentreY() - tickH * 0.5f);
                g.setColour(isCenter ? (inTune ? tuneCol : OpenWavLookAndFeel::textSecondary.withAlpha(0.9f))
                                     : OpenWavLookAndFeel::textSecondary.withAlpha(0.32f));
                g.fillRect(tx - (isCenter ? 1.0f : 0.5f), ty, isCenter ? 2.0f : 1.0f, tickH);
            }

            // Soft active bar + crisp needle when a pitch is detected
            if (tunerHasPitch)
            {
                const float norm = juce::jlimit(-1.0f, 1.0f, tunerSmoothedCents / 50.0f);
                const float nx = cx + norm * halfW;
                const float barX = std::min(cx, nx);
                const float barW = std::abs(nx - cx);
                if (barW > 1.0f)
                {
                    g.setColour(tuneCol.withAlpha(0.28f));
                    g.fillRoundedRectangle(barX, tunerGaugeBounds.getY() + 4.0f, barW,
                                           tunerGaugeBounds.getHeight() - 8.0f, 2.0f);
                }
                g.setColour(tuneCol);
                g.fillRoundedRectangle(nx - 2.0f, tunerGaugeBounds.getY() + 2.0f, 4.0f,
                                       tunerGaugeBounds.getHeight() - 4.0f, 2.0f);
            }

            // Small b / # labels at ends
            g.setFont(OpenWavLookAndFeel::getCaptionFont(9.5f, false));
            g.setColour(OpenWavLookAndFeel::textSecondary.withAlpha(0.55f));
            g.drawText("-50", tunerGaugeBounds.reduced(4.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, false);
            g.drawText("+50", tunerGaugeBounds.reduced(4.0f, 0.0f).toNearestInt(), juce::Justification::centredRight, false);

            // Cents & Hz numeric readout right after gauge
            const float rx = tunerGaugeBounds.getRight() + 10.0f;
            g.setFont(OpenWavLookAndFeel::getMonoFont(11.0f, true));
            g.setColour(tunerHasPitch ? tuneCol : OpenWavLookAndFeel::textSecondary.withAlpha(0.55f));
            const juce::String centsTxt = tunerHasPitch
                                              ? ((tunerSmoothedCents >= 0.0f ? "+" : "")
                                                 + juce::String(juce::roundToInt(tunerSmoothedCents)) + "c")
                                              : "-- c";
            g.drawText(centsTxt, juce::Rectangle<float>(rx, y, 42.0f, h).toNearestInt(),
                       juce::Justification::centredRight, false);

            g.setFont(OpenWavLookAndFeel::getMonoFont(10.5f, false));
            g.setColour(OpenWavLookAndFeel::textSecondary);
            const juce::String hzTxt = tunerHasPitch
                                           ? (juce::String(tunerDetectedHz, 1) + " Hz")
                                           : "A4=440 Hz";
            g.drawText(hzTxt, juce::Rectangle<float>(rx + 46.0f, y, 68.0f, h).toNearestInt(),
                       juce::Justification::centredRight, false);
        }
    }

    // Main Lanes Card background + empty state when no lanes exist
    if (!lanesCardBounds.isEmpty())
    {
        g.setColour(OpenWavLookAndFeel::bgDark.darker(0.15f));
        g.fillRoundedRectangle(lanesCardBounds, 8.0f);
        g.setColour(OpenWavLookAndFeel::borderColour);
        g.drawRoundedRectangle(lanesCardBounds.reduced(0.5f), 8.0f, 1.0f);

        if (lanes.empty())
        {
            OpenWavLookAndFeel::drawEmptyState(
                g, lanesCardBounds.toNearestInt(),
                "No Recording Lanes Yet",
                "Click '+ Lane' or press REC to capture your first instrument take and map it to any MIDI key.",
                "Each lane keeps its own waveform, S/E trim, Root note, Key range, Velocity range & RR group.");
        }
        else if (!columnHeaderBounds.isEmpty())
        {
            // Align column headers pixel-for-pixel with the lane rows (including horizontal scroll)
            juce::Graphics::ScopedSaveState ss(g);
            g.reduceClipRegion(columnHeaderBounds.toNearestInt());

            const float contentX = columnHeaderBounds.getX() - static_cast<float>(lanesViewport.getViewPositionX());
            const float laneW = static_cast<float>(std::max(900, lanesViewport.getMaximumVisibleWidth()));
            const float y = columnHeaderBounds.getY();
            const float h = columnHeaderBounds.getHeight();

            g.setFont(OpenWavLookAndFeel::getSectionHeaderFont(10.0f));
            g.setColour(OpenWavLookAndFeel::textSecondary.withAlpha(0.85f));
            g.drawText("LANE / CAPTURE",
                       juce::Rectangle<float>(contentX + 10.0f, y, 288.0f, h).toNearestInt(),
                       juce::Justification::centredLeft, false);
            g.drawText("WAVEFORM & TRIM",
                       juce::Rectangle<float>(contentX + 314.0f, y, std::max(80.0f, laneW - 314.0f - 340.0f), h).toNearestInt(),
                       juce::Justification::centredLeft, false);
            g.drawText("SAMPLE MAP ASSIGNMENT",
                       juce::Rectangle<float>(contentX + laneW - 320.0f, y, 310.0f, h).toNearestInt(),
                       juce::Justification::centredLeft, false);
        }
    }
}

void RecorderComponent::resized()
{
    auto area = getLocalBounds().reduced(12);
    const int availInnerW = std::max(200, area.getWidth() - 20);

    // 0. Project Bar (New / Open / Save Project / Save As)
    projectCardBounds = area.removeFromTop(38).toFloat();
    {
        auto projRow = projectCardBounds.toNearestInt().reduced(10, 6);
        saveAsProjectButton.setBounds(projRow.removeFromRight(68));
        saveProjectButton.setBounds(projRow.removeFromRight(94));
        openProjectButton.setBounds(projRow.removeFromRight(58));
        newProjectButton.setBounds(projRow.removeFromRight(54));
        projRow.removeFromRight(10);
        projectTitleLabel.setBounds(projRow);
    }

    area.removeFromTop(6);

    // 1. Transport Bar (responsive: 1 row when wide, 2 clean rows when compact)
    // Note: REC/STOP/PAUSE render with 14px SVG icons + 4px gap + 8px padding in OpenWavLookAndFeel.
    const bool transportCompact = (availInnerW < 990);
    const int transportH = transportCompact ? 86 : 58;
    transportCardBounds = area.removeFromTop(transportH).toFloat();
    auto transport = transportCardBounds.toNearestInt().reduced(10, 9);

    if (!transportCompact)
    {
        // Left cluster: REC|PAUSE|STOP (72 + 80 + 72 = 224px) + time/format
        auto grpRow = transport.withSizeKeepingCentre(transport.getWidth(), 32);
        recordButton.setBounds(grpRow.removeFromLeft(72));
        pauseButton.setBounds(grpRow.removeFromLeft(80));
        stopButton.setBounds(grpRow.removeFromLeft(72));
        grpRow.removeFromLeft(12);

        auto timeCol = transport.withWidth(104).withX(grpRow.getX());
        timeLabel.setBounds(timeCol.removeFromTop(22));
        formatInfoLabel.setBounds(timeCol.removeFromTop(16));
        grpRow.removeFromLeft(104 + 10);

        // Right cluster: reserve BEFORE placing middle controls so nothing ever overlaps
        mapAllButton.setBounds(grpRow.removeFromRight(108));
        grpRow.removeFromRight(6);
        addLaneButton.setBounds(grpRow.removeFromRight(70));
        grpRow.removeFromRight(10);

        // Middle cluster: Monitor / Wait / Click / BPM / Count-in
        monitorButton.setBounds(grpRow.removeFromLeft(74));
        grpRow.removeFromLeft(4);
        waitSignalButton.setBounds(grpRow.removeFromLeft(56));
        grpRow.removeFromLeft(4);
        metronomeButton.setBounds(grpRow.removeFromLeft(56));
        grpRow.removeFromLeft(6);
        bpmSlider.setBounds(grpRow.removeFromLeft(66));
        grpRow.removeFromLeft(4);
        bpmLabel.setBounds(grpRow.removeFromLeft(56));
        grpRow.removeFromLeft(8);
        if (grpRow.getWidth() >= 106)
        {
            countInLabel.setVisible(true);
            countInLabel.setBounds(grpRow.removeFromLeft(40));
            countInSelector.setBounds(grpRow.removeFromLeft(64));
        }
        else
        {
            countInLabel.setVisible(false);
            countInSelector.setBounds(grpRow.removeFromLeft(std::max(54, grpRow.getWidth())));
        }
    }
    else
    {
        auto row1 = transport.removeFromTop(36);
        auto grpRow = row1.withSizeKeepingCentre(row1.getWidth(), 32);
        recordButton.setBounds(grpRow.removeFromLeft(72));
        pauseButton.setBounds(grpRow.removeFromLeft(80));
        stopButton.setBounds(grpRow.removeFromLeft(72));
        grpRow.removeFromLeft(10);

        auto timeCol = row1.withWidth(104).withX(grpRow.getX());
        timeLabel.setBounds(timeCol.removeFromTop(21));
        formatInfoLabel.setBounds(timeCol.removeFromTop(15));

        mapAllButton.setBounds(grpRow.removeFromRight(106));
        grpRow.removeFromRight(6);
        addLaneButton.setBounds(grpRow.removeFromRight(68));

        transport.removeFromTop(6);
        auto row2 = transport.removeFromTop(26);
        monitorButton.setBounds(row2.removeFromLeft(74));
        row2.removeFromLeft(4);
        waitSignalButton.setBounds(row2.removeFromLeft(56));
        row2.removeFromLeft(4);
        metronomeButton.setBounds(row2.removeFromLeft(56));
        row2.removeFromLeft(8);
        bpmSlider.setBounds(row2.removeFromLeft(72));
        row2.removeFromLeft(4);
        bpmLabel.setBounds(row2.removeFromLeft(56));
        row2.removeFromLeft(8);
        if (row2.getWidth() >= 106)
        {
            countInLabel.setVisible(true);
            countInLabel.setBounds(row2.removeFromLeft(40));
            countInSelector.setBounds(row2.removeFromLeft(66));
        }
        else
        {
            countInLabel.setVisible(false);
            countInSelector.setBounds(row2.removeFromLeft(std::min(66, std::max(54, row2.getWidth()))));
        }
    }

    area.removeFromTop(6);

    // 2. Input & Global Strip (responsive: 1 row when wide, 2 clean rows when compact)
    const bool inputCompact = (availInnerW < 930);
    const int inputH = inputCompact ? 78 : 44;
    inputCardBounds = area.removeFromTop(inputH).toFloat();
    auto inputArea = inputCardBounds.toNearestInt().reduced(10, 8);

    if (!inputCompact)
    {
        auto row = inputArea;
        audioSetupButton.setBounds(row.removeFromLeft(54));
        row.removeFromLeft(6);
        channelSelector.setBounds(row.removeFromLeft(102));
        row.removeFromLeft(8);
        inputGainLabel.setBounds(row.removeFromLeft(54));
        inputGainSlider.setBounds(row.removeFromLeft(72));
        row.removeFromLeft(8);
        meterBounds = row.removeFromLeft(90).toFloat().reduced(0.0f, 4.0f);
        row.removeFromLeft(10);

        nameLabel.setBounds(row.removeFromLeft(42));
        nameEditor.setBounds(row.removeFromLeft(116));
        row.removeFromLeft(8);
        autoTrimButton.setBounds(row.removeFromLeft(58));
        row.removeFromLeft(4);
        normalizeButton.setBounds(row.removeFromLeft(60));

        // Right side quick actions (sized for icons + labels)
        clearAllButton.setBounds(row.removeFromRight(56));
        toEditorButton.setBounds(row.removeFromRight(64));
        saveSelectedButton.setBounds(row.removeFromRight(58));
        row.removeFromRight(8);

        statusLabel.setVisible(row.getWidth() >= 96);
        if (statusLabel.isVisible())
            statusLabel.setBounds(row);
    }
    else
    {
        auto r1 = inputArea.removeFromTop(28);
        clearAllButton.setBounds(r1.removeFromRight(56));
        toEditorButton.setBounds(r1.removeFromRight(64));
        saveSelectedButton.setBounds(r1.removeFromRight(58));
        r1.removeFromRight(10);

        audioSetupButton.setBounds(r1.removeFromLeft(54));
        r1.removeFromLeft(6);
        channelSelector.setBounds(r1.removeFromLeft(102));
        r1.removeFromLeft(8);
        inputGainLabel.setBounds(r1.removeFromLeft(52));
        inputGainSlider.setBounds(r1.removeFromLeft(std::min(72, std::max(44, r1.getWidth() - 96))));
        r1.removeFromLeft(8);
        meterBounds = r1.removeFromLeft(std::min(90, std::max(40, r1.getWidth()))).toFloat().reduced(0.0f, 4.0f);

        inputArea.removeFromTop(6);
        auto r2 = inputArea.removeFromTop(28);
        nameLabel.setBounds(r2.removeFromLeft(42));
        nameEditor.setBounds(r2.removeFromLeft(128));
        r2.removeFromLeft(8);
        autoTrimButton.setBounds(r2.removeFromLeft(58));
        r2.removeFromLeft(4);
        normalizeButton.setBounds(r2.removeFromLeft(60));
        r2.removeFromLeft(10);
        statusLabel.setVisible(r2.getWidth() >= 96);
        if (statusLabel.isVisible())
            statusLabel.setBounds(r2);
    }

    area.removeFromTop(6);

    // 2b. Live Chromatic Tuner Strip (38px)
    tunerCardBounds = area.removeFromTop(38).toFloat();
    {
        auto tr = tunerCardBounds.toNearestInt().reduced(10, 6);
        tunerUseRootButton.setBounds(tr.removeFromRight(72));
        // Reserve right numeric readout (cents 42 + gap 4 + Hz 68 + gap 10 = 124px)
        tr.removeFromRight(124);
        // Reserve left "TUNER" (48px) + note pill (52px) + gap (10px) = 110px
        tr.removeFromLeft(110);
        tunerGaugeBounds = (tr.getWidth() >= 80) ? tr.toFloat().reduced(0.0f, 1.0f) : juce::Rectangle<float>();
    }

    area.removeFromTop(6);

    // 3. Full-height scrollable lanes viewport
    lanesCardBounds = area.toFloat();
    const int hdrInset = lanes.empty() ? 8 : 24;
    auto vpBounds = area.withTrimmedTop(hdrInset).reduced(8, 6);
    lanesViewport.setBounds(vpBounds);

    const int laneW = std::max(900, lanesViewport.getMaximumVisibleWidth());
    const int laneH = 92;
    const int laneGap = 8;
    const int totalH = std::max(lanesViewport.getHeight(),
                                static_cast<int>(laneRows.size()) * (laneH + laneGap) + 8);
    lanesContainer.setSize(laneW, totalH);

    // Column header aligns with viewport X and visible width (excluding vertical scrollbar)
    columnHeaderBounds = lanes.empty()
                             ? juce::Rectangle<float>()
                             : juce::Rectangle<float>(static_cast<float>(vpBounds.getX()),
                                                      lanesCardBounds.getY() + 4.0f,
                                                      static_cast<float>(std::max(1, lanesViewport.getMaximumVisibleWidth())),
                                                      18.0f);

    int y = 4;
    for (auto* row : laneRows)
    {
        row->setBounds(0, y, laneW, laneH);
        y += laneH + laneGap;
    }
}

void RecorderComponent::timerCallback()
{
    // Update live stereo input levels
    float l = 0.0f, r = 0.0f;
    audioEngine.getLiveInputLevels(l, r);
    smoothLeftLevel = std::max(l, smoothLeftLevel * 0.85f);
    smoothRightLevel = std::max(r, smoothRightLevel * 0.85f);
    if (l > 0.99f) clipLeft = true;
    if (r > 0.99f) clipRight = true;

    // Wait-for-signal threshold arming (-36 dB)
    if (isArmedWaitSignal && !audioEngine.isRecording())
    {
        if (std::max(l, r) >= juce::Decibels::decibelsToGain(-36.0f))
        {
            isArmedWaitSignal = false;
            audioEngine.startRecording();
            statusLabel.setText("Signal detected - recording!", juce::dontSendNotification);
            refreshHeaderStats();
            for (auto* row : laneRows) row->refreshVisualState();
        }
    }

    // Countdown handling
    if (isCountingDown)
    {
        const uint32_t now = juce::Time::getMillisecondCounter();
        const uint32_t interval = (countInSelector.getSelectedId() == 3)
                                      ? 1000u
                                      : static_cast<uint32_t>(60000.0 / std::max(40.0, bpmSlider.getValue()));
        if (now - lastBeatMs >= interval)
        {
            lastBeatMs = now;
            if (--countdownValue <= 0)
            {
                isCountingDown = false;
                if (waitSignalButton.getToggleState())
                {
                    isArmedWaitSignal = true;
                    statusLabel.setText("Armed - waiting for input signal...", juce::dontSendNotification);
                }
                else
                {
                    audioEngine.startRecording();
                    statusLabel.setText("Recording into lane...", juce::dontSendNotification);
                }
                refreshHeaderStats();
                for (auto* row : laneRows) row->refreshVisualState();
            }
            else
            {
                statusLabel.setText("Count-in: " + juce::String(countdownValue) + "...", juce::dontSendNotification);
            }
        }
    }

    // Update recording clock
    if (audioEngine.isRecording())
    {
        const double secs = audioEngine.getRecordingDurationSeconds();
        const int mins = static_cast<int>(secs) / 60;
        const double rem = secs - mins * 60;
        timeLabel.setText(juce::String(mins).paddedLeft('0', 2) + ":"
                          + juce::String(rem, 1).paddedLeft('0', 4),
                          juce::dontSendNotification);
        if (armedLaneIndex >= 0 && armedLaneIndex < laneRows.size())
            laneRows[armedLaneIndex]->repaint();
    }

    const int scrollX = lanesViewport.getViewPositionX();
    if (scrollX != lastViewportScrollX)
    {
        lastViewportScrollX = scrollX;
        if (!columnHeaderBounds.isEmpty())
            repaint(columnHeaderBounds.toNearestInt().expanded(2));
    }

    // Refresh lanes that are playing OR just finished playing so Play/Stop resets cleanly
    for (int i = 0; i < laneRows.size(); ++i)
    {
        const bool playing = audioEngine.isLanePreviewPlaying(i);
        if (playing || laneRows[i]->needsPlayStateRefresh(playing))
            laneRows[i]->refreshVisualState();
    }

    updateLiveTuner();
    repaint(meterBounds.toNearestInt().expanded(2));
}

void RecorderComponent::updateInputState()
{
    audioEngine.setInputListeningEnabled(monitorButton.getToggleState());
}

void RecorderComponent::beginCountdownOrRecord()
{
    if (armedLaneIndex < 0 || armedLaneIndex >= static_cast<int>(lanes.size()))
        addNewLane();

    const int mode = countInSelector.getSelectedId();
    if (mode == 2 || mode == 3)
    {
        isCountingDown = true;
        countdownValue = (mode == 3) ? 3 : 4;
        lastBeatMs = juce::Time::getMillisecondCounter();
        statusLabel.setText("Count-in: " + juce::String(countdownValue) + "...", juce::dontSendNotification);
        return;
    }

    if (waitSignalButton.getToggleState())
    {
        isArmedWaitSignal = true;
        statusLabel.setText("Armed - waiting for input signal...", juce::dontSendNotification);
    }
    else
    {
        audioEngine.startRecording();
        statusLabel.setText("Recording into " + lanes[static_cast<size_t>(armedLaneIndex)]->label + "...",
                            juce::dontSendNotification);
    }
    refreshHeaderStats();
    for (auto* row : laneRows) row->refreshVisualState();
}

void RecorderComponent::toggleRecording()
{
    if (audioEngine.isRecording())
    {
        stopAndCaptureIntoLane();
    }
    else if (isCountingDown || isArmedWaitSignal)
    {
        isCountingDown = false;
        isArmedWaitSignal = false;
        statusLabel.setText("Recording cancelled.", juce::dontSendNotification);
        refreshHeaderStats();
    }
    else
    {
        beginCountdownOrRecord();
    }
}

void RecorderComponent::togglePauseRecording()
{
    if (!audioEngine.isRecording() && !isPausedRecording)
        return;
    isPausedRecording = !isPausedRecording;
    if (isPausedRecording)
        audioEngine.pauseRecording();
    else
        audioEngine.startRecording(false);
    statusLabel.setText(isPausedRecording ? "Recording paused." : "Recording resumed.", juce::dontSendNotification);
}

void RecorderComponent::stopAndCaptureIntoLane()
{
    if (!audioEngine.isRecording() && !isPausedRecording)
        return;

    isPausedRecording = false;
    audioEngine.stopRecording();

    juce::AudioBuffer<float> buf;
    double sr = 44100.0;
    if (audioEngine.getRecordedBufferCopy(buf, sr) && buf.getNumSamples() > 0)
    {
        if (armedLaneIndex < 0 || armedLaneIndex >= static_cast<int>(lanes.size()))
            addNewLane();

        auto& lane = *lanes[static_cast<size_t>(armedLaneIndex)];
        lane.buffer.makeCopyOf(buf);
        lane.sampleRate = (sr > 0.0) ? sr : 44100.0;
        lane.trimStartRatio = 0.0;
        lane.trimEndRatio = 1.0;
        computeLanePeaks(lane);

        selectedLaneIndex = armedLaneIndex;
        statusLabel.setText("Captured " + juce::String(static_cast<double>(buf.getNumSamples()) / lane.sampleRate, 2)
                            + "s into " + lane.label + ".", juce::dontSendNotification);

        // Auto-prepare the next lane if the armed lane already has audio
        const int nextRoot = juce::jlimit(24, 96, lane.rootNote + 3);
        armedLaneIndex = addNewLane(nextRoot, lane.roundRobinIndex);
        markProjectDirty();
    }

    refreshHeaderStats();
    for (auto* row : laneRows) row->refreshVisualState();
    repaint();
}

int RecorderComponent::addNewLane(int suggestedRootNote, int suggestedRr)
{
    auto lane = std::make_unique<RecordingLaneData>();
    const int num = static_cast<int>(lanes.size()) + 1;
    int root = suggestedRootNote;
    if (root < 24 || root > 96)
    {
        root = lanes.empty() ? 60 : juce::jlimit(24, 96, lanes.back()->rootNote + 3);
    }
    lane->rootNote = root;
    lane->keyLow = root;
    lane->keyHigh = root;
    lane->velLow = 0;
    lane->velHigh = 127;
    lane->roundRobinIndex = juce::jlimit(1, 8, suggestedRr);
    lane->label = "Lane " + juce::String(num) + " - " + LorisResynthesizer::getMidiNoteName(root);

    lanes.push_back(std::move(lane));
    const int newIdx = static_cast<int>(lanes.size()) - 1;
    armedLaneIndex = newIdx;
    selectedLaneIndex = newIdx;

    rebuildLaneRows();
    refreshHeaderStats();
    markProjectDirty();
    repaint();
    return newIdx;
}

void RecorderComponent::deleteLane(int laneIndex)
{
    if (laneIndex < 0 || laneIndex >= static_cast<int>(lanes.size()))
        return;

    audioEngine.stopAllLanePreviews();
    lanes.erase(lanes.begin() + laneIndex);
    if (lanes.empty())
    {
        armedLaneIndex = -1;
        selectedLaneIndex = -1;
    }
    else
    {
        armedLaneIndex = juce::jlimit(0, static_cast<int>(lanes.size()) - 1, armedLaneIndex);
        selectedLaneIndex = juce::jlimit(0, static_cast<int>(lanes.size()) - 1, selectedLaneIndex);
    }

    rebuildLaneRows();
    refreshHeaderStats();
    markProjectDirty();
    repaint();
}

void RecorderComponent::armLane(int laneIndex)
{
    if (laneIndex < 0 || laneIndex >= static_cast<int>(lanes.size()))
        return;
    armedLaneIndex = laneIndex;
    selectedLaneIndex = laneIndex;
    for (auto* row : laneRows)
        row->refreshVisualState();
    refreshHeaderStats();
}

void RecorderComponent::rebuildLaneRows()
{
    laneRows.clear();
    lanesContainer.removeAllChildren();

    for (size_t i = 0; i < lanes.size(); ++i)
    {
        auto* row = new LaneRowComponent(*this, static_cast<int>(i), *lanes[i]);
        laneRows.add(row);
        lanesContainer.addAndMakeVisible(row);
    }

    resized();
}

void RecorderComponent::refreshHeaderStats()
{
    const bool isRec = audioEngine.isRecording();
    recordButton.setButtonText(isRec ? "STOP" : "REC");
    pauseButton.setEnabled(isRec);
    stopButton.setEnabled(isRec);

    int mappable = 0;
    for (const auto& l : lanes)
        if (!l->muted && l->buffer.getNumSamples() > 0)
            ++mappable;

    mapAllButton.setButtonText("Map All (" + juce::String(mappable) + ")");
    mapAllButton.setEnabled(mappable > 0);
    clearAllButton.setEnabled(!lanes.empty());

    const bool selHasAudio = (selectedLaneIndex >= 0 && selectedLaneIndex < static_cast<int>(lanes.size())
                              && lanes[static_cast<size_t>(selectedLaneIndex)]->buffer.getNumSamples() > 0);
    saveSelectedButton.setEnabled(selHasAudio);
    toEditorButton.setEnabled(selHasAudio);
}

void RecorderComponent::computeLanePeaks(RecordingLaneData& lane) const
{
    constexpr int kNumBuckets = 220;
    lane.peaks.assign(kNumBuckets, 0.0f);
    const int total = lane.buffer.getNumSamples();
    const int numCh = lane.buffer.getNumChannels();
    if (total <= 0 || numCh <= 0)
        return;

    const float bucketSize = static_cast<float>(total) / static_cast<float>(kNumBuckets);
    for (int b = 0; b < kNumBuckets; ++b)
    {
        const int s0 = juce::jlimit(0, total - 1, static_cast<int>(b * bucketSize));
        const int s1 = juce::jlimit(s0 + 1, total, static_cast<int>((b + 1) * bucketSize));
        float peak = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
        {
            const float* rd = lane.buffer.getReadPointer(ch);
            for (int i = s0; i < s1; ++i)
                peak = std::max(peak, std::abs(rd[i]));
        }
        lane.peaks[static_cast<size_t>(b)] = peak;
    }
}

void RecorderComponent::playLane(int laneIndex)
{
    if (laneIndex < 0 || laneIndex >= static_cast<int>(lanes.size()))
        return;

    // Toggle this lane's own independent transport without touching other lanes or the main transport
    if (audioEngine.isLanePreviewPlaying(laneIndex))
    {
        audioEngine.stopLanePreview(laneIndex);
    }
    else
    {
        const auto& lane = *lanes[static_cast<size_t>(laneIndex)];
        if (lane.buffer.getNumSamples() <= 1)
            return;
        audioEngine.playLanePreview(laneIndex, lane.buffer, lane.sampleRate,
                                    lane.trimStartRatio, lane.trimEndRatio);
    }

    if (laneIndex < laneRows.size())
        laneRows[laneIndex]->refreshVisualState();
}

void RecorderComponent::detectLanePitch(int laneIndex)
{
    if (laneIndex < 0 || laneIndex >= static_cast<int>(lanes.size()))
        return;
    auto& lane = *lanes[static_cast<size_t>(laneIndex)];
    if (lane.buffer.getNumSamples() < 64)
        return;

    const int total = lane.buffer.getNumSamples();
    const int s0 = juce::jlimit(0, total - 1, static_cast<int>(lane.trimStartRatio * total));
    const int s1 = juce::jlimit(s0 + 32, total, static_cast<int>(lane.trimEndRatio * total));
    const int len = s1 - s0;

    juce::AudioBuffer<float> slice(lane.buffer.getNumChannels(), len);
    for (int ch = 0; ch < lane.buffer.getNumChannels(); ++ch)
        slice.copyFrom(ch, 0, lane.buffer, ch, s0, len);

    const int detected = LorisResynthesizer::detectRootMidiNote(slice, lane.sampleRate);
    if (detected >= 24 && detected <= 96)
    {
        const int prev = lane.rootNote;
        lane.rootNote = detected;
        if (lane.keyLow == prev && lane.keyHigh == prev)
            lane.keyLow = lane.keyHigh = detected;
        if (laneIndex < laneRows.size())
            laneRows[laneIndex]->refreshVisualState();
        ToastOverlay::show(lane.label + " pitch: " + LorisResynthesizer::getMidiNoteName(detected));
    }
    else
    {
        ToastOverlay::show("Could not detect pitch for " + lane.label, true);
    }
}

void RecorderComponent::autoTrimBufferSilence(juce::AudioBuffer<float>& buf, double sr) const
{
    const int numSamples = buf.getNumSamples();
    const int numCh = buf.getNumChannels();
    if (numSamples < 64 || numCh <= 0)
        return;

    const float peak = buf.getMagnitude(0, numSamples);
    if (peak < 1.0e-5f)
        return;

    const float thresh = std::max(peak * 0.004f, juce::Decibels::decibelsToGain(-48.0f));
    int first = 0;
    while (first < numSamples - 1)
    {
        float m = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
            m = std::max(m, std::abs(buf.getSample(ch, first)));
        if (m >= thresh) break;
        ++first;
    }

    int last = numSamples - 1;
    while (last > first + 1)
    {
        float m = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
            m = std::max(m, std::abs(buf.getSample(ch, last)));
        if (m >= thresh) break;
        --last;
    }

    const int prePad = static_cast<int>(std::llround(0.002 * sr));
    const int postPad = static_cast<int>(std::llround(0.015 * sr));
    first = std::max(0, first - prePad);
    last = std::min(numSamples - 1, last + postPad);
    const int newLen = last - first + 1;
    if (newLen <= 16 || newLen >= numSamples - 4)
        return;

    juce::AudioBuffer<float> trimmed(numCh, newLen);
    for (int ch = 0; ch < numCh; ++ch)
        trimmed.copyFrom(ch, 0, buf, ch, first, newLen);
    buf = std::move(trimmed);
}

bool RecorderComponent::exportSingleLaneToDiskAndDb(const RecordingLaneData& lane,
                                                    const juce::File& outDir,
                                                    int laneNumber,
                                                    ExportedRegionMapping& outMapping)
{
    if (lane.buffer.getNumSamples() <= 0)
        return false;

    const int total = lane.buffer.getNumSamples();
    const int s0 = juce::jlimit(0, total - 1, static_cast<int>(lane.trimStartRatio * total));
    const int s1 = juce::jlimit(s0 + 16, total, static_cast<int>(lane.trimEndRatio * total));
    const int len = s1 - s0;
    const int numCh = lane.buffer.getNumChannels();
    const double sr = (lane.sampleRate > 0.0) ? lane.sampleRate : 44100.0;

    juce::AudioBuffer<float> slice(numCh, len);
    for (int ch = 0; ch < numCh; ++ch)
        slice.copyFrom(ch, 0, lane.buffer, ch, s0, len);

    if (autoTrimButton.getToggleState())
        autoTrimBufferSilence(slice, sr);

    if (normalizeButton.getToggleState())
    {
        const float peak = slice.getMagnitude(0, slice.getNumSamples());
        if (peak > 0.0001f)
            slice.applyGain(0.98f / peak);
    }

    juce::String baseName = nameEditor.getText().trim();
    if (baseName.isEmpty()) baseName = "Instrument";
    const juce::String noteStr = LorisResynthesizer::getMidiNoteName(lane.rootNote);
    const juce::String fileName = juce::File::createLegalFileName(
        baseName + "_" + noteStr + "_v" + juce::String(lane.velHigh)
        + "_rr" + juce::String(lane.roundRobinIndex) + "_L" + juce::String(laneNumber) + ".wav");
    const juce::File outFile = outDir.getChildFile(fileName);
    outFile.deleteFile();

    juce::StringPairArray wavMeta;
    wavMeta.set("MidiUnityNote", juce::String(lane.rootNote));
    std::unique_ptr<juce::FileOutputStream> fos(outFile.createOutputStream());
    if (!fos) return false;

    juce::WavAudioFormat wavFormat;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wavFormat.createWriterFor(fos.get(), sr, static_cast<unsigned int>(numCh), 24, wavMeta, 0));
    if (!writer) return false;
    fos.release();
    writer->writeFromAudioSampleBuffer(slice, 0, slice.getNumSamples());
    writer.reset();

    MediaItem item;
    item.id = juce::String(outFile.getFullPathName().hashCode64());
    item.filePath = outFile.getFullPathName();
    item.fileName = outFile.getFileName();
    item.fileExtension = ".wav";
    item.fileSizeBytes = outFile.getSize();
    item.dateAddedMs = juce::Time::getCurrentTime().toMilliseconds();
    item.durationSeconds = static_cast<double>(slice.getNumSamples()) / sr;
    item.sampleRate = sr;
    item.numChannels = numCh;
    item.bitDepth = 24;
    item.tags.insert("Recorded");
    dbManager.addOrUpdateItem(item);

    outMapping.item = std::move(item);
    outMapping.rootNote = lane.rootNote;
    outMapping.keyLow = lane.keyLow;
    outMapping.keyHigh = lane.keyHigh;
    outMapping.velLow = lane.velLow;
    outMapping.velHigh = lane.velHigh;
    outMapping.roundRobinIndex = lane.roundRobinIndex;
    return true;
}

void RecorderComponent::mapSingleLaneToSampleMap(int laneIndex)
{
    if (laneIndex < 0 || laneIndex >= static_cast<int>(lanes.size()))
        return;

    juce::String baseName = nameEditor.getText().trim();
    if (baseName.isEmpty()) baseName = "Instrument";
    const juce::File outDir = juce::File::getSpecialLocation(juce::File::userMusicDirectory)
                                  .getChildFile("OWMB")
                                  .getChildFile("Recordings")
                                  .getChildFile(juce::File::createLegalFileName(baseName));
    outDir.createDirectory();

    ExportedRegionMapping mapping;
    if (!exportSingleLaneToDiskAndDb(*lanes[static_cast<size_t>(laneIndex)], outDir, laneIndex + 1, mapping))
    {
        ToastOverlay::show("Lane has no audio to map", true);
        return;
    }

    dbManager.saveToFile();
    ToastOverlay::show("Mapped " + lanes[static_cast<size_t>(laneIndex)]->label + " to Sample Map");
    if (onSendRegionsToSampleMap)
        onSendRegionsToSampleMap({ mapping });
}

void RecorderComponent::mapAllLanesToSampleMap()
{
    juce::String baseName = nameEditor.getText().trim();
    if (baseName.isEmpty()) baseName = "Instrument";
    const juce::File outDir = juce::File::getSpecialLocation(juce::File::userMusicDirectory)
                                  .getChildFile("OWMB")
                                  .getChildFile("Recordings")
                                  .getChildFile(juce::File::createLegalFileName(baseName));
    outDir.createDirectory();

    std::vector<ExportedRegionMapping> all;
    for (size_t i = 0; i < lanes.size(); ++i)
    {
        if (lanes[i]->muted || lanes[i]->buffer.getNumSamples() <= 0)
            continue;
        ExportedRegionMapping mapping;
        if (exportSingleLaneToDiskAndDb(*lanes[i], outDir, static_cast<int>(i) + 1, mapping))
            all.push_back(std::move(mapping));
    }

    if (all.empty())
    {
        ToastOverlay::show("No unmuted lanes with audio to map", true);
        return;
    }

    dbManager.saveToFile();
    ToastOverlay::show("Mapped " + juce::String(all.size()) + " lane(s) to Sample Map");
    if (onSendRegionsToSampleMap)
        onSendRegionsToSampleMap(all);
}

void RecorderComponent::saveSelectedLaneToLibrary()
{
    if (selectedLaneIndex < 0 || selectedLaneIndex >= static_cast<int>(lanes.size()))
        return;
    juce::String baseName = nameEditor.getText().trim();
    if (baseName.isEmpty()) baseName = "Instrument";
    const juce::File outDir = juce::File::getSpecialLocation(juce::File::userMusicDirectory)
                                  .getChildFile("OWMB")
                                  .getChildFile("Recordings")
                                  .getChildFile(juce::File::createLegalFileName(baseName));
    outDir.createDirectory();

    ExportedRegionMapping mapping;
    if (exportSingleLaneToDiskAndDb(*lanes[static_cast<size_t>(selectedLaneIndex)], outDir, selectedLaneIndex + 1, mapping))
    {
        dbManager.saveToFile();
        ToastOverlay::show("Saved " + mapping.item.fileName + " to Library");
        if (onRecordingSaved)
            onRecordingSaved(mapping.item);
    }
}

void RecorderComponent::sendSelectedLaneToEditor()
{
    sendLaneToEditor(selectedLaneIndex);
}

void RecorderComponent::sendLaneToEditor(int laneIndex)
{
    if (laneIndex < 0 || laneIndex >= static_cast<int>(lanes.size()))
        return;

    auto& lane = *lanes[static_cast<size_t>(laneIndex)];
    if (lane.buffer.getNumSamples() <= 0)
    {
        ToastOverlay::show("Lane has no audio to edit", true);
        return;
    }

    juce::String baseName = nameEditor.getText().trim();
    if (baseName.isEmpty()) baseName = "Instrument";
    const juce::File outDir = juce::File::getSpecialLocation(juce::File::userMusicDirectory)
                                  .getChildFile("OWMB")
                                  .getChildFile("Recordings")
                                  .getChildFile(juce::File::createLegalFileName(baseName));
    outDir.createDirectory();

    ExportedRegionMapping mapping;
    if (exportSingleLaneToDiskAndDb(lane, outDir, laneIndex + 1, mapping))
    {
        dbManager.saveToFile();
        lane.lastExportedFile = juce::File(mapping.item.filePath);
        lane.hasBeenSentToEditor = true;
        lastSentToEditorLaneIndex = laneIndex;
        if (onSendToEditor)
            onSendToEditor(mapping.item);
    }
}

void RecorderComponent::duplicateLane(int laneIndex)
{
    if (laneIndex < 0 || laneIndex >= static_cast<int>(lanes.size()))
        return;

    const auto& src = *lanes[static_cast<size_t>(laneIndex)];
    auto copy = std::make_unique<RecordingLaneData>();
    copy->label = src.label + " (Copy)";
    copy->buffer.makeCopyOf(src.buffer);
    copy->sampleRate = src.sampleRate;
    copy->peaks = src.peaks;
    copy->trimStartRatio = src.trimStartRatio;
    copy->trimEndRatio = src.trimEndRatio;
    copy->rootNote = src.rootNote;
    copy->keyLow = src.keyLow;
    copy->keyHigh = src.keyHigh;
    copy->velLow = src.velLow;
    copy->velHigh = src.velHigh;
    copy->roundRobinIndex = juce::jlimit(1, 8, src.roundRobinIndex + 1);
    copy->muted = false;

    lanes.insert(lanes.begin() + laneIndex + 1, std::move(copy));
    selectedLaneIndex = laneIndex + 1;
    rebuildLaneRows();
    refreshHeaderStats();
    markProjectDirty();
    repaint();
}

void RecorderComponent::syncEditedLanesFromEngine()
{
    const juce::File currentFile = audioEngine.getCurrentFile();
    if (!currentFile.existsAsFile())
        return;

    int targetLaneIdx = -1;
    // ONLY sync if the engine's file strictly matches a lane that was explicitly sent to the Editor.
    // Never fall back to an arbitrary lane when previewing samples from 3D Cloud, List, or Recall Pads.
    for (size_t i = 0; i < lanes.size(); ++i)
    {
        if (lanes[i]->hasBeenSentToEditor &&
            lanes[i]->lastExportedFile.existsAsFile() &&
            lanes[i]->lastExportedFile == currentFile)
        {
            targetLaneIdx = static_cast<int>(i);
            break;
        }
    }

    if (targetLaneIdx < 0)
        return;

    juce::AudioBuffer<float> editedBuf;
    double editedSr = 44100.0;
    if (!audioEngine.getAudioBufferCopy(editedBuf, editedSr) || editedBuf.getNumSamples() <= 0)
        return;

    auto& lane = *lanes[static_cast<size_t>(targetLaneIdx)];
    // Quick change check so we don't needlessly repaint unchanged lanes
    const bool lengthChanged = (editedBuf.getNumSamples() != lane.buffer.getNumSamples()
                                || editedBuf.getNumChannels() != lane.buffer.getNumChannels());
    bool contentChanged = lengthChanged;
    if (!contentChanged)
    {
        const int n = editedBuf.getNumSamples();
        const int step = std::max(1, n / 128);
        for (int i = 0; i < n; i += step)
        {
            if (std::abs(editedBuf.getSample(0, i) - lane.buffer.getSample(0, i)) > 1.0e-5f)
            {
                contentChanged = true;
                break;
            }
        }
    }

    if (!contentChanged)
        return;

    lane.buffer.makeCopyOf(editedBuf);
    lane.sampleRate = (editedSr > 0.0) ? editedSr : lane.sampleRate;
    lane.trimStartRatio = 0.0;
    lane.trimEndRatio = 1.0;
    lane.editedInEditor = true;
    computeLanePeaks(lane);

    if (targetLaneIdx < laneRows.size())
        laneRows[targetLaneIdx]->refreshVisualState();
    statusLabel.setText("Synced edits back to " + lane.label, juce::dontSendNotification);
    markProjectDirty();
    repaint();
}

void RecorderComponent::notifyFileEditedInEditor(const juce::File& editedFile)
{
    if (!editedFile.existsAsFile())
        return;

    int targetLaneIdx = lastSentToEditorLaneIndex;
    for (size_t i = 0; i < lanes.size(); ++i)
    {
        if (lanes[i]->lastExportedFile == editedFile)
        {
            targetLaneIdx = static_cast<int>(i);
            break;
        }
    }

    if (targetLaneIdx < 0 || targetLaneIdx >= static_cast<int>(lanes.size()))
        return;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(editedFile));
    if (!reader || reader->lengthInSamples <= 0)
        return;

    const int ch = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));
    const int n = static_cast<int>(std::min<int64_t>(reader->lengthInSamples, 48000LL * 300LL));
    juce::AudioBuffer<float> buf(ch, n);
    buf.clear();
    if (!reader->read(&buf, 0, n, 0, true, ch > 1))
        return;

    auto& lane = *lanes[static_cast<size_t>(targetLaneIdx)];
    lane.buffer = std::move(buf);
    lane.sampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : lane.sampleRate;
    lane.lastExportedFile = editedFile;
    lane.hasBeenSentToEditor = false;
    lane.trimStartRatio = 0.0;
    lane.trimEndRatio = 1.0;
    lane.editedInEditor = true;
    computeLanePeaks(lane);

    if (targetLaneIdx < laneRows.size())
        laneRows[targetLaneIdx]->refreshVisualState();
    markProjectDirty();
    repaint();
}

// ─────────────────────────────────────────────────────────────────────────────
//  Recording Project Persistence (.owmbrec manifest + sibling _audio/ folder)
// ─────────────────────────────────────────────────────────────────────────────
void RecorderComponent::updateProjectTitleLabel()
{
    juce::String name = currentProjectFile.existsAsFile()
                            ? currentProjectFile.getFileNameWithoutExtension()
                            : "Untitled Project";
    if (projectDirty)
        name << " *";

    juce::String suffix = currentProjectFile.existsAsFile()
                              ? ("  [" + currentProjectFile.getFileName() + "]")
                              : "  (unsaved)";
    projectTitleLabel.setText("Project: " + name + suffix, juce::dontSendNotification);
}

void RecorderComponent::markProjectDirty()
{
    if (!projectDirty)
    {
        projectDirty = true;
        updateProjectTitleLabel();
    }
}

void RecorderComponent::promptNewOrOpenProject()
{
    juce::AlertWindow::showYesNoCancelBox(
        juce::MessageBoxIconType::QuestionIcon,
        "Recording Project",
        "Start a new recording project or open an existing project from disk?",
        "New Project",
        "Open Existing...",
        "Cancel",
        this,
        juce::ModalCallbackFunction::create([safeThis = juce::Component::SafePointer<RecorderComponent>(this)](int result) {
            if (safeThis == nullptr)
                return;
            if (result == 1)
                safeThis->startNewProject(true);
            else if (result == 2)
                safeThis->openProjectDialog();
        }));
}

void RecorderComponent::startNewProject(bool clearNameToDefault)
{
    if (audioEngine.isRecording())
        audioEngine.stopRecording();

    isCountingDown = false;
    isArmedWaitSignal = false;
    isPausedRecording = false;
    lanes.clear();
    armedLaneIndex = -1;
    selectedLaneIndex = -1;
    lastSentToEditorLaneIndex = -1;
    currentProjectFile = juce::File();
    projectDirty = false;
    timeLabel.setText("00:00.0", juce::dontSendNotification);

    if (clearNameToDefault)
    {
        const int rand4 = 1000 + juce::Random::getSystemRandom().nextInt(9000);
        nameEditor.setText("MyInstrument_" + juce::String(rand4), juce::dontSendNotification);
    }

    rebuildLaneRows();
    refreshHeaderStats();
    updateProjectTitleLabel();
    statusLabel.setText("New project ready - click '+ Lane' or press REC.", juce::dontSendNotification);
    repaint();
}

void RecorderComponent::openProjectDialog()
{
    const juce::File defaultDir = juce::File::getSpecialLocation(juce::File::userMusicDirectory)
                                      .getChildFile("OWMB")
                                      .getChildFile("RecorderProjects");
    defaultDir.createDirectory();

    projectFileChooser = std::make_unique<juce::FileChooser>(
        "Open Recording Project", defaultDir, "*.owmbrec");
    projectFileChooser->launchAsync(
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis = juce::Component::SafePointer<RecorderComponent>(this)](const juce::FileChooser& fc) {
            if (safeThis == nullptr)
                return;
            const auto file = fc.getResult();
            if (file.existsAsFile())
                safeThis->loadProjectFromFile(file);
        });
}

void RecorderComponent::saveProjectDialog(bool forceSaveAs)
{
    if (!forceSaveAs && currentProjectFile.existsAsFile())
    {
        saveProjectToFile(currentProjectFile);
        return;
    }

    const juce::File defaultDir = juce::File::getSpecialLocation(juce::File::userMusicDirectory)
                                      .getChildFile("OWMB")
                                      .getChildFile("RecorderProjects");
    defaultDir.createDirectory();

    juce::String baseName = nameEditor.getText().trim();
    if (baseName.isEmpty()) baseName = "MyInstrument";
    const juce::File suggested = defaultDir.getChildFile(
        juce::File::createLegalFileName(baseName) + ".owmbrec");

    projectFileChooser = std::make_unique<juce::FileChooser>(
        "Save Recording Project", suggested, "*.owmbrec");
    projectFileChooser->launchAsync(
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [safeThis = juce::Component::SafePointer<RecorderComponent>(this)](const juce::FileChooser& fc) {
            if (safeThis == nullptr)
                return;
            auto file = fc.getResult();
            if (file == juce::File())
                return;
            if (!file.hasFileExtension(".owmbrec"))
                file = file.withFileExtension(".owmbrec");
            safeThis->saveProjectToFile(file);
        });
}

bool RecorderComponent::saveProjectToFile(const juce::File& projectFile)
{
    const juce::File parentDir = projectFile.getParentDirectory();
    if (!parentDir.exists() && !parentDir.createDirectory())
    {
        ToastOverlay::show("Could not create project directory", true);
        return false;
    }

    const juce::String audioFolderName = projectFile.getFileNameWithoutExtension() + "_audio";
    const juce::File audioDir = parentDir.getChildFile(audioFolderName);
    if (!audioDir.createDirectory())
    {
        ToastOverlay::show("Could not create project audio folder", true);
        return false;
    }

    juce::DynamicObject::Ptr root = new juce::DynamicObject();
    root->setProperty("format", "owmb-recording-project");
    root->setProperty("version", 1);
    root->setProperty("instrumentName", nameEditor.getText().trim());
    root->setProperty("bpm", bpmSlider.getValue());
    root->setProperty("channelMode", channelSelector.getSelectedId());
    root->setProperty("countInMode", countInSelector.getSelectedId());
    root->setProperty("autoTrim", autoTrimButton.getToggleState());
    root->setProperty("normalize", normalizeButton.getToggleState());

    juce::Array<juce::var> laneArray;
    juce::WavAudioFormat wavFormat;

    for (size_t i = 0; i < lanes.size(); ++i)
    {
        const auto& lane = *lanes[i];
        juce::DynamicObject::Ptr obj = new juce::DynamicObject();
        obj->setProperty("label", lane.label);
        obj->setProperty("sampleRate", lane.sampleRate);
        obj->setProperty("trimStartRatio", lane.trimStartRatio);
        obj->setProperty("trimEndRatio", lane.trimEndRatio);
        obj->setProperty("rootNote", lane.rootNote);
        obj->setProperty("keyLow", lane.keyLow);
        obj->setProperty("keyHigh", lane.keyHigh);
        obj->setProperty("velLow", lane.velLow);
        obj->setProperty("velHigh", lane.velHigh);
        obj->setProperty("roundRobinIndex", lane.roundRobinIndex);
        obj->setProperty("muted", lane.muted);
        obj->setProperty("editedInEditor", lane.editedInEditor);

        if (lane.buffer.getNumSamples() > 0 && lane.buffer.getNumChannels() > 0)
        {
            const juce::String wavName = juce::File::createLegalFileName(
                "lane_" + juce::String(i + 1).paddedLeft('0', 2) + "_"
                + LorisResynthesizer::getMidiNoteName(lane.rootNote) + ".wav");
            const juce::File wavFile = audioDir.getChildFile(wavName);
            wavFile.deleteFile();

            juce::StringPairArray wavMeta;
            wavMeta.set("MidiUnityNote", juce::String(lane.rootNote));
            std::unique_ptr<juce::FileOutputStream> fos(wavFile.createOutputStream());
            if (!fos)
            {
                ToastOverlay::show("Failed saving audio for " + lane.label, true);
                return false;
            }
            std::unique_ptr<juce::AudioFormatWriter> writer(
                wavFormat.createWriterFor(fos.get(),
                                          lane.sampleRate > 0.0 ? lane.sampleRate : 44100.0,
                                          static_cast<unsigned int>(lane.buffer.getNumChannels()),
                                          24, wavMeta, 0));
            if (!writer)
            {
                ToastOverlay::show("Failed creating WAV writer for " + lane.label, true);
                return false;
            }
            fos.release();
            writer->writeFromAudioSampleBuffer(lane.buffer, 0, lane.buffer.getNumSamples());
            writer.reset();

            obj->setProperty("audioFile", audioFolderName + "/" + wavName);
        }
        else
        {
            obj->setProperty("audioFile", "");
        }

        laneArray.add(juce::var(obj.get()));
    }

    root->setProperty("lanes", laneArray);

    const juce::String json = juce::JSON::toString(juce::var(root.get()), false);
    if (!projectFile.replaceWithText(json))
    {
        ToastOverlay::show("Failed to write project file", true);
        return false;
    }

    currentProjectFile = projectFile;
    projectDirty = false;
    updateProjectTitleLabel();
    statusLabel.setText("Saved project: " + projectFile.getFileName(), juce::dontSendNotification);
    ToastOverlay::show("Saved project " + projectFile.getFileName());
    return true;
}

bool RecorderComponent::loadProjectFromFile(const juce::File& projectFile)
{
    if (!projectFile.existsAsFile())
        return false;

    const juce::var parsed = juce::JSON::parse(projectFile);
    auto* root = parsed.getDynamicObject();
    if (root == nullptr)
    {
        ToastOverlay::show("Invalid recording project file", true);
        return false;
    }

    if (audioEngine.isRecording())
        audioEngine.stopRecording();

    const juce::String instName = root->getProperty("instrumentName").toString();
    if (instName.isNotEmpty())
        nameEditor.setText(instName, juce::dontSendNotification);

    if (root->hasProperty("bpm"))
        bpmSlider.setValue(static_cast<double>(root->getProperty("bpm")), juce::sendNotificationSync);
    if (root->hasProperty("channelMode"))
        channelSelector.setSelectedId(static_cast<int>(root->getProperty("channelMode")), juce::sendNotificationSync);
    if (root->hasProperty("countInMode"))
        countInSelector.setSelectedId(static_cast<int>(root->getProperty("countInMode")), juce::dontSendNotification);
    if (root->hasProperty("autoTrim"))
        autoTrimButton.setToggleState(static_cast<bool>(root->getProperty("autoTrim")), juce::dontSendNotification);
    if (root->hasProperty("normalize"))
        normalizeButton.setToggleState(static_cast<bool>(root->getProperty("normalize")), juce::dontSendNotification);

    lanes.clear();
    const juce::File baseDir = projectFile.getParentDirectory();
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();

    if (auto* arr = root->getProperty("lanes").getArray())
    {
        for (const auto& entry : *arr)
        {
            auto* obj = entry.getDynamicObject();
            if (obj == nullptr)
                continue;

            auto lane = std::make_unique<RecordingLaneData>();
            lane->label = obj->getProperty("label").toString();
            lane->sampleRate = static_cast<double>(obj->getProperty("sampleRate"));
            if (lane->sampleRate <= 0.0) lane->sampleRate = 44100.0;
            lane->trimStartRatio = juce::jlimit(0.0, 0.99, static_cast<double>(obj->getProperty("trimStartRatio")));
            lane->trimEndRatio = juce::jlimit(lane->trimStartRatio + 0.01, 1.0,
                                              obj->hasProperty("trimEndRatio") ? static_cast<double>(obj->getProperty("trimEndRatio")) : 1.0);
            lane->rootNote = juce::jlimit(24, 96, static_cast<int>(obj->getProperty("rootNote")));
            lane->keyLow = juce::jlimit(24, 96, obj->hasProperty("keyLow") ? static_cast<int>(obj->getProperty("keyLow")) : lane->rootNote);
            lane->keyHigh = juce::jlimit(lane->keyLow, 96, obj->hasProperty("keyHigh") ? static_cast<int>(obj->getProperty("keyHigh")) : lane->rootNote);
            lane->velLow = juce::jlimit(0, 127, static_cast<int>(obj->getProperty("velLow")));
            lane->velHigh = juce::jlimit(lane->velLow, 127, obj->hasProperty("velHigh") ? static_cast<int>(obj->getProperty("velHigh")) : 127);
            lane->roundRobinIndex = juce::jlimit(1, 8, obj->hasProperty("roundRobinIndex") ? static_cast<int>(obj->getProperty("roundRobinIndex")) : 1);
            lane->muted = static_cast<bool>(obj->getProperty("muted"));
            lane->editedInEditor = static_cast<bool>(obj->getProperty("editedInEditor"));

            const juce::String relAudio = obj->getProperty("audioFile").toString();
            if (relAudio.isNotEmpty())
            {
                const juce::File wavFile = baseDir.getChildFile(relAudio);
                if (wavFile.existsAsFile())
                {
                    if (std::unique_ptr<juce::AudioFormatReader> reader { fm.createReaderFor(wavFile) })
                    {
                        if (reader->lengthInSamples > 0)
                        {
                            const int ch = juce::jlimit(1, 2, static_cast<int>(reader->numChannels));
                            const int n = static_cast<int>(std::min<int64_t>(reader->lengthInSamples, 48000LL * 300LL));
                            lane->buffer.setSize(ch, n);
                            lane->buffer.clear();
                            if (reader->read(&lane->buffer, 0, n, 0, true, ch > 1))
                            {
                                lane->sampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : lane->sampleRate;
                                lane->lastExportedFile = wavFile;
                                computeLanePeaks(*lane);
                            }
                            else
                            {
                                lane->buffer.setSize(0, 0);
                            }
                        }
                    }
                }
            }

            lanes.push_back(std::move(lane));
        }
    }

    armedLaneIndex = lanes.empty() ? -1 : static_cast<int>(lanes.size()) - 1;
    selectedLaneIndex = lanes.empty() ? -1 : 0;
    lastSentToEditorLaneIndex = -1;
    currentProjectFile = projectFile;
    projectDirty = false;

    rebuildLaneRows();
    refreshHeaderStats();
    updateProjectTitleLabel();
    statusLabel.setText("Opened project: " + projectFile.getFileName()
                        + " (" + juce::String(lanes.size()) + " lanes)",
                        juce::dontSendNotification);
    ToastOverlay::show("Opened " + projectFile.getFileName());
    repaint();
    return true;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Live Chromatic Tuner (YIN pitch estimator on lock-free input ring buffer)
// ─────────────────────────────────────────────────────────────────────────────
void RecorderComponent::updateLiveTuner()
{
    if (!isVisible())
        return;

    constexpr int kN = 2048;
    constexpr int kMaxLag = 1024;
    double sr = 44100.0;
    if (!audioEngine.getRecentInputSamplesForTuner(tunerSampleScratch.data(), kN, sr) || sr <= 1000.0)
        return;

    // RMS gate so silence fades out instead of jumping
    double sumSq = 0.0;
    for (int i = 0; i < kN; ++i)
        sumSq += static_cast<double>(tunerSampleScratch[static_cast<size_t>(i)])
                 * static_cast<double>(tunerSampleScratch[static_cast<size_t>(i)]);
    const float rms = static_cast<float>(std::sqrt(sumSq / static_cast<double>(kN)));

    float detectedHz = 0.0f;
    if (rms >= 0.004f) // ~ -48 dB
    {
        const int minLag = std::max(16, static_cast<int>(sr / 1800.0));
        const int maxLag = std::min(kMaxLag - 1, static_cast<int>(sr / 45.0));
        const int win = kN - kMaxLag;

        tunerYinDiff[0] = 1.0f;
        float runningSum = 0.0f;
        for (int tau = 1; tau <= maxLag; ++tau)
        {
            float d = 0.0f;
            for (int j = 0; j < win; ++j)
            {
                const float delta = tunerSampleScratch[static_cast<size_t>(j)]
                                    - tunerSampleScratch[static_cast<size_t>(j + tau)];
                d += delta * delta;
            }
            runningSum += d;
            tunerYinDiff[static_cast<size_t>(tau)] = (runningSum > 1.0e-9f) ? (d * static_cast<float>(tau) / runningSum) : 1.0f;
        }

        int bestTau = -1;
        constexpr float kThreshold = 0.16f;
        for (int tau = minLag; tau < maxLag; ++tau)
        {
            if (tunerYinDiff[static_cast<size_t>(tau)] < kThreshold)
            {
                while (tau + 1 < maxLag && tunerYinDiff[static_cast<size_t>(tau + 1)] < tunerYinDiff[static_cast<size_t>(tau)])
                    ++tau;
                bestTau = tau;
                break;
            }
        }

        if (bestTau > minLag && bestTau < maxLag)
        {
            // Parabolic interpolation for sub-sample lag precision
            const float s0 = tunerYinDiff[static_cast<size_t>(bestTau - 1)];
            const float s1 = tunerYinDiff[static_cast<size_t>(bestTau)];
            const float s2 = tunerYinDiff[static_cast<size_t>(bestTau + 1)];
            const float denom = 2.0f * (2.0f * s1 - s2 - s0);
            float refinedTau = static_cast<float>(bestTau);
            if (std::abs(denom) > 1.0e-6f)
                refinedTau += juce::jlimit(-0.5f, 0.5f, (s2 - s0) / denom);
            if (refinedTau > 1.0f)
                detectedHz = static_cast<float>(sr) / refinedTau;
        }
    }

    const bool hadPitch = tunerHasPitch;
    if (detectedHz >= 45.0f && detectedHz <= 1800.0f)
    {
        const double midiFloat = 69.0 + 12.0 * std::log2(static_cast<double>(detectedHz) / 440.0);
        const int nearestMidi = static_cast<int>(std::llround(midiFloat));
        const float cents = juce::jlimit(-50.0f, 50.0f, static_cast<float>((midiFloat - nearestMidi) * 100.0));

        tunerDetectedHz = detectedHz;
        if (!tunerHasPitch || nearestMidi != tunerDetectedMidi)
            tunerSmoothedCents = cents;
        else
            tunerSmoothedCents = tunerSmoothedCents * 0.65f + cents * 0.35f;

        tunerDetectedMidi = nearestMidi;
        tunerHasPitch = true;
        tunerHoldFrames = 14; // ~0.45s hold at 30 Hz
    }
    else if (tunerHoldFrames > 0)
    {
        --tunerHoldFrames;
        if (tunerHoldFrames == 0)
        {
            tunerHasPitch = false;
            tunerDetectedHz = 0.0f;
            tunerDetectedMidi = -1;
            tunerSmoothedCents = 0.0f;
        }
    }

    const bool canAssign = tunerHasPitch && (tunerDetectedMidi >= 24 && tunerDetectedMidi <= 96)
                           && (selectedLaneIndex >= 0 && selectedLaneIndex < static_cast<int>(lanes.size()));
    tunerUseRootButton.setEnabled(canAssign);

    if (tunerHasPitch || hadPitch)
        repaint(tunerCardBounds.toNearestInt().expanded(2));
}

void RecorderComponent::applyTunerNoteToSelectedLane()
{
    if (!tunerHasPitch || tunerDetectedMidi < 24 || tunerDetectedMidi > 96)
        return;

    int idx = (selectedLaneIndex >= 0 && selectedLaneIndex < static_cast<int>(lanes.size()))
                  ? selectedLaneIndex
                  : armedLaneIndex;
    if (idx < 0 || idx >= static_cast<int>(lanes.size()))
        return;

    auto& lane = *lanes[static_cast<size_t>(idx)];
    const int prev = lane.rootNote;
    lane.rootNote = tunerDetectedMidi;
    if (lane.keyLow == prev && lane.keyHigh == prev)
        lane.keyLow = lane.keyHigh = tunerDetectedMidi;

    if (idx < laneRows.size())
        laneRows[idx]->refreshVisualState();
    markProjectDirty();
    ToastOverlay::show(lane.label + " root set to " + LorisResynthesizer::getMidiNoteName(tunerDetectedMidi));
}

} // namespace openwav
