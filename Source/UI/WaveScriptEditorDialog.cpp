#include "WaveScriptEditorDialog.h"
#include "OpenWavLookAndFeel.h"
#include "ToastOverlay.h"

namespace openwav
{

WaveScriptEditorDialog::WaveScriptEditorDialog(
    std::shared_ptr<RackScriptDSP> targetEffect,
    std::function<void()> onScriptAppliedCallback)
    : scriptEffect(std::move(targetEffect)),
      onScriptApplied(std::move(onScriptAppliedCallback))
{
    setSize(820, 600);
    setWantsKeyboardFocus(true);

    titleLabel.setFont(OpenWavLookAndFeel::getTitleFont(16.5f));
    titleLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(titleLabel);

    templateBox.setTextWhenNothingSelected("Factory DSP Scripts...");
    const auto& presets = WaveScriptCompiler::getFactoryPresets();
    for (size_t i = 0; i < presets.size(); ++i)
        templateBox.addItem(presets[i].name, static_cast<int>(i) + 1);

    templateBox.onChange = [this] {
        const int idx = templateBox.getSelectedId() - 1;
        const auto& list = WaveScriptCompiler::getFactoryPresets();
        if (idx >= 0 && idx < static_cast<int>(list.size()))
        {
            codeDoc.replaceAllContent(list[static_cast<size_t>(idx)].code);
            compileAndApply(true);
        }
    };
    addAndMakeVisible(templateBox);

    loadFileBtn.setTooltip("Load a WaveScript (.owdsp / .txt) file from disk");
    loadFileBtn.onClick = [this] { loadScriptFromDisk(); };
    addAndMakeVisible(loadFileBtn);

    saveFileBtn.setTooltip("Save this WaveScript (.owdsp) file to disk");
    saveFileBtn.onClick = [this] { saveScriptToDisk(); };
    addAndMakeVisible(saveFileBtn);

    compileBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(16, 185, 129).withAlpha(0.32f));
    compileBtn.setColour(juce::TextButton::textColourOffId, juce::Colour(52, 211, 153));
    compileBtn.setTooltip("Compile WaveScript to real-time register bytecode and hot-swap onto the audio thread");
    compileBtn.onClick = [this] { compileAndApply(false); };
    addAndMakeVisible(compileBtn);

    if (scriptEffect)
        codeDoc.replaceAllContent(scriptEffect->getScriptSourceCode());

    codeEditor = std::make_unique<juce::CodeEditorComponent>(codeDoc, &cppTokeniser);
    codeEditor->setFont(OpenWavLookAndFeel::getMonoFont(13.0f));
    codeEditor->setTabSize(4, true);
    codeEditor->setLineNumbersShown(true);
    codeEditor->setColour(juce::CodeEditorComponent::backgroundColourId, juce::Colour(0xFF0E1117));
    codeEditor->setColour(juce::CodeEditorComponent::highlightColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.24f));
    codeEditor->setColour(juce::CodeEditorComponent::defaultTextColourId, juce::Colour(0xFFE6EDF3));
    codeEditor->setColour(juce::CodeEditorComponent::lineNumberBackgroundId, juce::Colour(0xFF141820));
    codeEditor->setColour(juce::CodeEditorComponent::lineNumberTextId, juce::Colour(0xFF6E7681));
    codeEditor->setColour(juce::CaretComponent::caretColourId, OpenWavLookAndFeel::accentCyan);

    // Custom dark-studio syntax color scheme
    juce::CodeEditorComponent::ColourScheme scheme;
    scheme.set("Error",          juce::Colour(0xFFF85149));
    scheme.set("Comment",        juce::Colour(0xFF7EE787));
    scheme.set("Keyword",        juce::Colour(0xFFFF7B72));
    scheme.set("Operator",       juce::Colour(0xFF79C0FF));
    scheme.set("Identifier",     juce::Colour(0xFFE6EDF3));
    scheme.set("Integer",        juce::Colour(0xFFA5D6FF));
    scheme.set("Float",          juce::Colour(0xFFA5D6FF));
    scheme.set("String",         juce::Colour(0xFFD2A8FF));
    scheme.set("Bracket",        juce::Colour(0xFF8B949E));
    scheme.set("Punctuation",    juce::Colour(0xFF8B949E));
    scheme.set("Preprocessor Text", juce::Colour(0xFF56D4DD));
    codeEditor->setColourScheme(scheme);
    addAndMakeVisible(*codeEditor);

    statusBanner.setFont(OpenWavLookAndFeel::getMonoFont(11.5f));
    addAndMakeVisible(statusBanner);

    quickRefLabel.setText(WaveScriptCompiler::getLanguageQuickReference(), juce::dontSendNotification);
    quickRefLabel.setFont(OpenWavLookAndFeel::getMonoFont(10.5f));
    quickRefLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    quickRefLabel.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(quickRefLabel);

    if (scriptEffect)
        updateStatusBanner(scriptEffect->getLastCompileResult(), "Active");
}

bool WaveScriptEditorDialog::keyPressed(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::returnKey && key.getModifiers().isCommandDown())
    {
        compileAndApply(false);
        return true;
    }
    return false;
}

void WaveScriptEditorDialog::compileAndApply(bool applyDefaults)
{
    if (!scriptEffect)
        return;

    const juce::String src = codeDoc.getAllContent();
    const auto res = scriptEffect->compileAndSetScript(src, applyDefaults);
    updateStatusBanner(res, res.ok ? "Hot-swapped live" : "");

    if (res.ok)
    {
        if (onScriptApplied)
            onScriptApplied();
    }
    else if (res.errorLine > 0 && codeEditor != nullptr)
    {
        juce::CodeDocument::Position errPos(codeDoc, res.errorLine - 1, std::max(0, res.errorColumn - 1));
        codeEditor->moveCaretTo(errPos, false);
    }
}

void WaveScriptEditorDialog::updateStatusBanner(const WaveScriptCompileResult& res, const juce::String& prefix)
{
    lastCompileOk = res.ok;
    if (res.ok)
    {
        juce::String txt = "OK";
        if (prefix.isNotEmpty())
            txt += " (" + prefix + ")";
        txt += "  •  " + juce::String(res.instructionCount) + " bytecode ops  •  Zero-alloc real-time VM";
        statusBanner.setText(txt, juce::dontSendNotification);
        statusBanner.setColour(juce::Label::textColourId, juce::Colour(52, 211, 153));
    }
    else
    {
        statusBanner.setText("Compile Error (Line " + juce::String(res.errorLine) + ", Col "
                             + juce::String(res.errorColumn) + "): " + res.errorMessage,
                             juce::dontSendNotification);
        statusBanner.setColour(juce::Label::textColourId, OpenWavLookAndFeel::favoriteRed.brighter(0.2f));
    }
    repaint();
}

void WaveScriptEditorDialog::loadScriptFromDisk()
{
    auto chooser = std::make_shared<juce::FileChooser>(
        "Load WaveScript DSP File",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        "*.owdsp;*.wsdsp;*.txt");

    juce::Component::SafePointer<WaveScriptEditorDialog> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto f = fc.getResult();
        if (f.existsAsFile())
        {
            safeThis->codeDoc.replaceAllContent(f.loadFileAsString());
            safeThis->compileAndApply(true);
            ToastOverlay::show("Loaded WaveScript: " + f.getFileName());
        }
    });
}

void WaveScriptEditorDialog::saveScriptToDisk()
{
    auto chooser = std::make_shared<juce::FileChooser>(
        "Save WaveScript DSP File",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("MyEffect.owdsp"),
        "*.owdsp");

    juce::Component::SafePointer<WaveScriptEditorDialog> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto f = fc.getResult();
        if (f == juce::File()) return;
        if (f.getFileExtension().isEmpty())
            f = f.withFileExtension("owdsp");

        if (f.replaceWithText(safeThis->codeDoc.getAllContent()))
            ToastOverlay::show("Saved WaveScript: " + f.getFileName());
    });
}

void WaveScriptEditorDialog::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark);

    // Status pill background
    auto statusRect = statusBanner.getBounds().toFloat();
    if (!statusRect.isEmpty())
    {
        const auto col = lastCompileOk ? juce::Colour(16, 185, 129) : OpenWavLookAndFeel::favoriteRed;
        g.setColour(col.withAlpha(0.12f));
        g.fillRoundedRectangle(statusRect, 5.0f);
        g.setColour(col.withAlpha(0.45f));
        g.drawRoundedRectangle(statusRect, 5.0f, 1.0f);
    }

    // Quick Reference card background
    auto refRect = quickRefLabel.getBounds().expanded(8, 6).toFloat();
    if (!refRect.isEmpty())
    {
        g.setColour(OpenWavLookAndFeel::bgCard);
        g.fillRoundedRectangle(refRect, 6.0f);
        g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.6f));
        g.drawRoundedRectangle(refRect, 6.0f, 1.0f);
    }
}

void WaveScriptEditorDialog::resized()
{
    auto area = getLocalBounds().reduced(16, 12);

    auto topBar = area.removeFromTop(30);
    compileBtn.setBounds(topBar.removeFromRight(208));
    topBar.removeFromRight(8);
    saveFileBtn.setBounds(topBar.removeFromRight(92));
    topBar.removeFromRight(6);
    loadFileBtn.setBounds(topBar.removeFromRight(92));
    topBar.removeFromRight(8);
    templateBox.setBounds(topBar.removeFromRight(195));
    topBar.removeFromRight(8);
    titleLabel.setBounds(topBar);

    area.removeFromTop(10);

    auto refArea = area.removeFromBottom(74).reduced(8, 6);
    quickRefLabel.setBounds(refArea);
    area.removeFromBottom(8);

    statusBanner.setBounds(area.removeFromBottom(26));
    area.removeFromBottom(8);

    if (codeEditor != nullptr)
        codeEditor->setBounds(area);
}

void WaveScriptEditorDialog::showDialog(
    juce::Component* parentComponent,
    std::shared_ptr<RackScriptDSP> targetEffect,
    std::function<void()> onScriptAppliedCallback)
{
    auto* content = new WaveScriptEditorDialog(std::move(targetEffect), std::move(onScriptAppliedCallback));

    juce::DialogWindow::LaunchOptions opts;
    opts.content.setOwned(content);
    opts.dialogTitle = "WaveScript DSP — Real-Time Audio Scripting";
    opts.dialogBackgroundColour = OpenWavLookAndFeel::bgDark;
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = true;
    opts.componentToCentreAround = parentComponent;

    if (auto* dw = opts.launchAsync())
        dw->setResizeLimits(680, 460, 1600, 1200);
}

} // namespace openwav
