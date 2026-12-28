#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
#endif

#include "../Models/MediaItem.h"
#include <map>
#include <set>
#include <vector>

namespace openwav
{

// Inverted trigram index over the searchable text of each item (filename, path and tags).
//
// Trigrams make it a correct superset filter for substring queries: any item whose text
// contains a query of 3 or more characters must contain every trigram of that query, so the
// index can narrow a 100k-item library to a few hundred candidates before the caller verifies
// the match. Queries shorter than 3 characters fall back to the linear scan.
//
// The index is maintained incrementally during a scan; it is only built once the library is
// large enough for the linear scan to matter (BuildThreshold), so small libraries keep the
// existing behaviour with no extra memory.
class SearchIndex
{
public:
    static constexpr int MinTrigramLength = 3;
    static constexpr int BuildThreshold = 2000;

    void clear();

    void upsert(const MediaItem& item);
    void remove(const juce::String& itemId);

    // Full rebuild from the current database contents.
    void rebuild(const std::map<juce::String, MediaItem>& items);

    bool isBuilt() const { return built; }
    std::size_t docCount() const { return docIds.size(); }
    std::size_t postingCount() const { return postings.size(); }

    // Item ids whose searchable text contains `keyword` (case-insensitive).
    // Returns empty when the index is not usable for this query - callers must then
    // fall back to the linear scan.
    std::set<juce::String> candidates(const juce::String& keyword) const;

    static juce::String searchableText(const MediaItem& item);

private:
    static std::vector<juce::String> trigramsOf(const juce::String& text);

    void addDoc(const MediaItem& item);
    void removeDoc(int doc);

    bool built { false };
    std::map<juce::String, int> docIds;                            // item id -> doc number
    std::vector<juce::String> docItemIds;                          // doc number -> item id
    std::map<juce::String, std::vector<int>> postings;             // trigram -> doc numbers
};

} // namespace openwav
