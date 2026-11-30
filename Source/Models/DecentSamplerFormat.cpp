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
                            juce::String& outError)
{
    samplesDir.createDirectory();
    outAssets.clear();
    outRelBgImage.clear();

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
    const juce::String& relativeBgImagePath)
{
    auto root = std::make_unique<juce::XmlElement>("DecentSampler");
    root->setAttribute("minVersion", "1.0.0");

    const juce::String displayTitle = presetTitle.trim().isNotEmpty()
        ? presetTitle.trim()
        : (state.instrument.instrumentName.trim().isNotEmpty() ? state.instrument.instrumentName.trim() : "OWMB Instrument");

    // ── 1. <ui> Panel, Custom/Studio Knobs, & Mapped Keyboard Colors ──
    auto* ui = root->createNewChildElement("ui");
    ui->setAttribute("width", 812);
    ui->setAttribute("height", 375);
    ui->setAttribute("bgColor", "FF12151C");
    ui->setAttribute("layoutMode", "relative");
    if (relativeBgImagePath.isNotEmpty())
        ui->setAttribute("bgImage", relativeBgImagePath);

    auto* tab = ui->createNewChildElement("tab");
    tab->setAttribute("name", "main");

    // Instrument Title Label
    {
        auto* lbl = tab->createNewChildElement("label");
        lbl->setAttribute("x", 28);
        lbl->setAttribute("y", 18);
        lbl->setAttribute("width", 520);
        lbl->setAttribute("height", 30);
        lbl->setAttribute("text", displayTitle);
        lbl->setAttribute("textSize", 20);
        lbl->setAttribute("textColor", "FF00D4FF");
        lbl->setAttribute("hAlign", "left");
    }
    {
        auto* sub = tab->createNewChildElement("label");
        sub->setAttribute("x", 28);
        sub->setAttribute("y", 44);
        sub->setAttribute("width", 520);
        sub->setAttribute("height", 18);
        sub->setAttribute("text", "Exported from OWMB Sample Mapper");
        sub->setAttribute("textSize", 12);
        sub->setAttribute("textColor", "AA9BA3B0");
        sub->setAttribute("hAlign", "left");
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

    for (size_t ki = 0; ki < knobsToExport.size(); ++ki)
    {
        const auto& k = knobsToExport[ki];
        const int sizePx = juce::jlimit(48, 136, k.sizePx);
        const int xPx = juce::jlimit(14, 812 - sizePx - 14, juce::roundToInt(k.xNorm * 812.0f) - sizePx / 2);
        const int yPx = juce::jlimit(58, 265 - sizePx, 58 + juce::roundToInt(k.yNorm * 195.0f) - sizePx / 2);
        const juce::String cleanHex = k.colourHex.trim().replace("#", "");
        const juce::String hex = (cleanHex.length() == 8)
            ? cleanHex
            : (cleanHex.length() >= 6 ? ("FF" + cleanHex.getLastCharacters(6)) : juce::String("FF00D4FF"));

        const double kNorm = juce::jlimit(0.0, 1.0, static_cast<double>(k.value));

        auto* knob = tab->createNewChildElement("labeled-knob");
        knob->setAttribute("x", xPx);
        knob->setAttribute("y", yPx);
        knob->setAttribute("width", sizePx);
        knob->setAttribute("height", sizePx + 22);
        knob->setAttribute("textSize", 13);
        knob->setAttribute("textColor", "FFE4E8F0");
        knob->setAttribute("trackForegroundColor", hex);
        knob->setAttribute("trackBackgroundColor", "FF2A303C");
        knob->setAttribute("label", k.label);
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
    if (!stageAssetsToDirectory(state, samplesDir, samplesSubName, artworkDir, artworkSubName,
                                audioEngine, resolved, relBgImage, outError))
    {
        return false;
    }

    auto xml = buildPresetXml(state, resolved, dspresetFile.getFileNameWithoutExtension(), relBgImage);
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
    if (!stageAssetsToDirectory(state, samplesDir, "Samples", artworkDir, "Artwork",
                                audioEngine, resolved, relBgImage, outError))
    {
        tempRoot.deleteRecursively();
        return false;
    }

    juce::File dspresetFile = libRoot.getChildFile(libName + ".dspreset");
    auto presetXml = buildPresetXml(state, resolved, libName, relBgImage);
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
        extractDir.createDirectory();

        juce::ZipFile zip(file);
        if (zip.getNumEntries() == 0)
        {
            outError = ".dslibrary archive is empty or invalid.";
            return false;
        }
        for (int i = 0; i < zip.getNumEntries(); ++i)
            zip.uncompressEntry(i, extractDir, true);

        juce::Array<juce::File> presets;
        extractDir.findChildFiles(presets, juce::File::findFiles, true, "*.dspreset");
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

            juce::File resolvedFile = baseDir.getChildFile(relPath);
            if (!resolvedFile.existsAsFile())
            {
                const juce::String fn = juce::File(relPath).getFileName();
                if (baseDir.getChildFile("Samples").getChildFile(fn).existsAsFile())
                    resolvedFile = baseDir.getChildFile("Samples").getChildFile(fn);
                else if (baseDir.getChildFile(fn).existsAsFile())
                    resolvedFile = baseDir.getChildFile(fn);
            }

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
                }
            }

            if (z.isLooping)
                parsed.loopingEnabled = true;

            parsed.zones.push_back(std::move(z));
        }
    }

    // Parse <effects> types by slot index + reverb wet level
    std::vector<juce::String> importedDsEffectTypes;
    if (auto* effectsXml = root->getChildByName("effects"))
    {
        for (auto* eff : effectsXml->getChildIterator())
        {
            if (eff->hasTagName("effect"))
            {
                const juce::String tName = eff->getStringAttribute("type").toLowerCase();
                importedDsEffectTypes.push_back(tName);
                if (tName == "reverb")
                    parsed.samplerReverbAmount = static_cast<float>(juce::jlimit(0.0, 1.0, eff->getDoubleAttribute("wetLevel", 0.0)));
            }
        }
    }

    // Parse <ui> background image AND placed <labeled-knob> / <control> knobs + <binding>s into OWMB's Knob Edit View!
    if (auto* uiXml = root->getChildByName("ui"))
    {
        const juce::String bgRel = uiXml->getStringAttribute("bgImage");
        if (bgRel.isNotEmpty() && baseDir.getChildFile(bgRel).existsAsFile())
            parsed.instrument.backgroundImagePath = baseDir.getChildFile(bgRel).getFullPathName();

        const double uiW = std::max(200.0, uiXml->getDoubleAttribute("width", 812.0));
        const double uiH = std::max(120.0, uiXml->getDoubleAttribute("height", 375.0));

        auto parseKnobElement = [&](const juce::XmlElement& kn) {
            InstrumentKnobState k;
            k.id = juce::Uuid().toString();
            k.label = kn.getStringAttribute("label", kn.getStringAttribute("parameterName", "Knob"));
            const int wPx = juce::jlimit(48, 150, kn.getIntAttribute("width", 84));
            const double xPx = kn.getDoubleAttribute("x", uiW * 0.5 - wPx * 0.5);
            const double yPx = kn.getDoubleAttribute("y", 96.0);

            k.sizePx = wPx;
            k.xNorm = juce::jlimit(0.06f, 0.94f, static_cast<float>((xPx + wPx * 0.5) / uiW));
            const double usableTop = 58.0;
            const double usableSpan = std::max(100.0, uiH - 120.0);
            k.yNorm = juce::jlimit(0.12f, 0.88f, static_cast<float>((yPx + wPx * 0.5 - usableTop) / usableSpan));

            const double minV = kn.getDoubleAttribute("minValue", 0.0);
            const double maxV = kn.getDoubleAttribute("maxValue", 1.0);
            const double rawV = kn.getDoubleAttribute("value", 0.5 * (minV + maxV));
            const double normV = (std::abs(maxV - minV) > 1e-6) ? ((rawV - minV) / (maxV - minV)) : 0.5;
            k.value = juce::jlimit(0.0f, 1.0f, static_cast<float>(normV));
            k.defaultValue = k.value;

            const juce::String fgHex = kn.getStringAttribute("trackForegroundColor");
            if (fgHex.isNotEmpty())
                k.colourHex = fgHex;

            for (auto* b : kn.getChildIterator())
            {
                if (!b->hasTagName("binding"))
                    continue;
                const juce::String param = b->getStringAttribute("parameter").toUpperCase();
                const int effPos = b->hasAttribute("effectIndex") ? b->getIntAttribute("effectIndex", 0) : b->getIntAttribute("position", 0);
                InstrumentMacroTarget t;

                if (param == "ENV_ATTACK")        { t.targetKind = 0; t.paramId = "attackMs";     t.displayName = "Sampler: Attack"; }
                else if (param == "ENV_DECAY")    { t.targetKind = 0; t.paramId = "decayMs";      t.displayName = "Sampler: Decay"; }
                else if (param == "ENV_SUSTAIN")  { t.targetKind = 0; t.paramId = "sustain";      t.displayName = "Sampler: Sustain"; }
                else if (param == "ENV_RELEASE")  { t.targetKind = 0; t.paramId = "releaseMs";    t.displayName = "Sampler: Release"; }
                else if (param == "AMP_VOLUME")   { t.targetKind = 0; t.paramId = "masterGain";   t.displayName = "Sampler: Master Volume"; }
                else if (param == "GLOBAL_TUNING"){ t.targetKind = 0; t.paramId = "globalTuning"; t.displayName = "Sampler: Global Tune"; }
                else if (param.contains("FILTER"))
                {
                    t.targetKind = 1;
                    t.effectType = static_cast<int>(PerformanceEffectType::Filter);
                    t.paramId = param.contains("RES") ? "resonance" : "cutoff";
                    t.displayName = param.contains("RES") ? "Multi-Mode Filter: Resonance" : "Multi-Mode Filter: Cutoff";
                }
                else if (param.contains("REVERB"))
                {
                    if (param.contains("ROOM") || param.contains("SIZE"))
                    {
                        t.targetKind = 1;
                        t.effectType = static_cast<int>(PerformanceEffectType::Reverb);
                        t.paramId = "size";
                        t.displayName = "Studio Reverb: Room Size";
                    }
                    else if (param.contains("DAMP"))
                    {
                        t.targetKind = 1;
                        t.effectType = static_cast<int>(PerformanceEffectType::Reverb);
                        t.paramId = "damping";
                        t.displayName = "Studio Reverb: Damping";
                    }
                    else
                    {
                        t.targetKind = 0;
                        t.paramId = "samplerReverb";
                        t.displayName = "Sampler: Reverb";
                    }
                }
                else if (param.contains("DELAY"))
                {
                    t.targetKind = 1;
                    t.effectType = static_cast<int>(PerformanceEffectType::Delay);
                    t.paramId = param.contains("TIME") ? "time" : (param.contains("FEED") ? "feedback" : "mix");
                    t.displayName = "Stereo Delay: " + juce::String(param.contains("TIME") ? "Time" : (param.contains("FEED") ? "Feedback" : "Mix"));
                }
                else if (param.contains("CHORUS") || (param == "FX_MOD_MIX" && effPos >= 0 && effPos < static_cast<int>(importedDsEffectTypes.size()) && importedDsEffectTypes[static_cast<size_t>(effPos)] == "chorus"))
                {
                    t.targetKind = 1;
                    t.effectType = static_cast<int>(PerformanceEffectType::Chorus);
                    t.paramId = param.contains("RATE") ? "rate" : (param.contains("DEPTH") ? "depth" : "mix");
                    t.displayName = "Stereo Chorus: " + juce::String(param.contains("RATE") ? "Rate" : (param.contains("DEPTH") ? "Depth" : "Mix"));
                }
                else if (param.contains("PHASER") || (param == "FX_MOD_MIX" && effPos >= 0 && effPos < static_cast<int>(importedDsEffectTypes.size()) && importedDsEffectTypes[static_cast<size_t>(effPos)] == "phaser"))
                {
                    t.targetKind = 1;
                    t.effectType = static_cast<int>(PerformanceEffectType::Phaser);
                    t.paramId = param.contains("RATE") ? "rate" : (param.contains("DEPTH") ? "depth" : "mix");
                    t.displayName = "Analog Phaser: " + juce::String(param.contains("RATE") ? "Rate" : (param.contains("DEPTH") ? "Depth" : "Mix"));
                }
                else if (param.contains("SHAPER") || param.contains("DRIVE"))
                {
                    t.targetKind = 1;
                    t.effectType = static_cast<int>(PerformanceEffectType::Distortion);
                    t.paramId = "drive";
                    t.displayName = "Analog Saturation: Drive";
                }
                else
                {
                    continue;
                }
                k.targets.push_back(std::move(t));
            }
            parsed.instrument.knobs.push_back(std::move(k));
            parsed.instrument.initialized = true;
        };

        for (auto* child : uiXml->getChildIterator())
        {
            if (child->hasTagName("labeled-knob") || (child->hasTagName("control") && child->getStringAttribute("style").containsIgnoreCase("rotary")))
            {
                parseKnobElement(*child);
            }
            else if (child->hasTagName("tab"))
            {
                for (auto* tc : child->getChildIterator())
                {
                    if (tc->hasTagName("labeled-knob") || (tc->hasTagName("control") && tc->getStringAttribute("style").containsIgnoreCase("rotary")))
                        parseKnobElement(*tc);
                }
            }
        }
    }

    // Restore exact OWMB metadata if present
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
            parsed.instrument = InstrumentPanelState::fromXml(*instXml);
            if (!juce::File(parsed.instrument.backgroundImagePath).existsAsFile() && resolvedBg.isNotEmpty())
                parsed.instrument.backgroundImagePath = resolvedBg;
        }
    }

    if (parsed.zones.empty())
    {
        outError = "No playable <sample> zones found in DecentSampler preset.";
        return false;
    }

    outState = std::move(parsed);
    return true;
}

} // namespace openwav
