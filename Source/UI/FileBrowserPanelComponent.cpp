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
    dbManager.removeListener(this);
    treeView.setRootItem(nullptr);
    rootItem.reset();
}

void FileBrowserPanelComponent::updateColours()
{
    headerLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    footerLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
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

    OpenWavLookAndFeel::drawButtonGroup(g, { &newFolderButton, &placesButton, &refreshButton });

    // Subtle header divider
    const int headerRuleY = treeView.getY() - 2;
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
    placesButton.setBounds(headerRow.removeFromRight(24));
    headerRow.removeFromRight(3);
    newFolderButton.setBounds(headerRow.removeFromRight(24));
    headerRow.removeFromRight(6);
    headerLabel.setBounds(headerRow);

    area.removeFromTop(8);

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
    const auto path = dir.getFullPathName();
    if (!multiSelectedPaths.empty())
        return multiSelectedPaths.find(path) != multiSelectedPaths.end();
    return selectedDir == dir;
}

void FileBrowserPanelComponent::selectFolder(const juce::File& dir)
{
    if (!dir.isDirectory())
        return;

    multiSelectedPaths.clear();
    selectedDir = dir;
    treeView.repaint();
    loadMediaForFolder(dir);
}

void FileBrowserPanelComponent::toggleFolderInSelection(const juce::File& dir)
{
    if (!dir.isDirectory())
        return;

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

    std::set<juce::String> seenPaths;
    for (const auto& dir : dirsToLoad)
    {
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
                currentMediaItems.push_back(it->second);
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
                currentMediaItems.push_back(std::move(item));
            }
        }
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

void FileBrowserPanelComponent::showPlacesMenu()
{
    juce::PopupMenu menu;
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

} // namespace openwav
