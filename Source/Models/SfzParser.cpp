#include "SfzParser.h"
#include "../Audio/AudioEngine.h"
#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_audio_formats/juce_audio_formats.h>
#endif
#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

namespace openwav
{

namespace
{

using OpcodeMap = std::map<juce::String, juce::String>;

juce::String stripComments(const juce::String& raw)
{
    juce::String out;
    out.preallocateBytes(static_cast<size_t>(raw.getNumBytesAsUTF8()) + 1);

    const int len = raw.length();
    bool inBlockComment = false;
    bool inLineComment = false;
    bool inQuotes = false;

    for (int i = 0; i < len; ++i)
    {
        juce::juce_wchar c = raw[i];
        juce::juce_wchar next = (i + 1 < len) ? raw[i + 1] : 0;

        if (inBlockComment)
        {
            if (c == '*' && next == '/')
            {
                inBlockComment = false;
                ++i;
            }
            else if (c == '\n')
            {
                out << '\n';
            }
            continue;
        }

        if (inLineComment)
        {
            if (c == '\n' || c == '\r')
            {
                inLineComment = false;
                out << c;
            }
            continue;
        }

        if (c == '"')
        {
            inQuotes = !inQuotes;
            out << c;
            continue;
        }

        if (!inQuotes)
        {
            if (c == '/' && next == '*')
            {
                inBlockComment = true;
                ++i;
                continue;
            }
            if (c == '/' && next == '/')
            {
                inLineComment = true;
                ++i;
                continue;
            }
        }

        out << c;
    }

    return out;
}

juce::String normalizePathSlashes(juce::String p)
{
    p = p.trim();
    if (p.length() >= 2 && p.startsWithChar('"') && p.endsWithChar('"'))
        p = p.substring(1, p.length() - 1);
    return p.replace("\\", "/");
}

juce::String preprocessSfzRecursive(const juce::File& file,
                                    std::map<juce::String, juce::String>& defines,
                                    std::set<juce::String>& includeStack,
                                    int depth)
{
    if (depth > 16 || !file.existsAsFile())
        return {};

    auto canonical = file.getFullPathName();
    if (includeStack.count(canonical) > 0)
        return {};

    includeStack.insert(canonical);
    juce::String raw = stripComments(file.loadFileAsString());
    juce::StringArray lines = juce::StringArray::fromLines(raw);
    juce::String result;
    auto baseDir = file.getParentDirectory();

    for (const auto& line : lines)
    {
        auto trimmed = line.trim();
        if (trimmed.startsWith("#define"))
        {
            auto rest = trimmed.substring(7).trimStart();
            int spaceIdx = rest.indexOfAnyOf(" \t");
            if (spaceIdx > 0)
            {
                auto varName = rest.substring(0, spaceIdx).trim();
                auto varVal = rest.substring(spaceIdx + 1).trim();
                if (varName.isNotEmpty())
                    defines[varName] = varVal;
            }
            continue;
        }

        if (trimmed.startsWith("#include"))
        {
            auto incPath = normalizePathSlashes(trimmed.substring(8));
            for (const auto& kv : defines)
                incPath = incPath.replace("$" + kv.first, kv.second);

            auto incFile = baseDir.getChildFile(incPath);
            if (incFile.existsAsFile())
                result << preprocessSfzRecursive(incFile, defines, includeStack, depth + 1) << "\n";
            continue;
        }

        juce::String expanded = line;
        if (!defines.empty() && expanded.containsChar('$'))
        {
            // Expand longest variable names first to avoid prefix collisions.
            // SFZ references a #define as $name, so the stored name is matched with its $.
            std::vector<std::pair<juce::String, juce::String>> sorted(defines.begin(), defines.end());
            std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
                return a.first.length() > b.first.length();
            });
            for (const auto& kv : sorted)
                expanded = expanded.replace("$" + kv.first, kv.second);
        }

        result << expanded << "\n";
    }

    includeStack.erase(canonical);
    return result;
}

bool isOpcodeIdentChar(juce::juce_wchar c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

struct SfzToken
{
    bool isHeader { false };
    juce::String key;
    juce::String value;
};

std::vector<SfzToken> tokenizeSfz(const juce::String& text)
{
    std::vector<SfzToken> tokens;
    const int len = text.length();
    int i = 0;

    auto skipWs = [&]() {
        while (i < len && juce::CharacterFunctions::isWhitespace(text[i]))
            ++i;
    };

    while (i < len)
    {
        skipWs();
        if (i >= len) break;

        if (text[i] == '<')
        {
            int closeIdx = text.indexOfChar(i + 1, '>');
            if (closeIdx > i)
            {
                SfzToken tok;
                tok.isHeader = true;
                tok.key = text.substring(i + 1, closeIdx).trim().toLowerCase();
                tokens.push_back(std::move(tok));
                i = closeIdx + 1;
                continue;
            }
        }

        // Scan for opcode=value
        int eqIdx = -1;
        int scan = i;
        while (scan < len && isOpcodeIdentChar(text[scan]))
            ++scan;

        if (scan > i && scan < len && text[scan] == '=')
            eqIdx = scan;

        if (eqIdx < 0)
        {
            ++i;
            continue;
        }

        juce::String opcode = text.substring(i, eqIdx).trim().toLowerCase();
        int valStart = eqIdx + 1;
        int valEnd = valStart;
        bool inQuotes = false;

        while (valEnd < len)
        {
            juce::juce_wchar c = text[valEnd];
            if (c == '"')
            {
                inQuotes = !inQuotes;
                ++valEnd;
                continue;
            }

            if (!inQuotes)
            {
                if (c == '<')
                {
                    int closeIdx = text.indexOfChar(valEnd + 1, '>');
                    if (closeIdx > valEnd)
                        break;
                }

                if (juce::CharacterFunctions::isWhitespace(c))
                {
                    // Look ahead past whitespace to see if another opcode= follows
                    int ahead = valEnd;
                    while (ahead < len && juce::CharacterFunctions::isWhitespace(text[ahead]))
                        ++ahead;

                    if (ahead >= len || text[ahead] == '<')
                        break;

                    int identEnd = ahead;
                    while (identEnd < len && isOpcodeIdentChar(text[identEnd]))
                        ++identEnd;

                    if (identEnd > ahead && identEnd < len && text[identEnd] == '=')
                        break;
                }
            }
            ++valEnd;
        }

        juce::String val = text.substring(valStart, valEnd).trim();
        if (val.length() >= 2 && val.startsWithChar('"') && val.endsWithChar('"'))
            val = val.substring(1, val.length() - 1);

        SfzToken tok;
        tok.isHeader = false;
        tok.key = std::move(opcode);
        tok.value = std::move(val);
        tokens.push_back(std::move(tok));

        i = valEnd;
    }

    return tokens;
}

juce::File resolveSampleFile(const juce::File& sfzDir, const juce::String& defaultPath, const juce::String& sampleValue)
{
    auto cleanSample = normalizePathSlashes(sampleValue);
    if (cleanSample.isEmpty() || cleanSample.startsWithChar('*'))
        return {};

    auto cleanDefault = normalizePathSlashes(defaultPath);
    if (cleanDefault.isNotEmpty() && !cleanDefault.endsWithChar('/'))
        cleanDefault += "/";

    // 1. default_path + sample relative to SFZ directory
    if (cleanDefault.isNotEmpty())
    {
        auto candidate = sfzDir.getChildFile(cleanDefault + cleanSample);
        if (candidate.existsAsFile())
            return candidate;
    }

    // 2. sample directly relative to SFZ directory
    {
        auto candidate = sfzDir.getChildFile(cleanSample);
        if (candidate.existsAsFile())
            return candidate;
    }

    // 3. Absolute path fallback
    if (juce::File::isAbsolutePath(cleanSample))
    {
        juce::File abs(cleanSample);
        if (abs.existsAsFile())
            return abs;
    }

    // Return best-guess path even if missing on disk so zone path is preserved
    return cleanDefault.isNotEmpty() ? sfzDir.getChildFile(cleanDefault + cleanSample)
                                     : sfzDir.getChildFile(cleanSample);
}

void applyOpcodesToZone(const OpcodeMap& opcodes,
                        const juce::File& sfzDir,
                        const juce::String& defaultPath,
                        int noteOffset,
                        SampleMapZoneState& zone,
                        bool& hasPitchTrackZero,
                        bool& hasSeqRoundRobin,
                        bool& hasRandRoundRobin)
{
    auto getStr = [&](const char* k) -> juce::String {
        auto it = opcodes.find(k);
        return (it != opcodes.end()) ? it->second : juce::String();
    };
    auto hasKey = [&](const char* k) -> bool {
        return opcodes.find(k) != opcodes.end();
    };

    juce::File sampleFile = resolveSampleFile(sfzDir, defaultPath, getStr("sample"));
    zone.filePath = sampleFile.getFullPathName();
    zone.sampleName = sampleFile.getFileName();

    int keyLow = 0;
    int keyHigh = 127;
    int rootNote = 60;
    bool rootExplicit = false;

    if (hasKey("key"))
    {
        int k = SfzParser::parseMidiNote(getStr("key"), noteOffset);
        keyLow = k;
        keyHigh = k;
        rootNote = k;
        rootExplicit = true;
    }

    if (hasKey("lokey"))
        keyLow = SfzParser::parseMidiNote(getStr("lokey"), noteOffset);
    if (hasKey("hikey"))
        keyHigh = SfzParser::parseMidiNote(getStr("hikey"), noteOffset);

    if (keyHigh < keyLow)
        std::swap(keyLow, keyHigh);

    if (hasKey("pitch_keycenter"))
    {
        rootNote = SfzParser::parseMidiNote(getStr("pitch_keycenter"), noteOffset);
        rootExplicit = true;
    }
    else if (!rootExplicit)
    {
        rootNote = (keyLow == keyHigh) ? keyLow : juce::jlimit(0, 127, (keyLow + keyHigh) / 2);
    }

    zone.keyLow = juce::jlimit(0, 127, keyLow);
    zone.keyHigh = juce::jlimit(zone.keyLow, 127, keyHigh);
    zone.rootNote = juce::jlimit(0, 127, rootNote);

    int velLow = hasKey("lovel") ? getStr("lovel").getIntValue() : 0;
    int velHigh = hasKey("hivel") ? getStr("hivel").getIntValue() : 127;
    if (velHigh < velLow)
        std::swap(velLow, velHigh);
    zone.velLow = juce::jlimit(0, 127, velLow);
    zone.velHigh = juce::jlimit(zone.velLow, 127, velHigh);

    if (hasKey("amp_veltrack"))
    {
        float velTrack = getStr("amp_veltrack").getFloatValue();
        zone.velocitySensitivity = juce::jlimit(0.0f, 1.0f, std::abs(velTrack) / 100.0f);
    }

    float cents = 0.0f;
    if (hasKey("tune"))
        cents += getStr("tune").getFloatValue();
    if (hasKey("transpose"))
        cents += getStr("transpose").getFloatValue() * 100.0f;
    zone.fineTuneCents = juce::jlimit(-100.0f, 100.0f, cents);

    if (hasKey("volume"))
        zone.gainDb = juce::jlimit(-24.0f, 12.0f, getStr("volume").getFloatValue());

    if (hasKey("ampeg_attack"))
        zone.attackMs = juce::jlimit(0.0f, 2000.0f, getStr("ampeg_attack").getFloatValue() * 1000.0f);
    if (hasKey("ampeg_decay"))
        zone.decayMs = juce::jlimit(0.0f, 2000.0f, getStr("ampeg_decay").getFloatValue() * 1000.0f);
    if (hasKey("ampeg_sustain"))
        zone.sustainLevel = juce::jlimit(0.0f, 1.0f, getStr("ampeg_sustain").getFloatValue() / 100.0f);
    if (hasKey("ampeg_release"))
        zone.releaseMs = juce::jlimit(0.0f, 5000.0f, getStr("ampeg_release").getFloatValue() * 1000.0f);

    if (hasKey("seq_position"))
    {
        zone.roundRobinIndex = juce::jlimit(1, 32, getStr("seq_position").getIntValue());
        hasSeqRoundRobin = true;
    }
    else if (hasKey("lorand") || hasKey("hirand"))
    {
        hasRandRoundRobin = true;
    }

    if (hasKey("pitch_keytrack") && getStr("pitch_keytrack").getIntValue() == 0)
        hasPitchTrackZero = true;

    if (hasKey("trigger") && getStr("trigger").trim().equalsIgnoreCase("release"))
        zone.isReleaseTrigger = true;

    // SFZ loop_mode, loop_start/loopstart, loop_end/loopend, offset, end, and loop_crossfade opcodes
    if (hasKey("loop_crossfade"))
    {
        double xfSec = getStr("loop_crossfade").getDoubleValue();
        if (xfSec > 0.0)
            zone.loopCrossfadeMs = juce::jlimit(0.0, 500.0, xfSec * 1000.0);
    }

    const juce::String loopModeStr = getStr("loop_mode").trim().toLowerCase();
    const bool sfzDisablesLoop = (loopModeStr == "no_loop" || loopModeStr == "one_shot");
    const bool sfzEnablesLoop  = (loopModeStr == "loop_continuous" || loopModeStr == "loop_sustain");
    const bool hasSfzLoopStart = (hasKey("loop_start") || hasKey("loopstart"));
    const bool hasSfzLoopEnd   = (hasKey("loop_end") || hasKey("loopend"));
    const bool hasSfzTrim      = (hasKey("offset") || hasKey("end"));

    if ((!sfzDisablesLoop || hasSfzTrim) && sampleFile.existsAsFile())
    {
        std::unique_ptr<juce::AudioFormatReader> reader = AudioEngine::createAudioReaderForFile(sampleFile);
        if (reader != nullptr && reader->lengthInSamples > 8)
        {
            const int64_t totalLen = reader->lengthInSamples;
            if (hasKey("offset"))
            {
                int64_t off = juce::jlimit<int64_t>(0, totalLen - 1, getStr("offset").getLargeIntValue());
                zone.sampleStartRatio = static_cast<double>(off) / static_cast<double>(totalLen);
            }
            if (hasKey("end"))
            {
                int64_t endSmp = juce::jlimit<int64_t>(1, totalLen, getStr("end").getLargeIntValue() + 1);
                if (endSmp > static_cast<int64_t>(zone.sampleStartRatio * totalLen))
                    zone.sampleEndRatio = static_cast<double>(endSmp) / static_cast<double>(totalLen);
            }
            if (!sfzDisablesLoop)
            {
                if (hasSfzLoopStart || hasSfzLoopEnd)
                {
                    int64_t ls = hasKey("loop_start") ? getStr("loop_start").getLargeIntValue()
                               : (hasKey("loopstart") ? getStr("loopstart").getLargeIntValue() : 0);
                    int64_t le = hasKey("loop_end") ? (getStr("loop_end").getLargeIntValue() + 1)
                               : (hasKey("loopend") ? (getStr("loopend").getLargeIntValue() + 1) : totalLen);
                    ls = juce::jlimit<int64_t>(0, totalLen - 1, ls);
                    le = juce::jlimit<int64_t>(0, totalLen, le);
                    if (le > ls + 8)
                    {
                        zone.loopInRatio = static_cast<double>(ls) / static_cast<double>(totalLen);
                        zone.loopOutRatio = static_cast<double>(le) / static_cast<double>(totalLen);
                        zone.loopMarkersSet = true;
                        zone.isLooping = true;
                    }
                }
                else
                {
                    // Only apply metadata loop points if they genuinely exist in the WAV/media file
                    double metaLoopIn = 0.0, metaLoopOut = 1.0, metaLoopXfadeMs = 0.0;
                    bool metaHasLoopPts = false;
                    int metaRoot = -1;
                    AudioEngine::extractMetadataLoopAndRoot(sampleFile, reader.get(),
                                                            metaLoopIn, metaLoopOut, metaLoopXfadeMs,
                                                            metaHasLoopPts, metaRoot);
                    if (metaHasLoopPts)
                    {
                        zone.loopInRatio = metaLoopIn;
                        zone.loopOutRatio = metaLoopOut;
                        if (zone.loopCrossfadeMs <= 0.0 && metaLoopXfadeMs > 0.0)
                            zone.loopCrossfadeMs = metaLoopXfadeMs;
                        zone.loopMarkersSet = true;
                        zone.isLooping = true;
                    }
                    else if (sfzEnablesLoop)
                    {
                        zone.isLooping = true;
                    }
                }
            }
        }
    }
}

} // namespace

int SfzParser::parseMidiNote(const juce::String& text, int noteOffset)
{
    auto t = text.trim().toLowerCase();
    if (t.isEmpty())
        return 60;

    // Pure integer MIDI note number
    bool isNumeric = true;
    for (int i = 0; i < t.length(); ++i)
    {
        juce::juce_wchar c = t[i];
        if (i == 0 && (c == '-' || c == '+')) continue;
        if (c < '0' || c > '9') { isNumeric = false; break; }
    }
    if (isNumeric)
        return juce::jlimit(0, 127, t.getIntValue() + noteOffset);

    // Note name: c4, f#3, bb2, c-1
    static const int baseOffsets[7] = { 9, 11, 0, 2, 4, 5, 7 }; // A B C D E F G
    juce::juce_wchar letter = t[0];
    if (letter < 'a' || letter > 'g')
        return 60;

    int semitone = baseOffsets[letter - 'a'];
    int pos = 1;
    if (pos < t.length())
    {
        if (t[pos] == '#') { semitone += 1; ++pos; }
        else if (t[pos] == 'b') { semitone -= 1; ++pos; }
    }

    int octave = t.substring(pos).getIntValue();
    // Standard SFZ / MIDI: C4 = 60 -> (octave + 1) * 12 + semitone
    int midi = (octave + 1) * 12 + semitone + noteOffset;
    return juce::jlimit(0, 127, midi);
}

bool SfzParser::parseFile(const juce::File& sfzFile, SampleMapState& outState, juce::String& outError)
{
    outError.clear();
    if (!sfzFile.existsAsFile())
    {
        outError = "SFZ file does not exist.";
        return false;
    }

    std::map<juce::String, juce::String> defines;
    std::set<juce::String> includeStack;
    juce::String expanded = preprocessSfzRecursive(sfzFile, defines, includeStack, 0);
    auto tokens = tokenizeSfz(expanded);

    if (tokens.empty())
    {
        outError = "SFZ file is empty or contains no valid headers/opcodes.";
        return false;
    }

    enum class Section
    {
        None,
        Control,
        Global,
        Master,
        Group,
        Region,
        Other
    };

    Section currentSection = Section::None;
    OpcodeMap globalOps;
    OpcodeMap masterOps;
    OpcodeMap groupOps;
    OpcodeMap regionOps;
    juce::String defaultPath;
    int noteOffset = 0;

    SampleMapState parsed;
    parsed.instrument.instrumentName = sfzFile.getFileNameWithoutExtension();
    parsed.instrument.bundledPresetPaths.add(sfzFile.getFullPathName());
    parsed.instrument.activeBundledPresetIndex = 0;

    bool anyPitchTrackZero = false;
    bool allPitchTrackZero = true;
    bool hasSeqRR = false;
    bool hasRandRR = false;

    struct RandRegionInfo
    {
        size_t zoneIndex;
        float lorand;
        float hirand;
    };
    std::vector<RandRegionInfo> randRegions;

    auto flushRegion = [&]() {
        if (currentSection != Section::Region)
            return;

        OpcodeMap merged = globalOps;
        for (const auto& kv : masterOps) merged[kv.first] = kv.second;
        for (const auto& kv : groupOps) merged[kv.first] = kv.second;
        for (const auto& kv : regionOps) merged[kv.first] = kv.second;

        auto sampleIt = merged.find("sample");
        if (sampleIt == merged.end() || sampleIt->second.trim().isEmpty() || sampleIt->second.trim().startsWithChar('*'))
            return;

        SampleMapZoneState zone;
        bool regionPitchZero = false;
        applyOpcodesToZone(merged, sfzFile.getParentDirectory(), defaultPath, noteOffset,
                           zone, regionPitchZero, hasSeqRR, hasRandRR);

        if (regionPitchZero)
            anyPitchTrackZero = true;
        else
            allPitchTrackZero = false;

        if (merged.find("seq_position") == merged.end() &&
            (merged.find("lorand") != merged.end() || merged.find("hirand") != merged.end()))
        {
            float loR = (merged.find("lorand") != merged.end()) ? merged["lorand"].getFloatValue() : 0.0f;
            float hiR = (merged.find("hirand") != merged.end()) ? merged["hirand"].getFloatValue() : 1.0f;
            randRegions.push_back({ parsed.zones.size(), loR, hiR });
        }

        parsed.zones.push_back(std::move(zone));
    };

    for (const auto& tok : tokens)
    {
        if (tok.isHeader)
        {
            if (currentSection == Section::Region)
                flushRegion();

            regionOps.clear();

            if (tok.key == "control")
            {
                currentSection = Section::Control;
            }
            else if (tok.key == "global")
            {
                currentSection = Section::Global;
                globalOps.clear();
                masterOps.clear();
                groupOps.clear();
            }
            else if (tok.key == "master")
            {
                currentSection = Section::Master;
                masterOps.clear();
                groupOps.clear();
            }
            else if (tok.key == "group")
            {
                currentSection = Section::Group;
                groupOps.clear();
            }
            else if (tok.key == "region")
            {
                currentSection = Section::Region;
            }
            else
            {
                currentSection = Section::Other;
            }
            continue;
        }

        switch (currentSection)
        {
            case Section::Control:
                if (tok.key == "default_path")
                    defaultPath = tok.value;
                else if (tok.key == "note_offset")
                    noteOffset += tok.value.getIntValue();
                else if (tok.key == "octave_offset")
                    noteOffset += tok.value.getIntValue() * 12;
                break;
            case Section::Global:
                globalOps[tok.key] = tok.value;
                break;
            case Section::Master:
                masterOps[tok.key] = tok.value;
                break;
            case Section::Group:
                groupOps[tok.key] = tok.value;
                break;
            case Section::Region:
                regionOps[tok.key] = tok.value;
                break;
            case Section::None:
            case Section::Other:
                break;
        }
    }

    if (currentSection == Section::Region)
        flushRegion();

    if (parsed.zones.empty())
    {
        outError = "No valid <region> entries with sample paths were found in the SFZ file.";
        return false;
    }

    // Assign sequential roundRobinIndex values for lorand/hirand groups sharing key+velocity bounds
    if (!randRegions.empty())
    {
        std::map<std::tuple<int, int, int, int>, std::vector<RandRegionInfo>> buckets;
        for (const auto& rr : randRegions)
        {
            const auto& z = parsed.zones[rr.zoneIndex];
            buckets[{ z.keyLow, z.keyHigh, z.velLow, z.velHigh }].push_back(rr);
        }
        for (auto& kv : buckets)
        {
            auto& vec = kv.second;
            std::sort(vec.begin(), vec.end(), [](const RandRegionInfo& a, const RandRegionInfo& b) {
                if (std::abs(a.lorand - b.lorand) > 1e-5f)
                    return a.lorand < b.lorand;
                return a.hirand < b.hirand;
            });
            for (size_t idx = 0; idx < vec.size(); ++idx)
                parsed.zones[vec[idx].zoneIndex].roundRobinIndex = juce::jlimit(1, 32, static_cast<int>(idx) + 1);
        }
    }

    if (anyPitchTrackZero && allPitchTrackZero)
        parsed.pitchTrackingEnabled = false;

    if (hasSeqRR)
        parsed.roundRobinMode = 0; // Cycle
    else if (hasRandRR)
        parsed.roundRobinMode = 1; // Random

    outState = std::move(parsed);
    return true;
}

bool SfzParser::exportPresetWithSamples(const SampleMapState& state,
                                        const juce::File& targetSfzFile,
                                        AudioEngine* audioEngine,
                                        juce::String& outError)
{
    if (state.zones.empty())
    {
        outError = "No sample zones mapped to export.";
        return false;
    }

    juce::File sfzFile = targetSfzFile;
    if (!sfzFile.hasFileExtension("sfz"))
        sfzFile = sfzFile.withFileExtension("sfz");

    const juce::String presetBase = sfzFile.getFileNameWithoutExtension().isNotEmpty()
                                        ? sfzFile.getFileNameWithoutExtension()
                                        : "OWMB_Instrument";
    const juce::File parentDir = sfzFile.getParentDirectory();
    if (!parentDir.createDirectory())
    {
        outError = "Could not create destination directory.";
        return false;
    }

    const juce::String samplesFolderName = presetBase + " Samples";
    const juce::File samplesDir = parentDir.getChildFile(samplesFolderName);
    if (!samplesDir.createDirectory())
    {
        outError = "Could not create companion Samples folder.";
        return false;
    }

    struct ExportedAudio
    {
        juce::String relativeFileName;
        juce::int64 totalFrames { 0 };
        double sampleRate { 44100.0 };
    };

    std::map<juce::String, ExportedAudio> exportedByPath;
    std::set<juce::String> usedNames;

    auto ensureSampleExported = [&](const SampleMapZoneState& z, size_t idx, ExportedAudio& outInfo) -> bool {
        auto it = exportedByPath.find(z.filePath);
        if (it != exportedByPath.end())
        {
            outInfo = it->second;
            return true;
        }

        juce::File src(z.filePath);
        juce::String stem = juce::File::createLegalFileName(
            juce::File(z.sampleName.isNotEmpty() ? z.sampleName : src.getFileName()).getFileNameWithoutExtension());
        if (stem.isEmpty())
            stem = "sample_" + juce::String(static_cast<int>(idx + 1));

        juce::String ext = src.existsAsFile() && src.getFileExtension().isNotEmpty()
                               ? src.getFileExtension().toLowerCase()
                               : ".wav";
        const bool copyDirect = src.existsAsFile() && (ext == ".wav" || ext == ".flac" || ext == ".aif" || ext == ".aiff" || ext == ".ogg");
        if (!copyDirect)
            ext = ".wav";

        juce::String outName = stem + ext;
        int suffix = 2;
        while (usedNames.count(outName.toLowerCase()) > 0)
            outName = stem + "_" + juce::String(suffix++) + ext;
        usedNames.insert(outName.toLowerCase());

        juce::File destFile = samplesDir.getChildFile(outName);
        if (copyDirect)
        {
            if (src != destFile && !src.copyFileTo(destFile))
                return false;
            if (auto reader = AudioEngine::createAudioReaderForFile(destFile))
            {
                outInfo.totalFrames = reader->lengthInSamples;
                outInfo.sampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
            }
        }
        else
        {
            juce::AudioBuffer<float> buf;
            double sr = 44100.0;
            if (src.existsAsFile())
            {
                if (auto reader = AudioEngine::createAudioReaderForFile(src))
                {
                    if (reader->lengthInSamples > 0 && reader->numChannels > 0)
                    {
                        sr = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
                        buf.setSize(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
                        reader->read(&buf, 0, static_cast<int>(reader->lengthInSamples), 0, true, true);
                    }
                }
            }
            if (buf.getNumSamples() == 0 && audioEngine != nullptr && z.filePath.isNotEmpty())
                audioEngine->getCachedSampleCopy(z.filePath, buf, sr);
            if (buf.getNumSamples() == 0 || buf.getNumChannels() == 0)
                return false;

            destFile.deleteFile();
            juce::WavAudioFormat wavFormat;
            std::unique_ptr<juce::FileOutputStream> fos(destFile.createOutputStream());
            if (fos == nullptr || !fos->openedOk())
                return false;
            std::unique_ptr<juce::AudioFormatWriter> writer(
                wavFormat.createWriterFor(fos.get(), sr, static_cast<unsigned int>(buf.getNumChannels()), 24, {}, 0));
            if (writer == nullptr)
                return false;
            fos.release();
            if (!writer->writeFromAudioSampleBuffer(buf, 0, buf.getNumSamples()))
                return false;

            outInfo.totalFrames = buf.getNumSamples();
            outInfo.sampleRate = sr;
        }

        outInfo.relativeFileName = outName;
        exportedByPath[z.filePath] = outInfo;
        return true;
    };

    // Determine round-robin group counts per (keyLow, keyHigh, velLow, velHigh) bucket for Note-On zones
    std::map<std::tuple<int, int, int, int>, std::set<int>> rrBuckets;
    for (const auto& z : state.zones)
    {
        if (!z.isReleaseTrigger)
            rrBuckets[{ z.keyLow, z.keyHigh, z.velLow, z.velHigh }].insert(juce::jlimit(1, 8, z.roundRobinIndex));
    }

    juce::String sfz;
    sfz << "// Exported by OWMB (OpenWav)\n";
    sfz << "// Instrument: " << presetBase << "\n\n";
    sfz << "<control>\n";
    sfz << "default_path=" << samplesFolderName << "/\n\n";

    sfz << "<global>\n";
    sfz << "ampeg_attack=" << juce::String(state.globalAttackMs / 1000.0f, 4) << "\n";
    sfz << "ampeg_decay=" << juce::String(state.globalDecayMs / 1000.0f, 4) << "\n";
    sfz << "ampeg_sustain=" << juce::String(juce::jlimit(0.0f, 100.0f, state.globalSustainLevel * 100.0f), 2) << "\n";
    sfz << "ampeg_release=" << juce::String(state.globalReleaseMs / 1000.0f, 4) << "\n";
    sfz << "amp_veltrack=" << juce::String(juce::jlimit(0.0f, 100.0f, state.velocitySensitivity * 100.0f), 2) << "\n";
    if (!state.pitchTrackingEnabled)
        sfz << "pitch_keytrack=0\n";
    if (state.oneShotEnabled)
        sfz << "loop_mode=one_shot\n";
    sfz << "\n";

    int exportedRegions = 0;
    for (size_t i = 0; i < state.zones.size(); ++i)
    {
        const auto& z = state.zones[i];
        ExportedAudio audio;
        if (!ensureSampleExported(z, i, audio))
            continue;

        sfz << "<region> sample=" << audio.relativeFileName;
        sfz << " pitch_keycenter=" << juce::jlimit(0, 127, z.rootNote);
        sfz << " lokey=" << juce::jlimit(0, 127, z.keyLow);
        sfz << " hikey=" << juce::jlimit(0, 127, z.keyHigh);
        sfz << " lovel=" << juce::jlimit(0, 127, z.velLow);
        sfz << " hivel=" << juce::jlimit(0, 127, z.velHigh);

        if (std::abs(z.fineTuneCents) > 0.05f)
            sfz << " tune=" << juce::roundToInt(z.fineTuneCents);
        if (std::abs(z.gainDb) > 0.05f)
            sfz << " volume=" << juce::String(z.gainDb, 2);

        if (z.isReleaseTrigger)
        {
            sfz << " trigger=release";
        }
        else if (state.roundRobinMode != 2)
        {
            const auto& rrSet = rrBuckets[{ z.keyLow, z.keyHigh, z.velLow, z.velHigh }];
            if (rrSet.size() > 1)
            {
                int pos = 1;
                const int targetRr = juce::jlimit(1, 8, z.roundRobinIndex);
                for (int rVal : rrSet)
                {
                    if (rVal == targetRr)
                        break;
                    ++pos;
                }
                const int totalRr = static_cast<int>(rrSet.size());
                if (state.roundRobinMode == 1) // Random
                {
                    const float loR = static_cast<float>(pos - 1) / static_cast<float>(totalRr);
                    const float hiR = static_cast<float>(pos) / static_cast<float>(totalRr);
                    sfz << " lorand=" << juce::String(loR, 4) << " hirand=" << juce::String(hiR, 4);
                }
                else // Cycle
                {
                    sfz << " seq_length=" << totalRr << " seq_position=" << pos;
                }
            }
        }

        if (audio.totalFrames > 8)
        {
            const juce::int64 startFrame = juce::jlimit<juce::int64>(
                0, audio.totalFrames - 1,
                static_cast<juce::int64>(std::llround(z.sampleStartRatio * static_cast<double>(audio.totalFrames))));
            const juce::int64 endFrame = juce::jlimit<juce::int64>(
                startFrame + 1, audio.totalFrames,
                static_cast<juce::int64>(std::llround(z.sampleEndRatio * static_cast<double>(audio.totalFrames))));

            if (startFrame > 0)
                sfz << " offset=" << juce::String(startFrame);
            if (endFrame < audio.totalFrames)
                sfz << " end=" << juce::String(endFrame - 1);

            const bool zoneLoops = z.isLooping || state.loopingEnabled || (state.useLoopPoints && z.loopMarkersSet);
            if (zoneLoops)
            {
                const juce::int64 ls = juce::jlimit<juce::int64>(
                    0, audio.totalFrames - 2,
                    static_cast<juce::int64>(std::llround(z.loopInRatio * static_cast<double>(audio.totalFrames))));
                const juce::int64 le = juce::jlimit<juce::int64>(
                    ls + 1, audio.totalFrames - 1,
                    static_cast<juce::int64>(std::llround(z.loopOutRatio * static_cast<double>(audio.totalFrames))) - 1);
                sfz << " loop_mode=loop_continuous loop_start=" << juce::String(ls) << " loop_end=" << juce::String(le);
                if (z.loopCrossfadeMs > 0.1)
                    sfz << " loop_crossfade=" << juce::String(z.loopCrossfadeMs / 1000.0, 4);
            }
        }

        if (std::abs(z.attackMs - state.globalAttackMs) > 0.5f)
            sfz << " ampeg_attack=" << juce::String(z.attackMs / 1000.0f, 4);
        if (std::abs(z.decayMs - state.globalDecayMs) > 0.5f)
            sfz << " ampeg_decay=" << juce::String(z.decayMs / 1000.0f, 4);
        if (std::abs(z.sustainLevel - state.globalSustainLevel) > 0.005f)
            sfz << " ampeg_sustain=" << juce::String(juce::jlimit(0.0f, 100.0f, z.sustainLevel * 100.0f), 2);
        if (std::abs(z.releaseMs - state.globalReleaseMs) > 0.5f)
            sfz << " ampeg_release=" << juce::String(z.releaseMs / 1000.0f, 4);

        sfz << "\n";
        ++exportedRegions;
    }

    if (exportedRegions == 0)
    {
        outError = "Could not export any audio samples for SFZ.";
        return false;
    }

    if (!sfzFile.replaceWithText(sfz))
    {
        outError = "Failed to write SFZ file: " + sfzFile.getFullPathName();
        return false;
    }

    return true;
}

} // namespace openwav
