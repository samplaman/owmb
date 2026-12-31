#include "FileBrowserPanelComponent.h"
#include "OpenWavLookAndFeel.h"
#include "ToastOverlay.h"

#include <algorithm>
#include <map>

namespace openwav
{

namespace
{
void drawFlatFolderIcon(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, bool filled)
{
    juce::Path p;
    const float x = r.getX();
    const float y = r.getY();
    const float w = r.getWidth();
    const float h = r.getHeight();
    p.startNewSubPath(x, y + h * 0.18f);
    p.lineTo(x + w * 0.40f, y + h * 0.18f);
    p.lineTo(x + w * 0.50f, y + h * 0.32f);
    p.lineTo(x + w, y + h * 0.32f);
    p.lineTo(x + w, y + h * 0.90f);
    p.lineTo(x, y + h * 0.90f);
    p.closeSubPath();
    g.setColour(colour.withAlpha(filled ? 0.30f : 0.14f));
    g.fillPath(p);
    g.setColour(colour.withAlpha(filled ? 1.0f : 0.80f));
    g.strokePath(p, juce::PathStrokeType(1.1f));
}
} // namespace

class FileBrowserPanelComponent::FolderTreeItem : public juce::TreeViewItem
{
public:
    FolderTreeItem(FileBrowserPanelComponent& ownerComp, const juce::File& dir)
        : owner(ownerComp), folder(dir)
    {
        displayName = dir.getFileName().isNotEmpty() ? dir.getFileName() : dir.getFullPathName();
        subfoldersPopulated = false;
        checkHasSubfolders();
    }

    const juce::File& getFolder() const { return folder; }

    bool mightContainSubItems() override
    {
        return hasSubfolders;
    }

    juce::String getUniqueName() const override
    {
        return folder.getFullPathName();
    }

    int getItemHeight() const override
    {
        return 23;
    }

    void itemOpennessChanged(bool isNowOpen) override
    {
        if (isNowOpen && !subfoldersPopulated)
            populateSubfolders();
    }

    void itemClicked(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            owner.showFolderContextMenu(folder);
            return;
        }
        if (e.mods.isCommandDown() || e.mods.isCtrlDown())
        {
            owner.toggleFolderInSelection(folder);
            return;
        }
        owner.selectFolder(folder);
    }

    void itemDoubleClicked(const juce::MouseEvent& e) override
    {
        if (e.mods.isCommandDown() || e.mods.isCtrlDown())
            return;
        if (mightContainSubItems())
            setOpen(!isOpen());
    }

    void itemSelectionChanged(bool /*isNowSelected*/) override
    {
        // Selection is driven explicitly in itemClicked so JUCE's single-row
        // TreeView selection never clears multiSelectedPaths on right-click
        // or Cmd/Ctrl+click.
    }

    bool isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails) override
    {
        const auto desc = dragSourceDetails.description.toString();
        return desc.startsWith("OWMB_MOVE:");
    }

    void itemDropped(const juce::DragAndDropTarget::SourceDetails& dragSourceDetails, int /*insertIndex*/) override
    {
        const auto desc = dragSourceDetails.description.toString();
        if (!desc.startsWith("OWMB_MOVE:"))
            return;

        juce::StringArray paths;
        paths.addLines(desc.substring(10));
        paths.removeEmptyStrings();
        if (!paths.isEmpty())
            owner.moveFilesToFolder(paths, folder);
    }

    bool isInterestedInFileDrag(const juce::StringArray& files) override
    {
        return !files.isEmpty();
    }

    void filesDropped(const juce::StringArray& files, int /*insertIndex*/) override
    {
        if (!files.isEmpty())
            owner.moveFilesToFolder(files, folder);
    }

    void paintItem(juce::Graphics& g, int width, int height) override
    {
        const bool selected = owner.isFolderSelected(folder);
        if (selected)
        {
            g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.14f));
            g.fillRect(0, 0, width, height);
            g.setColour(OpenWavLookAndFeel::accentCyan);
            g.fillRect(0, 0, 2, height);
        }

        const auto iconRect = juce::Rectangle<float>(4.0f, (height - 12.0f) * 0.5f, 13.0f, 12.0f);
        drawFlatFolderIcon(g, iconRect, OpenWavLookAndFeel::accentCyan, selected || isOpen());

        const int textX = juce::roundToInt(iconRect.getRight() + 7.0f);
        const int textW = std::max(16, width - textX - 6);
        g.setFont(OpenWavLookAndFeel::getBodyFont(12.0f, selected));
        g.setColour(selected ? OpenWavLookAndFeel::accentCyan : OpenWavLookAndFeel::textPrimary);
        g.drawText(displayName, textX, 0, textW, height, juce::Justification::centredLeft, true);
    }

    void refreshSubfolders()
    {
        clearSubItems();
        subfoldersPopulated = false;
        checkHasSubfolders();
        if (isOpen())
            populateSubfolders();
    }

private:
    void checkHasSubfolders()
    {
        juce::RangedDirectoryIterator iter(folder, false, "*", juce::File::findDirectories | juce::File::ignoreHiddenFiles);
        hasSubfolders = (iter != juce::end(iter));
    }

    void populateSubfolders()
    {
        subfoldersPopulated = true;
        juce::Array<juce::File> subDirs;
        folder.findChildFiles(subDirs, juce::File::findDirectories | juce::File::ignoreHiddenFiles, false);

        std::vector<juce::File> sorted;
        sorted.reserve(static_cast<size_t>(subDirs.size()));
        for (const auto& d : subDirs)
            sorted.push_back(d);

        std::sort(sorted.begin(), sorted.end(), [](const juce::File& a, const juce::File& b) {
            return a.getFileName().compareIgnoreCase(b.getFileName()) < 0;
        });

        for (const auto& d : sorted)
            addSubItem(new FolderTreeItem(owner, d));

        hasSubfolders = !sorted.empty();
    }

    FileBrowserPanelComponent& owner;
    juce::File folder;
    juce::String displayName;
    bool hasSubfolders { false };
    bool subfoldersPopulated { false };
};

FileBrowserPanelComponent::FileBrowserPanelComponent(TagDatabaseManager& db, AudioEngine& engine)
    : dbManager(db), audioEngine(engine)
{
    dbManager.addListener(this);

    headerLabel.setFont(OpenWavLookAndFeel::getSectionHeaderFont(10.0f));
    headerLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    addAndMakeVisible(headerLabel);

    newFolderButton.setComponentID("iconOnlyBtn");
    newFolderButton.setTooltip("Create a new folder inside the selected folder");
    newFolderButton.onClick = [this] {
        promptCreateNewFolder(selectedDir.isDirectory() ? selectedDir : currentRootDir);
    };
    addAndMakeVisible(newFolderButton);

    placesButton.setComponentID("iconOnlyBtn");
    placesButton.setTooltip("Choose root folder or jump to a place");
    placesButton.onClick = [this] { showPlacesMenu(); };
    addAndMakeVisible(placesButton);

    refreshButton.setComponentID("iconOnlyBtn");
    refreshButton.setTooltip("Refresh directory tree");
    refreshButton.onClick = [this] { refresh(); };
    addAndMakeVisible(refreshButton);

    autoTagButton.setComponentID("iconOnlyBtn");
    autoTagButton.setTooltip("Auto-Tag Library");
    autoTagButton.onClick = [this] {
        if (isAutoTagging)
            return;

        isAutoTagging = true;
        spinnerAngle = 0.0f;
        autoTagButton.setEnabled(false);
        autoTagButton.setAlpha(0.0f);
        autoTagButton.setTooltip("Auto-Tagging (0%)...");
        startTimerHz(30);
        repaint(autoTagButton.getBounds());

        juce::Component::SafePointer<FileBrowserPanelComponent> safeThis(this);
        dbManager.reTagAllItems(
            [safeThis](float progress, int /*processed*/, int /*total*/) {
                if (safeThis == nullptr)
                    return;
                const int pct = juce::roundToInt(progress * 100.0f);
                safeThis->autoTagButton.setTooltip("Auto-Tagging (" + juce::String(pct) + "%)...");
            },
            [safeThis] {
                if (safeThis == nullptr)
                    return;
                safeThis->stopTimer();
                safeThis->isAutoTagging = false;
                safeThis->autoTagButton.setAlpha(1.0f);
                safeThis->autoTagButton.setEnabled(true);
                safeThis->autoTagButton.setTooltip("Auto-Tag Library");
                safeThis->repaint(safeThis->autoTagButton.getBounds());
                if (safeThis->showingAllLibraryMedia)
                    safeThis->loadAllLibraryMedia();
                else if (safeThis->selectedDir.isDirectory() || !safeThis->multiSelectedPaths.empty())
                    safeThis->loadMediaForSelectedFolders();
                ToastOverlay::show("Library auto-tagging complete");
            });
    };
    addAndMakeVisible(autoTagButton);

    OpenWavLookAndFeel::groupButtons({ &newFolderButton, &placesButton, &autoTagButton, &refreshButton });

    allLibraryButton.setTooltip("Show all scanned media in your library");
    allLibraryButton.setClickingTogglesState(false);
    allLibraryButton.onClick = [this] { showAllLibraryMedia(); };
    addAndMakeVisible(allLibraryButton);

    treeView.setIndentSize(14);
    treeView.setDefaultOpenness(false);
    treeView.setMultiSelectEnabled(false);
    treeView.setRootItemVisible(true);
    treeView.setOpenCloseButtonsVisible(true);
    addAndMakeVisible(treeView);

    footerLabel.setFont(OpenWavLookAndFeel::getBodyFont(10.5f));
    footerLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    footerLabel.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(footerLabel);

    updateColours();

    // Start at the first existing scanned library folder, or fall back to Music / Home.
    juce::File initialDir;
    for (const auto& path : dbManager.getScanFolders())
    {
        juce::File candidate(path);
        if (candidate.isDirectory())
        {
            initialDir = candidate;
            break;
        }
    }
    if (!initialDir.isDirectory())
        initialDir = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
    if (!initialDir.isDirectory())
        initialDir = juce::File::getSpecialLocation(juce::File::userHomeDirectory);

    setRootDirectory(initialDir);
}

FileBrowserPanelComponent::~FileBrowserPanelComponent()
{
    stopTimer();
    dbManager.removeListener(this);
    treeView.setRootItem(nullptr);
    rootItem.reset();
}

void FileBrowserPanelComponent::timerCallback()
{
    if (!isAutoTagging)
    {
        stopTimer();
        return;
    }
    spinnerAngle += 0.22f;
    if (spinnerAngle >= juce::MathConstants<float>::twoPi)
        spinnerAngle -= juce::MathConstants<float>::twoPi;
    repaint(autoTagButton.getBounds());
}

void FileBrowserPanelComponent::paintOverChildren(juce::Graphics& g)
{
    if (!isAutoTagging)
        return;

    const auto b = autoTagButton.getBounds().toFloat();
    const float cx = b.getCentreX();
    const float cy = b.getCentreY();
    const float r = std::min(b.getWidth(), b.getHeight()) * 0.30f;

    // Subtle track circle
    g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.22f));
    g.drawEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f, 1.8f);

    // Spinning arc
    juce::Path arc;
    arc.addCentredArc(cx, cy, r, r, spinnerAngle, 0.0f, juce::MathConstants<float>::pi * 1.35f, true);
    g.setColour(OpenWavLookAndFeel::accentCyan);
    g.strokePath(arc, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void FileBrowserPanelComponent::updateColours()
{
    headerLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    footerLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    allLibraryButton.setColour(juce::TextButton::buttonColourId,
                               showingAllLibraryMedia
                                   ? OpenWavLookAndFeel::accentCyan.withAlpha(0.18f)
                                   : OpenWavLookAndFeel::bgDark.withAlpha(0.45f));
    allLibraryButton.setColour(juce::TextButton::textColourOffId,
                               showingAllLibraryMedia
                                   ? OpenWavLookAndFeel::accentCyan
                                   : OpenWavLookAndFeel::textPrimary);
    treeView.setColour(juce::TreeView::backgroundColourId, OpenWavLookAndFeel::bgCard);
    treeView.setColour(juce::TreeView::linesColourId, OpenWavLookAndFeel::borderColour.withAlpha(0.28f));
    treeView.setColour(juce::TreeView::selectedItemBackgroundColourId, juce::Colours::transparentBlack);
}

void FileBrowserPanelComponent::lookAndFeelChanged()
{
    updateColours();
    repaint();
}

void FileBrowserPanelComponent::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgCard);

    // Subtle right divider
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawRect(getLocalBounds().removeFromRight(1));

    OpenWavLookAndFeel::drawButtonGroup(g, { &newFolderButton, &placesButton, &autoTagButton, &refreshButton });

    // Subtle header divider
    const int headerRuleY = allLibraryButton.getY() - 3;
    g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.55f));
    g.drawHorizontalLine(headerRuleY, 8.0f, static_cast<float>(getWidth() - 8));

    // Flat footer bar
    const int footerY = footerLabel.getY() - 3;
    g.setColour(OpenWavLookAndFeel::bgDark.withAlpha(0.35f));
    g.fillRect(0, footerY, getWidth() - 1, getHeight() - footerY);
    g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.55f));
    g.drawHorizontalLine(footerY, 0.0f, static_cast<float>(getWidth() - 1));
}

void FileBrowserPanelComponent::resized()
{
    auto area = getLocalBounds().reduced(8, 8);

    auto headerRow = area.removeFromTop(22);
    refreshButton.setBounds(headerRow.removeFromRight(24));
    headerRow.removeFromRight(3);
    autoTagButton.setBounds(headerRow.removeFromRight(24));
    headerRow.removeFromRight(3);
    placesButton.setBounds(headerRow.removeFromRight(24));
    headerRow.removeFromRight(3);
    newFolderButton.setBounds(headerRow.removeFromRight(24));
    headerRow.removeFromRight(6);
    headerLabel.setBounds(headerRow);

    area.removeFromTop(8);

    allLibraryButton.setBounds(area.removeFromTop(24));
    area.removeFromTop(5);

    footerLabel.setBounds(area.removeFromBottom(18));
    area.removeFromBottom(4);

    treeView.setBounds(area);
}

bool FileBrowserPanelComponent::isSupportedAudioExtension(const juce::String& extLower)
{
    return extLower == ".wav" || extLower == ".aif" || extLower == ".aiff" || extLower == ".aifc"
        || extLower == ".flac" || extLower == ".mp3" || extLower == ".ogg" || extLower == ".m4a"
        || extLower == ".caf" || extLower == ".aac" || extLower == ".wma";
}

bool FileBrowserPanelComponent::isCompatibleOwmbExtension(const juce::String& extLower)
{
    return isSupportedAudioExtension(extLower)
        || extLower == ".mid" || extLower == ".midi";
}

void FileBrowserPanelComponent::setRootDirectory(const juce::File& dir)
{
    if (!dir.isDirectory())
        return;

    showingAllLibraryMedia = false;
    updateColours();
    currentRootDir = dir;
    treeView.setRootItem(nullptr);
    rootItem = std::make_unique<FolderTreeItem>(*this, dir);
    treeView.setRootItem(rootItem.get());
    rootItem->setOpen(true);
    rootItem->setSelected(true, true);

    selectFolder(dir);
}

void FileBrowserPanelComponent::refresh()
{
    if (rootItem != nullptr)
        rootItem->refreshSubfolders();
    loadMediaForSelectedFolders();
}

bool FileBrowserPanelComponent::isFolderSelected(const juce::File& dir) const
{
    if (showingAllLibraryMedia)
        return false;
    const auto path = dir.getFullPathName();
    if (!multiSelectedPaths.empty())
        return multiSelectedPaths.find(path) != multiSelectedPaths.end();
    return selectedDir == dir;
}

void FileBrowserPanelComponent::selectFolder(const juce::File& dir)
{
    if (!dir.isDirectory())
        return;

    showingAllLibraryMedia = false;
    multiSelectedPaths.clear();
    selectedDir = dir;
    updateColours();
    treeView.repaint();
    loadMediaForFolder(dir);
}

void FileBrowserPanelComponent::showAllLibraryMedia()
{
    showingAllLibraryMedia = true;
    multiSelectedPaths.clear();
    updateColours();
    treeView.repaint();
    loadAllLibraryMedia();
}

void FileBrowserPanelComponent::loadAllLibraryMedia()
{
    currentMediaItems = dbManager.getAllItems();
    std::sort(currentMediaItems.begin(), currentMediaItems.end(),
              [](const MediaItem& a, const MediaItem& b) {
                  return a.fileName.compareIgnoreCase(b.fileName) < 0;
              });

    const int n = static_cast<int>(currentMediaItems.size());
    footerLabel.setText("All Library Media  ·  " + juce::String(n) + (n == 1 ? " item" : " items"),
                        juce::dontSendNotification);
    footerLabel.setTooltip("Showing all scanned media from your OWMB library");
    emitDisplayedItems();
}

void FileBrowserPanelComponent::toggleFolderInSelection(const juce::File& dir)
{
    if (!dir.isDirectory())
        return;

    showingAllLibraryMedia = false;
    updateColours();
    const auto path = dir.getFullPathName();

    // Seed multi-selection with the previously active single folder on first toggle.
    if (multiSelectedPaths.empty() && selectedDir.isDirectory())
        multiSelectedPaths.insert(selectedDir.getFullPathName());

    auto it = multiSelectedPaths.find(path);
    if (it != multiSelectedPaths.end())
    {
        if (multiSelectedPaths.size() > 1)
            multiSelectedPaths.erase(it);
    }
    else
    {
        multiSelectedPaths.insert(path);
        selectedDir = dir;
    }

    treeView.repaint();
    loadMediaForSelectedFolders();
}

void FileBrowserPanelComponent::clearMultiSelection()
{
    multiSelectedPaths.clear();
    if (selectedDir.isDirectory())
        loadMediaForFolder(selectedDir);
    treeView.repaint();
}

void FileBrowserPanelComponent::loadMediaForFolder(const juce::File& dir)
{
    multiSelectedPaths.clear();
    selectedDir = dir;
    loadMediaForSelectedFolders();
}

void FileBrowserPanelComponent::loadMediaForSelectedFolders()
{
    currentMediaItems.clear();

    std::vector<juce::File> dirsToLoad;
    if (!multiSelectedPaths.empty())
    {
        for (const auto& p : multiSelectedPaths)
        {
            juce::File d(p);
            if (d.isDirectory())
                dirsToLoad.push_back(d);
        }
    }
    else if (selectedDir.isDirectory())
    {
        dirsToLoad.push_back(selectedDir);
    }

    if (dirsToLoad.empty())
    {
        footerLabel.setText({}, juce::dontSendNotification);
        emitDisplayedItems();
        return;
    }

    // Fast lookup of already-indexed library metadata
    std::map<juce::String, MediaItem> libraryLookup;
    for (const auto& libItem : dbManager.getAllItems())
        libraryLookup[libItem.filePath] = libItem;

    std::map<juce::String, std::vector<juce::String>> autoUpgrades;
    std::set<juce::String> seenPaths;
    auto folderHasInstrumentMap = [](const juce::File& dir) {
        if (!dir.isDirectory())
            return false;
        juce::Array<juce::File> mapFiles;
        dir.findChildFiles(mapFiles, juce::File::findFiles | juce::File::ignoreHiddenFiles, false);
        for (const auto& mf : mapFiles)
        {
            const auto e = mf.getFileExtension().toLowerCase();
            if (e == ".sfz" || e == ".owmap" || e == ".samplemap" || e == ".dspreset" || e == ".xpm")
                return true;
        }
        return false;
    };

    for (const auto& dir : dirsToLoad)
    {
        const bool isInstrumentPackFolder = folderHasInstrumentMap(dir)
            || folderHasInstrumentMap(dir.getParentDirectory());

        juce::Array<juce::File> files;
        dir.findChildFiles(files, juce::File::findFiles | juce::File::ignoreHiddenFiles, false);

        for (const auto& f : files)
        {
            const auto extLower = f.getFileExtension().toLowerCase();
            if (!isCompatibleOwmbExtension(extLower))
                continue;

            const auto fullPath = f.getFullPathName();
            if (!seenPaths.insert(fullPath).second)
                continue;

            auto it = libraryLookup.find(fullPath);
            if (it != libraryLookup.end())
            {
                MediaItem item = it->second;
                bool itemModified = false;
                const auto pathTags = TagDatabaseManager::inferTagsFromPath(item.filePath, item.durationSeconds, item.numChannels);
                if (TagDatabaseManager::hasSemanticCategoryTag(pathTags))
                {
                    const auto pathCategory = TagDatabaseManager::getPrimaryCategoryTag(pathTags);
                    const bool hasSpecificExisting = TagDatabaseManager::hasSemanticCategoryTag(item.tags)
                        && !TagDatabaseManager::isGenericFallbackCategoryTag(TagDatabaseManager::getPrimaryCategoryTag(item.tags));
                    if (pathCategory.startsWith("#")
                        && !TagDatabaseManager::isGenericFallbackCategoryTag(pathCategory)
                        && !hasSpecificExisting
                        && item.tags.find(pathCategory) == item.tags.end())
                    {
                        for (auto tagIt = item.tags.begin(); tagIt != item.tags.end(); )
                        {
                            if (TagDatabaseManager::hasSemanticCategoryTag({ *tagIt })
                                && TagDatabaseManager::isGenericFallbackCategoryTag(*tagIt))
                                tagIt = item.tags.erase(tagIt);
                            else
                                ++tagIt;
                        }
                        item.tags.insert(pathCategory);
                        itemModified = true;
                        autoUpgrades[pathCategory].push_back(item.id);
                    }
                }
                if ((isInstrumentPackFolder || pathTags.count("#MultiSample") > 0)
                    && item.tags.find("#MultiSample") == item.tags.end())
                {
                    item.tags.insert("#MultiSample");
                    itemModified = true;
                    autoUpgrades["#MultiSample"].push_back(item.id);
                }
                if (itemModified)
                    item.precomputeCachedStrings();
                currentMediaItems.push_back(std::move(item));
            }
            else
            {
                MediaItem item;
                item.id = fullPath;
                item.filePath = fullPath;
                item.fileName = f.getFileName();
                item.fileExtension = extLower;
                item.fileSizeBytes = f.getSize();
                item.dateAddedMs = f.getLastModificationTime().toMilliseconds();
                item.tags = TagDatabaseManager::inferTagsFromPath(fullPath, 0.0, 0);
                if (isInstrumentPackFolder)
                    item.tags.insert("#MultiSample");
                item.precomputeCachedStrings();
                currentMediaItems.push_back(std::move(item));
            }
        }
    }

    for (const auto& [newTag, ids] : autoUpgrades)
    {
        dbManager.addTagToItems(ids, newTag, newTag != "#MultiSample");
    }

    std::sort(currentMediaItems.begin(), currentMediaItems.end(),
              [](const MediaItem& a, const MediaItem& b) {
                  return a.fileName.compareIgnoreCase(b.fileName) < 0;
              });

    const int n = static_cast<int>(currentMediaItems.size());
    if (dirsToLoad.size() > 1)
    {
        footerLabel.setText(juce::String(dirsToLoad.size()) + " folders selected  ·  "
                                + juce::String(n) + (n == 1 ? " item" : " items"),
                            juce::dontSendNotification);
        footerLabel.setTooltip("Showing combined media from " + juce::String(dirsToLoad.size()) + " selected folders");
    }
    else
    {
        const auto& dir = dirsToLoad.front();
        const juce::String folderName = dir.getFileName().isNotEmpty() ? dir.getFileName() : dir.getFullPathName();
        footerLabel.setText(folderName + "  ·  " + juce::String(n) + (n == 1 ? " item" : " items"),
                            juce::dontSendNotification);
        footerLabel.setTooltip(dir.getFullPathName());
    }

    emitDisplayedItems();
}

void FileBrowserPanelComponent::emitDisplayedItems()
{
    if (onDisplayedItemsChanged)
        onDisplayedItemsChanged(currentMediaItems, selectedDir.getFullPathName());
}

void FileBrowserPanelComponent::libraryIndexUpdated()
{
    if (showingAllLibraryMedia)
    {
        juce::Component::SafePointer<FileBrowserPanelComponent> safeThis(this);
        juce::MessageManager::callAsync([safeThis] {
            if (safeThis != nullptr && safeThis->showingAllLibraryMedia)
                safeThis->loadAllLibraryMedia();
        });
        return;
    }

    if (!currentRootDir.isDirectory())
    {
        for (const auto& path : dbManager.getScanFolders())
        {
            juce::File candidate(path);
            if (candidate.isDirectory())
            {
                setRootDirectory(candidate);
                break;
            }
        }
    }
}

void FileBrowserPanelComponent::tagsUpdated()
{
    juce::Component::SafePointer<FileBrowserPanelComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis] {
        if (safeThis == nullptr)
            return;
        if (safeThis->showingAllLibraryMedia)
            safeThis->loadAllLibraryMedia();
        else if (safeThis->selectedDir.isDirectory() || !safeThis->multiSelectedPaths.empty())
            safeThis->loadMediaForSelectedFolders();
    });
}

void FileBrowserPanelComponent::showPlacesMenu()
{
    juce::PopupMenu menu;
    menu.addItem(5, "All Scanned Media", true, showingAllLibraryMedia);
    menu.addItem(1, "Choose Folder...");
    menu.addSeparator();

    const juce::File home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    const juce::File desktop = juce::File::getSpecialLocation(juce::File::userDesktopDirectory);
    const juce::File music = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
    const juce::File documents = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    const juce::File downloads = home.getChildFile("Downloads");

    struct QuickRoot { int id; juce::String name; juce::File dir; };
    std::vector<QuickRoot> quickRoots = {
        { 10, "Home", home },
        { 11, "Desktop", desktop },
        { 12, "Music", music },
        { 13, "Documents", documents },
        { 14, "Downloads", downloads },
    };

    menu.addSectionHeader("Places");
    for (const auto& r : quickRoots)
    {
        if (r.dir.isDirectory())
            menu.addItem(r.id, r.name, true, currentRootDir == r.dir);
    }

    const auto scanned = dbManager.getScanFolders();
    if (!scanned.empty())
    {
        menu.addSeparator();
        menu.addSectionHeader("Library Folders");
        int nextId = 100;
        for (const auto& path : scanned)
        {
            juce::File d(path);
            if (d.isDirectory())
                menu.addItem(nextId, d.getFileName().isNotEmpty() ? d.getFileName() : path,
                             true, currentRootDir == d);
            ++nextId;
        }
    }

    menu.showMenuAsync(
        juce::PopupMenu::Options()
            .withTargetComponent(&placesButton)
            .withPreferredPopupDirection(juce::PopupMenu::Options::PopupDirection::downwards),
        [this, quickRoots, scanned](int result) {
            if (result == 5)
            {
                showAllLibraryMedia();
                return;
            }
            if (result == 1)
            {
                folderChooser = std::make_unique<juce::FileChooser>(
                    "Select Root Folder", currentRootDir, juce::String());
                folderChooser->launchAsync(
                    juce::FileBrowserComponent::openMode
                        | juce::FileBrowserComponent::canSelectDirectories,
                    [this](const juce::FileChooser& fc) {
                        const auto chosen = fc.getResult();
                        if (chosen.isDirectory())
                            setRootDirectory(chosen);
                    });
                return;
            }

            if (result >= 10 && result < 100)
            {
                for (const auto& r : quickRoots)
                {
                    if (r.id == result && r.dir.isDirectory())
                    {
                        setRootDirectory(r.dir);
                        return;
                    }
                }
            }

            if (result >= 100)
            {
                const int idx = result - 100;
                if (idx >= 0 && idx < static_cast<int>(scanned.size()))
                {
                    juce::File d(scanned[static_cast<size_t>(idx)]);
                    if (d.isDirectory())
                        setRootDirectory(d);
                }
            }
        });
}

void FileBrowserPanelComponent::promptCreateNewFolder(const juce::File& parentDir)
{
    if (!parentDir.isDirectory())
        return;

    auto* aw = new juce::AlertWindow("New Folder",
                                     "Create a new subfolder inside \"" + parentDir.getFileName() + "\":",
                                     juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor("folderName", "New Folder", "Folder name:");
    aw->addButton("Create", 1, juce::KeyPress(juce::KeyPress::returnKey));
    aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<FileBrowserPanelComponent> safeThis(this);
    aw->enterModalState(true, juce::ModalCallbackFunction::create(
        [safeThis, aw, parentDir](int result) {
            if (safeThis == nullptr || result != 1)
                return;

            const auto rawName = aw->getTextEditorContents("folderName").trim();
            if (rawName.isEmpty())
                return;

            const auto safeName = juce::File::createLegalFileName(rawName);
            const juce::File newDir = parentDir.getChildFile(safeName);
            if (newDir.exists())
            {
                ToastOverlay::show("Folder already exists: " + safeName, true);
                return;
            }

            if (newDir.createDirectory().wasOk())
            {
                ToastOverlay::show("Created folder: " + safeName);
                safeThis->refresh();
                safeThis->selectFolder(newDir);
            }
            else
            {
                ToastOverlay::show("Failed to create folder: " + safeName, true);
            }
        }), true);
}

void FileBrowserPanelComponent::promptRenameFolder(const juce::File& folder)
{
    if (!folder.isDirectory() || folder == currentRootDir)
        return;

    const auto oldName = folder.getFileName();
    auto* aw = new juce::AlertWindow("Rename Folder",
                                     "Enter a new name for \"" + oldName + "\":",
                                     juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor("folderName", oldName, "New name:");
    aw->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
    aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<FileBrowserPanelComponent> safeThis(this);
    aw->enterModalState(true, juce::ModalCallbackFunction::create(
        [safeThis, aw, folder, oldName](int result) {
            if (safeThis == nullptr || result != 1)
                return;

            const auto rawName = aw->getTextEditorContents("folderName").trim();
            if (rawName.isEmpty() || rawName == oldName)
                return;

            const auto safeName = juce::File::createLegalFileName(rawName);
            const juce::File newDir = folder.getParentDirectory().getChildFile(safeName);
            if (newDir.exists())
            {
                ToastOverlay::show("A folder named \"" + safeName + "\" already exists", true);
                return;
            }

            if (folder.moveFileTo(newDir))
            {
                const auto oldPath = folder.getFullPathName();
                const auto newPath = newDir.getFullPathName();
                if (safeThis->multiSelectedPaths.erase(oldPath) > 0)
                    safeThis->multiSelectedPaths.insert(newPath);
                if (safeThis->selectedDir == folder)
                    safeThis->selectedDir = newDir;

                ToastOverlay::show("Renamed folder to: " + safeName);
                safeThis->refresh();
            }
            else
            {
                ToastOverlay::show("Failed to rename folder: " + oldName, true);
            }
        }), true);
}

void FileBrowserPanelComponent::promptDeleteFolder(const juce::File& folder)
{
    if (!folder.isDirectory() || folder == currentRootDir)
        return;

    const auto name = folder.getFileName();
    juce::Component::SafePointer<FileBrowserPanelComponent> safeThis(this);

    juce::AlertWindow::showAsync(
        juce::MessageBoxOptions()
            .withIconType(juce::MessageBoxIconType::WarningIcon)
            .withTitle("Delete Folder")
            .withMessage("Are you sure you want to delete \"" + name + "\" and its contents?\nThe folder will be moved to the Trash.")
            .withButton("Delete")
            .withButton("Cancel"),
        [safeThis, folder, name](int result) {
            if (safeThis == nullptr || result != 1)
                return;

            const auto parentDir = folder.getParentDirectory();
            const auto oldPath = folder.getFullPathName();

            if (folder.moveToTrash())
            {
                safeThis->multiSelectedPaths.erase(oldPath);
                if (safeThis->selectedDir == folder)
                    safeThis->selectedDir = parentDir.isDirectory() ? parentDir : safeThis->currentRootDir;

                ToastOverlay::show("Moved \"" + name + "\" to Trash");
                safeThis->refresh();
            }
            else
            {
                ToastOverlay::show("Failed to delete folder: " + name, true);
            }
        });
}

void FileBrowserPanelComponent::moveFilesToFolder(const juce::StringArray& filePaths, const juce::File& targetDir)
{
    if (!targetDir.isDirectory() || filePaths.isEmpty())
        return;

    std::map<juce::String, MediaItem> libraryLookup;
    for (const auto& libItem : dbManager.getAllItems())
        libraryLookup[libItem.filePath] = libItem;

    std::vector<MediaItem> clonedItems;
    int movedCount = 0;
    int skippedCount = 0;
    for (const auto& path : filePaths)
    {
        juce::File src(path);
        if (!src.existsAsFile())
        {
            ++skippedCount;
            continue;
        }
        if (src.getParentDirectory() == targetDir)
        {
            ++skippedCount;
            continue;
        }

        // Avoid overwriting existing files with the same name.
        juce::File dest = targetDir.getChildFile(src.getFileName());
        if (dest.exists())
        {
            const auto base = src.getFileNameWithoutExtension();
            const auto ext = src.getFileExtension();
            int counter = 1;
            while (dest.exists())
            {
                dest = targetDir.getChildFile(base + "_" + juce::String(counter) + ext);
                ++counter;
            }
        }

        if (src.copyFileTo(dest))
        {
            ++movedCount;

            auto it = libraryLookup.find(src.getFullPathName());
            if (it != libraryLookup.end())
            {
                MediaItem clone = it->second;
                const auto destPath = dest.getFullPathName();
                clone.id = juce::String::toHexString(destPath.hashCode64());
                clone.filePath = destPath;
                clone.fileName = dest.getFileName();
                clone.fileExtension = dest.getFileExtension().toLowerCase();
                clone.fileSizeBytes = dest.getSize();
                clone.dateAddedMs = juce::Time::currentTimeMillis();
                clone.precomputeCachedStrings();
                clonedItems.push_back(std::move(clone));
            }
        }
        else
            ++skippedCount;
    }

    if (!clonedItems.empty())
        dbManager.addItems(clonedItems, true, true);

    if (movedCount > 0)
    {
        const juce::String folderName = targetDir.getFileName().isNotEmpty()
            ? targetDir.getFileName()
            : targetDir.getFullPathName();
        ToastOverlay::show("Copied " + juce::String(movedCount)
                           + (movedCount == 1 ? " sample to " : " samples to ") + folderName);
        loadMediaForSelectedFolders();
        treeView.repaint();
    }
    else if (skippedCount > 0)
    {
        ToastOverlay::show("No samples copied (already in target folder)");
    }
}

void FileBrowserPanelComponent::showFolderContextMenu(const juce::File& folder)
{
    const bool alreadyInMulti = isFolderSelected(folder) && multiSelectedPaths.size() > 1;
    const bool isInActiveSelection = isFolderSelected(folder);

    juce::PopupMenu menu;
    menu.addItem(10, alreadyInMulti ? "Remove from Selection" : "Add to Selection", true, isInActiveSelection);
    if (multiSelectedPaths.size() > 1)
        menu.addItem(11, "Clear Multi-Selection (" + juce::String(multiSelectedPaths.size()) + " folders)");
    const bool canModify = (folder != currentRootDir);
    menu.addSeparator();
    menu.addItem(12, "New Folder...");
    menu.addItem(13, "Rename Folder...", canModify);
    menu.addItem(14, "Delete Folder...", canModify);
    menu.addItem(1, "Set as Root Folder");
    menu.addItem(2, "Add Folder to Library Scanner");
    menu.addItem(15, "Tag All Samples in Folder...");
    menu.addSeparator();
    menu.addItem(3, "Copy Path");
    menu.addItem(4, "Reveal in Finder");

    menu.showMenuAsync(juce::PopupMenu::Options(), [this, folder](int result) {
        if (result == 10)
        {
            toggleFolderInSelection(folder);
        }
        else if (result == 11)
        {
            clearMultiSelection();
        }
        else if (result == 12)
        {
            promptCreateNewFolder(folder);
        }
        else if (result == 13)
        {
            promptRenameFolder(folder);
        }
        else if (result == 14)
        {
            promptDeleteFolder(folder);
        }
        else if (result == 1)
        {
            setRootDirectory(folder);
        }
        else if (result == 2)
        {
            if (onAddFolderToLibraryRequested)
                onAddFolderToLibraryRequested(folder);
            else
            {
                dbManager.addScanFolder(folder.getFullPathName());
                ToastOverlay::show("Added folder to library: " + folder.getFileName());
            }
        }
        else if (result == 15)
        {
            promptTagFolderSamples(folder);
        }
        else if (result == 3)
        {
            juce::SystemClipboard::copyTextToClipboard(folder.getFullPathName());
            ToastOverlay::show("Copied path to clipboard");
        }
        else if (result == 4)
        {
            folder.revealToUser();
        }
    });
}

void FileBrowserPanelComponent::promptTagFolderSamples(const juce::File& folder)
{
    if (!folder.isDirectory())
        return;

    auto alert = std::make_shared<juce::AlertWindow>(
        "Tag All Samples in Folder",
        "Apply a tag to all compatible media files inside \"" + folder.getFileName() + "\" (including subfolders):",
        juce::AlertWindow::QuestionIcon);
    alert->addTextEditor("tagInput", "", "Tag (e.g. #Piano, #Kick, #Strings)");
    alert->addComboBox("mode", { "Replace category tag (e.g. #Synth, #Clap)", "Keep existing tags (add tag)" }, "Mode");
    if (auto* ed = alert->getTextEditor("tagInput"))
    {
        ed->setJustification(juce::Justification::centredLeft);
        ed->setIndents(4, 0);
    }
    alert->addButton("Apply Tag", 1, juce::KeyPress(juce::KeyPress::returnKey));
    alert->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<FileBrowserPanelComponent> safeThis(this);
    alert->enterModalState(true, juce::ModalCallbackFunction::create([safeThis, alert, folder](int btnResult) {
        if (safeThis == nullptr || btnResult != 1)
            return;

        auto newTag = alert->getTextEditorContents("tagInput").trim();
        if (newTag.isEmpty())
            return;
        if (!newTag.startsWith("#"))
            newTag = "#" + newTag;

        const bool replaceCategory = (alert->getComboBoxComponent("mode") != nullptr
                                      && alert->getComboBoxComponent("mode")->getSelectedItemIndex() == 0);

        juce::Array<juce::File> files;
        folder.findChildFiles(files, juce::File::findFiles | juce::File::ignoreHiddenFiles, true);

        std::map<juce::String, juce::String> existingPathToId;
        for (const auto& libItem : safeThis->dbManager.getAllItems())
            existingPathToId[libItem.filePath] = libItem.id;

        std::vector<MediaItem> newItems;
        std::vector<juce::String> targetIds;

        for (const auto& f : files)
        {
            const auto extLower = f.getFileExtension().toLowerCase();
            if (!isCompatibleOwmbExtension(extLower))
                continue;

            const auto fullPath = f.getFullPathName();
            auto it = existingPathToId.find(fullPath);
            if (it != existingPathToId.end())
            {
                targetIds.push_back(it->second);
            }
            else
            {
                MediaItem item;
                item.id = fullPath;
                item.filePath = fullPath;
                item.fileName = f.getFileName();
                item.fileExtension = extLower;
                item.fileSizeBytes = f.getSize();
                item.dateAddedMs = f.getLastModificationTime().toMilliseconds();
                item.precomputeCachedStrings();
                newItems.push_back(item);
                targetIds.push_back(item.id);
            }
        }

        if (targetIds.empty())
        {
            ToastOverlay::show("No compatible media files found in " + folder.getFileName());
            return;
        }

        if (!newItems.empty())
            safeThis->dbManager.addItems(newItems, false, false);

        safeThis->dbManager.addTagToItems(targetIds, newTag, replaceCategory);
        ToastOverlay::show("Tagged " + juce::String(targetIds.size()) + " samples with " + newTag);
    }));
}

} // namespace openwav
