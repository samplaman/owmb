#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
 #include <juce_gui_extra/juce_gui_extra.h>
#endif

#include "../Database/TagDatabaseManager.h"
#include "../Scanner/LibraryScanner.h"
#include "../Audio/AudioEngine.h"
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace openwav
{

struct CommunityLibraryItem
{
    int id { 0 };
    juce::String slug;
    juce::String title;
    juce::String description;
    juce::String category;
    juce::StringArray formats;
    juce::StringArray tags;
    juce::String license;
    int bpm { 0 };
    juce::String musicalKey;
    int fileCount { 0 };
    int64_t fileSize { 0 };
    juce::String humanSize;
    int downloads { 0 };
    int likes { 0 };
    juce::String createdAt;
    juce::String storageBackend;

    juce::String coverUrl;
    juce::String previewUrl;
    juce::String downloadUrl;
    juce::String externalDownloadUrl;
    juce::String pixeldrainDownloadUrl;
    juce::String pageUrl;

    juce::String authorUsername;
    juce::String authorDisplayName;
    juce::String authorProfileUrl;

    // Local runtime state
    bool isInstalled { false };
    juce::File localDir;
    bool isDownloading { false };
    bool isExtracting { false };
    double progress { 0.0 };
    int64_t bytesDownloaded { 0 };
    int64_t totalBytes { 0 };
    bool isFailed { false };
    juce::String failReason;
    bool isPreviewLoading { false };
    bool isPreviewPlaying { false };
    juce::Image coverImage;
    bool coverRequested { false };
};

class CommunityLibrariesComponent : public juce::Component,
                                    public juce::TextEditor::Listener,
                                    public AudioEngineListener
{
public:
    CommunityLibrariesComponent(TagDatabaseManager& db,
                                LibraryScanner& scanner,
                                AudioEngine& audio);
    ~CommunityLibrariesComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void visibilityChanged() override;

    // AudioEngineListener
    void playbackStateChanged(bool isPlaying) override;

    // Catalog & library actions
    void fetchCatalog(bool forceRefresh = false);
    void downloadOrLoadLibrary(const juce::String& slug, bool createNewRackSlot, bool forceRedownload = false);
    void cancelDownload(const juce::String& slug);
    void togglePreview(const juce::String& slug);
    void selectLibrary(const juce::String& slug);
    void filterByTag(const juce::String& tag);
    void addInstalledLibraryToLocalScanner(const juce::String& slug);
    void clearAllFilters();
    void scanAllInstalledLibraries();
    void showMoreMenu();
    void updateStatusSummary();

    static juce::File getCommunityLibrariesRootDir();
    static juce::File getCommunityCacheDir();

    // Callbacks wired by PluginEditor
    std::function<void(const juce::File& extractedDir, const CommunityLibraryItem& item, bool createNewRackSlot)> onLoadIntoSamplerRequested;
    std::function<void(const juce::File& dir)> onLibraryFolderAdded;

private:
    class LibraryCardComponent;
    class CardGridContainer;
    class DetailInspectorPanel;

    void textEditorTextChanged(juce::TextEditor& editor) override;

    bool parseCatalogJson(const juce::String& jsonText, std::vector<CommunityLibraryItem>& outItems) const;
    void applyFetchedCatalog(std::vector<CommunityLibraryItem> fetched, bool fromCache, const juce::String& errorMsg = {});
    void rebuildFilterOptions();
    void applyFiltersAndSort();
    void rebuildCards();
    void refreshCardForSlug(const juce::String& slug);
    void refreshInspector();
    void updateInstalledStatuses();
    void requestCoverImageIfNeeded(const juce::String& slug);
    CommunityLibraryItem* findItemBySlug(const juce::String& slug);
    const CommunityLibraryItem* findItemBySlug(const juce::String& slug) const;

    static juce::String formatRelativeDate(const juce::String& isoDate);
    static juce::String formatBytes(int64_t bytes);
    static juce::String normalizeDownloadUrl(const juce::String& rawUrl);

    TagDatabaseManager& dbManager;
    LibraryScanner& libraryScanner;
    AudioEngine& audioEngine;

    // Top Header Controls
    juce::Label titleLabel;
    juce::TextButton siteLinkButton { "owmbaudio.com" };
    juce::Label statusPillLabel;
    juce::TextButton refreshButton { "Refresh" };
    juce::TextButton openFolderButton { "Folder" };
    juce::TextButton submitPackButton { "Submit Pack" };
    juce::TextButton moreMenuButton { "More" };

    // Filter Bar Controls
    juce::TextEditor searchEditor;
    juce::TextButton clearSearchButton { "X" };
    juce::ComboBox categoryFilterBox;
    juce::ComboBox formatFilterBox;
    juce::ComboBox sortBox;
    juce::ToggleButton installedOnlyToggle { "Installed" };
    juce::TextButton viewModeButton { "List View" };
    juce::TextButton clearFiltersButton { "Clear Filters" };
    bool compactListMode { false };

    // Main Card Grid & Right Inspector
    juce::Viewport cardsViewport;
    std::unique_ptr<CardGridContainer> cardsContainer;
    std::unique_ptr<DetailInspectorPanel> inspectorPanel;
    juce::TextButton retryButton { "Retry Connection" };

    // Data state
    std::vector<CommunityLibraryItem> allLibraries;
    std::vector<juce::String> displayedSlugs;
    juce::String selectedSlug;
    juce::String activePreviewSlug;
    juce::File activePreviewFile;

    bool hasFetchedOnce { false };
    std::atomic<bool> isFetchingCatalog { false };
    bool catalogLoadFailed { false };
    juce::String catalogErrorText;
    bool showingCachedCatalog { false };

    // Background thread pools and cancellation tokens
    std::shared_ptr<std::atomic<bool>> aliveToken { std::make_shared<std::atomic<bool>>(true) };
    juce::CriticalSection cancelMapLock;
    std::map<juce::String, std::shared_ptr<std::atomic<bool>>> downloadCancelFlags;

    juce::ThreadPool metaPool { juce::ThreadPoolOptions().withNumberOfThreads(3) };
    juce::ThreadPool downloadPool { juce::ThreadPoolOptions().withNumberOfThreads(2) };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CommunityLibrariesComponent)
};

} // namespace openwav
