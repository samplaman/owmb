#include "TestFramework.h"

#include "../Source/Database/TagDatabaseManager.h"
#include "../Source/Models/MediaItem.h"

// Only the static helpers are exercised here: a TagDatabaseManager instance reads the real user
// library file and is a juce::Timer, which is not something a test should depend on.

OW_TEST("TagDatabase", bpmFromFilename)
{
    OW_CHECK_NEAR(openwav::TagDatabaseManager::extractBpmFromFilename("Loop_128bpm.wav"), 128.0, 0.01);
    OW_CHECK_NEAR(openwav::TagDatabaseManager::extractBpmFromFilename("bpm_90_take2.wav"), 90.0, 0.01);
    OW_CHECK_NEAR(openwav::TagDatabaseManager::extractBpmFromFilename("no_numbers_here.wav"), 0.0, 0.01);
    return true;
}

OW_TEST("TagDatabase", tagHygieneKeepsConsistency)
{
    std::set<juce::String> tags = { "#DrumLoop", "#OneShot", "#Stereo", "#Mono", "#Short", "#Long" };
    openwav::TagDatabaseManager::sanitizeTags(tags);

    OW_CHECK(tags.count("#Loop") == 1);   // typed loops imply #Loop
    OW_CHECK(tags.count("#OneShot") == 0); // and exclude #OneShot
    OW_CHECK(tags.count("#Stereo") == 1);
    OW_CHECK(tags.count("#Mono") == 0);
    OW_CHECK(tags.count("#Short") == 1);
    OW_CHECK(tags.count("#Long") == 0);
    return true;
}

OW_TEST("TagDatabase", inferredTagsFromPath)
{
    const auto tags = openwav::TagDatabaseManager::inferTagsFromPath("/lib/Drums/kick_01.wav", 0.2, 1);
    OW_CHECK(tags.count("#Wav") == 1);
    OW_CHECK(tags.count("#Mono") == 1);
    OW_CHECK(tags.count("#Short") == 1);
    return true;
}

// The persisted library is JSON, so a MediaItem must survive toVar/fromVar without losing fields.
OW_TEST("TagDatabase", itemSurvivesJsonRoundTrip)
{
    openwav::MediaItem item;
    item.id = "abc123";
    item.filePath = "/lib/Drums/kick_01.wav";
    item.fileName = "kick_01.wav";
    item.fileExtension = ".wav";
    item.fileSizeBytes = 123456;
    item.durationSeconds = 1.25;
    item.sampleRate = 48000.0;
    item.numChannels = 2;
    item.bitDepth = 24;
    item.bpm = 128.0;
    item.rating = 4;
    item.isFavorite = true;
    item.comment = "punchy";
    item.tags.insert("#Kick");
    item.embedding.push_back(0.5f);

    const juce::var v = item.toVar();
    const openwav::MediaItem restored = openwav::MediaItem::fromVar(v);

    OW_CHECK_EQ(restored.id, item.id);
    OW_CHECK_EQ(restored.filePath, item.filePath);
    OW_CHECK_EQ(restored.fileName, item.fileName);
    OW_CHECK_EQ(restored.fileExtension, item.fileExtension);
    OW_CHECK_EQ(restored.fileSizeBytes, item.fileSizeBytes);
    OW_CHECK_NEAR(restored.durationSeconds, item.durationSeconds, 1e-9);
    OW_CHECK_NEAR(restored.sampleRate, item.sampleRate, 1e-9);
    OW_CHECK_EQ(restored.numChannels, item.numChannels);
    OW_CHECK_EQ(restored.bitDepth, item.bitDepth);
    OW_CHECK_NEAR(restored.bpm, item.bpm, 1e-9);
    OW_CHECK_EQ(restored.rating, item.rating);
    OW_CHECK_EQ(static_cast<int>(restored.isFavorite), static_cast<int>(item.isFavorite));
    OW_CHECK_EQ(restored.comment, item.comment);
    OW_CHECK_EQ(static_cast<int>(restored.tags.count("#Kick")), 1);
    OW_CHECK_EQ(static_cast<int>(restored.embedding.size()), 1);
    OW_CHECK_NEAR(restored.embedding[0], 0.5f, 1e-6f);
    return true;
}

OW_TEST("TagDatabase", camelCaseGrandPianoPathAndMultiSample)
{
    const auto tags = openwav::TagDatabaseManager::inferTagsFromPath(
        "/Users/test/Downloads/SalamanderGrandPiano/Samples/A0v1.flac", 0.0, 0);
    OW_CHECK(tags.count("#FLAC") == 1);
    OW_CHECK(tags.count("#Piano") == 1);
    OW_CHECK(tags.count("#MultiSample") == 1);
    return true;
}

OW_TEST("TagDatabase", deepParentFolderMatching)
{
    const auto tags = openwav::TagDatabaseManager::inferTagsFromPath(
        "/Users/test/Downloads/SalamanderGrandPiano/v3/audio/48k/samples/C4v8.flac", 0.0, 0);
    OW_CHECK(tags.count("#Piano") == 1);
    OW_CHECK(tags.count("#MultiSample") == 1);
    return true;
}

OW_TEST("TagDatabase", multiSampleFilenameDetection)
{
    OW_CHECK(openwav::TagDatabaseManager::looksLikeMultiSampleFilename("A0v1"));
    OW_CHECK(openwav::TagDatabaseManager::looksLikeMultiSampleFilename("C#4_v12"));
    OW_CHECK(openwav::TagDatabaseManager::looksLikeMultiSampleFilename("Eb2-vel3"));
    OW_CHECK(openwav::TagDatabaseManager::looksLikeMultiSampleFilename("Fs3v4"));
    OW_CHECK(openwav::TagDatabaseManager::looksLikeMultiSampleFilename("Salamander_G#1v6"));

    OW_CHECK(!openwav::TagDatabaseManager::looksLikeMultiSampleFilename("kick_01"));
    OW_CHECK(!openwav::TagDatabaseManager::looksLikeMultiSampleFilename("loop_128bpm"));
    OW_CHECK(!openwav::TagDatabaseManager::looksLikeMultiSampleFilename("snare_hit"));
    return true;
}
