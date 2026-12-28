#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
#endif

#include "../Source/Audio/WaveformPeakCache.h"

#include <cstdint>
#include <cstring>

#include "TestFramework.h"

using openwav::WaveformPeaks;
using openwav::WaveformPeakCache;

namespace
{

WaveformPeaks makePeaks(int numPoints, float value)
{
    WaveformPeaks peaks;
    peaks.numChannels = 2;
    peaks.numPoints = numPoints;
    peaks.minLeft.assign(static_cast<size_t>(numPoints), value);
    peaks.maxLeft.assign(static_cast<size_t>(numPoints), value);
    peaks.minRight.assign(static_cast<size_t>(numPoints), value);
    peaks.maxRight.assign(static_cast<size_t>(numPoints), value);
    return peaks;
}

juce::File testDirectory()
{
    auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("owmb_peak_cache_tests");
    dir.createDirectory();
    return dir;
}

juce::File testCacheFile(const juce::String& name)
{
    return testDirectory().getChildFile(name);
}

juce::File makeTempAudioFile(const juce::String& name, int payloadBytes)
{
    const juce::File file = testDirectory().getChildFile(name);

    juce::MemoryBlock data(static_cast<size_t>(payloadBytes));
    for (int i = 0; i < payloadBytes; ++i)
        data[i] = static_cast<std::uint8_t>(i & 0x7F);

    file.replaceWithData(data.getData(), data.getSize());
    return file;
}

} // namespace

OW_TEST("WaveformPeakCache", quantisationRoundTrip)
{
    const juce::File file = makeTempAudioFile("quant_round_trip.bin", 4096);
    const juce::File cacheFile = testCacheFile("quant_round_trip.cache");
    cacheFile.deleteFile();

    WaveformPeakCache cache(cacheFile);
    cache.store(file, makePeaks(2048, -0.25f));

    WaveformPeaks readBack;
    if (!OW_CHECK(cache.lookup(file, readBack))) return false;

    OW_CHECK_EQ(readBack.numPoints, 2048);
    OW_CHECK_EQ(readBack.numChannels, 2);

    // int16 quantisation is finer than any waveform view's pixel resolution.
    OW_CHECK_NEAR(readBack.minLeft[0], -0.25f, 0.0002f);
    OW_CHECK_NEAR(readBack.maxRight[2047], -0.25f, 0.0002f);

    file.deleteFile();
    cacheFile.deleteFile();
    return true;
}

OW_TEST("WaveformPeakCache", entryInvalidatedWhenFileChanges)
{
    const juce::File file = makeTempAudioFile("stale.bin", 1024);
    const juce::File cacheFile = testCacheFile("stale.cache");
    cacheFile.deleteFile();

    WaveformPeakCache cache(cacheFile);
    cache.store(file, makePeaks(16, 0.5f));

    WaveformPeaks peaks;
    if (!OW_CHECK(cache.lookup(file, peaks))) return false;

    // Same path, different content on disk: the entry must not be served.
    juce::MemoryBlock bigger(2048);
    file.replaceWithData(bigger.getData(), bigger.getSize());

    WaveformPeaks stale;
    OW_CHECK(!cache.lookup(file, stale));

    // The stale entry is dropped rather than left to be revalidated later.
    OW_CHECK_EQ(cache.entryCount(), 0);

    file.deleteFile();
    cacheFile.deleteFile();
    return true;
}

OW_TEST("WaveformPeakCache", prunesMissingEntries)
{
    const juce::File cacheFile = testCacheFile("prune.cache");
    cacheFile.deleteFile();

    WaveformPeakCache cache(cacheFile, 100);

    const juce::File kept = makeTempAudioFile("kept.bin", 512);
    const juce::File removed = makeTempAudioFile("removed.bin", 512);

    cache.store(kept, makePeaks(8, 0.1f));
    cache.store(removed, makePeaks(8, 0.2f));
    OW_CHECK_EQ(cache.entryCount(), 2);

    removed.deleteFile();
    OW_CHECK_EQ(cache.pruneMissing(), 1);
    OW_CHECK_EQ(cache.entryCount(), 1);

    WaveformPeaks peaks;
    OW_CHECK(cache.lookup(kept, peaks));
    OW_CHECK(!cache.lookup(removed, peaks));

    OW_CHECK_EQ(cache.pruneMissing(), 0);

    kept.deleteFile();
    cacheFile.deleteFile();
    return true;
}

OW_TEST("WaveformPeakCache", entriesSurviveRestart)
{
    const juce::File file = makeTempAudioFile("persist.bin", 2048);
    const juce::File cacheFile = testCacheFile("persist.cache");
    cacheFile.deleteFile();

    {
        WaveformPeakCache cache(cacheFile);
        cache.store(file, makePeaks(64, 0.75f));
        OW_CHECK(cache.saveToFile());

        // A clean cache does not rewrite the file.
        WaveformPeakCache reopened(cacheFile);
        OW_CHECK(!reopened.isDirty());
        OW_CHECK_EQ(reopened.entryCount(), 1);

        WaveformPeaks peaks;
        if (!OW_CHECK(reopened.lookup(file, peaks))) return false;
        OW_CHECK_NEAR(peaks.maxLeft[10], 0.75f, 0.0002f);
    }

    file.deleteFile();
    cacheFile.deleteFile();
    return true;
}

OW_TEST("WaveformPeakCache", capsEntriesAndEvictsOldestFirst)
{
    const juce::File cacheFile = testCacheFile("cap.cache");
    cacheFile.deleteFile();

    WaveformPeakCache cache(cacheFile, 3);

    const juce::File a = makeTempAudioFile("a.bin", 64);
    const juce::File b = makeTempAudioFile("b.bin", 64);
    const juce::File c = makeTempAudioFile("c.bin", 64);
    const juce::File d = makeTempAudioFile("d.bin", 64);

    cache.store(a, makePeaks(4, 0.1f));
    cache.store(b, makePeaks(4, 0.2f));
    cache.store(c, makePeaks(4, 0.3f));
    cache.store(d, makePeaks(4, 0.4f));

    OW_CHECK_EQ(cache.entryCount(), 3);

    WaveformPeaks peaks;
    OW_CHECK(!cache.lookup(a, peaks));   // oldest entry was evicted
    OW_CHECK(cache.lookup(d, peaks));

    a.deleteFile();
    b.deleteFile();
    c.deleteFile();
    d.deleteFile();
    cacheFile.deleteFile();
    return true;
}

OW_TEST("WaveformPeakCache", truncatedCacheFileIsNotReadAsValid)
{
    const juce::File cacheFile = testCacheFile("truncated.cache");
    cacheFile.deleteFile();

    const juce::File file = makeTempAudioFile("truncated.bin", 128);

    // A header that claims more entries than the file actually holds.
    juce::MemoryBlock junk;
    junk.append("OWPC", 4);

    const std::uint32_t version = 1;
    const std::uint32_t claimedCount = 9;

    for (int i = 0; i < 4; ++i)
    {
        const std::uint8_t b = static_cast<std::uint8_t>((version >> (8 * i)) & 0xFF);
        junk.append(&b, 1);
    }

    for (int i = 0; i < 4; ++i)
    {
        const std::uint8_t b = static_cast<std::uint8_t>((claimedCount >> (8 * i)) & 0xFF);
        junk.append(&b, 1);
    }

    cacheFile.replaceWithData(junk.getData(), junk.getSize());

    WaveformPeakCache broken(cacheFile);
    OW_CHECK_EQ(broken.entryCount(), 0);

    WaveformPeaks peaks;
    OW_CHECK(!broken.lookup(file, peaks));

    file.deleteFile();
    cacheFile.deleteFile();
    return true;
}
