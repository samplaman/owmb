#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_gui_basics/juce_gui_basics.h>
 #include <juce_gui_extra/juce_gui_extra.h>
#endif

#include "../Audio/PerformanceRackDSP.h"
#include <memory>
#include <functional>
#include <vector>
#include <array>

namespace openwav
{

//==============================================================================
// Dedicated WaveScript Syntax Tokeniser
//==============================================================================
class WaveScriptCodeTokeniser : public juce::CodeTokeniser
{
public:
    enum TokenType
    {
        Token_Error = 0,
        Token_Comment,
        Token_Directive,
        Token_Section,
        Token_Keyword,
        Token_BuiltinVar,
        Token_BuiltinFn,
        Token_Identifier,
        Token_Number,
        Token_String,
        Token_Operator,
        Token_Bracket,
        Token_Punctuation
    };

    WaveScriptCodeTokeniser() = default;
    ~WaveScriptCodeTokeniser() override = default;

    int readNextToken(juce::CodeDocument::Iterator& source) override;
    juce::CodeEditorComponent::ColourScheme getDefaultColourScheme() override;
};

//==============================================================================
// IDE-Enhanced CodeEditorComponent for WaveScript
//==============================================================================
class WaveScriptCodeEditor : public juce::CodeEditorComponent
{
public:
    WaveScriptCodeEditor(juce::CodeDocument& document, juce::CodeTokeniser* tokeniser);
    ~WaveScriptCodeEditor() override = default;

    bool keyPressed(const juce::KeyPress& key) override;
    void insertTextAtCaret(const juce::String& textToInsert) override;
    void paintOverChildren(juce::Graphics& g) override;

    void setErrorLine(int line1Based);
    int getErrorLine() const { return errorLine1Based; }

    void toggleCommentSelection();
    void duplicateCurrentLineOrSelection();
    void moveCurrentLine(int deltaLines);
    void formatDocument();

    std::function<void()> onCompileShortcut;
    std::function<void()> onFindShortcut;
    std::function<void()> onAutoCompleteShortcut;
    std::function<void(int deltaPt)> onZoomFontShortcut;
    std::function<void()> onCaretMovedCallback;

private:
    juce::String getLineText(int lineIndex0Based) const;
    int errorLine1Based { 0 };
};

//==============================================================================
// WaveScript Live DSP IDE Dialog
//==============================================================================
class WaveScriptEditorDialog : public juce::Component,
                               private juce::CodeDocument::Listener,
                               private juce::Timer,
                               private juce::ListBoxModel
{
public:
    WaveScriptEditorDialog(std::shared_ptr<RackScriptDSP> targetEffect,
                           std::function<void()> onScriptAppliedCallback);
    ~WaveScriptEditorDialog() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

    static void showDialog(juce::Component* parentComponent,
                           std::shared_ptr<RackScriptDSP> targetEffect,
                           std::function<void()> onScriptAppliedCallback);

private:
    struct ApiEntry
    {
        juce::String category;
        juce::String title;
        juce::String insertText;
        juce::String description;
    };

    // CodeDocument::Listener
    void codeDocumentTextInserted(const juce::String& newText, int insertIndex) override;
    void codeDocumentTextDeleted(int startIndex, int endIndex) override;

    // Timer (debounced live syntax check + caret telemetry + live param sync)
    void timerCallback() override;

    // ListBoxModel (searchable API & Snippets browser)
    int getNumRows() override;
    void paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override;
    void selectedRowsChanged(int lastRowSelected) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;

    void compileAndApply(bool applyDefaults);
    void runLiveSyntaxCheck();
    void updateStatusBanner(const WaveScriptCompileResult& res,
                            int regsUsed,
                            const juce::String& modeTag);
    void updateCaretTelemetry();
    void syncTestBenchFromEffect(bool rebuildRanges);

    void showCategorizedExamplesMenu();
    void showAutoCompletePopup();
    void createNewBlankScript();
    void loadScriptFromDisk();
    void saveScriptToDisk();
    void adjustEditorFontSize(int deltaPt);

    void toggleFindBar(bool forceShow = false);
    void findNext(bool forward);
    void replaceCurrent();
    void replaceAllMatches();

    void rebuildFilteredApiList();
    void insertSelectedApiEntry();

    std::shared_ptr<RackScriptDSP> scriptEffect;
    std::function<void()> onScriptApplied;

    juce::CodeDocument codeDoc;
    WaveScriptCodeTokeniser wsTokeniser;
    std::unique_ptr<WaveScriptCodeEditor> codeEditor;

    // Top IDE Toolbar
    juce::Label titleLabel { {}, "WaveScript DSP IDE" };
    juce::TextButton examplesBtn { "Examples (100)..." };
    juce::TextButton newBtn { "New" };
    juce::TextButton loadFileBtn { "Load" };
    juce::TextButton saveFileBtn { "Save" };
    juce::TextButton formatBtn { "Format" };
    juce::TextButton findToggleBtn { "Find" };
    juce::TextButton fontMinusBtn { "A-" };
    juce::TextButton fontPlusBtn { "A+" };
    juce::ToggleButton autoRunToggle { "Auto-Swap" };
    juce::TextButton sidebarToggleBtn { "Sidebar" };
    juce::TextButton compileBtn { "Compile & Run (Cmd+Enter)" };

    // Collapsible Find & Replace Bar
    bool findBarVisible { false };
    juce::TextEditor findInput;
    juce::TextEditor replaceInput;
    juce::TextButton findPrevBtn { "<" };
    juce::TextButton findNextBtn { ">" };
    juce::TextButton replaceBtn { "Replace" };
    juce::TextButton replaceAllBtn { "All" };
    juce::ToggleButton caseSensitiveToggle { "Aa" };
    juce::TextButton closeFindBtn { "X" };

    // Right-Hand IDE Sidebar: Live Parameter Test Bench + Searchable API / Snippets
    bool showSidebar { true };
    juce::Label benchHeaderLabel { {}, "LIVE PARAMETER TEST BENCH" };
    struct BenchKnobRow
    {
        juce::Label nameLabel;
        juce::Slider slider;
        juce::String paramId;
    };
    std::array<BenchKnobRow, 5> benchRows;

    juce::Label apiHeaderLabel { {}, "API REFERENCE & SNIPPETS" };
    juce::TextEditor apiSearchBox;
    juce::ListBox apiListBox { "WaveScriptApiList", this };
    juce::Label apiDetailLabel;
    juce::TextButton insertSnippetBtn { "Insert at Cursor" };

    std::vector<ApiEntry> allApiEntries;
    std::vector<int> filteredApiIndices;

    // Bottom Status Bar
    juce::Label statusBanner;
    juce::Label telemetryLabel;

    bool lastCompileOk { true };
    int lastErrorLine { 0 };
    int lastErrorCol { 0 };
    int lastInstructionCount { 0 };
    int lastRegistersUsed { 16 };
    float editorFontPt { 13.0f };
    bool dirtyForLiveCheck { false };
    int debounceTicks { 0 };
    bool suppressDocListener { false };
    int currentPresetIdx { -1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WaveScriptEditorDialog)
};

} // namespace openwav
