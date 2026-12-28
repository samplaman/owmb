# OWMB unit tests

A small, dependency-free harness for the parts of OWMB that can be exercised without a UI: the SFZ
parser, the library search index, tag/database helpers, the WaveScript compiler, and the persisted
waveform-peak cache.

## Running

```bash
cmake -B build -DOWMB_BUILD_TESTS=ON
cmake --build build --target owmb_tests -j 4
ctest --test-dir build              # runs every case
./build/owmb_tests                  # same, prints each case
./build/owmb_tests SfzParser        # filter by suite
```

The harness has no external fetch; `tests/TestFramework.h` is the whole framework. Cases are
registered at static-init time and run by `tests/main.cpp`. Exit status is `0` when everything
passes, `1` otherwise, so `ctest` reports failures. It runs headless and needs no display.

## Adding a case

```cpp
#include "TestFramework.h"

OW_TEST("Suite", caseName)
{
    OW_CHECK_EQ(openwav::SfzParser::parseMidiNote("c4"), 60);
    OW_CHECK_NEAR(gain, 0.5f, 0.001f);   // floats: OW_CHECK_NEAR(value, expected, epsilon)
    OW_CHECK(state.zones.empty());       // plain boolean
    return true;                         // false fails the case outright
}
```

Assertions accumulate rather than stopping the case, so one run reports every problem in it. A
thrown `std::exception` is caught and reported as a failure. Add the new file to the
`add_executable(owmb_tests ...)` list in `CMakeLists.txt`; nothing else is needed.

## What is covered

| Suite | Covers |
| --- | --- |
| `SfzParser` | Golden parse of a small SFZ (`<control>`/`<global>`/`<group>` inheritance, note-name opcodes, implicit root note), `parseMidiNote`, `#define` and `#include` expansion |
| `SearchIndex` | Trigram candidates are a superset of matches; upsert/removal track tag edits |
| `TagDatabase` | Filename BPM detection, tag hygiene, tags inferred from path, `MediaItem` var/JSON round-trip |
| `WaveScript` | A simple gain stage compiles, all 100 factory presets compile, syntax errors report the failing line, offline processing applies gain |
| `WaveformPeakCache` | Quantisation round-trip, entries keyed by path + size + mtime, save/reload across a restart, stale-entry pruning, oldest-first eviction, a truncated file is not read as valid |

## Conventions

- **No GUI, no `juce::MessageManager`.** Test the shared logic, not the components.
- **Do not construct `TagDatabaseManager`** in a test: its constructor loads the user's app-data
  database and it is a `juce::Timer`. Exercise its static helpers instead.
- Write fixture files under `juce::File::getSpecialLocation(juce::File::tempDirectory)` and delete
  them at the end of the case.
- Headers that may be compiled by the test target use the `#if __has_include(<JuceHeader.h>)`
  fallback includes, so they work both inside the plugin target and in the test build.
- Keep test bodies inline in the `OW_TEST` definition — the macro generates a `static bool name()`
  function, and a separate helper with the same name would collide with it.
