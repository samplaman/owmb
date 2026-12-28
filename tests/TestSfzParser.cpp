#include "TestFramework.h"

#include "../Source/Models/SfzParser.h"
#include "../Source/Models/PluginState.h"

// Golden parse of a small SFZ: control/global/group inheritance, note-name opcodes, and the
// implicit root note for a key range. Zones only come from <region> headers, so the sample lives
// in a region while the key range comes from the group.
OW_TEST("SfzParser", goldenParse)
{
    const juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("owmb_tests");
    dir.createDirectory();
    const juce::File sfz = dir.getChildFile("golden.sfz");
    sfz.replaceWithText(R"SFZ(<control>
default_path=samples/

<global>
volume=-3

<group>
lokey=36
hikey=48

<region>
sample=kick.wav
pitch_keycenter=c3

<group>

<region>
key=c4
sample=snare.wav
)SFZ");

    openwav::SampleMapState state;
    juce::String error;
    if (!openwav::SfzParser::parseFile(sfz, state, error))
    {
        std::printf("    parse failed: %s\n", error.toRawUTF8());
        return false;
    }

    OW_CHECK_EQ(static_cast<int>(state.zones.size()), 2);
    if (state.zones.size() < 2)
        return false;

    const auto& z0 = state.zones[0];
    OW_CHECK_EQ(z0.sampleName, juce::String("kick.wav"));
    OW_CHECK_EQ(z0.keyLow, 36);
    OW_CHECK_EQ(z0.keyHigh, 48);
    OW_CHECK_EQ(z0.rootNote, 48); // c3
    OW_CHECK_NEAR(z0.gainDb, -3.0f, 0.01f); // inherited from <global>

    // A single-key zone roots on its own key.
    const auto& z1 = state.zones[1];
    OW_CHECK_EQ(z1.sampleName, juce::String("snare.wav"));
    OW_CHECK_EQ(z1.keyLow, 60);
    OW_CHECK_EQ(z1.keyHigh, 60);
    OW_CHECK_EQ(z1.rootNote, 60); // c4

    sfz.deleteFile();
    return true;
}

OW_TEST("SfzParser", parseMidiNote)
{
    OW_CHECK_EQ(openwav::SfzParser::parseMidiNote("60"), 60);
    OW_CHECK_EQ(openwav::SfzParser::parseMidiNote("c4"), 60);
    OW_CHECK_EQ(openwav::SfzParser::parseMidiNote("F#3"), 54);
    OW_CHECK_EQ(openwav::SfzParser::parseMidiNote("bb2"), 46);
    OW_CHECK_EQ(openwav::SfzParser::parseMidiNote("c-1"), 0);
    OW_CHECK_EQ(openwav::SfzParser::parseMidiNote("999"), 127); // clamped
    OW_CHECK_EQ(openwav::SfzParser::parseMidiNote("c"), 12);     // name without an octave reads as octave 0
    OW_CHECK_EQ(openwav::SfzParser::parseMidiNote(""), 60);      // empty falls back to middle C
    OW_CHECK_EQ(openwav::SfzParser::parseMidiNote("h4"), 60);    // not a note letter falls back
    OW_CHECK_EQ(openwav::SfzParser::parseMidiNote("c4", 2), 62);  // <control> note_offset
    return true;
}

// #define substitution happens before tokenizing, so an opcode value can carry a variable.
OW_TEST("SfzParser", definesExpand)
{
    const juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("owmb_tests");
    dir.createDirectory();
    const juce::File sfz = dir.getChildFile("defines.sfz");
    sfz.replaceWithText(R"SFZ(#define bpm 120

<region>
key=c4
sample=hit_$bpm.wav
)SFZ");

    openwav::SampleMapState state;
    juce::String error;
    if (!openwav::SfzParser::parseFile(sfz, state, error))
    {
        std::printf("    parse failed: %s\n", error.toRawUTF8());
        return false;
    }

    OW_CHECK_EQ(static_cast<int>(state.zones.size()), 1);
    if (!state.zones.empty())
        OW_CHECK(state.zones[0].sampleName.contains("hit_120"));

    sfz.deleteFile();
    return true;
}

// #include is resolved after variable substitution, so a path can be built from defines.
OW_TEST("SfzParser", includesExpand)
{
    const juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("owmb_tests");
    dir.createDirectory();
    const juce::File parts = dir.getChildFile("parts");
    parts.createDirectory();
    parts.getChildFile("loop_120.sfz").replaceWithText("<region>\nkey=c4\nsample=taken.wav\n");

    const juce::File sfz = dir.getChildFile("includes.sfz");
    sfz.replaceWithText(R"SFZ(#define bpm 120
#define dir parts

#include "$dir/loop_$bpm.sfz"
)SFZ");

    openwav::SampleMapState state;
    juce::String error;
    if (!openwav::SfzParser::parseFile(sfz, state, error))
    {
        std::printf("    parse failed: %s\n", error.toRawUTF8());
        return false;
    }

    OW_CHECK_EQ(static_cast<int>(state.zones.size()), 1);
    if (!state.zones.empty())
        OW_CHECK_EQ(state.zones[0].sampleName, juce::String("taken.wav"));

    sfz.deleteFile();
    parts.getChildFile("loop_120.sfz").deleteFile();
    parts.deleteFile();
    return true;
}
