#include "AbletonAdvFormat.h"
#include "../Audio/AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

namespace openwav
{

namespace
{

juce::String getValAttr(const juce::XmlElement& parent, const juce::String& childTag, const juce::String& fallback = {})
{
    if (auto* c = parent.getChildByName(childTag))
        return c->getStringAttribute("Value", fallback);
    return fallback;
}

int getIntValAttr(const juce::XmlElement& parent, const juce::String& childTag, int fallback)
{
    const juce::String s = getValAttr(parent, childTag);
    return s.isNotEmpty() ? s.getIntValue() : fallback;
}

double getDoubleValAttr(const juce::XmlElement& parent, const juce::String& childTag, double fallback)
{
    const juce::String s = getValAttr(parent, childTag);
    return s.isNotEmpty() ? s.getDoubleValue() : fallback;
}

double getManualDouble(const juce::XmlElement& parent, const juce::String& childTag, double fallback)
{
    if (auto* c = parent.getChildByName(childTag))
        return getDoubleValAttr(*c, "Manual", fallback);
    return fallback;
}

const juce::XmlElement* findDescendantByTag(const juce::XmlElement& root, const juce::String& tagName)
{
    if (root.hasTagName(tagName))
        return &root;
    for (auto* child : root.getChildIterator())
    {
        if (const auto* found = findDescendantByTag(*child, tagName))
            return found;
    }
    return nullptr;
}

class AbletonSampleResolver
{
public:
    explicit AbletonSampleResolver(const juce::File& advFile)
        : advDir(advFile.getParentDirectory()),
          advStem(advFile.getFileNameWithoutExtension())
    {
    }

    juce::File resolve(const juce::XmlElement& fileRefEl)
    {
        juce::String absPath = getValAttr(fileRefEl, "Path").trim().replaceCharacter('\\', '/');
        juce::String relPath = getValAttr(fileRefEl, "RelativePath").trim().replaceCharacter('\\', '/');
        juce::String fileName = getValAttr(fileRefEl, "Name").trim();

        // Live 10 and earlier store <RelativePath><RelativePathElement Dir="..."/></RelativePath>
        if (relPath.isEmpty())
        {
            if (auto* rpEl = fileRefEl.getChildByName("RelativePath"))
            {
                juce::StringArray parts;
                for (auto* elem : rpEl->getChildWithTagNameIterator("RelativePathElement"))
                {
                    const juce::String dir = elem->getStringAttribute("Dir");
                    parts.add(dir.isEmpty() ? ".." : dir);
                }
                if (fileName.isNotEmpty())
                    parts.add(fileName);
                relPath = parts.joinIntoString("/");
            }
        }

        if (fileName.isEmpty() && relPath.isNotEmpty())
            fileName = relPath.fromLastOccurrenceOf("/", false, false);
        if (fileName.isEmpty() && absPath.isNotEmpty())
            fileName = absPath.fromLastOccurrenceOf("/", false, false);

        // 1. Relative path from .adv directory
        if (relPath.isNotEmpty())
        {
            juce::File f = advDir.getChildFile(relPath);
            if (f.existsAsFile())
                return f;

            // Strip leading "../" segments and try from ancestor directories
            juce::String stripped = relPath;
            while (stripped.startsWith("../"))
                stripped = stripped.substring(3);
            juce::File cur = advDir;
            for (int depth = 0; depth < 5; ++depth)
            {
                juce::File cand = cur.getChildFile(stripped);
                if (cand.existsAsFile())
                    return cand;
                cur = cur.getParentDirectory();
                if (!cur.isDirectory())
                    break;
            }
        }

        // 2. Absolute path stored in <Path>
        if (absPath.isNotEmpty())
        {
            juce::File f(absPath);
            if (f.existsAsFile())
                return f;
        }

        if (fileName.isEmpty())
            return {};

        // 3. Common companion sample directories
        std::vector<juce::File> searchDirs = {
            advDir,
            advDir.getChildFile(advStem + " Samples"),
            advDir.getChildFile(advStem),
            advDir.getChildFile("Samples"),
            advDir.getParentDirectory().getChildFile("Samples"),
            advDir.getParentDirectory().getParentDirectory().getChildFile("Samples"),
            advDir.getParentDirectory().getParentDirectory().getParentDirectory().getChildFile("Samples")
        };
        for (const auto& d : searchDirs)
        {
            if (d.isDirectory())
            {
                juce::File f = d.getChildFile(fileName);
                if (f.existsAsFile())
                    return f;
            }
        }

        // 4. Lazy recursive filename index
        ensureIndexed();
        const juce::String lowerName = fileName.toLowerCase();
        auto it = byLowerName.find(lowerName);
        if (it != byLowerName.end())
            return it->second;

        const juce::String lowerStem = juce::File(fileName).getFileNameWithoutExtension().toLowerCase();
        auto itStem = byLowerStem.find(lowerStem);
        if (itStem != byLowerStem.end())
            return itStem->second;

        return {};
    }

private:
    void ensureIndexed()
    {
        if (indexed)
            return;
        indexed = true;

        auto scan = [&](const juce::File& root) {
            if (!root.isDirectory())
                return;
            juce::Array<juce::File> files;
            root.findChildFiles(files, juce::File::findFiles, true,
                                "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a");
            for (const auto& f : files)
            {
                const auto fn = f.getFileName();
                if (fn.startsWith("._") || fn.startsWith(".") || f.getFullPathName().contains("__MACOSX"))
                    continue;
                byLowerName.emplace(fn.toLowerCase(), f);
                byLowerStem.emplace(f.getFileNameWithoutExtension().toLowerCase(), f);
            }
        };

        scan(advDir);
        juce::File cur = advDir.getParentDirectory();
        for (int depth = 0; depth < 3 && cur.isDirectory(); ++depth)
        {
            scan(cur.getChildFile("Samples"));
            cur = cur.getParentDirectory();
        }
    }

    juce::File advDir;
    juce::String advStem;
    bool indexed { false };
    std::map<juce::String, juce::File> byLowerName;
    std::map<juce::String, juce::File> byLowerStem;
};

bool writeWavForAdv(const SampleMapZoneState& z,
                    const juce::File& sourceFile,
                    const juce::File& destWavFile,
                    AudioEngine* audioEngine,
                    juce::int64& outFrames,
                    double& outSampleRate)
{
    outFrames = 0;
    outSampleRate = 44100.0;

    juce::AudioBuffer<float> buffer;
    double sr = 44100.0;
    int bits = 24;

    if (sourceFile.existsAsFile())
    {
        if (auto reader = AudioEngine::createAudioReaderForFile(sourceFile))
        {
            if (reader->lengthInSamples > 0 && reader->numChannels > 0)
            {
                sr = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
                bits = (reader->bitsPerSample >= 16 && reader->bitsPerSample <= 24)
                           ? static_cast<int>(reader->bitsPerSample)
                           : 24;
                buffer.setSize(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
                reader->read(&buffer, 0, static_cast<int>(reader->lengthInSamples), 0, true, true);
            }
        }
    }

    if (buffer.getNumSamples() == 0 && audioEngine != nullptr && z.filePath.isNotEmpty())
        audioEngine->getCachedSampleCopy(z.filePath, buffer, sr);

    if (buffer.getNumSamples() == 0 || buffer.getNumChannels() == 0)
        return false;

    const juce::int64 totalFrames = buffer.getNumSamples();
    juce::StringPairArray wavMeta;
    wavMeta.set("MidiUnityNote", juce::String(juce::jlimit(0, 127, z.rootNote)));
    if ((z.isLooping || z.loopMarkersSet) && totalFrames > 8)
    {
        const juce::int64 ls = juce::jlimit<juce::int64>(
            0, totalFrames - 2,
            static_cast<juce::int64>(std::llround(z.loopInRatio * static_cast<double>(totalFrames))));
        const juce::int64 le = juce::jlimit<juce::int64>(
            ls + 1, totalFrames - 1,
            static_cast<juce::int64>(std::llround(z.loopOutRatio * static_cast<double>(totalFrames))) - 1);
        if (le > ls + 4)
        {
            wavMeta.set("NumSampleLoops", "1");
            wavMeta.set("Loop0Identifier", "0");
            wavMeta.set("Loop0Type", "0");
            wavMeta.set("Loop0Start", juce::String(ls));
            wavMeta.set("Loop0End", juce::String(le));
            wavMeta.set("Loop0Fraction", "0");
            wavMeta.set("Loop0PlayCount", "0");
        }
    }

    destWavFile.deleteFile();
    juce::WavAudioFormat wavFormat;
    std::unique_ptr<juce::FileOutputStream> fos(destWavFile.createOutputStream());
    if (fos == nullptr || !fos->openedOk())
        return false;

    std::unique_ptr<juce::AudioFormatWriter> writer(
        wavFormat.createWriterFor(fos.get(), sr, static_cast<unsigned int>(buffer.getNumChannels()), bits, wavMeta, 0));
    if (writer == nullptr)
        return false;

    fos.release();
    if (!writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples()))
        return false;

    writer.reset();
    outFrames = totalFrames;
    outSampleRate = sr;
    return destWavFile.existsAsFile();
}

void addManualParam(juce::XmlElement& parent, const juce::String& tagName, const juce::String& manualValue)
{
    auto* el = parent.createNewChildElement(tagName);
    el->createNewChildElement("LomId")->setAttribute("Value", "0");
    el->createNewChildElement("Manual")->setAttribute("Value", manualValue);
}

} // namespace

bool AbletonAdvFormat::parseFile(const juce::File& advFile,
                                 SampleMapState& outState,
                                 juce::String& outError)
{
    if (!advFile.existsAsFile())
    {
        outError = "Ableton .adv file does not exist.";
        return false;
    }

    juce::MemoryBlock rawBytes;
    if (!advFile.loadFileAsData(rawBytes) || rawBytes.getSize() < 16)
    {
        outError = "Ableton .adv file is empty or too small.";
        return false;
    }

    const auto* bytes = static_cast<const uint8_t*>(rawBytes.getData());
    juce::String xmlText;

    // GZIP magic bytes: 0x1F 0x8B
    if (bytes[0] == 0x1F && bytes[1] == 0x8B)
    {
        juce::MemoryInputStream memStream(rawBytes, false);
        juce::GZIPDecompressorInputStream gz(&memStream, false,
                                             juce::GZIPDecompressorInputStream::gzipFormat);
        xmlText = gz.readEntireStreamAsString();
    }
    else
    {
        xmlText = juce::String::fromUTF8(reinterpret_cast<const char*>(bytes),
                                         static_cast<int>(rawBytes.getSize()));
    }

    if (xmlText.trim().isEmpty())
    {
        outError = "Failed to decompress or read Ableton .adv XML content.";
        return false;
    }

    auto xml = juce::XmlDocument::parse(xmlText);
    if (xml == nullptr || !xml->hasTagName("Ableton"))
    {
        outError = "Not a valid Ableton Live XML preset (.adv / .adg).";
        return false;
    }

    const juce::XmlElement* deviceEl = findDescendantByTag(*xml, "MultiSampler");
    if (deviceEl == nullptr)
        deviceEl = findDescendantByTag(*xml, "OriginalSimpler");
    if (deviceEl == nullptr)
    {
        outError = "No Ableton Sampler (<MultiSampler>) or Simpler (<OriginalSimpler>) device found in file.";
        return false;
    }

    const juce::XmlElement* playerEl = deviceEl->getChildByName("Player");
    const juce::XmlElement* mapEl = (playerEl != nullptr) ? playerEl->getChildByName("MultiSampleMap") : nullptr;
    const juce::XmlElement* partsEl = (mapEl != nullptr) ? mapEl->getChildByName("SampleParts") : nullptr;
    if (partsEl == nullptr)
    {
        outError = "No <MultiSampleMap>/<SampleParts> found in Ableton preset.";
        return false;
    }

    SampleMapState parsed;
    const juce::String userName = getValAttr(*deviceEl, "UserName").trim();
    parsed.instrument.instrumentName = userName.isNotEmpty() ? userName : advFile.getFileNameWithoutExtension();
    parsed.pitchTrackingEnabled = true;
    parsed.oneShotEnabled = false;
    parsed.loopingEnabled = false;
    parsed.useLoopPoints = false;
    parsed.roundRobinMode = 0;

    const bool nativeRr = getValAttr(*mapEl, "RoundRobin").equalsIgnoreCase("true");
    const int rrMode = getIntValAttr(*mapEl, "RoundRobinMode", 0);
    if (nativeRr && rrMode == 3)
        parsed.roundRobinMode = 1; // Random

    if (auto* globalsEl = deviceEl->getChildByName("Globals"))
    {
        if (getIntValAttr(*globalsEl, "PlaybackMode", 0) == 1)
            parsed.oneShotEnabled = true;
    }

    if (auto* vpEl = deviceEl->getChildByName("VolumeAndPan"))
    {
        const double velScale = getManualDouble(*vpEl, "VolumeVelScale", 1.0);
        parsed.velocitySensitivity = juce::jlimit(0.0f, 1.0f, static_cast<float>(velScale));

        if (auto* envEl = vpEl->getChildByName("Envelope"))
        {
            parsed.globalAttackMs = juce::jlimit(0.0f, 2000.0f, static_cast<float>(getManualDouble(*envEl, "AttackTime", 5.0)));
            parsed.globalDecayMs = juce::jlimit(0.0f, 2000.0f, static_cast<float>(getManualDouble(*envEl, "DecayTime", 100.0)));
            parsed.globalSustainLevel = juce::jlimit(0.0f, 1.0f, static_cast<float>(getManualDouble(*envEl, "SustainLevel", 1.0)));
            parsed.globalReleaseMs = juce::jlimit(5.0f, 5000.0f, static_cast<float>(getManualDouble(*envEl, "ReleaseTime", 200.0)));
        }
    }

    AbletonSampleResolver resolver(advFile);
    int pitchOffCount = 0;
    int totalZones = 0;
    std::map<std::tuple<int, int, int, int>, int> rrCounters;

    for (auto* partEl : partsEl->getChildWithTagNameIterator("MultiSamplePart"))
    {
        if (getValAttr(*partEl, "IsActive", "true").equalsIgnoreCase("false"))
            continue;

        auto* smpRefEl = partEl->getChildByName("SampleRef");
        auto* fileRefEl = (smpRefEl != nullptr) ? smpRefEl->getChildByName("FileRef") : nullptr;
        if (fileRefEl == nullptr)
            continue;

        juce::File resolved = resolver.resolve(*fileRefEl);
        if (!resolved.existsAsFile())
            continue;

        SampleMapZoneState z;
        z.filePath = resolved.getFullPathName();
        z.sampleName = resolved.getFileName();
        z.keyLow = 0;
        z.keyHigh = 127;
        z.velLow = 0;
        z.velHigh = 127;

        if (auto* kr = partEl->getChildByName("KeyRange"))
        {
            z.keyLow = juce::jlimit(0, 127, getIntValAttr(*kr, "Min", 0));
            z.keyHigh = juce::jlimit(z.keyLow, 127, getIntValAttr(*kr, "Max", 127));
        }

        if (auto* vr = partEl->getChildByName("VelocityRange"))
        {
            z.velLow = juce::jlimit(0, 127, getIntValAttr(*vr, "Min", 0));
            z.velHigh = juce::jlimit(z.velLow, 127, getIntValAttr(*vr, "Max", 127));
        }

        z.rootNote = juce::jlimit(0, 127, getIntValAttr(*partEl, "RootKey", z.keyLow));
        z.fineTuneCents = juce::jlimit(-100.0f, 100.0f, static_cast<float>(getDoubleValAttr(*partEl, "Detune", 0.0)));

        const double tuneScale = getDoubleValAttr(*partEl, "TuneScale", 100.0);
        if (tuneScale <= 1.0)
            ++pitchOffCount;

        const double linVol = getDoubleValAttr(*partEl, "Volume", 1.0);
        if (linVol > 0.0001)
            z.gainDb = juce::jlimit(-24.0f, 12.0f, static_cast<float>(6.0 * std::log2(linVol)));
        else
            z.gainDb = -24.0f;

        bool hasSelectorSlice = false;
        if (auto* srEl = partEl->getChildByName("SelectorRange"))
        {
            const int sMin = getIntValAttr(*srEl, "Min", 0);
            const int sMax = getIntValAttr(*srEl, "Max", 127);
            if (sMin > 0 || sMax < 127)
                hasSelectorSlice = true;
        }
        if (nativeRr || hasSelectorSlice)
        {
            auto bKey = std::make_tuple(z.keyLow, z.keyHigh, z.velLow, z.velHigh);
            z.roundRobinIndex = juce::jlimit(1, 8, ++rrCounters[bKey]);
        }

        z.attackMs = parsed.globalAttackMs;
        z.decayMs = parsed.globalDecayMs;
        z.sustainLevel = parsed.globalSustainLevel;
        z.releaseMs = parsed.globalReleaseMs;

        juce::int64 totalFrames = 0;
        double sampleRate = 44100.0;
        std::unique_ptr<juce::AudioFormatReader> reader = AudioEngine::createAudioReaderForFile(resolved);
        if (reader != nullptr && reader->lengthInSamples > 8)
        {
            totalFrames = reader->lengthInSamples;
            if (reader->sampleRate > 0.0)
                sampleRate = reader->sampleRate;
        }

        if (totalFrames > 8)
        {
            const juce::int64 smpStart = static_cast<juce::int64>(getIntValAttr(*partEl, "SampleStart", 0));
            const juce::int64 smpEnd = static_cast<juce::int64>(getIntValAttr(*partEl, "SampleEnd", 0));
            if (smpStart > 0 && smpStart < totalFrames - 8)
                z.sampleStartRatio = juce::jlimit(0.0, 0.999, static_cast<double>(smpStart) / static_cast<double>(totalFrames));
            if (smpEnd > smpStart + 8 && smpEnd < totalFrames)
                z.sampleEndRatio = juce::jlimit(z.sampleStartRatio + 0.001, 1.0, static_cast<double>(smpEnd) / static_cast<double>(totalFrames));

            if (auto* loopEl = partEl->getChildByName("SustainLoop"))
            {
                const int loopMode = getIntValAttr(*loopEl, "Mode", 0);
                if (loopMode > 0)
                {
                    const juce::int64 lStart = static_cast<juce::int64>(getIntValAttr(*loopEl, "Start", 0));
                    const juce::int64 lEnd = static_cast<juce::int64>(getIntValAttr(*loopEl, "End", 0));
                    if (lEnd > lStart + 8 && lStart < totalFrames - 8)
                    {
                        const juce::int64 clampedEnd = std::min(totalFrames, lEnd);
                        z.loopInRatio = juce::jlimit(0.0, 0.999, static_cast<double>(lStart) / static_cast<double>(totalFrames));
                        z.loopOutRatio = juce::jlimit(z.loopInRatio + 0.001, 1.0, static_cast<double>(clampedEnd) / static_cast<double>(totalFrames));
                        const int xfadeSamples = getIntValAttr(*loopEl, "Crossfade", 0);
                        if (xfadeSamples > 0 && sampleRate > 0.0)
                            z.loopCrossfadeMs = juce::jlimit(0.0, 500.0, (static_cast<double>(xfadeSamples) / sampleRate) * 1000.0);
                        z.loopMarkersSet = true;
                        z.isLooping = true;
                    }
                    else
                    {
                        double metaIn = 0.0, metaOut = 1.0, metaXf = 0.0;
                        bool metaHasLoop = false;
                        int metaRoot = -1;
                        if (AudioEngine::extractMetadataLoopAndRoot(resolved, reader.get(),
                                                                    metaIn, metaOut, metaXf, metaHasLoop, metaRoot)
                            && metaHasLoop)
                        {
                            z.loopInRatio = metaIn;
                            z.loopOutRatio = metaOut;
                            z.loopCrossfadeMs = metaXf;
                            z.loopMarkersSet = true;
                            z.isLooping = true;
                        }
                        else
                        {
                            z.isLooping = true;
                        }
                    }
                }
            }
        }

        parsed.zones.push_back(std::move(z));
        ++totalZones;
    }

    if (parsed.zones.empty())
    {
        outError = "Ableton .adv parsed, but none of its referenced sample files could be found nearby.";
        return false;
    }

    if (totalZones > 0 && pitchOffCount == totalZones)
        parsed.pitchTrackingEnabled = false;

    outState = std::move(parsed);
    return true;
}

bool AbletonAdvFormat::exportPresetWithSamples(const SampleMapState& state,
                                               const juce::File& targetAdvFile,
                                               AudioEngine* audioEngine,
                                               juce::String& outError)
{
    if (state.zones.empty())
    {
        outError = "No sample zones mapped to export.";
        return false;
    }

    juce::File advFile = targetAdvFile;
    if (!advFile.hasFileExtension("adv"))
        advFile = advFile.withFileExtension("adv");

    const juce::String presetName = advFile.getFileNameWithoutExtension().isNotEmpty()
                                        ? advFile.getFileNameWithoutExtension()
                                        : "OWMB_Sampler";
    const juce::File parentDir = advFile.getParentDirectory();
    if (!parentDir.createDirectory())
    {
        outError = "Could not create destination directory.";
        return false;
    }

    const juce::String samplesDirName = presetName + " Samples";
    const juce::File samplesDir = parentDir.getChildFile(samplesDirName);
    if (!samplesDir.createDirectory())
    {
        outError = "Could not create companion Samples folder.";
        return false;
    }

    struct ExportedSample
    {
        juce::String wavName;
        juce::File wavFile;
        juce::int64 frames { 0 };
        double sampleRate { 44100.0 };
    };

    std::map<juce::String, ExportedSample> sampleCache;
    std::set<juce::String> usedNames;

    std::set<int> rrGroups;
    for (const auto& z : state.zones)
        if (!z.isReleaseTrigger)
            rrGroups.insert(juce::jlimit(1, 8, z.roundRobinIndex));
    const bool hasRr = (rrGroups.size() > 1 && state.roundRobinMode != 2);

    auto root = std::make_unique<juce::XmlElement>("Ableton");
    root->setAttribute("MajorVersion", "5");
    root->setAttribute("MinorVersion", "12.0_12203");
    root->setAttribute("SchemaChangeCount", "3");
    root->setAttribute("Creator", "OWMB");

    auto* samplerEl = root->createNewChildElement("MultiSampler");
    samplerEl->createNewChildElement("LomId")->setAttribute("Value", "0");
    samplerEl->createNewChildElement("IsExpanded")->setAttribute("Value", "true");
    samplerEl->createNewChildElement("UserName")->setAttribute("Value", presetName);
    samplerEl->createNewChildElement("Annotation")->setAttribute("Value", "Exported from OWMB (OpenWav)");

    auto* playerEl = samplerEl->createNewChildElement("Player");
    auto* mapEl = playerEl->createNewChildElement("MultiSampleMap");
    auto* partsEl = mapEl->createNewChildElement("SampleParts");

    int partId = 0;
    for (size_t i = 0; i < state.zones.size(); ++i)
    {
        const auto& z = state.zones[i];
        if (z.isReleaseTrigger)
            continue;

        const juce::String dedupKey = z.filePath + "|" + juce::String(z.isLooping ? 1 : 0)
                                    + "|" + juce::String(z.loopInRatio, 4) + "|" + juce::String(z.loopOutRatio, 4);

        ExportedSample smp;
        auto it = sampleCache.find(dedupKey);
        if (it != sampleCache.end())
        {
            smp = it->second;
        }
        else
        {
            juce::File src(z.filePath);
            juce::String stem = juce::File::createLegalFileName(
                juce::File(z.sampleName.isNotEmpty() ? z.sampleName : src.getFileName()).getFileNameWithoutExtension());
            if (stem.isEmpty())
                stem = "sample_" + juce::String(static_cast<int>(i + 1));

            juce::String wavName = stem + ".wav";
            int suffix = 2;
            while (usedNames.count(wavName.toLowerCase()) > 0)
                wavName = stem + "_" + juce::String(suffix++) + ".wav";
            usedNames.insert(wavName.toLowerCase());

            juce::File destWav = samplesDir.getChildFile(wavName);
            juce::int64 frames = 0;
            double sr = 44100.0;
            if (!writeWavForAdv(z, src, destWav, audioEngine, frames, sr))
                continue;

            smp.wavName = wavName;
            smp.wavFile = destWav;
            smp.frames = frames;
            smp.sampleRate = sr;
            sampleCache[dedupKey] = smp;
        }

        auto* partEl = partsEl->createNewChildElement("MultiSamplePart");
        partEl->setAttribute("Id", partId++);
        partEl->setAttribute("HasImportedSlicePoints", "true");
        partEl->setAttribute("NeedsAnalysisData", "false");

        partEl->createNewChildElement("LomId")->setAttribute("Value", "0");
        partEl->createNewChildElement("Name")->setAttribute("Value", smp.wavName);
        partEl->createNewChildElement("Selection")->setAttribute("Value", "true");
        partEl->createNewChildElement("IsActive")->setAttribute("Value", "true");
        partEl->createNewChildElement("Solo")->setAttribute("Value", "false");

        auto* kr = partEl->createNewChildElement("KeyRange");
        const int kLo = juce::jlimit(0, 127, z.keyLow);
        const int kHi = juce::jlimit(kLo, 127, z.keyHigh);
        kr->createNewChildElement("Min")->setAttribute("Value", kLo);
        kr->createNewChildElement("Max")->setAttribute("Value", kHi);
        kr->createNewChildElement("CrossfadeMin")->setAttribute("Value", kLo);
        kr->createNewChildElement("CrossfadeMax")->setAttribute("Value", kHi);

        auto* vr = partEl->createNewChildElement("VelocityRange");
        const int vLo = juce::jlimit(0, 127, z.velLow);
        const int vHi = juce::jlimit(vLo, 127, z.velHigh);
        vr->createNewChildElement("Min")->setAttribute("Value", vLo);
        vr->createNewChildElement("Max")->setAttribute("Value", vHi);
        vr->createNewChildElement("CrossfadeMin")->setAttribute("Value", vLo);
        vr->createNewChildElement("CrossfadeMax")->setAttribute("Value", vHi);

        auto* srEl = partEl->createNewChildElement("SelectorRange");
        srEl->createNewChildElement("Min")->setAttribute("Value", 0);
        srEl->createNewChildElement("Max")->setAttribute("Value", 127);
        srEl->createNewChildElement("CrossfadeMin")->setAttribute("Value", 0);
        srEl->createNewChildElement("CrossfadeMax")->setAttribute("Value", 127);

        partEl->createNewChildElement("RootKey")->setAttribute("Value", juce::jlimit(0, 127, z.rootNote));
        partEl->createNewChildElement("Detune")->setAttribute("Value", juce::jlimit(-50, 50, juce::roundToInt(z.fineTuneCents)));
        partEl->createNewChildElement("TuneScale")->setAttribute("Value", state.pitchTrackingEnabled ? 100 : 0);
        partEl->createNewChildElement("Panorama")->setAttribute("Value", "0");
        partEl->createNewChildElement("Volume")->setAttribute("Value", juce::String(std::pow(2.0, static_cast<double>(z.gainDb) / 6.0), 6));
        partEl->createNewChildElement("Link")->setAttribute("Value", "false");

        const juce::int64 startFrame = juce::jlimit<juce::int64>(
            0, std::max<juce::int64>(0, smp.frames - 1),
            static_cast<juce::int64>(std::llround(z.sampleStartRatio * static_cast<double>(smp.frames))));
        const juce::int64 endFrame = juce::jlimit<juce::int64>(
            startFrame + 1, std::max<juce::int64>(startFrame + 1, smp.frames),
            static_cast<juce::int64>(std::llround(z.sampleEndRatio * static_cast<double>(smp.frames))));
        partEl->createNewChildElement("SampleStart")->setAttribute("Value", juce::String(startFrame));
        partEl->createNewChildElement("SampleEnd")->setAttribute("Value", juce::String(endFrame));

        const bool zoneLoops = z.isLooping || state.loopingEnabled || (state.useLoopPoints && z.loopMarkersSet);
        auto* slEl = partEl->createNewChildElement("SustainLoop");
        if (zoneLoops && smp.frames > 8)
        {
            const juce::int64 ls = juce::jlimit<juce::int64>(
                0, smp.frames - 2,
                static_cast<juce::int64>(std::llround(z.loopInRatio * static_cast<double>(smp.frames))));
            const juce::int64 le = juce::jlimit<juce::int64>(
                ls + 1, smp.frames,
                static_cast<juce::int64>(std::llround(z.loopOutRatio * static_cast<double>(smp.frames))));
            const int xfadeSamples = static_cast<int>(std::llround((z.loopCrossfadeMs / 1000.0) * smp.sampleRate));
            slEl->createNewChildElement("Start")->setAttribute("Value", juce::String(ls));
            slEl->createNewChildElement("End")->setAttribute("Value", juce::String(le));
            slEl->createNewChildElement("Mode")->setAttribute("Value", 1);
            slEl->createNewChildElement("Crossfade")->setAttribute("Value", std::max(0, xfadeSamples));
            slEl->createNewChildElement("Detune")->setAttribute("Value", 0);
        }
        else
        {
            slEl->createNewChildElement("Start")->setAttribute("Value", 0);
            slEl->createNewChildElement("End")->setAttribute("Value", 0);
            slEl->createNewChildElement("Mode")->setAttribute("Value", 0);
            slEl->createNewChildElement("Crossfade")->setAttribute("Value", 0);
            slEl->createNewChildElement("Detune")->setAttribute("Value", 0);
        }

        auto* rlEl = partEl->createNewChildElement("ReleaseLoop");
        rlEl->createNewChildElement("Start")->setAttribute("Value", 0);
        rlEl->createNewChildElement("End")->setAttribute("Value", juce::String(endFrame));
        rlEl->createNewChildElement("Mode")->setAttribute("Value", 3);
        rlEl->createNewChildElement("Crossfade")->setAttribute("Value", 0);
        rlEl->createNewChildElement("Detune")->setAttribute("Value", 0);

        auto* smpRefEl = partEl->createNewChildElement("SampleRef");
        auto* fileRefEl = smpRefEl->createNewChildElement("FileRef");
        fileRefEl->createNewChildElement("RelativePathType")->setAttribute("Value", 1);
        fileRefEl->createNewChildElement("RelativePath")->setAttribute("Value", samplesDirName + "/" + smp.wavName);
        fileRefEl->createNewChildElement("Path")->setAttribute("Value", smp.wavFile.getFullPathName().replaceCharacter('\\', '/'));
        fileRefEl->createNewChildElement("Type")->setAttribute("Value", 1);
        fileRefEl->createNewChildElement("LivePackName")->setAttribute("Value", "");
        fileRefEl->createNewChildElement("LivePackId")->setAttribute("Value", "");
        fileRefEl->createNewChildElement("OriginalFileSize")->setAttribute("Value", juce::String(smp.wavFile.getSize()));

        smpRefEl->createNewChildElement("LastModDate")->setAttribute("Value", juce::String(smp.wavFile.getLastModificationTime().toMilliseconds() / 1000));
        smpRefEl->createNewChildElement("DefaultDuration")->setAttribute("Value", juce::String(smp.frames));
        smpRefEl->createNewChildElement("DefaultSampleRate")->setAttribute("Value", juce::String(juce::roundToInt(smp.sampleRate)));
    }

    if (partId == 0)
    {
        outError = "Could not export any audio samples for Ableton .adv.";
        return false;
    }

    mapEl->createNewChildElement("LoadInRam")->setAttribute("Value", "false");
    mapEl->createNewChildElement("LayerCrossfade")->setAttribute("Value", "0");
    mapEl->createNewChildElement("RoundRobin")->setAttribute("Value", hasRr ? "true" : "false");
    mapEl->createNewChildElement("RoundRobinMode")->setAttribute("Value", state.roundRobinMode == 1 ? 3 : 0);

    auto* globalsEl = samplerEl->createNewChildElement("Globals");
    globalsEl->createNewChildElement("PlaybackMode")->setAttribute("Value", state.oneShotEnabled ? 1 : 0);

    auto* vpEl = samplerEl->createNewChildElement("VolumeAndPan");
    addManualParam(*vpEl, "VolumeVelScale", juce::String(juce::jlimit(0.0f, 1.0f, state.velocitySensitivity), 4));

    auto* envEl = vpEl->createNewChildElement("Envelope");
    addManualParam(*envEl, "AttackTime", juce::String(juce::jlimit(0.0f, 20000.0f, state.globalAttackMs), 3));
    addManualParam(*envEl, "DecayTime", juce::String(juce::jlimit(0.0f, 20000.0f, state.globalDecayMs), 3));
    addManualParam(*envEl, "SustainLevel", juce::String(juce::jlimit(0.0f, 1.0f, state.globalSustainLevel), 4));
    addManualParam(*envEl, "ReleaseTime", juce::String(juce::jlimit(1.0f, 20000.0f, state.globalReleaseMs), 3));

    const juce::String xmlOut = root->toString();
    const auto utf8 = xmlOut.toRawUTF8();
    const size_t utf8Len = xmlOut.getNumBytesAsUTF8();

    advFile.deleteFile();
    juce::FileOutputStream fos(advFile);
    if (!fos.openedOk())
    {
        outError = "Failed to open output file for Ableton .adv: " + advFile.getFullPathName();
        return false;
    }

    {
        juce::GZIPCompressorOutputStream gz(fos, -1, juce::GZIPCompressorOutputStream::windowBitsGZIP);
        if (!gz.write(utf8, utf8Len))
        {
            outError = "Failed to write GZIP-compressed Ableton .adv data.";
            return false;
        }
        gz.flush();
    }
    fos.flush();

    return advFile.existsAsFile();
}

} // namespace openwav
