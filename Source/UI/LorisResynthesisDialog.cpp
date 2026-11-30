#include "LorisResynthesisDialog.h"
#include "OpenWavLookAndFeel.h"
#include "../Audio/AudioEngine.h"

namespace openwav
{

LorisResynthesisDialog::LorisResynthesisDialog(
    std::function<void(const std::vector<ResynthesizedZone>&)> onFinishedCallback,
    AudioEngine* previewEngine)
    : onFinished(std::move(onFinishedCallback)),
      audioEngine(previewEngine),
      progressBar(progressValue)
{
    setSize(740, 580);

    titleLabel.setText("Loris Additive Resynthesis Studio", juce::dontSendNotification);
    titleLabel.setFont(OpenWavLookAndFeel::getTitleFont(17.5f));
    titleLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(titleLabel);

    sampleInfoLabel.setText("No sample loaded", juce::dontSendNotification);
    sampleInfoLabel.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, false));
    sampleInfoLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(sampleInfoLabel);

    bankSummaryBadge.setFont(OpenWavLookAndFeel::getMonoFont(11.0f));
    bankSummaryBadge.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    bankSummaryBadge.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(bankSummaryBadge);

    auto styleSectionHeader = [this](juce::Label& lbl) {
        lbl.setFont(OpenWavLookAndFeel::getBodyFont(10.5f, true));
        lbl.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
        addAndMakeVisible(lbl);
    };
    styleSectionHeader(sectionMapLabel);
    styleSectionHeader(sectionSculptLabel);

    auto styleRowLabel = [this](juce::Label& lbl, const juce::String& text = {}) {
        if (text.isNotEmpty())
            lbl.setText(text, juce::dontSendNotification);
        lbl.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, false));
        lbl.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary.withAlpha(0.88f));
        addAndMakeVisible(lbl);
    };

    // ── Left Column: Key Range & Sample Mapper Layers ──
    styleRowLabel(rootNoteLabel, "Root Note:");
    populateNoteComboBox(rootNoteBox, 60);
    rootNoteBox.addListener(this);
    addAndMakeVisible(rootNoteBox);

    autoDetectBtn.setTooltip("Auto-detect fundamental pitch from source sample");
    autoDetectBtn.addListener(this);
    addAndMakeVisible(autoDetectBtn);

    styleRowLabel(minNoteLabel, "Low:");
    populateNoteComboBox(minNoteBox, 36);
    minNoteBox.addListener(this);
    addAndMakeVisible(minNoteBox);

    styleRowLabel(maxNoteLabel, "High:");
    populateNoteComboBox(maxNoteBox, 84);
    maxNoteBox.addListener(this);
    addAndMakeVisible(maxNoteBox);

    styleRowLabel(strideLabel, "Note Density:");
    strideBox.addItem("Every Semitone (Chromatic)", 1);
    strideBox.addItem("Every 2 Semitones (Whole Tone)", 2);
    strideBox.addItem("Every 3 Semitones (Minor 3rd)", 3);
    strideBox.addItem("Every 4 Semitones (Major 3rd)", 4);
    strideBox.addItem("Every 6 Semitones (Tritone)", 6);
    strideBox.addItem("Every Octave (12 st)", 12);
    strideBox.setSelectedId(3, juce::dontSendNotification);
    strideBox.addListener(this);
    addAndMakeVisible(strideBox);

    styleRowLabel(velLayersLabel);
    velLayersBox.addItem("1 Layer (Full 0-127)", 1);
    velLayersBox.addItem("2 Spectral Layers (Soft / Loud)", 2);
    velLayersBox.addItem("3 Spectral Layers (pp / mf / ff)", 3);
    velLayersBox.addItem("4 Spectral Layers (pp / mp / mf / ff)", 4);
    velLayersBox.setSelectedId(1, juce::dontSendNotification);
    velLayersBox.setTooltip("Synthesize acoustic velocity layers by sculpting upper-harmonic roll-off on softer strikes");
    velLayersBox.addListener(this);
    addAndMakeVisible(velLayersBox);

    styleRowLabel(rrCountLabel);
    rrCountBox.addItem("Off (1x per Zone)", 1);
    rrCountBox.addItem("2x Organic Round-Robins", 2);
    rrCountBox.addItem("3x Organic Round-Robins", 3);
    rrCountBox.addItem("4x Organic Round-Robins", 4);
    rrCountBox.addItem("6x Organic Round-Robins", 6);
    rrCountBox.setSelectedId(1, juce::dontSendNotification);
    rrCountBox.setTooltip("Generate organic Round-Robin takes from a single sample using subtle partial phase, micro-pitch, and breath variations");
    rrCountBox.addListener(this);
    addAndMakeVisible(rrCountBox);

    styleRowLabel(placementLabel);
    placementBox.addItem("Replace Current Sample Map", 1);
    placementBox.addItem("Layer / Append onto Current Map", 2);
    placementBox.addItem("Add as Note-Off Release Layer", 3);
    placementBox.setSelectedId(1, juce::dontSendNotification);
    placementBox.setTooltip("Choose whether generated zones replace your Sample Map, layer on top, or trigger on Note-Off");
    placementBox.addListener(this);
    addAndMakeVisible(placementBox);

    styleRowLabel(qualityLabel, "Analyzer Focus:");
    qualityBox.addItem("Adaptive f0 / Balanced", 1);
    qualityBox.addItem("Vocal / Solo Lead (Fine Partials)", 2);
    qualityBox.addItem("Bass / Sub Harmonics", 3);
    qualityBox.addItem("Percussive / Fast Transients", 4);
    qualityBox.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(qualityBox);

    // ── Right Column: Spectral, Formant & Temporal Sculpting ──
    styleRowLabel(harmonicModeLabel);
    harmonicModeBox.addItem("Natural (All Partials)", 1);
    harmonicModeBox.addItem("Hollow / Woodwind (Odd Harmonics)", 2);
    harmonicModeBox.addItem("Warm Organ / Triode (Even Harmonics)", 3);
    harmonicModeBox.addItem("Pure Flute / Mellow Low Partials", 4);
    harmonicModeBox.addItem("Bell / Piano Inharmonic Stretch", 5);
    harmonicModeBox.addItem("Octave Shimmer (+1 Oct Air)", 6);
    harmonicModeBox.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(harmonicModeBox);

    formantLockToggle.setToggleState(true, juce::dontSendNotification);
    formantLockToggle.setTooltip("Keep source vocal/acoustic spectral formant peaks stationary across multi-octave pitch shifts");
    addAndMakeVisible(formantLockToggle);

    auto setupHorizSlider = [this](juce::Slider& s, double minV, double maxV, double stepV, double defV, const juce::String& suffix) {
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 20);
        s.setRange(minV, maxV, stepV);
        s.setValue(defV, juce::dontSendNotification);
        s.setDoubleClickReturnValue(true, defV);
        if (suffix.isNotEmpty())
            s.setTextValueSuffix(suffix);
        addAndMakeVisible(s);
    };

    styleRowLabel(formantShiftLabel);
    setupHorizSlider(formantShiftSlider, -12.0, 12.0, 0.5, 0.0, " st");

    styleRowLabel(timeStretchLabel);
    setupHorizSlider(timeStretchSlider, 0.25, 4.0, 0.05, 1.0, "x");
    timeStretchSlider.setSkewFactorFromMidPoint(1.0);

    preserveTransientToggle.setToggleState(true, juce::dontSendNotification);
    preserveTransientToggle.setTooltip("Use Loris non-uniform Dilator to keep the first 45ms attack transient crisp while stretching the sustain body");
    addAndMakeVisible(preserveTransientToggle);

    keyScaleDecayToggle.setToggleState(false, juce::dontSendNotification);
    keyScaleDecayToggle.setTooltip("Shorten higher-pitched notes naturally like acoustic strings and pianos");
    addAndMakeVisible(keyScaleDecayToggle);

    styleRowLabel(noisinessLabel);
    setupHorizSlider(noisinessSlider, 0.0, 200.0, 1.0, 100.0, "%");

    styleRowLabel(stereoSpreadLabel);
    setupHorizSlider(stereoSpreadSlider, 0.0, 100.0, 1.0, 0.0, "%");

    loopZonesToggle.setToggleState(false, juce::dontSendNotification);
    loopZonesToggle.addListener(this);
    addAndMakeVisible(loopZonesToggle);

    styleRowLabel(xfadeLabel, "Loop X-Fade:");
    setupHorizSlider(xfadeSlider, 0.0, 500.0, 1.0, 25.0, " ms");
    xfadeSlider.setSkewFactorFromMidPoint(60.0);
    xfadeSlider.setEnabled(false);
    xfadeLabel.setAlpha(0.45f);

    // ── Progress & Action Buttons ──
    progressBar.setPercentageDisplay(false);
    addAndMakeVisible(progressBar);

    statusLabel.setText("Ready to resynthesize.", juce::dontSendNotification);
    statusLabel.setFont(OpenWavLookAndFeel::getBodyFont(11.5f, false));
    statusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(statusLabel);

    previewBtn.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::bgCard);
    previewBtn.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    previewBtn.setTooltip("Audition a single resynthesized note (+5 semitones above root) with your current harmonic, stretch, and formant settings");
    previewBtn.addListener(this);
    addAndMakeVisible(previewBtn);

    startBtn.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.28f));
    startBtn.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    startBtn.addListener(this);
    addAndMakeVisible(startBtn);

    cancelBtn.addListener(this);
    addAndMakeVisible(cancelBtn);

    updateBankEstimateLabel();
}

LorisResynthesisDialog::~LorisResynthesisDialog()
{
    resynthesizer.cancel();
}

void LorisResynthesisDialog::populateNoteComboBox(juce::ComboBox& box, int defaultNote)
{
    box.clear();
    for (int n = 12; n <= 108; ++n)
    {
        juce::String name = LorisResynthesizer::getMidiNoteName(n) + " (" + juce::String(n) + ")";
        box.addItem(name, n + 1);
    }
    box.setSelectedId(defaultNote + 1, juce::dontSendNotification);
}

void LorisResynthesisDialog::setSourceSample(const juce::File& file,
                                             const juce::AudioBuffer<float>& buffer,
                                             double sampleRate,
                                             int initialRootNote,
                                             bool initialLoopEnabled,
                                             bool hasExplicitLoopRegion,
                                             double initialLoopInRatio,
                                             double initialLoopOutRatio,
                                             double initialCrossfadeMs)
{
    config.sourceFile = file;
    config.sourceBuffer.makeCopyOf(buffer);
    config.sampleRate = sampleRate;
    config.baseSampleName = file.existsAsFile() ? file.getFileNameWithoutExtension() : "Sample";

    sampleInfoLabel.setText("Source: " + config.baseSampleName + "  •  " + juce::String(sampleRate / 1000.0, 1) + " kHz  •  "
                            + juce::String(buffer.getNumSamples() / std::max(1.0, sampleRate), 2) + "s",
                            juce::dontSendNotification);

    int detectedRoot = initialRootNote;
    if (buffer.getNumSamples() > 512)
        detectedRoot = LorisResynthesizer::detectRootMidiNote(buffer, sampleRate);

    bool loopOn = initialLoopEnabled;
    bool hasLoopPts = hasExplicitLoopRegion;
    double loopIn = initialLoopInRatio;
    double loopOut = initialLoopOutRatio;
    double xfadeMs = initialCrossfadeMs;

    if (!hasLoopPts && file.existsAsFile())
    {
        double metaIn = 0.0, metaOut = 1.0, metaXf = 0.0;
        bool metaHasLoop = false;
        int metaRoot = -1;
        if (AudioEngine::extractMetadataLoopAndRoot(file, nullptr, metaIn, metaOut, metaXf, metaHasLoop, metaRoot))
        {
            if (metaRoot >= 0 && metaRoot <= 127 && initialRootNote == 60)
                detectedRoot = metaRoot;
            if (metaHasLoop)
            {
                loopOn = true;
                hasLoopPts = true;
                loopIn = metaIn;
                loopOut = metaOut;
                if (xfadeMs < 0.0)
                    xfadeMs = (metaXf > 0.0) ? metaXf : 25.0;
            }
        }
    }

    if (xfadeMs < 0.0)
        xfadeMs = 25.0;

    config.enableLooping = loopOn;
    config.hasSourceLoopPoints = hasLoopPts;
    config.loopInRatio = loopIn;
    config.loopOutRatio = loopOut;
    config.loopCrossfadeMs = xfadeMs;

    loopZonesToggle.setToggleState(loopOn, juce::dontSendNotification);
    xfadeSlider.setValue(xfadeMs, juce::dontSendNotification);
    xfadeSlider.setEnabled(loopOn);
    xfadeLabel.setAlpha(loopOn ? 1.0f : 0.45f);

    if (loopOn && hasLoopPts)
        statusLabel.setText("Loop metadata detected — resynthesized zones will loop seamlessly with crossfade.", juce::dontSendNotification);

    rootNoteBox.setSelectedId(detectedRoot + 1, juce::dontSendNotification);
    minNoteBox.setSelectedId(std::max(24, detectedRoot - 24) + 1, juce::dontSendNotification);
    maxNoteBox.setSelectedId(std::min(96, detectedRoot + 24) + 1, juce::dontSendNotification);
    updateBankEstimateLabel();
}

void LorisResynthesisDialog::setSourceMediaItem(const MediaItem& item, const juce::AudioBuffer<float>& buffer, double sampleRate)
{
    setSourceSample(juce::File(item.filePath), buffer, sampleRate, 60);
}

LorisResynthesisConfig LorisResynthesisDialog::buildCurrentConfig() const
{
    LorisResynthesisConfig c = config;
    c.rootNote = std::max(0, rootNoteBox.getSelectedId() - 1);
    c.autoDetectRoot = false;
    c.minNote = std::max(0, minNoteBox.getSelectedId() - 1);
    c.maxNote = std::max(c.minNote, maxNoteBox.getSelectedId() - 1);
    c.noteStride = std::max(1, strideBox.getSelectedId());
    c.velocityLayers = std::max(1, velLayersBox.getSelectedId());
    c.roundRobinCount = std::max(1, rrCountBox.getSelectedId());
    c.mapPlacementMode = std::max(0, placementBox.getSelectedId() - 1);

    c.harmonicMode = std::max(0, harmonicModeBox.getSelectedId() - 1);
    c.preserveFormants = formantLockToggle.getToggleState();
    c.formantShiftSemitones = static_cast<float>(formantShiftSlider.getValue());
    c.timeStretchRatio = static_cast<float>(timeStretchSlider.getValue());
    c.preserveAttackTransient = preserveTransientToggle.getToggleState();
    c.keyScaleDecay = keyScaleDecayToggle.getToggleState();
    c.noisinessScale = static_cast<float>(noisinessSlider.getValue() / 100.0);
    c.stereoSpread = static_cast<float>(stereoSpreadSlider.getValue() / 100.0);
    c.enableLooping = loopZonesToggle.getToggleState();
    c.loopCrossfadeMs = xfadeSlider.getValue();
    if (c.mapPlacementMode == 2)
        c.gainDb = -6.0f; // Gentle level for Note-Off release resonance layer

    const int qPreset = qualityBox.getSelectedId();
    const double fundamentalHz = 440.0 * std::pow(2.0, (c.rootNote - 69) / 12.0);
    if (qPreset == 2)
    {
        c.freqResolutionHz = fundamentalHz * 0.6;
        c.windowWidthHz = c.freqResolutionHz * 2.5;
        c.freqDriftHz = c.freqResolutionHz * 0.4;
    }
    else if (qPreset == 3)
    {
        c.freqResolutionHz = std::max(20.0, fundamentalHz * 0.9);
        c.windowWidthHz = c.freqResolutionHz * 3.0;
        c.freqDriftHz = c.freqResolutionHz * 0.3;
    }
    else if (qPreset == 4)
    {
        c.freqResolutionHz = fundamentalHz * 1.0;
        c.windowWidthHz = c.freqResolutionHz * 1.8;
        c.freqDriftHz = c.freqResolutionHz * 0.7;
    }
    else
    {
        c.freqResolutionHz = 0.0;
        c.windowWidthHz = 0.0;
        c.freqDriftHz = 0.0;
    }
    return c;
}

void LorisResynthesisDialog::updateBankEstimateLabel()
{
    const int minN = std::max(0, minNoteBox.getSelectedId() - 1);
    const int maxN = std::max(minN, maxNoteBox.getSelectedId() - 1);
    const int stride = std::max(1, strideBox.getSelectedId());
    const int noteCount = ((maxN - minN) / stride) + 1;
    const int velCount = std::max(1, velLayersBox.getSelectedId());
    const int rrCount = std::max(1, rrCountBox.getSelectedId());
    const int totalZones = noteCount * velCount * rrCount;

    juce::String summary = juce::String(noteCount) + " Notes";
    if (velCount > 1) summary += " x " + juce::String(velCount) + " Vel";
    if (rrCount > 1) summary += " x " + juce::String(rrCount) + " RR";
    summary += " = " + juce::String(totalZones) + (totalZones == 1 ? " Zone" : " Zones");
    bankSummaryBadge.setText(summary, juce::dontSendNotification);
}

void LorisResynthesisDialog::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark);

    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawRect(getLocalBounds(), 1);

    // Header divider
    g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.6f));
    g.drawLine(18.0f, 56.0f, static_cast<float>(getWidth()) - 18.0f, 56.0f, 1.0f);

    // Two-column subtle card backgrounds
    const int topY = 66;
    const int cardH = getHeight() - topY - 96;
    const int colW = (getWidth() - 18 * 2 - 14) / 2;
    juce::Rectangle<float> leftCard(18.0f, static_cast<float>(topY), static_cast<float>(colW), static_cast<float>(cardH));
    juce::Rectangle<float> rightCard(18.0f + static_cast<float>(colW + 14), static_cast<float>(topY), static_cast<float>(colW), static_cast<float>(cardH));

    g.setColour(OpenWavLookAndFeel::bgCard);
    g.fillRoundedRectangle(leftCard, 7.0f);
    g.fillRoundedRectangle(rightCard, 7.0f);
    g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.55f));
    g.drawRoundedRectangle(leftCard, 7.0f, 1.0f);
    g.drawRoundedRectangle(rightCard, 7.0f, 1.0f);
}

void LorisResynthesisDialog::resized()
{
    auto bounds = getLocalBounds().reduced(18, 12);

    auto header = bounds.removeFromTop(42);
    auto topTitleRow = header.removeFromTop(23);
    bankSummaryBadge.setBounds(topTitleRow.removeFromRight(250));
    titleLabel.setBounds(topTitleRow);
    sampleInfoLabel.setBounds(header);

    bounds.removeFromTop(12);

    // Bottom progress & buttons
    auto footer = bounds.removeFromBottom(76);
    auto btnRow = footer.removeFromBottom(32);
    cancelBtn.setBounds(btnRow.removeFromRight(92));
    btnRow.removeFromRight(8);
    if (audioEngine != nullptr)
    {
        previewBtn.setVisible(true);
        previewBtn.setBounds(btnRow.removeFromLeft(116));
        btnRow.removeFromLeft(8);
    }
    else
    {
        previewBtn.setVisible(false);
    }
    startBtn.setBounds(btnRow);

    footer.removeFromBottom(8);
    statusLabel.setBounds(footer.removeFromBottom(18));
    footer.removeFromBottom(4);
    progressBar.setBounds(footer.removeFromBottom(12));

    bounds.removeFromBottom(10);

    const int colW = (bounds.getWidth() - 14) / 2;
    auto leftCol = bounds.removeFromLeft(colW).reduced(14, 12);
    bounds.removeFromLeft(14);
    auto rightCol = bounds.reduced(14, 12);

    const int rowH = 26;
    const int gapY = 8;
    const int lblW = 108;

    // ── Left Column Layout ──
    sectionMapLabel.setBounds(leftCol.removeFromTop(18));
    leftCol.removeFromTop(8);

    {
        auto r = leftCol.removeFromTop(rowH);
        rootNoteLabel.setBounds(r.removeFromLeft(lblW));
        autoDetectBtn.setBounds(r.removeFromRight(56));
        r.removeFromRight(6);
        rootNoteBox.setBounds(r);
        leftCol.removeFromTop(gapY);
    }
    {
        auto r = leftCol.removeFromTop(rowH);
        const int half = (r.getWidth() - 10) / 2;
        auto loPart = r.removeFromLeft(half);
        r.removeFromLeft(10);
        minNoteLabel.setBounds(loPart.removeFromLeft(36));
        minNoteBox.setBounds(loPart);
        maxNoteLabel.setBounds(r.removeFromLeft(40));
        maxNoteBox.setBounds(r);
        leftCol.removeFromTop(gapY);
    }
    auto layoutComboRow = [&](juce::Rectangle<int>& col, juce::Label& lbl, juce::ComboBox& box) {
        auto r = col.removeFromTop(rowH);
        lbl.setBounds(r.removeFromLeft(lblW));
        box.setBounds(r);
        col.removeFromTop(gapY);
    };
    layoutComboRow(leftCol, strideLabel, strideBox);
    layoutComboRow(leftCol, velLayersLabel, velLayersBox);
    layoutComboRow(leftCol, rrCountLabel, rrCountBox);
    layoutComboRow(leftCol, placementLabel, placementBox);
    layoutComboRow(leftCol, qualityLabel, qualityBox);

    // ── Right Column Layout ──
    sectionSculptLabel.setBounds(rightCol.removeFromTop(18));
    rightCol.removeFromTop(8);

    layoutComboRow(rightCol, harmonicModeLabel, harmonicModeBox);

    formantLockToggle.setBounds(rightCol.removeFromTop(22));
    rightCol.removeFromTop(4);

    auto layoutSliderRow = [&](juce::Rectangle<int>& col, juce::Label& lbl, juce::Slider& sld) {
        auto r = col.removeFromTop(24);
        lbl.setBounds(r.removeFromLeft(102));
        sld.setBounds(r);
        col.removeFromTop(6);
    };
    layoutSliderRow(rightCol, formantShiftLabel, formantShiftSlider);
    layoutSliderRow(rightCol, timeStretchLabel, timeStretchSlider);

    preserveTransientToggle.setBounds(rightCol.removeFromTop(21));
    rightCol.removeFromTop(3);
    keyScaleDecayToggle.setBounds(rightCol.removeFromTop(21));
    rightCol.removeFromTop(6);

    layoutSliderRow(rightCol, noisinessLabel, noisinessSlider);
    layoutSliderRow(rightCol, stereoSpreadLabel, stereoSpreadSlider);

    loopZonesToggle.setBounds(rightCol.removeFromTop(22));
    rightCol.removeFromTop(4);
    layoutSliderRow(rightCol, xfadeLabel, xfadeSlider);
}

void LorisResynthesisDialog::setControlsEnabled(bool enabled)
{
    startBtn.setEnabled(enabled);
    previewBtn.setEnabled(enabled);
    autoDetectBtn.setEnabled(enabled);
    rootNoteBox.setEnabled(enabled);
    minNoteBox.setEnabled(enabled);
    maxNoteBox.setEnabled(enabled);
    strideBox.setEnabled(enabled);
    velLayersBox.setEnabled(enabled);
    rrCountBox.setEnabled(enabled);
    placementBox.setEnabled(enabled);
    qualityBox.setEnabled(enabled);
    harmonicModeBox.setEnabled(enabled);
    formantLockToggle.setEnabled(enabled);
    formantShiftSlider.setEnabled(enabled);
    timeStretchSlider.setEnabled(enabled);
    preserveTransientToggle.setEnabled(enabled);
    keyScaleDecayToggle.setEnabled(enabled);
    noisinessSlider.setEnabled(enabled);
    stereoSpreadSlider.setEnabled(enabled);
    loopZonesToggle.setEnabled(enabled);
    xfadeSlider.setEnabled(enabled && loopZonesToggle.getToggleState());
}

void LorisResynthesisDialog::previewSingleNote()
{
    if (audioEngine == nullptr || resynthesizer.isRunning())
        return;

    auto cfg = buildCurrentConfig();
    const int previewNote = juce::jlimit(0, 127, cfg.rootNote + 4); // Major 3rd above root so formant/stretch/harmonic character is audible
    statusLabel.setText("Rendering preview note " + LorisResynthesizer::getMidiNoteName(previewNote) + "...", juce::dontSendNotification);

    juce::AudioBuffer<float> previewBuf;
    double sr = cfg.sampleRate;
    juce::String err;
    if (!LorisResynthesizer::renderSingleNotePreview(cfg, previewNote, previewBuf, sr, err))
    {
        statusLabel.setText("Preview failed: " + err, juce::dontSendNotification);
        return;
    }

    juce::File previewFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                 .getChildFile("OWMB_Loris_Preview.wav");
    previewFile.deleteFile();
    {
        std::unique_ptr<juce::FileOutputStream> out(previewFile.createOutputStream());
        if (out != nullptr)
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> writer(
                wav.createWriterFor(out.get(), sr, static_cast<unsigned int>(previewBuf.getNumChannels()), 24, {}, 0));
            if (writer != nullptr)
            {
                out.release();
                writer->writeFromAudioSampleBuffer(previewBuf, 0, previewBuf.getNumSamples());
            }
        }
    }

    if (previewFile.existsAsFile())
    {
        audioEngine->playZoneVoice(previewFile, previewNote, previewNote, 0.0f, 0.0f, 0.9f,
                                   0.005f, 0.2f, 1.0f, 0.25f, true, false, false, 0, -1, 0.0f);
        statusLabel.setText("Auditioning resynthesized preview at " + LorisResynthesizer::getMidiNoteName(previewNote) + ".",
                            juce::dontSendNotification);
    }
}

void LorisResynthesisDialog::buttonClicked(juce::Button* button)
{
    if (button == &autoDetectBtn)
    {
        if (config.sourceBuffer.getNumSamples() > 0)
        {
            int detected = LorisResynthesizer::detectRootMidiNote(config.sourceBuffer, config.sampleRate);
            rootNoteBox.setSelectedId(detected + 1, juce::sendNotificationSync);
            statusLabel.setText("Detected root note: " + LorisResynthesizer::getMidiNoteName(detected), juce::dontSendNotification);
        }
    }
    else if (button == &loopZonesToggle)
    {
        const bool on = loopZonesToggle.getToggleState();
        xfadeSlider.setEnabled(on);
        xfadeLabel.setAlpha(on ? 1.0f : 0.45f);
    }
    else if (button == &previewBtn)
    {
        previewSingleNote();
    }
    else if (button == &startBtn)
    {
        startResynthesis();
    }
    else if (button == &cancelBtn)
    {
        if (resynthesizer.isRunning())
        {
            resynthesizer.cancel();
            statusLabel.setText("Cancelling...", juce::dontSendNotification);
        }
        else if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
        {
            dw->exitModalState(0);
        }
    }
}

void LorisResynthesisDialog::comboBoxChanged(juce::ComboBox* comboBoxThatHasChanged)
{
    if (comboBoxThatHasChanged == &minNoteBox || comboBoxThatHasChanged == &maxNoteBox)
    {
        int minN = minNoteBox.getSelectedId() - 1;
        int maxN = maxNoteBox.getSelectedId() - 1;
        if (minN > maxN)
            maxNoteBox.setSelectedId(minN + 1, juce::dontSendNotification);
    }
    updateBankEstimateLabel();
}

void LorisResynthesisDialog::startResynthesis()
{
    if (resynthesizer.isRunning())
        return;

    config = buildCurrentConfig();
    setControlsEnabled(false);
    cancelBtn.setButtonText("Cancel");

    updateStatus(0.02f, "Starting Loris partial & formant analysis...");

    resynthesizer.startResynthesis(
        config,
        [this](float prog, const juce::String& text) {
            updateStatus(prog, text);
        },
        [this](const std::vector<ResynthesizedZone>& zones, bool success, const juce::String& error) {
            setControlsEnabled(true);
            cancelBtn.setButtonText("Close");

            if (success)
            {
                updateStatus(1.0f, "Generated " + juce::String(static_cast<int>(zones.size())) + " zones successfully!");
                if (onFinished)
                    onFinished(zones);

                juce::Timer::callAfterDelay(650, [this]() {
                    if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                        dw->exitModalState(1);
                });
            }
            else
            {
                updateStatus(0.0f, "Error: " + error);
            }
        });
}

void LorisResynthesisDialog::updateStatus(float progress, const juce::String& text)
{
    progressValue = static_cast<double>(progress);
    statusLabel.setText(text, juce::dontSendNotification);
    repaint();
}

void LorisResynthesisDialog::showDialog(juce::Component* parentComponent,
                                        const juce::File& sourceFile,
                                        const juce::AudioBuffer<float>& buffer,
                                        double sampleRate,
                                        int rootNote,
                                        std::function<void(const std::vector<ResynthesizedZone>&)> onFinished,
                                        bool initialLoopEnabled,
                                        bool hasExplicitLoopRegion,
                                        double initialLoopInRatio,
                                        double initialLoopOutRatio,
                                        double initialCrossfadeMs,
                                        AudioEngine* previewEngine)
{
    auto* content = new LorisResynthesisDialog(std::move(onFinished), previewEngine);
    content->setSourceSample(sourceFile, buffer, sampleRate, rootNote,
                             initialLoopEnabled, hasExplicitLoopRegion,
                             initialLoopInRatio, initialLoopOutRatio, initialCrossfadeMs);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(content);
    options.dialogTitle = "Loris Additive Resynthesis Studio";
    options.dialogBackgroundColour = OpenWavLookAndFeel::bgDark;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.componentToCentreAround = parentComponent;

    options.launchAsync();
}

} // namespace openwav
