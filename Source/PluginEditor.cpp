#include "PluginEditor.h"
#include "Utils/LocalizationManager.h"
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#if __has_include(<BinaryData.h>)
#include <BinaryData.h>
#endif

#if JUCE_MAC
#include <unistd.h>
#endif

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {
WNDPROC originalWndProc = nullptr;
openwav::OpenWavAudioProcessorEditor *activeEditorPtr = nullptr;

LRESULT CALLBACK NativeCloseSubclassProc(HWND hwnd, UINT msg, WPARAM wParam,
                                         LPARAM lParam) {
  if (msg == WM_CLOSE) {
    if (activeEditorPtr != nullptr) {
      activeEditorPtr->triggerExitSequence();
      return 0;
    }
  }
  if (originalWndProc != nullptr)
    return CallWindowProc(originalWndProc, hwnd, msg, wParam, lParam);
  return DefWindowProc(hwnd, msg, wParam, lParam);
}
} // namespace
#endif

namespace openwav {

OpenWavAudioProcessorEditor::OpenWavAudioProcessorEditor(
    OpenWavAudioProcessor &p)
    : AudioProcessorEditor(&p), audioProcessor(p),
      headerBar(p.getDatabaseManager(), p.getLibraryScanner()),
      tagPanel(p.getDatabaseManager()),
      fileBrowserPanel(p.getDatabaseManager(), p.getAudioEngine()),
      leftPanelResizer(*this),
      sampleTable(p.getDatabaseManager(), p.getAudioEngine()),
      folderBrowser(p.getDatabaseManager(), p.getLibraryScanner(), p.getAudioEngine()),
      sampleCloud(p.getDatabaseManager(), p.getAudioEngine()),
      librariesComponent(p.getDatabaseManager(), p.getLibraryScanner(),
                         p.getAudioEngine()),
      communityLibrariesComponent(p.getDatabaseManager(), p.getLibraryScanner(),
                                  p.getAudioEngine()),
      recorderComponent(p.getAudioEngine(), p.getDatabaseManager()),
      waveformTransport(p.getAudioEngine()),
      masterKeyboardBar(p, p.getAudioEngine()),
      scanProgressDialog(p.getLibraryScanner()),
      mobileTransferDialog(p.getAudioEngine(), p.getDatabaseManager(),
                           p.getLibraryScanner()),
      editComponent(p.getAudioEngine()), sampleMapComponent(p.getAudioEngine()),
      samplerRackComponent(p, p.getAudioEngine()),
      performanceComponent(p.getAudioEngine()),
      multiOutMixerComponent(p, p.getAudioEngine()),
      cueSheetComponent(p.getAudioEngine()),
      recallPads(p.getAudioEngine()),
      commandPalette(p.getDatabaseManager()) {
  juce::String savedColourHex =
      audioProcessor.getDatabaseManager().getPrimaryColourHex();
  if (savedColourHex.isNotEmpty()) {
    juce::Colour c = juce::Colour::fromString(savedColourHex);
    if (c.getAlpha() > 0)
      OpenWavLookAndFeel::setPrimaryColour(c);
  }
  OpenWavLookAndFeel::setDarkTheme(true);
  LocalizationManager::instance().setLanguage(
      audioProcessor.getDatabaseManager().getLanguageCode());
  lookAndFeel.updateColors();

  setLookAndFeel(&lookAndFeel);
  juce::LookAndFeel::setDefaultLookAndFeel(&lookAndFeel);

  headerBar.addListener(this);
  tagPanel.addListener(this);
  sampleTable.addListener(this);
  folderBrowser.addListener(this);
  sampleCloud.addListener(this);

  headerBar.setCompactTopBarMode(true);
  addAndMakeVisible(headerBar);
  addAndMakeVisible(verticalNavRail);
  verticalNavRail.onViewModeSelected = [this](ViewMode mode) {
    headerBar.setViewMode(mode);
  };
  verticalNavRail.onPanicRequested = [this] { panicRequested(); };
  verticalNavRail.onAddFolderRequested = [this] { addFolderRequested(); };
  verticalNavRail.onRescanRequested = [this] { rescanRequested(); };
  verticalNavRail.onSettingsRequested = [this] { settingsRequested(); };
  useFileBrowserLeftPanel =
      audioProcessor.getDatabaseManager().useFileBrowserLeftPanel();
  addChildComponent(tagPanel);
  addChildComponent(fileBrowserPanel);
  tagPanel.setVisible(!useFileBrowserLeftPanel);
  fileBrowserPanel.setVisible(useFileBrowserLeftPanel);
  addAndMakeVisible(leftPanelResizer);
  addAndMakeVisible(sampleTable);
  addChildComponent(folderBrowser);
  sampleCloud.setReverse3DDrag(audioProcessor.getDatabaseManager().isReverse3DDrag());
  addChildComponent(sampleCloud);
  addChildComponent(librariesComponent);
  addChildComponent(communityLibrariesComponent);
  addChildComponent(recorderComponent);
  addChildComponent(analysisComponent);
  addChildComponent(editComponent);
  addChildComponent(sampleMapComponent);
  addChildComponent(samplerRackComponent);
  addChildComponent(performanceComponent);
  addChildComponent(multiOutMixerComponent);
  addChildComponent(cueSheetComponent);
  addChildComponent(masterKeyboardBar);
  addAndMakeVisible(waveformTransport);
  addAndMakeVisible(recallPads);

  recallPads.onSendToEditor = [this](const juce::File& file) {
    MediaItem item;
    item.filePath = file.getFullPathName();
    item.fileName = file.getFileName();
    item.fileExtension = file.getFileExtension();
    editSampleRequested(item);
  };
  recallPads.onSendToSampleMap = [this](const juce::File& file) {
    MediaItem item;
    item.filePath = file.getFullPathName();
    item.fileName = file.getFileName();
    item.fileExtension = file.getFileExtension();
    addToSampleMapRequested(item);
  };

  tooltipWindow = std::make_unique<juce::TooltipWindow>(this, 280);
  commandPalette.setStaticCommands({
      { "VIEW",   "List View",            "Browse samples in table",             "1", [this] { headerBar.setViewMode(ViewMode::List); } },
      { "VIEW",   "Folders View",         "Browse scanned folder hierarchy",     "2", [this] { headerBar.setViewMode(ViewMode::Folders); } },
      { "VIEW",   "3D Cloud View",        "Explore semantic 3D sample cloud",    "3", [this] { headerBar.setViewMode(ViewMode::Cloud); } },
      { "VIEW",   "Online Libraries",     "Browse and download cloud packs",     "4", [this] { headerBar.setViewMode(ViewMode::Libraries); } },
      { "VIEW",   "OWMB Community",       "Browse & load owmbaudio.com libraries into sampler", "", [this] { headerBar.setViewMode(ViewMode::Community); } },
      { "VIEW",   "Recorder",             "Record live audio & punch-in takes",  "5", [this] { headerBar.setViewMode(ViewMode::Record); } },
      { "VIEW",   "Analysis",             "Inspect waveform metrics & metadata", "6", [this] { headerBar.setViewMode(ViewMode::Analysis); } },
      { "VIEW",   "Audio Editor",         "Trim, normalize & spectral edit",     "7", [this] { headerBar.setViewMode(ViewMode::Edit); } },
      { "VIEW",   "Sample Map",           "Build multi-zone instruments & kits", "8", [this] { headerBar.setViewMode(ViewMode::SampleMap); } },
      { "VIEW",   "Sampler Rack",         "Stack multiple SampleMaps with MIDI Ch & DAW Multi-Out", "", [this] { headerBar.setViewMode(ViewMode::SamplerRack); } },
      { "VIEW",   "Performance Rack",     "Chain real-time audio FX",            "9", [this] { headerBar.setViewMode(ViewMode::Performance); } },
      { "VIEW",   "Multi-Out & Mixer",    "Assign VST3/AU sampler multi-outputs & mix buses", "0", [this] { headerBar.setViewMode(ViewMode::Mixer); } },
      { "VIEW",   "Cue Sheet",            "Spreadsheet of all used samples & regions", "", [this] { headerBar.setViewMode(ViewMode::CueSheet); } },
      { "ACTION", "Add Sample Folder...", "Scan a new folder into library",      "",  [this] { addFolderRequested(); } },
      { "ACTION", "Rescan Library",       "Refresh all scanned sample folders",  "",  [this] { rescanRequested(); } },
      { "ACTION", "Panic (All Notes Off)","Kill all voices, FX tails & stuck MIDI", "", [this] { panicRequested(); } },
      { "ACTION", "Play / Pause",         "Toggle transport playback",           "Space", [this] { waveformTransport.togglePlay(); } },
      { "ACTION", "Toggle Loop",          "Enable or disable sample looping",    "L", [this] { waveformTransport.toggleLoop(); } },
      { "ACTION", "Auto-Slice Sample",    "Open slice configuration",            "",  [this] { waveformTransport.triggerSlice(); } },
      { "ACTION", "Export Sample Map as .mid", "Export mapped zones as MIDI pattern", "", [this] { sampleMapComponent.exportZonesAsMidiPattern(); } },
      { "ACTION", "Export DecentSampler (.dspreset)", "Export Sample Map + RR groups as .dspreset", "", [this] { sampleMapComponent.exportDecentSamplerPreset(); } },
      { "ACTION", "Export DecentSampler (.dslibrary)", "Package Sample Map + Samples as .dslibrary", "", [this] { sampleMapComponent.exportDecentSamplerLibrary(); } },
      { "ACTION", "Export SFZ Instrument (.sfz)", "Export Sample Map + RR groups as SFZ + Samples/", "", [this] { sampleMapComponent.exportSfzPreset(); } },
      { "ACTION", "Export SoundFont 2 (.sf2)", "Export self-contained SoundFont 2.01 (.sf2) bank", "", [this] { sampleMapComponent.exportSoundFont2Preset(); } },
      { "ACTION", "Export Logic EXS24 (.exs)", "Export Sample Map + RR groups as Logic EXS24 .exs", "", [this] { sampleMapComponent.exportExs24Preset(); } },
      { "ACTION", "Export Ableton Sampler (.adv)", "Export Sample Map as Ableton Live Sampler .adv", "", [this] { sampleMapComponent.exportAbletonAdvPreset(); } },
      { "ACTION", "Export Akai MPC Keygroup (.xpm)", "Export Sample Map as Akai MPC .xpm + WAVs", "", [this] { sampleMapComponent.exportMpcXpmPreset(); } },
      { "ACTION", "Export Bitwig Multisample (.multisample)", "Package Sample Map as Bitwig / Studio One .multisample", "", [this] { sampleMapComponent.exportBitwigMultisamplePreset(); } },
      { "ACTION", "Add WaveScript DSP Module", "Insert a live user-coded DSP module into Effects Rack", "", [this] {
            audioProcessor.getAudioEngine().getPerformanceRack().addEffect(PerformanceEffectType::ScriptDSP);
            performanceComponent.refreshRack();
            headerBar.setViewMode(ViewMode::Performance);
            saveStateToProcessor();
        } },
      { "ACTION", "Stop MIDI Playback",   "Stop previewing any playing .mid file", "", [this] { audioProcessor.stopMidiFilePlayback(); } },
      { "FILTER", "Show Loops Only",      "Filter library to loop samples",       "",  [this] { sampleTypeFilterChanged(SampleTypeFilter::Loops); } },
      { "FILTER", "Show One-Shots Only",  "Filter library to one-shot samples",   "",  [this] { sampleTypeFilterChanged(SampleTypeFilter::OneShots); } },
      { "FILTER", "Show All Sample Types","Show both loops and one-shots",        "",  [this] { sampleTypeFilterChanged(SampleTypeFilter::All); } },
      { "ACTION", "Keyboard Shortcuts...", "View and customize shortcuts",       "",  [this] { shortcutsDialog.showDialog(); } },
      { "ACTION", "Reset UI Scale (100%)", "Restore default 1.0x scaling",       "Cmd+0", [this] { applyUiScale(1.0f); } },
  });
  commandPalette.onSampleChosen = [this](const MediaItem& item) {
    juce::File f(item.filePath);
    if (f.existsAsFile()) {
      if (f.hasFileExtension("mid;midi")) {
        sampleSelected(item);
      } else {
        audioProcessor.getAudioEngine().loadFile(f);
        sampleSelected(item);
        if (audioProcessor.getAudioEngine().getAutoPlay())
          audioProcessor.getAudioEngine().play();
      }
    }
  };

  performanceComponent.onMidiLearnRequested = [this](int effectIdx, const EffectParamInfo& info) {
    audioProcessor.startMidiLearn(effectIdx, info.id, info.minValue, info.maxValue);
    ToastOverlay::show("Move a MIDI CC knob/fader to bind " + info.name + "...");
  };
  performanceComponent.onClearMidiLearnRequested = [this](int effectIdx, const juce::String& paramId) {
    audioProcessor.clearMidiLearnForParam(effectIdx, paramId);
    ToastOverlay::show("Cleared MIDI CC binding for " + paramId);
  };
  performanceComponent.getLearnedCcCallback = [this](int effectIdx, const juce::String& paramId) {
    return audioProcessor.getLearnedCcForParam(effectIdx, paramId);
  };
  audioProcessor.onMidiLearned = [this](int cc, int, const juce::String& paramId) {
    ToastOverlay::show("Bound CC " + juce::String(cc) + " to " + paramId);
    performanceComponent.refreshRack();
  };

  waveformTransport.getMidiPreviewData = [this]() {
    WaveformTransportComponent::MidiPreviewState state;
    state.selected = audioProcessor.hasLoadedMidiFile();
    state.active = audioProcessor.isMidiFilePlaying();
    if (state.selected || state.active) {
      state.fileName = audioProcessor.getLoadedMidiFileName();
      state.positionSec = audioProcessor.getMidiPlaybackTimeSeconds();
      state.durationSec = audioProcessor.getMidiFileDurationSeconds();
      auto notes = audioProcessor.getMidiDisplayNotes();
      state.notes.reserve(notes.size());
      for (const auto& n : notes) {
        state.notes.push_back({ n.noteNumber, n.startSec, n.endSec, n.velocity });
      }
    }
    return state;
  };
  waveformTransport.onMidiTogglePlay = [this]() {
    audioProcessor.toggleMidiFilePlayback();
  };
  waveformTransport.onMidiStop = [this]() {
    audioProcessor.stopMidiFilePlayback();
  };
  waveformTransport.onMidiSeekRatio = [this](double ratio) {
    audioProcessor.seekMidiFilePlayback(ratio);
  };
  addChildComponent(commandPalette);
  addChildComponent(toastOverlay);

  std::function<void(juce::Component&)> applyButtonCursors = [&](juce::Component& c) {
    if (auto* b = dynamic_cast<juce::Button*>(&c))
      b->setMouseCursor(juce::MouseCursor::PointingHandCursor);
    for (int i = 0; i < c.getNumChildComponents(); ++i)
      if (auto* child = c.getChildComponent(i))
        applyButtonCursors(*child);
  };
  applyButtonCursors(*this);

  setResizable(true, true);
  if (juce::JUCEApplicationBase::isStandaloneApp()) {
    auto* mainDisplay = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    auto userArea = (mainDisplay != nullptr) ? mainDisplay->userArea : juce::Rectangle<int>(0, 0, 1920, 1080);
    setResizeLimits(800, 650, std::max(7680, userArea.getWidth()), std::max(4320, userArea.getHeight()));
    setSize(std::max(800, userArea.getWidth()), std::max(650, userArea.getHeight()));
  } else {
    setResizeLimits(800, 650, 3840, 2160);
    setSize(1920, 1080);
  }
  setWantsKeyboardFocus(true);

  float savedScale = audioProcessor.getDatabaseManager().getUiScale();
  if (savedScale >= 0.70f && savedScale <= 2.0f &&
      std::abs(savedScale - 1.0f) > 0.001f) {
    setScaleFactor(savedScale);
  }

  addChildComponent(similarityGraphPopup);
  sampleTable.onSimilarityHover = [this](const MediaItem *item,
                                         const MediaItem *target,
                                         juce::Point<int> pos) {
    if (item && target)
      similarityGraphPopup.showComparison(target, item, pos);
    else
      similarityGraphPopup.hidePopup();
  };

  folderBrowser.onAddFolderRequested = [this] {
    addFolderRequested();
  };

  folderBrowser.onFoldersChanged = [this] {
    tagPanel.refreshFolders();
    triggerFilterUpdate();
  };

  fileBrowserPanel.onEditSampleRequested = [this](const MediaItem& item) {
    editSampleRequested(item);
  };
  fileBrowserPanel.onAddToSampleMapRequested = [this](const MediaItem& item) {
    addToSampleMapRequested(item);
  };
  fileBrowserPanel.onAutoSliceRequested = [this](const MediaItem& item) {
    autoSliceToSamplerRequested(item);
  };
  fileBrowserPanel.onAddFolderToLibraryRequested = [this](const juce::File& dir) {
    if (dir.isDirectory()) {
      const juce::String folderPath = dir.getFullPathName();
      audioProcessor.getDatabaseManager().addScanFolder(folderPath);
      tagPanel.refreshFolders();
      scanProgressDialog.setSilent(false);
      audioProcessor.getLibraryScanner().startScan({ folderPath });
    }
  };
  fileBrowserPanel.onDisplayedItemsChanged =
      [this](const std::vector<MediaItem>& /*items*/, const juce::String& /*folderPath*/) {
        if (!useFileBrowserLeftPanel)
          return;
        triggerFilterUpdate();
      };
  fileBrowserPanel.onFileSelected = [this](const MediaItem& item) {
    sampleTable.selectItemById(item.id, false);
    analysisComponent.setItem(item);
  };

  communityLibrariesComponent.onLibraryFolderAdded = [this](const juce::File& /*dir*/) {
    tagPanel.refreshFolders();
    triggerFilterUpdate();
  };

  communityLibrariesComponent.onLoadIntoSamplerRequested =
      [this](const juce::File& extractedDir, const CommunityLibraryItem& item, bool createNewRackSlot) {
        audioProcessor.getAudioEngine().stop();

        SampleMapState parsedState;
        juce::String summary, errorMsg;
        if (!SampleMapComponent::parseSampleMapFromDirectory(extractedDir, item.title, parsedState, summary, errorMsg)) {
          ToastOverlay::show("Failed to load '" + item.title + "': " + errorMsg, true);
          return;
        }

        if (parsedState.instrument.instrumentName.isEmpty()
            || parsedState.instrument.instrumentName == "Custom Instrument") {
          parsedState.instrument.instrumentName = item.title;
        }

        if (createNewRackSlot) {
          const int newIdx = samplerRackComponent.createNewSlotAndOpenForEditing(parsedState, item.title);
          if (newIdx < 0) {
            ToastOverlay::show("Sampler Rack is full - could not add new slot.", true);
            return;
          }
          ToastOverlay::show("Added '" + item.title + "' to Sampler Rack (" + summary + ")");
        } else {
          ensureEditableSamplerInstance(item.title);
          sampleMapComponent.loadSampleMapState(parsedState);
          saveStateToProcessor();
          headerBar.setViewMode(ViewMode::SampleMap);
          ToastOverlay::show("Loaded '" + item.title + "' into Sampler (" + summary + ")");
        }
      };

  sampleMapComponent.onStateChanged = [this] {
    if (sampleMapComponent.isEditingLocked())
      return;
    samplerRackComponent.updateActiveSlotSampleMap(
        sampleMapComponent.getState(), sampleMapComponent.getActiveRackSlotId());
    saveStateToProcessor();
    if (headerBar.getCurrentViewMode() == ViewMode::Mixer)
      multiOutMixerComponent.refreshFromSampleMap();
  };

  sampleMapComponent.onFoldToRackRequested = [this] {
    if (sampleMapComponent.isEditingLocked()) {
      headerBar.setViewMode(ViewMode::SamplerRack);
      return;
    }
    samplerRackComponent.foldSampleMapIntoRack(sampleMapComponent.getState());
    sampleMapComponent.clearSampleMapAndGui(false);
    syncSampleMapRackContext();
    saveStateToProcessor();
    headerBar.setViewMode(ViewMode::SamplerRack);
  };

  sampleMapComponent.onSwitchRackSlotRequested = [this](int slotIndex) {
    samplerRackComponent.openSlotInSampleMapEditor(slotIndex);
  };
  sampleMapComponent.onCreateNewRackSlotRequested = [this] {
    samplerRackComponent.createNewSlotAndOpenForEditing();
  };
  sampleMapComponent.onOpenSamplerRackRequested = [this] {
    headerBar.setViewMode(ViewMode::SamplerRack);
  };
  sampleMapComponent.onAutoSampleCompletedForSlot = [this](const juce::String& targetSlotId, const SampleMapState& capturedState) {
    if (samplerRackComponent.updateSlotSampleMapById(targetSlotId, capturedState)) {
      if (sampleMapComponent.getActiveRackSlotId() == targetSlotId) {
        if (const auto* activeSlot = samplerRackComponent.getActiveEditSlot())
          sampleMapComponent.setState(activeSlot->sampleMap);
      }
      saveStateToProcessor();
      if (headerBar.getCurrentViewMode() == ViewMode::Mixer)
        multiOutMixerComponent.refreshFromSampleMap();
    }
  };

  samplerRackComponent.getCurrentEditorSampleMapCallback = [this] {
    return sampleMapComponent.getState();
  };
  samplerRackComponent.onEditSlotInSampleMapRequested = [this](int /*slotIndex*/, const SamplerRackSlotState& slot) {
    syncSampleMapRackContext();
    if (slot.sampleMap.hasPresetRackEffects)
    {
      SampleMapComponent::applyPresetRackEffectsToEngine(slot.sampleMap, audioProcessor.getAudioEngine());
      performanceComponent.refreshRack();
    }
    sampleMapComponent.setState(slot.sampleMap);
    saveStateToProcessor();
    headerBar.setViewMode(ViewMode::SampleMap);
  };
  samplerRackComponent.onPresetRackEffectsApplied = [this] {
    performanceComponent.refreshRack();
    saveStateToProcessor();
  };
  samplerRackComponent.onActiveSlotSyncedFromRack = [this](int /*slotIndex*/, const SamplerRackSlotState& slot) {
    syncSampleMapRackContext();
    sampleMapComponent.syncFromRackSlotState(slot.sampleMap);
  };
  samplerRackComponent.onActiveSlotContextChanged = [this](int /*activeIdx*/, const SamplerRackSlotState* /*activeSlot*/) {
    syncSampleMapRackContext();
  };
  samplerRackComponent.onSlotRemoved = [this](int /*removedIdx*/,
                                              const SamplerRackSlotState& removedSlot,
                                              bool wasActiveEditSlot,
                                              bool rackNowEmpty) {
    if (wasActiveEditSlot || rackNowEmpty
        || sampleMapComponent.getActiveRackSlotId() == removedSlot.id
        || samplerRackComponent.getActiveEditSlot() == nullptr) {
      sampleMapComponent.clearSampleMapAndGui(false);
    }

    if (removedSlot.sampleMap.hasPresetRackEffects) {
      bool otherSlotHasPresetFx = false;
      for (const auto& sl : samplerRackComponent.getState().slots) {
        if (sl.sampleMap.hasPresetRackEffects) {
          otherSlotHasPresetFx = true;
          break;
        }
      }
      if (!otherSlotHasPresetFx) {
        audioProcessor.getAudioEngine().getPerformanceRack().clearEffects();
        performanceComponent.refreshRack();
      }
    }

    multiOutMixerComponent.refreshFromSampleMap();
  };
  samplerRackComponent.onAllSlotsCleared = [this](bool anyHadPresetRackEffects) {
    sampleMapComponent.clearSampleMapAndGui(false);
    if (anyHadPresetRackEffects) {
      audioProcessor.getAudioEngine().getPerformanceRack().clearEffects();
      performanceComponent.refreshRack();
    }
    multiOutMixerComponent.refreshFromSampleMap();
  };
  samplerRackComponent.onOpenMixerRequested = [this] {
    headerBar.setViewMode(ViewMode::Mixer);
  };
  samplerRackComponent.onStateChanged = [this] {
    saveStateToProcessor();
    if (headerBar.getCurrentViewMode() == ViewMode::Mixer)
      multiOutMixerComponent.refreshFromSampleMap();
  };

  multiOutMixerComponent.getSampleMapStateCallback = [this] {
    return sampleMapComponent.getState();
  };
  multiOutMixerComponent.onSampleMapModified = [this](const SampleMapState& updatedMap) {
    if (!sampleMapComponent.isEditingLocked()) {
      sampleMapComponent.setState(updatedMap);
      samplerRackComponent.updateActiveSlotSampleMap(updatedMap, sampleMapComponent.getActiveRackSlotId());
    }
    saveStateToProcessor();
  };
  multiOutMixerComponent.getSamplerRackStateCallback = [this] {
    return samplerRackComponent.getState();
  };
  multiOutMixerComponent.onSamplerRackModified = [this](const SamplerRackState& updatedRack) {
    samplerRackComponent.setState(updatedRack);
    syncSampleMapRackContext();
    if (updatedRack.activeEditSlotIndex >= 0
        && updatedRack.activeEditSlotIndex < static_cast<int>(updatedRack.slots.size())) {
      sampleMapComponent.setState(
          updatedRack.slots[static_cast<size_t>(updatedRack.activeEditSlotIndex)].sampleMap);
    } else {
      sampleMapComponent.clearSampleMapAndGui(false);
    }
    saveStateToProcessor();
  };
  multiOutMixerComponent.onStateChanged = [this] {
    saveStateToProcessor();
  };
  multiOutMixerComponent.onOpenSampleMapRequested = [this] {
    headerBar.setViewMode(ViewMode::SampleMap);
  };
  multiOutMixerComponent.onOpenSamplerRackRequested = [this] {
    headerBar.setViewMode(ViewMode::SamplerRack);
  };
  multiOutMixerComponent.onOpenFxRackRequested = [this] {
    headerBar.setViewMode(ViewMode::Performance);
  };

  sampleMapComponent.onOpenFxRackRequested = [this] {
    headerBar.setViewMode(ViewMode::Performance);
  };
  sampleMapComponent.onPresetRackEffectsApplied = [this] {
    performanceComponent.refreshRack();
    saveStateToProcessor();
  };

  sampleMapComponent.onOpenAiKitBuilderRequested = [this] {
    auto dlg = std::make_unique<AiKitBuilderDialog>(
        audioProcessor.getDatabaseManager(),
        [this](const AiKitBuildResult& res) {
          ensureEditableSamplerInstance(res.sampleMap.instrument.instrumentName);
          sampleMapComponent.setState(res.sampleMap);
          samplerRackComponent.updateActiveSlotSampleMap(
              sampleMapComponent.getState(), sampleMapComponent.getActiveRackSlotId());

          auto& rack = audioProcessor.getAudioEngine().getPerformanceRack();
          rack.clearEffects();
          for (const auto& fxSpec : res.effects)
          {
            if (auto fx = rack.addEffect(fxSpec.type))
            {
              for (const auto& [pid, val] : fxSpec.params)
                fx->setParameter(pid, val);
            }
          }
          performanceComponent.refreshRack();
          saveStateToProcessor();
        });

    juce::DialogWindow::LaunchOptions opts;
    opts.dialogTitle = "AI Kit & Preset Builder";
    opts.dialogBackgroundColour = OpenWavLookAndFeel::bgDark;
    opts.content.setOwned(dlg.release());
    opts.content->setSize(640, 320);
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = false;
    opts.componentToCentreAround = this;
    opts.launchAsync();
  };

  recorderComponent.onRecordingSaved = [this](const MediaItem&) {
    tagPanel.refreshTags();
    triggerFilterUpdate();
  };

  recorderComponent.onSendToEditor = [this](const MediaItem& item) {
    tagPanel.refreshTags();
    triggerFilterUpdate();
    audioProcessor.getAudioEngine().loadFile(juce::File(item.filePath), false, true);
    audioProcessor.getAudioEngine().snapshotOriginalForEditing();
    editComponent.setEditorTargetFile(item.filePath, true);
    headerBar.setViewMode(ViewMode::Edit);
  };

  recorderComponent.onSendToSampleMap = [this](const MediaItem& item) {
    tagPanel.refreshTags();
    triggerFilterUpdate();
    addToSampleMapRequested(item);
  };

  recorderComponent.onSendRegionsToSampleMap = [this](const std::vector<RecorderComponent::ExportedRegionMapping>& mappings) {
    tagPanel.refreshTags();
    triggerFilterUpdate();
    for (const auto& m : mappings)
    {
      sampleMapComponent.addSampleWithMapping(m.item, m.rootNote, m.keyLow, m.keyHigh,
                                              m.velLow, m.velHigh, m.roundRobinIndex);
    }
    headerBar.setViewMode(ViewMode::SampleMap);
  };

  recorderComponent.onOpenAudioSettings = [this] {
    if (juce::JUCEApplicationBase::isStandaloneApp()) {
      if (auto* sfw = findParentComponentOfClass<juce::StandaloneFilterWindow>()) {
        if (auto* holder = sfw->getPluginHolder()) {
          holder->showAudioSettingsDialog();
          return;
        }
      }
    }
    juce::AlertWindow::showMessageBoxAsync(
        juce::AlertWindow::InfoIcon, "Audio / Input Settings",
        "In VST3 / AU plugin mode, Audio inputs are routed by your host DAW.",
        "OK");
  };

  waveformTransport.onSlicesGenerated = [this](const std::vector<double>& /*ratios*/) {
    // Slices displayed on main transport bar; auto-mapping to sampler occurs via right-click Auto-Slice
  };

  waveformTransport.onLorisResynthCompleted = [this](const std::vector<ResynthesizedZone>& zones) {
    ensureEditableSamplerInstance("Loris Resynth");
    sampleMapComponent.applyResynthesizedZones(zones);
    headerBar.setViewMode(ViewMode::SampleMap);
  };

  auto indexEditedFile = [this](const juce::File& file) -> MediaItem {
    MediaItem item;
    item.id = juce::String(file.getFullPathName().hashCode64());
    item.filePath = file.getFullPathName();
    item.fileName = file.getFileName();
    item.fileExtension = file.getFileExtension().toLowerCase();
    item.fileSizeBytes = file.getSize();
    item.dateAddedMs = juce::Time::currentTimeMillis();

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    if (std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file)); reader != nullptr)
    {
      item.sampleRate = reader->sampleRate;
      item.numChannels = static_cast<int>(reader->numChannels);
      item.bitDepth = static_cast<int>(reader->bitsPerSample);
      if (reader->sampleRate > 0.0)
        item.durationSeconds = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
    }
    item.precomputeCachedStrings();
    audioProcessor.getDatabaseManager().addOrUpdateItem(item);
    tagPanel.refreshTags();
    triggerFilterUpdate();
    return item;
  };

  editComponent.onSavedToLibrary = [this, indexEditedFile](const juce::File& file) {
    MediaItem item = indexEditedFile(file);
    auto& eng = audioProcessor.getAudioEngine();
    const double total = eng.getTotalLengthSeconds();
    const double startR = eng.getSampleStartRatio();
    const double endR = eng.getSampleEndRatio();
    const bool isPartial = (startR > 0.001 || endR < 0.999);
    cueSheetComponent.logUsage(item.filePath, 0.0, item.durationSeconds, item.durationSeconds,
                               isPartial, "Edit Copy",
                               isPartial ? ("Trimmed from " + juce::String(startR * total, 2) + "s - " + juce::String(endR * total, 2) + "s") : "");
    recorderComponent.notifyFileEditedInEditor(file);
    ToastOverlay::show("Saved edited copy to library: " + file.getFileName());
  };

  editComponent.onSendToSampleMap = [this, indexEditedFile](const juce::File& file) {
    MediaItem item = indexEditedFile(file);
    addToSampleMapRequested(item);
    ToastOverlay::show("Sent to Sample Map: " + file.getFileName());
  };

  editComponent.onSendBackToRecorder = [this, indexEditedFile](const juce::File& editedFile) {
    indexEditedFile(editedFile);
    recorderComponent.notifyFileEditedInEditor(editedFile);
    headerBar.setViewMode(ViewMode::Record);
  };

  cueSheetComponent.onSyncSampleMapRequested = [this] {
    cueSheetComponent.syncFromSampleMap(sampleMapComponent.getState());
  };

  cueSheetComponent.onAuditionCue = [this](const juce::String& filePath, double inSec, double outSec, bool isPartial) {
    juce::File f(filePath);
    if (!f.existsAsFile()) {
      ToastOverlay::show("File not found on disk: " + f.getFileName(), true);
      return;
    }
    auto& eng = audioProcessor.getAudioEngine();
    eng.loadFile(f, false, false);
    const double total = eng.getTotalLengthSeconds();
    if (isPartial && total > 0.0) {
      eng.setSampleRange(juce::jlimit(0.0, 1.0, inSec / total),
                         juce::jlimit(0.0, 1.0, outSec / total));
      eng.setPositionRatio(juce::jlimit(0.0, 1.0, inSec / total));
    }
    eng.play();
  };

  // Broadcast current LookAndFeel theme and colours to all sub-components
  sendLookAndFeelChange();

  triggerFilterUpdate();

  // Restore persisted state for Edit, SampleMap, and layout
  restoreStateFromProcessor();

  if (useFileBrowserLeftPanel)
    fileBrowserPanel.emitDisplayedItems();

  // Trigger startup scan for newly added/modified audio files in existing scan
  // folders
  auto foldersToScan = audioProcessor.getDatabaseManager().getScanFolders();
  if (!foldersToScan.empty()) {
    scanProgressDialog.setSilent(true);
    audioProcessor.getLibraryScanner().startScan(foldersToScan);
  }

  uiReady = true;

  if (juce::JUCEApplicationBase::isStandaloneApp()) {
    if (auto *dw = findParentComponentOfClass<juce::DocumentWindow>()) {
      dw->setAlpha(1.0f);
      dw->setVisible(true);
      dw->toFront(true);
    }
  }

  headerBar.setVisible(true);
  verticalNavRail.setVisible(true);
  tagPanel.setVisible(!useFileBrowserLeftPanel);
  fileBrowserPanel.setVisible(useFileBrowserLeftPanel);
  leftPanelResizer.setVisible(true);
  waveformTransport.setVisible(true);

  resized();
  repaint();

  if (juce::JUCEApplicationBase::isStandaloneApp()) {
    autoEnableNewMidiInputs();
    midiDevicePollTimer.startTimer(1000);
  }

  juce::Component::SafePointer<OpenWavAudioProcessorEditor> safeThis(this);
  juce::MessageManager::callAsync([safeThis] {
    if (safeThis != nullptr)
      safeThis->grabKeyboardFocus();
  });
}

OpenWavAudioProcessorEditor::~OpenWavAudioProcessorEditor() {
  midiDevicePollTimer.stopTimer();
  saveStateToProcessor();
#if JUCE_WINDOWS
  activeEditorPtr = nullptr;
#endif
  audioProcessor.getLibraryScanner().cancelScan();
  audioProcessor.getAudioEngine().stop();
  headerBar.removeListener(this);
  tagPanel.removeListener(this);
  sampleTable.removeListener(this);
  folderBrowser.removeListener(this);
  sampleCloud.removeListener(this);
  tooltipWindow.reset();
  if (auto *dw = findParentComponentOfClass<juce::DocumentWindow>()) {
    dw->setLookAndFeel(nullptr);
  }
  juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
  setLookAndFeel(nullptr);
}

void OpenWavAudioProcessorEditor::LeftPanelResizerBar::paint(
    juce::Graphics &g) {
  g.fillAll(OpenWavLookAndFeel::bgDark);
  g.setColour(OpenWavLookAndFeel::borderColour);
  g.drawVerticalLine(getWidth() / 2, 0.0f, static_cast<float>(getHeight()));

  // Sleek cyan grip handle in vertical center
  g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.7f));
  float cx = getWidth() * 0.5f;
  float cy = getHeight() * 0.5f;
  g.fillRoundedRectangle(cx - 1.5f, cy - 14.0f, 3.0f, 28.0f, 1.5f);
}

void OpenWavAudioProcessorEditor::LeftPanelResizerBar::mouseDown(
    const juce::MouseEvent &e) {
  dragStartX = e.getEventRelativeTo(&owner).x;
  startWidth = owner.tagPanelWidth;
}

void OpenWavAudioProcessorEditor::LeftPanelResizerBar::mouseDrag(
    const juce::MouseEvent &e) {
  int currentX = e.getEventRelativeTo(&owner).x;
  int deltaX = currentX - dragStartX;
  owner.setTagPanelWidth(startWidth + deltaX);
}

void OpenWavAudioProcessorEditor::setTagPanelWidth(int newWidth) {
  int minW = 160;
  int maxW = std::max(minW, std::min(600, getWidth() - 300));
  int clampedW = juce::jlimit(minW, maxW, newWidth);

  if (tagPanelWidth != clampedW) {
    tagPanelWidth = clampedW;
    resized();
    repaint();
  }
}

OpenWavAudioProcessorEditor::MasterKeyboardBar::ClickableDarkKeyboard::ClickableDarkKeyboard(
    juce::MidiKeyboardState& state, Orientation orientation)
    : juce::MidiKeyboardComponent(state, orientation)
{
  setInterceptsMouseClicks(true, true);
  setWantsKeyboardFocus(false);
}

bool OpenWavAudioProcessorEditor::MasterKeyboardBar::ClickableDarkKeyboard::mouseDownOnKey(
    int midiNoteNumber, const juce::MouseEvent& /*e*/)
{
  if (activeMouseNote >= 0 && activeMouseNote != midiNoteNumber)
  {
    if (onMouseNoteOff)
      onMouseNoteOff(activeMouseNote);
  }
  activeMouseNote = midiNoteNumber;
  if (onMouseNoteOn)
    onMouseNoteOn(midiNoteNumber, clickVel);
  // Return false so JUCE does not double-fire state.noteOn / premature state.noteOff
  // on top of handleNoteOn -> triggerNoteOnInternal (which already updates keyboardState).
  return false;
}

bool OpenWavAudioProcessorEditor::MasterKeyboardBar::ClickableDarkKeyboard::mouseDraggedToKey(
    int midiNoteNumber, const juce::MouseEvent& /*e*/)
{
  if (midiNoteNumber != activeMouseNote)
  {
    if (activeMouseNote >= 0 && onMouseNoteOff)
      onMouseNoteOff(activeMouseNote);

    activeMouseNote = midiNoteNumber;
    if (activeMouseNote >= 0 && onMouseNoteOn)
      onMouseNoteOn(activeMouseNote, clickVel);
  }
  return false;
}

void OpenWavAudioProcessorEditor::MasterKeyboardBar::ClickableDarkKeyboard::mouseUpOnKey(
    int midiNoteNumber, const juce::MouseEvent& /*e*/)
{
  if (activeMouseNote >= 0 && onMouseNoteOff)
    onMouseNoteOff(activeMouseNote);
  else if (midiNoteNumber >= 0 && onMouseNoteOff)
    onMouseNoteOff(midiNoteNumber);
  activeMouseNote = -1;
}

void OpenWavAudioProcessorEditor::MasterKeyboardBar::ClickableDarkKeyboard::drawWhiteNote(
    int midiNoteNumber, juce::Graphics& g, juce::Rectangle<float> area,
    bool isDown, bool isOver, juce::Colour lineColour, juce::Colour textColour)
{
  const auto keyRect = area.reduced(0.6f, 0.0f);
  const float cornerR = 3.0f;

  // Build rounded-bottom key path
  juce::Path keyPath;
  keyPath.addRoundedRectangle(keyRect.getX(), keyRect.getY(),
                              keyRect.getWidth(), keyRect.getHeight() - 1.0f,
                              cornerR, cornerR, false, false, true, true);

  if (isDown)
  {
    juce::ColourGradient downGrad(OpenWavLookAndFeel::accentCyan.brighter(0.18f), keyRect.getX(), keyRect.getY(),
                                  OpenWavLookAndFeel::accentCyan.darker(0.32f), keyRect.getX(), keyRect.getBottom(), false);
    g.setGradientFill(downGrad);
    g.fillPath(keyPath);
  }
  else
  {
    const auto topCol = isOver ? juce::Colour(68, 78, 94) : juce::Colour(52, 58, 70);
    const auto midCol = isOver ? juce::Colour(52, 60, 74) : juce::Colour(38, 43, 52);
    const auto botCol = isOver ? juce::Colour(40, 46, 58) : juce::Colour(26, 30, 37);
    juce::ColourGradient grad(topCol, keyRect.getX(), keyRect.getY(),
                              botCol, keyRect.getX(), keyRect.getBottom(), false);
    grad.addColour(0.55, midCol);
    g.setGradientFill(grad);
    g.fillPath(keyPath);

    // Subtle keybed lip shadow along bottom
    g.setColour(juce::Colours::white.withAlpha(isOver ? 0.12f : 0.06f));
    g.drawHorizontalLine(static_cast<int>(keyRect.getBottom() - 2.5f),
                         keyRect.getX() + 2.0f, keyRect.getRight() - 2.0f);

    // Soft overhang shadow at top edge (beneath felt strip)
    juce::ColourGradient topShadow(juce::Colours::black.withAlpha(0.45f), keyRect.getX(), keyRect.getY(),
                                   juce::Colours::transparentBlack, keyRect.getX(), keyRect.getY() + 10.0f, false);
    g.setGradientFill(topShadow);
    g.fillRect(keyRect.getX(), keyRect.getY(), keyRect.getWidth(), 10.0f);
  }

  g.setColour(isDown ? OpenWavLookAndFeel::accentCyan.brighter(0.35f) : lineColour.withAlpha(0.9f));
  g.strokePath(keyPath, juce::PathStrokeType(1.0f));

  const juce::String text = getWhiteNoteText(midiNoteNumber);
  if (text.isNotEmpty())
  {
    g.setColour(isDown ? juce::Colours::black.withAlpha(0.88f) : textColour.withAlpha(0.85f));
    g.setFont(juce::Font(juce::FontOptions(juce::jmin(11.0f, area.getWidth() * 0.46f)).withStyle("Bold")));
    g.drawText(text, area.withTrimmedBottom(5.0f), juce::Justification::centredBottom, false);
  }
}

void OpenWavAudioProcessorEditor::MasterKeyboardBar::ClickableDarkKeyboard::drawBlackNote(
    int /*midiNoteNumber*/, juce::Graphics& g, juce::Rectangle<float> area,
    bool isDown, bool isOver, juce::Colour /*noteFillColour*/)
{
  // Grounded drop shadow below sharp/flat key
  if (!isDown)
  {
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(area.translated(0.0f, 2.5f).expanded(0.5f, 0.0f), 3.0f);
  }

  const auto keyRect = area.reduced(0.5f, 0.0f);
  const float cornerR = 3.0f;

  if (isDown)
  {
    juce::ColourGradient downGrad(OpenWavLookAndFeel::accentCyan.brighter(0.25f), keyRect.getX(), keyRect.getY(),
                                  OpenWavLookAndFeel::accentCyan.darker(0.25f), keyRect.getX(), keyRect.getBottom(), false);
    g.setGradientFill(downGrad);
    g.fillRoundedRectangle(keyRect, cornerR);
    g.setColour(OpenWavLookAndFeel::accentCyan.brighter(0.45f));
    g.drawRoundedRectangle(keyRect.reduced(0.5f), cornerR, 1.1f);
  }
  else
  {
    const auto topCol = isOver ? juce::Colour(54, 62, 76) : juce::Colour(30, 34, 42);
    const auto botCol = isOver ? juce::Colour(32, 38, 48) : juce::Colour(14, 16, 21);
    juce::ColourGradient grad(topCol, keyRect.getX(), keyRect.getY(),
                              botCol, keyRect.getX(), keyRect.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRoundedRectangle(keyRect, cornerR);

    // Subtle key-top bevel face
    auto bevel = keyRect.reduced(2.0f, 1.5f).withTrimmedBottom(6.0f);
    if (bevel.getHeight() > 6.0f && bevel.getWidth() > 4.0f)
    {
      g.setColour(juce::Colours::white.withAlpha(isOver ? 0.14f : 0.07f));
      g.drawRoundedRectangle(bevel, 2.0f, 0.8f);
    }

    g.setColour(isOver ? OpenWavLookAndFeel::accentCyan.withAlpha(0.55f)
                       : juce::Colour(70, 78, 94).withAlpha(0.65f));
    g.drawRoundedRectangle(keyRect.reduced(0.5f), cornerR, 1.0f);
  }
}

OpenWavAudioProcessorEditor::MasterKeyboardBar::MasterKeyboardBar(OpenWavAudioProcessor& processor, AudioEngine& engine)
    : audioProcessor(processor),
      audioEngine(engine),
      keyboard(engine.getKeyboardState(), juce::MidiKeyboardComponent::horizontalKeyboard)
{
  setInterceptsMouseClicks(true, true);

  keyboard.setOctaveForMiddleC(4);
  keyboard.setLowestVisibleKey(lowestVisibleNote);
  keyboard.setKeyWidth(22.0f);
  keyboard.setVelocity(100.0f / 127.0f, false);
  keyboard.setClickVelocity(100.0f / 127.0f);
  keyboard.setMidiChannel(1);
  keyboard.setAvailableRange(0, 127);
  keyboard.setColour(juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour(44, 49, 59));
  keyboard.setColour(juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour(18, 20, 25));
  keyboard.setColour(juce::MidiKeyboardComponent::keySeparatorLineColourId, OpenWavLookAndFeel::borderColour);
  keyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, OpenWavLookAndFeel::accentCyan);
  keyboard.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.28f));
  keyboard.setColour(juce::MidiKeyboardComponent::textLabelColourId, OpenWavLookAndFeel::textSecondary);
  keyboard.setColour(juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, OpenWavLookAndFeel::bgCard);
  keyboard.setColour(juce::MidiKeyboardComponent::upDownButtonArrowColourId, OpenWavLookAndFeel::accentCyan);
  keyboard.setScrollButtonWidth(22);

  keyboard.onMouseNoteOn = [this](int noteNumber, float velocity) {
    audioProcessor.handleNoteOn(&audioEngine.getKeyboardState(), activeClickChannel, noteNumber, velocity);
  };
  keyboard.onMouseNoteOff = [this](int noteNumber) {
    audioProcessor.handleNoteOff(&audioEngine.getKeyboardState(), activeClickChannel, noteNumber, 0.0f);
  };
  addAndMakeVisible(keyboard);

  titleLabel.setText("MASTER KEYBOARD", juce::dontSendNotification);
  titleLabel.setFont(OpenWavLookAndFeel::getTitleFont(12.0f));
  titleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
  addAndMakeVisible(titleLabel);

  auto styleDarkBtn = [](juce::TextButton& b) {
    b.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::bgCard);
    b.setColour(juce::TextButton::buttonOnColourId, OpenWavLookAndFeel::bgHover);
    b.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::accentCyan);
    b.setColour(juce::TextButton::textColourOnId, OpenWavLookAndFeel::textPrimary);
  };

  styleDarkBtn(octDownBtn);
  octDownBtn.setTooltip("Shift keyboard down one octave");
  octDownBtn.onClick = [this] { shiftOctave(-12); };
  addAndMakeVisible(octDownBtn);

  styleDarkBtn(octUpBtn);
  octUpBtn.setTooltip("Shift keyboard up one octave");
  octUpBtn.onClick = [this] { shiftOctave(12); };
  addAndMakeVisible(octUpBtn);

  rangeLabel.setJustificationType(juce::Justification::centred);
  rangeLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
  rangeLabel.setFont(juce::Font(juce::FontOptions(11.5f)));
  addAndMakeVisible(rangeLabel);

  velLabel.setText("Vel", juce::dontSendNotification);
  velLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
  velLabel.setFont(juce::Font(juce::FontOptions(11.5f)));
  addAndMakeVisible(velLabel);

  velSlider.setSliderStyle(juce::Slider::LinearHorizontal);
  velSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 34, 18);
  velSlider.setRange(1.0, 127.0, 1.0);
  velSlider.setValue(100.0, juce::dontSendNotification);
  velSlider.setColour(juce::Slider::trackColourId, OpenWavLookAndFeel::accentCyan);
  velSlider.setColour(juce::Slider::backgroundColourId, OpenWavLookAndFeel::bgCard);
  velSlider.setColour(juce::Slider::thumbColourId, OpenWavLookAndFeel::textPrimary);
  velSlider.setColour(juce::Slider::textBoxTextColourId, OpenWavLookAndFeel::textPrimary);
  velSlider.setColour(juce::Slider::textBoxBackgroundColourId, OpenWavLookAndFeel::bgCard);
  velSlider.setColour(juce::Slider::textBoxOutlineColourId, OpenWavLookAndFeel::borderColour);
  velSlider.setTooltip("Click velocity for the Master Keyboard (1-127)");
  velSlider.onValueChange = [this] {
    const float v = static_cast<float>(velSlider.getValue()) / 127.0f;
    keyboard.setVelocity(v, false);
    keyboard.setClickVelocity(v);
  };
  addAndMakeVisible(velSlider);

  chLabel.setText("MIDI Ch", juce::dontSendNotification);
  chLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
  chLabel.setFont(juce::Font(juce::FontOptions(11.5f)));
  addAndMakeVisible(chLabel);

  for (int ch = 1; ch <= 16; ++ch)
    chCombo.addItem("Ch " + juce::String(ch), ch);
  chCombo.setSelectedId(1, juce::dontSendNotification);
  chCombo.setColour(juce::ComboBox::backgroundColourId, OpenWavLookAndFeel::bgCard);
  chCombo.setColour(juce::ComboBox::textColourId, OpenWavLookAndFeel::textPrimary);
  chCombo.setColour(juce::ComboBox::outlineColourId, OpenWavLookAndFeel::borderColour);
  chCombo.setColour(juce::ComboBox::arrowColourId, OpenWavLookAndFeel::textSecondary);
  chCombo.setTooltip("MIDI output channel for Master Keyboard notes");
  chCombo.onChange = [this] {
    activeClickChannel = juce::jlimit(1, 16, chCombo.getSelectedId());
    keyboard.setMidiChannel(activeClickChannel);
  };
  addAndMakeVisible(chCombo);

  styleDarkBtn(panicBtn);
  panicBtn.setTooltip("Stop all active notes (All Notes Off)");
  panicBtn.onClick = [this] {
    audioEngine.getKeyboardState().allNotesOff(0);
    audioEngine.stopAllZoneVoices(true);
  };
  addAndMakeVisible(panicBtn);

  updateRangeLabel();
}

void OpenWavAudioProcessorEditor::MasterKeyboardBar::shiftOctave(int delta)
{
  userShiftedOctave = true;
  lowestVisibleNote = juce::jlimit(0, 96, lowestVisibleNote + delta);
  keyboard.setLowestVisibleKey(lowestVisibleNote);
  updateRangeLabel();
}

void OpenWavAudioProcessorEditor::MasterKeyboardBar::updateRangeLabel()
{
  const juce::String low = juce::MidiMessage::getMidiNoteName(lowestVisibleNote, true, true, 4);
  const int approxTop = juce::jmin(127, lowestVisibleNote + 48);
  const juce::String high = juce::MidiMessage::getMidiNoteName(approxTop, true, true, 4);
  rangeLabel.setText(low + " - " + high, juce::dontSendNotification);
}

void OpenWavAudioProcessorEditor::MasterKeyboardBar::paint(juce::Graphics& g)
{
  auto bounds = getLocalBounds();
  g.fillAll(OpenWavLookAndFeel::bgDark.darker(0.25f));

  // Header gradient strip
  auto header = bounds.removeFromTop(34);
  juce::ColourGradient hdrGrad(OpenWavLookAndFeel::bgHeader.brighter(0.08f), 0.0f, 0.0f,
                               OpenWavLookAndFeel::bgDark, 0.0f, static_cast<float>(header.getBottom()), false);
  g.setGradientFill(hdrGrad);
  g.fillRect(header);

  // Subtle top cyan accent trim
  g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.55f));
  g.drawLine(0.0f, 0.5f, static_cast<float>(bounds.getWidth()), 0.5f, 1.5f);

  // Range pill background
  const auto pillArea = rangeLabel.getBounds().toFloat().expanded(3.0f, 1.0f);
  g.setColour(OpenWavLookAndFeel::bgCard);
  g.fillRoundedRectangle(pillArea, 4.0f);
  g.setColour(OpenWavLookAndFeel::borderColour);
  g.drawRoundedRectangle(pillArea, 4.0f, 1.0f);

  // Boutique controller felt strip right above keys
  g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.32f));
  g.fillRect(bounds.getX() + 4, bounds.getY(), bounds.getWidth() - 8, 2);

  // Recessed keybed border
  auto bed = bounds.reduced(4, 3).toFloat();
  g.setColour(juce::Colour(12, 14, 18));
  g.fillRoundedRectangle(bed, 4.0f);
  g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.85f));
  g.drawRoundedRectangle(bed, 4.0f, 1.0f);
}

void OpenWavAudioProcessorEditor::MasterKeyboardBar::resized()
{
  auto area = getLocalBounds();
  auto header = area.removeFromTop(34).reduced(10, 5);

  titleLabel.setBounds(header.removeFromLeft(138));
  header.removeFromLeft(8);

  octDownBtn.setBounds(header.removeFromLeft(46));
  header.removeFromLeft(6);
  rangeLabel.setBounds(header.removeFromLeft(74));
  header.removeFromLeft(6);
  octUpBtn.setBounds(header.removeFromLeft(46));
  header.removeFromLeft(16);

  velLabel.setBounds(header.removeFromLeft(26));
  velSlider.setBounds(header.removeFromLeft(128));
  header.removeFromLeft(14);

  chLabel.setBounds(header.removeFromLeft(50));
  chCombo.setBounds(header.removeFromLeft(72));

  panicBtn.setBounds(header.removeFromRight(62));

  // Scale white key width smoothly to fit comfortably across wide windows
  const auto kbArea = area.reduced(5, 4);
  const float idealKeyW = juce::jlimit(18.0f, 32.0f, static_cast<float>(kbArea.getWidth()) / 36.0f);
  keyboard.setKeyWidth(idealKeyW);
  keyboard.setBounds(kbArea);

  // Keep C4 (MIDI 60, Middle C) centered until the user shifts octaves manually
  if (!userShiftedOctave && kbArea.getWidth() > 100)
  {
    const float visibleWhiteKeys = static_cast<float>(kbArea.getWidth() - 44) / idealKeyW;
    const int octavesBelow = juce::jlimit(1, 3, static_cast<int>(std::round((visibleWhiteKeys * 0.5f) / 7.0f)));
    const int centeredLowest = juce::jlimit(0, 96, 60 - octavesBelow * 12);
    if (centeredLowest != lowestVisibleNote)
    {
      lowestVisibleNote = centeredLowest;
      keyboard.setLowestVisibleKey(lowestVisibleNote);
      updateRangeLabel();
    }
  }
}

void OpenWavAudioProcessorEditor::triggerExitSequence() {
  if (isExiting)
    return;
  isExiting = true;
  audioProcessor.getAudioEngine().stop();
  audioProcessor.getLibraryScanner().cancelScan();
  repaint();

  juce::MessageManager::callAsync([] {
    if (auto *app = juce::JUCEApplicationBase::getInstance())
      app->systemRequestedQuit();
  });
}

void OpenWavAudioProcessorEditor::paint(juce::Graphics &g) {
  g.fillAll(OpenWavLookAndFeel::bgDark);
}

void OpenWavAudioProcessorEditor::paintOverChildren(juce::Graphics &g) {
  if (isExiting) {
    g.fillAll(juce::Colours::darkgrey.withAlpha(0.85f));
    g.setColour(OpenWavLookAndFeel::textPrimary);
    g.setFont(OpenWavLookAndFeel::getTitleFont(22.0f));
    g.drawText("Closing OpenWav Media Browser...", getLocalBounds(),
               juce::Justification::centred, true);
  }
}

void OpenWavAudioProcessorEditor::resized() {
  if (!uiReady) {
    headerBar.setVisible(false);
    verticalNavRail.setVisible(false);
    tagPanel.setVisible(false);
    fileBrowserPanel.setVisible(false);
    leftPanelResizer.setVisible(false);
    sampleTable.setVisible(false);
    folderBrowser.setVisible(false);
    sampleCloud.setVisible(false);
    librariesComponent.setVisible(false);
    recorderComponent.setVisible(false);
    analysisComponent.setVisible(false);
    editComponent.setVisible(false);
    sampleMapComponent.setVisible(false);
    waveformTransport.setVisible(false);
    recallPads.setVisible(false);
    masterKeyboardBar.setVisible(false);
    return;
  }

  auto area = getLocalBounds();

  headerBar.setBounds(area.removeFromTop(54));
  verticalNavRail.setVisible(true);
  verticalNavRail.setBounds(area.removeFromLeft(VerticalNavRailComponent::RailWidth));
  auto mode = headerBar.getCurrentViewMode();
  const bool showMasterKeyboard =
      (mode == ViewMode::SamplerRack || mode == ViewMode::Performance || mode == ViewMode::Mixer);
  waveformTransport.setVisible(!showMasterKeyboard);
  recallPads.setVisible(!showMasterKeyboard);
  masterKeyboardBar.setVisible(showMasterKeyboard);

  if (showMasterKeyboard) {
    int kbHeight = juce::jlimit(156, 200, static_cast<int>(area.getHeight() * 0.24f));
    masterKeyboardBar.setBounds(area.removeFromBottom(kbHeight));
  } else {
    recallPads.setBounds(area.removeFromBottom(80));
    int transportH = juce::jlimit(180, 280, static_cast<int>(area.getHeight() * 0.26f));
    waveformTransport.setBounds(area.removeFromBottom(transportH));
  }

  const bool showTagPanel =
      (mode == ViewMode::List || mode == ViewMode::Folders || mode == ViewMode::Cloud);
  const bool showLeftTags = showTagPanel && !useFileBrowserLeftPanel;
  const bool showLeftFiles = showTagPanel && useFileBrowserLeftPanel;
  tagPanel.setVisible(showLeftTags);
  fileBrowserPanel.setVisible(showLeftFiles);
  leftPanelResizer.setVisible(showTagPanel);

  if (showTagPanel) {
    // Left Split View with Resizer Bar
    int currentTagWidth =
        juce::jlimit(160, std::max(160, area.getWidth() - 300), tagPanelWidth);
    auto leftPanelArea = area.removeFromLeft(currentTagWidth);
    if (showLeftFiles)
      fileBrowserPanel.setBounds(leftPanelArea);
    else
      tagPanel.setBounds(leftPanelArea);
    leftPanelResizer.setBounds(area.removeFromLeft(6));
  }

  sampleTable.setVisible(false);
  folderBrowser.setVisible(false);
  sampleCloud.setVisible(false);
  librariesComponent.setVisible(false);
  communityLibrariesComponent.setVisible(false);
  recorderComponent.setVisible(false);
  analysisComponent.setVisible(false);
  editComponent.setVisible(false);
  sampleMapComponent.setVisible(false);
  samplerRackComponent.setVisible(false);
  performanceComponent.setVisible(false);
  multiOutMixerComponent.setVisible(false);
  cueSheetComponent.setVisible(false);

  if (mode == ViewMode::Cloud) {
    sampleCloud.setVisible(true);
    sampleCloud.setTransform(juce::AffineTransform());
    sampleCloud.setBounds(area);
  } else if (mode == ViewMode::Folders) {
    folderBrowser.setVisible(true);
    folderBrowser.setBounds(area);
  } else if (mode == ViewMode::Libraries) {
    librariesComponent.setVisible(true);
    librariesComponent.setBounds(area);
  } else if (mode == ViewMode::Community) {
    communityLibrariesComponent.setVisible(true);
    communityLibrariesComponent.setBounds(area);
  } else if (mode == ViewMode::Record) {
    recorderComponent.setVisible(true);
    recorderComponent.setBounds(area);
  } else if (mode == ViewMode::Analysis) {
    analysisComponent.setVisible(true);
    analysisComponent.setBounds(area);
  } else if (mode == ViewMode::Edit) {
    editComponent.setVisible(true);
    editComponent.setBounds(area);
  } else if (mode == ViewMode::SampleMap) {
    sampleMapComponent.setVisible(true);
    sampleMapComponent.setBounds(area);
  } else if (mode == ViewMode::SamplerRack) {
    samplerRackComponent.setVisible(true);
    samplerRackComponent.setBounds(area);
  } else if (mode == ViewMode::Performance) {
    performanceComponent.setVisible(true);
    performanceComponent.setBounds(area);
  } else if (mode == ViewMode::Mixer) {
    multiOutMixerComponent.setVisible(true);
    multiOutMixerComponent.setBounds(area);
  } else if (mode == ViewMode::CueSheet) {
    cueSheetComponent.setVisible(true);
    cueSheetComponent.setBounds(area);
  } else // ViewMode::List
  {
    sampleTable.setVisible(true);
    sampleTable.setBounds(area);
  }

  if (showMasterKeyboard)
    masterKeyboardBar.toFront(false);
  else
    waveformTransport.toFront(false);

  commandPalette.setBounds(getLocalBounds());
  if (commandPalette.isVisible())
    commandPalette.toFront(false);
  toastOverlay.setBounds(getLocalBounds());
  toastOverlay.toFront(false);
}

void OpenWavAudioProcessorEditor::searchTextChanged(
    const juce::String & /*newText*/) {
  startTimer(200); // 200 ms debounce
}

void OpenWavAudioProcessorEditor::searchBarUpPressed() {
  if (headerBar.getCurrentViewMode() == ViewMode::Folders)
    folderBrowser.moveSelection(-1);
  else
    sampleTable.moveSelection(-1);
}

void OpenWavAudioProcessorEditor::searchBarDownPressed() {
  if (headerBar.getCurrentViewMode() == ViewMode::Folders)
    folderBrowser.moveSelection(1);
  else
    sampleTable.moveSelection(1);
}

void OpenWavAudioProcessorEditor::timerCallback() {
  stopTimer();
  triggerFilterUpdate();
}

void OpenWavAudioProcessorEditor::formatFilterChanged(
    const juce::String & /*extension*/) {
  triggerFilterUpdate();
}

void OpenWavAudioProcessorEditor::sampleTypeFilterChanged(
    SampleTypeFilter filter) {
  headerBar.setSelectedSampleType(filter, false);
  tagPanel.setSampleTypeFilter(filter, false);
  triggerFilterUpdate();
}

void OpenWavAudioProcessorEditor::addFolderRequested() {
  auto chooser = std::make_shared<juce::FileChooser>(
      "Select Audio Folder to Scan...",
      juce::File::getSpecialLocation(juce::File::userHomeDirectory), "*", true);

  juce::Component::SafePointer<OpenWavAudioProcessorEditor> safeThis(this);
  chooser->launchAsync(
      juce::FileBrowserComponent::openMode |
          juce::FileBrowserComponent::canSelectDirectories |
          juce::FileBrowserComponent::canSelectMultipleItems,
      [safeThis, chooser](const juce::FileChooser &fc) {
        if (safeThis == nullptr)
          return;
        auto results = fc.getResults();
        if (results.isEmpty()) {
          auto single = fc.getResult();
          if (single != juce::File())
            results.add(single);
        }

        std::vector<juce::String> foldersToScan;

        for (const auto &fileOrDir : results) {
          juce::File dir = fileOrDir.isDirectory()
                                ? fileOrDir
                                : fileOrDir.getParentDirectory();
          if (dir.exists() && dir.isDirectory()) {
            juce::String folderPath = dir.getFullPathName();
            if (std::find(foldersToScan.begin(), foldersToScan.end(),
                          folderPath) == foldersToScan.end()) {
              foldersToScan.push_back(folderPath);
              safeThis->audioProcessor.getDatabaseManager().addScanFolder(folderPath);
            }
          }
        }

        safeThis->tagPanel.refreshFolders();
        if (safeThis->headerBar.getCurrentViewMode() == ViewMode::Folders) {
          safeThis->folderBrowser.setFilteredItems(
              safeThis->sampleTable.getDisplayedItems(),
              safeThis->headerBar.getSearchText(),
              safeThis->tagPanel.getFavoritesOnly());
        }

        if (!foldersToScan.empty()) {
          safeThis->scanProgressDialog.setSilent(false);
          safeThis->audioProcessor.getLibraryScanner().startScan(foldersToScan);
        }
      });
}

void OpenWavAudioProcessorEditor::rescanRequested() {
  auto folders = audioProcessor.getDatabaseManager().getScanFolders();
  if (!folders.empty()) {
    scanProgressDialog.setSilent(false);
    audioProcessor.getLibraryScanner().startScan(folders);
  } else {
    addFolderRequested();
  }
}

void OpenWavAudioProcessorEditor::panicRequested() {
  audioProcessor.panicAll();
  ToastOverlay::show("Panic: all sounds & MIDI cleared");
}

void OpenWavAudioProcessorEditor::settingsRequested() {
  juce::PopupMenu menu;

  juce::PopupMenu colourSubMenu;
  colourSubMenu.addItem(10, "Cyan (Default #00C8DC)");
  colourSubMenu.addItem(11, "Electric Blue (#008CFF)");
  colourSubMenu.addItem(12, "Neon Purple (#A040FF)");
  colourSubMenu.addItem(13, "Emerald Green (#00E676)");
  colourSubMenu.addItem(14, "Sunset Amber (#FFAB00)");
  colourSubMenu.addItem(15, "Crimson Red (#FF3D00)");
  colourSubMenu.addSeparator();
  colourSubMenu.addItem(16, "Custom Colour Picker...");
  colourSubMenu.addItem(17, "Reset to Theme Default");

  menu.addSubMenu("Primary UI Colour", colourSubMenu);

  juce::PopupMenu scaleSubMenu;
  float curScale = audioProcessor.getDatabaseManager().getUiScale();
  int curPercent = juce::roundToInt(curScale * 100.0f);

  scaleSubMenu.addItem(30, "Increase Size (+10%)    [Cmd/Ctrl +]",
                       curScale < 2.0f);
  scaleSubMenu.addItem(31, "Decrease Size (-10%)    [Cmd/Ctrl -]",
                       curScale > 0.70f);
  scaleSubMenu.addItem(32, "Reset Size (100%)       [Cmd/Ctrl 0]",
                       std::abs(curScale - 1.0f) >= 0.02f);
  scaleSubMenu.addSeparator();

  scaleSubMenu.addItem(40, "80% (Compact)", true, curPercent == 80);
  scaleSubMenu.addItem(41, "90%", true, curPercent == 90);
  scaleSubMenu.addItem(42, "100% (Default)", true, curPercent == 100);
  scaleSubMenu.addItem(43, "110%", true, curPercent == 110);
  scaleSubMenu.addItem(44, "125% (Large)", true, curPercent == 125);
  scaleSubMenu.addItem(45, "150% (Extra Large)", true, curPercent == 150);
  scaleSubMenu.addItem(46, "175%", true, curPercent == 175);
  scaleSubMenu.addItem(47, "200% (Maximum)", true, curPercent == 200);

  menu.addSubMenu(TRANS("Text & UI Scaling"), scaleSubMenu);

  // Language submenu (English default + built-in + custom community packs)
  const auto availableLanguages = LocalizationManager::instance().getAvailableLanguages();
  const juce::String curLang = audioProcessor.getDatabaseManager().getLanguageCode();
  juce::PopupMenu langMenu;
  for (int i = 0; i < static_cast<int>(availableLanguages.size()); ++i)
  {
    const auto& entry = availableLanguages[static_cast<size_t>(i)];
    langMenu.addItem(3000 + i, entry.displayName, true, curLang == entry.code);
  }
  langMenu.addSeparator();
  langMenu.addItem(3500, TRANS("Export Translation Template..."));
  langMenu.addItem(3501, TRANS("Open Languages Folder"));
  menu.addSubMenu(TRANS("Language"), langMenu);

  juce::PopupMenu leftPanelMenu;
  leftPanelMenu.addItem(50, TRANS("Tag Panel"), true, !useFileBrowserLeftPanel);
  leftPanelMenu.addItem(51, TRANS("File Browser (Default)"), true, useFileBrowserLeftPanel);
  menu.addSubMenu(TRANS("Left Panel"), leftPanelMenu);
  menu.addItem(52, TRANS("Reverse 3D Cloud Drag"), true, sampleCloud.isReverse3DDrag());
  menu.addItem(53, TRANS("Re-check Path Tags"));

  menu.addSeparator();
  menu.addItem(22, TRANS("Quick Command Palette... (Cmd/Ctrl+K)"));
  menu.addItem(21, TRANS("Keyboard Shortcuts..."));
  menu.addSeparator();
  menu.addItem(20, TRANS("LocalSend..."));
  menu.addSeparator();
  menu.addItem(3, TRANS("Audio / MIDI Device Settings..."));

  const auto midiInputs = juce::MidiInput::getAvailableDevices();
  const auto midiOutputs = juce::MidiOutput::getAvailableDevices();
  if (juce::JUCEApplicationBase::isStandaloneApp()) {
    if (auto *sfw = findParentComponentOfClass<juce::StandaloneFilterWindow>()) {
      if (auto *holder = sfw->getPluginHolder()) {
        juce::PopupMenu midiInMenu;
        if (midiInputs.isEmpty()) {
          midiInMenu.addItem(0, "(No MIDI inputs found)", false);
        } else {
          for (int i = 0; i < midiInputs.size(); ++i) {
            bool enabled = holder->deviceManager.isMidiInputDeviceEnabled(midiInputs[i].identifier);
            midiInMenu.addItem(1000 + i, midiInputs[i].name, true, enabled);
          }
        }
        menu.addSubMenu(TRANS("MIDI Input Devices"), midiInMenu);

        juce::PopupMenu midiOutMenu;
        const auto currentOutId = audioProcessor.getMidiOutputDeviceId();
        midiOutMenu.addItem(2000, "None", true, currentOutId.isEmpty());
        for (int i = 0; i < midiOutputs.size(); ++i) {
          midiOutMenu.addItem(2001 + i, midiOutputs[i].name, true, currentOutId == midiOutputs[i].identifier);
        }
        menu.addSubMenu(TRANS("MIDI Output Device"), midiOutMenu);
      }
    }
  }

  menu.addSeparator();
  menu.addItem(4, TRANS("Reset All Library Data..."));
  menu.addSeparator();
  menu.addItem(5, TRANS("About OWMB..."));

  menu.showMenuAsync(
      juce::PopupMenu::Options()
          .withTargetComponent(&verticalNavRail.getSettingsButton())
          .withPreferredPopupDirection(juce::PopupMenu::Options::PopupDirection::upwards)
          .withStandardItemHeight(28),
      [this, midiInputs, midiOutputs](int result) {
    auto applyColour = [this](juce::Colour c, const juce::String &hexStr) {
      OpenWavLookAndFeel::setPrimaryColour(c);
      audioProcessor.getDatabaseManager().setPrimaryColourHex(hexStr);
      lookAndFeel.updateColors();
      sendLookAndFeelChange();
      repaint();
    };

    if (result == 22) {
      commandPalette.open();
      return;
    }
    if (result == 10) // Cyan
      applyColour(juce::Colour::fromRGB(0, 200, 220), "#ff00c8dc");
    else if (result == 11) // Electric Blue
      applyColour(juce::Colour::fromRGB(0, 140, 255), "#ff008cff");
    else if (result == 12) // Neon Purple
      applyColour(juce::Colour::fromRGB(160, 64, 255), "#ffa040ff");
    else if (result == 13) // Emerald Green
      applyColour(juce::Colour::fromRGB(0, 230, 118), "#ff00e676");
    else if (result == 14) // Sunset Amber
      applyColour(juce::Colour::fromRGB(255, 171, 0), "#ffffab00");
    else if (result == 15) // Crimson Red
      applyColour(juce::Colour::fromRGB(255, 61, 0), "#ffff3d00");
    else if (result == 17) // Reset to Default
    {
      OpenWavLookAndFeel::resetPrimaryColour();
      audioProcessor.getDatabaseManager().setPrimaryColourHex("");
      lookAndFeel.updateColors();
      sendLookAndFeelChange();
      repaint();
    } else if (result == 16) // Custom Colour Picker...
    {
      auto *selector =
          new juce::ColourSelector(juce::ColourSelector::showColourAtTop |
                                   juce::ColourSelector::showSliders |
                                   juce::ColourSelector::showColourspace);
      selector->setCurrentColour(OpenWavLookAndFeel::accentCyan);
      selector->setSize(340, 300);

      class ColourPickerWindow : public juce::DialogWindow,
                                 public juce::ChangeListener {
      public:
        ColourPickerWindow(juce::ColourSelector *selectorComp,
                           std::function<void(juce::Colour)> onColor)
            : DialogWindow("Custom Primary UI Colour",
                           OpenWavLookAndFeel::bgDark, true, true),
              onColor(onColor), selector(selectorComp) {
          setContentOwned(selectorComp, true);
          selectorComp->addChangeListener(this);
          setUsingNativeTitleBar(true);
          setResizable(false, false);
          centreWithSize(getWidth(), getHeight());
          setVisible(true);
        }

        void closeButtonPressed() override { setVisible(false); }

        void changeListenerCallback(juce::ChangeBroadcaster *) override {
          if (selector && onColor)
            onColor(selector->getCurrentColour());
        }

      private:
        std::function<void(juce::Colour)> onColor;
        juce::ColourSelector *selector;
      };

      new ColourPickerWindow(selector, [applyColour](juce::Colour newC) {
        applyColour(newC, newC.toString());
      });
    } else if (result == 30) // Increase (+10%)
    {
      applyUiScale(audioProcessor.getDatabaseManager().getUiScale() + 0.10f);
    } else if (result == 31) // Decrease (-10%)
    {
      applyUiScale(audioProcessor.getDatabaseManager().getUiScale() - 0.10f);
    } else if (result == 32) // Reset (100%)
    {
      applyUiScale(1.0f);
    } else if (result == 40) // 80%
    {
      applyUiScale(0.80f);
    } else if (result == 41) // 90%
    {
      applyUiScale(0.90f);
    } else if (result == 42) // 100%
    {
      applyUiScale(1.00f);
    } else if (result == 43) // 110%
    {
      applyUiScale(1.10f);
    } else if (result == 44) // 125%
    {
      applyUiScale(1.25f);
    } else if (result == 45) // 150%
    {
      applyUiScale(1.50f);
    } else if (result == 46) // 175%
    {
      applyUiScale(1.75f);
    } else if (result == 47) // 200%
    {
      applyUiScale(2.00f);
    } else if (result == 50) // Left Panel: Tag Panel
    {
      useFileBrowserLeftPanel = false;
      audioProcessor.getDatabaseManager().setUseFileBrowserLeftPanel(false);
      sampleTable.clearExternalItems();
      triggerFilterUpdate();
      resized();
      repaint();
    } else if (result == 51) // Left Panel: File Browser
    {
      useFileBrowserLeftPanel = true;
      audioProcessor.getDatabaseManager().setUseFileBrowserLeftPanel(true);
      fileBrowserPanel.emitDisplayedItems();
      resized();
      repaint();
    } else if (result == 52) // Reverse 3D Cloud Drag
    {
      const bool nextVal = !sampleCloud.isReverse3DDrag();
      sampleCloud.setReverse3DDrag(nextVal);
      audioProcessor.getDatabaseManager().setReverse3DDrag(nextVal);
      ToastOverlay::show(nextVal ? "3D Cloud Drag: Reversed" : "3D Cloud Drag: Normal");
    } else if (result == 53) // Re-check Path Tags
    {
      const int updated = audioProcessor.getDatabaseManager().recheckPathTagsForDatabase();
      ToastOverlay::show(updated > 0
          ? ("Updated tags on " + juce::String(updated) + " samples")
          : "All path tags are already up to date");
    } else if (result == 3) // Audio/MIDI Settings
    {
      if (juce::JUCEApplicationBase::isStandaloneApp()) {
        if (auto *sfw =
                findParentComponentOfClass<juce::StandaloneFilterWindow>()) {
          if (auto *holder = sfw->getPluginHolder()) {
            holder->showAudioSettingsDialog();
            return;
          }
        }
      }

      juce::AlertWindow::showMessageBoxAsync(
          juce::AlertWindow::InfoIcon, "Audio / MIDI Settings",
          "In VST3 / AU plugin mode, Audio and MIDI devices are managed by "
          "your host DAW.",
          "OK");
    } else if (result >= 1000 && result < 2000) {
      int idx = result - 1000;
      if (idx >= 0 && idx < midiInputs.size()) {
        if (auto *sfw = findParentComponentOfClass<juce::StandaloneFilterWindow>()) {
          if (auto *holder = sfw->getPluginHolder()) {
            const auto &dev = midiInputs[idx];
            bool wasEnabled = holder->deviceManager.isMidiInputDeviceEnabled(dev.identifier);
            holder->deviceManager.setMidiInputDeviceEnabled(dev.identifier, !wasEnabled);
            ToastOverlay::show(juce::String(!wasEnabled ? "Enabled MIDI In: " : "Disabled MIDI In: ") + dev.name);
          }
        }
      }
    } else if (result == 2000) {
      audioProcessor.setMidiOutputDevice({});
      ToastOverlay::show("MIDI Output disabled");
    } else if (result >= 2001 && result < 3000) {
      int idx = result - 2001;
      if (idx >= 0 && idx < midiOutputs.size()) {
        audioProcessor.setMidiOutputDevice(midiOutputs[idx].identifier);
        ToastOverlay::show("MIDI Output: " + midiOutputs[idx].name);
      }
    } else if (result == 4) // Reset All Library Data
    {
      juce::AlertWindow::showAsync(
          juce::MessageBoxOptions()
              .withIconType(juce::MessageBoxIconType::WarningIcon)
              .withTitle("Reset All Data")
              .withMessage(
                  "Are you sure you want to reset all library items, custom "
                  "tags, and scanned folders?\nThis action cannot be undone.")
              .withButton("Reset Everything")
              .withButton("Cancel"),
          [this](int alertResult) {
            if (alertResult == 1) {
              audioProcessor.getDatabaseManager().clearAllData();
              tagPanel.clearAllFiltersAndSelection();
              triggerFilterUpdate();
            }
          });
    } else if (result == 21) // Keyboard Shortcuts...
    {
      shortcutsDialog.showDialog();
    } else if (result == 20) // Phone Field Recorder Sync (LAN)
    {
      mobileTransferDialog.showDialog();
    } else if (result == 5) // About OWMB...
    {
      aboutDialog.showDialog();
    } else if (result == 3500) // Export Translation Template...
    {
      auto outFile = LocalizationManager::exportEnglishTemplate();
      ToastOverlay::show("Exported template: " + outFile.getFileName());
      outFile.revealToUser();
    } else if (result == 3501) // Open Languages Folder
    {
      LocalizationManager::getLanguagesDirectory().revealToUser();
    } else if (result >= 3000 && result < 3500) // Select Language
    {
      const auto langs = LocalizationManager::instance().getAvailableLanguages();
      const int idx = result - 3000;
      if (idx >= 0 && idx < static_cast<int>(langs.size()))
      {
        const auto& chosen = langs[static_cast<size_t>(idx)];
        audioProcessor.getDatabaseManager().setLanguageCode(chosen.code);
        LocalizationManager::instance().setLanguage(chosen.code);
        ToastOverlay::show("Language: " + chosen.displayName + " (restart for all views)");
        repaint();
      }
    }
  });
}

void OpenWavAudioProcessorEditor::tagFilterSelectionChanged(
    const std::set<juce::String> & /*selectedTags*/, bool /*matchAllTags*/,
    bool /*favoritesOnly*/) {
  triggerFilterUpdate();
}

void OpenWavAudioProcessorEditor::sampleTypeQuickFilterChanged(
    SampleTypeFilter typeFilter) {
  headerBar.setSelectedSampleType(typeFilter, false);
  triggerFilterUpdate();
}

void OpenWavAudioProcessorEditor::scannedFolderClicked(
    const juce::String &folderPath) {
  headerBar.setViewMode(ViewMode::Folders);
  folderBrowser.revealAndExpandRootFolder(folderPath);
}

void OpenWavAudioProcessorEditor::sampleSelected(const MediaItem &item) {
  sampleTable.selectItemById(item.id, false);
  folderBrowser.selectItemById(item.id, false);
  sampleCloud.selectItemById(item.id);
  analysisComponent.setItem(item);

  juce::File f(item.filePath);
  if (f.existsAsFile() && f.hasFileExtension("mid;midi")) {
    if (!audioProcessor.isMidiFilePlaying() || audioProcessor.getLoadedMidiFilePath() != f.getFullPathName()) {
      audioProcessor.loadAndPlayMidiFile(f);
    }
    waveformTransport.syncMidiPreviewNow();
    ToastOverlay::show("Playing MIDI: " + f.getFileName());
  } else {
    audioProcessor.clearLoadedMidiFile();
    waveformTransport.syncMidiPreviewNow();
  }
}

void OpenWavAudioProcessorEditor::sampleDoubleClicked(
    const MediaItem & /*item*/) {}

void OpenWavAudioProcessorEditor::displayedItemsChanged(
    const std::vector<MediaItem> &items) {
  if (headerBar.getCurrentViewMode() == ViewMode::Cloud) {
    sampleCloud.setItems(items);
  } else if (headerBar.getCurrentViewMode() == ViewMode::Folders) {
    folderBrowser.setFilteredItems(items, headerBar.getSearchText(),
                                   tagPanel.getFavoritesOnly());
  }
}

void OpenWavAudioProcessorEditor::addToSampleMapRequested(
    const MediaItem &item) {
  audioProcessor.getAudioEngine().stop();
  ensureEditableSamplerInstance(juce::File(item.fileName).getFileNameWithoutExtension());
  sampleMapComponent.addSample(item);
  cueSheetComponent.logUsage(item.filePath, 0.0, item.durationSeconds,
                             item.durationSeconds, false, "Sample Map");
  headerBar.setViewMode(ViewMode::SampleMap);
}

void OpenWavAudioProcessorEditor::autoSliceToSamplerRequested(
    const MediaItem &item) {
  audioProcessor.getAudioEngine().stop();
  juce::File sampleFile(item.filePath);
  if (!sampleFile.existsAsFile())
    return;

  // Load the sample into the audio engine for slicing preview
  audioProcessor.getAudioEngine().loadFile(sampleFile, false, true);

  auto sliceComp = std::make_unique<SliceConfigComponent>(
      audioProcessor.getAudioEngine(),
      [this, item](const std::vector<double>& ratios) {
        if (!ratios.empty()) {
          ensureEditableSamplerInstance(juce::File(item.fileName).getFileNameWithoutExtension());
          waveformTransport.setSliceRatios(ratios);
          sampleMapComponent.autoSliceToSampler(item, ratios);
          for (size_t i = 0; i < ratios.size(); ++i)
          {
            const double startR = ratios[i];
            const double endR = (i + 1 < ratios.size()) ? ratios[i + 1] : 1.0;
            cueSheetComponent.logUsage(item.filePath,
                                       startR * item.durationSeconds,
                                       endR * item.durationSeconds,
                                       item.durationSeconds,
                                       true,
                                       "Auto-Slice",
                                       "Slice " + juce::String(i + 1));
          }
          headerBar.setViewMode(ViewMode::SampleMap);
        }
      });

  juce::DialogWindow::LaunchOptions opts;
  opts.dialogTitle = "Slice to Sample Map";
  opts.dialogBackgroundColour = OpenWavLookAndFeel::bgDark;
  opts.content.setOwned(sliceComp.release());
  opts.content->setSize(620, 380);
  opts.escapeKeyTriggersCloseButton = true;
  opts.useNativeTitleBar = true;
  opts.resizable = false;
  opts.componentToCentreAround = this;

  opts.launchAsync();
}

void OpenWavAudioProcessorEditor::editSampleRequested(
    const MediaItem &item) {
  audioProcessor.getAudioEngine().loadFile(juce::File(item.filePath), false, true);
  audioProcessor.getAudioEngine().snapshotOriginalForEditing();
  editComponent.setEditorTargetFile(item.filePath);
  headerBar.setViewMode(ViewMode::Edit);
}

bool OpenWavAudioProcessorEditor::shouldDropFilesWhenDraggedExternally(
    const juce::DragAndDropTarget::SourceDetails &sourceDetails,
    juce::StringArray &files,
    bool &canMoveFiles) {
  const auto desc = sourceDetails.description.toString();
  if (desc.startsWith("OWMB_MOVE:")) {
    juce::StringArray paths;
    paths.addLines(desc.substring(10));
    paths.removeEmptyStrings();

    // Only allow dropping a SINGLE sample outside OWMB (DAW / Desktop).
    if (paths.size() != 1)
      return false;

    juce::File f(paths[0]);
    if (!f.existsAsFile())
      return false;

    files.add(f.getFullPathName());
    canMoveFiles = false;
    return true;
  }

  // Fallback for plain single file path drag descriptions.
  if (desc.isNotEmpty()) {
    juce::File f(desc);
    if (f.existsAsFile()) {
      files.add(f.getFullPathName());
      canMoveFiles = false;
      return true;
    }
  }
  return false;
}

bool OpenWavAudioProcessorEditor::isInterestedInFileDrag(
    const juce::StringArray &files) {
  for (const auto &f : files) {
    juce::File file(f);
    if (file.isDirectory() ||
        file.getFileExtension().containsIgnoreCase("wav") ||
        file.getFileExtension().containsIgnoreCase("mp3") ||
        file.getFileExtension().containsIgnoreCase("flac") ||
        file.getFileExtension().containsIgnoreCase("ogg") ||
        file.getFileExtension().containsIgnoreCase("aif") ||
        file.getFileExtension().containsIgnoreCase("aiff") ||
        file.getFileExtension().containsIgnoreCase("aifc") ||
        file.getFileExtension().containsIgnoreCase("m4a") ||
        file.getFileExtension().containsIgnoreCase("caf") ||
        file.getFileExtension().containsIgnoreCase("aac") ||
        file.getFileExtension().containsIgnoreCase("wma") ||
        file.getFileExtension().containsIgnoreCase("mid") ||
        file.getFileExtension().containsIgnoreCase("midi"))
      return true;
  }
  return false;
}

void OpenWavAudioProcessorEditor::filesDropped(const juce::StringArray &files,
                                               int /*x*/, int /*y*/) {
  std::vector<juce::String> foldersToScan;
  for (const auto &f : files) {
    juce::File file(f);
    if (file.isDirectory()) {
      foldersToScan.push_back(file.getFullPathName());
      audioProcessor.getDatabaseManager().addScanFolder(file.getFullPathName());
    } else if (file.existsAsFile()) {
      // If parent directory not scanned, scan parent
      auto parent = file.getParentDirectory().getFullPathName();
      foldersToScan.push_back(parent);
      audioProcessor.getDatabaseManager().addScanFolder(parent);
    }
  }

  tagPanel.refreshFolders();
  if (headerBar.getCurrentViewMode() == ViewMode::Folders) {
    folderBrowser.setFilteredItems(sampleTable.getDisplayedItems(),
                                   headerBar.getSearchText(),
                                   tagPanel.getFavoritesOnly());
  }

  if (!foldersToScan.empty()) {
    scanProgressDialog.setSilent(false);
    audioProcessor.getLibraryScanner().startScan(foldersToScan);
  }
}

void OpenWavAudioProcessorEditor::viewModeChanged(ViewMode mode) {
  verticalNavRail.setViewMode(mode);
  resized();
  if (mode != ViewMode::Edit && editComponent.hasAudioToEdit()) {
    editComponent.clearEditorTarget();
  }
  if (mode == ViewMode::Cloud || mode == ViewMode::List || mode == ViewMode::Folders) {
    triggerFilterUpdate();
  }
  if (mode == ViewMode::Edit) {
    // Only show/edit the file that was explicitly sent to the Editor.
    const auto targetPath = editComponent.getEditorTargetFile();
    if (targetPath.isNotEmpty()) {
      const juce::File targetFile(targetPath);
      if (targetFile.existsAsFile() && !targetFile.hasFileExtension("mid;midi")) {
        if (audioProcessor.getAudioEngine().getCurrentFile() != targetFile) {
          audioProcessor.getAudioEngine().loadFile(targetFile, false, true);
          audioProcessor.getAudioEngine().snapshotOriginalForEditing();
        }
        editComponent.sampleLoaded(targetPath);
      }
    }
    // Snapshot the original buffer if not already present so edits are non-destructive
    if (targetPath.isNotEmpty() && !audioProcessor.getAudioEngine().hasOriginalSnapshot())
      audioProcessor.getAudioEngine().snapshotOriginalForEditing();
  }
  if (mode == ViewMode::SampleMap) {
    syncSampleMapRackContext();
  }
  if (mode == ViewMode::SamplerRack) {
    samplerRackComponent.refreshUnits();
  }
  if (mode == ViewMode::Performance) {
    performanceComponent.refreshRack();
  }
  if (mode == ViewMode::Mixer) {
    multiOutMixerComponent.refreshFromSampleMap();
  }
}

void OpenWavAudioProcessorEditor::parentHierarchyChanged() {
  juce::AudioProcessorEditor::parentHierarchyChanged();

  if (juce::JUCEApplicationBase::isStandaloneApp()) {
    autoEnableNewMidiInputs();
    ensureStandaloneAudioInputEnabled();
    if (auto *dw = findParentComponentOfClass<juce::DocumentWindow>()) {
      dw->setLookAndFeel(&lookAndFeel);
      dw->sendLookAndFeelChange();
#if __has_include(<BinaryData.h>)
      auto appIcon = juce::ImageFileFormat::loadFrom(
          BinaryData::splashit_png,
          static_cast<size_t>(BinaryData::splashit_pngSize));
      if (appIcon.isValid()) {
        dw->setIcon(appIcon);
      }
#endif
      dw->setUsingNativeTitleBar(true);
      dw->setTitleBarButtonsRequired(juce::DocumentWindow::allButtons, false);
      dw->setResizable(true, true);

      if (!initialStandaloneSized) {
        initialStandaloneSized = true;
        auto& displays = juce::Desktop::getInstance().getDisplays();
        const auto* targetDisplay = displays.getDisplayForRect(dw->getScreenBounds(), true);
        if (targetDisplay == nullptr)
          targetDisplay = displays.getPrimaryDisplay();
        auto userArea = (targetDisplay != nullptr)
                            ? targetDisplay->userArea
                            : juce::Rectangle<int>(0, 0, 1920, 1080);

        dw->setResizeLimits(800, 650, std::max(7680, userArea.getWidth()), std::max(4320, userArea.getHeight()));
        auto border = dw->getBorderThickness();
        int targetW = std::max(800, userArea.getWidth() - border.getLeftAndRight());
        int targetH = std::max(650, userArea.getHeight() - border.getTopAndBottom());
        dw->setContentComponentSize(targetW, targetH);
        dw->setTopLeftPosition(userArea.getPosition());
        dw->resized();
        resized();
      }
      dw->setAlpha(1.0f);
      dw->setVisible(true);
#if JUCE_WINDOWS
      if (auto *peer = dw->getPeer()) {
        if (auto hwnd = (HWND)peer->getNativeHandle()) {
          activeEditorPtr = this;
          if (originalWndProc == nullptr) {
            originalWndProc = (WNDPROC)SetWindowLongPtr(
                hwnd, GWLP_WNDPROC, (LONG_PTR)NativeCloseSubclassProc);
          }
        }
      }
#endif
      updateNativeTitleBarTheme();
    }
  }

  if (isVisible()) {
    grabKeyboardFocus();
  }
}

void OpenWavAudioProcessorEditor::visibilityChanged() {
  if (isVisible()) {
    grabKeyboardFocus();
  }
}

void OpenWavAudioProcessorEditor::mouseDown(const juce::MouseEvent &e) {
  grabKeyboardFocus();
  juce::AudioProcessorEditor::mouseDown(e);
}

void OpenWavAudioProcessorEditor::cloudSampleSelected(const MediaItem &item) {
  sampleTable.selectItemById(item.id, false);
  folderBrowser.selectItemById(item.id, false);
  analysisComponent.setItem(item);
  juce::File f(item.filePath);
  if (!f.hasFileExtension("mid;midi")) {
    audioProcessor.clearLoadedMidiFile();
  }
  waveformTransport.syncMidiPreviewNow();
}

void OpenWavAudioProcessorEditor::cloudSampleDoubleClicked(
    const MediaItem &item) {
  sampleTable.selectItemById(item.id, false);
  analysisComponent.setItem(item);
}

void OpenWavAudioProcessorEditor::triggerFilterUpdate() {
  if (useFileBrowserLeftPanel) {
    const auto query = headerBar.getSearchText().trim().toLowerCase();
    const auto fmt = headerBar.getSelectedFormat().toLowerCase();
    const auto typeFilter = headerBar.getSelectedSampleType();
    const auto& sourceItems = fileBrowserPanel.getMediaItems();

    std::vector<MediaItem> filtered;
    filtered.reserve(sourceItems.size());

    for (const auto& item : sourceItems) {
      if (query.isNotEmpty()) {
        bool match = item.fileName.toLowerCase().contains(query)
                  || item.filePath.toLowerCase().contains(query);
        if (!match) {
          for (const auto& tag : item.tags) {
            if (tag.toLowerCase().contains(query)) {
              match = true;
              break;
            }
          }
        }
        if (!match)
          continue;
      }

      if (fmt != "all") {
        const auto ext = item.fileExtension.toLowerCase();
        bool extMatch = (ext == fmt);
        if (!extMatch && fmt == ".aiff")
          extMatch = (ext == ".aif" || ext == ".aifc");
        if (!extMatch && fmt == ".m4a")
          extMatch = (ext == ".caf");
        if (!extMatch && fmt == ".mid")
          extMatch = (ext == ".midi");
        if (!extMatch)
          continue;
      }

      if (typeFilter != SampleTypeFilter::All) {
        bool isLoop = false;
        bool isOneShot = false;
        for (const auto& tag : item.tags) {
          const auto t = tag.toLowerCase();
          if (t == "loop" || t == "loops") isLoop = true;
          if (t == "one-shot" || t == "oneshot" || t == "1-shot") isOneShot = true;
        }
        if (typeFilter == SampleTypeFilter::Loops && !isLoop) continue;
        if (typeFilter == SampleTypeFilter::OneShots && !isOneShot) continue;
      }

      filtered.push_back(item);
    }

    sampleTable.setExternalItems(filtered, fileBrowserPanel.getRootDirectory().getFullPathName());
    if (headerBar.getCurrentViewMode() == ViewMode::Cloud)
      sampleCloud.setItems(filtered);
    else if (headerBar.getCurrentViewMode() == ViewMode::Folders)
      folderBrowser.setFilteredItems(filtered, headerBar.getSearchText(), false);
    return;
  }

  sampleTable.updateFilter(
      headerBar.getSearchText(), tagPanel.getSelectedTags(),
      tagPanel.getMatchAllTags(), headerBar.getSelectedFormat(),
      tagPanel.getFavoritesOnly(), headerBar.getSelectedSampleType());

  if (headerBar.getCurrentViewMode() == ViewMode::Cloud) {
    sampleCloud.setItems(sampleTable.getDisplayedItems());
  } else if (headerBar.getCurrentViewMode() == ViewMode::Folders) {
    folderBrowser.setFilteredItems(sampleTable.getDisplayedItems(),
                                   headerBar.getSearchText(),
                                   tagPanel.getFavoritesOnly());
  }
}

void OpenWavAudioProcessorEditor::updateNativeTitleBarTheme() {
#if JUCE_WINDOWS
  if (auto *dw = findParentComponentOfClass<juce::DocumentWindow>()) {
    if (auto *peer = dw->getPeer()) {
      if (auto hwnd = peer->getNativeHandle()) {
        BOOL useDarkMode =
            audioProcessor.getDatabaseManager().isDarkMode() ? TRUE : FALSE;

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

        typedef HRESULT(WINAPI * DwmSetWindowAttributePtr)(HWND, DWORD, LPCVOID,
                                                           DWORD);

        if (HMODULE dwmDll = LoadLibraryA("dwmapi.dll")) {
          if (auto dwmSetWindowAttribute =
                  (DwmSetWindowAttributePtr)GetProcAddress(
                      dwmDll, "DwmSetWindowAttribute")) {
            dwmSetWindowAttribute((HWND)hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE,
                                  &useDarkMode, sizeof(useDarkMode));
            SetWindowPos((HWND)hwnd, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                             SWP_FRAMECHANGED);
          }
          FreeLibrary(dwmDll);
        }
      }
    }
  }
#endif
}

void OpenWavAudioProcessorEditor::applyUiScale(float scale) {
  float clampedScale = juce::jlimit(0.70f, 2.0f, scale);
  clampedScale = std::round(clampedScale * 100.0f) / 100.0f;
  audioProcessor.getDatabaseManager().setUiScale(clampedScale);
  setScaleFactor(clampedScale);
  resized();
  sampleCloud.refreshView();
  repaint();
}

bool OpenWavAudioProcessorEditor::keyPressed(const juce::KeyPress &key) {
  if (key.getModifiers().isCommandDown() &&
      (key.getKeyCode() == 'K' || key.getKeyCode() == 'k')) {
    if (commandPalette.isVisible())
      commandPalette.close();
    else
      commandPalette.open();
    return true;
  }

  auto& sm = ShortcutManager::getInstance();

  if (sm.matches("ui.zoom_in", key)) {
    applyUiScale(audioProcessor.getDatabaseManager().getUiScale() + 0.10f);
    return true;
  }
  if (sm.matches("ui.zoom_out", key)) {
    applyUiScale(audioProcessor.getDatabaseManager().getUiScale() - 0.10f);
    return true;
  }
  if (sm.matches("ui.zoom_reset", key)) {
    applyUiScale(1.0f);
    return true;
  }

  if (sm.matches("transport.loop", key)) {
    waveformTransport.toggleLoop();
    return true;
  }
  if (sm.matches("transport.slice", key)) {
    waveformTransport.triggerSlice();
    return true;
  }
  if (sm.matches("transport.play_pause", key)) {
    waveformTransport.togglePlay();
    return true;
  }

  if (sm.matches("view.list", key)) {
    headerBar.setViewMode(ViewMode::List);
    return true;
  }
  if (sm.matches("view.galaxy", key)) {
    headerBar.setViewMode(ViewMode::Cloud);
    return true;
  }
  if (sm.matches("view.edit", key)) {
    headerBar.setViewMode(ViewMode::Edit);
    return true;
  }
  if (sm.matches("view.sample_map", key)) {
    headerBar.setViewMode(ViewMode::SampleMap);
    return true;
  }
  if (sm.matches("view.performance", key)) {
    headerBar.setViewMode(ViewMode::Performance);
    return true;
  }

  // Always route Delete / Backspace to ripple-delete selection when in Edit view
  if (headerBar.getCurrentViewMode() == ViewMode::Edit
      && (key.getKeyCode() == juce::KeyPress::backspaceKey || key.getKeyCode() == juce::KeyPress::deleteKey)) {
    editComponent.deleteSelectedRegion();
    return true;
  }

  return juce::AudioProcessorEditor::keyPressed(key);
}

void OpenWavAudioProcessorEditor::ensureStandaloneAudioInputEnabled() {
  if (!juce::JUCEApplicationBase::isStandaloneApp() || standaloneAudioInputChecked)
    return;

  auto *sfw = findParentComponentOfClass<juce::StandaloneFilterWindow>();
  if (sfw == nullptr)
    return;

  auto *holder = sfw->getPluginHolder();
  if (holder == nullptr)
    return;

  standaloneAudioInputChecked = true;
  auto setup = holder->deviceManager.getAudioDeviceSetup();
  if (setup.inputDeviceName.isEmpty() || (!setup.useDefaultInputChannels && setup.inputChannels.isZero())) {
    if (auto *devType = holder->deviceManager.getCurrentDeviceTypeObject()) {
      auto inputNames = devType->getDeviceNames(true);
      int defaultIdx = devType->getDefaultDeviceIndex(true);
      if (setup.inputDeviceName.isEmpty() && defaultIdx >= 0 && defaultIdx < inputNames.size())
        setup.inputDeviceName = inputNames[defaultIdx];
    }
    setup.useDefaultInputChannels = true;
    holder->deviceManager.setAudioDeviceSetup(setup, true);
  }
}

void OpenWavAudioProcessorEditor::autoEnableNewMidiInputs() {
  if (!juce::JUCEApplicationBase::isStandaloneApp())
    return;

  auto *sfw = findParentComponentOfClass<juce::StandaloneFilterWindow>();
  if (sfw == nullptr)
    return;

  auto *holder = sfw->getPluginHolder();
  if (holder == nullptr)
    return;

  const auto availableDevices = juce::MidiInput::getAvailableDevices();
  std::set<juce::String> currentIds;
  for (const auto &dev : availableDevices) {
    currentIds.insert(dev.identifier);
    const bool isDawControlPort = dev.name.containsIgnoreCase("DAW");
    if (knownMidiInputIds.find(dev.identifier) == knownMidiInputIds.end()) {
      knownMidiInputIds.insert(dev.identifier);
      if (isDawControlPort) {
        if (holder->deviceManager.isMidiInputDeviceEnabled(dev.identifier)) {
          holder->deviceManager.setMidiInputDeviceEnabled(dev.identifier, false);
        }
      } else if (!holder->deviceManager.isMidiInputDeviceEnabled(dev.identifier)) {
        holder->deviceManager.setMidiInputDeviceEnabled(dev.identifier, true);
      }
    }
  }

  // Prune disconnected devices so re-plugging them re-enables automatically
  for (auto it = knownMidiInputIds.begin(); it != knownMidiInputIds.end();) {
    if (currentIds.find(*it) == currentIds.end())
      it = knownMidiInputIds.erase(it);
    else
      ++it;
  }
}

void OpenWavAudioProcessorEditor::saveStateToProcessor() {
  PluginFullState s;
  s.currentViewMode = static_cast<int>(headerBar.getCurrentViewMode());
  s.currentLoadedFilePath = audioProcessor.getAudioEngine().getCurrentFile().getFullPathName();
  s.transportSliceRatios = waveformTransport.getSliceRatios();
  s.searchText = headerBar.getSearchText();
  for (const auto& t : tagPanel.getSelectedTags())
    s.selectedTags.push_back(t);
  s.tagPanelWidth = tagPanelWidth;
  s.edit = editComponent.getState();
  s.sampleMap = sampleMapComponent.getState();
  s.samplerRack = samplerRackComponent.getState();
  s.performance = performanceComponent.getState();
  s.mixer = multiOutMixerComponent.getState();
  s.cueSheetEntries = cueSheetComponent.getState();
  for (const auto& [fp, es] : audioProcessor.getAudioEngine().getAllSampleEditSettings())
  {
    SampleEditSettingsState ss;
    ss.filePath = fp;
    ss.sampleStartRatio = es.sampleStartRatio;
    ss.sampleEndRatio = es.sampleEndRatio;
    ss.loopInRatio = es.loopInRatio;
    ss.loopOutRatio = es.loopOutRatio;
    ss.loopCrossfadeMs = es.loopCrossfadeMs;
    ss.fadeInMs = es.fadeInMs;
    ss.fadeOutMs = es.fadeOutMs;
    ss.fadeInCurveType = es.fadeInCurveType;
    ss.fadeOutCurveType = es.fadeOutCurveType;
    ss.loopMarkersSet = es.loopMarkersSet;
    ss.isLooping = es.isLooping;
    s.perSampleEditSettings.push_back(std::move(ss));
  }

  audioProcessor.setFullPluginState(s);
}

void OpenWavAudioProcessorEditor::syncSampleMapRackContext() {
  const auto rack = samplerRackComponent.getState();
  std::vector<SampleMapComponent::RackSlotSummary> summaries;
  summaries.reserve(rack.slots.size());
  for (size_t i = 0; i < rack.slots.size(); ++i)
  {
    SampleMapComponent::RackSlotSummary item;
    item.index = static_cast<int>(i);
    item.id = rack.slots[i].id;
    item.name = rack.slots[i].name;
    item.accentHex = rack.slots[i].accentHex;
    summaries.push_back(std::move(item));
  }

  if (rack.activeEditSlotIndex >= 0
      && rack.activeEditSlotIndex < static_cast<int>(rack.slots.size()))
  {
    const auto& sl = rack.slots[static_cast<size_t>(rack.activeEditSlotIndex)];
    sampleMapComponent.setRackEditingContext(rack.activeEditSlotIndex, sl.name, sl.id, sl.accentHex, summaries);
  }
  else
  {
    sampleMapComponent.setRackEditingContext(-1, {}, {}, {}, summaries);
  }
}

void OpenWavAudioProcessorEditor::ensureEditableSamplerInstance(const juce::String& preferredNewName) {
  const auto rack = samplerRackComponent.getState();
  if (!rack.slots.empty() && rack.activeEditSlotIndex < 0)
  {
    samplerRackComponent.createNewSlotAndOpenForEditing({}, preferredNewName);
  }
}

void OpenWavAudioProcessorEditor::restoreStateFromProcessor() {
  auto s = audioProcessor.getFullPluginState();

  if (!s.perSampleEditSettings.empty())
  {
    std::map<juce::String, SampleEditSettings> restoredSettings;
    for (const auto& ss : s.perSampleEditSettings)
    {
      if (ss.filePath.isEmpty()) continue;
      SampleEditSettings es;
      es.sampleStartRatio = ss.sampleStartRatio;
      es.sampleEndRatio = ss.sampleEndRatio;
      es.loopInRatio = ss.loopInRatio;
      es.loopOutRatio = ss.loopOutRatio;
      es.loopCrossfadeMs = ss.loopCrossfadeMs;
      es.fadeInMs = ss.fadeInMs;
      es.fadeOutMs = ss.fadeOutMs;
      es.fadeInCurveType = ss.fadeInCurveType;
      es.fadeOutCurveType = ss.fadeOutCurveType;
      es.loopMarkersSet = ss.loopMarkersSet;
      es.isLooping = ss.isLooping;
      restoredSettings[ss.filePath] = es;
    }
    audioProcessor.getAudioEngine().setAllSampleEditSettings(restoredSettings);
  }

  // 1. Restore Tag Panel width
  if (s.tagPanelWidth >= 120 && s.tagPanelWidth <= 500) {
    tagPanelWidth = s.tagPanelWidth;
  }

  // 2. Restore Search text and Tag filters
  if (s.searchText.isNotEmpty() || !s.selectedTags.empty()) {
    headerBar.setSearchText(s.searchText);
    tagPanel.setSelectedTags(s.selectedTags);
  }

  // 3. Restore Loaded Audio File in Transport
  if (s.currentLoadedFilePath.isNotEmpty()) {
    juce::File f(s.currentLoadedFilePath);
    if (f.existsAsFile()) {
      if (audioProcessor.getAudioEngine().getCurrentFile() != f || !audioProcessor.getAudioEngine().isCurrentSampleInSampler()) {
        audioProcessor.getAudioEngine().loadFile(f, false, true);
      }
    }
  }

  // 4. Restore Transport Slices
  if (!s.transportSliceRatios.empty()) {
    waveformTransport.setSliceRatios(s.transportSliceRatios);
  }

  // 5. Restore Sub-components state
  editComponent.setState(s.edit);
  samplerRackComponent.setState(s.samplerRack);
  syncSampleMapRackContext();
  if (const auto* activeSlot = samplerRackComponent.getActiveEditSlot()) {
    sampleMapComponent.setState(activeSlot->sampleMap);
  } else if (s.samplerRack.slots.empty()) {
    sampleMapComponent.setState(s.sampleMap);
  } else {
    sampleMapComponent.clearSampleMapAndGui(false);
  }
  performanceComponent.setState(s.performance);
  multiOutMixerComponent.setState(s.mixer);
  cueSheetComponent.setState(s.cueSheetEntries);

  // 6. Restore View Mode (never open directly in Cloud view)
  if (s.currentViewMode >= 0 && s.currentViewMode <= static_cast<int>(ViewMode::Community)) {
    auto mode = static_cast<ViewMode>(s.currentViewMode);
    if (mode == ViewMode::Cloud)
      mode = ViewMode::List;
    headerBar.setViewMode(mode);
  } else {
    headerBar.setViewMode(ViewMode::List);
  }

  resized();
  repaint();
}

} // namespace openwav

