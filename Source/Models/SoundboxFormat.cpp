#include "SoundboxFormat.h"
#include "../Audio/PerformanceRackDSP.h"

#include <map>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace openwav
{

namespace
{

bool isAudioExtension(const juce::File& f)
{
    return f.hasFileExtension("wav;aif;aiff;aifc;flac;ogg;mp3;m4a;caf");
}

int inferRootNoteFromFileName(const juce::File& f);
void indexAudioFiles(const juce::File& rootDir,
                     std::vector<juce::File>& outAudioFiles,
                     std::map<juce::String, juce::File>& outByLowerName);

juce::String detectAudioExtensionFromMagic(const juce::File& f)
{
    if (!f.existsAsFile() || f.getSize() < 12)
        return {};

    juce::FileInputStream in(f);
    if (!in.openedOk())
        return {};

    uint8_t h[12] = {};
    if (in.read(h, 12) < 12)
        return {};

    if (h[0] == 'f' && h[1] == 'L' && h[2] == 'a' && h[3] == 'C')
        return ".flac";
    if (h[0] == 'R' && h[1] == 'I' && h[2] == 'F' && h[3] == 'F' &&
        h[8] == 'W' && h[9] == 'A' && h[10] == 'V' && h[11] == 'E')
        return ".wav";
    if (h[0] == 'F' && h[1] == 'O' && h[2] == 'R' && h[3] == 'M' &&
        ((h[8] == 'A' && h[9] == 'I' && h[10] == 'F' && h[11] == 'F') ||
         (h[8] == 'A' && h[9] == 'I' && h[10] == 'F' && h[11] == 'C')))
        return ".aif";
    if (h[0] == 'O' && h[1] == 'g' && h[2] == 'g' && h[3] == 'S')
        return ".ogg";
    if ((h[0] == 'I' && h[1] == 'D' && h[2] == '3') ||
        (h[0] == 0xFF && (h[1] & 0xE0) == 0xE0))
        return ".mp3";
    if (h[4] == 'f' && h[5] == 't' && h[6] == 'y' && h[7] == 'p')
        return ".m4a";
    if (h[0] == 'c' && h[1] == 'a' && h[2] == 'f' && h[3] == 'f')
        return ".caf";

    return {};
}

// Rename extensionless audio files inside _samples/ (e.g. s0 -> s0.flac) in place
// so JUCE AudioFormatManager::createReaderFor() selects the right codec.
void normalizeExtensionlessPackSamples(const juce::File& packRoot)
{
    const juce::File samplesDir = packRoot.getChildFile("_samples");
    if (!samplesDir.isDirectory())
        return;

    juce::Array<juce::File> files;
    samplesDir.findChildFiles(files, juce::File::findFiles, false, "*");
    for (const auto& f : files)
    {
        if (f.getFileName().startsWith("._") || f.getFileExtension().isNotEmpty())
            continue;

        const juce::String ext = detectAudioExtensionFromMagic(f);
        if (ext.isNotEmpty())
        {
            const juce::File renamed = f.getParentDirectory().getChildFile(f.getFileName() + ext);
            if (!renamed.existsAsFile())
                f.moveFileTo(renamed);
        }
    }
}

uint32_t readU32LE(const uint8_t* data, size_t offset)
{
    return static_cast<uint32_t>(data[offset])
         | (static_cast<uint32_t>(data[offset + 1]) << 8)
         | (static_cast<uint32_t>(data[offset + 2]) << 16)
         | (static_cast<uint32_t>(data[offset + 3]) << 24);
}

int32_t readI32LE(const uint8_t* data, size_t offset)
{
    int32_t v = 0;
    const uint32_t bits = readU32LE(data, offset);
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

void writeU32LE(uint8_t* data, size_t offset, uint32_t value)
{
    data[offset]     = static_cast<uint8_t>(value & 0xFFu);
    data[offset + 1] = static_cast<uint8_t>((value >> 8) & 0xFFu);
    data[offset + 2] = static_cast<uint8_t>((value >> 16) & 0xFFu);
    data[offset + 3] = static_cast<uint8_t>((value >> 24) & 0xFFu);
}

void writeF32LE(uint8_t* data, size_t offset, float value)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    writeU32LE(data, offset, bits);
}

void writeF64LE(uint8_t* data, size_t offset, double value)
{
    uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    for (size_t i = 0; i < 8; ++i)
        data[offset + i] = static_cast<uint8_t>((bits >> (i * 8)) & 0xFFu);
}

void appendSbsetEffectsToRack(const juce::XmlElement* effectsEl,
                              SampleMapState& outState,
                              const juce::String& idPrefix)
{
    if (!effectsEl || effectsEl->getIntAttribute("active", 0) == 0)
        return;

    int slotCounter = 0;
    for (auto* s = effectsEl->getFirstChildElement(); s != nullptr; s = s->getNextElement())
    {
        if (!s->hasTagName("S"))
            continue;

        const int fxType = s->getIntAttribute("type", 0);
        if (fxType == 0)
            continue;

        std::shared_ptr<RackEffectBase> proto;
        PerformanceEffectType owmbType = PerformanceEffectType::Reverb;
        float wetDry = juce::jlimit(0.0f, 1.0f, static_cast<float>(s->getDoubleAttribute("DRY_WET", 0.25)));

        if (fxType == 1) // Soundbox Reverb
        {
            owmbType = PerformanceEffectType::Reverb;
            proto = PerformanceRackDSP::createEffect(owmbType);
            if (proto)
            {
                const int presetSel = s->getIntAttribute("PRESET_SELECTED", 1);
                if (presetSel == 1)      { proto->setParameter("size", 0.65f); proto->setParameter("damp", 0.45f); }
                else if (presetSel >= 2) { proto->setParameter("size", 0.85f); proto->setParameter("damp", 0.30f); }
                proto->setParameter("mix", wetDry);
            }
            outState.samplerReverbAmount = juce::jmax(outState.samplerReverbAmount, wetDry);
        }
        else if (fxType == 2) // Soundbox Delay
        {
            owmbType = PerformanceEffectType::Delay;
            proto = PerformanceRackDSP::createEffect(owmbType);
            if (proto)
            {
                const float timeMs = juce::jlimit(10.0f, 2000.0f, static_cast<float>(s->getDoubleAttribute("TIME_LEFT", 350.0)));
                const float feedback = juce::jlimit(0.0f, 0.95f, static_cast<float>(s->getDoubleAttribute("FEEDBACK", 0.4)));
                const float spread = juce::jlimit(0.0f, 1.0f, static_cast<float>(s->getDoubleAttribute("SPREAD", 0.5)));
                proto->setParameter("time", timeMs);
                proto->setParameter("feedback", feedback);
                proto->setParameter("pingpong", spread);
                proto->setParameter("mix", wetDry);
            }
        }
        else if (fxType == 6) // Soundbox Chorus / Mod
        {
            owmbType = PerformanceEffectType::Chorus;
            proto = PerformanceRackDSP::createEffect(owmbType);
            if (proto)
            {
                const float rate = juce::jlimit(0.05f, 10.0f, static_cast<float>(s->getDoubleAttribute("RATE", 0.8)));
                const float depth = juce::jlimit(0.1f, 10.0f, static_cast<float>(s->getDoubleAttribute("DEPTH", 2.5)));
                proto->setParameter("rate", rate);
                proto->setParameter("depth", depth);
                proto->setParameter("mix", wetDry);
            }
        }

        if (!proto)
            continue;

        RackEffectState res;
        res.instanceId = idPrefix + "_" + juce::String(++slotCounter);
        res.effectType = static_cast<int>(owmbType);
        res.enabled = true;
        res.wetDry = wetDry;
        for (const auto& p : proto->getParameterInfos())
            res.parameters.push_back(proto->getParameter(p.id));
        outState.presetRackEffects.push_back(std::move(res));
        outState.hasPresetRackEffects = true;
    }
}

float readF32LE(const uint8_t* data, size_t offset)
{
    uint32_t bits = readU32LE(data, offset);
    float v = 0.0f;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

int parsePresetIndexFromFile(const juce::File& f)
{
    const juce::String stem = f.getFileNameWithoutExtension();
    if (stem.startsWithIgnoreCase("p"))
    {
        const juce::String num = stem.substring(1);
        if (num.isNotEmpty() && num.containsOnly("0123456789"))
            return num.getIntValue();
    }
    return -1;
}

juce::StringArray collectSortedSbsetFiles(const juce::File& packRoot)
{
    juce::File presetsDir = packRoot.getChildFile("_presets");
    if (!presetsDir.isDirectory())
        return {};

    juce::Array<juce::File> found;
    presetsDir.findChildFiles(found, juce::File::findFiles, false, "*.sbset");
    std::vector<juce::File> filtered;
    for (const auto& f : found)
    {
        if (!f.getFileName().startsWith("._"))
            filtered.push_back(f);
    }

    std::sort(filtered.begin(), filtered.end(), [](const juce::File& a, const juce::File& b) {
        const int ia = parsePresetIndexFromFile(a);
        const int ib = parsePresetIndexFromFile(b);
        if (ia >= 0 && ib >= 0 && ia != ib)
            return ia < ib;
        return a.getFileName().compareNatural(b.getFileName()) < 0;
    });

    juce::StringArray result;
    for (const auto& f : filtered)
        result.add(f.getFullPathName());
    return result;
}

struct SoundboxPackAmx
{
    juce::String name;
    juce::String author;
    juce::String coverFilePath;
    bool locked { false };
    juce::StringArray presetNames;
    juce::StringArray soundNames;
    std::vector<juce::String> groupOrder;
    std::map<juce::String, std::vector<SampleMapZoneState>> zonesByGroup;
};

juce::File resolvePackSampleFile(const juce::File& packRoot,
                                 int soundIndex,
                                 const juce::String& originalName,
                                 const std::map<juce::String, juce::File>& audioByLowerName)
{
    if (soundIndex >= 0)
    {
        const juce::File samplesDir = packRoot.getChildFile("_samples");
        const juce::String stem = "s" + juce::String(soundIndex);
        static const char* kExts[] = { ".flac", ".wav", ".aif", ".aiff", ".ogg", ".mp3", ".m4a", ".caf", "" };
        for (const char* ext : kExts)
        {
            const juce::File candidate = samplesDir.getChildFile(stem + ext);
            if (candidate.existsAsFile())
            {
                if (ext[0] == '\0')
                {
                    const juce::String detected = detectAudioExtensionFromMagic(candidate);
                    if (detected.isNotEmpty())
                    {
                        const juce::File renamed = samplesDir.getChildFile(stem + detected);
                        if (!renamed.existsAsFile() && candidate.moveFileTo(renamed))
                            return renamed;
                    }
                }
                return candidate;
            }
        }
    }

    if (originalName.isNotEmpty())
    {
        auto it = audioByLowerName.find(originalName.toLowerCase());
        if (it != audioByLowerName.end())
            return it->second;
    }

    return {};
}

bool parsePackAmx(const juce::File& amxFile,
                  const juce::File& packRoot,
                  SoundboxPackAmx& outPack,
                  juce::String& outError)
{
    if (!amxFile.existsAsFile())
    {
        outError = "pack.amx not found.";
        return false;
    }

    auto xml = juce::XmlDocument::parse(amxFile);
    if (!xml || !xml->hasTagName("Audiomodern.Soundbox_Pack"))
    {
        outError = "pack.amx is unreadable or invalid.";
        return false;
    }

    outPack = SoundboxPackAmx{};
    outPack.name = xml->getStringAttribute("name").trim();
    outPack.author = xml->getStringAttribute("author").trim();

    const juce::String lockedStr = xml->getStringAttribute("locked").trim();
    if (lockedStr == "1" || lockedStr.equalsIgnoreCase("true"))
    {
        outPack.locked = true;
        outError = "This Soundbox pack is locked/encrypted and cannot be imported.";
        return false;
    }

    const juce::String coverName = xml->getStringAttribute("cover").trim();
    if (coverName.isNotEmpty())
    {
        const juce::File coverFile = packRoot.getChildFile(coverName);
        if (coverFile.existsAsFile())
            outPack.coverFilePath = coverFile.getFullPathName();
    }

    if (auto* presetsEl = xml->getChildByName("Presets"))
    {
        for (auto* p = presetsEl->getFirstChildElement(); p != nullptr; p = p->getNextElement())
        {
            if (p->hasTagName("P"))
                outPack.presetNames.add(p->getStringAttribute("name").trim());
        }
    }

    if (auto* soundsEl = xml->getChildByName("Sounds"))
    {
        for (auto* s = soundsEl->getFirstChildElement(); s != nullptr; s = s->getNextElement())
        {
            if (s->hasTagName("S"))
                outPack.soundNames.add(s->getAllSubText().trim());
        }
    }

    std::vector<juce::File> audioFiles;
    std::map<juce::String, juce::File> audioByLowerName;
    indexAudioFiles(packRoot, audioFiles, audioByLowerName);

    if (auto* groupsEl = xml->getChildByName("Groups"))
    {
        for (auto* g = groupsEl->getFirstChildElement(); g != nullptr; g = g->getNextElement())
        {
            if (!g->hasTagName("Audiomodern.Soundbox_Group"))
                continue;

            const juce::String groupName = g->getStringAttribute("name");
            std::vector<SampleMapZoneState> groupZones;

            for (auto* s = g->getFirstChildElement(); s != nullptr; s = s->getNextElement())
            {
                if (!s->hasTagName("S"))
                    continue;

                const int soundIdx = s->getIntAttribute("f0", -1);
                const juce::String origName = (soundIdx >= 0 && soundIdx < outPack.soundNames.size())
                                                  ? outPack.soundNames[soundIdx]
                                                  : juce::String();
                const juce::File resolved = resolvePackSampleFile(packRoot, soundIdx, origName, audioByLowerName);
                if (!resolved.existsAsFile())
                    continue;

                SampleMapZoneState z;
                z.filePath = resolved.getFullPathName();
                z.sampleName = origName.isNotEmpty() ? origName : resolved.getFileName();
                z.keyLow = 0;
                z.keyHigh = 127;
                z.velLow = 0;
                z.velHigh = 127;
                z.rootNote = 60;
                z.roundRobinIndex = juce::jmax(1, s->getIntAttribute("rrLayer", 0) + 1);

                const juce::String b64Text = s->getAllSubText().trim();
                juce::MemoryBlock mb;
                if (b64Text.isNotEmpty() && mb.fromBase64Encoding(b64Text) && mb.getSize() >= 46)
                {
                    const auto* d = static_cast<const uint8_t*>(mb.getData());
                    const size_t sz = mb.getSize();

                    const uint32_t root = readU32LE(d, 0x04);
                    if (root <= 127)
                        z.rootNote = static_cast<int>(root);

                    const float sStart = readF32LE(d, 0x0A);
                    const float sEnd   = readF32LE(d, 0x0E);
                    const float lStart = readF32LE(d, 0x12);
                    const float lEnd   = readF32LE(d, 0x16);

                    if (std::isfinite(sStart) && std::isfinite(sEnd) && sStart >= 0.0f && sEnd > sStart && sEnd <= 1.0f)
                    {
                        z.sampleStartRatio = sStart;
                        z.sampleEndRatio = sEnd;
                    }
                    if (std::isfinite(lStart) && std::isfinite(lEnd) && lStart >= 0.0f && lEnd > lStart && lEnd <= 1.0f)
                    {
                        z.loopInRatio = lStart;
                        z.loopOutRatio = lEnd;
                        if (lStart > 0.0f || lEnd < 1.0f)
                            z.loopMarkersSet = true;
                    }

                    const uint32_t klo = readU32LE(d, 0x26);
                    const uint32_t khi = readU32LE(d, 0x2A);
                    if (klo <= 127 && khi <= 127 && klo <= khi)
                    {
                        z.keyLow = static_cast<int>(klo);
                        z.keyHigh = static_cast<int>(khi);
                    }

                    if (sz > 0x46 && d[0x46] > 0 && d[0x46] <= 127)
                        z.velHigh = static_cast<int>(d[0x46]);

                    if (sz > 0x56 && (d[0x4D] != 0 || d[0x56] != 0))
                    {
                        z.isLooping = true;
                        z.loopMarkersSet = true;
                    }
                }
                else
                {
                    const int inferred = inferRootNoteFromFileName(resolved);
                    if (inferred >= 0)
                        z.rootNote = inferred;
                }

                groupZones.push_back(std::move(z));
            }

            if (!groupZones.empty())
            {
                if (outPack.zonesByGroup.find(groupName) == outPack.zonesByGroup.end())
                    outPack.groupOrder.push_back(groupName);
                outPack.zonesByGroup[groupName] = std::move(groupZones);
            }
        }
    }

    return !outPack.zonesByGroup.empty();
}

juce::File findPackAmx(const juce::File& presetFile, const juce::File& searchRoot)
{
    const juce::File candidates[] = {
        searchRoot.getChildFile("pack.amx"),
        presetFile.getParentDirectory().getChildFile("pack.amx"),
        presetFile.getParentDirectory().getParentDirectory().getChildFile("pack.amx")
    };
    for (const auto& c : candidates)
        if (c.existsAsFile())
            return c;
    return {};
}

bool parseSbsetPresetXml(const juce::XmlElement& xml,
                         const juce::File& presetFile,
                         const juce::File& searchRoot,
                         SampleMapState& outState,
                         juce::String& outError)
{
    const juce::File amxFile = findPackAmx(presetFile, searchRoot);
    if (!amxFile.existsAsFile())
    {
        outError = "Soundbox preset (.sbset) requires pack.amx in the parent pack folder.";
        return false;
    }

    const juce::File packRoot = amxFile.getParentDirectory();
    SoundboxPackAmx pack;
    if (!parsePackAmx(amxFile, packRoot, pack, outError))
        return false;

    SampleMapState parsed;
    parsed.pitchTrackingEnabled = true;

    const int presetIdx = parsePresetIndexFromFile(presetFile);
    if (presetIdx >= 0 && presetIdx < pack.presetNames.size() && pack.presetNames[presetIdx].isNotEmpty())
        parsed.instrument.instrumentName = pack.presetNames[presetIdx];
    else if (pack.name.isNotEmpty())
        parsed.instrument.instrumentName = pack.name + " - " + presetFile.getFileNameWithoutExtension();
    else
        parsed.instrument.instrumentName = presetFile.getFileNameWithoutExtension();

    if (pack.coverFilePath.isNotEmpty())
        parsed.instrument.backgroundImagePath = pack.coverFilePath;

    const juce::StringArray sbsets = collectSortedSbsetFiles(packRoot);
    if (sbsets.size() > 1)
    {
        parsed.instrument.bundledPresetPaths = sbsets;
        const int foundIdx = sbsets.indexOf(presetFile.getFullPathName());
        parsed.instrument.activeBundledPresetIndex = (foundIdx >= 0) ? foundIdx : 0;
    }

    float masterVol = 1.0f;
    const juce::XmlElement* masterEl = xml.getChildByName("Master");
    if (masterEl != nullptr)
        masterVol = juce::jlimit(0.0f, 2.0f, static_cast<float>(masterEl->getDoubleAttribute("volume", 1.0)));

    const juce::XmlElement* layersEl = xml.getChildByName("Layers");
    int layerIdx = 0;
    for (const char* attr : { "g0", "g1", "g2", "g3" })
    {
        const juce::String gName = xml.getStringAttribute(attr);
        const juce::XmlElement* layerEl = (layersEl != nullptr && layerIdx < layersEl->getNumChildElements())
                                              ? layersEl->getChildElement(layerIdx)
                                              : nullptr;
        ++layerIdx;

        if (gName.isEmpty())
            continue;

        // Decode per-layer enable, volume (state[7..10] f32), and transpose (settings[5..8] i32 semitones)
        bool layerEnabled = true;
        float layerVol = 1.0f;
        int transposeSemitones = 0;
        if (layerEl != nullptr && layerEl->hasTagName("L"))
        {
            juce::MemoryBlock stateMb;
            const juce::String stateB64 = layerEl->getStringAttribute("state").trim();
            if (stateB64.isNotEmpty() && stateMb.fromBase64Encoding(stateB64) && stateMb.getSize() >= 11)
            {
                const auto* sd = static_cast<const uint8_t*>(stateMb.getData());
                layerEnabled = (sd[0] != 0);
                const float v = readF32LE(sd, 7);
                if (std::isfinite(v) && v >= 0.0f && v <= 2.0f)
                    layerVol = v;
            }

            juce::MemoryBlock settingsMb;
            const juce::String settingsB64 = layerEl->getStringAttribute("settings").trim();
            if (settingsB64.isNotEmpty() && settingsMb.fromBase64Encoding(settingsB64) && settingsMb.getSize() >= 9)
            {
                const auto* td = static_cast<const uint8_t*>(settingsMb.getData());
                const int semi = readI32LE(td, 5);
                if (semi >= -36 && semi <= 36)
                    transposeSemitones = semi;
            }

            if (layerEnabled)
                appendSbsetEffectsToRack(layerEl->getChildByName("Effects"), parsed, "sb_l" + juce::String(layerIdx));
        }

        if (!layerEnabled)
            continue;

        auto it = pack.zonesByGroup.find(gName);
        if (it != pack.zonesByGroup.end())
        {
            const float combinedGain = layerVol * masterVol;
            const float gainDb = (combinedGain <= 0.0001f)
                                     ? -48.0f
                                     : juce::jlimit(-48.0f, 12.0f, juce::Decibels::gainToDecibels(combinedGain, -48.0f));
            for (const auto& baseZone : it->second)
            {
                SampleMapZoneState z = baseZone;
                z.gainDb = juce::jlimit(-48.0f, 12.0f, z.gainDb + gainDb);
                z.rootNote = juce::jlimit(0, 127, z.rootNote - transposeSemitones);
                parsed.zones.push_back(std::move(z));
            }
        }
    }

    if (masterEl != nullptr)
        appendSbsetEffectsToRack(masterEl->getChildByName("Effects"), parsed, "sb_master");

    // Fallback: if preset references no valid groups, expose all pack groups
    if (parsed.zones.empty())
    {
        for (const auto& gName : pack.groupOrder)
        {
            for (const auto& z : pack.zonesByGroup[gName])
                parsed.zones.push_back(z);
        }
    }

    if (parsed.zones.empty())
    {
        outError = "No readable audio zones found for Soundbox preset.";
        return false;
    }

    outState = std::move(parsed);
    return true;
}

int parseNoteNameToMidi(const juce::String& text)
{
    const juce::String s = text.trim();
    if (s.isEmpty())
        return -1;

    // Plain integer MIDI note number
    if (s.containsOnly("-0123456789"))
    {
        const int n = s.getIntValue();
        return (n >= 0 && n <= 127) ? n : -1;
    }

    // Scientific pitch notation e.g. C3, F#4, Bb2
    const juce::String upper = s.toUpperCase();
    int pitchClass = -1;
    int pos = 0;

    if (upper.length() >= 2)
    {
        const juce::String two = upper.substring(0, 2);
        if      (two == "C#" || two == "DB") { pitchClass = 1;  pos = 2; }
        else if (two == "D#" || two == "EB") { pitchClass = 3;  pos = 2; }
        else if (two == "F#" || two == "GB") { pitchClass = 6;  pos = 2; }
        else if (two == "G#" || two == "AB") { pitchClass = 8;  pos = 2; }
        else if (two == "A#" || two == "BB") { pitchClass = 10; pos = 2; }
    }
    if (pitchClass < 0)
    {
        const juce::juce_wchar c = upper[0];
        switch (c)
        {
            case 'C': pitchClass = 0;  pos = 1; break;
            case 'D': pitchClass = 2;  pos = 1; break;
            case 'E': pitchClass = 4;  pos = 1; break;
            case 'F': pitchClass = 5;  pos = 1; break;
            case 'G': pitchClass = 7;  pos = 1; break;
            case 'A': pitchClass = 9;  pos = 1; break;
            case 'B': pitchClass = 11; pos = 1; break;
            default: break;
        }
    }
    if (pitchClass < 0 || pos >= upper.length())
        return -1;

    const juce::String octStr = upper.substring(pos).trim();
    if (!octStr.containsOnly("-0123456789"))
        return -1;

    const int octave = octStr.getIntValue();
    const int midi = (octave + 2) * 12 + pitchClass; // C3 = 60
    return (midi >= 0 && midi <= 127) ? midi : -1;
}

int inferRootNoteFromFileName(const juce::File& f)
{
    const juce::String stem = f.getFileNameWithoutExtension();
    juce::StringArray tokens;
    tokens.addTokens(stem, " _-().[]", "");
    for (int i = tokens.size() - 1; i >= 0; --i)
    {
        const juce::String tok = tokens[i].trim();
        if (tok.isEmpty() || tok.length() > 4)
            continue;
        // Skip plain numbers unless plausible note token with letter
        if (tok.containsOnly("0123456789"))
            continue;
        const int midi = parseNoteNameToMidi(tok);
        if (midi >= 12 && midi <= 115)
            return midi;
    }
    return -1;
}

juce::File resolveSampleFile(const juce::String& rawPath,
                             const juce::File& baseDir,
                             const juce::File& searchRoot,
                             const std::map<juce::String, juce::File>& audioByLowerName)
{
    if (rawPath.trim().isEmpty())
        return {};

    juce::String normalized = rawPath.trim().replaceCharacter('\\', '/');
    juce::File direct(normalized);
    if (direct.existsAsFile() && isAudioExtension(direct))
        return direct;

    if (baseDir.isDirectory())
    {
        juce::File rel = baseDir.getChildFile(normalized);
        if (rel.existsAsFile() && isAudioExtension(rel))
            return rel;
    }

    if (searchRoot.isDirectory())
    {
        juce::File relRoot = searchRoot.getChildFile(normalized);
        if (relRoot.existsAsFile() && isAudioExtension(relRoot))
            return relRoot;
    }

    // Fallback: match by basename anywhere inside the extracted pack
    const juce::String baseName = juce::File(normalized).getFileName().toLowerCase();
    auto it = audioByLowerName.find(baseName);
    if (it != audioByLowerName.end())
        return it->second;

    return {};
}

void indexAudioFiles(const juce::File& rootDir,
                     std::vector<juce::File>& outAudioFiles,
                     std::map<juce::String, juce::File>& outByLowerName)
{
    outAudioFiles.clear();
    outByLowerName.clear();
    if (!rootDir.isDirectory())
        return;

    juce::Array<juce::File> found;
    rootDir.findChildFiles(found, juce::File::findFiles, true,
                           "*.wav;*.aif;*.aiff;*.aifc;*.flac;*.ogg;*.mp3;*.m4a;*.caf");
    for (const auto& f : found)
    {
        // Ignore macOS resource forks
        if (f.getFileName().startsWith("._") || f.getFullPathName().contains("__MACOSX"))
            continue;
        outAudioFiles.push_back(f);
        const juce::String key = f.getFileName().toLowerCase();
        if (outByLowerName.find(key) == outByLowerName.end())
            outByLowerName[key] = f;
    }

    std::sort(outAudioFiles.begin(), outAudioFiles.end(),
              [](const juce::File& a, const juce::File& b) {
                  return a.getFullPathName().compareNatural(b.getFullPathName()) < 0;
              });
}

bool getVarInt(const juce::DynamicObject* obj, std::initializer_list<const char*> keys, int& outVal)
{
    for (const char* k : keys)
    {
        if (obj->hasProperty(k))
        {
            const auto& v = obj->getProperty(k);
            if (v.isInt() || v.isInt64() || v.isDouble())
            {
                outVal = static_cast<int>(std::round(static_cast<double>(v)));
                return true;
            }
            if (v.isString())
            {
                const int midi = parseNoteNameToMidi(v.toString());
                if (midi >= 0)
                {
                    outVal = midi;
                    return true;
                }
            }
        }
    }
    return false;
}

bool getVarFloat(const juce::DynamicObject* obj, std::initializer_list<const char*> keys, float& outVal)
{
    for (const char* k : keys)
    {
        if (obj->hasProperty(k))
        {
            const auto& v = obj->getProperty(k);
            if (v.isInt() || v.isInt64() || v.isDouble())
            {
                outVal = static_cast<float>(static_cast<double>(v));
                return true;
            }
            if (v.isString())
            {
                outVal = v.toString().getFloatValue();
                return true;
            }
        }
    }
    return false;
}

juce::String getVarString(const juce::DynamicObject* obj, std::initializer_list<const char*> keys)
{
    for (const char* k : keys)
    {
        if (obj->hasProperty(k))
        {
            const juce::String s = obj->getProperty(k).toString().trim();
            if (s.isNotEmpty())
                return s;
        }
    }
    return {};
}

void tryReadZoneFromJsonObject(const juce::DynamicObject* obj,
                               const juce::File& baseDir,
                               const juce::File& searchRoot,
                               const std::map<juce::String, juce::File>& audioByLowerName,
                               SampleMapState& outState,
                               int inheritedKeyLow,
                               int inheritedKeyHigh,
                               int inheritedVelLow,
                               int inheritedVelHigh,
                               int inheritedRoot)
{
    if (!obj)
        return;

    int keyLow = inheritedKeyLow;
    int keyHigh = inheritedKeyHigh;
    int velLow = inheritedVelLow;
    int velHigh = inheritedVelHigh;
    int rootNote = inheritedRoot;

    getVarInt(obj, { "keyLow", "loKey", "lowKey", "minKey", "noteLow", "loNote", "key_low", "low_key" }, keyLow);
    getVarInt(obj, { "keyHigh", "hiKey", "highKey", "maxKey", "noteHigh", "hiNote", "key_high", "high_key" }, keyHigh);
    getVarInt(obj, { "velLow", "loVel", "lowVel", "minVel", "vel_low", "low_vel" }, velLow);
    getVarInt(obj, { "velHigh", "hiVel", "highVel", "maxVel", "vel_high", "high_vel" }, velHigh);
    getVarInt(obj, { "rootNote", "rootKey", "root", "pitchKeyCenter", "keyCenter", "root_note", "root_key" }, rootNote);

    const juce::String samplePath = getVarString(
        obj, { "sample", "file", "filePath", "path", "audioFile", "filename", "fileName", "wav", "src" });
    if (samplePath.isNotEmpty())
    {
        const juce::File resolved = resolveSampleFile(samplePath, baseDir, searchRoot, audioByLowerName);
        if (resolved.existsAsFile())
        {
            SampleMapZoneState z;
            z.filePath = resolved.getFullPathName();
            z.sampleName = resolved.getFileName();
            z.keyLow = juce::jlimit(0, 127, keyLow);
            z.keyHigh = juce::jlimit(z.keyLow, 127, keyHigh);
            z.velLow = juce::jlimit(0, 127, velLow);
            z.velHigh = juce::jlimit(z.velLow, 127, velHigh);

            if (rootNote < 0 || rootNote > 127)
            {
                const int inferred = inferRootNoteFromFileName(resolved);
                z.rootNote = (inferred >= 0) ? inferred : ((z.keyLow + z.keyHigh) / 2);
            }
            else
            {
                z.rootNote = juce::jlimit(0, 127, rootNote);
            }

            float fVal = 0.0f;
            if (getVarFloat(obj, { "volume", "gain", "gainDb", "level" }, fVal))
            {
                // Interpret values <= 0 or > 2 as dB; otherwise linear gain
                if (fVal <= 0.0f && fVal >= -60.0f)
                    z.gainDb = juce::jlimit(-48.0f, 12.0f, fVal);
                else if (fVal > 0.0f && fVal <= 2.0f)
                    z.gainDb = juce::jlimit(-48.0f, 12.0f, juce::Decibels::gainToDecibels(fVal, -48.0f));
                else
                    z.gainDb = juce::jlimit(-48.0f, 12.0f, fVal);
            }
            if (getVarFloat(obj, { "fineTune", "tune", "cents", "detune" }, fVal))
                z.fineTuneCents = juce::jlimit(-100.0f, 100.0f, fVal);
            if (getVarFloat(obj, { "attack", "attackMs" }, fVal))
                z.attackMs = juce::jlimit(1.0f, 5000.0f, (fVal <= 5.0f ? fVal * 1000.0f : fVal));
            if (getVarFloat(obj, { "decay", "decayMs" }, fVal))
                z.decayMs = juce::jlimit(1.0f, 10000.0f, (fVal <= 10.0f ? fVal * 1000.0f : fVal));
            if (getVarFloat(obj, { "sustain", "sustainLevel" }, fVal))
                z.sustainLevel = juce::jlimit(0.0f, 1.0f, fVal);
            if (getVarFloat(obj, { "release", "releaseMs" }, fVal))
                z.releaseMs = juce::jlimit(5.0f, 10000.0f, (fVal <= 10.0f ? fVal * 1000.0f : fVal));

            outState.zones.push_back(std::move(z));
            return;
        }
    }

    // Recurse into child containers (layers / groups / sounds / samples / zones / regions)
    static const char* kContainerKeys[] = {
        "layers", "layer", "groups", "group", "sounds", "sound",
        "samples", "zones", "regions", "instruments", "children"
    };
    for (const char* ck : kContainerKeys)
    {
        if (!obj->hasProperty(ck))
            continue;
        const auto& child = obj->getProperty(ck);
        if (child.isArray())
        {
            for (const auto& elem : *child.getArray())
            {
                if (auto* childObj = elem.getDynamicObject())
                    tryReadZoneFromJsonObject(childObj, baseDir, searchRoot, audioByLowerName,
                                              outState, keyLow, keyHigh, velLow, velHigh, rootNote);
            }
        }
        else if (auto* childObj = child.getDynamicObject())
        {
            tryReadZoneFromJsonObject(childObj, baseDir, searchRoot, audioByLowerName,
                                      outState, keyLow, keyHigh, velLow, velHigh, rootNote);
        }
    }
}

void tryReadZoneFromXml(const juce::XmlElement& el,
                        const juce::File& baseDir,
                        const juce::File& searchRoot,
                        const std::map<juce::String, juce::File>& audioByLowerName,
                        SampleMapState& outState,
                        int inheritedKeyLow,
                        int inheritedKeyHigh,
                        int inheritedVelLow,
                        int inheritedVelHigh,
                        int inheritedRoot)
{
    int keyLow = inheritedKeyLow;
    int keyHigh = inheritedKeyHigh;
    int velLow = inheritedVelLow;
    int velHigh = inheritedVelHigh;
    int rootNote = inheritedRoot;

    auto readIntAttr = [&](std::initializer_list<const char*> names, int& target) {
        for (const char* n : names)
        {
            if (el.hasAttribute(n))
            {
                const int v = parseNoteNameToMidi(el.getStringAttribute(n));
                if (v >= 0) { target = v; return; }
            }
        }
    };

    readIntAttr({ "keyLow", "loKey", "lowKey", "minKey", "noteLow" }, keyLow);
    readIntAttr({ "keyHigh", "hiKey", "highKey", "maxKey", "noteHigh" }, keyHigh);
    readIntAttr({ "velLow", "loVel", "lowVel", "minVel" }, velLow);
    readIntAttr({ "velHigh", "hiVel", "highVel", "maxVel" }, velHigh);
    readIntAttr({ "rootNote", "rootKey", "root", "pitchKeyCenter", "keyCenter" }, rootNote);

    juce::String samplePath;
    for (const char* attr : { "sample", "file", "filePath", "path", "audioFile", "filename", "src" })
    {
        if (el.hasAttribute(attr))
        {
            samplePath = el.getStringAttribute(attr).trim();
            if (samplePath.isNotEmpty())
                break;
        }
    }

    if (samplePath.isNotEmpty())
    {
        const juce::File resolved = resolveSampleFile(samplePath, baseDir, searchRoot, audioByLowerName);
        if (resolved.existsAsFile())
        {
            SampleMapZoneState z;
            z.filePath = resolved.getFullPathName();
            z.sampleName = resolved.getFileName();
            z.keyLow = juce::jlimit(0, 127, keyLow);
            z.keyHigh = juce::jlimit(z.keyLow, 127, keyHigh);
            z.velLow = juce::jlimit(0, 127, velLow);
            z.velHigh = juce::jlimit(z.velLow, 127, velHigh);

            if (rootNote < 0 || rootNote > 127)
            {
                const int inferred = inferRootNoteFromFileName(resolved);
                z.rootNote = (inferred >= 0) ? inferred : ((z.keyLow + z.keyHigh) / 2);
            }
            else
            {
                z.rootNote = juce::jlimit(0, 127, rootNote);
            }

            if (el.hasAttribute("gainDb"))
                z.gainDb = juce::jlimit(-48.0f, 12.0f, static_cast<float>(el.getDoubleAttribute("gainDb", 0.0)));
            else if (el.hasAttribute("volume"))
            {
                const float vol = static_cast<float>(el.getDoubleAttribute("volume", 1.0));
                z.gainDb = (vol <= 0.0f) ? -48.0f : juce::jlimit(-48.0f, 12.0f, juce::Decibels::gainToDecibels(vol, -48.0f));
            }
            outState.zones.push_back(std::move(z));
        }
    }

    for (auto* child = el.getFirstChildElement(); child != nullptr; child = child->getNextElement())
    {
        tryReadZoneFromXml(*child, baseDir, searchRoot, audioByLowerName,
                           outState, keyLow, keyHigh, velLow, velHigh, rootNote);
    }
}

void buildFallbackZonesFromAudioFiles(const std::vector<juce::File>& audioFiles,
                                      SampleMapState& outState)
{
    if (audioFiles.empty())
        return;

    const bool useChromatic = (audioFiles.size() <= 48);
    int inferredCount = 0;
    for (const auto& f : audioFiles)
        if (inferRootNoteFromFileName(f) >= 0)
            ++inferredCount;

    const bool useInferredRoots = (inferredCount >= static_cast<int>(audioFiles.size()) / 2 && audioFiles.size() > 1);
    const int baseNote = 36; // C1

    for (size_t i = 0; i < audioFiles.size(); ++i)
    {
        const auto& f = audioFiles[i];
        SampleMapZoneState z;
        z.filePath = f.getFullPathName();
        z.sampleName = f.getFileName();

        if (audioFiles.size() == 1)
        {
            z.keyLow = 0;
            z.keyHigh = 127;
            z.rootNote = (inferRootNoteFromFileName(f) >= 0) ? inferRootNoteFromFileName(f) : 60;
        }
        else if (useInferredRoots)
        {
            const int r = inferRootNoteFromFileName(f);
            z.rootNote = (r >= 0) ? r : juce::jlimit(0, 127, baseNote + static_cast<int>(i));
            z.keyLow = z.rootNote;
            z.keyHigh = z.rootNote;
        }
        else if (useChromatic)
        {
            const int note = juce::jlimit(0, 127, baseNote + static_cast<int>(i));
            z.rootNote = note;
            z.keyLow = note;
            z.keyHigh = note;
        }
        else
        {
            const int note = juce::jlimit(0, 127, static_cast<int>(i % 128));
            z.rootNote = note;
            z.keyLow = note;
            z.keyHigh = note;
        }

        outState.zones.push_back(std::move(z));
    }
}

} // namespace

bool SoundboxFormat::isSoundboxFile(const juce::File& file)
{
    return file.hasFileExtension("sbpack;sbp;sbset");
}

bool SoundboxFormat::isUnencryptedZipArchive(const juce::File& file)
{
    if (!file.existsAsFile() || file.getSize() < 4)
        return false;

    juce::FileInputStream in(file);
    if (!in.openedOk())
        return false;

    uint8_t sig[4] = {};
    if (in.read(sig, 4) != 4)
        return false;

    return sig[0] == 0x50 && sig[1] == 0x4B && sig[2] == 0x03 && sig[3] == 0x04;
}

bool SoundboxFormat::parsePresetFile(const juce::File& presetFile,
                                     const juce::File& sampleSearchRoot,
                                     SampleMapState& outState,
                                     juce::String& outError)
{
    if (!presetFile.existsAsFile())
    {
        outError = "Soundbox preset file does not exist.";
        return false;
    }

    const juce::File searchRoot = sampleSearchRoot.isDirectory() ? sampleSearchRoot : presetFile.getParentDirectory();
    std::vector<juce::File> audioFiles;
    std::map<juce::String, juce::File> audioByLowerName;
    indexAudioFiles(searchRoot, audioFiles, audioByLowerName);

    SampleMapState parsed;
    parsed.instrument.instrumentName = presetFile.getFileNameWithoutExtension();
    parsed.pitchTrackingEnabled = true;

    const juce::String rawText = presetFile.loadFileAsString().trim();
    if (rawText.startsWithChar('{') || rawText.startsWithChar('['))
    {
        const juce::var json = juce::JSON::parse(rawText);
        if (auto* rootObj = json.getDynamicObject())
        {
            const juce::String nm = getVarString(rootObj, { "name", "presetName", "title", "instrumentName" });
            if (nm.isNotEmpty())
                parsed.instrument.instrumentName = nm;

            tryReadZoneFromJsonObject(rootObj, presetFile.getParentDirectory(), searchRoot,
                                      audioByLowerName, parsed, 0, 127, 0, 127, -1);
        }
        else if (json.isArray())
        {
            for (const auto& elem : *json.getArray())
            {
                if (auto* childObj = elem.getDynamicObject())
                    tryReadZoneFromJsonObject(childObj, presetFile.getParentDirectory(), searchRoot,
                                              audioByLowerName, parsed, 0, 127, 0, 127, -1);
            }
        }
    }
    else if (rawText.startsWithChar('<'))
    {
        if (auto xml = juce::XmlDocument::parse(rawText))
        {
            if (xml->hasTagName("Audiomodern.Soundbox_Preset"))
            {
                return parseSbsetPresetXml(*xml, presetFile, searchRoot, outState, outError);
            }
            if (xml->hasTagName("Audiomodern.Soundbox_Pack"))
            {
                SoundboxPackAmx pack;
                if (!parsePackAmx(presetFile, presetFile.getParentDirectory(), pack, outError))
                    return false;
                SampleMapState packState;
                packState.instrument.instrumentName = pack.name.isNotEmpty() ? pack.name : presetFile.getFileNameWithoutExtension();
                if (pack.coverFilePath.isNotEmpty())
                    packState.instrument.backgroundImagePath = pack.coverFilePath;
                packState.pitchTrackingEnabled = true;
                for (const auto& gName : pack.groupOrder)
                    for (const auto& z : pack.zonesByGroup[gName])
                        packState.zones.push_back(z);
                if (!packState.zones.empty())
                {
                    outState = std::move(packState);
                    return true;
                }
            }
            if (xml->hasAttribute("name"))
                parsed.instrument.instrumentName = xml->getStringAttribute("name");
            tryReadZoneFromXml(*xml, presetFile.getParentDirectory(), searchRoot,
                               audioByLowerName, parsed, 0, 127, 0, 127, -1);
        }
    }

    if (parsed.zones.empty())
    {
        outError = "Soundbox preset appears to be encrypted, binary, or references no readable audio samples.";
        return false;
    }

    outState = std::move(parsed);
    return true;
}

bool SoundboxFormat::parseFile(const juce::File& file,
                               SampleMapState& outState,
                               juce::String& outError)
{
    if (!file.existsAsFile())
    {
        outError = "Soundbox file does not exist.";
        return false;
    }

    // Standalone .sbp / .sbset preset file
    if ((file.hasFileExtension("sbp") || file.hasFileExtension("sbset")) && !isUnencryptedZipArchive(file))
    {
        return parsePresetFile(file, file.getParentDirectory(), outState, outError);
    }

    // .sbpack (or ZIP-based .sbp) must be a valid unencrypted ZIP archive
    if (!isUnencryptedZipArchive(file))
    {
        outError = "This Soundbox pack appears to be encrypted or uses an unsupported proprietary binary format. Only unencrypted user-created packs are supported.";
        return false;
    }

    juce::ZipFile zip(file);
    if (zip.getNumEntries() <= 0)
    {
        outError = "Soundbox pack archive is empty or unreadable (it may be encrypted).";
        return false;
    }

    const juce::String safeStem = juce::File::createLegalFileName(file.getFileNameWithoutExtension());
    juce::File extractDir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                                .getChildFile("OpenWav")
                                .getChildFile("ImportedMaps")
                                .getChildFile("Soundbox_" + (safeStem.isNotEmpty() ? safeStem : "Pack"));
    extractDir.deleteRecursively();
    extractDir.createDirectory();

    const auto uncompressResult = zip.uncompressTo(extractDir, true);
    if (uncompressResult.failed())
    {
        outError = "Failed to extract Soundbox pack (it may be encrypted or password-protected): "
                   + uncompressResult.getErrorMessage();
        return false;
    }

    // Rename extensionless _samples/s* files based on magic bytes (e.g. fLaC -> .flac)
    normalizeExtensionlessPackSamples(extractDir);

    // 1. Native Audiomodern Soundbox pack (pack.amx + _presets/*.sbset + _samples/s*)
    const juce::File amxFile = extractDir.getChildFile("pack.amx");
    if (amxFile.existsAsFile())
    {
        const juce::StringArray sbsets = collectSortedSbsetFiles(extractDir);
        for (const auto& sbsetPath : sbsets)
        {
            juce::String pErr;
            SampleMapState parsed;
            if (parsePresetFile(juce::File(sbsetPath), extractDir, parsed, pErr))
            {
                outState = std::move(parsed);
                return true;
            }
        }

        // No readable .sbset presets: fall back to loading all groups from pack.amx
        SoundboxPackAmx pack;
        juce::String amxErr;
        if (parsePackAmx(amxFile, extractDir, pack, amxErr))
        {
            SampleMapState parsed;
            parsed.instrument.instrumentName = pack.name.isNotEmpty() ? pack.name : file.getFileNameWithoutExtension();
            if (pack.coverFilePath.isNotEmpty())
                parsed.instrument.backgroundImagePath = pack.coverFilePath;
            parsed.pitchTrackingEnabled = true;
            for (const auto& gName : pack.groupOrder)
                for (const auto& z : pack.zonesByGroup[gName])
                    parsed.zones.push_back(z);
            if (!parsed.zones.empty())
            {
                outState = std::move(parsed);
                return true;
            }
        }
        else if (pack.locked)
        {
            outError = amxErr;
            return false;
        }
    }

    // 2. Find preset files inside the extracted pack (.sbp / .sbset / .json / .xml)
    juce::Array<juce::File> presetFiles;
    extractDir.findChildFiles(presetFiles, juce::File::findFiles, true, "*.sbset;*.sbp;*.json;*.xml");
    presetFiles.sort();

    // Filter out macOS resource forks
    juce::StringArray validPresetPaths;
    for (const auto& pf : presetFiles)
    {
        if (pf.getFileName().startsWith("._") || pf.getFullPathName().contains("__MACOSX"))
            continue;
        validPresetPaths.add(pf.getFullPathName());
    }

    // Try parsing the first readable preset metadata file
    for (int i = 0; i < validPresetPaths.size(); ++i)
    {
        juce::File pf(validPresetPaths[i]);
        juce::String pErr;
        SampleMapState parsed;
        if (parsePresetFile(pf, extractDir, parsed, pErr))
        {
            if (validPresetPaths.size() > 1)
            {
                parsed.instrument.bundledPresetPaths = validPresetPaths;
                parsed.instrument.activeBundledPresetIndex = i;
            }
            outState = std::move(parsed);
            return true;
        }
    }

    // Fallback: if pack is unencrypted and contains audio samples, auto-map them
    std::vector<juce::File> audioFiles;
    std::map<juce::String, juce::File> audioByLowerName;
    indexAudioFiles(extractDir, audioFiles, audioByLowerName);
    if (!audioFiles.empty())
    {
        SampleMapState fallback;
        fallback.instrument.instrumentName = file.getFileNameWithoutExtension();
        fallback.pitchTrackingEnabled = true;
        buildFallbackZonesFromAudioFiles(audioFiles, fallback);
        outState = std::move(fallback);
        return true;
    }

    outError = "No readable presets or unencrypted audio samples found in Soundbox pack.";
    return false;
}

bool SoundboxFormat::exportToPack(const SampleMapState& state,
                                  const juce::File& outputSbpackFile,
                                  juce::String& outError)
{
    if (state.zones.empty())
    {
        outError = "No zones to export.";
        return false;
    }

    const juce::String rawName = outputSbpackFile.getFileNameWithoutExtension().trim();
    const juce::String safeName = juce::File::createLegalFileName(rawName.isNotEmpty() ? rawName : "OWMB_Instrument");

    // Stage into a temp directory, then archive with juce::ZipFile::Builder
    auto tempRoot = juce::File::createTempFile("owmb_sbpack_");
    tempRoot.deleteFile();
    if (!tempRoot.createDirectory())
    {
        outError = "Failed to create temporary staging directory.";
        return false;
    }

    struct CleanupTemp { juce::File dir; ~CleanupTemp() { if (dir.isDirectory()) dir.deleteRecursively(); } } cleanup { tempRoot };

    auto samplesDir = tempRoot.getChildFile("_samples");
    auto presetsDir = tempRoot.getChildFile("_presets");
    samplesDir.createDirectory();
    presetsDir.createDirectory();

    juce::ZipFile::Builder zipBuilder;
    std::map<juce::String, int> copiedPathToIndex;
    juce::StringArray soundNames;

    auto packXml = std::make_unique<juce::XmlElement>("Audiomodern.Soundbox_Pack");
    packXml->setAttribute("name", safeName);
    packXml->setAttribute("author", "OWMB");
    packXml->setAttribute("desc", "Exported from OWMB");
    packXml->setAttribute("locked", "0");
    packXml->setAttribute("sfolder", safeName);
    packXml->setAttribute("icon", "");
    packXml->setAttribute("cover", "");
    packXml->setAttribute("c0", "ffc68f00");
    packXml->setAttribute("c1", "ff3a6c46");
    packXml->setAttribute("c2", "ff70cf97");
    packXml->setAttribute("c3", "ff6561fc");
    packXml->setAttribute("c_gradtop", "ff434153");
    packXml->setAttribute("c_gradbtm", "ff0a1710");
    packXml->setAttribute("c_btnback", "ff243931");
    packXml->setAttribute("panel_alpha", "0.3");

    // Copy optional cover artwork if available
    if (state.instrument.backgroundImagePath.isNotEmpty())
    {
        juce::File bgFile(state.instrument.backgroundImagePath);
        if (bgFile.existsAsFile())
        {
            const juce::String coverName = juce::File::createLegalFileName(bgFile.getFileName());
            const juce::File dstCover = tempRoot.getChildFile(coverName);
            if (bgFile.copyFileTo(dstCover))
            {
                zipBuilder.addFile(dstCover, 0, coverName);
                packXml->setAttribute("cover", coverName);
                packXml->setAttribute("icon", coverName);
            }
        }
    }

    auto* presetsEl = packXml->createNewChildElement("Presets");
    auto* pEntry = presetsEl->createNewChildElement("P");
    pEntry->setAttribute("name", safeName);

    auto* groupsEl = packXml->createNewChildElement("Groups");
    auto* groupEl = groupsEl->createNewChildElement("Audiomodern.Soundbox_Group");
    groupEl->setAttribute("gv", "1");
    groupEl->setAttribute("pv", "1.2.1");
    groupEl->setAttribute("rrMode", "0");
    groupEl->setAttribute("name", safeName);

    int maxRrLayers = 1;
    int exportedCount = 0;

    for (const auto& z : state.zones)
    {
        if (z.filePath.isEmpty())
            continue;

        juce::File srcFile(z.filePath);
        if (!srcFile.existsAsFile())
            continue;

        const juce::String absKey = srcFile.getFullPathName().toLowerCase();
        int soundIndex = -1;
        auto it = copiedPathToIndex.find(absKey);
        if (it != copiedPathToIndex.end())
        {
            soundIndex = it->second;
        }
        else
        {
            soundIndex = soundNames.size();
            const juce::String sampleRel = "_samples/s" + juce::String(soundIndex);
            const juce::File dstFile = samplesDir.getChildFile("s" + juce::String(soundIndex));
            if (!srcFile.copyFileTo(dstFile))
                continue;

            copiedPathToIndex[absKey] = soundIndex;
            soundNames.add(z.sampleName.isNotEmpty() ? z.sampleName : srcFile.getFileName());
            zipBuilder.addFile(dstFile, 0, sampleRel);
        }

        const int rrLayer = juce::jmax(0, z.roundRobinIndex - 1);
        maxRrLayers = juce::jmax(maxRrLayers, rrLayer + 1);

        // Encode 87-byte Soundbox sample record using JUCE MemoryBlock Base64
        uint8_t rec[87] = {};
        const uint32_t root = static_cast<uint32_t>(juce::jlimit(0, 127, z.rootNote));
        const uint32_t klo  = static_cast<uint32_t>(juce::jlimit(0, 127, z.keyLow));
        const uint32_t khi  = static_cast<uint32_t>(juce::jlimit(static_cast<int>(klo), 127, z.keyHigh));
        const float sStart  = juce::jlimit(0.0f, 0.9999f, static_cast<float>(z.sampleStartRatio));
        const float sEnd    = juce::jlimit(sStart + 0.0001f, 1.0f, static_cast<float>(z.sampleEndRatio));
        const float lStart  = juce::jlimit(0.0f, 0.9999f, static_cast<float>(z.loopInRatio));
        const float lEnd    = juce::jlimit(lStart + 0.0001f, 1.0f, static_cast<float>(z.loopOutRatio));

        writeU32LE(rec, 0x00, 36);
        writeU32LE(rec, 0x04, root);
        rec[0x08] = 1; // enabled
        rec[0x09] = 0;
        writeF32LE(rec, 0x0A, sStart);
        writeF32LE(rec, 0x0E, sEnd);
        writeF32LE(rec, 0x12, lStart);
        writeF32LE(rec, 0x16, lEnd);
        writeF32LE(rec, 0x1A, 0.0f);
        writeF32LE(rec, 0x1E, 0.0f);
        writeF32LE(rec, 0x22, 0.5f);
        writeU32LE(rec, 0x26, klo);
        writeU32LE(rec, 0x2A, khi);
        writeF32LE(rec, 0x32, 1.0f);
        rec[0x36] = 100;
        rec[0x46] = static_cast<uint8_t>(juce::jlimit(1, 127, z.velHigh));
        rec[0x4B] = state.oneShotEnabled ? 1 : 0;
        rec[0x4D] = z.isLooping ? 1 : 0;
        writeF64LE(rec, 0x4E, 1.0);
        rec[0x56] = z.isLooping ? 1 : 0;

        juce::MemoryBlock recMb(rec, sizeof(rec));
        auto* sEl = groupEl->createNewChildElement("S");
        sEl->setAttribute("f0", soundIndex);
        sEl->setAttribute("bpm0", 120);
        sEl->setAttribute("rrMode", 0);
        sEl->setAttribute("rrLayer", rrLayer);
        sEl->addTextElement(recMb.toBase64Encoding());
        ++exportedCount;
    }

    if (exportedCount == 0)
    {
        outError = "No readable audio sample files were found for the zones in this map.";
        return false;
    }

    groupEl->setAttribute("rrLayers", maxRrLayers);

    auto* soundsEl = packXml->createNewChildElement("Sounds");
    for (const auto& sn : soundNames)
    {
        auto* sEl = soundsEl->createNewChildElement("S");
        sEl->addTextElement(sn);
    }

    // Write pack.amx
    auto amxFile = tempRoot.getChildFile("pack.amx");
    amxFile.replaceWithText(packXml->toString());
    zipBuilder.addFile(amxFile, 9, "pack.amx");

    // Write _presets/p0.sbset
    auto sbsetXml = std::make_unique<juce::XmlElement>("Audiomodern.Soundbox_Preset");
    sbsetXml->setAttribute("v", "1");
    sbsetXml->setAttribute("pv", "1.3.3");
    sbsetXml->setAttribute("mpePitchBendDepth", "48");
    sbsetXml->setAttribute("globalPitchBendDepth", "2");
    sbsetXml->setAttribute("g0", safeName);
    sbsetXml->setAttribute("g1", "");
    sbsetXml->setAttribute("g2", "");
    sbsetXml->setAttribute("g3", "");
    sbsetXml->setAttribute("t0", "0");
    sbsetXml->setAttribute("t1", "0");
    sbsetXml->setAttribute("t2", "0");

    auto* enginesEl = sbsetXml->createNewChildElement("Engines");
    uint8_t defaultEng[13] = { 0x00, 0x00, 0x00, 0x00, 0x80, 0x3f, 0x06, 0x00, 0x00, 0x00, 0x01, 0x20, 0x00 };
    const juce::String defaultEngB64 = juce::MemoryBlock(defaultEng, sizeof(defaultEng)).toBase64Encoding();
    for (int i = 0; i < 4; ++i)
    {
        auto* eEl = enginesEl->createNewChildElement("E");
        eEl->setAttribute("state", defaultEngB64);
    }

    auto* xyEl = sbsetXml->createNewChildElement("XYPAD");
    xyEl->setAttribute("active", "0");
    xyEl->setAttribute("layerEnabled0", "1");
    xyEl->setAttribute("layerEnabled1", "0");
    xyEl->setAttribute("layerEnabled2", "0");
    xyEl->setAttribute("layerEnabled3", "0");

    auto* layersEl = sbsetXml->createNewChildElement("Layers");
    for (int i = 0; i < 4; ++i)
    {
        uint8_t lState[11] = {};
        lState[0] = (i == 0) ? 1 : 0;
        writeF32LE(lState, 7, 0.85f);

        uint8_t lSettings[33] = {};
        writeU32LE(lSettings, 0, 2);
        writeU32LE(lSettings, 13, 2);
        writeF32LE(lSettings, 21, 0.2f);
        writeF32LE(lSettings, 25, 1.0f);

        auto* lEl = layersEl->createNewChildElement("L");
        lEl->setAttribute("state", juce::MemoryBlock(lState, sizeof(lState)).toBase64Encoding());
        lEl->setAttribute("settings", juce::MemoryBlock(lSettings, sizeof(lSettings)).toBase64Encoding());

        auto* fxEl = lEl->createNewChildElement("Effects");
        fxEl->setAttribute("active", "0");
        for (int s = 0; s < 4; ++s)
        {
            fxEl->setAttribute("s" + juce::String(s), "0");
            auto* slotEl = fxEl->createNewChildElement("S");
            slotEl->setAttribute("SlotNum", s);
            slotEl->setAttribute("type", 0);
        }
    }

    auto* masterEl = sbsetXml->createNewChildElement("Master");
    masterEl->setAttribute("pan", "0.0");
    masterEl->setAttribute("volume", "0.85");
    auto* mFxEl = masterEl->createNewChildElement("Effects");
    mFxEl->setAttribute("active", (state.samplerReverbAmount > 0.001f || state.hasPresetRackEffects) ? "1" : "0");
    int mSlot = 0;
    if (state.hasPresetRackEffects)
    {
        for (const auto& fx : state.presetRackEffects)
        {
            if (mSlot >= 4 || !fx.enabled)
                continue;
            const auto fxType = static_cast<PerformanceEffectType>(fx.effectType);
            if (fxType == PerformanceEffectType::Reverb)
            {
                auto* slotEl = mFxEl->createNewChildElement("S");
                slotEl->setAttribute("SlotNum", mSlot++);
                slotEl->setAttribute("type", 1);
                slotEl->setAttribute("PRESET_SELECTED", 1);
                slotEl->setAttribute("DRY_WET", fx.wetDry);
            }
            else if (fxType == PerformanceEffectType::Delay)
            {
                auto* slotEl = mFxEl->createNewChildElement("S");
                slotEl->setAttribute("SlotNum", mSlot++);
                slotEl->setAttribute("type", 2);
                slotEl->setAttribute("TIME_LEFT", fx.parameters.size() > 0 ? fx.parameters[0] : 350.0f);
                slotEl->setAttribute("TIME_RIGHT", fx.parameters.size() > 0 ? fx.parameters[0] : 350.0f);
                slotEl->setAttribute("FEEDBACK", fx.parameters.size() > 1 ? fx.parameters[1] : 0.4f);
                slotEl->setAttribute("SPREAD", fx.parameters.size() > 3 ? fx.parameters[3] : 0.5f);
                slotEl->setAttribute("SYNC", 0);
                slotEl->setAttribute("DRY_WET", fx.wetDry);
            }
            else if (fxType == PerformanceEffectType::Chorus)
            {
                auto* slotEl = mFxEl->createNewChildElement("S");
                slotEl->setAttribute("SlotNum", mSlot++);
                slotEl->setAttribute("type", 6);
                slotEl->setAttribute("RATE", fx.parameters.size() > 0 ? fx.parameters[0] : 0.8f);
                slotEl->setAttribute("DEPTH", fx.parameters.size() > 1 ? fx.parameters[1] : 2.5f);
                slotEl->setAttribute("DRY_WET", fx.wetDry);
            }
        }
    }
    else if (state.samplerReverbAmount > 0.001f)
    {
        auto* slotEl = mFxEl->createNewChildElement("S");
        slotEl->setAttribute("SlotNum", mSlot++);
        slotEl->setAttribute("type", 1);
        slotEl->setAttribute("PRESET_SELECTED", 1);
        slotEl->setAttribute("DRY_WET", state.samplerReverbAmount);
    }
    while (mSlot < 4)
    {
        auto* slotEl = mFxEl->createNewChildElement("S");
        slotEl->setAttribute("SlotNum", mSlot++);
        slotEl->setAttribute("type", 0);
    }

    sbsetXml->createNewChildElement("Modulations");

    auto presetFile = presetsDir.getChildFile("p0.sbset");
    presetFile.replaceWithText(sbsetXml->toString());
    zipBuilder.addFile(presetFile, 9, "_presets/p0.sbset");

    // Write archive atomically
    outputSbpackFile.getParentDirectory().createDirectory();
    if (outputSbpackFile.existsAsFile())
        outputSbpackFile.deleteFile();

    juce::FileOutputStream fos(outputSbpackFile);
    if (!fos.openedOk())
    {
        outError = "Could not open output file for writing: " + outputSbpackFile.getFullPathName();
        return false;
    }

    double progress = 0.0;
    if (!zipBuilder.writeToStream(fos, &progress))
    {
        outError = "Failed while compressing the .sbpack archive.";
        return false;
    }

    fos.flush();
    return true;
}

} // namespace openwav
