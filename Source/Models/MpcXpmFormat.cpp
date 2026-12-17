#include "MpcXpmFormat.h"
#include "../Audio/AudioEngine.h"

#include <algorithm>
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

constexpr double kMpcMinus12Db = 0.353000;
constexpr double kMpcPlus6Db   = 1.0;
constexpr double kMpcValRange  = kMpcPlus6Db - kMpcMinus12Db;
constexpr double kMpcMinEnvSec = 0.001;
constexpr double kMpcMaxEnvSec = 100.0;

double mpcGainToDb(double mpcVol)
{
    if (mpcVol <= 0.0001)
        return -24.0;
    const double db = ((mpcVol - kMpcMinus12Db) / kMpcValRange) * 18.0 - 12.0;
    return juce::jlimit(-24.0, 12.0, db);
}

double dbToMpcGain(double db)
{
    const double clamped = std::min(6.0, db);
    const double v = 12.0 + clamped;
    return juce::jlimit(0.0, kMpcPlus6Db, kMpcMinus12Db + (kMpcValRange * v / 18.0));
}

float mpcNormEnvToMs(double norm)
{
    const double n = juce::jlimit(0.0, 1.0, norm);
    const double sec = kMpcMinEnvSec * std::pow(kMpcMaxEnvSec / kMpcMinEnvSec, n);
    return static_cast<float>(sec * 1000.0);
}

double msToMpcNormEnv(float ms)
{
    const double sec = juce::jlimit(kMpcMinEnvSec, kMpcMaxEnvSec, static_cast<double>(ms) / 1000.0);
    return juce::jlimit(0.0, 1.0, std::log(sec / kMpcMinEnvSec) / std::log(kMpcMaxEnvSec / kMpcMinEnvSec));
}

juce::String getChildText(const juce::XmlElement& parent, const juce::String& tag)
{
    if (auto* el = parent.getChildByName(tag))
        return el->getAllSubText();
    return {};
}

int getChildInt(const juce::XmlElement& parent, const juce::String& tag, int fallback)
{
    const juce::String txt = getChildText(parent, tag).trim();
    return txt.isNotEmpty() ? txt.getIntValue() : fallback;
}

double getChildDouble(const juce::XmlElement& parent, const juce::String& tag, double fallback)
{
    const juce::String txt = getChildText(parent, tag).trim();
    return txt.isNotEmpty() ? txt.getDoubleValue() : fallback;
}

void addTextChild(juce::XmlElement& parent, const juce::String& tag, const juce::String& text)
{
    auto* el = parent.createNewChildElement(tag);
    el->addTextElement(text);
}

class MpcSampleResolver
{
public:
    explicit MpcSampleResolver(const juce::File& xpmFile)
        : baseDir(xpmFile.getParentDirectory())
    {
    }

    juce::File resolve(const juce::String& sampleName)
    {
        if (sampleName.trim().isEmpty())
            return {};

        // 1. Direct exact / common extensions in same directory
        const juce::StringArray exts { ".WAV", ".wav", ".aif", ".aiff", ".flac", "" };
        for (const auto& ext : exts)
        {
            juce::File f = baseDir.getChildFile(sampleName + ext);
            if (f.existsAsFile())
                return f;
        }

        // 2. Lazy case-insensitive recursive index in baseDir (and sibling Samples folder)
        ensureIndexed();

        const juce::String lowerFull = sampleName.toLowerCase();
        auto itExact = byLowerName.find(lowerFull);
        if (itExact != byLowerName.end())
            return itExact->second;

        auto itWav = byLowerName.find(lowerFull + ".wav");
        if (itWav != byLowerName.end())
            return itWav->second;

        auto itStem = byLowerStem.find(lowerFull);
        if (itStem != byLowerStem.end())
            return itStem->second;

        const juce::String trimmedStem = sampleName.trim().toLowerCase();
        auto itTrimStem = byLowerStem.find(trimmedStem);
        if (itTrimStem != byLowerStem.end())
            return itTrimStem->second;

        return {};
    }

private:
    void ensureIndexed()
    {
        if (indexed)
            return;
        indexed = true;

        auto scan = [&](const juce::File& dir) {
            if (!dir.isDirectory())
                return;
            juce::Array<juce::File> files;
            dir.findChildFiles(files, juce::File::findFiles, true,
                               "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
            for (const auto& f : files)
            {
                const auto fn = f.getFileName();
                if (fn.startsWith("._") || fn.startsWith(".") || f.getFullPathName().contains("__MACOSX"))
                    continue;
                byLowerName.emplace(fn.toLowerCase(), f);
                byLowerStem.emplace(f.getFileNameWithoutExtension().toLowerCase(), f);
            }
        };

        scan(baseDir);
        scan(baseDir.getParentDirectory().getChildFile("Samples"));
    }

    juce::File baseDir;
    bool indexed { false };
    std::map<juce::String, juce::File> byLowerName;
    std::map<juce::String, juce::File> byLowerStem;
};

bool writeWavForMpc(const SampleMapZoneState& z,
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

} // namespace

bool MpcXpmFormat::parseFile(const juce::File& xpmFile,
                             SampleMapState& outState,
                             juce::String& outError)
{
    if (!xpmFile.existsAsFile())
    {
        outError = "MPC .xpm file does not exist.";
        return false;
    }

    auto xml = juce::XmlDocument::parse(xpmFile);
    if (xml == nullptr || !xml->hasTagName("MPCVObject"))
    {
        outError = "Not a valid Akai MPC XML (.xpm) program file.";
        return false;
    }

    auto* programEl = xml->getChildByName("Program");
    if (programEl == nullptr)
    {
        outError = "No <Program> element found inside MPC .xpm file.";
        return false;
    }

    const juce::String progType = programEl->getStringAttribute("type", "Keygroup").trim();
    const bool isDrum = progType.equalsIgnoreCase("Drum");
    if (!isDrum && !progType.equalsIgnoreCase("Keygroup"))
    {
        outError = "Unsupported MPC program type: " + progType;
        return false;
    }

    auto* instrumentsEl = programEl->getChildByName("Instruments");
    if (instrumentsEl == nullptr)
    {
        outError = "No <Instruments> section found in MPC .xpm file.";
        return false;
    }

    // For Drum programs, map Instrument number -> MIDI note via <PadNoteMap>
    std::map<int, int> padInstrumentToNote;
    if (isDrum)
    {
        if (auto* padNoteMap = programEl->getChildByName("PadNoteMap"))
        {
            for (auto* padNote : padNoteMap->getChildWithTagNameIterator("PadNote"))
            {
                const int padNum = padNote->getIntAttribute("number", -1);
                const int midiNote = getChildInt(*padNote, "Note", -1);
                if (padNum > 0 && midiNote >= 0 && midiNote <= 127)
                    padInstrumentToNote[padNum] = midiNote;
            }
        }
    }

    const int numKeygroups = isDrum ? 128 : getChildInt(*programEl, "KeygroupNumKeygroups", 128);
    const juce::String progName = getChildText(*programEl, "ProgramName").trim();

    SampleMapState parsed;
    parsed.instrument.instrumentName = progName.isNotEmpty() ? progName : xpmFile.getFileNameWithoutExtension();
    parsed.pitchTrackingEnabled = !isDrum;
    parsed.oneShotEnabled = isDrum;
    parsed.loopingEnabled = false;
    parsed.useLoopPoints = false;
    parsed.roundRobinMode = 0;

    MpcSampleResolver resolver(xpmFile);
    bool appliedGlobalEnv = false;
    int totalZones = 0;
    int oneShotCount = 0;
    int pitchOffCount = 0;
    bool hasRandomRr = false;

    for (auto* instEl : instrumentsEl->getChildWithTagNameIterator("Instrument"))
    {
        const int instNum = instEl->getIntAttribute("number", 0);
        if (!isDrum && instNum > numKeygroups)
            continue;

        int keyLow = juce::jlimit(0, 127, instNum);
        int keyHigh = keyLow;
        if (isDrum)
        {
            auto itNote = padInstrumentToNote.find(instNum);
            if (itNote != padInstrumentToNote.end())
            {
                keyLow = itNote->second;
                keyHigh = itNote->second;
            }
            else
            {
                keyLow = juce::jlimit(0, 127, 35 + instNum);
                keyHigh = keyLow;
            }
        }
        else
        {
            keyLow = juce::jlimit(0, 127, getChildInt(*instEl, "LowNote", 0));
            keyHigh = juce::jlimit(keyLow, 127, getChildInt(*instEl, "HighNote", 127));
        }

        const bool ignoreBaseNote = getChildText(*instEl, "IgnoreBaseNote").trim().equalsIgnoreCase("True");
        const int zonePlay = getChildInt(*instEl, "ZonePlay", 1); // 0=Cycle, 1=Velocity, 2=Random
        if (zonePlay == 2)
            hasRandomRr = true;

        const int triggerMode = getChildInt(*instEl, "TriggerMode", -1);
        bool isOneShot = isDrum;
        bool isRelease = false;
        if (triggerMode < 0)
        {
            isOneShot = getChildText(*instEl, "OneShot").trim().equalsIgnoreCase("True") || isDrum;
        }
        else
        {
            if (triggerMode == 0) isOneShot = true;
            else if (triggerMode == 1) isRelease = true;
            else isOneShot = false;
        }

        const float atkMs = juce::jlimit(0.0f, 2000.0f, mpcNormEnvToMs(getChildDouble(*instEl, "VolumeAttack", 0.0)));
        const float decMs = juce::jlimit(0.0f, 2000.0f, mpcNormEnvToMs(getChildDouble(*instEl, "VolumeDecay", 0.0023)));
        const float susLvl = juce::jlimit(0.0f, 1.0f, static_cast<float>(getChildDouble(*instEl, "VolumeSustain", 1.0)));
        const float relMs = juce::jlimit(5.0f, 5000.0f, mpcNormEnvToMs(getChildDouble(*instEl, "VolumeRelease", 0.0)));
        const float velSens = juce::jlimit(0.0f, 1.0f, static_cast<float>(getChildDouble(*instEl, "VelocitySensitivity", 1.0)));

        auto* layersEl = instEl->getChildByName("Layers");
        if (layersEl == nullptr)
            continue;

        int layerRrCounter = 0;
        for (auto* layerEl : layersEl->getChildWithTagNameIterator("Layer"))
        {
            const juce::String activeTxt = getChildText(*layerEl, "Active").trim();
            if (activeTxt.isNotEmpty() && !activeTxt.equalsIgnoreCase("True"))
                continue;

            const juce::String smpName = getChildText(*layerEl, "SampleName");
            if (smpName.trim().isEmpty())
                continue;

            juce::File resolved = resolver.resolve(smpName);
            if (!resolved.existsAsFile())
                continue;

            SampleMapZoneState z;
            z.filePath = resolved.getFullPathName();
            z.sampleName = resolved.getFileName();
            z.keyLow = keyLow;
            z.keyHigh = keyHigh;
            z.velLow = juce::jlimit(0, 127, getChildInt(*layerEl, "VelStart", 0));
            z.velHigh = juce::jlimit(z.velLow, 127, getChildInt(*layerEl, "VelEnd", 127));
            if (z.velLow == 0 && z.velHigh == 0)
                z.velHigh = 127;

            // MPC stores RootNote offset by +1 relative to MIDI note numbers
            const juce::String rootTxt = getChildText(*layerEl, "RootNote").trim();
            if (rootTxt.isNotEmpty())
            {
                const int rawRoot = rootTxt.getIntValue();
                z.rootNote = (rawRoot > 0) ? juce::jlimit(0, 127, rawRoot - 1) : keyLow;
            }
            else
            {
                z.rootNote = keyLow;
            }

            const juce::String pitchTxt = getChildText(*layerEl, "Pitch").trim();
            double tuneSemis = 0.0;
            if (pitchTxt.isNotEmpty())
                tuneSemis = pitchTxt.getDoubleValue();
            else
                tuneSemis = getChildDouble(*layerEl, "TuneCoarse", 0.0) + (getChildDouble(*layerEl, "TuneFine", 0.0) / 100.0);

            if (std::abs(tuneSemis) > 1e-4)
            {
                const int wholeSemis = static_cast<int>(std::llround(tuneSemis));
                z.rootNote = juce::jlimit(0, 127, z.rootNote - wholeSemis);
                z.fineTuneCents = juce::jlimit(-100.0f, 100.0f, static_cast<float>((tuneSemis - static_cast<double>(wholeSemis)) * 100.0));
            }

            const juce::String volTxt = getChildText(*layerEl, "Volume").trim();
            if (volTxt.isNotEmpty())
                z.gainDb = static_cast<float>(mpcGainToDb(volTxt.getDoubleValue()));

            z.attackMs = atkMs;
            z.decayMs = decMs;
            z.sustainLevel = susLvl;
            z.releaseMs = relMs;
            z.isReleaseTrigger = isRelease;

            if (zonePlay == 0 || zonePlay == 2)
                z.roundRobinIndex = juce::jlimit(1, 8, ++layerRrCounter);

            if (isOneShot)
                ++oneShotCount;
            const juce::String ktTxt = getChildText(*layerEl, "KeyTrack").trim();
            if (isDrum || ignoreBaseNote || ktTxt.equalsIgnoreCase("False"))
                ++pitchOffCount;

            if (!appliedGlobalEnv)
            {
                parsed.globalAttackMs = atkMs;
                parsed.globalDecayMs = decMs;
                parsed.globalSustainLevel = susLvl;
                parsed.globalReleaseMs = relMs;
                parsed.velocitySensitivity = velSens;
                appliedGlobalEnv = true;
            }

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
                const juce::int64 sliceStart = getChildInt(*layerEl, "SliceStart", 0);
                const juce::int64 sliceEnd = getChildInt(*layerEl, "SliceEnd", 0);
                if (sliceStart > 0 && sliceStart < totalFrames - 8)
                    z.sampleStartRatio = juce::jlimit(0.0, 0.999, static_cast<double>(sliceStart) / static_cast<double>(totalFrames));
                if (sliceEnd > sliceStart + 8 && sliceEnd < totalFrames)
                    z.sampleEndRatio = juce::jlimit(z.sampleStartRatio + 0.001, 1.0, static_cast<double>(sliceEnd) / static_cast<double>(totalFrames));

                const int sliceLoop = getChildInt(*layerEl, "SliceLoop", 0);
                if (sliceLoop > 0 && !isOneShot)
                {
                    const juce::int64 lStart = getChildInt(*layerEl, "SliceLoopStart", 0);
                    const juce::int64 lEnd = (sliceEnd > lStart + 8) ? std::min(totalFrames, sliceEnd) : totalFrames;
                    if (lStart >= 0 && lEnd > lStart + 8 && lStart < totalFrames - 8)
                    {
                        z.loopInRatio = juce::jlimit(0.0, 0.999, static_cast<double>(lStart) / static_cast<double>(totalFrames));
                        z.loopOutRatio = juce::jlimit(z.loopInRatio + 0.001, 1.0, static_cast<double>(lEnd) / static_cast<double>(totalFrames));
                        const int xfadeSamples = getChildInt(*layerEl, "SliceLoopCrossfade", 0);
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

            parsed.zones.push_back(std::move(z));
            ++totalZones;
        }
    }

    if (parsed.zones.empty())
    {
        outError = "No valid sample layers could be resolved from the MPC .xpm file.";
        return false;
    }

    if (totalZones > 0 && oneShotCount == totalZones)
        parsed.oneShotEnabled = true;
    if (totalZones > 0 && pitchOffCount == totalZones)
        parsed.pitchTrackingEnabled = false;
    if (hasRandomRr)
        parsed.roundRobinMode = 1;

    outState = std::move(parsed);
    return true;
}

bool MpcXpmFormat::exportPresetWithSamples(const SampleMapState& state,
                                           const juce::File& targetXpmFile,
                                           AudioEngine* audioEngine,
                                           juce::String& outError)
{
    if (state.zones.empty())
    {
        outError = "No sample zones mapped to export.";
        return false;
    }

    juce::File xpmFile = targetXpmFile;
    if (!xpmFile.hasFileExtension("xpm"))
        xpmFile = xpmFile.withFileExtension("xpm");

    const juce::String presetName = xpmFile.getFileNameWithoutExtension().isNotEmpty()
                                        ? xpmFile.getFileNameWithoutExtension()
                                        : "OWMB_Keygroup";
    const juce::File targetDir = xpmFile.getParentDirectory();
    if (!targetDir.createDirectory())
    {
        outError = "Could not create destination directory.";
        return false;
    }

    struct ExportedSample
    {
        juce::String stem;
        juce::int64 frames { 0 };
        double sampleRate { 44100.0 };
    };

    std::map<juce::String, ExportedSample> sampleCache;
    std::set<juce::String> usedStems;

    struct LayerEntry
    {
        SampleMapZoneState zone;
        ExportedSample sample;
    };

    struct KeygroupBucket
    {
        int keyLow { 0 };
        int keyHigh { 127 };
        bool isRelease { false };
        bool isRr { false };
        int velLow { 0 };
        int velHigh { 127 };
        std::vector<LayerEntry> layers;
    };

    // Detect if any (keyLow, keyHigh, velLow, velHigh) bucket has >1 RR group
    std::map<std::tuple<int, int, int, int>, std::set<int>> rrBuckets;
    for (const auto& z : state.zones)
        if (!z.isReleaseTrigger)
            rrBuckets[{ z.keyLow, z.keyHigh, z.velLow, z.velHigh }].insert(juce::jlimit(1, 8, z.roundRobinIndex));

    std::vector<KeygroupBucket> keygroups;

    for (size_t i = 0; i < state.zones.size(); ++i)
    {
        const auto& z = state.zones[i];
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
            juce::String rawStem = juce::File::createLegalFileName(
                juce::File(z.sampleName.isNotEmpty() ? z.sampleName : src.getFileName()).getFileNameWithoutExtension());
            if (rawStem.isEmpty())
                rawStem = "sample_" + juce::String(static_cast<int>(i + 1));

            const juce::String cleanPrefix = juce::File::createLegalFileName(presetName);
            if (!rawStem.startsWithIgnoreCase(cleanPrefix))
                rawStem = cleanPrefix + "_" + rawStem;

            juce::String stem = rawStem;
            int suffix = 2;
            while (usedStems.count(stem.toLowerCase()) > 0)
                stem = rawStem + "_" + juce::String(suffix++);
            usedStems.insert(stem.toLowerCase());

            // Akai MPC expects uppercase .WAV files in the same folder as the .xpm
            juce::File destWav = targetDir.getChildFile(stem + ".WAV");
            juce::int64 frames = 0;
            double sr = 44100.0;
            if (!writeWavForMpc(z, src, destWav, audioEngine, frames, sr))
                continue;

            smp.stem = stem;
            smp.frames = frames;
            smp.sampleRate = sr;
            sampleCache[dedupKey] = smp;
        }

        const bool isRrZone = !z.isReleaseTrigger && state.roundRobinMode != 2
                           && rrBuckets[{ z.keyLow, z.keyHigh, z.velLow, z.velHigh }].size() > 1;

        KeygroupBucket* targetKg = nullptr;
        for (auto& kg : keygroups)
        {
            if (kg.keyLow == z.keyLow && kg.keyHigh == z.keyHigh
                && kg.isRelease == z.isReleaseTrigger && kg.isRr == isRrZone
                && kg.layers.size() < 4)
            {
                if (!isRrZone || (kg.velLow == z.velLow && kg.velHigh == z.velHigh))
                {
                    targetKg = &kg;
                    break;
                }
            }
        }

        if (targetKg == nullptr)
        {
            if (keygroups.size() >= 128)
                continue;
            KeygroupBucket kg;
            kg.keyLow = z.keyLow;
            kg.keyHigh = z.keyHigh;
            kg.isRelease = z.isReleaseTrigger;
            kg.isRr = isRrZone;
            kg.velLow = z.velLow;
            kg.velHigh = z.velHigh;
            keygroups.push_back(std::move(kg));
            targetKg = &keygroups.back();
        }

        targetKg->layers.push_back({ z, smp });
    }

    if (keygroups.empty())
    {
        outError = "Could not export any audio samples for MPC .xpm.";
        return false;
    }

    auto root = std::make_unique<juce::XmlElement>("MPCVObject");
    auto* versionEl = root->createNewChildElement("Version");
    addTextChild(*versionEl, "File_Version", "2.1");
    addTextChild(*versionEl, "Platform", "Linux");

    auto* programEl = root->createNewChildElement("Program");
    programEl->setAttribute("type", "Keygroup");
    addTextChild(*programEl, "ProgramName", presetName);
    programEl->createNewChildElement("ProgramPads-v2.11.6.6");
    addTextChild(*programEl, "KeygroupPitchBendRange", "0.167");
    addTextChild(*programEl, "KeygroupWheelToLfo", "1.000000");

    auto* instrumentsEl = programEl->createNewChildElement("Instruments");

    for (size_t kIdx = 0; kIdx < keygroups.size(); ++kIdx)
    {
        const auto& kg = keygroups[kIdx];
        const auto& firstZone = kg.layers[0].zone;

        auto* instEl = instrumentsEl->createNewChildElement("Instrument");
        instEl->setAttribute("number", static_cast<int>(kIdx + 1));

        addTextChild(*instEl, "LowNote", juce::String(juce::jlimit(0, 127, kg.keyLow)));
        addTextChild(*instEl, "HighNote", juce::String(juce::jlimit(0, 127, kg.keyHigh)));
        addTextChild(*instEl, "IgnoreBaseNote", state.pitchTrackingEnabled ? "False" : "True");
        addTextChild(*instEl, "VelocitySensitivity", juce::String(juce::jlimit(0.0f, 1.0f, state.velocitySensitivity), 2));

        addTextChild(*instEl, "VolumeAttack", juce::String(msToMpcNormEnv(firstZone.attackMs), 6));
        addTextChild(*instEl, "VolumeHold", "0.000000");
        addTextChild(*instEl, "VolumeDecay", juce::String(msToMpcNormEnv(firstZone.decayMs), 6));
        addTextChild(*instEl, "VolumeSustain", juce::String(juce::jlimit(0.0f, 1.0f, firstZone.sustainLevel), 6));
        addTextChild(*instEl, "VolumeRelease", juce::String(msToMpcNormEnv(firstZone.releaseMs), 6));
        addTextChild(*instEl, "VolumeAttackCurve", "0.500000");
        addTextChild(*instEl, "VolumeDecayCurve", "0.500000");
        addTextChild(*instEl, "VolumeReleaseCurve", "0.500000");

        const int zonePlayVal = kg.isRr ? (state.roundRobinMode == 1 ? 2 : 0) : 1;
        addTextChild(*instEl, "ZonePlay", juce::String(zonePlayVal));

        const int trigMode = kg.isRelease ? 1 : (state.oneShotEnabled ? 0 : 2);
        addTextChild(*instEl, "TriggerMode", juce::String(trigMode));

        auto* lfoEl = instEl->createNewChildElement("LFO");
        lfoEl->setAttribute("LfoNum", "0");
        addTextChild(*lfoEl, "Type", "Sine");
        addTextChild(*lfoEl, "Rate", "0.700000");
        addTextChild(*lfoEl, "LfoPitch", "0.044000");

        auto* layersEl = instEl->createNewChildElement("Layers");
        for (size_t lIdx = 0; lIdx < kg.layers.size(); ++lIdx)
        {
            const auto& entry = kg.layers[lIdx];
            const auto& z = entry.zone;
            const auto& smp = entry.sample;

            auto* layerEl = layersEl->createNewChildElement("Layer");
            layerEl->setAttribute("number", static_cast<int>(lIdx + 1));

            addTextChild(*layerEl, "Active", "True");
            addTextChild(*layerEl, "Volume", juce::String(dbToMpcGain(z.gainDb), 6));
            addTextChild(*layerEl, "Pan", "0.500000");

            const double tuneSemis = static_cast<double>(z.fineTuneCents) / 100.0;
            const int coarse = static_cast<int>(std::llround(tuneSemis));
            const int fine = static_cast<int>(std::llround((tuneSemis - static_cast<double>(coarse)) * 100.0));
            addTextChild(*layerEl, "Pitch", juce::String(tuneSemis, 4));
            addTextChild(*layerEl, "TuneCoarse", juce::String(coarse));
            addTextChild(*layerEl, "TuneFine", juce::String(fine));

            addTextChild(*layerEl, "VelStart", juce::String(juce::jlimit(0, 127, z.velLow)));
            addTextChild(*layerEl, "VelEnd", juce::String(juce::jlimit(0, 127, z.velHigh)));

            addTextChild(*layerEl, "SampleStart", "0");
            addTextChild(*layerEl, "SampleEnd", "0");
            addTextChild(*layerEl, "LoopStart", "0");
            addTextChild(*layerEl, "LoopEnd", "0");
            addTextChild(*layerEl, "LoopCrossfadeLength", "0");
            addTextChild(*layerEl, "LoopTune", "0");

            // MPC RootNote is +1 above standard MIDI note numbers
            addTextChild(*layerEl, "RootNote", juce::String(juce::jlimit(0, 127, z.rootNote) + 1));
            addTextChild(*layerEl, "KeyTrack", state.pitchTrackingEnabled ? "True" : "False");
            addTextChild(*layerEl, "SampleName", smp.stem);
            addTextChild(*layerEl, "PitchRandom", "0.000000");
            addTextChild(*layerEl, "VolumeRandom", "0.000000");
            addTextChild(*layerEl, "PanRandom", "0.000000");
            addTextChild(*layerEl, "OffsetRandom", "0.000000");
            addTextChild(*layerEl, "SampleFile", "");
            addTextChild(*layerEl, "SliceIndex", "129");
            addTextChild(*layerEl, "Direction", "0");
            addTextChild(*layerEl, "Offset", "0");

            const juce::int64 sliceStart = juce::jlimit<juce::int64>(
                0, std::max<juce::int64>(0, smp.frames - 1),
                static_cast<juce::int64>(std::llround(z.sampleStartRatio * static_cast<double>(smp.frames))));
            const juce::int64 sliceEnd = juce::jlimit<juce::int64>(
                sliceStart + 1, std::max<juce::int64>(sliceStart + 1, smp.frames),
                static_cast<juce::int64>(std::llround(z.sampleEndRatio * static_cast<double>(smp.frames))));
            addTextChild(*layerEl, "SliceStart", juce::String(sliceStart));

            const bool zoneLoops = z.isLooping || state.loopingEnabled || (state.useLoopPoints && z.loopMarkersSet);
            if (zoneLoops && smp.frames > 8 && !state.oneShotEnabled)
            {
                const juce::int64 ls = juce::jlimit<juce::int64>(
                    0, smp.frames - 2,
                    static_cast<juce::int64>(std::llround(z.loopInRatio * static_cast<double>(smp.frames))));
                const juce::int64 le = juce::jlimit<juce::int64>(
                    ls + 1, smp.frames,
                    static_cast<juce::int64>(std::llround(z.loopOutRatio * static_cast<double>(smp.frames))));
                const int xfadeFrames = static_cast<int>(std::llround((z.loopCrossfadeMs / 1000.0) * smp.sampleRate));

                addTextChild(*layerEl, "SliceLoopStart", juce::String(ls));
                addTextChild(*layerEl, "SliceEnd", juce::String(le));
                addTextChild(*layerEl, "SliceLoop", "1");
                addTextChild(*layerEl, "SliceLoopCrossfade", juce::String(std::max(0, xfadeFrames)));
                addTextChild(*layerEl, "SliceTailPosition", "0.500000");
                addTextChild(*layerEl, "SliceTailLength", "0.000000");
            }
            else
            {
                addTextChild(*layerEl, "SliceEnd", juce::String(sliceEnd));
                addTextChild(*layerEl, "SliceLoop", "0");
            }
        }
    }

    addTextChild(*programEl, "KeygroupNumKeygroups", juce::String(static_cast<int>(keygroups.size())));

    if (!root->writeTo(xpmFile))
    {
        outError = "Failed to write MPC .xpm file: " + xpmFile.getFullPathName();
        return false;
    }

    return true;
}

} // namespace openwav
