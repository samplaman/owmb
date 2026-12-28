#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
#endif

#include "WaveformPeaks.h"
#include <unordered_map>
#include <vector>

namespace openwav
{

// Persisted waveform peak cache.
//
// Peaks are keyed by path + size + last-modified time, so an entry can never be served for a file
// that changed on disk, and a redraw of an unchanged library does not need the audio re-read just
// to rebuild a waveform that was already computed in an earlier session.
//
// Values are quantised to int16 (full scale = 1.0), which is finer than the pixel resolution of
// every waveform view, and keeps the file small: one 2048-point stereo entry is ~16 KB. Entries
// are capped, oldest first, so the cache file stays bounded as the library grows.
//
// File format: "OWPC", int32 version, int32 entry count, then per entry int32 key length + UTF-8
// path, int64 size, int64 modified (ms), int32 channels, int32 points, int16 samples. A file that
// does not parse in full loads as empty, so a truncated cache is never half-read.
//
// Used from the worker and message threads; never from the audio thread.
class WaveformPeakCache
{
public:
    static constexpr int DefaultMaxEntries = 1500;
    static constexpr int FormatVersion = 1;

    explicit WaveformPeakCache(const juce::File& cacheFile, int maxEntries = DefaultMaxEntries);

    // Copies the stored peaks for `file` into `out`. Returns false when there is no entry or when
    // the entry no longer matches the file on disk, in which case the stale entry is dropped.
    bool lookup(const juce::File& file, WaveformPeaks& out);

    void store(const juce::File& file, const WaveformPeaks& peaks);

    // Drops entries for files that have been deleted or changed on disk. Returns the count dropped.
    int pruneMissing();

    // Writes the cache to disk when there are unsaved changes. Returns true if a write happened.
    bool saveToFile();

    int entryCount() const;
    bool isDirty() const { return dirty; }

    // The file the engine uses: alongside the library index in the app-data directory.
    static juce::File defaultCacheFile();

private:
    struct Entry
    {
        int64_t fileSize { 0 };
        int64_t modified { 0 };
        WaveformPeaks peaks;
    };

    bool loadFromFile();
    static int16_t quantise(float v);
    static float dequantise(int16_t v);

    juce::File cacheFile;
    int maxEntries { DefaultMaxEntries };
    mutable juce::CriticalSection lock;
    std::unordered_map<juce::String, Entry> entries;
    std::vector<juce::String> order;   // insertion order, for eviction
    bool dirty { false };
};

} // namespace openwav
