#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
#endif

#include "../Database/TagDatabaseManager.h"
#include "../Audio/AudioEngine.h"
#include "../Models/MediaItem.h"

#include <functional>
#include <memory>
#include <set>
#include <vector>

namespace openwav
{

class FileBrowserPanelComponent : public juce::Component,
                                  public TagDatabaseListener,
                                  private juce::Timer
{
public:
    FileBrowserPanelComponent(TagDatabaseManager& db, AudioEngine& engine);
    ~FileBrowserPanelComponent() override;

    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;

    void setRootDirectory(const juce::File& dir);
    juce::File getRootDirectory() const { return currentRootDir; }
    void showAllLibraryMedia();
    bool isShowingAllLibraryMedia() const { return showingAllLibraryMedia; }
    void refresh();
    void emitDisplayedItems();
    const std::vector<MediaItem>& getMediaItems() const { return currentMediaItems; }

    // TagDatabaseListener callbacks
    void libraryIndexUpdated() override;
    void tagsUpdated() override;

    // Callbacks wired to OpenWavAudioProcessorEditor
    std::function<void(const MediaItem&)> onEditSampleRequested;
    std::function<void(const MediaItem&)> onAddToSampleMapRequested;
    std::function<void(const MediaItem&)> onAutoSliceRequested;
    std::function<void(const juce::File&)> onAddFolderToLibraryRequested;
    std::function<void(const std::vector<MediaItem>& items, const juce::String& folderPath)> onDisplayedItemsChanged;
    std::function<void(const MediaItem& item)> onFileSelected;

private:
    class FolderTreeItem;

    static bool isSupportedAudioExtension(const juce::String& extLower);
    static bool isCompatibleOwmbExtension(const juce::String& extLower);

    void selectFolder(const juce::File& dir);
    void toggleFolderInSelection(const juce::File& dir);
    void clearMultiSelection();
    bool isFolderSelected(const juce::File& dir) const;
    void loadMediaForSelectedFolders();
    void loadMediaForFolder(const juce::File& dir);
    void loadAllLibraryMedia();
    void promptCreateNewFolder(const juce::File& parentDir);
    void promptRenameFolder(const juce::File& folder);
    void promptDeleteFolder(const juce::File& folder);
    void promptTagFolderSamples(const juce::File& folder);
    void moveFilesToFolder(const juce::StringArray& filePaths, const juce::File& targetDir);
    void showPlacesMenu();
    void showFolderContextMenu(const juce::File& folder);
    void updateColours();
    void timerCallback() override;

    TagDatabaseManager& dbManager;
    AudioEngine& audioEngine;

    juce::Label headerLabel { {}, "FOLDERS" };
    juce::TextButton newFolderButton { "+" };
    juce::TextButton placesButton { "Folder" };
    juce::TextButton autoTagButton { "Auto-Tag Library" };
    juce::TextButton refreshButton { "Refresh" };
    juce::TextButton allLibraryButton { "All Scanned Media" };
    bool isAutoTagging { false };
    float spinnerAngle { 0.0f };

    juce::TreeView treeView;
    std::unique_ptr<FolderTreeItem> rootItem;

    juce::Label footerLabel;

    juce::File currentRootDir;
    juce::File selectedDir;
    std::set<juce::String> multiSelectedPaths;
    std::vector<MediaItem> currentMediaItems;
    bool showingAllLibraryMedia { false };

    std::unique_ptr<juce::FileChooser> folderChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FileBrowserPanelComponent)
};

} // namespace openwav
