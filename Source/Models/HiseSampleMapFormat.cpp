#include "HiseSampleMapFormat.h"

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

juce::String stripHisePathTokens(const juce::String& raw)
{
    juce::String s = raw.trim().replaceCharacter('\\', '/');

    // Strip {PROJECT_FOLDER}
    if (s.startsWithIgnoreCase("{PROJECT_FOLDER}"))
        s = s.substring(16);

    // Strip {EXP::ExpansionName} if present
    if (s.startsWithIgnoreCase("{EXP::"))
    {
        const int closeIdx = s.indexOfChar('}');
        if (closeIdx >= 0)
            s = s.substring(closeIdx + 1);
    }

    while (s.startsWithChar('/'))
        s = s.substring(1);

    return s;
}

void indexAudioFiles(const juce::File& rootDir,
                     std::map<juce::String, juce::File>& outByLowerName)
{
    if (!rootDir.isDirectory())
        return;

    juce::Array<juce::File> found;
    rootDir.findChildFiles(found, juce::File::findFiles, true,
                           "*.wav;*.aif;*.aiff;*.aifc;*.flac;*.ogg;*.mp3;*.m4a;*.caf");
    for (const auto& f : found)
    {
        if (f.getFileName().startsWith("._") || f.getFullPathName().contains("__MACOSX"))
            continue;
        const juce::String key = f.getFileName().toLowerCase();
        if (outByLowerName.find(key) == outByLowerName.end())
            outByLowerName[key] = f;
    }
}

juce::File resolveHiseSampleFile(const juce::String& rawFileName,
                                 const std::vector<juce::File>& searchRoots,
                                 const std::map<juce::String, juce::File>& audioByLowerName)
{
    const juce::String trimmed = rawFileName.trim();
    if (trimmed.isEmpty())
        return {};

    // Direct absolute path check
    const juce::File direct(trimmed.replaceCharacter('\\', '/'));
    if (direct.existsAsFile() && isAudioExtension(direct))
        return direct;

    const juce::String rel = stripHisePathTokens(trimmed);
    if (rel.isNotEmpty())
    {
        for (const auto& root : searchRoots)
        {
            if (!root.isDirectory())
                continue;
            const juce::File candidate = root.getChildFile(rel);
            if (candidate.existsAsFile() && isAudioExtension(candidate))
                return candidate;
        }
    }

    // Fallback: match by basename anywhere inside discovered Samples/ roots
    const juce::String baseName = juce::File(rel.isNotEmpty() ? rel : trimmed).getFileName().toLowerCase();
    auto it = audioByLowerName.find(baseName);
    if (it != audioByLowerName.end())
        return it->second;

    return {};
}

bool readAudioMetadata(juce::AudioFormatManager& formatManager,
                       const juce::File& audioFile,
                       juce::int64& outLengthSamples,
                       double& outSampleRate)
{
    outLengthSamples = 0;
    outSampleRate = 44100.0;
    if (!audioFile.existsAsFile())
        return false;

    std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(audioFile));
    if (!reader)
        return false;

    outLengthSamples = reader->lengthInSamples;
    outSampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
    return outLengthSamples > 0;
}

} // namespace

bool HiseSampleMapFormat::isHiseSampleMapXml(const juce::XmlElement& xml)
{
    // HISE samplemaps use lowercase <samplemap>; OWMB native maps use <SampleMap> with <Zone> children.
    if (!xml.hasTagName("samplemap"))
        return false;

    if (xml.getChildByName("sample") != nullptr)
        return true;

    return xml.hasAttribute("RRGroupAmount") || xml.hasAttribute("SaveMode");
}

bool HiseSampleMapFormat::isHiseSampleMapFile(const juce::File& file)
{
    if (!file.existsAsFile() || !file.hasFileExtension("xml;samplemap"))
        return false;

    if (auto xml = juce::XmlDocument::parse(file))
        return isHiseSampleMapXml(*xml);

    return false;
}

bool HiseSampleMapFormat::parseFile(const juce::File& file,
                                    SampleMapState& outState,
                                    juce::String& outError)
{
    if (!file.existsAsFile())
    {
        outError = "HISE samplemap file does not exist.";
        return false;
    }

    auto xml = juce::XmlDocument::parse(file);
    if (!xml || !isHiseSampleMapXml(*xml))
    {
        outError = "File is not a valid HISE <samplemap> XML file.";
        return false;
    }

    const int saveMode = xml->getIntAttribute("SaveMode", 0);

    // Build HISE sample search roots:
    // Typical layout: <Project>/SampleMaps/<name>.xml -> <Project>/Samples/
    const juce::File mapDir = file.getParentDirectory();
    const juce::File parentDir = mapDir.getParentDirectory();
    const juce::File grandParentDir = parentDir.getParentDirectory();

    std::vector<juce::File> searchRoots;
    auto addUniqueRoot = [&](const juce::File& dir) {
        if (!dir.isDirectory())
            return;
        for (const auto& existing : searchRoots)
            if (existing == dir)
                return;
        searchRoots.push_back(dir);
    };

    addUniqueRoot(mapDir);
    addUniqueRoot(mapDir.getChildFile("Samples"));
    addUniqueRoot(parentDir.getChildFile("Samples"));
    addUniqueRoot(parentDir);
    addUniqueRoot(grandParentDir.getChildFile("Samples"));

    std::map<juce::String, juce::File> audioByLowerName;
    for (const auto& r : searchRoots)
    {
        if (r.getFileName().equalsIgnoreCase("Samples") || r == mapDir)
            indexAudioFiles(r, audioByLowerName);
    }

    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();

    SampleMapState parsed;
    parsed.pitchTrackingEnabled = true;
    parsed.roundRobinMode = 0; // Cycle

    const juce::String mapId = xml->getStringAttribute("ID").trim();
    parsed.instrument.instrumentName = mapId.isNotEmpty() ? mapId : file.getFileNameWithoutExtension();

    int totalSampleTags = 0;
    int missingAudioCount = 0;
    bool sawMonolithAttrs = false;

    for (auto* s = xml->getFirstChildElement(); s != nullptr; s = s->getNextElement())
    {
        if (!s->hasTagName("sample"))
            continue;

        ++totalSampleTags;
        if (s->hasAttribute("MonolithOffset") || s->hasAttribute("MonolithLength"))
            sawMonolithAttrs = true;

        const juce::String rawFileName = s->getStringAttribute("FileName");
        const juce::File resolved = resolveHiseSampleFile(rawFileName, searchRoots, audioByLowerName);
        if (!resolved.existsAsFile())
        {
            ++missingAudioCount;
            continue;
        }

        SampleMapZoneState z;
        z.filePath = resolved.getFullPathName();
        z.sampleName = resolved.getFileName();
        z.rootNote = juce::jlimit(0, 127, s->getIntAttribute("Root", 60));
        z.keyLow   = juce::jlimit(0, 127, s->getIntAttribute("LoKey", 0));
        z.keyHigh  = juce::jlimit(z.keyLow, 127, s->getIntAttribute("HiKey", 127));
        z.velLow   = juce::jlimit(0, 127, s->getIntAttribute("LoVel", 0));
        z.velHigh  = juce::jlimit(z.velLow, 127, s->getIntAttribute("HiVel", 127));
        z.roundRobinIndex = juce::jmax(1, s->getIntAttribute("RRGroup", 1));

        // Volume in dB
        if (s->hasAttribute("Volume"))
            z.gainDb = juce::jlimit(-48.0f, 12.0f, static_cast<float>(s->getDoubleAttribute("Volume", 0.0)));

        // Pitch (semitones) & optional fine tuning (cents)
        if (s->hasAttribute("Pitch"))
        {
            const int pitchSemi = s->getIntAttribute("Pitch", 0);
            if (pitchSemi != 0)
                z.rootNote = juce::jlimit(0, 127, z.rootNote - pitchSemi);
        }
        if (s->hasAttribute("FineDetune"))
            z.fineTuneCents = juce::jlimit(-100.0f, 100.0f, static_cast<float>(s->getDoubleAttribute("FineDetune", 0.0)));
        else if (s->hasAttribute("PitchCents"))
            z.fineTuneCents = juce::jlimit(-100.0f, 100.0f, static_cast<float>(s->getDoubleAttribute("PitchCents", 0.0)));

        // Check whether we need sample length / sample rate for frame-to-ratio conversion
        const juce::int64 rawStart  = s->getStringAttribute("SampleStart").getLargeIntValue();
        const juce::int64 rawEnd    = s->getStringAttribute("SampleEnd").getLargeIntValue();
        const juce::int64 rawLStart = s->getStringAttribute("LoopStart").getLargeIntValue();
        const juce::int64 rawLEnd   = s->getStringAttribute("LoopEnd").getLargeIntValue();
        const juce::int64 rawLXFade = s->getStringAttribute("LoopXFade").getLargeIntValue();

        const bool hasStart  = s->hasAttribute("SampleStart") && rawStart > 0;
        const bool hasEnd    = s->hasAttribute("SampleEnd") && rawEnd > 0;
        const bool loopOn    = s->getIntAttribute("LoopEnabled", 0) != 0;
        const bool hasLStart = s->hasAttribute("LoopStart") && rawLStart > 0;
        const bool hasLEnd   = s->hasAttribute("LoopEnd") && rawLEnd > 0;
        const bool hasLXFade = s->hasAttribute("LoopXFade") && rawLXFade > 0;

        z.isLooping = loopOn;

        if (hasStart || hasEnd || loopOn || hasLStart || hasLEnd || hasLXFade)
        {
            juce::int64 lengthSamples = 0;
            double sampleRate = s->getDoubleAttribute("SampleRate", 44100.0);
            if (sampleRate <= 0.0)
                sampleRate = 44100.0;

            double srFromFile = sampleRate;
            if (readAudioMetadata(formatManager, resolved, lengthSamples, srFromFile) && lengthSamples > 0)
            {
                sampleRate = srFromFile;
                const double lenD = static_cast<double>(lengthSamples);

                if (hasStart)
                {
                    const double startF = static_cast<double>(rawStart);
                    z.sampleStartRatio = juce::jlimit(0.0, 0.9999, startF / lenD);
                }
                if (hasEnd)
                {
                    const double endF = static_cast<double>(rawEnd);
                    z.sampleEndRatio = juce::jlimit(z.sampleStartRatio + 0.0001, 1.0, endF / lenD);
                }

                if (hasLStart || hasLEnd || loopOn)
                {
                    const double lStartF = static_cast<double>(rawLStart);
                    const double lEndF = static_cast<double>(hasLEnd ? rawLEnd : lengthSamples);
                    const double rStart = juce::jlimit(0.0, 0.9999, lStartF / lenD);
                    const double rEnd = juce::jlimit(rStart + 0.0001, 1.0, lEndF / lenD);
                    z.loopInRatio = rStart;
                    z.loopOutRatio = rEnd;
                    if (loopOn || rStart > 0.0 || rEnd < 1.0)
                        z.loopMarkersSet = true;
                }

                if (hasLXFade)
                {
                    const double xfadeF = static_cast<double>(rawLXFade);
                    z.loopCrossfadeMs = juce::jmax(0.0, (xfadeF * 1000.0) / sampleRate);
                }
            }
        }

        parsed.zones.push_back(std::move(z));
    }

    if (parsed.zones.empty())
    {
        if (saveMode == 2 || sawMonolithAttrs)
        {
            outError = "This HISE samplemap uses a compressed HLAC monolith (.ch1/.hr1) or missing audio files. "
                       "Convert the samplemap in HISE to loose audio files (SaveMode=\"0\") to import it into OWMB.";
        }
        else if (totalSampleTags > 0 && missingAudioCount == totalSampleTags)
        {
            outError = "HISE samplemap parsed, but none of its referenced audio files could be found in the project or Samples folder.";
        }
        else
        {
            outError = "No readable <sample> entries found in HISE samplemap.";
        }
        return false;
    }

    outState = std::move(parsed);
    return true;
}

bool HiseSampleMapFormat::exportPresetWithSamples(const SampleMapState& state,
                                                  const juce::File& targetXmlFile,
                                                  AudioEngine* /*audioEngine*/,
                                                  juce::String& outError)
{
    if (state.zones.empty())
    {
        outError = "No zones to export.";
        return false;
    }

    juce::File xmlFile = targetXmlFile;
    if (xmlFile.getFileExtension().isEmpty())
        xmlFile = xmlFile.withFileExtension(".xml");

    const juce::String rawName = xmlFile.getFileNameWithoutExtension().trim();
    const juce::String safeName = juce::File::createLegalFileName(rawName.isNotEmpty() ? rawName : "OWMB_SampleMap");

    // If exporting inside a HISE project's SampleMaps/ folder, place audio into ../Samples/<safeName>/
    // so {PROJECT_FOLDER}<safeName>/<file> works natively in HISE without extra setup.
    const juce::File parentDir = xmlFile.getParentDirectory();
    const bool insideHiseSampleMaps = parentDir.getFileName().equalsIgnoreCase("SampleMaps");
    const juce::File samplesDir = insideHiseSampleMaps
                                      ? parentDir.getParentDirectory().getChildFile("Samples").getChildFile(safeName)
                                      : parentDir.getChildFile("Samples");
    const juce::String tokenPrefix = insideHiseSampleMaps
                                         ? ("{PROJECT_FOLDER}" + safeName + "/")
                                         : juce::String("{PROJECT_FOLDER}");

    if (!parentDir.createDirectory() || !samplesDir.createDirectory())
    {
        outError = "Failed to create output directory for HISE samplemap export.";
        return false;
    }

    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();

    auto root = std::make_unique<juce::XmlElement>("samplemap");
    root->setAttribute("ID", safeName);
    root->setAttribute("SaveMode", 0);
    root->setAttribute("CrossfadeGamma", 1.0);

    std::map<juce::String, juce::String> copiedPathToFileName;
    std::map<juce::String, int> usedNames;
    int maxRrGroup = 1;
    int exportedCount = 0;

    for (const auto& z : state.zones)
    {
        if (z.filePath.isEmpty())
            continue;

        const juce::File srcFile(z.filePath);
        if (!srcFile.existsAsFile())
            continue;

        const juce::String absKey = srcFile.getFullPathName().toLowerCase();
        juce::String destName;
        auto it = copiedPathToFileName.find(absKey);
        if (it != copiedPathToFileName.end())
        {
            destName = it->second;
        }
        else
        {
            destName = juce::File::createLegalFileName(srcFile.getFileName());
            const juce::String nameKey = destName.toLowerCase();
            const int dup = usedNames[nameKey]++;
            if (dup > 0)
            {
                destName = juce::File::createLegalFileName(
                    srcFile.getFileNameWithoutExtension() + "_" + juce::String(dup) + srcFile.getFileExtension());
            }

            const juce::File dstFile = samplesDir.getChildFile(destName);
            if (!srcFile.copyFileTo(dstFile))
                continue;

            copiedPathToFileName[absKey] = destName;
        }

        juce::int64 lengthSamples = 0;
        double sampleRate = 44100.0;
        readAudioMetadata(formatManager, srcFile, lengthSamples, sampleRate);

        const juce::int64 startFrame = (lengthSamples > 0)
                                           ? juce::jlimit<juce::int64>(0, lengthSamples - 1,
                                               static_cast<juce::int64>(std::llround(z.sampleStartRatio * static_cast<double>(lengthSamples))))
                                           : 0;
        const juce::int64 endFrame = (lengthSamples > 0)
                                         ? juce::jlimit<juce::int64>(startFrame + 1, lengthSamples,
                                             static_cast<juce::int64>(std::llround(z.sampleEndRatio * static_cast<double>(lengthSamples))))
                                         : 0;
        const juce::int64 loopStartFrame = (lengthSamples > 0)
                                               ? juce::jlimit<juce::int64>(0, lengthSamples - 1,
                                                   static_cast<juce::int64>(std::llround(z.loopInRatio * static_cast<double>(lengthSamples))))
                                               : 0;
        const juce::int64 loopEndFrame = (lengthSamples > 0)
                                             ? juce::jlimit<juce::int64>(loopStartFrame + 1, lengthSamples,
                                                 static_cast<juce::int64>(std::llround(z.loopOutRatio * static_cast<double>(lengthSamples))))
                                             : 0;
        const juce::int64 loopXFadeFrames = (z.loopCrossfadeMs > 0.0 && sampleRate > 0.0)
                                                ? static_cast<juce::int64>(std::llround((z.loopCrossfadeMs / 1000.0) * sampleRate))
                                                : 0;

        const int rrGroup = juce::jmax(1, z.roundRobinIndex);
        maxRrGroup = juce::jmax(maxRrGroup, rrGroup);

        auto* sEl = root->createNewChildElement("sample");
        sEl->setAttribute("Root", juce::jlimit(0, 127, z.rootNote));
        sEl->setAttribute("LoKey", juce::jlimit(0, 127, z.keyLow));
        sEl->setAttribute("HiKey", juce::jlimit(0, 127, z.keyHigh));
        sEl->setAttribute("LoVel", juce::jlimit(0, 127, z.velLow));
        sEl->setAttribute("HiVel", juce::jlimit(0, 127, z.velHigh));
        sEl->setAttribute("RRGroup", rrGroup);
        sEl->setAttribute("FileName", tokenPrefix + destName);
        sEl->setAttribute("Duplicate", 0);
        sEl->setAttribute("Volume", juce::jlimit(-48.0f, 12.0f, z.gainDb));
        sEl->setAttribute("Pitch", 0);
        if (std::abs(z.fineTuneCents) > 0.01f)
            sEl->setAttribute("FineDetune", z.fineTuneCents);
        if (lengthSamples > 0)
        {
            sEl->setAttribute("SampleStart", juce::String(startFrame));
            sEl->setAttribute("SampleEnd", juce::String(endFrame));
            sEl->setAttribute("LoopStart", juce::String(loopStartFrame));
            sEl->setAttribute("LoopEnd", juce::String(loopEndFrame));
            sEl->setAttribute("SampleRate", static_cast<int>(std::round(sampleRate)));
        }
        sEl->setAttribute("LoopEnabled", z.isLooping ? 1 : 0);
        sEl->setAttribute("LoopXFade", juce::String(loopXFadeFrames));
        sEl->setAttribute("Normalized", 0);
        ++exportedCount;
    }

    if (exportedCount == 0)
    {
        outError = "No readable audio sample files were found for the zones in this map.";
        return false;
    }

    root->setAttribute("RRGroupAmount", maxRrGroup);

    const juce::String xmlText = root->toString();
    if (!xmlFile.replaceWithText(xmlText))
    {
        outError = "Failed to write HISE samplemap XML file: " + xmlFile.getFullPathName();
        return false;
    }

    return true;
}

} // namespace openwav
