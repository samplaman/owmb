#include "TagPanelComponent.h"
#include "OpenWavLookAndFeel.h"
#include "ToastOverlay.h"

namespace openwav
{

namespace
{
class ClickableFolderLabel : public juce::Label
{
public:
    ClickableFolderLabel(const juce::String& text, std::function<void()> clickCb)
        : juce::Label({}, text), onClick(std::move(clickCb))
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void mouseEnter(const juce::MouseEvent&) override
    {
        setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
        repaint();
    }

    void mouseExit(const juce::MouseEvent&) override
    {
        setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
        repaint();
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && !e.mods.isPopupMenu() && onClick)
            onClick();
    }

private:
    std::function<void()> onClick;
};
} // namespace

static bool isBpmTag(const juce::String& tag)
{
    juce::String t = tag.trim();
    if (t.endsWithIgnoreCase("BPM"))
        return true;
    if (t.startsWith("#"))
        t = t.substring(1).trim();
    if (t.startsWithIgnoreCase("BPM"))
        return true;
    return false;
}

TagPanelComponent::TagPanelComponent(TagDatabaseManager& db)
    : dbManager(db)
{
    dbManager.addListener(this);

    // Section Headers styling
    auto setupSectionHeader = [](juce::Label& lbl) {
        lbl.setFont(OpenWavLookAndFeel::getSectionHeaderFont(10.0f));
        lbl.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    };

    setupSectionHeader(filterHeaderLabel);
    setupSectionHeader(tagsHeaderLabel);
    setupSectionHeader(foldersHeaderLabel);

    addAndMakeVisible(filterHeaderLabel);
    addAndMakeVisible(tagsHeaderLabel);
    addAndMakeVisible(foldersHeaderLabel);

    // BPM toggle button setup
    showBpmButton.setComponentID("iconOnlyBtn");
    showBpmButton.setClickingTogglesState(true);
    showBpmButton.setToggleState(false, juce::dontSendNotification);
    showBpmButton.setTooltip("Show/Hide BPM tempo tags");
    showBpmButton.onClick = [this] {
        showBpmTags = showBpmButton.getToggleState();
        refreshTags();
    };
    addChildComponent(showBpmButton);

    // Viewports setup
    tagViewport.setViewedComponent(&tagCloudContainer, false);
    tagViewport.setScrollBarsShown(true, false);
    addAndMakeVisible(tagViewport);

    folderViewport.setViewedComponent(&folderListContainer, false);
    folderViewport.setScrollBarsShown(true, false);
    addAndMakeVisible(folderViewport);

    // Favorites filter button
    favoritesButton.setComponentID("iconOnlyBtn");
    favoritesButton.setTooltip("Filter by Favorites");
    favoritesButton.onClick = [this] {
        favoritesOnly = !favoritesOnly;
        favoritesButton.setToggleState(favoritesOnly, juce::dontSendNotification);
        notifySelectionChanged();
    };
    addAndMakeVisible(favoritesButton);

    // Clear filters button
    clearFiltersButton.setComponentID("iconOnlyBtn");
    clearFiltersButton.setTooltip("Clear All Tag Filters");
    clearFiltersButton.onClick = [this] {
        selectedTags.clear();
        favoritesOnly = false;
        favoritesButton.setToggleState(false, juce::dontSendNotification);
        setSampleTypeFilter(SampleTypeFilter::All, true);
        refreshTags();
        notifySelectionChanged();
    };
    addAndMakeVisible(clearFiltersButton);

    // Loop / One-Shot quick segmented filter buttons
    auto setupTypeBtn = [this](juce::TextButton& btn, SampleTypeFilter mode, const juce::String& tip) {
        btn.setTooltip(tip);
        btn.onClick = [this, mode] { setSampleTypeFilter(mode, true); };
        addAndMakeVisible(btn);
    };
    setupTypeBtn(typeAllButton, SampleTypeFilter::All, "Show both Loops and One-Shots");
    setupTypeBtn(typeLoopsButton, SampleTypeFilter::Loops, "Filter to Loops only");
    setupTypeBtn(typeOneShotsButton, SampleTypeFilter::OneShots, "Filter to One-Shots only");
    typeAllButton.setToggleState(true, juce::dontSendNotification);
    OpenWavLookAndFeel::groupButtons({ &typeAllButton, &typeLoopsButton, &typeOneShotsButton });

    // Match mode toggle (AND / OR)
    matchModeToggle.onClick = [this] {
        matchAll = matchModeToggle.getToggleState();
        notifySelectionChanged();
    };
    addAndMakeVisible(matchModeToggle);

    // Add Custom Tag button
    addCustomTagButton.setComponentID("iconOnlyBtn");
    addCustomTagButton.setTooltip("Add Custom Tag");
    addCustomTagButton.onClick = [this] {
        auto alert = std::make_shared<juce::AlertWindow>("Add Custom Tag", "Enter tag name to add or filter by:", juce::AlertWindow::QuestionIcon);
        alert->addTextEditor("tagInput", "", "Tag (e.g. #Warm, Bass)");
        if (auto* ed = alert->getTextEditor("tagInput"))
        {
            ed->setJustification(juce::Justification::centredLeft);
            ed->setIndents(4, 0);
        }
        alert->addButton("Add Tag", 1, juce::KeyPress(juce::KeyPress::returnKey));
        alert->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

        alert->enterModalState(true, juce::ModalCallbackFunction::create([this, alert](int result) {
            if (result == 1)
            {
                juce::String inputTag = alert->getTextEditorContents("tagInput").trim();
                if (inputTag.isNotEmpty())
                {
                    if (!inputTag.startsWith("#"))
                        inputTag = "#" + inputTag;
                    
                    selectedTags.insert(inputTag);
                    notifySelectionChanged();
                    refreshTags();
                }
            }
        }));
    };
    addAndMakeVisible(addCustomTagButton);

    autoTagButton.setComponentID("iconOnlyBtn");
    autoTagButton.setTooltip("Auto-Tag Library");
    autoTagButton.onClick = [this] {
        if (isAutoTagging)
            return;

        isAutoTagging = true;
        autoTagProgress = 0.0;
        autoTagButton.setEnabled(false);
        autoTagButton.setButtonText("Tagging (0%)...");
        repaint();

        dbManager.reTagAllItems(
            [this](float progress, int processed, int total) {
                autoTagProgress = static_cast<double>(progress);
                int pct = juce::roundToInt(progress * 100.0f);
                autoTagButton.setButtonText("Tagging (" + juce::String(pct) + "%)...");
                repaint();
            },
            [this] {
                isAutoTagging = false;
                autoTagProgress = 1.0;
                autoTagButton.setEnabled(true);
                autoTagButton.setButtonText("Auto-Tag Library");
                refreshTags();
                repaint();
                ToastOverlay::show("Library auto-tagging complete");
            });
    };
    addAndMakeVisible(autoTagButton);

    OpenWavLookAndFeel::groupButtons({ &favoritesButton, &clearFiltersButton, &addCustomTagButton, &autoTagButton });

    refreshTags();
    refreshFolders();
}

void TagPanelComponent::clearAllFiltersAndSelection()
{
    selectedTags.clear();
    favoritesOnly = false;
    favoritesButton.setToggleState(false, juce::dontSendNotification);
    setSampleTypeFilter(SampleTypeFilter::All, false);
    refreshTags();
    notifySelectionChanged();
}

void TagPanelComponent::setSelectedTags(const std::vector<juce::String>& tags)
{
    selectedTags.clear();
    for (const auto& t : tags)
        selectedTags.insert(t);

    refreshTags();
    notifySelectionChanged();
}

TagPanelComponent::~TagPanelComponent()
{
    dbManager.removeListener(this);
}

void TagPanelComponent::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgCard);
    g.setColour(OpenWavLookAndFeel::borderColour);
    g.drawRect(getLocalBounds().removeFromRight(1));

    OpenWavLookAndFeel::drawButtonGroup(g, { &favoritesButton, &clearFiltersButton, &addCustomTagButton, &autoTagButton });
    OpenWavLookAndFeel::drawButtonGroup(g, { &typeAllButton, &typeLoopsButton, &typeOneShotsButton });

    if (isAutoTagging)
    {
        auto b = autoTagButton.getBounds().toFloat();
        float barH = 3.5f;
        auto barBg = juce::Rectangle<float>(b.getX() + 2.0f, b.getBottom() - barH - 2.0f, b.getWidth() - 4.0f, barH);
        auto barFill = juce::Rectangle<float>(b.getX() + 2.0f, b.getBottom() - barH - 2.0f,
                                              std::max(2.0f, (b.getWidth() - 4.0f) * static_cast<float>(juce::jlimit(0.0, 1.0, autoTagProgress))), barH);

        g.setColour(OpenWavLookAndFeel::bgDark.withAlpha(0.6f));
        g.fillRoundedRectangle(barBg, 1.5f);

        juce::ColourGradient grad(OpenWavLookAndFeel::accentCyan, barFill.getTopLeft(),
                                  juce::Colour(0xff00e5ff), barFill.getBottomRight(), false);
        g.setGradientFill(grad);
        g.fillRoundedRectangle(barFill, 1.5f);
    }
}

void TagPanelComponent::lookAndFeelChanged()
{
    filterHeaderLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    tagsHeaderLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    foldersHeaderLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
}

void TagPanelComponent::refreshTags()
{
    tagButtons.clear();
    tagCloudContainer.removeAllChildren();

    auto freqs = dbManager.getTagFrequencies();

    int totalBpmTags = 0;
    for (const auto& pair : freqs)
    {
        if (isBpmTag(pair.first))
            totalBpmTags++;
    }

    if (totalBpmTags > 0)
    {
        showBpmButton.setVisible(true);
        showBpmButton.setToggleState(showBpmTags, juce::dontSendNotification);
        if (showBpmTags)
        {
            showBpmButton.setButtonText("Hide BPM");
            showBpmButton.setTooltip("Hide tempo/BPM tags from list (" + juce::String(totalBpmTags) + " tags)");
        }
        else
        {
            showBpmButton.setButtonText("+ BPM");
            showBpmButton.setTooltip("Show hidden BPM tags (" + juce::String(totalBpmTags) + " tags)");
        }
    }
    else
    {
        showBpmButton.setVisible(false);
    }

    std::vector<std::pair<juce::String, int>> sortedTags;
    sortedTags.reserve(freqs.size());

    for (const auto& pair : freqs)
    {
        bool isBpm = isBpmTag(pair.first);
        // Auto-hide BPM tags unless user toggled them on or the tag is actively selected
        if (!showBpmTags && isBpm && selectedTags.find(pair.first) == selectedTags.end())
            continue;

        sortedTags.push_back(pair);
    }

    tagsHeaderLabel.setText("TAGS (" + juce::String(sortedTags.size()) + ")", juce::dontSendNotification);

    std::sort(sortedTags.begin(), sortedTags.end(), [](const auto& a, const auto& b) {
        if (a.second != b.second) return a.second > b.second;
        return a.first < b.first;
    });

    for (const auto& pair : sortedTags)
    {
        auto tagStr = pair.first;
        int count = pair.second;

        auto* btn = new juce::TextButton(tagStr + " (" + juce::String(count) + ")");
        btn->setComponentID("tagButton");
        btn->setClickingTogglesState(true);
        btn->setToggleState(selectedTags.find(tagStr) != selectedTags.end(), juce::dontSendNotification);

        btn->onClick = [this, tagStr, btn] {
            if (btn->getToggleState())
                selectedTags.insert(tagStr);
            else
                selectedTags.erase(tagStr);

            notifySelectionChanged();
        };

        tagButtons.add(btn);
        tagCloudContainer.addAndMakeVisible(btn);
    }

    resized();
    repaint();
}

void TagPanelComponent::refreshFolders()
{
    folderLabels.clear();
    folderRemoveButtons.clear();
    folderListContainer.removeAllChildren();

    auto folders = dbManager.getScanFolders();
    foldersHeaderLabel.setText("SCANNED FOLDERS (" + juce::String(folders.size()) + ")", juce::dontSendNotification);

    for (const auto& folderPath : folders)
    {
        juce::File f(folderPath);
        juce::String displayName = f.getFileName();
        if (displayName.isEmpty()) displayName = folderPath;

        auto* lbl = new ClickableFolderLabel(displayName, [this, folderPath] {
            listeners.call([folderPath](TagPanelListener& l) {
                l.scannedFolderClicked(folderPath);
            });
        });
        lbl->setFont(juce::Font(juce::FontOptions(11.0f).withStyle("Bold")));
        lbl->setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
        lbl->setTooltip(folderPath + "\nClick to open in Scanned Folders view");
        folderLabels.add(lbl);
        folderListContainer.addAndMakeVisible(lbl);

        auto* removeBtn = new juce::TextButton("X");
        removeBtn->setTooltip("Remove folder: " + folderPath);
        removeBtn->onClick = [this, folderPath, displayName] {
            juce::Component::SafePointer<TagPanelComponent> safeThis(this);
            auto options = juce::MessageBoxOptions::makeOptionsOkCancel(
                juce::MessageBoxIconType::WarningIcon,
                "Remove Scanned Folder",
                "Are you sure you want to remove \"" + displayName + "\" from Scanned Folders?\n\n" +
                    folderPath +
                    "\n\nIts indexed samples will be removed from the OWMB library (your audio files on disk will not be deleted).",
                "Remove Folder",
                "Cancel",
                this);
            juce::AlertWindow::showAsync(options, [safeThis, folderPath](int result) {
                if (result == 1 && safeThis != nullptr)
                {
                    safeThis->dbManager.removeScanFolder(folderPath);
                }
            });
        };
        folderRemoveButtons.add(removeBtn);
        folderListContainer.addAndMakeVisible(removeBtn);
    }

    resized();
    repaint();
}

void TagPanelComponent::resized()
{
    auto area = getLocalBounds().reduced(10, 10);

    // Quick Filters Section Header
    filterHeaderLabel.setBounds(area.removeFromTop(16));
    area.removeFromTop(4);

    // Quick Filters Row (Favorites, Clear, Add Tag, Auto-Tag) — stretches full width
    auto filterRow = area.removeFromTop(28).reduced(3, 0);
    int qGap = 6;
    int iconW = std::max(28, (filterRow.getWidth() - 3 * qGap) / 4);
    favoritesButton.setBounds(filterRow.removeFromLeft(iconW));
    filterRow.removeFromLeft(qGap);
    clearFiltersButton.setBounds(filterRow.removeFromLeft(iconW));
    filterRow.removeFromLeft(qGap);
    addCustomTagButton.setBounds(filterRow.removeFromLeft(iconW));
    filterRow.removeFromLeft(qGap);
    autoTagButton.setBounds(filterRow);
    area.removeFromTop(8);

    // Loop / One-Shot Segmented Filter Row — stretches full width
    auto typeRow = area.removeFromTop(24).reduced(3, 0);
    int segGap = 4;
    int segW = std::max(36, (typeRow.getWidth() - 2 * segGap) / 3);
    typeAllButton.setBounds(typeRow.removeFromLeft(segW));
    typeRow.removeFromLeft(segGap);
    typeLoopsButton.setBounds(typeRow.removeFromLeft(segW));
    typeRow.removeFromLeft(segGap);
    typeOneShotsButton.setBounds(typeRow);
    area.removeFromTop(8);

    matchModeToggle.setBounds(area.removeFromTop(20));
    area.removeFromTop(10);

    // Scanned Folders Section (Fixed/Flexible Height at Bottom of remaining space)
    int folderCount = folderLabels.size();
    int targetFoldersHeight = (folderCount > 0) ? std::min(130, 20 + 4 + folderCount * 26) : 36;
    auto foldersSection = area.removeFromBottom(targetFoldersHeight);
    area.removeFromBottom(10);

    foldersHeaderLabel.setBounds(foldersSection.removeFromTop(18));
    foldersSection.removeFromTop(4);
    folderViewport.setBounds(foldersSection);

    // Layout folder items inside folderListContainer
    int fContainerWidth = std::max(100, folderViewport.getMaximumVisibleWidth());
    int fY = 0;
    for (int i = 0; i < folderCount; ++i)
    {
        auto row = juce::Rectangle<int>(0, fY, fContainerWidth, 24);
        folderRemoveButtons[i]->setBounds(row.removeFromRight(20).withHeight(20));
        row.removeFromRight(4);
        folderLabels[i]->setBounds(row.withHeight(20));
        fY += 26;
    }
    folderListContainer.setBounds(0, 0, fContainerWidth, std::max(1, fY));

    // Tags Section (Takes remaining vertical space in middle)
    auto tagsHeaderRow = area.removeFromTop(18);
    if (showBpmButton.isVisible())
    {
        showBpmButton.setBounds(tagsHeaderRow.removeFromRight(24).withHeight(18));
        tagsHeaderRow.removeFromRight(4);
    }
    tagsHeaderLabel.setBounds(tagsHeaderRow);
    area.removeFromTop(4);
    tagViewport.setBounds(area);

    // Layout tag items inside tagCloudContainer as a vertical list
    int viewportWidth = std::max(100, tagViewport.getMaximumVisibleWidth());
    int itemHeight = 22;
    int itemGap = 2;
    int y = 0;

    for (auto* btn : tagButtons)
    {
        btn->setBounds(0, y, viewportWidth, itemHeight);
        y += itemHeight + itemGap;
    }

    int totalTagHeight = (tagButtons.size() > 0) ? (y - itemGap) : 0;
    tagCloudContainer.setBounds(0, 0, viewportWidth, std::max(1, totalTagHeight));
}

void TagPanelComponent::notifySelectionChanged()
{
    listeners.call([this](TagPanelListener& l) {
        l.tagFilterSelectionChanged(selectedTags, matchAll, favoritesOnly);
    });
}

void TagPanelComponent::setSampleTypeFilter(SampleTypeFilter filter, bool sendNotification)
{
    sampleTypeFilter = filter;
    typeAllButton.setToggleState(filter == SampleTypeFilter::All, juce::dontSendNotification);
    typeLoopsButton.setToggleState(filter == SampleTypeFilter::Loops, juce::dontSendNotification);
    typeOneShotsButton.setToggleState(filter == SampleTypeFilter::OneShots, juce::dontSendNotification);
    repaint();
    if (sendNotification)
    {
        listeners.call([filter](TagPanelListener& l) {
            l.sampleTypeQuickFilterChanged(filter);
        });
    }
}

void TagPanelComponent::libraryIndexUpdated()
{
    juce::Component::SafePointer<TagPanelComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis] {
        if (safeThis != nullptr)
        {
            safeThis->refreshTags();
            safeThis->refreshFolders();
        }
    });
}

void TagPanelComponent::tagsUpdated()
{
    juce::Component::SafePointer<TagPanelComponent> safeThis(this);
    juce::MessageManager::callAsync([safeThis] {
        if (safeThis != nullptr)
            safeThis->refreshTags();
    });
}

void TagPanelComponent::addListener(TagPanelListener* listener)
{
    listeners.add(listener);
}

void TagPanelComponent::removeListener(TagPanelListener* listener)
{
    listeners.remove(listener);
}

} // namespace openwav
