#include "BitwigMultisampleFormat.h"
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

bool writeWavForMultisample(const SampleMapZoneState& z,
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

bool BitwigMultisampleFormat::parseFile(const juce::File& multisampleFile,
                                        SampleMapState& outState,
                                        juce::String& outError)
{
    if (!multisampleFile.existsAsFile())
    {
        outError = "Multisample file does not exist.";
        return false;
    }

    juce::ZipFile zip(multisampleFile);
    if (zip.getNumEntries() == 0)
    {
        outError = "Invalid or empty .multisample archive.";
        return false;
    }

    const juce::String safeStem = juce::File::createLegalFileName(multisampleFile.getFileNameWithoutExtension());
    juce::File extractDir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                                .getChildFile("OpenWav")
                                .getChildFile("ImportedMaps")
                                .getChildFile("Multisample_" + (safeStem.isNotEmpty() ? safeStem : "Preset"));
    extractDir.deleteRecursively();
    extractDir.createDirectory();

    for (int i = 0; i < zip.getNumEntries(); ++i)
        zip.uncompressEntry(i, extractDir, true);

    juce::File xmlFile = extractDir.getChildFile("multisample.xml");
    if (!xmlFile.existsAsFile())
    {
        juce::Array<juce::File> xmls;
        extractDir.findChildFiles(xmls, juce::File::findFiles, true, "*.xml");
        for (const auto& f : xmls)
        {
            if (f.getFileName().equalsIgnoreCase("multisample.xml"))
            {
                xmlFile = f;
                break;
            }
        }
    }

    if (!xmlFile.existsAsFile())
    {
        outError = "No multisample.xml found inside .multisample archive.";
        return false;
    }

    auto xml = juce::XmlDocument::parse(xmlFile);
    if (xml == nullptr || !xml->hasTagName("multisample"))
    {
        outError = "Invalid multisample.xml structure.";
        return false;
    }

    // Build fallback lookup map for audio files inside extractDir
    std::map<juce::String, juce::File> audioByRelLower;
    std::map<juce::String, juce::File> audioByNameLower;
    {
        juce::Array<juce::File> allFiles;
        extractDir.findChildFiles(allFiles, juce::File::findFiles, true);
        for (const auto& f : allFiles)
        {
            const auto fn = f.getFileName();
            if (fn.startsWith("._") || fn.startsWith(".") || f.getFullPathName().contains("__MACOSX"))
                continue;
            const auto rel = f.getRelativePathFrom(extractDir).replaceCharacter('\\', '/').toLowerCase();
            audioByRelLower.emplace(rel, f);
            audioByNameLower.emplace(fn.toLowerCase(), f);
        }
    }

    const juce::File xmlBaseDir = xmlFile.getParentDirectory();
    auto resolveSampleFile = [&](const juce::String& rawPath) -> juce::File {
        const juce::String norm = rawPath.trim().replaceCharacter('\\', '/');
        if (norm.isEmpty())
            return {};
        juce::File direct = xmlBaseDir.getChildFile(norm);
        if (direct.existsAsFile())
            return direct;
        juce::File fromRoot = extractDir.getChildFile(norm);
        if (fromRoot.existsAsFile())
            return fromRoot;
        auto itRel = audioByRelLower.find(norm.toLowerCase());
        if (itRel != audioByRelLower.end())
            return itRel->second;
        const juce::String justName = norm.fromLastOccurrenceOf("/", false, false).toLowerCase();
        auto itName = audioByNameLower.find(justName.isNotEmpty() ? justName : norm.toLowerCase());
        if (itName != audioByNameLower.end())
            return itName->second;
        return {};
    };

    SampleMapState parsed;
    const juce::String instName = xml->getStringAttribute("name").trim();
    parsed.instrument.instrumentName = instName.isNotEmpty() ? instName : multisampleFile.getFileNameWithoutExtension();
    parsed.pitchTrackingEnabled = true;
    parsed.oneShotEnabled = false;
    parsed.loopingEnabled = false;
    parsed.useLoopPoints = false;
    parsed.roundRobinMode = 0;

    int pitchOffCount = 0;
    int totalZones = 0;
    std::map<std::tuple<int, int, int, int>, int> rrCounters;

    auto processSampleElement = [&](const juce::XmlElement& smpEl) {
        const juce::String fileAttr = smpEl.getStringAttribute("file");
        juce::File resolved = resolveSampleFile(fileAttr);
        if (!resolved.existsAsFile())
            return;

        SampleMapZoneState z;
        z.filePath = resolved.getFullPathName();
        z.sampleName = resolved.getFileName();
        z.gainDb = juce::jlimit(-24.0f, 12.0f, static_cast<float>(smpEl.getDoubleAttribute("gain", 0.0)));
        z.keyLow = 0;
        z.keyHigh = 127;
        z.rootNote = 60;
        z.velLow = 0;
        z.velHigh = 127;

        bool pitchTrack = true;
        if (auto* keyEl = smpEl.getChildByName("key"))
        {
            z.keyLow = juce::jlimit(0, 127, keyEl->getIntAttribute("low", 0));
            z.keyHigh = juce::jlimit(z.keyLow, 127, keyEl->getIntAttribute("high", 127));
            z.rootNote = juce::jlimit(0, 127, keyEl->getIntAttribute("root", z.keyLow));

            // Bitwig tune attribute is in semitones (can be fractional)
            const double tuneSemis = keyEl->getDoubleAttribute("tune", 0.0);
            if (std::abs(tuneSemis) > 1e-4)
            {
                const int wholeSemis = static_cast<int>(std::llround(tuneSemis));
                const double remCents = (tuneSemis - static_cast<double>(wholeSemis)) * 100.0;
                z.rootNote = juce::jlimit(0, 127, z.rootNote - wholeSemis);
                z.fineTuneCents = juce::jlimit(-100.0f, 100.0f, static_cast<float>(remCents));
            }

            if (keyEl->hasAttribute("track"))
            {
                const juce::String trk = keyEl->getStringAttribute("track").trim().toLowerCase();
                if (trk == "false" || (trk != "true" && trk.getDoubleValue() <= 0.01))
                    pitchTrack = false;
            }
        }
        if (!pitchTrack)
            ++pitchOffCount;

        if (auto* velEl = smpEl.getChildByName("velocity"))
        {
            z.velLow = juce::jlimit(0, 127, velEl->getIntAttribute("low", 0));
            z.velHigh = juce::jlimit(z.velLow, 127, velEl->getIntAttribute("high", 127));
        }

        const juce::String zoneLogic = smpEl.getStringAttribute("zone-logic").trim().toLowerCase();
        if (zoneLogic == "round-robin")
        {
            auto key = std::make_tuple(z.keyLow, z.keyHigh, z.velLow, z.velHigh);
            const int rrIdx = ++rrCounters[key];
            z.roundRobinIndex = juce::jlimit(1, 8, rrIdx);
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
            const double startFrame = smpEl.getDoubleAttribute("sample-start", 0.0);
            const double stopFrame = smpEl.getDoubleAttribute("sample-stop", -1.0);
            if (startFrame > 0.0 && startFrame < static_cast<double>(totalFrames - 8))
                z.sampleStartRatio = juce::jlimit(0.0, 0.999, startFrame / static_cast<double>(totalFrames));
            if (stopFrame > startFrame + 8.0 && stopFrame < static_cast<double>(totalFrames))
                z.sampleEndRatio = juce::jlimit(z.sampleStartRatio + 0.001, 1.0, stopFrame / static_cast<double>(totalFrames));

            if (auto* loopEl = smpEl.getChildByName("loop"))
            {
                const juce::String mode = loopEl->getStringAttribute("mode").trim().toLowerCase();
                if (mode.isNotEmpty() && mode != "off")
                {
                    const double lStart = loopEl->getDoubleAttribute("start", -1.0);
                    const double lStop = loopEl->getDoubleAttribute("stop", -1.0);
                    if (lStart >= 0.0 && lStop > lStart + 8.0 && lStart < static_cast<double>(totalFrames - 8))
                    {
                        const double clampedStop = std::min(static_cast<double>(totalFrames), lStop);
                        z.loopInRatio = juce::jlimit(0.0, 0.999, lStart / static_cast<double>(totalFrames));
                        z.loopOutRatio = juce::jlimit(z.loopInRatio + 0.001, 1.0, clampedStop / static_cast<double>(totalFrames));
                        const double fadeFrac = loopEl->getDoubleAttribute("fade", 0.0);
                        if (fadeFrac > 0.0 && sampleRate > 0.0)
                        {
                            const double loopMs = ((clampedStop - lStart) / sampleRate) * 1000.0;
                            z.loopCrossfadeMs = juce::jlimit(0.0, 500.0, fadeFrac * loopMs);
                        }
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

        z.attackMs = parsed.globalAttackMs;
        z.decayMs = parsed.globalDecayMs;
        z.sustainLevel = parsed.globalSustainLevel;
        z.releaseMs = parsed.globalReleaseMs;

        parsed.zones.push_back(std::move(z));
        ++totalZones;
    };

    for (auto* child : xml->getChildIterator())
    {
        if (child->hasTagName("sample"))
        {
            processSampleElement(*child);
        }
        else if (child->hasTagName("layer"))
        {
            for (auto* layerChild : child->getChildWithTagNameIterator("sample"))
                processSampleElement(*layerChild);
        }
    }

    if (parsed.zones.empty())
    {
        outError = "No valid sample zones found inside .multisample archive.";
        return false;
    }

    if (totalZones > 0 && pitchOffCount == totalZones)
        parsed.pitchTrackingEnabled = false;

    outState = std::move(parsed);
    return true;
}

bool BitwigMultisampleFormat::exportPresetWithSamples(const SampleMapState& state,
                                                      const juce::File& targetFile,
                                                      AudioEngine* audioEngine,
                                                      juce::String& outError)
{
    if (state.zones.empty())
    {
        outError = "No sample zones mapped to export.";
        return false;
    }

    juce::File outFile = targetFile;
    if (!outFile.hasFileExtension("multisample"))
        outFile = outFile.withFileExtension("multisample");

    const juce::String presetName = outFile.getFileNameWithoutExtension().isNotEmpty()
                                        ? outFile.getFileNameWithoutExtension()
                                        : "OWMB_Instrument";

    juce::File tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("owmb_multisample_" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()));
    tempDir.deleteRecursively();
    if (!tempDir.createDirectory())
    {
        outError = "Could not create temporary staging directory.";
        return false;
    }

    auto cleanupTemp = [&]() { tempDir.deleteRecursively(); };

    struct ExportedWav
    {
        juce::String wavName;
        juce::File wavFile;
        juce::int64 frames { 0 };
        double sampleRate { 44100.0 };
    };

    std::map<juce::String, ExportedWav> wavCache;
    std::set<juce::String> usedNames;
    std::vector<ExportedWav> uniqueWavs;

    // Group zones by RR index (Bitwig groups)
    std::set<int> rrSet;
    for (const auto& z : state.zones)
        if (!z.isReleaseTrigger)
            rrSet.insert(juce::jlimit(1, 8, z.roundRobinIndex));
    if (rrSet.empty())
        rrSet.insert(1);
    const bool hasRr = (rrSet.size() > 1 && state.roundRobinMode != 2);

    std::map<int, int> rrToGroupIdx;
    auto rootXml = std::make_unique<juce::XmlElement>("multisample");
    rootXml->setAttribute("name", presetName);

    auto addTextChild = [&](const juce::String& tag, const juce::String& text) {
        auto* el = rootXml->createNewChildElement(tag);
        el->addTextElement(text);
    };
    addTextChild("generator", "OWMB");
    addTextChild("category", "Sampler");
    addTextChild("creator", "OWMB");
    addTextChild("description", "Exported from OWMB (OpenWav)");
    rootXml->createNewChildElement("keywords");

    int gIdx = 0;
    for (int rr : rrSet)
    {
        auto* grpEl = rootXml->createNewChildElement("group");
        grpEl->setAttribute("name", hasRr ? ("RR " + juce::String(rr)) : "Group 1");
        grpEl->setAttribute("color", "d92e24");
        rrToGroupIdx[rr] = gIdx++;
    }

    int exportedSamples = 0;
    for (size_t i = 0; i < state.zones.size(); ++i)
    {
        const auto& z = state.zones[i];
        if (z.isReleaseTrigger)
            continue; // Bitwig .multisample does not support release-triggered zones

        const juce::String dedupKey = z.filePath + "|" + juce::String(z.isLooping ? 1 : 0)
                                    + "|" + juce::String(z.loopInRatio, 4) + "|" + juce::String(z.loopOutRatio, 4);
        ExportedWav wavInfo;
        auto it = wavCache.find(dedupKey);
        if (it != wavCache.end())
        {
            wavInfo = it->second;
        }
        else
        {
            juce::File srcFile(z.filePath);
            juce::String stem = juce::File::createLegalFileName(
                juce::File(z.sampleName.isNotEmpty() ? z.sampleName : srcFile.getFileName()).getFileNameWithoutExtension());
            if (stem.isEmpty())
                stem = "sample_" + juce::String(static_cast<int>(i + 1));

            juce::String wavName = stem + ".wav";
            int suffix = 2;
            while (usedNames.count(wavName.toLowerCase()) > 0)
                wavName = stem + "_" + juce::String(suffix++) + ".wav";
            usedNames.insert(wavName.toLowerCase());

            juce::File destWav = tempDir.getChildFile(wavName);
            juce::int64 frames = 0;
            double sr = 44100.0;
            if (!writeWavForMultisample(z, srcFile, destWav, audioEngine, frames, sr))
                continue;

            wavInfo.wavName = wavName;
            wavInfo.wavFile = destWav;
            wavInfo.frames = frames;
            wavInfo.sampleRate = sr;
            wavCache[dedupKey] = wavInfo;
            uniqueWavs.push_back(wavInfo);
        }

        auto* smpEl = rootXml->createNewChildElement("sample");
        smpEl->setAttribute("file", wavInfo.wavName);
        smpEl->setAttribute("group", rrToGroupIdx[juce::jlimit(1, 8, z.roundRobinIndex)]);
        if (std::abs(z.gainDb) > 0.01f)
            smpEl->setAttribute("gain", juce::String(z.gainDb, 2));

        const double startFrame = std::max(0.0, std::round(z.sampleStartRatio * static_cast<double>(wavInfo.frames)));
        const double stopFrame = std::max(startFrame + 1.0, std::round(z.sampleEndRatio * static_cast<double>(wavInfo.frames)));
        smpEl->setAttribute("sample-start", juce::String(startFrame, 3));
        smpEl->setAttribute("sample-stop", juce::String(stopFrame, 3));
        smpEl->setAttribute("reverse", "false");
        if (hasRr)
            smpEl->setAttribute("zone-logic", "round-robin");

        auto* keyEl = smpEl->createNewChildElement("key");
        keyEl->setAttribute("low", juce::jlimit(0, 127, z.keyLow));
        keyEl->setAttribute("low-fade", 0);
        keyEl->setAttribute("root", juce::jlimit(0, 127, z.rootNote));
        keyEl->setAttribute("high", juce::jlimit(0, 127, z.keyHigh));
        keyEl->setAttribute("high-fade", 0);
        keyEl->setAttribute("track", state.pitchTrackingEnabled ? "1.0000" : "0.0000");
        if (std::abs(z.fineTuneCents) > 0.05f)
            keyEl->setAttribute("tune", juce::String(z.fineTuneCents / 100.0f, 3));

        auto* velEl = smpEl->createNewChildElement("velocity");
        velEl->setAttribute("low", juce::jlimit(0, 127, z.velLow));
        velEl->setAttribute("low-fade", 0);
        velEl->setAttribute("high", juce::jlimit(0, 127, z.velHigh));
        velEl->setAttribute("high-fade", 0);

        const bool zoneLoops = z.isLooping || state.loopingEnabled || (state.useLoopPoints && z.loopMarkersSet);
        if (zoneLoops && wavInfo.frames > 8)
        {
            const double ls = juce::jlimit(0.0, static_cast<double>(wavInfo.frames - 2),
                                           std::round(z.loopInRatio * static_cast<double>(wavInfo.frames)));
            const double le = juce::jlimit(ls + 1.0, static_cast<double>(wavInfo.frames),
                                           std::round(z.loopOutRatio * static_cast<double>(wavInfo.frames)));
            auto* loopEl = smpEl->createNewChildElement("loop");
            loopEl->setAttribute("mode", "loop");
            loopEl->setAttribute("start", juce::String(ls, 3));
            loopEl->setAttribute("stop", juce::String(le, 3));
            if (z.loopCrossfadeMs > 0.1 && wavInfo.sampleRate > 0.0)
            {
                const double loopMs = ((le - ls) / wavInfo.sampleRate) * 1000.0;
                const double fadeFrac = (loopMs > 0.1) ? juce::jlimit(0.0, 1.0, z.loopCrossfadeMs / loopMs) : 0.0;
                if (fadeFrac > 0.0001)
                    loopEl->setAttribute("fade", juce::String(fadeFrac, 4));
            }
        }

        ++exportedSamples;
    }

    if (exportedSamples == 0)
    {
        cleanupTemp();
        outError = "Could not export any audio samples into .multisample archive.";
        return false;
    }

    juce::File xmlFile = tempDir.getChildFile("multisample.xml");
    if (!rootXml->writeTo(xmlFile))
    {
        cleanupTemp();
        outError = "Failed to generate multisample.xml.";
        return false;
    }

    juce::ZipFile::Builder zipBuilder;
    zipBuilder.addFile(xmlFile, 0, "multisample.xml"); // STORED (uncompressed) for Bitwig compatibility
    for (const auto& w : uniqueWavs)
        zipBuilder.addFile(w.wavFile, 0, w.wavName);

    outFile.deleteFile();
    juce::FileOutputStream fos(outFile);
    if (!fos.openedOk() || !zipBuilder.writeToStream(fos, nullptr))
    {
        cleanupTemp();
        outError = "Failed to write .multisample ZIP archive.";
        return false;
    }
    fos.flush();

    cleanupTemp();
    return outFile.existsAsFile();
}

} // namespace openwav
