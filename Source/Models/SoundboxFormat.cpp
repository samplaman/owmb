#include "SoundboxFormat.h"

#include <map>
#include <algorithm>
#include <cmath>

namespace openwav
{

namespace
{

bool isAudioExtension(const juce::File& f)
{
    return f.hasFileExtension("wav;aif;aiff;aifc;flac;ogg;mp3;m4a;caf");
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
    static const char* kNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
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
            if (getVarFloat(obj, { "pan", "panorama" }, fVal))
                z.pan = juce::jlimit(-1.0f, 1.0f, fVal);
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

            if (el.hasAttribute("pan"))
                z.pan = juce::jlimit(-1.0f, 1.0f, static_cast<float>(el.getDoubleAttribute("pan", 0.0)));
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
    return file.hasFileExtension("sbpack;sbp");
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

    // Standalone .sbp preset file
    if (file.hasFileExtension("sbp") && !isUnencryptedZipArchive(file))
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

    // Find preset files inside the extracted pack
    juce::Array<juce::File> presetFiles;
    extractDir.findChildFiles(presetFiles, juce::File::findFiles, true, "*.sbp;*.json;*.xml");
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

} // namespace openwav
