#include "MobileTransferDialog.h"
#include "OpenWavLookAndFeel.h"
#include "StudioIcons.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <dwmapi.h>
 #pragma comment(lib, "dwmapi.lib")
#endif

namespace openwav
{

MobileTransferDialog::MobileTransferDialog(AudioEngine& engine, TagDatabaseManager& dbManager, LibraryScanner& scanner)
    : audioEngine(engine),
      dbManager(dbManager),
      libraryScanner(scanner),
      progressBar(currentProgress)
{
    setAlwaysOnTop(true);
    setVisible(false);

    syncManager.addListener(this);
    localSendManager.addListener(this);

    // ── Header ──
    titleLabel.setFont(juce::Font(juce::FontOptions(17.0f).withStyle("Bold")));
    titleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    addAndMakeVisible(titleLabel);

    subtitleLabel.setFont(juce::Font(juce::FontOptions(11.5f)));
    subtitleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    subtitleLabel.setText("Starting LocalSend v2 discovery on LAN...", juce::dontSendNotification);
    addAndMakeVisible(subtitleLabel);

    // ── Discovery Section ──
    devicesSectionLabel.setFont(juce::Font(juce::FontOptions(10.5f).withStyle("Bold")));
    devicesSectionLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(devicesSectionLabel);

    scanButton.setTooltip("Broadcast LocalSend multicast discovery announcement");
    scanButton.onClick = [this] {
        localSendManager.announceMulticast();
        syncManager.broadcastDesktopBeacon();
        syncManager.scanLocalSubnet();
        transferStatusLabel.setText("Scanning Wi-Fi for LocalSend devices...", juce::dontSendNotification);
        transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
        fileDetailLabel.setText("Open the LocalSend app on your phone/PC on the same Wi-Fi.", juce::dontSendNotification);
    };
    addAndMakeVisible(scanButton);

    manualIpEditor.setTextToShowWhenEmpty("Add IP (e.g. 192.168.1.42)", OpenWavLookAndFeel::textSecondary.withAlpha(0.55f));
    manualIpEditor.setFont(juce::Font(juce::FontOptions(12.0f)));
    manualIpEditor.onReturnKey = [this] { probeManualIp(); };
    addAndMakeVisible(manualIpEditor);

    addIpButton.setTooltip("Manually connect to a LocalSend device by IP address (port 53317)");
    addIpButton.onClick = [this] { probeManualIp(); };
    addAndMakeVisible(addIpButton);

    peersListBox.setModel(this);
    peersListBox.setRowHeight(44);
    peersListBox.setColour(juce::ListBox::backgroundColourId, OpenWavLookAndFeel::bgDark);
    peersListBox.setColour(juce::ListBox::outlineColourId, OpenWavLookAndFeel::borderColour);
    peersListBox.setOutlineThickness(1);
    addAndMakeVisible(peersListBox);

    // ── Send Section ──
    sendSectionLabel.setFont(juce::Font(juce::FontOptions(10.5f).withStyle("Bold")));
    sendSectionLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    addAndMakeVisible(sendSectionLabel);

    pinLabel.setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
    pinLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    pinLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(pinLabel);

    pinEditor.setTextToShowWhenEmpty("Optional PIN", OpenWavLookAndFeel::textSecondary.withAlpha(0.55f));
    pinEditor.setFont(juce::Font(juce::FontOptions(11.5f)));
    addAndMakeVisible(pinEditor);

    sendLoadedButton.setCustomColours(OpenWavLookAndFeel::accentCyan,
                                      OpenWavLookAndFeel::isDarkTheme() ? juce::Colours::black : juce::Colours::white,
                                      OpenWavLookAndFeel::accentCyan);
    sendLoadedButton.onClick = [this] {
        auto current = audioEngine.getCurrentFile();
        if (current.existsAsFile())
            sendSelectedFileToPeer(current);
    };
    addAndMakeVisible(sendLoadedButton);

    browseSendButton.setCustomColours(OpenWavLookAndFeel::bgHover,
                                      OpenWavLookAndFeel::textPrimary,
                                      OpenWavLookAndFeel::borderColour);
    browseSendButton.onClick = [this] { browseAndSendFile(); };
    addAndMakeVisible(browseSendButton);

    // ── Receive / Legacy Section ──
    autoAcceptToggle.setToggleState(true, juce::dontSendNotification);
    autoAcceptToggle.onClick = [this] {
        localSendManager.setAutoAcceptIncoming(autoAcceptToggle.getToggleState());
    };
    addAndMakeVisible(autoAcceptToggle);

    receivedCountLabel.setFont(juce::Font(juce::FontOptions(11.0f)));
    receivedCountLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    receivedCountLabel.setText("Received: 0 files", juce::dontSendNotification);
    receivedCountLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(receivedCountLabel);

    legacySyncButton.setCustomColours(OpenWavLookAndFeel::bgHover,
                                      OpenWavLookAndFeel::textPrimary,
                                      OpenWavLookAndFeel::borderColour);
    legacySyncButton.onClick = [this] { startOneButtonSync(); };
    addAndMakeVisible(legacySyncButton);

    // ── Progress & Status ──
    progressBar.setColour(juce::ProgressBar::foregroundColourId, OpenWavLookAndFeel::accentCyan);
    progressBar.setColour(juce::ProgressBar::backgroundColourId, OpenWavLookAndFeel::bgDark);
    addAndMakeVisible(progressBar);

    transferStatusLabel.setFont(juce::Font(juce::FontOptions(12.5f).withStyle("Bold")));
    transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
    transferStatusLabel.setText("Ready — send from LocalSend app or pick a device above.", juce::dontSendNotification);
    transferStatusLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(transferStatusLabel);

    fileDetailLabel.setFont(juce::Font(juce::FontOptions(11.0f)));
    fileDetailLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    fileDetailLabel.setText("Incoming files save to ~/Documents/OWMB_Recordings & auto-index.", juce::dontSendNotification);
    fileDetailLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(fileDetailLabel);

    // ── Bottom Navigation ──
    openFolderButton.setCustomColours(OpenWavLookAndFeel::bgHover, OpenWavLookAndFeel::textPrimary, OpenWavLookAndFeel::borderColour);
    openFolderButton.onClick = [this] {
        LocalSendManager::getReceiveDirectory().revealToUser();
    };
    addAndMakeVisible(openFolderButton);

    closeButton.onClick = [this] { hideDialog(); };
    addAndMakeVisible(closeButton);

    setSize(600, 520);
    lookAndFeelChanged();
}

MobileTransferDialog::~MobileTransferDialog()
{
    stopTimer();
    localSendManager.removeListener(this);
    localSendManager.stopServices();
    syncManager.removeListener(this);
    syncManager.stopServices();
}

void MobileTransferDialog::lookAndFeelChanged()
{
    titleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    subtitleLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    devicesSectionLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    sendSectionLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    pinLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    receivedCountLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);

    peersListBox.setColour(juce::ListBox::backgroundColourId, OpenWavLookAndFeel::bgDark);
    peersListBox.setColour(juce::ListBox::outlineColourId, OpenWavLookAndFeel::borderColour);

    manualIpEditor.setColour(juce::TextEditor::backgroundColourId, OpenWavLookAndFeel::bgDark);
    manualIpEditor.setColour(juce::TextEditor::textColourId, OpenWavLookAndFeel::textPrimary);
    manualIpEditor.setColour(juce::TextEditor::outlineColourId, OpenWavLookAndFeel::borderColour);

    pinEditor.setColour(juce::TextEditor::backgroundColourId, OpenWavLookAndFeel::bgDark);
    pinEditor.setColour(juce::TextEditor::textColourId, OpenWavLookAndFeel::textPrimary);
    pinEditor.setColour(juce::TextEditor::outlineColourId, OpenWavLookAndFeel::borderColour);

    autoAcceptToggle.setColour(juce::ToggleButton::textColourId, OpenWavLookAndFeel::textPrimary);
    autoAcceptToggle.setColour(juce::ToggleButton::tickColourId, OpenWavLookAndFeel::accentCyan);

    sendLoadedButton.setCustomColours(OpenWavLookAndFeel::accentCyan,
                                      OpenWavLookAndFeel::isDarkTheme() ? juce::Colours::black : juce::Colours::white,
                                      OpenWavLookAndFeel::accentCyan);
    browseSendButton.setCustomColours(OpenWavLookAndFeel::bgHover, OpenWavLookAndFeel::textPrimary, OpenWavLookAndFeel::borderColour);
    legacySyncButton.setCustomColours(OpenWavLookAndFeel::bgHover, OpenWavLookAndFeel::textPrimary, OpenWavLookAndFeel::borderColour);
    openFolderButton.setCustomColours(OpenWavLookAndFeel::bgHover, OpenWavLookAndFeel::textPrimary, OpenWavLookAndFeel::borderColour);

    closeButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::bgHover);
    closeButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::textPrimary);
    scanButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::bgHover);
    scanButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::textPrimary);
    addIpButton.setColour(juce::TextButton::buttonColourId, OpenWavLookAndFeel::bgHover);
    addIpButton.setColour(juce::TextButton::textColourOffId, OpenWavLookAndFeel::textPrimary);

    repaint();
}

void MobileTransferDialog::showDialog()
{
    localSendManager.startServices();
    syncManager.startServices();
    syncManager.broadcastDesktopBeacon();
    startTimer(1500);

    const juce::String ip = localSendManager.getLocalIpAddress();
    const int port = localSendManager.getServerPort();
    juce::String sub = "Alias: " + localSendManager.getAlias() + "  •  " + ip + ":" + juce::String(port);
    if (!localSendManager.isRunning())
        sub += "  (Receive port busy)";
    subtitleLabel.setText(sub, juce::dontSendNotification);

    lookAndFeelChanged();
    setSize(600, 520);
    refreshPeersList();
    updateSendButtonStates();

    if (dialogWindow == nullptr)
    {
        juce::DialogWindow::LaunchOptions opts;
        opts.content.setNonOwned(this);
        opts.dialogTitle = "LocalSend";
        opts.dialogBackgroundColour = OpenWavLookAndFeel::bgCard;
        opts.escapeKeyTriggersCloseButton = true;
        opts.useNativeTitleBar = true;
        opts.resizable = false;

        dialogWindow = opts.launchAsync();

#if JUCE_WINDOWS
        if (dialogWindow != nullptr)
        {
            if (auto* peer = dialogWindow->getPeer())
            {
                HWND hwnd = (HWND)peer->getNativeHandle();
                BOOL isDark = OpenWavLookAndFeel::isDarkTheme() ? TRUE : FALSE;
                DwmSetWindowAttribute(hwnd, 20, &isDark, sizeof(isDark));
                DwmSetWindowAttribute(hwnd, 19, &isDark, sizeof(isDark));
            }
        }
#endif
    }
}

void MobileTransferDialog::hideDialog()
{
    if (dialogWindow != nullptr)
        dialogWindow->exitModalState(0);
}

void MobileTransferDialog::timerCallback()
{
    refreshPeersList();
    updateSendButtonStates();
}

void MobileTransferDialog::localSendPeersChanged()
{
    refreshPeersList();
}

void MobileTransferDialog::localSendFileReceived(const juce::File& file, const juce::String& senderAlias)
{
    if (!file.existsAsFile())
        return;

    importFileToDatabase(file, "localsend");
    receivedFilesCount++;
    receivedCountLabel.setText("Received: " + juce::String(receivedFilesCount) + (receivedFilesCount == 1 ? " file" : " files"),
                               juce::dontSendNotification);

    currentProgress = 1.0;
    progressBar.repaint();
    transferStatusLabel.setText("Received: " + file.getFileName(), juce::dontSendNotification);
    transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    fileDetailLabel.setText("From " + senderAlias + " • Saved to OWMB_Recordings & indexed in library.",
                            juce::dontSendNotification);
}

void MobileTransferDialog::localSendStatusMessage(const juce::String& message, bool isError)
{
    transferStatusLabel.setText(message, juce::dontSendNotification);
    transferStatusLabel.setColour(juce::Label::textColourId,
                                  isError ? OpenWavLookAndFeel::favoriteRed : OpenWavLookAndFeel::accentCyan);
}

void MobileTransferDialog::refreshPeersList()
{
    const juce::String prevSelectedFp = (peersListBox.getSelectedRow() >= 0
                                         && peersListBox.getSelectedRow() < static_cast<int>(displayedPeers.size()))
        ? displayedPeers[static_cast<size_t>(peersListBox.getSelectedRow())].fingerprint
        : juce::String();

    displayedPeers = localSendManager.getPeers();
    peersListBox.updateContent();

    if (!displayedPeers.empty())
    {
        int newRow = -1;
        if (prevSelectedFp.isNotEmpty())
        {
            for (int i = 0; i < static_cast<int>(displayedPeers.size()); ++i)
            {
                if (displayedPeers[static_cast<size_t>(i)].fingerprint == prevSelectedFp)
                {
                    newRow = i;
                    break;
                }
            }
        }
        if (newRow < 0)
            newRow = 0;
        peersListBox.selectRow(newRow, false, true);
    }

    peersListBox.repaint();
    updateSendButtonStates();
}

void MobileTransferDialog::updateSendButtonStates()
{
    const bool hasPeer = peersListBox.getSelectedRow() >= 0
                      && peersListBox.getSelectedRow() < static_cast<int>(displayedPeers.size());
    const bool hasLoadedFile = audioEngine.getCurrentFile().existsAsFile();

    sendLoadedButton.setEnabled(!isTransferring && hasPeer && hasLoadedFile);
    browseSendButton.setEnabled(!isTransferring && hasPeer);
    sendLoadedButton.setAlpha(sendLoadedButton.isEnabled() ? 1.0f : 0.45f);
    browseSendButton.setAlpha(browseSendButton.isEnabled() ? 1.0f : 0.45f);

    if (hasLoadedFile)
        sendLoadedButton.setTooltip("Send " + audioEngine.getCurrentFile().getFileName() + " via LocalSend");
    else
        sendLoadedButton.setTooltip("Load a sample first, or click Browse & Send File...");
}

int MobileTransferDialog::getNumRows()
{
    return std::max(1, static_cast<int>(displayedPeers.size()));
}

void MobileTransferDialog::paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (displayedPeers.empty())
    {
        g.setColour(OpenWavLookAndFeel::textSecondary);
        g.setFont(juce::Font(juce::FontOptions(12.0f)));
        g.drawText("No LocalSend devices found yet — open LocalSend on your device or add its IP above.",
                   12, 0, width - 24, height, juce::Justification::centred);
        return;
    }

    if (rowNumber < 0 || rowNumber >= static_cast<int>(displayedPeers.size()))
        return;

    const auto& peer = displayedPeers[static_cast<size_t>(rowNumber)];
    auto area = juce::Rectangle<int>(0, 0, width, height);

    if (rowIsSelected)
    {
        g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.18f));
        g.fillRect(area);
        g.setColour(OpenWavLookAndFeel::accentCyan);
        g.fillRect(0, 0, 3, height);
    }
    else if (rowNumber % 2 == 1)
    {
        g.setColour(juce::Colours::white.withAlpha(0.025f));
        g.fillRect(area);
    }

    // Device type badge
    juce::String typeLabel = peer.deviceType.equalsIgnoreCase("mobile") ? "PHONE"
                           : peer.deviceType.equalsIgnoreCase("desktop") ? "PC"
                           : "DEV";
    auto badge = juce::Rectangle<float>(12.0f, static_cast<float>(height - 20) * 0.5f, 44.0f, 20.0f);
    g.setColour(OpenWavLookAndFeel::bgHover);
    g.fillRoundedRectangle(badge, 4.0f);
    g.setColour(OpenWavLookAndFeel::accentCyan);
    g.setFont(juce::Font(juce::FontOptions(9.0f).withStyle("Bold")));
    g.drawText(typeLabel, badge, juce::Justification::centred);

    // Alias + model + endpoint
    const int textX = 66;
    const int protoW = 54;
    g.setColour(OpenWavLookAndFeel::textPrimary);
    g.setFont(juce::Font(juce::FontOptions(12.5f).withStyle("Bold")));
    g.drawText(peer.alias, textX, 5, width - textX - protoW - 12, 18, juce::Justification::centredLeft, true);

    juce::String sub = peer.ipAddress + ":" + juce::String(peer.port);
    if (peer.deviceModel.isNotEmpty())
        sub = peer.deviceModel + "  •  " + sub;
    g.setColour(OpenWavLookAndFeel::textSecondary);
    g.setFont(juce::Font(juce::FontOptions(10.5f)));
    g.drawText(sub, textX, 22, width - textX - protoW - 12, 16, juce::Justification::centredLeft, true);

    // Protocol pill
    auto protoPill = juce::Rectangle<float>(static_cast<float>(width - protoW - 10),
                                            static_cast<float>(height - 18) * 0.5f,
                                            static_cast<float>(protoW), 18.0f);
    const bool isHttps = peer.protocol.equalsIgnoreCase("https");
    g.setColour(isHttps ? juce::Colour(0xff1e4d3a) : juce::Colour(0xff3b3b44));
    g.fillRoundedRectangle(protoPill, 9.0f);
    g.setColour(isHttps ? juce::Colour(0xff6ee7b7) : OpenWavLookAndFeel::textSecondary);
    g.setFont(juce::Font(juce::FontOptions(9.0f).withStyle("Bold")));
    g.drawText(peer.protocol.toUpperCase(), protoPill, juce::Justification::centred);
}

void MobileTransferDialog::selectedRowsChanged(int)
{
    updateSendButtonStates();
}

void MobileTransferDialog::probeManualIp()
{
    juce::String raw = manualIpEditor.getText().trim();
    if (raw.isEmpty())
        return;

    juce::String ip = raw;
    int port = LocalSendManager::kDefaultPort;
    if (raw.containsChar(':'))
    {
        ip = raw.upToFirstOccurrenceOf(":", false, false).trim();
        int parsedPort = raw.fromFirstOccurrenceOf(":", false, false).trim().getIntValue();
        if (parsedPort > 0) port = parsedPort;
    }

    transferStatusLabel.setText("Connecting to " + ip + ":" + juce::String(port) + "...", juce::dontSendNotification);
    transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    fileDetailLabel.setText("Checking LocalSend v2 API...", juce::dontSendNotification);

    localSendManager.probePeer(ip, port, [this](bool success, const juce::String& message) {
        transferStatusLabel.setText(message, juce::dontSendNotification);
        transferStatusLabel.setColour(juce::Label::textColourId,
                                      success ? OpenWavLookAndFeel::accentCyan : OpenWavLookAndFeel::favoriteRed);
        if (success)
        {
            manualIpEditor.clear();
            fileDetailLabel.setText("Device added — select it and click Send.", juce::dontSendNotification);
            refreshPeersList();
        }
        else
        {
            fileDetailLabel.setText("Ensure LocalSend is open and firewall allows port 53317.", juce::dontSendNotification);
        }
    });
}

void MobileTransferDialog::browseAndSendFile()
{
    fileChooser = std::make_unique<juce::FileChooser>(
        "Select File to Send via LocalSend",
        LocalSendManager::getReceiveDirectory(),
        "*");

    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this](const juce::FileChooser& chooser) {
            auto f = chooser.getResult();
            if (f.existsAsFile())
                sendSelectedFileToPeer(f);
        });
}

void MobileTransferDialog::sendSelectedFileToPeer(const juce::File& file)
{
    const int row = peersListBox.getSelectedRow();
    if (row < 0 || row >= static_cast<int>(displayedPeers.size()))
    {
        transferStatusLabel.setText("Select a LocalSend device first.", juce::dontSendNotification);
        transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::favoriteRed);
        return;
    }

    const auto peer = displayedPeers[static_cast<size_t>(row)];
    const juce::String pin = pinEditor.getText().trim();

    isTransferring = true;
    currentProgress = 0.02;
    progressBar.repaint();
    updateSendButtonStates();

    transferStatusLabel.setText("Waiting for " + peer.alias + " to accept...", juce::dontSendNotification);
    transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    fileDetailLabel.setText("Sending " + file.getFileName() + " (" + juce::File::descriptionOfSizeInBytes(file.getSize()) + ")",
                            juce::dontSendNotification);

    localSendManager.sendFileToPeer(peer, file, pin,
        [this](float progress) {
            currentProgress = juce::jlimit(0.0, 1.0, static_cast<double>(progress));
            progressBar.repaint();
        },
        [this](bool success, const juce::String& message) {
            isTransferring = false;
            currentProgress = success ? 1.0 : 0.0;
            progressBar.repaint();
            transferStatusLabel.setText(message, juce::dontSendNotification);
            transferStatusLabel.setColour(juce::Label::textColourId,
                                          success ? OpenWavLookAndFeel::accentCyan : OpenWavLookAndFeel::favoriteRed);
            fileDetailLabel.setText(success ? "Transfer completed via LocalSend v2." : "Check recipient screen and PIN settings.",
                                    juce::dontSendNotification);
            updateSendButtonStates();
        });
}

// ── Legacy OWMB Field Recorder Sync (Port 7777) ──

void MobileTransferDialog::discoveredDevicesChanged()
{
    auto devices = syncManager.getDiscoveredDevices();
    if (!devices.empty())
    {
        activeDeviceHost = devices[0].ipAddress;
        activeDevicePort = devices[0].port;
        activeDeviceName = devices[0].deviceName;
    }
}

void MobileTransferDialog::startOneButtonSync()
{
    if (isTransferring) return;

    auto devices = syncManager.getDiscoveredDevices();
    if (!devices.empty())
    {
        syncAllFromDevice(devices[0].ipAddress, devices[0].port);
        return;
    }

    if (activeDeviceHost.isNotEmpty())
    {
        syncAllFromDevice(activeDeviceHost, activeDevicePort);
        return;
    }

    transferStatusLabel.setText("Scanning Wi-Fi for OWMB Field Recorder...", juce::dontSendNotification);
    transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    fileDetailLabel.setText("Tip: You can also send files directly from the LocalSend app.", juce::dontSendNotification);

    syncManager.scanLocalSubnet([this](bool found) {
        if (found)
        {
            auto devs = syncManager.getDiscoveredDevices();
            if (!devs.empty())
            {
                syncAllFromDevice(devs[0].ipAddress, devs[0].port);
                return;
            }
        }
        transferStatusLabel.setText("No legacy Field Recorder found on port 7777.", juce::dontSendNotification);
        transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::favoriteRed);
        fileDetailLabel.setText("Use LocalSend above for universal iOS / Android / desktop transfers.", juce::dontSendNotification);
    });
}

void MobileTransferDialog::syncAllFromDevice(const juce::String& host, int port)
{
    isTransferring = true;
    currentProgress = 0.0;
    progressBar.repaint();
    updateSendButtonStates();

    transferStatusLabel.setText("Connecting to " + (activeDeviceName.isNotEmpty() ? activeDeviceName : host) + "...",
                                juce::dontSendNotification);
    transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);

    syncManager.fetchRecordings(host, port,
        [this, host, port](bool success, const std::vector<MobileRecordingItem>& items, const juce::String& error) {
            if (!success)
            {
                isTransferring = false;
                updateSendButtonStates();
                transferStatusLabel.setText("Connection failed: " + error, juce::dontSendNotification);
                transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::favoriteRed);
                return;
            }

            pendingItemsToDownload.clear();
            for (const auto& it : items)
                if (!it.isAlreadyDownloaded)
                    pendingItemsToDownload.push_back(it);

            if (pendingItemsToDownload.empty())
            {
                isTransferring = false;
                currentProgress = 1.0;
                progressBar.repaint();
                updateSendButtonStates();
                transferStatusLabel.setText("All " + juce::String(items.size()) + " recordings already synced!", juce::dontSendNotification);
                transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
                return;
            }

            downloadQueueIndex = 0;
            auto downloadNext = std::make_shared<std::function<void()>>();
            *downloadNext = [this, host, port, downloadNext]() {
                if (downloadQueueIndex < 0 || downloadQueueIndex >= static_cast<int>(pendingItemsToDownload.size()))
                {
                    isTransferring = false;
                    currentProgress = 1.0;
                    progressBar.repaint();
                    updateSendButtonStates();
                    transferStatusLabel.setText("Imported " + juce::String(pendingItemsToDownload.size()) + " field recordings!",
                                                juce::dontSendNotification);
                    transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
                    return;
                }

                const auto& item = pendingItemsToDownload[static_cast<size_t>(downloadQueueIndex)];
                auto destFile = MobileSyncManager::getRecordingsDirectory().getChildFile(item.name);

                transferStatusLabel.setText("Syncing (" + juce::String(downloadQueueIndex + 1) + "/" + juce::String(pendingItemsToDownload.size()) + "): " + item.name,
                                            juce::dontSendNotification);
                fileDetailLabel.setText(item.sizeFormatted + " - " + item.date, juce::dontSendNotification);

                syncManager.downloadRecording(host, port, item.name, destFile,
                    [this](float progress) {
                        double overall = (static_cast<double>(downloadQueueIndex) + static_cast<double>(progress))
                                       / static_cast<double>(pendingItemsToDownload.size());
                        currentProgress = juce::jlimit(0.0, 1.0, overall);
                        progressBar.repaint();
                    },
                    [this, downloadNext](bool ok, const juce::File& downloadedFile, const juce::String&) {
                        if (ok && downloadedFile.existsAsFile())
                            importFileToDatabase(downloadedFile, "lan-sync");
                        downloadQueueIndex++;
                        (*downloadNext)();
                    });
            };
            (*downloadNext)();
        });
}

void MobileTransferDialog::fileReceivedFromPhone(const juce::File& file)
{
    if (file.existsAsFile())
    {
        importFileToDatabase(file, "lan-sync");
        receivedFilesCount++;
        receivedCountLabel.setText("Received: " + juce::String(receivedFilesCount) + (receivedFilesCount == 1 ? " file" : " files"),
                                   juce::dontSendNotification);
        transferStatusLabel.setText("Direct push received: " + file.getFileName(), juce::dontSendNotification);
        transferStatusLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
        fileDetailLabel.setText("Auto-saved to OWMB_Recordings & indexed in library.", juce::dontSendNotification);
    }
}

void MobileTransferDialog::importFileToDatabase(const juce::File& file, const juce::String& sourceTag)
{
    if (!file.existsAsFile()) return;

    const auto ext = file.getFileExtension().toLowerCase();
    const bool isAudio = (ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".mp3"
                       || ext == ".flac" || ext == ".ogg" || ext == ".m4a");
    if (!isAudio)
        return;

    auto recDir = LocalSendManager::getReceiveDirectory();
    dbManager.addScanFolder(recDir.getFullPathName());

    MediaItem item;
    item.id = juce::String::toHexString(file.getFullPathName().hashCode64());
    item.filePath = file.getFullPathName();
    item.fileName = file.getFileName();
    item.fileExtension = ext;
    item.fileSizeBytes = file.getSize();
    item.dateAddedMs = file.getLastModificationTime().toMilliseconds();

    juce::AudioFormatManager formatMgr;
    formatMgr.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader(formatMgr.createReaderFor(file));
    if (reader != nullptr)
    {
        item.sampleRate = reader->sampleRate;
        item.durationSeconds = static_cast<double>(reader->lengthInSamples)
                             / (reader->sampleRate > 0.0 ? reader->sampleRate : 44100.0);
        item.numChannels = static_cast<int>(reader->numChannels);
        item.bitDepth = static_cast<int>(reader->bitsPerSample);
    }
    else
    {
        item.sampleRate = 44100.0;
        item.numChannels = 2;
        item.bitDepth = 24;
    }

    item.bpm = TagDatabaseManager::extractBpmFromFilename(file.getFileNameWithoutExtension());
    auto tags = TagDatabaseManager::inferTagsFromPath(file.getFullPathName(), item.durationSeconds, item.numChannels);
    tags.insert("field-recording");
    tags.insert("mobile");
    if (sourceTag.isNotEmpty())
        tags.insert(sourceTag);
    item.tags = tags;
    TagDatabaseManager::sanitizeItem(item);
    item.precomputeCachedStrings();

    dbManager.addOrUpdateItem(item);
    dbManager.notifyIndexUpdated();
    dbManager.notifyTagsUpdated();
}

void MobileTransferDialog::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark);
    auto bounds = getLocalBounds().toFloat().reduced(14.0f);

    // Header Card
    auto headerCard = bounds.removeFromTop(56.0f);
    g.setColour(OpenWavLookAndFeel::bgHeader);
    g.fillRoundedRectangle(headerCard, 8.0f);
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawRoundedRectangle(headerCard, 8.0f, 1.0f);

    bounds.removeFromTop(10.0f);

    // Bottom Bar Card
    auto bottomCard = bounds.removeFromBottom(48.0f);
    g.setColour(OpenWavLookAndFeel::bgCard);
    g.fillRoundedRectangle(bottomCard, 8.0f);
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawRoundedRectangle(bottomCard, 8.0f, 1.0f);

    bounds.removeFromBottom(10.0f);

    // Main Card
    g.setColour(OpenWavLookAndFeel::bgCard);
    g.fillRoundedRectangle(bounds, 8.0f);
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawRoundedRectangle(bounds, 8.0f, 1.0f);

    auto topAccent = bounds.removeFromTop(2.0f).reduced(20.0f, 0.0f);
    g.setColour(OpenWavLookAndFeel::accentCyan);
    g.fillRect(topAccent);
}

void MobileTransferDialog::resized()
{
    auto bounds = getLocalBounds().reduced(14);

    // Header Card (56px)
    auto headerArea = bounds.removeFromTop(56).reduced(14, 8);
    titleLabel.setBounds(headerArea.removeFromTop(22));
    subtitleLabel.setBounds(headerArea.removeFromTop(16));

    bounds.removeFromTop(10);

    // Bottom Bar Card (48px)
    auto bottomArea = bounds.removeFromBottom(48).reduced(12, 9);
    openFolderButton.setBounds(bottomArea.removeFromLeft(196).withHeight(30));
    closeButton.setBounds(bottomArea.removeFromRight(90).withHeight(30));

    bounds.removeFromBottom(10);

    // Main Content Card
    auto content = bounds.reduced(16, 12);

    // Row 1: Discovery header + Scan
    auto discHeader = content.removeFromTop(24);
    scanButton.setBounds(discHeader.removeFromRight(68));
    devicesSectionLabel.setBounds(discHeader);
    content.removeFromTop(6);

    // Row 2: Manual IP row
    auto ipRow = content.removeFromTop(26);
    addIpButton.setBounds(ipRow.removeFromRight(80));
    ipRow.removeFromRight(6);
    manualIpEditor.setBounds(ipRow);
    content.removeFromTop(8);

    // Peers ListBox
    peersListBox.setBounds(content.removeFromTop(136));
    content.removeFromTop(12);

    // Send header + optional PIN
    auto sendHeader = content.removeFromTop(22);
    pinEditor.setBounds(sendHeader.removeFromRight(92));
    sendHeader.removeFromRight(4);
    pinLabel.setBounds(sendHeader.removeFromRight(32));
    sendSectionLabel.setBounds(sendHeader);
    content.removeFromTop(6);

    // Send buttons
    auto sendBtnRow = content.removeFromTop(34);
    int halfW = (sendBtnRow.getWidth() - 8) / 2;
    sendLoadedButton.setBounds(sendBtnRow.removeFromLeft(halfW));
    sendBtnRow.removeFromLeft(8);
    browseSendButton.setBounds(sendBtnRow);
    content.removeFromTop(12);

    // Receive toggle + received count + legacy button
    auto recvRow = content.removeFromTop(26);
    legacySyncButton.setBounds(recvRow.removeFromRight(154));
    recvRow.removeFromRight(8);
    receivedCountLabel.setBounds(recvRow.removeFromRight(110));
    autoAcceptToggle.setBounds(recvRow);
    content.removeFromTop(10);

    // Progress bar + status text
    progressBar.setBounds(content.removeFromTop(16));
    content.removeFromTop(6);
    transferStatusLabel.setBounds(content.removeFromTop(20));
    content.removeFromTop(2);
    fileDetailLabel.setBounds(content.removeFromTop(16));
}

} // namespace openwav
