#include "TestFramework.h"

#include "../Source/Database/SearchIndex.h"
#include "../Source/Models/MediaItem.h"

namespace
{

openwav::MediaItem makeItem(const juce::String& id, const juce::String& fileName,
                            const juce::String& filePath)
{
    openwav::MediaItem item;
    item.id = id;
    item.fileName = fileName;
    item.filePath = filePath;
    return item;
}

} // namespace

// The index is a superset filter: every item whose text contains a 3+ character query must
// contain all of that query's trigrams, so a candidate set must never miss a real match.
OW_TEST("SearchIndex", trigramCandidatesCoverMatches)
{
    openwav::SearchIndex idx;

    const openwav::MediaItem small = makeItem("small", "kick_01.wav", "/lib/Drums/kick_01.wav");
    idx.upsert(small);

    // Below BuildThreshold the index is not used, so callers keep the linear scan.
    OW_CHECK(!idx.isBuilt());
    OW_CHECK_EQ(static_cast<int>(idx.candidates("kick").size()), 0);

    for (int i = 0; i < openwav::SearchIndex::BuildThreshold; ++i)
    {
        const juce::String name = "sample_" + juce::String(i) + ".wav";
        idx.upsert(makeItem("item_" + juce::String(i), name, "/lib/Textures/" + name));
    }

    idx.upsert(makeItem("kick1", "kick_01.wav", "/lib/Drums/kick_01.wav"));
    idx.upsert(makeItem("kick2", "Hard_Kick_Loop.wav", "/lib/Loops/Hard_Kick_Loop.wav"));
    idx.upsert(makeItem("notkick", "snare_01.wav", "/lib/Drums/snare_01.wav"));

    OW_CHECK(idx.isBuilt());
    OW_CHECK_EQ(static_cast<int>(idx.docCount()), openwav::SearchIndex::BuildThreshold + 4);

    const auto hits = idx.candidates("kick");
    OW_CHECK_EQ(static_cast<int>(hits.size()), 3);
    OW_CHECK(hits.count("small") == 1);
    OW_CHECK(hits.count("kick1") == 1);
    OW_CHECK(hits.count("kick2") == 1);

    // Case-insensitive, and the path is part of the searchable text.
    OW_CHECK_EQ(static_cast<int>(idx.candidates("TEXTURES").size()), openwav::SearchIndex::BuildThreshold);

    // Too short to index: the caller must fall back, and the index reports nothing rather than a
    // wrong answer.
    OW_CHECK_EQ(static_cast<int>(idx.candidates("ki").size()), 0);

    // A trigram no document contains means no match.
    OW_CHECK_EQ(static_cast<int>(idx.candidates("zzzz").size()), 0);

    return true;
}

OW_TEST("SearchIndex", indexTracksTagEditsAndRemovals)
{
    openwav::SearchIndex idx;
    for (int i = 0; i < openwav::SearchIndex::BuildThreshold; ++i)
        idx.upsert(makeItem("pad_" + juce::String(i), "pad_" + juce::String(i) + ".wav",
                            "/lib/Pads/pad_" + juce::String(i) + ".wav"));

    openwav::MediaItem item = makeItem("tagged", "bright_pad.wav", "/lib/Pads/bright_pad.wav");
    item.tags.insert("#Vocal");
    idx.upsert(item);

    OW_CHECK_EQ(static_cast<int>(idx.candidates("vocal").size()), 1);

    // Re-upsert with a changed tag replaces the doc rather than leaving stale postings.
    item.tags.clear();
    item.tags.insert("#Bass");
    idx.upsert(item);
    OW_CHECK_EQ(static_cast<int>(idx.candidates("vocal").size()), 0);
    OW_CHECK_EQ(static_cast<int>(idx.candidates("bass").size()), 1);

    idx.remove("tagged");
    OW_CHECK_EQ(static_cast<int>(idx.candidates("bass").size()), 0);

    idx.clear();
    OW_CHECK(!idx.isBuilt());

    return true;
}
