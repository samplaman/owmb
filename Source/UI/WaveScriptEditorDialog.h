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

namespace openwav
{

class WaveScriptEditorDialog : public juce::Component
{
public:
    WaveScriptEditorDialog(std::shared_ptr<RackScriptDSP> targetEffect,
                           std::function<void()> onScriptAppliedCallback);
    ~WaveScriptEditorDialog() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

    static void showDialog(juce::Component* parentComponent,
                           std::shared_ptr<RackScriptDSP> targetEffect,
                           std::function<void()> onScriptAppliedCallback);

private:
    void compileAndApply(bool applyDefaults);
    void updateStatusBanner(const WaveScriptCompileResult& res, const juce::String& prefix = {});
    void loadScriptFromDisk();
    void saveScriptToDisk();

    std::shared_ptr<RackScriptDSP> scriptEffect;
    std::function<void()> onScriptApplied;

    juce::CodeDocument codeDoc;
    juce::CPlusPlusCodeTokeniser cppTokeniser;
    std::unique_ptr<juce::CodeEditorComponent> codeEditor;

    juce::Label titleLabel { {}, "WaveScript Live DSP Editor" };
    juce::ComboBox templateBox;
    juce::TextButton loadFileBtn { "Load .owdsp" };
    juce::TextButton saveFileBtn { "Save .owdsp" };
    juce::TextButton compileBtn { "Compile & Hot-Swap (Cmd+Enter)" };

    juce::Label statusBanner;
    juce::Label quickRefLabel;
    bool lastCompileOk { true };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WaveScriptEditorDialog)
};

} // namespace openwav
