#include "DecentSamplerFormat.h"
#include "../Audio/AudioEngine.h"
#include <map>
#include <set>
#include <tuple>
#include <cmath>
#include <algorithm>

namespace openwav
{

namespace
{

double parseDecentVolumeDb(const juce::String& raw, double fallbackDb = 0.0)
{
    auto t = raw.trim();
    if (t.isEmpty())
        return fallbackDb;

    if (t.endsWithIgnoreCase("dB"))
        return t.dropLastCharacters(2).trim().getDoubleValue();

    // Linear amplitude (0.0 .. 1.0+) if no "dB" suffix
    const double val = t.getDoubleValue();
    if (t.containsChar('-') || val > 2.0)
        return val; // Treated as dB
    if (val <= 0.00001)
        return -60.0;
    return juce::Decibels::gainToDecibels(val, -60.0);
}

int parseDecentMidiNote(const juce::String& raw, int fallbackNote)
{
    auto t = raw.trim();
    if (t.isEmpty())
        return fallbackNote;
    if (t.containsOnly("0123456789-+"))
        return juce::jlimit(0, 127, t.getIntValue());

    // Note name e.g. C4, F#3, Bb2
    const juce::String upper = t.toUpperCase();
    int pos = 0;
    int semitone = 0;
    switch (static_cast<char>(upper[0]))
    {
        case 'C': semitone = 0; break;
        case 'D': semitone = 2; break;
        case 'E': semitone = 4; break;
        case 'F': semitone = 5; break;
        case 'G': semitone = 7; break;
        case 'A': semitone = 9; break;
        case 'B': semitone = 11; break;
        default: return fallbackNote;
    }
    ++pos;
    if (pos < upper.length())
    {
        if (upper[pos] == '#') { ++semitone; ++pos; }
        else if (t[pos] == 'b' || upper[pos] == 'B') { --semitone; ++pos; }
    }
    const int octave = upper.substring(pos).getIntValue();
    return juce::jlimit(0, 127, (octave + 1) * 12 + semitone);
}

juce::File resolveDsRelativeFile(const juce::File& baseDir, const juce::String& rawPath)
{
    juce::String clean = rawPath.trim().unquoted().replaceCharacter('\\', '/');
    while (clean.startsWith("./"))
        clean = clean.substring(2);
    if (clean.isEmpty())
        return {};

    auto tryRoot = [&](const juce::File& root) -> juce::File
    {
        if (!root.isDirectory())
            return {};

        juce::File direct = root.getChildFile(clean);
        if (direct.existsAsFile())
            return direct;

        // Case-insensitive path segment walk (handles Windows-authored libraries on macOS/Linux)
        juce::StringArray segs;
        segs.addTokens(clean, "/", "");
        segs.removeEmptyStrings();
        juce::File cur = root;
        for (int i = 0; i < segs.size(); ++i)
        {
            const juce::String& seg = segs[i];
            if (seg == "..")
            {
                cur = cur.getParentDirectory();
                continue;
            }
            juce::File exact = cur.getChildFile(seg);
            if (exact.exists())
            {
                cur = exact;
                continue;
            }
            bool matched = false;
            juce::Array<juce::File> children = cur.findChildFiles(
                (i + 1 == segs.size()) ? juce::File::findFiles : juce::File::findDirectories, false);
            for (const auto& ch : children)
            {
                if (ch.getFileName().equalsIgnoreCase(seg))
                {
                    cur = ch;
                    matched = true;
                    break;
                }
            }
            if (!matched)
                return {};
        }
        return cur.existsAsFile() ? cur : juce::File();
    };

    if (auto f = tryRoot(baseDir); f.existsAsFile())
        return f;
    // Many DS libraries keep .dspreset in Presets/ while Samples/ and Images/ sit one folder up
    if (auto f = tryRoot(baseDir.getParentDirectory()); f.existsAsFile())
        return f;

    const juce::String fn = juce::File(clean).getFileName();
    const char* fallbackDirs[] = { "Samples", "Images", "Artwork", "Resources", "UI", "Graphics" };
    for (const char* sub : fallbackDirs)
    {
        if (auto f = baseDir.getChildFile(sub).getChildFile(fn); f.existsAsFile())
            return f;
        if (auto f = baseDir.getParentDirectory().getChildFile(sub).getChildFile(fn); f.existsAsFile())
            return f;
    }
    if (auto f = baseDir.getChildFile(fn); f.existsAsFile())
        return f;

    return baseDir.getChildFile(clean);
}

bool writeOrCopyZoneAudioToWav(const SampleMapZoneState& z,
                               const juce::File& targetWav,
                               AudioEngine* engine,
                               juce::int64& outTotalFrames,
                               double& outSampleRate)
{
    outTotalFrames = 0;
    outSampleRate = 44100.0;

    juce::AudioBuffer<float> zoneBuffer;
    double sr = 44100.0;
    bool gotBuffer = false;

    if (engine != nullptr)
        gotBuffer = engine->getCachedSampleCopy(z.filePath, zoneBuffer, sr);

    if (!gotBuffer)
    {
        juce::File srcFile(z.filePath);
        if (srcFile.existsAsFile())
        {
            juce::AudioFormatManager localFm;
            localFm.registerBasicFormats();
            juce::AudioFormatManager& fm = (engine != nullptr) ? engine->getFormatManager() : localFm;
            std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(srcFile));
            if (reader != nullptr && reader->lengthInSamples > 0 && reader->numChannels > 0)
            {
                sr = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
                const int len = static_cast<int>(reader->lengthInSamples);
                zoneBuffer.setSize(static_cast<int>(reader->numChannels), len);
                reader->read(&zoneBuffer, 0, len, 0, true, true);
                gotBuffer = true;
            }
        }
    }

    if (!gotBuffer && engine != nullptr && engine->getCurrentFile().getFullPathName() == z.filePath)
        gotBuffer = engine->getAudioBufferCopy(zoneBuffer, sr);

    if (gotBuffer && zoneBuffer.getNumSamples() > 0)
    {
        outTotalFrames = zoneBuffer.getNumSamples();
        outSampleRate = (sr > 0.0) ? sr : 44100.0;

        juce::StringPairArray wavMeta;
        wavMeta.set("MidiUnityNote", juce::String(juce::jlimit(0, 127, z.rootNote)));
        if ((z.isLooping || z.loopMarkersSet) && outTotalFrames > 4)
        {
            const juce::int64 ls = juce::jlimit<juce::int64>(
                0, outTotalFrames - 2, static_cast<juce::int64>(std::llround(z.loopInRatio * static_cast<double>(outTotalFrames))));
            const juce::int64 le = juce::jlimit<juce::int64>(
                ls + 1, outTotalFrames - 1, static_cast<juce::int64>(std::llround(z.loopOutRatio * static_cast<double>(outTotalFrames))) - 1);
            wavMeta.set("NumSampleLoops", "1");
            wavMeta.set("Loop0Identifier", "0");
            wavMeta.set("Loop0Type", "0");
            wavMeta.set("Loop0Start", juce::String(ls));
            wavMeta.set("Loop0End", juce::String(le));
            wavMeta.set("Loop0Fraction", "0");
            wavMeta.set("Loop0PlayCount", "0");
        }

        targetWav.deleteFile();
        std::unique_ptr<juce::FileOutputStream> outStream(targetWav.createOutputStream());
        if (outStream != nullptr)
        {
            juce::WavAudioFormat wavFormat;
            std::unique_ptr<juce::AudioFormatWriter> writer(
                wavFormat.createWriterFor(outStream.get(), outSampleRate,
                                          static_cast<unsigned int>(zoneBuffer.getNumChannels()),
                                          24, wavMeta, 0));
            if (writer != nullptr)
            {
                outStream.release();
                return writer->writeFromAudioSampleBuffer(zoneBuffer, 0, zoneBuffer.getNumSamples());
            }
        }
    }

    juce::File srcFile(z.filePath);
    if (srcFile.existsAsFile())
    {
        juce::AudioFormatManager localFm;
        localFm.registerBasicFormats();
        if (std::unique_ptr<juce::AudioFormatReader> reader = std::unique_ptr<juce::AudioFormatReader>(localFm.createReaderFor(srcFile)))
        {
            outTotalFrames = reader->lengthInSamples;
            outSampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
        }
        targetWav.deleteFile();
        return srcFile.copyFileTo(targetWav);
    }

    return false;
}

bool stageAssetsToDirectory(const SampleMapState& state,
                            const juce::File& samplesDir,
                            const juce::String& samplesRelPrefix,
                            const juce::File& artworkDir,
                            const juce::String& artworkRelPrefix,
                            AudioEngine* engine,
                            std::vector<DecentSamplerFormat::ResolvedZoneAsset>& outAssets,
                            juce::String& outRelBgImage,
                            std::map<juce::String, juce::String>& outRelKnobFilmstrips,
                            juce::String& outError)
{
    samplesDir.createDirectory();
    outAssets.clear();
    outRelBgImage.clear();
    outRelKnobFilmstrips.clear();

    struct CachedExportedFile
    {
        juce::String relPath;
        juce::int64 totalFrames { 0 };
        double sampleRate { 44100.0 };
    };

    std::map<juce::String, CachedExportedFile> exportedBySourcePath;
    std::set<juce::String> usedNamesLower;

    for (size_t i = 0; i < state.zones.size(); ++i)
    {
        const auto& z = state.zones[i];
        DecentSamplerFormat::ResolvedZoneAsset resolved;
        resolved.zone = z;

        if (z.filePath.isNotEmpty())
        {
            auto existingIt = exportedBySourcePath.find(z.filePath);
            if (existingIt != exportedBySourcePath.end())
            {
                resolved.relativeSamplePath = existingIt->second.relPath;
                resolved.totalFrames = existingIt->second.totalFrames;
                resolved.sampleRate = existingIt->second.sampleRate;
                outAssets.push_back(std::move(resolved));
                continue;
            }
        }

        juce::String baseName = juce::File(z.filePath).getFileNameWithoutExtension();
        if (baseName.isEmpty())
            baseName = juce::File(z.sampleName).getFileNameWithoutExtension();
        if (baseName.isEmpty())
            baseName = "Zone_" + juce::String(i + 1);

        baseName = juce::File::createLegalFileName(baseName);
        if (baseName.isEmpty())
            baseName = "Zone_" + juce::String(i + 1);

        juce::String uniqueFileName = baseName + ".wav";
        int suffix = 1;
        while (usedNamesLower.count(uniqueFileName.toLowerCase()) > 0)
            uniqueFileName = baseName + "_" + juce::String(++suffix) + ".wav";
        usedNamesLower.insert(uniqueFileName.toLowerCase());

        juce::File targetWav = samplesDir.getChildFile(uniqueFileName);
        juce::int64 frames = 0;
        double sr = 44100.0;
        if (!writeOrCopyZoneAudioToWav(z, targetWav, engine, frames, sr))
        {
            outError = "Could not export audio sample for zone '" + (z.sampleName.isNotEmpty() ? z.sampleName : z.filePath) + "'.";
            return false;
        }

        const juce::String relPath = samplesRelPrefix + "/" + uniqueFileName;
        resolved.relativeSamplePath = relPath;
        resolved.totalFrames = frames;
        resolved.sampleRate = sr;

        if (z.filePath.isNotEmpty())
            exportedBySourcePath[z.filePath] = { relPath, frames, sr };

        outAssets.push_back(std::move(resolved));
    }

    // Optional InstrumentView custom background artwork
    if (state.instrument.backgroundImagePath.isNotEmpty())
    {
        juce::File bgSrc(state.instrument.backgroundImagePath);
        if (bgSrc.existsAsFile())
        {
            artworkDir.createDirectory();
            const juce::String cleanBg = juce::File::createLegalFileName(bgSrc.getFileName());
            juce::File bgDst = artworkDir.getChildFile(cleanBg);
            bgDst.deleteFile();
            if (bgSrc.copyFileTo(bgDst))
                outRelBgImage = artworkRelPrefix + "/" + cleanBg;
        }
    }

    // Optional per-knob custom filmstrip images
    std::map<juce::String, juce::String> copiedFilmstripsBySrc;
    for (const auto& k : state.instrument.knobs)
    {
        if (k.filmstripImagePath.isEmpty())
            continue;
        auto existing = copiedFilmstripsBySrc.find(k.filmstripImagePath);
        if (existing != copiedFilmstripsBySrc.end())
        {
            outRelKnobFilmstrips[k.id] = existing->second;
            continue;
        }
        juce::File fsSrc(k.filmstripImagePath);
        if (fsSrc.existsAsFile())
        {
            artworkDir.createDirectory();
            const juce::String cleanFs = juce::File::createLegalFileName(fsSrc.getFileName());
            juce::File fsDst = artworkDir.getChildFile(cleanFs);
            fsDst.deleteFile();
            if (fsSrc.copyFileTo(fsDst))
            {
                const juce::String relFs = artworkRelPrefix + "/" + cleanFs;
                copiedFilmstripsBySrc[k.filmstripImagePath] = relFs;
                outRelKnobFilmstrips[k.id] = relFs;
            }
        }
    }

    return true;
}

} // namespace

bool DecentSamplerFormat::isDecentSamplerXml(const juce::XmlElement& root)
{
    return root.hasTagName("DecentSampler") || root.hasTagName("decentsampler");
}

std::unique_ptr<juce::XmlElement> DecentSamplerFormat::buildPresetXml(
    const SampleMapState& state,
    const std::vector<ResolvedZoneAsset>& resolvedZones,
    const juce::String& presetTitle,
    const juce::String& relativeBgImagePath,
    const std::map<juce::String, juce::String>& relativeKnobFilmstrips)
{
    auto root = std::make_unique<juce::XmlElement>("DecentSampler");
    root->setAttribute("minVersion", "1.0.0");

    const juce::String displayTitle = presetTitle.trim().isNotEmpty()
        ? presetTitle.trim()
        : (state.instrument.instrumentName.trim().isNotEmpty() ? state.instrument.instrumentName.trim() : "OWMB Instrument");

    const bool hasDsRefCanvas = (state.instrument.dsCanvasWidth >= 200 && state.instrument.dsCanvasHeight >= 120);
    const int exportW = hasDsRefCanvas ? state.instrument.dsCanvasWidth : 812;
    const int refFaceplateH = hasDsRefCanvas ? state.instrument.dsCanvasHeight : 375;
    const int exportH = (hasDsRefCanvas && state.instrument.dsSourceFullHeight > 0)
        ? state.instrument.dsSourceFullHeight
        : refFaceplateH;

    // 1. <ui> Panel, Custom/Filmstrip Knobs, & Mapped Keyboard Colors
    auto* ui = root->createNewChildElement("ui");
    ui->setAttribute("width", exportW);
    ui->setAttribute("height", exportH);
    ui->setAttribute("bgColor", state.instrument.bgColourHex.isNotEmpty() ? state.instrument.bgColourHex : "FF12151C");
    ui->setAttribute("layoutMode", "relative");
    if (relativeBgImagePath.isNotEmpty())
        ui->setAttribute("bgImage", relativeBgImagePath);

    auto* tab = ui->createNewChildElement("tab");
    tab->setAttribute("name", "main");

    // Real DecentSampler renders a 40px top overlay header bar on the DS canvas (y = 0..40) and a ~80px bottom keyboard.
    constexpr int kDsCanvasHeaderPx = 40;
    constexpr int kDsTopOverlayBarPx = 46;
    constexpr int kDsBottomKeyboardPx = 80;

    if (!state.instrument.decorImages.empty())
    {
        for (const auto& di : state.instrument.decorImages)
        {
            if (di.imagePath.isEmpty())
                continue;
            const int rawImgX = di.hasDsCoords ? juce::roundToInt(di.dsX) : juce::roundToInt(di.xNorm * exportW);
            const int rawImgY = di.hasDsCoords ? juce::roundToInt(di.dsY)
                : (hasDsRefCanvas ? std::max(0, juce::roundToInt(di.yNorm * refFaceplateH) - kDsCanvasHeaderPx)
                                  : juce::roundToInt(di.yNorm * refFaceplateH));
            const int rawImgW = di.hasDsCoords ? std::max(1, juce::roundToInt(di.dsW)) : std::max(8, juce::roundToInt(di.wNorm * exportW));
            const int rawImgH = di.hasDsCoords ? std::max(1, juce::roundToInt(di.dsH)) : std::max(8, juce::roundToInt(di.hNorm * refFaceplateH));
            auto* im = tab->createNewChildElement("image");
            im->setAttribute("x", rawImgX);
            im->setAttribute("y", rawImgY);
            im->setAttribute("width", rawImgW);
            im->setAttribute("height", rawImgH);
            im->setAttribute("path", di.imagePath);
            im->setAttribute("aspectRatio", di.maintainAspect ? "preserve" : "stretch");
        }
    }

    if (!state.instrument.decorLabels.empty())
    {
        for (const auto& dl : state.instrument.decorLabels)
        {
            const int rawLblX = dl.hasDsCoords ? juce::roundToInt(dl.dsX) : juce::roundToInt(dl.xNorm * exportW);
            const int rawLblY = dl.hasDsCoords ? juce::roundToInt(dl.dsY)
                : (hasDsRefCanvas ? std::max(0, juce::roundToInt(dl.yNorm * refFaceplateH) - kDsCanvasHeaderPx)
                                  : std::max(kDsTopOverlayBarPx, juce::roundToInt(dl.yNorm * refFaceplateH)));
            const int rawLblW = dl.hasDsCoords ? std::max(1, juce::roundToInt(dl.dsW)) : std::max(12, juce::roundToInt(dl.wNorm * exportW));
            const int rawLblH = dl.hasDsCoords ? std::max(1, juce::roundToInt(dl.dsH)) : std::max(10, juce::roundToInt(dl.hNorm * refFaceplateH));
            auto* lbl = tab->createNewChildElement("label");
            lbl->setAttribute("x", rawLblX);
            lbl->setAttribute("y", rawLblY);
            lbl->setAttribute("width", rawLblW);
            lbl->setAttribute("height", rawLblH);
            lbl->setAttribute("text", dl.text);
            lbl->setAttribute("textSize", std::max(8, juce::roundToInt(dl.fontSize)));
            lbl->setAttribute("textColor", dl.colourHex);
            lbl->setAttribute("hAlign", dl.hAlign == 1 ? "center" : (dl.hAlign == 2 ? "right" : "left"));
        }
    }
    else if (!hasDsRefCanvas)
    {
        // Place OWMB title & subtitle BELOW DecentSampler's 46px top overlay menu bar!
        auto* lbl = tab->createNewChildElement("label");
        lbl->setAttribute("x", 28);
        lbl->setAttribute("y", kDsTopOverlayBarPx + 4);
        lbl->setAttribute("width", 480);
        lbl->setAttribute("height", 24);
        lbl->setAttribute("text", displayTitle);
        lbl->setAttribute("textSize", 18);
        lbl->setAttribute("textColor", "FF00D4FF");
        lbl->setAttribute("hAlign", "left");

        auto* sub = tab->createNewChildElement("label");
        sub->setAttribute("x", exportW - 260);
        sub->setAttribute("y", kDsTopOverlayBarPx + 8);
        sub->setAttribute("width", 232);
        sub->setAttribute("height", 16);
        sub->setAttribute("text", "OWMB Sample Mapper");
        sub->setAttribute("textSize", 11);
        sub->setAttribute("textColor", "999BA3B0");
        sub->setAttribute("hAlign", "right");
    }

    const double globalAtkSec = juce::jlimit(0.0, 10.0, static_cast<double>(state.globalAttackMs) / 1000.0);
    const double globalDecSec = juce::jlimit(0.0, 10.0, static_cast<double>(state.globalDecayMs) / 1000.0);
    const double globalSusLvl = juce::jlimit(0.0, 1.0, static_cast<double>(state.globalSustainLevel));
    const double globalRelSec = state.oneShotEnabled
        ? 15.0
        : juce::jlimit(0.005, 25.0, static_cast<double>(state.globalReleaseMs) / 1000.0);
    const double revWet = juce::jlimit(0.0, 1.0, static_cast<double>(state.samplerReverbAmount));

    struct DsEffectEntry
    {
        juce::String dsType;     // "lowpass", "reverb", "delay", "chorus", "phaser", "wave_shaper"
        juce::String key;        // Deduplication key per effect instance
        double initPrimary { 0.0 };
    };
    std::vector<DsEffectEntry> dsEffects;

    auto getOrCreateDsEffectSlot = [&](const juce::String& dsType, const juce::String& instanceKey, double initVal = -1.0) -> int
    {
        const juce::String effKey = dsType + ":" + (instanceKey.isNotEmpty() ? instanceKey : juce::String("default"));
        for (size_t i = 0; i < dsEffects.size(); ++i)
        {
            if (dsEffects[i].key == effKey)
            {
                if (initVal >= 0.0)
                    dsEffects[i].initPrimary = initVal;
                return static_cast<int>(i);
            }
        }
        DsEffectEntry e;
        e.dsType = dsType;
        e.key = effKey;
        e.initPrimary = initVal;
        dsEffects.push_back(std::move(e));
        return static_cast<int>(dsEffects.size()) - 1;
    };

    const auto knobsToExport = (!state.instrument.initialized && state.instrument.knobs.empty())
        ? InstrumentPanelState::createDefaultStarterKnobs()
        : state.instrument.knobs;

    // Detect multi-row knob layouts so 2-row grids scale comfortably between the DS top bar and DS keyboard
    float minKnobY = 1.0f, maxKnobY = 0.0f;
    for (const auto& k : knobsToExport)
    {
        minKnobY = std::min(minKnobY, k.yNorm);
        maxKnobY = std::max(maxKnobY, k.yNorm);
    }
    const bool multiRowKnobs = (!hasDsRefCanvas && knobsToExport.size() >= 2 && (maxKnobY - minKnobY) > 0.22f);

    for (size_t ki = 0; ki < knobsToExport.size(); ++ki)
    {
        const auto& k = knobsToExport[ki];
        const int maxScratchSize = multiRowKnobs ? 68 : 116;
        const int wPx = (k.widthPx > 0) ? k.widthPx : juce::jlimit(28, maxScratchSize, k.sizePx);
        const int hPx = (k.heightPx > 0) ? k.heightPx : (wPx + (k.showLabel ? 20 : 0));

        const int xPx = k.hasDsCoords
            ? juce::roundToInt(k.dsX)
            : (hasDsRefCanvas
                ? juce::jlimit(0, std::max(0, exportW - wPx), juce::roundToInt(k.xNorm * exportW) - wPx / 2)
                : juce::jlimit(14, exportW - wPx - 14, juce::roundToInt(k.xNorm * exportW) - wPx / 2));

        int yPx = 0;
        if (k.hasDsCoords)
        {
            yPx = juce::roundToInt(k.dsY);
        }
        else if (hasDsRefCanvas)
        {
            // Subtract the DS canvas header offset applied on import so round-trip .dspreset export stays 1:1
            yPx = juce::jlimit(0,
                               std::max(0, exportH - hPx),
                               juce::roundToInt(k.yNorm * refFaceplateH) - kDsCanvasHeaderPx - hPx / 2);
        }
        else
        {
            // Map OWMB [0..1] Y into the safe playable band below DS's top bar + title (y >= 78) and above DS's keyboard (exportH - 110)
            const int safeTopY = kDsTopOverlayBarPx + 32; // 78px on 375px height (clears 46px DS top bar + title row)
            const int safeBotY = std::max(safeTopY + hPx, exportH - kDsBottomKeyboardPx - 2); // 263px on 375px height
            const int availSpan = std::max(0, (safeBotY - hPx) - safeTopY);
            // Normalize yNorm from [0.16..0.90] -> [0..1] so knobs placed in OWMB's lower safe zone map across the full safe DS band
            const float normBand = juce::jlimit(0.0f, 1.0f, (k.yNorm - 0.16f) / 0.74f);
            yPx = safeTopY + juce::roundToInt(normBand * static_cast<float>(availSpan));
        }

        const juce::String cleanHex = k.colourHex.trim().replace("#", "");
        const juce::String hex = (cleanHex.length() == 8)
            ? cleanHex
            : (cleanHex.length() >= 6 ? ("FF" + cleanHex.getLastCharacters(6)) : juce::String("FF00D4FF"));

        const double kNorm = juce::jlimit(0.0, 1.0, static_cast<double>(k.value));

        auto fsIt = relativeKnobFilmstrips.find(k.id);
        const bool hasExportedFilmstrip = (fsIt != relativeKnobFilmstrips.end() && fsIt->second.isNotEmpty());
        const bool useControlTag = hasExportedFilmstrip || !k.showLabel || k.controlType == 2 || k.controlType == 3;

        auto* knob = tab->createNewChildElement(useControlTag ? "control" : "labeled-knob");
        knob->setAttribute("x", xPx);
        knob->setAttribute("y", yPx);
        knob->setAttribute("width", wPx);
        knob->setAttribute("height", hPx);
        knob->setAttribute("textSize", 13);
        knob->setAttribute("textColor", k.textColourHex.isNotEmpty() ? k.textColourHex : "FFE4E8F0");
        knob->setAttribute("trackForegroundColor", hex);
        knob->setAttribute("trackBackgroundColor", k.trackBgColourHex.isNotEmpty() ? k.trackBgColourHex : "FF2A303C");
        knob->setAttribute("label", k.label);
        knob->setAttribute("parameterName", k.label);
        if (useControlTag)
        {
            knob->setAttribute("showLabel", k.showLabel ? "true" : "false");
            if (hasExportedFilmstrip)
            {
                knob->setAttribute("style", "custom_skin_vertical_drag");
                knob->setAttribute("customSkinImage", fsIt->second);
                if (k.filmstripNumFrames > 1)
                    knob->setAttribute("customSkinNumFrames", k.filmstripNumFrames);
                knob->setAttribute("customSkinImageOrientation", k.filmstripHorizontal ? "horizontal" : "vertical");
            }
            else if (k.controlType == 2)
                knob->setAttribute("style", "linear_bar_vertical");
            else if (k.controlType == 3)
                knob->setAttribute("style", "linear_bar");
            else
                knob->setAttribute("style", "rotary_vertical_drag");
        }
        knob->setAttribute("type", "float");
        knob->setAttribute("minValue", 0.0);
        knob->setAttribute("maxValue", 1.0);
        knob->setAttribute("value", kNorm);

        for (const auto& t : k.targets)
        {
            const double lo = t.inverted ? t.maxRange : t.minRange;
            const double hi = t.inverted ? t.minRange : t.maxRange;
            const double curMapped = lo + kNorm * (hi - lo);

            auto addLinearBinding = [&](const juce::String& bType, const juce::String& bLevel,
                                        int bPos, const juce::String& bParam,
                                        double outMin, double outMax)
            {
                auto* b = knob->createNewChildElement("binding");
                b->setAttribute("type", bType);
                b->setAttribute("level", bLevel);
                b->setAttribute("position", bPos);
                b->setAttribute("parameter", bParam);
                b->setAttribute("translation", "linear");
                b->setAttribute("translationOutputMin", outMin);
                b->setAttribute("translationOutputMax", outMax);
            };

            if (t.targetKind == 0) // Sampler / Envelope / Built-In FX
            {
                if (t.paramId == "attackMs")
                    addLinearBinding("amp", "instrument", 0, "ENV_ATTACK", lo * 2.0, std::max(0.005, hi * 2.0));
                else if (t.paramId == "decayMs")
                    addLinearBinding("amp", "instrument", 0, "ENV_DECAY", lo * 2.0, std::max(0.005, hi * 2.0));
                else if (t.paramId == "sustain")
                    addLinearBinding("amp", "instrument", 0, "ENV_SUSTAIN", lo, hi);
                else if (t.paramId == "releaseMs")
                    addLinearBinding("amp", "instrument", 0, "ENV_RELEASE", std::max(0.005, lo * 5.0), std::max(0.01, hi * 5.0));
                else if (t.paramId == "masterGain")
                    addLinearBinding("amp", "instrument", 0, "AMP_VOLUME", lo * 1.5, hi * 1.5);
                else if (t.paramId == "globalTuning")
                    addLinearBinding("general", "instrument", 0, "GLOBAL_TUNING", lo * 24.0 - 12.0, hi * 24.0 - 12.0);
                else if (t.paramId == "samplerReverb")
                {
                    const int slot = getOrCreateDsEffectSlot("reverb", "samplerReverb", juce::jlimit(0.0, 1.0, curMapped));
                    addLinearBinding("effect", "instrument", slot, "FX_REVERB_WET_LEVEL", lo, hi);
                }
            }
            else // Rack Effect Bindings configured in Knob Edit View
            {
                const auto fxType = static_cast<PerformanceEffectType>(t.effectType);
                const juce::String instKey = t.effectId.isNotEmpty() ? t.effectId : juce::String(t.effectType);
                const juce::String pid = t.paramId.toLowerCase();

                if (fxType == PerformanceEffectType::Filter
                    || fxType == PerformanceEffectType::AutoWah
                    || fxType == PerformanceEffectType::ParametricEQ)
                {
                    const bool isRes = pid.contains("res") || pid == "q";
                    const int slot = getOrCreateDsEffectSlot("lowpass", instKey,
                        isRes ? -1.0 : (60.0 + juce::jlimit(0.0, 1.0, curMapped) * 19940.0));
                    if (isRes)
                        addLinearBinding("effect", "instrument", slot, "FX_FILTER_RESONANCE", 0.1 + lo * 3.9, 0.1 + hi * 3.9);
                    else
                        addLinearBinding("effect", "instrument", slot, "FX_FILTER_FREQUENCY", 60.0 + lo * 19940.0, 60.0 + hi * 19940.0);
                }
                else if (fxType == PerformanceEffectType::Reverb
                         || fxType == PerformanceEffectType::ShimmerReverb)
                {
                    const bool isSize = pid.contains("size") || pid.contains("room");
                    const bool isDamp = pid.contains("damp");
                    const int slot = getOrCreateDsEffectSlot("reverb", instKey,
                        (!isSize && !isDamp) ? juce::jlimit(0.0, 1.0, curMapped) : -1.0);
                    if (isSize)
                        addLinearBinding("effect", "instrument", slot, "FX_REVERB_ROOM_SIZE", lo, hi);
                    else if (isDamp)
                        addLinearBinding("effect", "instrument", slot, "FX_REVERB_DAMPING_FACTOR", lo, hi);
                    else
                        addLinearBinding("effect", "instrument", slot, "FX_REVERB_WET_LEVEL", lo, hi);
                }
                else if (fxType == PerformanceEffectType::Delay)
                {
                    const bool isTime = pid.contains("time");
                    const bool isFb = pid.contains("feed");
                    const bool isOffset = pid.contains("ping") || pid.contains("spread");
                    const int slot = getOrCreateDsEffectSlot("delay", instKey,
                        (!isTime && !isFb && !isOffset) ? juce::jlimit(0.0, 1.0, curMapped) : -1.0);
                    if (isTime)
                        addLinearBinding("effect", "instrument", slot, "FX_DELAY_TIME", 0.02 + lo * 1.48, 0.02 + hi * 1.48);
                    else if (isFb)
                        addLinearBinding("effect", "instrument", slot, "FX_DELAY_FEEDBACK", lo * 0.92, hi * 0.92);
                    else if (isOffset)
                        addLinearBinding("effect", "instrument", slot, "FX_DELAY_STEREO_OFFSET", lo * 0.04, hi * 0.04);
                    else
                        addLinearBinding("effect", "instrument", slot, "FX_DELAY_WET_LEVEL", lo, hi);
                }
                else if (fxType == PerformanceEffectType::Chorus
                         || fxType == PerformanceEffectType::Flanger
                         || fxType == PerformanceEffectType::TapeFlutter)
                {
                    const bool isRate = pid.contains("rate") || pid.contains("wow");
                    const bool isDepth = pid.contains("depth") || pid.contains("flutter");
                    const int slot = getOrCreateDsEffectSlot("chorus", instKey,
                        (!isRate && !isDepth) ? juce::jlimit(0.0, 1.0, curMapped) : -1.0);
                    if (isRate)
                        addLinearBinding("effect", "instrument", slot, "FX_CHORUS_MOD_RATE", 0.05 + lo * 4.95, 0.05 + hi * 4.95);
                    else if (isDepth)
                        addLinearBinding("effect", "instrument", slot, "FX_CHORUS_MOD_DEPTH", lo, hi);
                    else
                        addLinearBinding("effect", "instrument", slot, "FX_MOD_MIX", lo, hi);
                }
                else if (fxType == PerformanceEffectType::Phaser)
                {
                    const bool isRate = pid.contains("rate");
                    const bool isDepth = pid.contains("depth");
                    const int slot = getOrCreateDsEffectSlot("phaser", instKey,
                        (!isRate && !isDepth) ? juce::jlimit(0.0, 1.0, curMapped) : -1.0);
                    if (isRate)
                        addLinearBinding("effect", "instrument", slot, "FX_PHASER_MOD_RATE", 0.05 + lo * 4.95, 0.05 + hi * 4.95);
                    else if (isDepth)
                        addLinearBinding("effect", "instrument", slot, "FX_PHASER_MOD_DEPTH", lo, hi);
                    else
                        addLinearBinding("effect", "instrument", slot, "FX_MOD_MIX", lo, hi);
                }
                else if (fxType == PerformanceEffectType::Distortion
                         || fxType == PerformanceEffectType::AmpCabinet
                         || fxType == PerformanceEffectType::Bitcrusher)
                {
                    const int slot = getOrCreateDsEffectSlot("wave_shaper", instKey, 0.05 + juce::jlimit(0.0, 1.0, curMapped) * 0.9);
                    addLinearBinding("effect", "instrument", slot, "FX_WAVE_SHAPER_DRIVE", 0.05 + lo * 0.95, 0.05 + hi * 0.95);
                }
            }
        }
    }

    // Color mapped keys on DecentSampler's virtual keyboard (Cyan = Note-On, Amber = Release)
    if (!resolvedZones.empty())
    {
        auto* keyboard = ui->createNewChildElement("keyboard");
        std::array<int, 128> keyState {}; // 0 = unmapped, 1 = attack, 2 = release-only, 3 = both
        for (const auto& rz : resolvedZones)
        {
            const bool isRel = state.triggerOnNoteOff || rz.zone.isReleaseTrigger;
            const int lo = juce::jlimit(0, 127, rz.zone.keyLow);
            const int hi = juce::jlimit(lo, 127, rz.zone.keyHigh);
            for (int n = lo; n <= hi; ++n)
                keyState[static_cast<size_t>(n)] |= (isRel ? 2 : 1);
        }

        int runStart = -1;
        int runType = 0;
        auto flushRun = [&](int endNote) {
            if (runStart >= 0 && runType > 0)
            {
                auto* col = keyboard->createNewChildElement("color");
                col->setAttribute("loNote", runStart);
                col->setAttribute("hiNote", endNote);
                // Cyan for attack, Teal-Gold for attack+release, Amber for release-only
                const char* hex = (runType == 2) ? "FFFFA532" : ((runType == 3) ? "FF2DD4BF" : "FF00D4FF");
                col->setAttribute("color", hex);
            }
        };

        for (int n = 0; n < 128; ++n)
        {
            if (keyState[static_cast<size_t>(n)] != runType)
            {
                flushRun(n - 1);
                runStart = n;
                runType = keyState[static_cast<size_t>(n)];
            }
        }
        flushRun(127);
    }

    // ── 2. <groups> & Round-Robin / Trigger Partitioning ──
    auto* groups = root->createNewChildElement("groups");
    groups->setAttribute("attack", globalAtkSec);
    groups->setAttribute("decay", globalDecSec);
    groups->setAttribute("sustain", globalSusLvl);
    groups->setAttribute("release", globalRelSec);
    groups->setAttribute("volume", "0.0dB");

    const juce::String dsSeqMode = (state.roundRobinMode == 1)
        ? "true_random"
        : ((state.roundRobinMode == 2) ? "always" : "round_robin");

    const double globalAmpVelTrack = (state.velocityCurveMode == 4)
        ? 0.0
        : juce::jlimit(0.0, 1.0, static_cast<double>(state.velocitySensitivity));

    // Compute accurate per-zone (seqPosition, seqLength) so every RR group is preserved cleanly:
    // Step A: Exact-bounds stacks (isRelease, keyLow, keyHigh, velLow, velHigh)
    struct ZoneSeqAssignment
    {
        int seqPos { 1 };
        int seqLen { 1 };
        bool isRelease { false };
    };
    std::vector<ZoneSeqAssignment> seqAssignments(resolvedZones.size());

    using BoundsKey = std::tuple<bool, int, int, int, int>;
    std::map<BoundsKey, std::vector<size_t>> exactStacks;
    for (size_t i = 0; i < resolvedZones.size(); ++i)
    {
        const auto& z = resolvedZones[i].zone;
        const bool effRel = state.triggerOnNoteOff || z.isReleaseTrigger;
        seqAssignments[i].isRelease = effRel;
        exactStacks[std::make_tuple(effRel, z.keyLow, z.keyHigh, z.velLow, z.velHigh)].push_back(i);
    }

    for (auto& kv : exactStacks)
    {
        auto& indices = kv.second;
        if (indices.size() > 1)
        {
            std::set<int> distinctRr;
            for (size_t idx : indices)
                distinctRr.insert(std::max(1, resolvedZones[idx].zone.roundRobinIndex));

            if (distinctRr.size() > 1)
            {
                std::vector<int> sortedRr(distinctRr.begin(), distinctRr.end());
                const int len = static_cast<int>(sortedRr.size());
                for (size_t idx : indices)
                {
                    const int rr = std::max(1, resolvedZones[idx].zone.roundRobinIndex);
                    const int pos = static_cast<int>(std::find(sortedRr.begin(), sortedRr.end(), rr) - sortedRr.begin()) + 1;
                    seqAssignments[idx].seqPos = pos;
                    seqAssignments[idx].seqLen = len;
                }
            }
            else
            {
                // Identical key/vel bounds stacked without distinct RR labels -> keep them layered (seqLen = 1)
                for (size_t idx : indices)
                {
                    seqAssignments[idx].seqPos = 1;
                    seqAssignments[idx].seqLen = 1;
                }
            }
        }
    }

    // Step B: Handle multi-take RR groups whose key/vel ranges overlap at rootNote without identical bounds
    for (size_t i = 0; i < resolvedZones.size(); ++i)
    {
        if (seqAssignments[i].seqLen > 1)
            continue;

        const auto& z = resolvedZones[i].zone;
        const bool effRel = seqAssignments[i].isRelease;
        const int probeNote = juce::jlimit(z.keyLow, z.keyHigh, z.rootNote);
        const int probeVel = (z.velLow + z.velHigh) / 2;

        std::set<int> overlappingRr;
        for (size_t j = 0; j < resolvedZones.size(); ++j)
        {
            if (seqAssignments[j].isRelease != effRel)
                continue;
            const auto& oz = resolvedZones[j].zone;
            if (probeNote >= oz.keyLow && probeNote <= oz.keyHigh
                && probeVel >= oz.velLow && probeVel <= oz.velHigh)
            {
                overlappingRr.insert(std::max(1, oz.roundRobinIndex));
            }
        }

        if (overlappingRr.size() > 1)
        {
            std::vector<int> sortedRr(overlappingRr.begin(), overlappingRr.end());
            const int rr = std::max(1, z.roundRobinIndex);
            const int pos = static_cast<int>(std::find(sortedRr.begin(), sortedRr.end(), rr) - sortedRr.begin()) + 1;
            seqAssignments[i].seqPos = pos;
            seqAssignments[i].seqLen = static_cast<int>(sortedRr.size());
        }
    }

    // Partition into clean <group> blocks keyed by (isRelease, seqLen, seqPos) so each RR group & trigger layer is explicit
    using GroupKey = std::tuple<bool, int, int>;
    std::map<GroupKey, std::vector<size_t>> groupedZones;
    for (size_t i = 0; i < resolvedZones.size(); ++i)
    {
        const auto& sa = seqAssignments[i];
        groupedZones[std::make_tuple(sa.isRelease, sa.seqLen, sa.seqPos)].push_back(i);
    }

    for (auto& gkv : groupedZones)
    {
        const bool isRel = std::get<0>(gkv.first);
        const int seqLen = std::get<1>(gkv.first);
        const int seqPos = std::get<2>(gkv.first);
        auto& memberIndices = gkv.second;

        std::sort(memberIndices.begin(), memberIndices.end(), [&](size_t a, size_t b) {
            const auto& za = resolvedZones[a].zone;
            const auto& zb = resolvedZones[b].zone;
            if (za.keyLow != zb.keyLow) return za.keyLow < zb.keyLow;
            if (za.velLow != zb.velLow) return za.velLow < zb.velLow;
            return za.rootNote < zb.rootNote;
        });

        auto* grp = groups->createNewChildElement("group");
        juce::String grpName = isRel ? "Release" : "Attack";
        if (seqLen > 1)
            grpName += " RR " + juce::String(seqPos) + " of " + juce::String(seqLen);
        grp->setAttribute("name", grpName);
        grp->setAttribute("trigger", isRel ? "release" : "attack");
        grp->setAttribute("pitchKeyTrack", state.pitchTrackingEnabled ? 1.0 : 0.0);
        grp->setAttribute("ampVelTrack", globalAmpVelTrack);

        if (seqLen > 1)
        {
            grp->setAttribute("seqMode", dsSeqMode);
            grp->setAttribute("seqLength", seqLen);
            grp->setAttribute("seqPosition", seqPos);
        }

        for (size_t idx : memberIndices)
        {
            const auto& rz = resolvedZones[idx];
            const auto& z = rz.zone;
            auto* smp = grp->createNewChildElement("sample");

            smp->setAttribute("path", rz.relativeSamplePath);
            smp->setAttribute("rootNote", juce::jlimit(0, 127, z.rootNote));
            smp->setAttribute("loNote", juce::jlimit(0, 127, z.keyLow));
            smp->setAttribute("hiNote", juce::jlimit(0, 127, z.keyHigh));
            smp->setAttribute("loVel", juce::jlimit(0, 127, z.velLow));
            smp->setAttribute("hiVel", juce::jlimit(0, 127, z.velHigh));
            smp->setAttribute("trigger", isRel ? "release" : "attack");

            if (seqLen > 1)
                smp->setAttribute("seqPosition", seqPos);

            smp->setAttribute("volume", juce::String(z.gainDb, 2) + "dB");
            smp->setAttribute("tuning", static_cast<double>(z.fineTuneCents) / 100.0);
            smp->setAttribute("pitchKeyTrack", state.pitchTrackingEnabled ? 1.0 : 0.0);

            const double zoneVelTrack = (state.velocityCurveMode == 4)
                ? 0.0
                : ((z.velocitySensitivity >= 0.0f)
                    ? juce::jlimit(0.0, 1.0, static_cast<double>(z.velocitySensitivity))
                    : globalAmpVelTrack);
            smp->setAttribute("ampVelTrack", zoneVelTrack);

            const double zAtk = juce::jlimit(0.0, 10.0, static_cast<double>(z.attackMs) / 1000.0);
            const double zDec = juce::jlimit(0.0, 10.0, static_cast<double>(z.decayMs) / 1000.0);
            const double zSus = juce::jlimit(0.0, 1.0, static_cast<double>(z.sustainLevel));
            const double zRel = (state.oneShotEnabled && !isRel)
                ? 15.0
                : juce::jlimit(0.005, 25.0, static_cast<double>(z.releaseMs) / 1000.0);

            smp->setAttribute("attack", zAtk);
            smp->setAttribute("decay", zDec);
            smp->setAttribute("sustain", zSus);
            smp->setAttribute("release", zRel);

            const bool loopActive = (z.isLooping || state.loopingEnabled);
            smp->setAttribute("loopEnabled", loopActive ? "true" : "false");

            if (rz.totalFrames > 2)
            {
                if (z.sampleStartRatio > 0.0001)
                {
                    const juce::int64 startFrame = juce::jlimit<juce::int64>(
                        0, rz.totalFrames - 1,
                        static_cast<juce::int64>(std::llround(z.sampleStartRatio * static_cast<double>(rz.totalFrames))));
                    smp->setAttribute("start", juce::String(startFrame));
                }
                if (z.sampleEndRatio < 0.9999)
                {
                    const juce::int64 endFrame = juce::jlimit<juce::int64>(
                        1, rz.totalFrames,
                        static_cast<juce::int64>(std::llround(z.sampleEndRatio * static_cast<double>(rz.totalFrames))));
                    smp->setAttribute("end", juce::String(endFrame));
                }
                if (loopActive || z.loopMarkersSet)
                {
                    const juce::int64 ls = juce::jlimit<juce::int64>(
                        0, rz.totalFrames - 2,
                        static_cast<juce::int64>(std::llround(z.loopInRatio * static_cast<double>(rz.totalFrames))));
                    const juce::int64 le = juce::jlimit<juce::int64>(
                        ls + 1, rz.totalFrames - 1,
                        static_cast<juce::int64>(std::llround(z.loopOutRatio * static_cast<double>(rz.totalFrames))));
                    smp->setAttribute("loopStart", juce::String(ls));
                    smp->setAttribute("loopEnd", juce::String(le));

                    if (z.loopCrossfadeMs > 0.0 && rz.sampleRate > 0.0)
                    {
                        const juce::int64 xfFrames = std::max<juce::int64>(
                            0, static_cast<juce::int64>(std::llround((z.loopCrossfadeMs / 1000.0) * rz.sampleRate)));
                        smp->setAttribute("loopCrossfade", juce::String(xfFrames));
                        smp->setAttribute("loopCrossfadeMode", "equal_power");
                    }
                }
            }

            // Lossless OWMB round-trip attributes (harmlessly ignored by DecentSampler)
            smp->setAttribute("owmbSampleName", z.sampleName);
            smp->setAttribute("owmbRoundRobinIndex", std::max(1, z.roundRobinIndex));
            smp->setAttribute("owmbReleaseMs", static_cast<double>(z.releaseMs));
            smp->setAttribute("owmbVelocitySensitivity", static_cast<double>(z.velocitySensitivity));
            smp->setAttribute("owmbSampleStartRatio", z.sampleStartRatio);
            smp->setAttribute("owmbSampleEndRatio", z.sampleEndRatio);
            smp->setAttribute("owmbLoopInRatio", z.loopInRatio);
            smp->setAttribute("owmbLoopOutRatio", z.loopOutRatio);
            smp->setAttribute("owmbLoopCrossfadeMs", z.loopCrossfadeMs);
            smp->setAttribute("owmbLoopMarkersSet", z.loopMarkersSet ? 1 : 0);
            smp->setAttribute("owmbIsLooping", z.isLooping ? 1 : 0);
            smp->setAttribute("owmbIsReleaseTrigger", z.isReleaseTrigger ? 1 : 0);
            smp->setAttribute("owmbFadeInMs", z.fadeInMs);
            smp->setAttribute("owmbFadeOutMs", z.fadeOutMs);
            smp->setAttribute("owmbFadeInCurveType", z.fadeInCurveType);
            smp->setAttribute("owmbFadeOutCurveType", z.fadeOutCurveType);
        }
    }

    // ── 3. <effects> (Built Dynamically from Knob Edit View Bindings + Active Sampler Reverb) ──
    if (revWet > 0.002)
        getOrCreateDsEffectSlot("reverb", "samplerReverb", revWet);

    if (!dsEffects.empty())
    {
        auto* effects = root->createNewChildElement("effects");
        for (const auto& e : dsEffects)
        {
            auto* eff = effects->createNewChildElement("effect");
            eff->setAttribute("type", e.dsType);
            if (e.dsType == "lowpass")
            {
                eff->setAttribute("frequency", e.initPrimary > 0.0 ? e.initPrimary : 18000.0);
                eff->setAttribute("resonance", 0.7);
            }
            else if (e.dsType == "reverb")
            {
                eff->setAttribute("roomSize", 0.65);
                eff->setAttribute("damping", 0.35);
                eff->setAttribute("wetLevel", e.initPrimary >= 0.0 ? e.initPrimary : revWet);
            }
            else if (e.dsType == "delay")
            {
                eff->setAttribute("delayTime", 0.35);
                eff->setAttribute("feedback", 0.40);
                eff->setAttribute("stereoOffset", 0.01);
                eff->setAttribute("wetLevel", e.initPrimary >= 0.0 ? e.initPrimary : 0.25);
            }
            else if (e.dsType == "chorus")
            {
                eff->setAttribute("modDepth", 0.25);
                eff->setAttribute("modRate", 0.85);
                eff->setAttribute("mix", e.initPrimary >= 0.0 ? e.initPrimary : 0.30);
            }
            else if (e.dsType == "phaser")
            {
                eff->setAttribute("modDepth", 0.35);
                eff->setAttribute("modRate", 0.55);
                eff->setAttribute("mix", e.initPrimary >= 0.0 ? e.initPrimary : 0.30);
            }
            else if (e.dsType == "wave_shaper")
            {
                eff->setAttribute("drive", e.initPrimary >= 0.0 ? e.initPrimary : 0.25);
                eff->setAttribute("driveBoost", 0.25);
            }
        }
    }

    // ── 4. Lossless <owmbMetadata> Block for 100% Exact OWMB Round-Trip ──
    auto* meta = root->createNewChildElement("owmbMetadata");
    meta->setAttribute("version", "1.0");
    meta->setAttribute("globalAttackMs", static_cast<double>(state.globalAttackMs));
    meta->setAttribute("globalDecayMs", static_cast<double>(state.globalDecayMs));
    meta->setAttribute("globalSustainLevel", static_cast<double>(state.globalSustainLevel));
    meta->setAttribute("globalReleaseMs", static_cast<double>(state.globalReleaseMs));
    meta->setAttribute("samplerReverbAmount", static_cast<double>(state.samplerReverbAmount));
    meta->setAttribute("pitchTrackingEnabled", state.pitchTrackingEnabled ? 1 : 0);
    meta->setAttribute("oneShotEnabled", state.oneShotEnabled ? 1 : 0);
    meta->setAttribute("loopingEnabled", state.loopingEnabled ? 1 : 0);
    meta->setAttribute("randomLoopPosition", state.randomLoopPosition ? 1 : 0);
    meta->setAttribute("triggerOnNoteOff", state.triggerOnNoteOff ? 1 : 0);
    meta->setAttribute("roundRobinMode", state.roundRobinMode);
    meta->setAttribute("midiChannel", state.midiChannel);
    meta->setAttribute("outputBus", state.outputBus);
    meta->setAttribute("velocitySensitivity", static_cast<double>(state.velocitySensitivity));
    meta->setAttribute("velocityCurve", static_cast<double>(state.velocityCurve));
    meta->setAttribute("velocityCurveMode", state.velocityCurveMode);
    meta->setAttribute("velocityMinFloor", state.velocityMinFloor);
    meta->addChildElement(state.instrument.toXml().release());

    return root;
}

bool DecentSamplerFormat::exportPresetWithSamples(
    const SampleMapState& state,
    const juce::File& targetDspresetFile,
    AudioEngine* audioEngine,
    juce::String& outError)
{
    if (state.zones.empty())
    {
        outError = "No sample zones are mapped to export.";
        return false;
    }

    juce::File dspresetFile = targetDspresetFile;
    if (!dspresetFile.hasFileExtension("dspreset"))
        dspresetFile = dspresetFile.withFileExtension("dspreset");

    const juce::File parentDir = dspresetFile.getParentDirectory();
    parentDir.createDirectory();

    const juce::String presetBase = juce::File::createLegalFileName(dspresetFile.getFileNameWithoutExtension());
    const bool dedicatedFolder = parentDir.getFileName().equalsIgnoreCase(presetBase);

    const juce::String samplesSubName = dedicatedFolder ? "Samples" : (presetBase + "_Samples");
    const juce::String artworkSubName = dedicatedFolder ? "Artwork" : (presetBase + "_Artwork");
    const juce::File samplesDir = parentDir.getChildFile(samplesSubName);
    const juce::File artworkDir = parentDir.getChildFile(artworkSubName);

    std::vector<ResolvedZoneAsset> resolved;
    juce::String relBgImage;
    std::map<juce::String, juce::String> relFilmstrips;
    if (!stageAssetsToDirectory(state, samplesDir, samplesSubName, artworkDir, artworkSubName,
                                audioEngine, resolved, relBgImage, relFilmstrips, outError))
    {
        return false;
    }

    auto xml = buildPresetXml(state, resolved, dspresetFile.getFileNameWithoutExtension(), relBgImage, relFilmstrips);
    if (xml == nullptr || !xml->writeTo(dspresetFile))
    {
        outError = "Failed to write .dspreset XML file to disk.";
        return false;
    }

    return true;
}

bool DecentSamplerFormat::exportDsLibrary(
    const SampleMapState& state,
    const juce::File& targetDsLibraryFile,
    AudioEngine* audioEngine,
    juce::String& outError)
{
    if (state.zones.empty())
    {
        outError = "No sample zones are mapped to export.";
        return false;
    }

    juce::File libFile = targetDsLibraryFile;
    if (!libFile.hasFileExtension("dslibrary"))
        libFile = libFile.withFileExtension("dslibrary");

    const juce::String baseName = juce::File::createLegalFileName(libFile.getFileNameWithoutExtension());
    const juce::String libName = baseName.isNotEmpty() ? baseName : "OWMB_Instrument";

    juce::File tempRoot = juce::File::getSpecialLocation(juce::File::tempDirectory)
                              .getChildFile("OWMB_DsLib_" + juce::String(juce::Time::currentTimeMillis()));
    juce::File libRoot = tempRoot.getChildFile(libName);
    juce::File samplesDir = libRoot.getChildFile("Samples");
    juce::File artworkDir = libRoot.getChildFile("Artwork");
    libRoot.createDirectory();

    std::vector<ResolvedZoneAsset> resolved;
    juce::String relBgImage;
    std::map<juce::String, juce::String> relFilmstrips;
    if (!stageAssetsToDirectory(state, samplesDir, "Samples", artworkDir, "Artwork",
                                audioEngine, resolved, relBgImage, relFilmstrips, outError))
    {
        tempRoot.deleteRecursively();
        return false;
    }

    juce::File dspresetFile = libRoot.getChildFile(libName + ".dspreset");
    auto presetXml = buildPresetXml(state, resolved, libName, relBgImage, relFilmstrips);
    if (presetXml == nullptr || !presetXml->writeTo(dspresetFile))
    {
        tempRoot.deleteRecursively();
        outError = "Failed to generate .dspreset inside .dslibrary package.";
        return false;
    }

    // Companion DSInfo.xml metadata for DecentSampler's Library Browser
    juce::XmlElement dsInfo("DSInfo");
    dsInfo.setAttribute("name", libName);
    dsInfo.setAttribute("author", "OWMB Sample Mapper");
    dsInfo.setAttribute("version", "1.0");
    juce::File dsInfoFile = libRoot.getChildFile("DSInfo.xml");
    dsInfo.writeTo(dsInfoFile);

    juce::ZipFile::Builder zipBuilder;
    zipBuilder.addFile(dspresetFile, 9, libName + "/" + dspresetFile.getFileName());
    if (dsInfoFile.existsAsFile())
        zipBuilder.addFile(dsInfoFile, 9, libName + "/DSInfo.xml");

    juce::Array<juce::File> sampleFiles;
    samplesDir.findChildFiles(sampleFiles, juce::File::findFiles, false);
    for (const auto& sf : sampleFiles)
        zipBuilder.addFile(sf, 9, libName + "/Samples/" + sf.getFileName());

    if (artworkDir.isDirectory())
    {
        juce::Array<juce::File> artFiles;
        artworkDir.findChildFiles(artFiles, juce::File::findFiles, false);
        for (const auto& af : artFiles)
            zipBuilder.addFile(af, 9, libName + "/Artwork/" + af.getFileName());
    }

    libFile.deleteFile();
    bool ok = false;
    {
        std::unique_ptr<juce::FileOutputStream> out(libFile.createOutputStream());
        if (out != nullptr && out->openedOk())
            ok = zipBuilder.writeToStream(*out, nullptr);
    }

    tempRoot.deleteRecursively();
    if (!ok || !libFile.existsAsFile())
    {
        outError = "Failed to write .dslibrary archive.";
        return false;
    }
    return true;
}

juce::Array<juce::File> DecentSamplerFormat::discoverBundlePresets(
    const juce::File& activePresetFile,
    const juce::File& explicitRootDir)
{
    auto isValidPresetCandidate = [](const juce::File& f) -> bool
    {
        if (!f.existsAsFile())
            return false;
        const juce::String fn = f.getFileName();
        if (fn.startsWith("._") || fn.startsWith("."))
            return false;
        const juce::String full = f.getFullPathName();
        if (full.contains("__MACOSX"))
            return false;
        return true;
    };

    juce::File searchRoot = explicitRootDir;
    bool recursive = searchRoot.isDirectory();

    if (!searchRoot.isDirectory() && activePresetFile.existsAsFile())
    {
        const juce::File importedMapsRoot = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                                                .getChildFile("OpenWav")
                                                .getChildFile("ImportedMaps");
        if (activePresetFile.isAChildOf(importedMapsRoot))
        {
            juce::File cur = activePresetFile.getParentDirectory();
            while (cur.getParentDirectory() != importedMapsRoot && cur != importedMapsRoot && cur.getParentDirectory() != cur)
                cur = cur.getParentDirectory();
            if (cur.getParentDirectory() == importedMapsRoot && cur.isDirectory())
            {
                searchRoot = cur;
                recursive = true;
            }
        }

        if (!searchRoot.isDirectory())
        {
            juce::File parent = activePresetFile.getParentDirectory();
            if (parent.getFileName().equalsIgnoreCase("Presets")
                || parent.getFileName().equalsIgnoreCase("Patches")
                || parent.getParentDirectory().getChildFile("Samples").isDirectory())
            {
                searchRoot = parent;
                recursive = true;
            }
            else
            {
                searchRoot = parent;
                recursive = false;
            }
        }
    }

    juce::Array<juce::File> result;
    if (!searchRoot.isDirectory())
        return result;

    juce::Array<juce::File> raw;
    searchRoot.findChildFiles(raw, juce::File::findFiles, recursive, "*.dspreset");
    for (const auto& f : raw)
    {
        if (isValidPresetCandidate(f))
            result.addIfNotAlreadyThere(f);
    }

    std::sort(result.begin(), result.end(), [](const juce::File& a, const juce::File& b) {
        const int cmp = a.getFileNameWithoutExtension().compareNatural(b.getFileNameWithoutExtension());
        if (cmp != 0)
            return cmp < 0;
        return a.getFullPathName().compareNatural(b.getFullPathName()) < 0;
    });

    return result;
}

bool DecentSamplerFormat::parseFile(
    const juce::File& file,
    SampleMapState& outState,
    juce::String& outError)
{
    if (!file.existsAsFile())
    {
        outError = "File does not exist.";
        return false;
    }

    // Handle .dslibrary (ZIP archive containing .dspreset + Samples/)
    if (file.hasFileExtension("dslibrary"))
    {
        juce::File extractDir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                                    .getChildFile("OpenWav")
                                    .getChildFile("ImportedMaps")
                                    .getChildFile(file.getFileNameWithoutExtension());
        extractDir.deleteRecursively();
        extractDir.createDirectory();

        juce::ZipFile zip(file);
        if (zip.getNumEntries() == 0)
        {
            outError = ".dslibrary archive is empty or invalid.";
            return false;
        }
        for (int i = 0; i < zip.getNumEntries(); ++i)
            zip.uncompressEntry(i, extractDir, true);

        juce::Array<juce::File> presets = discoverBundlePresets({}, extractDir);
        if (presets.isEmpty())
        {
            outError = "No .dspreset file found inside .dslibrary archive.";
            return false;
        }
        return parseFile(presets.getFirst(), outState, outError);
    }

    auto root = juce::XmlDocument::parse(file);
    if (root == nullptr || !isDecentSamplerXml(*root))
    {
        outError = "Invalid DecentSampler (.dspreset) XML file.";
        return false;
    }

    SampleMapState parsed;
    parsed.instrument.instrumentName = file.getFileNameWithoutExtension();
    const juce::File baseDir = file.getParentDirectory();

    auto* groupsXml = root->getChildByName("groups");
    if (groupsXml == nullptr)
    {
        outError = "DecentSampler file contains no <groups> element.";
        return false;
    }

    // Global defaults from <groups>
    if (groupsXml->hasAttribute("attack"))
        parsed.globalAttackMs = static_cast<float>(groupsXml->getDoubleAttribute("attack", 0.005) * 1000.0);
    if (groupsXml->hasAttribute("decay"))
        parsed.globalDecayMs = static_cast<float>(groupsXml->getDoubleAttribute("decay", 0.1) * 1000.0);
    if (groupsXml->hasAttribute("sustain"))
        parsed.globalSustainLevel = static_cast<float>(juce::jlimit(0.0, 1.0, groupsXml->getDoubleAttribute("sustain", 1.0)));
    if (groupsXml->hasAttribute("release"))
        parsed.globalReleaseMs = static_cast<float>(groupsXml->getDoubleAttribute("release", 0.2) * 1000.0);

    auto applySeqModeString = [&](const juce::String& sm) {
        if (sm.equalsIgnoreCase("random") || sm.equalsIgnoreCase("true_random"))
            parsed.roundRobinMode = 1;
        else if (sm.equalsIgnoreCase("always"))
            parsed.roundRobinMode = 2;
        else if (sm.equalsIgnoreCase("round_robin"))
            parsed.roundRobinMode = 0;
    };

    if (groupsXml->hasAttribute("seqMode"))
        applySeqModeString(groupsXml->getStringAttribute("seqMode"));

    const double groupsVolDb = parseDecentVolumeDb(groupsXml->getStringAttribute("volume"), 0.0);
    const double groupsTuningSemi = groupsXml->getDoubleAttribute("globalTuning", groupsXml->getDoubleAttribute("tuning", 0.0));
    const bool groupsPitchTrack = groupsXml->getDoubleAttribute("pitchKeyTrack", 1.0) > 0.01;
    parsed.pitchTrackingEnabled = groupsPitchTrack;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();

    for (auto* grp : groupsXml->getChildIterator())
    {
        if (!grp->hasTagName("group"))
            continue;

        if (grp->hasAttribute("seqMode"))
            applySeqModeString(grp->getStringAttribute("seqMode"));

        const int grpSeqPos = grp->getIntAttribute("seqPosition", 1);
        const juce::String grpTrigger = grp->getStringAttribute("trigger", "attack");
        const double grpVolDb = groupsVolDb + parseDecentVolumeDb(grp->getStringAttribute("volume"), 0.0);
        const double grpTuningSemi = groupsTuningSemi
            + grp->getDoubleAttribute("groupTuning", grp->getDoubleAttribute("tuning", 0.0));

        const double grpAtkMs = grp->hasAttribute("attack")
            ? grp->getDoubleAttribute("attack") * 1000.0
            : static_cast<double>(parsed.globalAttackMs);
        const double grpDecMs = grp->hasAttribute("decay")
            ? grp->getDoubleAttribute("decay") * 1000.0
            : static_cast<double>(parsed.globalDecayMs);
        const double grpSus = grp->hasAttribute("sustain")
            ? grp->getDoubleAttribute("sustain")
            : static_cast<double>(parsed.globalSustainLevel);
        const double grpRelMs = grp->hasAttribute("release")
            ? grp->getDoubleAttribute("release") * 1000.0
            : static_cast<double>(parsed.globalReleaseMs);
        const bool grpLoop = grp->getStringAttribute("loopEnabled").equalsIgnoreCase("true")
                          || grp->getIntAttribute("loopEnabled", 0) != 0;

        if (grp->hasAttribute("pitchKeyTrack"))
            parsed.pitchTrackingEnabled = grp->getDoubleAttribute("pitchKeyTrack", 1.0) > 0.01;

        for (auto* smp : grp->getChildIterator())
        {
            if (!smp->hasTagName("sample"))
                continue;

            const juce::String relPath = smp->getStringAttribute("path").replaceCharacter('\\', '/');
            if (relPath.isEmpty())
                continue;

            juce::File resolvedFile = resolveDsRelativeFile(baseDir, relPath);

            SampleMapZoneState z;
            z.filePath = resolvedFile.getFullPathName();
            z.sampleName = smp->getStringAttribute("owmbSampleName", resolvedFile.getFileName());
            z.rootNote = parseDecentMidiNote(smp->getStringAttribute("rootNote"), 60);
            z.keyLow = parseDecentMidiNote(smp->getStringAttribute("loNote"), z.rootNote);
            z.keyHigh = parseDecentMidiNote(smp->getStringAttribute("hiNote"), z.rootNote);
            if (z.keyLow > z.keyHigh)
                std::swap(z.keyLow, z.keyHigh);

            z.velLow = juce::jlimit(0, 127, smp->getIntAttribute("loVel", 0));
            z.velHigh = juce::jlimit(z.velLow, 127, smp->getIntAttribute("hiVel", 127));

            const int seqPos = smp->hasAttribute("owmbRoundRobinIndex")
                ? smp->getIntAttribute("owmbRoundRobinIndex", 1)
                : smp->getIntAttribute("seqPosition", grpSeqPos);
            z.roundRobinIndex = std::max(1, seqPos);

            const juce::String trig = smp->getStringAttribute("trigger", grpTrigger);
            z.isReleaseTrigger = smp->hasAttribute("owmbIsReleaseTrigger")
                ? (smp->getIntAttribute("owmbIsReleaseTrigger", 0) != 0)
                : trig.equalsIgnoreCase("release");

            const double smpVolDb = grpVolDb + parseDecentVolumeDb(smp->getStringAttribute("volume"), 0.0);
            z.gainDb = static_cast<float>(juce::jlimit(-48.0, 24.0, smpVolDb));

            const double smpTuneSemi = grpTuningSemi + smp->getDoubleAttribute("tuning", 0.0);
            z.fineTuneCents = static_cast<float>(juce::jlimit(-2400.0, 2400.0, smpTuneSemi * 100.0));

            z.attackMs = static_cast<float>(smp->hasAttribute("attack") ? smp->getDoubleAttribute("attack") * 1000.0 : grpAtkMs);
            z.decayMs = static_cast<float>(smp->hasAttribute("decay") ? smp->getDoubleAttribute("decay") * 1000.0 : grpDecMs);
            z.sustainLevel = static_cast<float>(juce::jlimit(0.0, 1.0, smp->hasAttribute("sustain") ? smp->getDoubleAttribute("sustain") : grpSus));
            z.releaseMs = static_cast<float>(smp->hasAttribute("owmbReleaseMs")
                ? smp->getDoubleAttribute("owmbReleaseMs")
                : (smp->hasAttribute("release") ? smp->getDoubleAttribute("release") * 1000.0 : grpRelMs));

            if (smp->hasAttribute("owmbVelocitySensitivity"))
                z.velocitySensitivity = static_cast<float>(smp->getDoubleAttribute("owmbVelocitySensitivity", -1.0));
            else if (smp->hasAttribute("ampVelTrack"))
                z.velocitySensitivity = static_cast<float>(juce::jlimit(0.0, 1.0, smp->getDoubleAttribute("ampVelTrack", 1.0)));

            const bool smpLoop = smp->hasAttribute("owmbIsLooping")
                ? (smp->getIntAttribute("owmbIsLooping", 0) != 0)
                : (smp->hasAttribute("loopEnabled")
                    ? (smp->getStringAttribute("loopEnabled").equalsIgnoreCase("true") || smp->getIntAttribute("loopEnabled", 0) != 0)
                    : grpLoop);
            z.isLooping = smpLoop;

            if (smp->hasAttribute("owmbSampleStartRatio"))
            {
                z.sampleStartRatio = smp->getDoubleAttribute("owmbSampleStartRatio", 0.0);
                z.sampleEndRatio = smp->getDoubleAttribute("owmbSampleEndRatio", 1.0);
                z.loopInRatio = smp->getDoubleAttribute("owmbLoopInRatio", 0.0);
                z.loopOutRatio = smp->getDoubleAttribute("owmbLoopOutRatio", 1.0);
                z.loopCrossfadeMs = smp->getDoubleAttribute("owmbLoopCrossfadeMs", 0.0);
                z.loopMarkersSet = smp->getIntAttribute("owmbLoopMarkersSet", 0) != 0;
                z.fadeInMs = smp->getDoubleAttribute("owmbFadeInMs", 0.0);
                z.fadeOutMs = smp->getDoubleAttribute("owmbFadeOutMs", 0.0);
                z.fadeInCurveType = smp->getIntAttribute("owmbFadeInCurveType", 0);
                z.fadeOutCurveType = smp->getIntAttribute("owmbFadeOutCurveType", 0);
            }
            else if (resolvedFile.existsAsFile()
                     && (smp->hasAttribute("start") || smp->hasAttribute("end")
                         || smp->hasAttribute("loopStart") || smp->hasAttribute("loopEnd")))
            {
                if (std::unique_ptr<juce::AudioFormatReader> r = std::unique_ptr<juce::AudioFormatReader>(fm.createReaderFor(resolvedFile)))
                {
                    const double total = static_cast<double>(std::max<juce::int64>(1, r->lengthInSamples));
                    const double sr = (r->sampleRate > 0.0) ? r->sampleRate : 44100.0;
                    if (smp->hasAttribute("start"))
                        z.sampleStartRatio = juce::jlimit(0.0, 0.999, smp->getStringAttribute("start").getLargeIntValue() / total);
                    if (smp->hasAttribute("end"))
                        z.sampleEndRatio = juce::jlimit(z.sampleStartRatio + 0.001, 1.0, smp->getStringAttribute("end").getLargeIntValue() / total);
                    if (smp->hasAttribute("loopStart") || smp->hasAttribute("loopEnd"))
                    {
                        z.loopMarkersSet = true;
                        if (smp->hasAttribute("loopStart"))
                            z.loopInRatio = juce::jlimit(0.0, 0.999, smp->getStringAttribute("loopStart").getLargeIntValue() / total);
                        if (smp->hasAttribute("loopEnd"))
                            z.loopOutRatio = juce::jlimit(z.loopInRatio + 0.001, 1.0, smp->getStringAttribute("loopEnd").getLargeIntValue() / total);
                        if (smp->hasAttribute("loopCrossfade"))
                            z.loopCrossfadeMs = (static_cast<double>(smp->getStringAttribute("loopCrossfade").getLargeIntValue()) / sr) * 1000.0;
                    }
                    else if (z.isLooping)
                    {
                        double metaLoopIn = 0.0, metaLoopOut = 1.0, metaLoopXfadeMs = 0.0;
                        bool metaHasLoopPts = false;
                        int metaRoot = -1;
                        if (AudioEngine::extractMetadataLoopAndRoot(resolvedFile, r.get(),
                                                                    metaLoopIn, metaLoopOut, metaLoopXfadeMs,
                                                                    metaHasLoopPts, metaRoot) && metaHasLoopPts)
                        {
                            z.loopInRatio = metaLoopIn;
                            z.loopOutRatio = metaLoopOut;
                            if (metaLoopXfadeMs > 0.0)
                                z.loopCrossfadeMs = metaLoopXfadeMs;
                            z.loopMarkersSet = true;
                        }
                    }
                }
            }
            else if (resolvedFile.existsAsFile() && z.isLooping)
            {
                double metaLoopIn = 0.0, metaLoopOut = 1.0, metaLoopXfadeMs = 0.0;
                bool metaHasLoopPts = false;
                int metaRoot = -1;
                if (AudioEngine::extractMetadataLoopAndRoot(resolvedFile, nullptr,
                                                            metaLoopIn, metaLoopOut, metaLoopXfadeMs,
                                                            metaHasLoopPts, metaRoot) && metaHasLoopPts)
                {
                    z.loopInRatio = metaLoopIn;
                    z.loopOutRatio = metaLoopOut;
                    if (metaLoopXfadeMs > 0.0)
                        z.loopCrossfadeMs = metaLoopXfadeMs;
                    z.loopMarkersSet = true;
                }
            }

            if (z.isLooping)
                parsed.loopingEnabled = true;

            parsed.zones.push_back(std::move(z));
        }
    }

    // ── Parse <effects> directly into OWMB Effects Rack modules (SampleMapState::presetRackEffects) ──
    struct ImportedDsEffectSlot
    {
        juce::String dsType;
        juce::String instanceId;
        PerformanceEffectType owmbType { PerformanceEffectType::Reverb };
        std::shared_ptr<RackEffectBase> proto;
    };
    std::vector<ImportedDsEffectSlot> importedSlots;

    auto makeSlotFromDsXml = [&](const juce::XmlElement* eff, const juce::String& fallbackDsType, int slotIdx) -> ImportedDsEffectSlot
    {
        ImportedDsEffectSlot slot;
        const juce::String tName = (eff != nullptr ? eff->getStringAttribute("type") : fallbackDsType).trim().toLowerCase();
        slot.dsType = tName;
        slot.instanceId = "ds_fx_" + juce::String(slotIdx);

        if (tName == "convolution" || tName == "convolution_reverb" || tName == "ir")
        {
            slot.owmbType = PerformanceEffectType::ConvolutionReverb;
            slot.proto = PerformanceRackDSP::createEffect(slot.owmbType);
            if (auto conv = std::dynamic_pointer_cast<RackConvolutionReverb>(slot.proto))
            {
                if (eff != nullptr)
                {
                    const juce::String irRel = eff->getStringAttribute("irFile",
                                                eff->getStringAttribute("ir_file",
                                                eff->getStringAttribute("file",
                                                eff->getStringAttribute("path"))));
                    if (irRel.isNotEmpty())
                    {
                        const juce::File irFile = resolveDsRelativeFile(baseDir, irRel);
                        if (irFile.existsAsFile())
                            conv->loadIrFromFile(irFile);
                    }
                    const double rawMix = eff->getDoubleAttribute("mix", eff->getDoubleAttribute("wetLevel", 0.35));
                    conv->setParameter("mix", static_cast<float>(juce::jlimit(0.0, 100.0, rawMix <= 1.5 ? rawMix * 100.0 : rawMix)));
                }
            }
        }
        else if (tName == "reverb")
        {
            slot.owmbType = PerformanceEffectType::Reverb;
            slot.proto = PerformanceRackDSP::createEffect(slot.owmbType);
            if (slot.proto && eff != nullptr)
            {
                slot.proto->setParameter("size", static_cast<float>(juce::jlimit(0.0, 1.0, eff->getDoubleAttribute("roomSize", 0.65))));
                slot.proto->setParameter("damping", static_cast<float>(juce::jlimit(0.0, 1.0, eff->getDoubleAttribute("damping", 0.35))));
                slot.proto->setParameter("width", static_cast<float>(juce::jlimit(0.0, 1.0, eff->getDoubleAttribute("width", 1.0))));
                slot.proto->setParameter("mix", static_cast<float>(juce::jlimit(0.0, 1.0, eff->getDoubleAttribute("wetLevel", 0.30))));
            }
        }
        else if (tName == "shimmer")
        {
            slot.owmbType = PerformanceEffectType::ShimmerReverb;
            slot.proto = PerformanceRackDSP::createEffect(slot.owmbType);
            if (slot.proto && eff != nullptr)
            {
                slot.proto->setParameter("size", static_cast<float>(juce::jlimit(10.0, 100.0, eff->getDoubleAttribute("roomSize", 0.82) * 100.0)));
                slot.proto->setParameter("mix", static_cast<float>(juce::jlimit(0.0, 100.0, eff->getDoubleAttribute("wetLevel", 0.40) * 100.0)));
            }
        }
        else if (tName == "lowpass" || tName == "lowpass_4pl" || tName == "highpass" || tName == "bandpass" || tName == "notch" || tName == "peak")
        {
            slot.owmbType = PerformanceEffectType::Filter;
            slot.proto = PerformanceRackDSP::createEffect(slot.owmbType);
            if (slot.proto)
            {
                float modeVal = 0.0f;
                if (tName == "highpass") modeVal = 1.0f;
                else if (tName == "bandpass" || tName == "peak") modeVal = 2.0f;
                else if (tName == "notch") modeVal = 3.0f;
                slot.proto->setParameter("mode", modeVal);
                if (eff != nullptr)
                {
                    slot.proto->setParameter("cutoff", static_cast<float>(juce::jlimit(20.0, 20000.0, eff->getDoubleAttribute("frequency", 18000.0))));
                    slot.proto->setParameter("resonance", static_cast<float>(juce::jlimit(0.5, 10.0, eff->getDoubleAttribute("resonance", 0.707))));
                }
                else
                {
                    slot.proto->setParameter("cutoff", 16000.0f);
                    slot.proto->setParameter("resonance", 0.8f);
                }
                slot.proto->setParameter("mix", 1.0f);
            }
        }
        else if (tName == "delay")
        {
            slot.owmbType = PerformanceEffectType::Delay;
            slot.proto = PerformanceRackDSP::createEffect(slot.owmbType);
            if (slot.proto && eff != nullptr)
            {
                const double rawTime = eff->getDoubleAttribute("delayTime", 0.35);
                const double timeMs = (rawTime <= 10.0) ? (rawTime * 1000.0) : rawTime;
                slot.proto->setParameter("time", static_cast<float>(juce::jlimit(10.0, 2000.0, timeMs)));
                slot.proto->setParameter("feedback", static_cast<float>(juce::jlimit(0.0, 0.95, eff->getDoubleAttribute("feedback", 0.35))));
                const double stOff = std::abs(eff->getDoubleAttribute("stereoOffset", 0.0));
                slot.proto->setParameter("pingpong", stOff > 0.0005 ? 0.65f : 0.20f);
                slot.proto->setParameter("mix", static_cast<float>(juce::jlimit(0.0, 1.0, eff->getDoubleAttribute("wetLevel", 0.25))));
            }
        }
        else if (tName == "chorus")
        {
            slot.owmbType = PerformanceEffectType::Chorus;
            slot.proto = PerformanceRackDSP::createEffect(slot.owmbType);
            if (slot.proto && eff != nullptr)
            {
                slot.proto->setParameter("rate", static_cast<float>(juce::jlimit(0.1, 10.0, eff->getDoubleAttribute("modRate", 1.0))));
                const double rawD = eff->getDoubleAttribute("modDepth", 0.3);
                slot.proto->setParameter("depth", static_cast<float>(juce::jlimit(0.5, 15.0, rawD <= 1.0 ? (0.5 + rawD * 10.0) : rawD)));
                slot.proto->setParameter("mix", static_cast<float>(juce::jlimit(0.0, 1.0, eff->getDoubleAttribute("mix", 0.35))));
            }
        }
        else if (tName == "phaser")
        {
            slot.owmbType = PerformanceEffectType::Phaser;
            slot.proto = PerformanceRackDSP::createEffect(slot.owmbType);
            if (slot.proto && eff != nullptr)
            {
                slot.proto->setParameter("rate", static_cast<float>(juce::jlimit(0.05, 8.0, eff->getDoubleAttribute("modRate", 0.5))));
                slot.proto->setParameter("depth", static_cast<float>(juce::jlimit(0.0, 1.0, eff->getDoubleAttribute("modDepth", 0.65))));
                slot.proto->setParameter("feedback", static_cast<float>(juce::jlimit(0.0, 0.9, eff->getDoubleAttribute("feedback", 0.45))));
                slot.proto->setParameter("mix", static_cast<float>(juce::jlimit(0.0, 1.0, eff->getDoubleAttribute("mix", 0.45))));
            }
        }
        else if (tName == "flanger")
        {
            slot.owmbType = PerformanceEffectType::Flanger;
            slot.proto = PerformanceRackDSP::createEffect(slot.owmbType);
        }
        else if (tName == "wave_shaper" || tName == "overdrive" || tName == "distortion")
        {
            slot.owmbType = PerformanceEffectType::Distortion;
            slot.proto = PerformanceRackDSP::createEffect(slot.owmbType);
            if (slot.proto && eff != nullptr)
            {
                const double drv = eff->getDoubleAttribute("drive", 0.25);
                const double boost = eff->getDoubleAttribute("driveBoost", 1.0);
                const double db = (drv <= 1.5) ? (drv * 22.0 + (boost - 1.0) * 4.0) : drv;
                slot.proto->setParameter("drive", static_cast<float>(juce::jlimit(0.0, 36.0, db)));
                slot.proto->setParameter("mix", static_cast<float>(juce::jlimit(0.0, 1.0, eff->getDoubleAttribute("mix", 0.80))));
            }
        }
        else if (tName == "bitcrusher" || tName == "lofi")
        {
            slot.owmbType = PerformanceEffectType::Bitcrusher;
            slot.proto = PerformanceRackDSP::createEffect(slot.owmbType);
        }
        else if (tName == "compressor")
        {
            slot.owmbType = PerformanceEffectType::Compressor;
            slot.proto = PerformanceRackDSP::createEffect(slot.owmbType);
        }
        else // "gain" or unknown -> clean 3-Band EQ / utility stage
        {
            slot.owmbType = PerformanceEffectType::ParametricEQ;
            slot.proto = PerformanceRackDSP::createEffect(slot.owmbType);
        }

        if (slot.proto != nullptr && eff != nullptr && eff->hasAttribute("enabled"))
            slot.proto->setBypassed(!eff->getBoolAttribute("enabled", true));

        return slot;
    };

    if (auto* effectsXml = root->getChildByName("effects"))
    {
        for (auto* eff : effectsXml->getChildIterator())
        {
            if (eff->hasTagName("effect"))
            {
                const int idx = static_cast<int>(importedSlots.size());
                importedSlots.push_back(makeSlotFromDsXml(eff, "reverb", idx));
            }
        }
    }

    // Helper: find an imported slot at `effPos` (if compatible) or find/create a matching OWMB effect slot
    auto resolveOrEnsureEffectSlot = [&](int effPos, PerformanceEffectType desiredType, const juce::String& fallbackDsType) -> ImportedDsEffectSlot&
    {
        if (effPos >= 0 && effPos < static_cast<int>(importedSlots.size())
            && importedSlots[static_cast<size_t>(effPos)].owmbType == desiredType)
        {
            return importedSlots[static_cast<size_t>(effPos)];
        }
        for (auto& s : importedSlots)
        {
            if (s.owmbType == desiredType)
                return s;
        }
        const int newIdx = static_cast<int>(importedSlots.size());
        importedSlots.push_back(makeSlotFromDsXml(nullptr, fallbackDsType, newIdx));
        return importedSlots.back();
    };

    auto mapDsValueToOwmbParamNorm = [](const RackEffectBase* proto,
                                        const juce::String& paramId,
                                        const juce::String& dsParamUpper,
                                        double dsVal) -> float
    {
        if (proto == nullptr)
            return juce::jlimit(0.0f, 1.0f, static_cast<float>(dsVal));

        for (const auto& p : proto->getParameterInfos())
        {
            if (p.id != paramId)
                continue;

            double physical = dsVal;
            if (paramId == "cutoff")
            {
                // DS frequency is usually 20..22000 Hz, or normalized 0..1 if no translation table
                if (dsVal >= 0.0 && dsVal <= 1.2 && !dsParamUpper.contains("HZ"))
                    physical = 20.0 + dsVal * (20000.0 - 20.0);
            }
            else if (paramId == "time")
            {
                // DS FX_DELAY_TIME is in seconds (e.g. 0.01..2.0), OWMB RackDelay is in ms
                if (dsVal <= 10.0)
                    physical = dsVal * 1000.0;
            }
            else if (paramId == "depth" && proto->getType() == PerformanceEffectType::Chorus)
            {
                if (dsVal <= 1.0)
                    physical = 0.5 + dsVal * 12.0;
            }
            else if (paramId == "drive" && proto->getType() == PerformanceEffectType::Distortion)
            {
                if (dsVal <= 1.5)
                    physical = dsVal * 24.0;
            }
            else if ((paramId == "mix" || paramId == "size" || paramId == "damping") && p.maxValue > 5.0f && dsVal <= 1.5)
            {
                physical = dsVal * 100.0;
            }

            const double span = std::max(1e-6, static_cast<double>(p.maxValue - p.minValue));
            return juce::jlimit(0.0f, 1.0f, static_cast<float>((physical - p.minValue) / span));
        }
        return juce::jlimit(0.0f, 1.0f, static_cast<float>(dsVal));
    };

    // ── Parse <ui> background, decorative <image>/<label>s, custom filmstrip knobs/sliders, & <binding>s ──
    if (auto* uiXml = root->getChildByName("ui"))
    {
        const double uiW = std::max(200.0, uiXml->getDoubleAttribute("width", 812.0));
        const double uiH = std::max(120.0, uiXml->getDoubleAttribute("height", 375.0));
        parsed.instrument.dsCanvasWidth = juce::roundToInt(uiW);
        parsed.instrument.dsCanvasHeight = juce::roundToInt(uiH);
        parsed.instrument.dsSourceFullHeight = juce::roundToInt(uiH);
        parsed.instrument.dsBgMode = uiXml->getStringAttribute("bgMode", "top_left").trim().toLowerCase();
        parsed.instrument.backgroundFitMode = 1; // Contain (1:1 aspect alignment with DS controls & artwork)
        parsed.instrument.backgroundDim = 0.0f;  // Show DS preset artwork at full clarity

        const juce::String uiBgCol = uiXml->getStringAttribute("bgColor");
        if (uiBgCol.isNotEmpty())
            parsed.instrument.bgColourHex = uiBgCol;

        const juce::String bgRel = uiXml->getStringAttribute("bgImage");
        if (bgRel.isNotEmpty())
        {
            juce::File bgFile = resolveDsRelativeFile(baseDir, bgRel);
            if (bgFile.existsAsFile())
                parsed.instrument.backgroundImagePath = bgFile.getFullPathName();
        }

        struct RawRectPx { double x { 0.0 }; double y { 0.0 }; double w { 0.0 }; double h { 0.0 }; };
        std::vector<RawRectPx> rawLabelRects;
        std::vector<RawRectPx> rawImageRects;
        std::vector<RawRectPx> rawKnobRects;
        bool anyKnobHasCustomSkin = false;

        auto parseLabelElement = [&](const juce::XmlElement& el)
        {
            const juce::String txt = el.getStringAttribute("text");
            if (txt.isEmpty())
                return;
            InstrumentDecorLabelState d;
            d.text = txt;
            const double lx = el.getDoubleAttribute("x", 0.0);
            const double ly = el.getDoubleAttribute("y", 0.0);
            const double lw = el.getDoubleAttribute("width", 160.0);
            const double lh = el.getDoubleAttribute("height", 24.0);
            d.fontSize = static_cast<float>(juce::jlimit(8.0, 48.0, el.getDoubleAttribute("textSize", 14.0)));
            const juce::String col = el.getStringAttribute("textColor");
            if (col.isNotEmpty())
                d.colourHex = col;
            const juce::String align = el.getStringAttribute("hAlign", "center").toLowerCase();
            d.hAlign = (align == "left") ? 0 : ((align == "right") ? 2 : 1);
            const juce::String vAlignStr = el.getStringAttribute("vAlign", "center").toLowerCase();
            d.vAlign = (vAlignStr == "top") ? 0 : ((vAlignStr == "bottom") ? 2 : 1);
            rawLabelRects.push_back({ lx, ly, lw, lh });
            parsed.instrument.decorLabels.push_back(std::move(d));
        };

        auto parseImageElement = [&](const juce::XmlElement& el)
        {
            const juce::String rel = el.getStringAttribute("image", el.getStringAttribute("path"));
            if (rel.isEmpty())
                return;
            juce::File imgFile = resolveDsRelativeFile(baseDir, rel);
            if (!imgFile.existsAsFile())
                return;

            const double ix = el.getDoubleAttribute("x", 0.0);
            const double iy = el.getDoubleAttribute("y", 0.0);
            double iw = el.getDoubleAttribute("width", 0.0);
            double ih = el.getDoubleAttribute("height", 0.0);
            if (!el.hasAttribute("width") || !el.hasAttribute("height"))
            {
                juce::Image imgAsset = juce::ImageCache::getFromFile(imgFile);
                if (imgAsset.isValid())
                {
                    if (!el.hasAttribute("width"))  iw = static_cast<double>(imgAsset.getWidth());
                    if (!el.hasAttribute("height")) ih = static_cast<double>(imgAsset.getHeight());
                }
            }
            if (iw <= 0.0) iw = uiW;
            if (ih <= 0.0) ih = uiH;

            // If preset uses a full-canvas <image x="0" y="0" width="uiW" height="uiH"> instead of <ui bgImage="...">,
            // promote it to backgroundImagePath so it gets exact 1:1 DS pixel-scale cropping & header offset.
            if (parsed.instrument.backgroundImagePath.isEmpty()
                && std::abs(ix) <= 1.0 && std::abs(iy) <= 1.0
                && iw >= uiW * 0.95 && ih >= uiH * 0.95)
            {
                parsed.instrument.backgroundImagePath = imgFile.getFullPathName();
                return;
            }

            InstrumentDecorImageState d;
            d.imagePath = imgFile.getFullPathName();
            const juce::String arMode = el.getStringAttribute("aspectRatioMode",
                                                              el.getStringAttribute("aspectRatio", "stretch")).toLowerCase();
            d.maintainAspect = (arMode == "preserve" || arMode == "fit");
            rawImageRects.push_back({ ix, iy, iw, ih });
            parsed.instrument.decorImages.push_back(std::move(d));
        };

        auto parseControlElement = [&](const juce::XmlElement& kn)
        {
            const bool isLabeledKnobTag = kn.hasTagName("labeled-knob");
            const bool isButtonTag = kn.hasTagName("button");
            const bool isMenuTag = kn.hasTagName("menu");
            const bool isXyPadTag = kn.hasTagName("xyPad");
            const bool isDrawbarsTag = kn.hasTagName("drawbars");
            const bool isControlTag = kn.hasTagName("control") || kn.hasTagName("slider");
            const juce::String styleStr = kn.getStringAttribute("style", isLabeledKnobTag ? "rotary" : "rotary_vertical_drag").toLowerCase();

            // Skip non-interactive / unknown elements
            if (!isLabeledKnobTag && !isButtonTag && !isMenuTag && !isXyPadTag && !isDrawbarsTag && !isControlTag)
                return;

            InstrumentKnobState k;
            k.id = juce::Uuid().toString();
            k.label = kn.getStringAttribute("label", kn.getStringAttribute("parameterName", ""));

            // <labeled-knob> displays a caption by default; <control> normally sits over baked artwork labels unless showLabel="true"
            if (kn.hasAttribute("showLabel"))
                k.showLabel = kn.getBoolAttribute("showLabel", isLabeledKnobTag);
            else
                k.showLabel = isLabeledKnobTag && k.label.isNotEmpty();

            if (k.label.isEmpty())
            {
                if (isXyPadTag) k.label = "XY Pad";
                else if (isDrawbarsTag) k.label = "Drawbars";
                else if (isMenuTag) k.label = "Menu";
                else k.label = "Control " + juce::String(parsed.instrument.knobs.size() + 1);
            }

            // Custom Filmstrip Image (customSkinImage / custom_skin_vertical_drag / custom_skin_horizontal_drag)
            juce::String skinRel = kn.getStringAttribute("customSkinImage",
                                   kn.getStringAttribute("image", kn.getStringAttribute("mainImage")));

            // Handle DecentSampler multi-state <button><state name="..." mainImage="..."> & <menu><option name="...">
            int numStates = 0;
            const juce::XmlElement* activeStateXml = nullptr;
            int irTargetEffPos = -1;
            for (auto* st : kn.getChildIterator())
            {
                if (st->hasTagName("state") || st->hasTagName("option"))
                {
                    const juce::String optName = st->getStringAttribute("name", "Option " + juce::String(numStates + 1));
                    k.optionNames.add(optName);

                    juce::String resolvedOptIr;
                    for (auto* ob : st->getChildIterator())
                    {
                        if (!ob->hasTagName("binding"))
                            continue;
                        const juce::String bParam = ob->getStringAttribute("parameter").trim().toUpperCase();
                        const juce::String bVal = ob->getStringAttribute("translationValue",
                                                  ob->getStringAttribute("value"));
                        const bool looksLikeIrPath = bVal.endsWithIgnoreCase(".wav")
                            || bVal.endsWithIgnoreCase(".aif")
                            || bVal.endsWithIgnoreCase(".aiff")
                            || bVal.endsWithIgnoreCase(".flac");
                        if (bVal.isNotEmpty() && (bParam.contains("IR") || bParam.contains("FILE") || looksLikeIrPath))
                        {
                            const juce::File irF = resolveDsRelativeFile(baseDir, bVal);
                            if (irF.existsAsFile())
                            {
                                resolvedOptIr = irF.getFullPathName();
                                if (irTargetEffPos < 0)
                                    irTargetEffPos = ob->hasAttribute("effectIndex")
                                        ? ob->getIntAttribute("effectIndex", 0)
                                        : ob->getIntAttribute("position", 0);
                            }
                        }
                    }
                    k.optionIrPaths.add(resolvedOptIr);

                    if (numStates == kn.getIntAttribute("value", 0))
                        activeStateXml = st;
                    ++numStates;
                }
            }
            if ((isButtonTag || isMenuTag) && activeStateXml != nullptr)
            {
                if (skinRel.isEmpty())
                    skinRel = activeStateXml->getStringAttribute("mainImage", activeStateXml->getStringAttribute("image"));
                if (kn.getStringAttribute("label").isEmpty() && activeStateXml->hasAttribute("name"))
                    k.label = activeStateXml->getStringAttribute("name");
            }

            int filmstripFrameW = 0;
            int filmstripFrameH = 0;
            if (skinRel.isNotEmpty())
            {
                juce::File skinFile = resolveDsRelativeFile(baseDir, skinRel);
                if (skinFile.existsAsFile())
                {
                    k.filmstripImagePath = skinFile.getFullPathName();
                    k.filmstripNumFrames = std::max(0, kn.getIntAttribute("customSkinNumFrames", kn.getIntAttribute("numFrames", 0)));
                    const juce::String orient = kn.getStringAttribute("customSkinImageOrientation", "vertical").toLowerCase();
                    k.filmstripHorizontal = orient.startsWith("horiz");
                    k.controlType = 1; // Filmstrip
                    k.style = 4;       // Custom Filmstrip style
                    anyKnobHasCustomSkin = true;

                    if (!kn.hasAttribute("width") || !kn.hasAttribute("height"))
                    {
                        juce::Image skinImg = juce::ImageCache::getFromFile(skinFile);
                        if (skinImg.isValid())
                        {
                            const int iw = skinImg.getWidth();
                            const int ih = skinImg.getHeight();
                            int nf = k.filmstripNumFrames;
                            if (nf <= 0)
                            {
                                if (!k.filmstripHorizontal && ih >= iw * 2)
                                    nf = std::max(1, ih / std::max(1, iw));
                                else if (k.filmstripHorizontal && iw >= ih * 2)
                                    nf = std::max(1, iw / std::max(1, ih));
                                else
                                    nf = 1;
                            }
                            filmstripFrameW = k.filmstripHorizontal ? std::max(1, iw / nf) : iw;
                            filmstripFrameH = k.filmstripHorizontal ? ih : std::max(1, ih / nf);
                        }
                    }
                }
            }

            k.textSize = static_cast<float>(juce::jlimit(8.0, 36.0, kn.getDoubleAttribute("textSize", 12.0)));
            const int defaultW = (filmstripFrameW > 0) ? filmstripFrameW
                : (isXyPadTag ? 150 : (isDrawbarsTag ? 180 : (isMenuTag ? 120 : (isButtonTag ? 84 : 80))));
            const int wPx = juce::jlimit(4, 2048, kn.getIntAttribute("width", defaultW));
            const int defaultLabeledH = wPx + juce::jlimit(16, 40, juce::roundToInt(k.textSize * 1.45f));
            const int defaultControlH = (filmstripFrameH > 0) ? filmstripFrameH
                : (isXyPadTag ? 120 : (isDrawbarsTag ? 110 : ((isButtonTag || isMenuTag) ? 30 : wPx)));
            const int hPx = kn.hasAttribute("height")
                ? juce::jlimit(4, 2048, kn.getIntAttribute("height", defaultControlH))
                : (isLabeledKnobTag ? defaultLabeledH : defaultControlH);

            const double xPx = kn.getDoubleAttribute("x", uiW * 0.5 - wPx * 0.5);
            const double yPx = kn.getDoubleAttribute("y", uiH * 0.35 - hPx * 0.5);

            k.sizePx = juce::jlimit(4, 2048, std::min(wPx, hPx));
            k.widthPx = wPx;
            k.heightPx = hPx;
            rawKnobRects.push_back({ xPx, yPx, static_cast<double>(wPx), static_cast<double>(hPx) });

            if (k.controlType != 1)
            {
                if (isMenuTag)
                    k.controlType = 5; // Menu
                else if (isXyPadTag)
                    k.controlType = 6; // XYPad
                else if (isDrawbarsTag)
                    k.controlType = 7; // Drawbars
                else if (isButtonTag)
                    k.controlType = 4; // ToggleButton
                else if (styleStr.contains("linear") && (styleStr.contains("vert") || hPx > wPx * 1.3))
                    k.controlType = 2; // LinearVertical
                else if (styleStr.contains("linear"))
                    k.controlType = 3; // LinearHorizontal
                else
                    k.controlType = 0; // Rotary
            }

            double minV = kn.getDoubleAttribute("minValue", 0.0);
            double maxV = kn.getDoubleAttribute("maxValue", 1.0);
            double rawV = kn.getDoubleAttribute("value", kn.getDoubleAttribute("defaultValue", 0.5 * (minV + maxV)));

            if ((isButtonTag || isMenuTag) && numStates >= 2)
            {
                minV = 0.0;
                maxV = static_cast<double>(numStates - 1);
                rawV = kn.getDoubleAttribute("value", 0.0);
            }

            const double normV = (std::abs(maxV - minV) > 1e-6) ? ((rawV - minV) / (maxV - minV)) : 0.5;
            k.value = juce::jlimit(0.0f, 1.0f, static_cast<float>(normV));
            k.defaultValue = k.value;

            // If this <menu> selects an IR file for Convolution Reverb, ensure the Convolution Reverb rack exists
            // and auto-load the currently selected dropdown IR into it!
            bool hasAnyIrOption = false;
            for (const auto& ip : k.optionIrPaths)
            {
                if (ip.isNotEmpty()) { hasAnyIrOption = true; break; }
            }
            if (hasAnyIrOption)
            {
                auto& convSlot = resolveOrEnsureEffectSlot(irTargetEffPos, PerformanceEffectType::ConvolutionReverb, "convolution");
                k.irTargetEffectId = convSlot.instanceId;
                const int selIdx = (k.optionIrPaths.size() >= 2)
                    ? juce::jlimit(0, k.optionIrPaths.size() - 1, juce::roundToInt(k.value * static_cast<float>(k.optionIrPaths.size() - 1)))
                    : 0;
                const juce::String selIrPath = (selIdx >= 0 && selIdx < k.optionIrPaths.size()) ? k.optionIrPaths[selIdx] : juce::String();
                if (selIrPath.isNotEmpty())
                {
                    if (auto conv = std::dynamic_pointer_cast<RackConvolutionReverb>(convSlot.proto))
                        conv->loadIrFromFile(juce::File(selIrPath));
                }
            }

            const juce::String fgHex = kn.getStringAttribute("trackForegroundColor");
            if (fgHex.isNotEmpty()) k.colourHex = fgHex;
            const juce::String bgHex = kn.getStringAttribute("trackBackgroundColor");
            if (bgHex.isNotEmpty()) k.trackBgColourHex = bgHex;
            const juce::String txtHex = kn.getStringAttribute("textColor");
            if (txtHex.isNotEmpty()) k.textColourHex = txtHex;

            auto parseBindingXml = [&](const juce::XmlElement& bEl)
            {
                const juce::String param = bEl.getStringAttribute("parameter").trim().toUpperCase();
                const juce::String bType = bEl.getStringAttribute("type").trim().toLowerCase();
                const int effPos = bEl.hasAttribute("effectIndex")
                    ? bEl.getIntAttribute("effectIndex", 0)
                    : bEl.getIntAttribute("position", 0);

                double outAtZero = minV;
                double outAtOne  = maxV;
                if (bEl.hasAttribute("translationOutputMin") || bEl.hasAttribute("translationOutputMax"))
                {
                    outAtZero = bEl.getDoubleAttribute("translationOutputMin", minV);
                    outAtOne  = bEl.getDoubleAttribute("translationOutputMax", maxV);
                }
                else if (bEl.getStringAttribute("translation").equalsIgnoreCase("fixed_value"))
                {
                    return;
                }

                auto assignSamplerRange = [&](InstrumentMacroTarget& t, double n0, double n1)
                {
                    n0 = juce::jlimit(0.0, 1.0, n0);
                    n1 = juce::jlimit(0.0, 1.0, n1);
                    if (n0 > n1) { t.inverted = true;  t.minRange = static_cast<float>(n1); t.maxRange = static_cast<float>(n0); }
                    else         { t.inverted = false; t.minRange = static_cast<float>(n0); t.maxRange = static_cast<float>(n1); }
                };

                InstrumentMacroTarget t;
                if (param == "ENV_ATTACK")
                {
                    t.targetKind = 0; t.paramId = "attackMs"; t.displayName = "Sampler: Attack";
                    assignSamplerRange(t, (outAtZero * 1000.0 - 1.0) / 1999.0, (outAtOne * 1000.0 - 1.0) / 1999.0);
                }
                else if (param == "ENV_DECAY")
                {
                    t.targetKind = 0; t.paramId = "decayMs"; t.displayName = "Sampler: Decay";
                    assignSamplerRange(t, (outAtZero * 1000.0 - 1.0) / 1999.0, (outAtOne * 1000.0 - 1.0) / 1999.0);
                }
                else if (param == "ENV_SUSTAIN")
                {
                    t.targetKind = 0; t.paramId = "sustain"; t.displayName = "Sampler: Sustain";
                    assignSamplerRange(t, outAtZero, outAtOne);
                }
                else if (param == "ENV_RELEASE")
                {
                    t.targetKind = 0; t.paramId = "releaseMs"; t.displayName = "Sampler: Release";
                    assignSamplerRange(t, (outAtZero * 1000.0 - 5.0) / 4995.0, (outAtOne * 1000.0 - 5.0) / 4995.0);
                }
                else if (param == "AMP_VOLUME" || (param == "LEVEL" && bType == "effect"))
                {
                    t.targetKind = 0; t.paramId = "masterGain"; t.displayName = "Sampler: Master Volume";
                    assignSamplerRange(t, outAtZero / 1.5, outAtOne / 1.5);
                }
                else if (param == "GLOBAL_TUNING" || param == "GROUP_TUNING")
                {
                    t.targetKind = 0; t.paramId = "globalTuning"; t.displayName = "Sampler: Global Tune";
                    assignSamplerRange(t, (outAtZero + 12.0) / 24.0, (outAtOne + 12.0) / 24.0);
                }
                else if (param == "AMP_VEL_TRACK")
                {
                    t.targetKind = 0; t.paramId = "velSensitivity"; t.displayName = "Sampler: Velocity Sensitivity";
                    assignSamplerRange(t, outAtZero, outAtOne);
                }
                else if (param.contains("FILTER"))
                {
                    auto& slot = resolveOrEnsureEffectSlot(effPos, PerformanceEffectType::Filter, "lowpass");
                    t.targetKind = 1;
                    t.effectId = slot.instanceId;
                    t.effectType = static_cast<int>(PerformanceEffectType::Filter);
                    t.paramId = param.contains("RES") ? "resonance" : "cutoff";
                    t.displayName = param.contains("RES") ? "Multi-Mode Filter: Resonance" : "Multi-Mode Filter: Cutoff";
                    assignSamplerRange(t,
                        mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtZero),
                        mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtOne));
                }
                else if (effPos >= 0 && effPos < static_cast<int>(importedSlots.size())
                         && importedSlots[static_cast<size_t>(effPos)].owmbType == PerformanceEffectType::ConvolutionReverb
                         && (param.contains("MIX") || param.contains("WET") || param.contains("WIDTH")
                             || param.contains("DELAY") || param.contains("CUT") || param.contains("REVERB")))
                {
                    auto& slot = importedSlots[static_cast<size_t>(effPos)];
                    t.targetKind = 1;
                    t.effectId = slot.instanceId;
                    t.effectType = static_cast<int>(PerformanceEffectType::ConvolutionReverb);
                    if (param.contains("WIDTH"))           { t.paramId = "width";    t.displayName = "IR Convolution Reverb: Width"; }
                    else if (param.contains("DELAY"))      { t.paramId = "predelay"; t.displayName = "IR Convolution Reverb: Pre-Delay"; }
                    else if (param.contains("LOW"))        { t.paramId = "lowCut";   t.displayName = "IR Convolution Reverb: Low Cut"; }
                    else if (param.contains("HIGH"))       { t.paramId = "highCut";  t.displayName = "IR Convolution Reverb: High Cut"; }
                    else                                   { t.paramId = "mix";      t.displayName = "IR Convolution Reverb: Mix"; }
                    double norm0 = outAtZero;
                    double norm1 = outAtOne;
                    if (t.paramId == "mix" || t.paramId == "width")
                    {
                        if (outAtZero <= 1.5 && outAtOne <= 1.5)
                        {
                            norm0 = outAtZero;
                            norm1 = outAtOne;
                        }
                        else
                        {
                            norm0 = mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtZero);
                            norm1 = mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtOne);
                        }
                    }
                    else
                    {
                        norm0 = mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtZero);
                        norm1 = mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtOne);
                    }
                    assignSamplerRange(t, norm0, norm1);
                }
                else if (param.contains("REVERB"))
                {
                    // Always bind DS Reverb controls directly to OWMB's Studio Reverb module in the Effects Rack!
                    auto& slot = resolveOrEnsureEffectSlot(effPos, PerformanceEffectType::Reverb, "reverb");
                    t.targetKind = 1;
                    t.effectId = slot.instanceId;
                    t.effectType = static_cast<int>(PerformanceEffectType::Reverb);
                    if (param.contains("ROOM") || param.contains("SIZE"))
                    {
                        t.paramId = "size";
                        t.displayName = "Studio Reverb: Room Size";
                    }
                    else if (param.contains("DAMP"))
                    {
                        t.paramId = "damping";
                        t.displayName = "Studio Reverb: Damping";
                    }
                    else if (param.contains("WIDTH"))
                    {
                        t.paramId = "width";
                        t.displayName = "Studio Reverb: Stereo Width";
                    }
                    else
                    {
                        t.paramId = "mix";
                        t.displayName = "Studio Reverb: Mix";
                    }
                    assignSamplerRange(t,
                        mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtZero),
                        mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtOne));
                }
                else if (param.contains("DELAY"))
                {
                    auto& slot = resolveOrEnsureEffectSlot(effPos, PerformanceEffectType::Delay, "delay");
                    t.targetKind = 1;
                    t.effectId = slot.instanceId;
                    t.effectType = static_cast<int>(PerformanceEffectType::Delay);
                    t.paramId = param.contains("TIME") ? "time" : (param.contains("FEED") ? "feedback" : (param.contains("OFFSET") ? "pingpong" : "mix"));
                    t.displayName = "Stereo Delay: " + juce::String(param.contains("TIME") ? "Time" : (param.contains("FEED") ? "Feedback" : "Mix"));
                    assignSamplerRange(t,
                        mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtZero),
                        mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtOne));
                }
                else if (param.contains("CHORUS")
                         || ((param.contains("MOD_") || param == "FX_MIX") && effPos >= 0 && effPos < static_cast<int>(importedSlots.size())
                             && importedSlots[static_cast<size_t>(effPos)].owmbType == PerformanceEffectType::Chorus))
                {
                    auto& slot = resolveOrEnsureEffectSlot(effPos, PerformanceEffectType::Chorus, "chorus");
                    t.targetKind = 1;
                    t.effectId = slot.instanceId;
                    t.effectType = static_cast<int>(PerformanceEffectType::Chorus);
                    t.paramId = param.contains("RATE") ? "rate" : (param.contains("DEPTH") ? "depth" : "mix");
                    t.displayName = "Stereo Chorus: " + juce::String(param.contains("RATE") ? "Rate" : (param.contains("DEPTH") ? "Depth" : "Mix"));
                    assignSamplerRange(t,
                        mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtZero),
                        mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtOne));
                }
                else if (param.contains("PHASER")
                         || ((param.contains("MOD_") || param == "FX_MIX") && effPos >= 0 && effPos < static_cast<int>(importedSlots.size())
                             && importedSlots[static_cast<size_t>(effPos)].owmbType == PerformanceEffectType::Phaser))
                {
                    auto& slot = resolveOrEnsureEffectSlot(effPos, PerformanceEffectType::Phaser, "phaser");
                    t.targetKind = 1;
                    t.effectId = slot.instanceId;
                    t.effectType = static_cast<int>(PerformanceEffectType::Phaser);
                    t.paramId = param.contains("RATE") ? "rate" : (param.contains("DEPTH") ? "depth" : (param.contains("FEED") ? "feedback" : "mix"));
                    t.displayName = "Analog Phaser: " + juce::String(param.contains("RATE") ? "Rate" : (param.contains("DEPTH") ? "Depth" : "Mix"));
                    assignSamplerRange(t,
                        mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtZero),
                        mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtOne));
                }
                else if (param.contains("SHAPER") || param.contains("DRIVE"))
                {
                    auto& slot = resolveOrEnsureEffectSlot(effPos, PerformanceEffectType::Distortion, "wave_shaper");
                    t.targetKind = 1;
                    t.effectId = slot.instanceId;
                    t.effectType = static_cast<int>(PerformanceEffectType::Distortion);
                    t.paramId = param.contains("OUT") ? "output" : "drive";
                    t.displayName = param.contains("OUT") ? "Analog Saturation: Output" : "Analog Saturation: Drive";
                    assignSamplerRange(t,
                        mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtZero),
                        mapDsValueToOwmbParamNorm(slot.proto.get(), t.paramId, param, outAtOne));
                }
                else if (param == "ENABLED" && bType == "effect" && effPos >= 0 && effPos < static_cast<int>(importedSlots.size()))
                {
                    auto& slot = importedSlots[static_cast<size_t>(effPos)];
                    t.targetKind = 1;
                    t.effectId = slot.instanceId;
                    t.effectType = static_cast<int>(slot.owmbType);
                    t.paramId = "mix";
                    t.displayName = (slot.proto ? slot.proto->getName() : juce::String("Effect")) + ": Mix";
                    assignSamplerRange(t, 0.0, slot.proto ? mapDsValueToOwmbParamNorm(slot.proto.get(), "mix", param, slot.proto->getParameter("mix")) : 0.5);
                }
                else
                {
                    return;
                }

                // Also seed the prototype rack effect's initial parameter value from this knob's initial position!
                if (t.targetKind == 1)
                {
                    for (auto& sl : importedSlots)
                    {
                        if (sl.instanceId == t.effectId && sl.proto != nullptr)
                        {
                            const float effV = t.inverted ? (1.0f - k.value) : k.value;
                            const float mappedN = juce::jlimit(0.0f, 1.0f, t.minRange + effV * (t.maxRange - t.minRange));
                            for (const auto& pInfo : sl.proto->getParameterInfos())
                            {
                                if (pInfo.id == t.paramId)
                                {
                                    sl.proto->setParameter(pInfo.id, pInfo.minValue + mappedN * (pInfo.maxValue - pInfo.minValue));
                                    break;
                                }
                            }
                            break;
                        }
                    }
                }

                k.targets.push_back(std::move(t));
            };

            for (auto* b : kn.getChildIterator())
            {
                if (b->hasTagName("binding"))
                    parseBindingXml(*b);
                else if (b->hasTagName("state") || b->hasTagName("option") || b->hasTagName("x") || b->hasTagName("y"))
                {
                    for (auto* subB : b->getChildIterator())
                    {
                        if (subB->hasTagName("binding"))
                            parseBindingXml(*subB);
                    }
                }
            }

            parsed.instrument.knobs.push_back(std::move(k));
            parsed.instrument.initialized = true;
        };

        auto parseUiContainer = [&](const juce::XmlElement& container)
        {
            for (auto* el : container.getChildIterator())
            {
                if (el->hasTagName("image") || el->hasTagName("multiFrameImage"))
                    parseImageElement(*el);
                else if (el->hasTagName("label"))
                    parseLabelElement(*el);
                else if (el->hasTagName("labeled-knob") || el->hasTagName("control")
                         || el->hasTagName("slider") || el->hasTagName("button")
                         || el->hasTagName("menu") || el->hasTagName("xyPad")
                         || el->hasTagName("drawbars"))
                {
                    parseControlElement(*el);
                }
            }
        };

        parseUiContainer(*uiXml);

        // Render the primary/active <tab> (preferring name="main" or the first <tab>) so multi-tab
        // DS presets never stack hidden tabs on top of each other.
        const juce::XmlElement* activeTabXml = nullptr;
        for (auto* child : uiXml->getChildIterator())
        {
            if (child->hasTagName("tab"))
            {
                if (activeTabXml == nullptr || child->getStringAttribute("name").equalsIgnoreCase("main"))
                {
                    activeTabXml = child;
                    if (child->getStringAttribute("name").equalsIgnoreCase("main"))
                        break;
                }
            }
        }
        if (activeTabXml != nullptr)
            parseUiContainer(*activeTabXml);

        // ── Map DecentSampler <ui>/<tab> coordinates onto the DS canvas with unified 40px DS header band ──
        // Layout on OWMB's DS canvas (totalCanvasH = kDsCanvasHeaderPx + faceplateUiH):
        //   y = 0 .. 40                    : DS Header Bar (Instrument title + Preset < > switcher)
        //   y = 40 .. (40 + faceplateUiH)  : BOTH bgImage (0, 0) AND <tab> controls (0, 0) start at (0, 40) at exact 1:1 DS scale!
        constexpr double kDsCanvasHeaderPx = 40.0;
        constexpr double kDsBottomKeyboardPx = 80.0;

        double maxControlBottom = 0.0;
        for (const auto& r : rawKnobRects)
            maxControlBottom = std::max(maxControlBottom, r.y + r.h);

        double maxLabelBottom = 0.0;
        for (const auto& r : rawLabelRects)
            maxLabelBottom = std::max(maxLabelBottom, r.y + r.h);

        const double maxRawContentBottom = std::max(maxControlBottom, maxLabelBottom);

        double faceplateUiH = uiH;
        if (uiH >= 320.0 && (rawKnobRects.empty() || maxControlBottom <= uiH - 72.0))
        {
            faceplateUiH = std::max(140.0, uiH - kDsBottomKeyboardPx);
            if (maxRawContentBottom + kDsCanvasHeaderPx + 4.0 > faceplateUiH)
                faceplateUiH = std::min(uiH, maxRawContentBottom + kDsCanvasHeaderPx + 4.0);
        }
        else if (maxRawContentBottom + kDsCanvasHeaderPx + 4.0 > faceplateUiH)
        {
            faceplateUiH = maxRawContentBottom + kDsCanvasHeaderPx + 4.0;
        }

        // bgImage starts at y = 0 behind the 40px DS header bar, so totalCanvasH = faceplateUiH
        const double totalCanvasH = faceplateUiH;
        parsed.instrument.dsCanvasHeight = juce::roundToInt(totalCanvasH);
        parsed.instrument.dsSourceFullHeight = juce::roundToInt(uiH);

        const double controlYOffsetPx = kDsCanvasHeaderPx;

        for (size_t i = 0; i < parsed.instrument.knobs.size() && i < rawKnobRects.size(); ++i)
        {
            auto& k = parsed.instrument.knobs[i];
            const auto& r = rawKnobRects[i];
            k.hasDsCoords = true;
            k.dsX = static_cast<float>(r.x);
            k.dsY = static_cast<float>(r.y);
            const double shiftedY = r.y + controlYOffsetPx;
            k.xNorm = juce::jlimit(0.0f, 1.0f, static_cast<float>((r.x + r.w * 0.5) / uiW));
            k.yNorm = juce::jlimit(0.0f, 1.0f, static_cast<float>((shiftedY + r.h * 0.5) / totalCanvasH));
        }

        for (size_t i = 0; i < parsed.instrument.decorLabels.size() && i < rawLabelRects.size(); ++i)
        {
            auto& d = parsed.instrument.decorLabels[i];
            const auto& r = rawLabelRects[i];
            d.hasDsCoords = true;
            d.dsX = static_cast<float>(r.x);
            d.dsY = static_cast<float>(r.y);
            d.dsW = static_cast<float>(r.w);
            d.dsH = static_cast<float>(r.h);
            const double maxLblY = std::max(kDsCanvasHeaderPx, totalCanvasH - r.h);
            const double shiftedY = juce::jlimit(kDsCanvasHeaderPx, maxLblY, r.y + controlYOffsetPx);
            d.xNorm = juce::jlimit(0.0f, 1.0f, static_cast<float>(r.x / uiW));
            d.yNorm = juce::jlimit(0.0f, 1.0f, static_cast<float>(shiftedY / totalCanvasH));
            d.wNorm = juce::jlimit(0.02f, 1.0f, static_cast<float>(r.w / uiW));
            d.hNorm = juce::jlimit(0.02f, 1.0f, static_cast<float>(r.h / totalCanvasH));
        }

        for (size_t i = 0; i < parsed.instrument.decorImages.size() && i < rawImageRects.size(); ++i)
        {
            auto& d = parsed.instrument.decorImages[i];
            const auto& r = rawImageRects[i];
            d.hasDsCoords = true;
            d.dsX = static_cast<float>(r.x);
            d.dsY = static_cast<float>(r.y);
            d.dsW = static_cast<float>(r.w);
            d.dsH = static_cast<float>(r.h);
            const double shiftedY = juce::jlimit(kDsCanvasHeaderPx,
                                                 std::max(kDsCanvasHeaderPx, totalCanvasH - 8.0),
                                                 r.y + controlYOffsetPx);
            d.xNorm = juce::jlimit(0.0f, 1.0f, static_cast<float>(r.x / uiW));
            d.yNorm = juce::jlimit(0.0f, 1.0f, static_cast<float>(shiftedY / totalCanvasH));
            d.wNorm = juce::jlimit(0.01f, 1.0f, static_cast<float>(r.w / uiW));
            d.hNorm = juce::jlimit(0.01f, 1.0f, static_cast<float>(std::max(4.0, std::min(r.h, totalCanvasH - shiftedY)) / totalCanvasH));
        }
    }

    // Materialize all imported / bound DecentSampler effects into OWMB RackEffectState entries!
    if (!importedSlots.empty())
    {
        parsed.hasPresetRackEffects = true;
        parsed.samplerReverbAmount = 0.0f; // Handled directly by Studio Reverb in OWMB Effects Rack
        for (const auto& sl : importedSlots)
        {
            if (!sl.proto)
                continue;
            RackEffectState res;
            res.instanceId = sl.instanceId;
            res.effectType = static_cast<int>(sl.owmbType);
            res.enabled = !sl.proto->getBypassed();
            for (const auto& p : sl.proto->getParameterInfos())
            {
                const float val = sl.proto->getParameter(p.id);
                res.parameters.push_back(val);
                if (p.id == "mix")
                    res.wetDry = val;
            }
            if (auto convFx = std::dynamic_pointer_cast<RackConvolutionReverb>(sl.proto))
                res.irFilePath = convFx->getIrFilePath();
            parsed.presetRackEffects.push_back(std::move(res));
        }
    }

    // Restore exact OWMB metadata if this .dspreset was exported from OWMB
    if (auto* meta = root->getChildByName("owmbMetadata"))
    {
        parsed.globalAttackMs = static_cast<float>(meta->getDoubleAttribute("globalAttackMs", parsed.globalAttackMs));
        parsed.globalDecayMs = static_cast<float>(meta->getDoubleAttribute("globalDecayMs", parsed.globalDecayMs));
        parsed.globalSustainLevel = static_cast<float>(meta->getDoubleAttribute("globalSustainLevel", parsed.globalSustainLevel));
        parsed.globalReleaseMs = static_cast<float>(meta->getDoubleAttribute("globalReleaseMs", parsed.globalReleaseMs));
        parsed.samplerReverbAmount = static_cast<float>(meta->getDoubleAttribute("samplerReverbAmount", parsed.samplerReverbAmount));
        parsed.pitchTrackingEnabled = meta->getBoolAttribute("pitchTrackingEnabled", parsed.pitchTrackingEnabled);
        parsed.oneShotEnabled = meta->getBoolAttribute("oneShotEnabled", false);
        parsed.loopingEnabled = meta->getBoolAttribute("loopingEnabled", parsed.loopingEnabled);
        parsed.randomLoopPosition = meta->getBoolAttribute("randomLoopPosition", false);
        parsed.triggerOnNoteOff = meta->getBoolAttribute("triggerOnNoteOff", false);
        parsed.roundRobinMode = meta->getIntAttribute("roundRobinMode", parsed.roundRobinMode);
        parsed.midiChannel = meta->getIntAttribute("midiChannel", 0);
        parsed.outputBus = juce::jlimit(0, 7, meta->getIntAttribute("outputBus", 0));
        parsed.velocitySensitivity = static_cast<float>(meta->getDoubleAttribute("velocitySensitivity", 1.0));
        parsed.velocityCurve = static_cast<float>(meta->getDoubleAttribute("velocityCurve", 0.0));
        parsed.velocityCurveMode = meta->getIntAttribute("velocityCurveMode", 0);
        parsed.velocityMinFloor = meta->getIntAttribute("velocityMinFloor", 0);

        if (auto* instXml = meta->getChildByName("Instrument"))
        {
            const juce::String resolvedBg = parsed.instrument.backgroundImagePath;
            const auto resolvedKnobs = parsed.instrument.knobs;
            parsed.instrument = InstrumentPanelState::fromXml(*instXml);
            if (!juce::File(parsed.instrument.backgroundImagePath).existsAsFile() && resolvedBg.isNotEmpty())
                parsed.instrument.backgroundImagePath = resolvedBg;
            for (size_t i = 0; i < parsed.instrument.knobs.size() && i < resolvedKnobs.size(); ++i)
            {
                if (!juce::File(parsed.instrument.knobs[i].filmstripImagePath).existsAsFile()
                    && resolvedKnobs[i].filmstripImagePath.isNotEmpty())
                {
                    parsed.instrument.knobs[i].filmstripImagePath = resolvedKnobs[i].filmstripImagePath;
                }
            }

            // Ensure any pre-offset OWMB metadata knobs in the top DS overlay bar zone also respect the top-bar Y offset on load
            for (auto& k : parsed.instrument.knobs)
            {
                if (k.yNorm < 0.18f)
                    k.yNorm = juce::jlimit(0.20f, 0.92f, k.yNorm + 0.14f);
            }
        }
    }

    if (parsed.zones.empty())
    {
        outError = "No playable <sample> zones found in DecentSampler preset.";
        return false;
    }

    // Attach all sibling/bundled .dspreset variations from the same .zip / .dslibrary / Presets folder
    const auto siblingPresets = discoverBundlePresets(file);
    if (siblingPresets.size() > 1)
    {
        parsed.instrument.bundledPresetPaths.clear();
        parsed.instrument.activeBundledPresetIndex = 0;
        for (int i = 0; i < siblingPresets.size(); ++i)
        {
            parsed.instrument.bundledPresetPaths.add(siblingPresets[i].getFullPathName());
            if (siblingPresets[i] == file)
                parsed.instrument.activeBundledPresetIndex = i;
        }
    }

    outState = std::move(parsed);
    return true;
}

} // namespace openwav
