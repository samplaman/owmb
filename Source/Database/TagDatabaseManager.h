#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
 #include <juce_events/juce_events.h>
#endif

#include "../Models/MediaItem.h"
#include "SearchIndex.h"
#include <atomic>
#include <memory>
#include <vector>
#include <map>
#include <set>

namespace openwav
{

class TagDatabaseListener
{
public:
    virtual ~TagDatabaseListener() = default;
    virtual void libraryIndexUpdated() = 0;
    virtual void tagsUpdated() = 0;
};

class TagDatabaseManager : private juce::Timer
{
public:
    TagDatabaseManager();
    ~TagDatabaseManager() override;

    void triggerAsyncSave();

    // Data Access & Query
    std::vector<MediaItem> getAllItems() const;
    std::vector<MediaItem> getFilteredItems(const juce::String& searchKeyword,
                                           const std::set<juce::String>& selectedTags,
                                           bool matchAllTags,
                                           const juce::String& extensionFilter,
                                           bool favoritesOnly,
                                           SampleTypeFilter sampleTypeFilter = SampleTypeFilter::All) const;

    std::set<juce::String> getAllKnownTags() const;
    std::map<juce::String, int> getTagFrequencies() const;

    // Item Operations
    bool getItemById(const juce::String& itemId, MediaItem& item) const;
    void addOrUpdateItem(const MediaItem& item);
    void addItems(const std::vector<MediaItem>& items, bool saveNow = true, bool notifyListeners = true);
    void addTagToItem(const juce::String& itemId, const juce::String& tag);
    void removeTagFromItem(const juce::String& itemId, const juce::String& tag);
    void addTagToItems(const std::vector<juce::String>& itemIds, const juce::String& tag, bool replaceCategoryTag = false);
    void removeTagFromItems(const std::vector<juce::String>& itemIds, const juce::String& tag);
    int recheckPathTagsForDatabase();
    void toggleFavorite(const juce::String& itemId);
    void setRating(const juce::String& itemId, int rating);
    void setComment(const juce::String& itemId, const juce::String& comment);
    void setSampleTypeOverride(const juce::String& itemId, int overrideMode);
    void removeMissingFiles();
    void clearLibrary();
    void clearAllData();
    void reTagAllItems(std::function<void(float progress, int processed, int total)> progressCallback = nullptr,
                       std::function<void()> completionCallback = nullptr);

    // Listener Notifications
    void notifyIndexUpdated();
    void notifyTagsUpdated();

    // Tag, Category & Metadata Auto-Inference Helpers (Single Source of Truth)
    static std::set<juce::String> inferTagsFromPath(const juce::String& filePath, double durationSeconds = 0.0, int numChannels = 0);
    static void sanitizeTags(std::set<juce::String>& tags);
    static void sanitizeItem(MediaItem& item);
    static bool isTechnicalOrModifierTag(const juce::String& tag);
    static bool hasSemanticCategoryTag(const std::set<juce::String>& tags);
    static bool isGenericFallbackCategoryTag(const juce::String& tag);
    static bool looksLikeMultiSampleFilename(const juce::String& fileNameNoExt);
    static juce::String getPrimaryCategoryTag(const std::set<juce::String>& tags);
    static juce::String getCanonicalCategory(const juce::String& tag);
    static juce::String getCanonicalCategoryForItem(const MediaItem& item);
    static bool areCategoriesCompatible(const juce::String& catA, const juce::String& catB);
    static void classifyFromAudioFeatures(MediaItem& item);
    static double extractBpmFromFilename(const juce::String& text);
    static double calculateAcousticDistance(const MediaItem& a, const MediaItem& b);
    static float calculateMatchPercentage(const MediaItem& a, const MediaItem& b);

    // Persistence
    void loadFromFile();
    void saveToFile();

    // Listeners
    void addListener(TagDatabaseListener* listener);
    void removeListener(TagDatabaseListener* listener);

    // Scan Folders Persistence
    void addScanFolder(const juce::String& folderPath);
    void removeScanFolder(const juce::String& folderPath);
    std::vector<juce::String> getScanFolders() const;

    // Excluded Folders / Subfolder Deselect Persistence
    void addExcludedFolder(const juce::String& folderPath);
    void removeExcludedFolder(const juce::String& folderPath);
    bool isFolderExcluded(const juce::String& path) const;
    std::vector<juce::String> getExcludedFolders() const;

    // Pixeldrain Settings Persistence
    juce::String getPixeldrainApiKey() const;
    void setPixeldrainApiKey(const juce::String& apiKey);
    juce::String getDownloadFolder() const;
    void setDownloadFolder(const juce::String& folderPath);

    // Theme & Rendering Settings Persistence
    bool isDarkMode() const;
    void setDarkMode(bool useDark);
    juce::String getPrimaryColourHex() const;
    void setPrimaryColourHex(const juce::String& hex);
    float getUiScale() const;
    void setUiScale(float scale);
    juce::String getLanguageCode() const;
    void setLanguageCode(const juce::String& code);
    bool useFileBrowserLeftPanel() const;
    void setUseFileBrowserLeftPanel(bool useFileBrowser);
    bool isReverse3DDrag() const;
    void setReverse3DDrag(bool reverse);

private:
    void timerCallback() override;
    juce::File getDatabaseFile() const;

    bool isPathExcludedUnlocked(const juce::String& path) const;

    mutable juce::CriticalSection lock;
    std::map<juce::String, MediaItem> itemsMap; // ID -> MediaItem
    SearchIndex searchIndex;                    // Incremental trigram index over itemsMap
    std::set<juce::String> scanFolders;
    std::set<juce::String> excludedFolders;
    juce::String pixeldrainApiKey { "https://pixeldrain.com/d/BCLFaT9q" };
    juce::String downloadFolder;
    bool darkThemeActive = true;
    juce::String primaryColourHex;
    float uiScale = 1.0f;
    juce::String languageCode { "en" };
    bool leftPanelFileBrowser = true;
    bool reverse3DDrag = false;
    juce::ListenerList<TagDatabaseListener> listeners;
    std::shared_ptr<std::atomic<bool>> aliveToken = std::make_shared<std::atomic<bool>>(true);
};

} // namespace openwav
