#include "TestFramework.h"

#include "../Source/Audio/WaveScriptDSP.h"

// The compiler is the part of OWMB most likely to drift: a hand-written lexer, parser and register
// VM. These cases pin the contract the UI depends on.

OW_TEST("WaveScript", compilesASimpleGainStage)
{
    openwav::WaveScriptCompileResult res;
    const juce::String script = R"WS(@block
gain = db2gain(p1);

@sample
outL = inL * gain;
outR = inR * gain;
)WS";

    const auto prog = openwav::WaveScriptCompiler::compile(script, res);
    OW_CHECK(res.ok);
    OW_CHECK(prog != nullptr);
    OW_CHECK(res.instructionCount > 0);
    return res.ok;
}

// Every factory preset must compile: a broken preset is a runtime failure in the editor.
OW_TEST("WaveScript", allFactoryPresetsCompile)
{
    const auto& presets = openwav::WaveScriptCompiler::getFactoryPresets();
    OW_CHECK(!presets.empty());

    int broken = 0;
    for (const auto& preset : presets)
    {
        openwav::WaveScriptCompileResult res;
        const auto prog = openwav::WaveScriptCompiler::compile(preset.code, res);
        if (!res.ok || prog == nullptr)
        {
            ++broken;
            std::printf("    preset failed: %s / %s (line %d): %s\n",
                        preset.category.toRawUTF8(), preset.name.toRawUTF8(),
                        res.errorLine, res.errorMessage.toRawUTF8());
        }
    }

    OW_CHECK_EQ(broken, 0);
    return broken == 0;
}

OW_TEST("WaveScript", reportsSyntaxErrorsWithLocation)
{
    openwav::WaveScriptCompileResult res;
    const auto prog = openwav::WaveScriptCompiler::compile("@sample\noutL = notadspfunction(1);\n", res);

    OW_CHECK(prog == nullptr);
    OW_CHECK(!res.ok);
    OW_CHECK(res.errorMessage.contains("Unknown DSP function"));
    OW_CHECK_EQ(res.errorLine, 2);

    // Assignment to a built-in input is rejected rather than silently accepted.
    openwav::WaveScriptCompileResult res2;
    openwav::WaveScriptCompiler::compile("@sample\ninL = 1.0;\n", res2);
    OW_CHECK(!res2.ok);
    OW_CHECK(res2.errorMessage.contains("read-only"));

    // A function called with the wrong arity is reported, not compiled.
    openwav::WaveScriptCompileResult res3;
    openwav::WaveScriptCompiler::compile("@sample\noutL = mix(1.0, 2.0);\n", res3);
    OW_CHECK(!res3.ok);
    OW_CHECK(res3.errorMessage.contains("argument"));
    return true;
}

// Offline processing is what the Sample Editor and batch render use, so it must be exact for a
// stateless expression.
OW_TEST("WaveScript", offlineProcessingAppliesGain)
{
    openwav::WaveScriptCompileResult res;
    const std::array<float, 4> params = { 2.0f, 0.5f, 0.5f, 0.5f };

    juce::AudioBuffer<float> buffer(2, 4);
    buffer.setSample(0, 0, 0.25f);
    buffer.setSample(0, 1, -0.5f);
    buffer.setSample(0, 2, 1.0f);
    buffer.setSample(0, 3, 0.0f);
    buffer.setSample(1, 0, -0.25f);

    OW_CHECK(openwav::WaveScriptCompiler::processBufferOffline(
        "@sample\noutL = inL * p1;\noutR = inR * p1;\n", buffer, 48000.0, params, 1.0f, res));

    OW_CHECK_NEAR(buffer.getSample(0, 0), 0.5f, 1e-6f);
    OW_CHECK_NEAR(buffer.getSample(0, 1), -1.0f, 1e-6f);
    OW_CHECK_NEAR(buffer.getSample(0, 2), 2.0f, 1e-6f);
    OW_CHECK_NEAR(buffer.getSample(0, 3), 0.0f, 1e-6f);
    OW_CHECK_NEAR(buffer.getSample(1, 0), -0.5f, 1e-6f);

    // A 50% wet mix blends with the dry signal.
    juce::AudioBuffer<float> blended(1, 1);
    blended.setSample(0, 0, 1.0f);
    OW_CHECK(openwav::WaveScriptCompiler::processBufferOffline(
        "@sample\noutL = inL * p1;\n", blended, 48000.0, params, 0.5f, res));
    OW_CHECK_NEAR(blended.getSample(0, 0), 1.5f, 1e-6f);

    // A script that does not compile must not process, and must report why.
    juce::AudioBuffer<float> untouched(1, 1);
    untouched.setSample(0, 0, 1.0f);
    OW_CHECK(!openwav::WaveScriptCompiler::processBufferOffline(
        "@sample\noutL = nope(1);\n", untouched, 48000.0, params, 1.0f, res));
    OW_CHECK_NEAR(untouched.getSample(0, 0), 1.0f, 1e-6f);
    return true;
}
