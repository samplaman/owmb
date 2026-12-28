#include "SearchIndex.h"

#include <algorithm>

namespace openwav
{

void SearchIndex::clear()
{
    built = false;
    docIds.clear();
    docItemIds.clear();
    postings.clear();
}

juce::String SearchIndex::searchableText(const MediaItem& item)
{
    juce::String text = item.fileName.toLowerCase();
    text += " ";
    text += item.filePath.toLowerCase();
    for (const auto& tag : item.tags)
    {
        text += " ";
        text += tag.toLowerCase();
    }
    return text;
}

std::vector<juce::String> SearchIndex::trigramsOf(const juce::String& text)
{
    std::vector<juce::String> out;
    if (text.length() < MinTrigramLength)
        return out;

    out.reserve(static_cast<size_t>(text.length()) - MinTrigramLength + 1);
    for (int i = 0; i + MinTrigramLength <= text.length(); ++i)
        out.push_back(text.substring(i, i + MinTrigramLength));

    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

void SearchIndex::addDoc(const MediaItem& item)
{
    const int doc = static_cast<int>(docItemIds.size());
    docItemIds.push_back(item.id);
    docIds[item.id] = doc;

    for (const auto& tri : trigramsOf(searchableText(item)))
        postings[tri].push_back(doc);

    if (static_cast<int>(docIds.size()) >= BuildThreshold)
        built = true;
}

void SearchIndex::removeDoc(int doc)
{
    const juce::String itemId = docItemIds[static_cast<size_t>(doc)];

    // Removing from every posting list this doc appears in. Walking the postings is the only
    // way without a reverse index; it is O(postings) per removal, which is acceptable for the
    // removals a scan does (deleted files), and cheaper than rebuilding.
    for (auto it = postings.begin(); it != postings.end(); )
    {
        auto& list = it->second;
        auto pos = std::find(list.begin(), list.end(), doc);
        if (pos != list.end())
            list.erase(pos);
        if (list.empty())
            it = postings.erase(it);
        else
            ++it;
    }

    docIds.erase(itemId);
    docItemIds[static_cast<size_t>(doc)] = juce::String();
}

void SearchIndex::upsert(const MediaItem& item)
{
    auto it = docIds.find(item.id);
    if (it != docIds.end())
    {
        // Text may have changed (tags edited). Re-index the doc in place.
        const int doc = it->second;
        removeDoc(doc);
        const int newDoc = static_cast<int>(docItemIds.size());
        docItemIds.push_back(item.id);
        docIds[item.id] = newDoc;
        for (const auto& tri : trigramsOf(searchableText(item)))
            postings[tri].push_back(newDoc);
        if (static_cast<int>(docIds.size()) >= BuildThreshold)
            built = true;
        return;
    }

    addDoc(item);
}

void SearchIndex::remove(const juce::String& itemId)
{
    auto it = docIds.find(itemId);
    if (it == docIds.end())
        return;
    removeDoc(it->second);
}

void SearchIndex::rebuild(const std::map<juce::String, MediaItem>& items)
{
    clear();
    for (const auto& kv : items)
        addDoc(kv.second);
    built = !docIds.empty();
}

std::set<juce::String> SearchIndex::candidates(const juce::String& keyword) const
{
    std::set<juce::String> out;
    if (!built)
        return out;

    const juce::String key = keyword.toLowerCase();
    const std::vector<juce::String> tris = trigramsOf(key);
    if (tris.empty())
        return out; // query shorter than a trigram: caller falls back to the linear scan

    // Intersect the posting lists, starting from the smallest one.
    const std::vector<int>* smallest = nullptr;
    for (const auto& tri : tris)
    {
        auto it = postings.find(tri);
        if (it == postings.end())
            return out; // no doc contains this trigram, so none can contain the query
        if (!smallest || it->second.size() < smallest->size())
            smallest = &it->second;
    }

    std::vector<int> candidates;
    candidates.reserve(smallest->size());
    for (int doc : *smallest)
    {
        bool all = true;
        for (const auto& tri : tris)
        {
            const auto& list = postings.at(tri);
            if (std::find(list.begin(), list.end(), doc) == list.end())
            {
                all = false;
                break;
            }
        }
        if (all)
            candidates.push_back(doc);
    }

    for (int doc : candidates)
    {
        const juce::String& itemId = docItemIds[static_cast<size_t>(doc)];
        if (itemId.isNotEmpty())
            out.insert(itemId);
    }
    return out;
}

} // namespace openwav
