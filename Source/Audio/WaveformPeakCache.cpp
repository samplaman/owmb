#include "WaveformPeakCache.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

namespace openwav
{

namespace
{
// Little-endian writers, so the cache file is readable on every platform.
void appendByte(juce::MemoryBlock& mb, std::uint8_t b)
{
    mb.append(&b, 1);
}

void appendInt32(juce::MemoryBlock& mb, int32_t v)
{
    for (int i = 0; i < 4; ++i)
        appendByte(mb, static_cast<std::uint8_t>(static_cast<std::uint32_t>(v) >> (8 * i)));
}

void appendInt64(juce::MemoryBlock& mb, int64_t v)
{
    for (int i = 0; i < 8; ++i)
        appendByte(mb, static_cast<std::uint8_t>(static_cast<std::uint64_t>(v) >> (8 * i)));
}

void appendInt16(juce::MemoryBlock& mb, int16_t v)
{
    const auto u = static_cast<std::uint16_t>(v);
    appendByte(mb, static_cast<std::uint8_t>(u & 0xFF));
    appendByte(mb, static_cast<std::uint8_t>((u >> 8) & 0xFF));
}

// Bounds-checked reader over the file bytes.
struct ByteReader
{
    const std::uint8_t* data { nullptr };
    size_t size { 0 };
    size_t pos { 0 };

    bool readInt32(int32_t& out)
    {
        if (pos + 4 > size)
            return false;
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i)
            v |= static_cast<std::uint32_t>(data[pos + i]) << (8 * i);
        pos += 4;
        out = static_cast<int32_t>(v);
        return true;
    }

    bool readInt64(int64_t& out)
    {
        if (pos + 8 > size)
            return false;
        std::uint64_t v = 0;
        for (int i = 0; i < 8; ++i)
            v |= static_cast<std::uint64_t>(data[pos + i]) << (8 * i);
        pos += 8;
        out = static_cast<int64_t>(v);
        return true;
    }

    bool readInt16(int16_t& out)
    {
        if (pos + 2 > size)
            return false;
        std::uint16_t v = static_cast<std::uint16_t>(data[pos]) | static_cast<std::uint16_t>(data[pos + 1] << 8);
        pos += 2;
        out = static_cast<int16_t>(v);
        return true;
    }

    bool readString(juce::String& out, size_t length)
    {
        if (pos + length > size)
            return false;

        // The field is length-delimited, not null-terminated, so copy it: constructing a String from a
        // CharPointer_UTF8 would keep reading past `length` into the next field.
        std::string copy(reinterpret_cast<const char*>(data + pos), length);
        out = juce::String(copy.c_str());
        pos += length;
        return true;
    }
};
} // namespace

WaveformPeakCache::WaveformPeakCache(const juce::File& file, int maxEntries)
    : cacheFile(file), maxEntries(maxEntries > 0 ? maxEntries : DefaultMaxEntries)
{
    loadFromFile();
    pruneMissing();   // a cache from a previous run is stale as soon as files change
}

juce::File WaveformPeakCache::defaultCacheFile()
{
    auto appData = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
    return appData.getChildFile("OpenWav").getChildFile("waveform_cache.bin");
}

int16_t WaveformPeakCache::quantise(float v)
{
    v = juce::jlimit(-1.0f, 1.0f, v);
    return static_cast<int16_t>(juce::roundToInt(v * 32767.0f));
}

float WaveformPeakCache::dequantise(int16_t v)
{
    return static_cast<float>(v) / 32767.0f;
}

bool WaveformPeakCache::loadFromFile()
{
    if (!cacheFile.existsAsFile())
        return false;

    juce::MemoryBlock mb;
    juce::FileInputStream in(cacheFile);

    char buffer[8192];
    while (true)
    {
        const int numRead = in.read(buffer, sizeof(buffer));
        if (numRead <= 0)
            break;
        mb.append(buffer, static_cast<size_t>(numRead));
    }

    if (mb.getSize() < 12)
        return false;

    ByteReader r { static_cast<const std::uint8_t*>(mb.getData()), mb.getSize() };

    // The magic is four literal bytes, not a length-prefixed string, so read it as bytes here and
    // everything after it as fields.
    juce::String magic;
    if (!r.readString(magic, 4) || magic != "OWPC")
        return false;

    int32_t version = 0;
    if (!r.readInt32(version) || version != FormatVersion)
        return false;

    int32_t count = 0;
    if (!r.readInt32(count))
        return false;

    for (int i = 0; i < count; ++i)
    {
        int32_t keyLen = 0;
        if (!r.readInt32(keyLen) || keyLen <= 0 || keyLen > 4096)
            break;

        juce::String key;
        if (!r.readString(key, static_cast<size_t>(keyLen)))
            break;

        int64_t fileSize = 0, modified = 0;
        int32_t numChannels = 0, numPoints = 0;
        if (!r.readInt64(fileSize) || !r.readInt64(modified) || !r.readInt32(numChannels) || !r.readInt32(numPoints))
            break;

        if (numPoints <= 0 || numPoints > 8192)
            break;

        Entry entry;
        entry.fileSize = fileSize;
        entry.modified = modified;
        entry.peaks.numChannels = numChannels;
        entry.peaks.numPoints = numPoints;
        entry.peaks.minLeft.resize(static_cast<size_t>(numPoints));
        entry.peaks.maxLeft.resize(static_cast<size_t>(numPoints));
        entry.peaks.minRight.resize(static_cast<size_t>(numPoints));
        entry.peaks.maxRight.resize(static_cast<size_t>(numPoints));

        for (int ch = 0; ch < 4; ++ch)
        {
            std::vector<float>& dst = ch == 0 ? entry.peaks.minLeft
                                  : ch == 1 ? entry.peaks.maxLeft
                                  : ch == 2 ? entry.peaks.minRight
                                  : entry.peaks.maxRight;
            for (int p = 0; p < numPoints; ++p)
            {
                int16_t q = 0;
                if (!r.readInt16(q))
                    return false;   // truncated file: keep what was read so far
                dst[static_cast<size_t>(p)] = dequantise(q);
            }
        }

        if (entries.emplace(key, std::move(entry)).second)
            order.push_back(key);
    }

    return !order.empty();
}

bool WaveformPeakCache::lookup(const juce::File& file, WaveformPeaks& out)
{
    const juce::ScopedLock sl(lock);

    const juce::String key = file.getFullPathName();
    auto it = entries.find(key);
    if (it == entries.end())
        return false;

    const Entry& e = it->second;
    if (!file.existsAsFile() || file.getSize() != e.fileSize || file.getLastModificationTime().toMilliseconds() != e.modified)
    {
        entries.erase(it);
        order.erase(std::find(order.begin(), order.end(), key));
        dirty = true;
        return false;
    }

    out = e.peaks;
    return true;
}

void WaveformPeakCache::store(const juce::File& file, const WaveformPeaks& peaks)
{
    if (peaks.numPoints <= 0 || !file.existsAsFile())
        return;

    const juce::String key = file.getFullPathName();
    if (key.isEmpty())
        return;

    const juce::ScopedLock sl(lock);

    Entry e;
    e.fileSize = file.getSize();
    e.modified = file.getLastModificationTime().toMilliseconds();
    e.peaks.numChannels = peaks.numChannels;
    e.peaks.numPoints = peaks.numPoints;

    for (int ch = 0; ch < 4; ++ch)
    {
        const std::vector<float>& src = ch == 0 ? peaks.minLeft
                                : ch == 1 ? peaks.maxLeft
                                : ch == 2 ? peaks.minRight
                                : peaks.maxRight;

        std::vector<float>& dst = ch == 0 ? e.peaks.minLeft
                                : ch == 1 ? e.peaks.maxLeft
                                : ch == 2 ? e.peaks.minRight
                                : e.peaks.maxRight;

        dst.resize(src.size());
        for (size_t p = 0; p < src.size(); ++p)
            dst[p] = dequantise(quantise(src[p]));
    }

    auto it = entries.find(key);
    if (it != entries.end())
    {
        it->second = std::move(e);
    }
    else
    {
        entries.emplace(key, std::move(e));
        order.push_back(key);

        while (static_cast<int>(order.size()) > maxEntries)
        {
            entries.erase(order.front());
            order.erase(order.begin());
        }
    }

    dirty = true;
}

int WaveformPeakCache::pruneMissing()
{
    const juce::ScopedLock sl(lock);

    int dropped = 0;
    std::vector<juce::String> keep;
    keep.reserve(order.size());

    for (const auto& key : order)
    {
        auto it = entries.find(key);
        if (it == entries.end())
            continue;

        const juce::File file(key);
        if (file.existsAsFile()
            && file.getSize() == it->second.fileSize
            && file.getLastModificationTime().toMilliseconds() == it->second.modified)
        {
            keep.push_back(key);
        }
        else
        {
            entries.erase(it);
            ++dropped;
        }
    }

    if (dropped > 0)
    {
        order = std::move(keep);
        dirty = true;
    }

    return dropped;
}

bool WaveformPeakCache::saveToFile()
{
    const juce::ScopedLock sl(lock);

    if (!dirty)
        return false;

    juce::MemoryBlock mb;
    mb.append("OWPC", 4);
    appendInt32(mb, FormatVersion);
    appendInt32(mb, static_cast<int32_t>(order.size()));

    for (const auto& key : order)
    {
        const Entry& e = entries.at(key);
        const char* raw = key.toRawUTF8();
        const size_t rawLen = std::strlen(raw);

        appendInt32(mb, static_cast<int32_t>(rawLen));
        mb.append(raw, rawLen);

        appendInt64(mb, e.fileSize);
        appendInt64(mb, e.modified);
        appendInt32(mb, e.peaks.numChannels);
        appendInt32(mb, e.peaks.numPoints);

        for (int ch = 0; ch < 4; ++ch)
        {
            const std::vector<float>& src = ch == 0 ? e.peaks.minLeft
                                    : ch == 1 ? e.peaks.maxLeft
                                    : ch == 2 ? e.peaks.minRight
                                    : e.peaks.maxRight;
            for (float v : src)
                appendInt16(mb, quantise(v));
        }
    }

    const juce::File dir = cacheFile.getParentDirectory();
    if (!dir.exists())
        dir.createDirectory();

    if (!cacheFile.replaceWithData(mb.getData(), mb.getSize()))
        return false;

    dirty = false;
    return true;
}

int WaveformPeakCache::entryCount() const
{
    const juce::ScopedLock sl(lock);
    return static_cast<int>(order.size());
}

} // namespace openwav
