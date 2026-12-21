#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
 #include <juce_audio_basics/juce_audio_basics.h>
#endif

#include "../Network/MobileSyncManager.h"
#include "../Network/LocalSendManager.h"
#include "../Database/TagDatabaseManager.h"
#include "../Scanner/LibraryScanner.h"
#include "../Audio/AudioEngine.h"
#include "StudioIcons.h"

namespace openwav
{

class MobileTransferDialog : public juce::Component,
                             public MobileSyncListener,
                             public LocalSendListener,
                             public juce::ListBoxModel,
                             public juce::Timer
{
public:
    MobileTransferDialog(AudioEngine& engine, TagDatabaseManager& dbManager, LibraryScanner& scanner);
    ~MobileTransferDialog() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

    void showDialog();
    void hideDialog();

    // MobileSyncListener callbacks
    void discoveredDevicesChanged() override;
    void fileReceivedFromPhone(const juce::File& file) override;

    // LocalSendListener callbacks
    void localSendPeersChanged() override;
    void localSendFileReceived(const juce::File& file, const juce::String& senderAlias) override;
    void localSendStatusMessage(const juce::String& message, bool isError) override;

    // ListBoxModel (LocalSend peers list)
    int getNumRows() override;
    void paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override;
    void selectedRowsChanged(int lastRowSelected) override;

    void timerCallback() override;

private:
    void refreshPeersList();
    void sendSelectedFileToPeer(const juce::File& file);
    void browseAndSendFile();
    void probeManualIp();
    void updateSendButtonStates();

    // Legacy OWMB Field Recorder sync helpers
    void startOneButtonSync();
    void syncAllFromDevice(const juce::String& host, int port);
    void importFileToDatabase(const juce::File& file, const juce::String& sourceTag);

    AudioEngine& audioEngine;
    TagDatabaseManager& dbManager;
    LibraryScanner& libraryScanner;

    MobileSyncManager syncManager;
    LocalSendManager localSendManager;

    // Header
    juce::Label titleLabel { {}, "LOCALSEND" };
    juce::Label subtitleLabel;

    // Discovery Section
    juce::Label devicesSectionLabel { {}, "NEARBY LOCALSEND DEVICES" };
    juce::TextButton scanButton { "Scan" };
    juce::TextEditor manualIpEditor;
    juce::TextButton addIpButton { "Connect" };
    juce::ListBox peersListBox;
    std::vector<LocalSendPeer> displayedPeers;

    // Send Section
    juce::Label sendSectionLabel { {}, "SEND VIA LOCALSEND" };
    juce::Label pinLabel { {}, "PIN:" };
    juce::TextEditor pinEditor;
    SvgIconButton sendLoadedButton { "Send Loaded Sample", StudioIcons::getUploadSvg() };
    SvgIconButton browseSendButton { "Browse & Send File...", StudioIcons::getFolderSvg() };

    // Receive / Legacy Section
    juce::ToggleButton autoAcceptToggle { "Auto-accept incoming LocalSend files into library" };
    juce::Label receivedCountLabel;
    SvgIconButton legacySyncButton { "Field Recorder Sync", StudioIcons::getDownloadSvg() };

    // Progress & Status
    juce::ProgressBar progressBar;
    double currentProgress { 0.0 };
    juce::Label transferStatusLabel;
    juce::Label fileDetailLabel;

    // Bottom Navigation
    SvgIconButton openFolderButton { "Open Recordings Folder", StudioIcons::getFolderSvg() };
    juce::TextButton closeButton { "Close" };

    // Internal State
    int receivedFilesCount { 0 };
    bool isTransferring { false };
    juce::String activeDeviceHost;
    int activeDevicePort { 7777 };
    juce::String activeDeviceName;
    int downloadQueueIndex { -1 };
    std::vector<MobileRecordingItem> pendingItemsToDownload;
    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::Component::SafePointer<juce::DialogWindow> dialogWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MobileTransferDialog)
};

} // namespace openwav
