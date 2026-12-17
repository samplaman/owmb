#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
 #include <juce_graphics/juce_graphics.h>
#endif
#include "MediaItem.h"
#include <array>
#include <vector>
#include <algorithm>

namespace openwav
{

struct EditComponentState
{
    juce::String filePath;
    double sampleStartRatio { 0.0 };
    double sampleEndRatio { 1.0 };
    double loopInRatio { 0.0 };
    double loopOutRatio { 1.0 };
    bool loopMarkersSet { false };
    double fadeInMs { 0.0 };
    double fadeOutMs { 0.0 };
    int fadeInCurveType { 0 };
    int fadeOutCurveType { 0 };
    double crossfadeMs { 0.0 };
    double zoomLevel { 1.0 };
    double scrollOffset { 0.0 };
    bool snapToZeroCrossing { false };
    bool isSpectralView { false };
    bool hasSpectralBoxSelection { false };
    double spectralTimeStart { 0.0 };
    double spectralTimeEnd { 1.0 };
    float spectralFreqLow { 20.0f };
    float spectralFreqHigh { 20000.0f };
    int spectralSelectionShape { 0 };

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("filePath", filePath);
        obj->setProperty("sampleStartRatio", sampleStartRatio);
        obj->setProperty("sampleEndRatio", sampleEndRatio);
        obj->setProperty("loopInRatio", loopInRatio);
        obj->setProperty("loopOutRatio", loopOutRatio);
        obj->setProperty("loopMarkersSet", loopMarkersSet);
        obj->setProperty("fadeInMs", fadeInMs);
        obj->setProperty("fadeOutMs", fadeOutMs);
        obj->setProperty("fadeInCurveType", fadeInCurveType);
        obj->setProperty("fadeOutCurveType", fadeOutCurveType);
        obj->setProperty("crossfadeMs", crossfadeMs);
        obj->setProperty("zoomLevel", zoomLevel);
        obj->setProperty("scrollOffset", scrollOffset);
        obj->setProperty("snapToZeroCrossing", snapToZeroCrossing);
        obj->setProperty("isSpectralView", isSpectralView);
        obj->setProperty("hasSpectralBoxSelection", hasSpectralBoxSelection);
        obj->setProperty("spectralTimeStart", spectralTimeStart);
        obj->setProperty("spectralTimeEnd", spectralTimeEnd);
        obj->setProperty("spectralFreqLow", spectralFreqLow);
        obj->setProperty("spectralFreqHigh", spectralFreqHigh);
        obj->setProperty("spectralSelectionShape", spectralSelectionShape);
        return juce::var(obj);
    }

    static EditComponentState fromVar(const juce::var& v)
    {
        EditComponentState s;
        if (!v.isObject()) return s;
        auto* obj = v.getDynamicObject();
        if (!obj) return s;

        s.filePath = obj->getProperty("filePath").toString();
        if (obj->hasProperty("sampleStartRatio")) s.sampleStartRatio = static_cast<double>(obj->getProperty("sampleStartRatio"));
        if (obj->hasProperty("sampleEndRatio")) s.sampleEndRatio = static_cast<double>(obj->getProperty("sampleEndRatio"));
        if (obj->hasProperty("loopInRatio")) s.loopInRatio = static_cast<double>(obj->getProperty("loopInRatio"));
        if (obj->hasProperty("loopOutRatio")) s.loopOutRatio = static_cast<double>(obj->getProperty("loopOutRatio"));
        if (obj->hasProperty("loopMarkersSet")) s.loopMarkersSet = static_cast<bool>(obj->getProperty("loopMarkersSet"));
        if (obj->hasProperty("fadeInMs")) s.fadeInMs = static_cast<double>(obj->getProperty("fadeInMs"));
        if (obj->hasProperty("fadeOutMs")) s.fadeOutMs = static_cast<double>(obj->getProperty("fadeOutMs"));
        if (obj->hasProperty("fadeInCurveType")) s.fadeInCurveType = static_cast<int>(obj->getProperty("fadeInCurveType"));
        if (obj->hasProperty("fadeOutCurveType")) s.fadeOutCurveType = static_cast<int>(obj->getProperty("fadeOutCurveType"));
        if (obj->hasProperty("crossfadeMs")) s.crossfadeMs = static_cast<double>(obj->getProperty("crossfadeMs"));
        if (obj->hasProperty("zoomLevel")) s.zoomLevel = static_cast<double>(obj->getProperty("zoomLevel"));
        if (obj->hasProperty("scrollOffset")) s.scrollOffset = static_cast<double>(obj->getProperty("scrollOffset"));
        if (obj->hasProperty("snapToZeroCrossing")) s.snapToZeroCrossing = static_cast<bool>(obj->getProperty("snapToZeroCrossing"));
        if (obj->hasProperty("isSpectralView")) s.isSpectralView = static_cast<bool>(obj->getProperty("isSpectralView"));
        if (obj->hasProperty("hasSpectralBoxSelection")) s.hasSpectralBoxSelection = static_cast<bool>(obj->getProperty("hasSpectralBoxSelection"));
        if (obj->hasProperty("spectralTimeStart")) s.spectralTimeStart = static_cast<double>(obj->getProperty("spectralTimeStart"));
        if (obj->hasProperty("spectralTimeEnd")) s.spectralTimeEnd = static_cast<double>(obj->getProperty("spectralTimeEnd"));
        if (obj->hasProperty("spectralFreqLow")) s.spectralFreqLow = static_cast<float>(obj->getProperty("spectralFreqLow"));
        if (obj->hasProperty("spectralFreqHigh")) s.spectralFreqHigh = static_cast<float>(obj->getProperty("spectralFreqHigh"));
        if (obj->hasProperty("spectralSelectionShape")) s.spectralSelectionShape = static_cast<int>(obj->getProperty("spectralSelectionShape"));
        return s;
    }
};

struct SampleMapZoneState
{
    juce::String filePath;
    juce::String sampleName;
    int rootNote { 60 };
    int keyLow { 48 };
    int keyHigh { 72 };
    int velLow { 0 };
    int velHigh { 127 };
    int roundRobinIndex { 1 };
    float fineTuneCents { 0.0f };
    float gainDb { 0.0f };
    float attackMs { 5.0f };
    float decayMs { 100.0f };
    float sustainLevel { 1.0f };
    float releaseMs { 200.0f };
    float velocitySensitivity { -1.0f };
    double sampleStartRatio { 0.0 };
    double sampleEndRatio { 1.0 };
    double loopInRatio { 0.0 };
    double loopOutRatio { 1.0 };
    double loopCrossfadeMs { 0.0 };
    double fadeInMs { 0.0 };
    double fadeOutMs { 0.0 };
    int fadeInCurveType { 0 };
    int fadeOutCurveType { 0 };
    bool loopMarkersSet { false };
    bool isLooping { false };
    bool isReleaseTrigger { false };
    int outputBus { 0 }; // 0 = Out 1-2 (Main), 1 = Out 3-4, ..., 7 = Out 15-16

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("filePath", filePath);
        obj->setProperty("sampleName", sampleName);
        obj->setProperty("rootNote", rootNote);
        obj->setProperty("keyLow", keyLow);
        obj->setProperty("keyHigh", keyHigh);
        obj->setProperty("velLow", velLow);
        obj->setProperty("velHigh", velHigh);
        obj->setProperty("roundRobinIndex", roundRobinIndex);
        obj->setProperty("fineTuneCents", fineTuneCents);
        obj->setProperty("gainDb", gainDb);
        obj->setProperty("attackMs", attackMs);
        obj->setProperty("decayMs", decayMs);
        obj->setProperty("sustainLevel", sustainLevel);
        obj->setProperty("releaseMs", releaseMs);
        obj->setProperty("velocitySensitivity", velocitySensitivity);
        obj->setProperty("sampleStartRatio", sampleStartRatio);
        obj->setProperty("sampleEndRatio", sampleEndRatio);
        obj->setProperty("loopInRatio", loopInRatio);
        obj->setProperty("loopOutRatio", loopOutRatio);
        obj->setProperty("loopCrossfadeMs", loopCrossfadeMs);
        obj->setProperty("fadeInMs", fadeInMs);
        obj->setProperty("fadeOutMs", fadeOutMs);
        obj->setProperty("fadeInCurveType", fadeInCurveType);
        obj->setProperty("fadeOutCurveType", fadeOutCurveType);
        obj->setProperty("loopMarkersSet", loopMarkersSet);
        obj->setProperty("isLooping", isLooping);
        obj->setProperty("isReleaseTrigger", isReleaseTrigger);
        obj->setProperty("outputBus", outputBus);
        return juce::var(obj);
    }

    static SampleMapZoneState fromVar(const juce::var& v)
    {
        SampleMapZoneState z;
        if (!v.isObject()) return z;
        auto* obj = v.getDynamicObject();
        if (!obj) return z;
        z.filePath = obj->getProperty("filePath").toString();
        z.sampleName = obj->getProperty("sampleName").toString();
        z.rootNote = static_cast<int>(obj->getProperty("rootNote"));
        z.keyLow = static_cast<int>(obj->getProperty("keyLow"));
        z.keyHigh = static_cast<int>(obj->getProperty("keyHigh"));
        z.velLow = static_cast<int>(obj->getProperty("velLow"));
        z.velHigh = static_cast<int>(obj->getProperty("velHigh"));
        if (obj->hasProperty("roundRobinIndex"))
            z.roundRobinIndex = static_cast<int>(obj->getProperty("roundRobinIndex"));
        else
            z.roundRobinIndex = 1;
        z.fineTuneCents = static_cast<float>(obj->getProperty("fineTuneCents"));
        z.gainDb = static_cast<float>(obj->getProperty("gainDb"));
        z.attackMs = static_cast<float>(obj->getProperty("attackMs"));
        z.decayMs = static_cast<float>(obj->getProperty("decayMs"));
        z.sustainLevel = static_cast<float>(obj->getProperty("sustainLevel"));
        z.releaseMs = static_cast<float>(obj->getProperty("releaseMs"));
        if (obj->hasProperty("velocitySensitivity"))
            z.velocitySensitivity = static_cast<float>(obj->getProperty("velocitySensitivity"));
        else
            z.velocitySensitivity = -1.0f;
        if (obj->hasProperty("sampleStartRatio")) z.sampleStartRatio = static_cast<double>(obj->getProperty("sampleStartRatio"));
        if (obj->hasProperty("sampleEndRatio")) z.sampleEndRatio = static_cast<double>(obj->getProperty("sampleEndRatio"));
        if (obj->hasProperty("loopInRatio")) z.loopInRatio = static_cast<double>(obj->getProperty("loopInRatio"));
        if (obj->hasProperty("loopOutRatio")) z.loopOutRatio = static_cast<double>(obj->getProperty("loopOutRatio"));
        if (obj->hasProperty("loopCrossfadeMs")) z.loopCrossfadeMs = static_cast<double>(obj->getProperty("loopCrossfadeMs"));
        if (obj->hasProperty("fadeInMs")) z.fadeInMs = static_cast<double>(obj->getProperty("fadeInMs"));
        if (obj->hasProperty("fadeOutMs")) z.fadeOutMs = static_cast<double>(obj->getProperty("fadeOutMs"));
        if (obj->hasProperty("fadeInCurveType")) z.fadeInCurveType = static_cast<int>(obj->getProperty("fadeInCurveType"));
        if (obj->hasProperty("fadeOutCurveType")) z.fadeOutCurveType = static_cast<int>(obj->getProperty("fadeOutCurveType"));
        if (obj->hasProperty("loopMarkersSet")) z.loopMarkersSet = static_cast<bool>(obj->getProperty("loopMarkersSet"));
        if (obj->hasProperty("isLooping")) z.isLooping = static_cast<bool>(obj->getProperty("isLooping"));
        if (obj->hasProperty("isReleaseTrigger")) z.isReleaseTrigger = static_cast<bool>(obj->getProperty("isReleaseTrigger"));
        if (obj->hasProperty("outputBus")) z.outputBus = juce::jlimit(0, 7, static_cast<int>(obj->getProperty("outputBus")));
        return z;
    }

    std::unique_ptr<juce::XmlElement> toXml() const
    {
        auto xml = std::make_unique<juce::XmlElement>("Zone");
        xml->setAttribute("filePath", filePath);
        xml->setAttribute("sampleName", sampleName);
        xml->setAttribute("rootNote", rootNote);
        xml->setAttribute("keyLow", keyLow);
        xml->setAttribute("keyHigh", keyHigh);
        xml->setAttribute("velLow", velLow);
        xml->setAttribute("velHigh", velHigh);
        xml->setAttribute("roundRobinIndex", roundRobinIndex);
        xml->setAttribute("fineTuneCents", static_cast<double>(fineTuneCents));
        xml->setAttribute("gainDb", static_cast<double>(gainDb));
        xml->setAttribute("attackMs", static_cast<double>(attackMs));
        xml->setAttribute("decayMs", static_cast<double>(decayMs));
        xml->setAttribute("sustainLevel", static_cast<double>(sustainLevel));
        xml->setAttribute("releaseMs", static_cast<double>(releaseMs));
        xml->setAttribute("velocitySensitivity", static_cast<double>(velocitySensitivity));
        xml->setAttribute("sampleStartRatio", sampleStartRatio);
        xml->setAttribute("sampleEndRatio", sampleEndRatio);
        xml->setAttribute("loopInRatio", loopInRatio);
        xml->setAttribute("loopOutRatio", loopOutRatio);
        xml->setAttribute("loopCrossfadeMs", loopCrossfadeMs);
        xml->setAttribute("fadeInMs", fadeInMs);
        xml->setAttribute("fadeOutMs", fadeOutMs);
        xml->setAttribute("fadeInCurveType", fadeInCurveType);
        xml->setAttribute("fadeOutCurveType", fadeOutCurveType);
        xml->setAttribute("loopMarkersSet", loopMarkersSet ? 1 : 0);
        xml->setAttribute("isLooping", isLooping ? 1 : 0);
        xml->setAttribute("isReleaseTrigger", isReleaseTrigger ? 1 : 0);
        xml->setAttribute("outputBus", outputBus);
        return xml;
    }

    static SampleMapZoneState fromXml(const juce::XmlElement& xml, const juce::File& baseDir = {})
    {
        SampleMapZoneState z;
        z.filePath = xml.getStringAttribute("filePath");
        juce::String relPath = xml.getStringAttribute("relativePath");
        juce::String sampleName = xml.getStringAttribute("sampleName");

        if (baseDir.exists())
        {
            if (relPath.isNotEmpty() && baseDir.getChildFile(relPath).existsAsFile())
            {
                z.filePath = baseDir.getChildFile(relPath).getFullPathName();
            }
            else if (z.filePath.isNotEmpty() && baseDir.getChildFile(z.filePath).existsAsFile())
            {
                z.filePath = baseDir.getChildFile(z.filePath).getFullPathName();
            }
            else if (z.filePath.isNotEmpty() && baseDir.getChildFile("Samples").getChildFile(juce::File(z.filePath).getFileName()).existsAsFile())
            {
                z.filePath = baseDir.getChildFile("Samples").getChildFile(juce::File(z.filePath).getFileName()).getFullPathName();
            }
            else if (z.filePath.isNotEmpty() && baseDir.getChildFile(juce::File(z.filePath).getFileName()).existsAsFile())
            {
                z.filePath = baseDir.getChildFile(juce::File(z.filePath).getFileName()).getFullPathName();
            }
            else if (sampleName.isNotEmpty() && baseDir.getChildFile("Samples").getChildFile(sampleName).existsAsFile())
            {
                z.filePath = baseDir.getChildFile("Samples").getChildFile(sampleName).getFullPathName();
            }
            else if (sampleName.isNotEmpty() && baseDir.getChildFile(sampleName).existsAsFile())
            {
                z.filePath = baseDir.getChildFile(sampleName).getFullPathName();
            }
        }

        z.sampleName = sampleName.isNotEmpty() ? sampleName : juce::File(z.filePath).getFileName();
        z.rootNote = xml.getIntAttribute("rootNote", 60);
        z.keyLow = xml.getIntAttribute("keyLow", 48);
        z.keyHigh = xml.getIntAttribute("keyHigh", 72);
        z.velLow = xml.getIntAttribute("velLow", 0);
        z.velHigh = xml.getIntAttribute("velHigh", 127);
        z.roundRobinIndex = xml.getIntAttribute("roundRobinIndex", 1);
        z.fineTuneCents = static_cast<float>(xml.getDoubleAttribute("fineTuneCents", 0.0));
        z.gainDb = static_cast<float>(xml.getDoubleAttribute("gainDb", 0.0));
        z.attackMs = static_cast<float>(xml.getDoubleAttribute("attackMs", 5.0));
        z.decayMs = static_cast<float>(xml.getDoubleAttribute("decayMs", 100.0));
        z.sustainLevel = static_cast<float>(xml.getDoubleAttribute("sustainLevel", 1.0));
        z.releaseMs = static_cast<float>(xml.getDoubleAttribute("releaseMs", 200.0));
        z.velocitySensitivity = static_cast<float>(xml.getDoubleAttribute("velocitySensitivity", -1.0));
        z.sampleStartRatio = xml.getDoubleAttribute("sampleStartRatio", 0.0);
        z.sampleEndRatio = xml.getDoubleAttribute("sampleEndRatio", 1.0);
        z.loopInRatio = xml.getDoubleAttribute("loopInRatio", 0.0);
        z.loopOutRatio = xml.getDoubleAttribute("loopOutRatio", 1.0);
        z.loopCrossfadeMs = xml.getDoubleAttribute("loopCrossfadeMs", 0.0);
        z.fadeInMs = xml.getDoubleAttribute("fadeInMs", 0.0);
        z.fadeOutMs = xml.getDoubleAttribute("fadeOutMs", 0.0);
        z.fadeInCurveType = xml.getIntAttribute("fadeInCurveType", 0);
        z.fadeOutCurveType = xml.getIntAttribute("fadeOutCurveType", 0);
        z.loopMarkersSet = xml.getIntAttribute("loopMarkersSet", 0) != 0;
        z.isLooping = xml.getIntAttribute("isLooping", 0) != 0;
        z.isReleaseTrigger = xml.getIntAttribute("isReleaseTrigger", 0) != 0;
        z.outputBus = juce::jlimit(0, 7, xml.getIntAttribute("outputBus", 0));
        return z;
    }
};

struct InstrumentMacroTarget
{
    int targetKind { 1 }; // 0 = SamplerParam, 1 = RackEffectParam
    juce::String paramId;
    juce::String effectId;
    int effectType { 0 };
    juce::String displayName;
    float minRange { 0.0f };
    float maxRange { 1.0f };
    bool inverted { false };

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("targetKind", targetKind);
        obj->setProperty("paramId", paramId);
        obj->setProperty("effectId", effectId);
        obj->setProperty("effectType", effectType);
        obj->setProperty("displayName", displayName);
        obj->setProperty("minRange", minRange);
        obj->setProperty("maxRange", maxRange);
        obj->setProperty("inverted", inverted);
        return juce::var(obj);
    }

    static InstrumentMacroTarget fromVar(const juce::var& v)
    {
        InstrumentMacroTarget t;
        if (!v.isObject()) return t;
        auto* obj = v.getDynamicObject();
        if (!obj) return t;

        if (obj->hasProperty("targetKind")) t.targetKind = static_cast<int>(obj->getProperty("targetKind"));
        t.paramId = obj->getProperty("paramId").toString();
        t.effectId = obj->getProperty("effectId").toString();
        if (obj->hasProperty("effectType")) t.effectType = static_cast<int>(obj->getProperty("effectType"));
        t.displayName = obj->getProperty("displayName").toString();
        if (obj->hasProperty("minRange")) t.minRange = static_cast<float>(obj->getProperty("minRange"));
        if (obj->hasProperty("maxRange")) t.maxRange = static_cast<float>(obj->getProperty("maxRange"));
        if (obj->hasProperty("inverted")) t.inverted = static_cast<bool>(obj->getProperty("inverted"));
        return t;
    }

    std::unique_ptr<juce::XmlElement> toXml() const
    {
        auto xml = std::make_unique<juce::XmlElement>("MacroTarget");
        xml->setAttribute("targetKind", targetKind);
        xml->setAttribute("paramId", paramId);
        xml->setAttribute("effectId", effectId);
        xml->setAttribute("effectType", effectType);
        xml->setAttribute("displayName", displayName);
        xml->setAttribute("minRange", static_cast<double>(minRange));
        xml->setAttribute("maxRange", static_cast<double>(maxRange));
        xml->setAttribute("inverted", inverted ? 1 : 0);
        return xml;
    }

    static InstrumentMacroTarget fromXml(const juce::XmlElement& xml)
    {
        InstrumentMacroTarget t;
        t.targetKind = xml.getIntAttribute("targetKind", 1);
        t.paramId = xml.getStringAttribute("paramId");
        t.effectId = xml.getStringAttribute("effectId");
        t.effectType = xml.getIntAttribute("effectType", 0);
        t.displayName = xml.getStringAttribute("displayName");
        t.minRange = static_cast<float>(xml.getDoubleAttribute("minRange", 0.0));
        t.maxRange = static_cast<float>(xml.getDoubleAttribute("maxRange", 1.0));
        t.inverted = xml.getBoolAttribute("inverted", false);
        return t;
    }
};

struct RackEffectState
{
    juce::String instanceId;
    int effectType { 0 };
    bool enabled { true };
    float wetDry { 0.5f };
    std::vector<float> parameters;
    juce::String scriptCode;
    juce::String lfoTargetEffectId;
    juce::String lfoTargetParamId;
    juce::String lfoTargetLabel;
    float lfoTargetMin { 0.0f };
    float lfoTargetMax { 1.0f };
    bool lfoTargetIsInt { false };
    juce::String irFilePath;

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        if (instanceId.isNotEmpty())
            obj->setProperty("instanceId", instanceId);
        obj->setProperty("effectType", effectType);
        obj->setProperty("enabled", enabled);
        obj->setProperty("wetDry", wetDry);
        juce::Array<juce::var> pArray;
        for (float p : parameters)
            pArray.add(static_cast<double>(p));
        obj->setProperty("parameters", pArray);
        if (scriptCode.isNotEmpty())
            obj->setProperty("scriptCode", scriptCode);
        if (lfoTargetEffectId.isNotEmpty())
        {
            obj->setProperty("lfoTargetEffectId", lfoTargetEffectId);
            obj->setProperty("lfoTargetParamId", lfoTargetParamId);
            obj->setProperty("lfoTargetLabel", lfoTargetLabel);
            obj->setProperty("lfoTargetMin", lfoTargetMin);
            obj->setProperty("lfoTargetMax", lfoTargetMax);
            obj->setProperty("lfoTargetIsInt", lfoTargetIsInt);
        }
        if (irFilePath.isNotEmpty())
            obj->setProperty("irFilePath", irFilePath);
        return juce::var(obj);
    }

    static RackEffectState fromVar(const juce::var& v)
    {
        RackEffectState s;
        if (!v.isObject()) return s;
        auto* obj = v.getDynamicObject();
        if (!obj) return s;
        if (obj->hasProperty("instanceId")) s.instanceId = obj->getProperty("instanceId").toString();
        if (obj->hasProperty("effectType")) s.effectType = static_cast<int>(obj->getProperty("effectType"));
        if (obj->hasProperty("enabled")) s.enabled = static_cast<bool>(obj->getProperty("enabled"));
        if (obj->hasProperty("wetDry")) s.wetDry = static_cast<float>(static_cast<double>(obj->getProperty("wetDry")));
        if (obj->hasProperty("parameters") && obj->getProperty("parameters").isArray())
        {
            for (const auto& val : *obj->getProperty("parameters").getArray())
                s.parameters.push_back(static_cast<float>(static_cast<double>(val)));
        }
        if (obj->hasProperty("scriptCode"))
            s.scriptCode = obj->getProperty("scriptCode").toString();
        if (obj->hasProperty("lfoTargetEffectId")) s.lfoTargetEffectId = obj->getProperty("lfoTargetEffectId").toString();
        if (obj->hasProperty("lfoTargetParamId")) s.lfoTargetParamId = obj->getProperty("lfoTargetParamId").toString();
        if (obj->hasProperty("lfoTargetLabel")) s.lfoTargetLabel = obj->getProperty("lfoTargetLabel").toString();
        if (obj->hasProperty("lfoTargetMin")) s.lfoTargetMin = static_cast<float>(static_cast<double>(obj->getProperty("lfoTargetMin")));
        if (obj->hasProperty("lfoTargetMax")) s.lfoTargetMax = static_cast<float>(static_cast<double>(obj->getProperty("lfoTargetMax")));
        if (obj->hasProperty("lfoTargetIsInt")) s.lfoTargetIsInt = static_cast<bool>(obj->getProperty("lfoTargetIsInt"));
        if (obj->hasProperty("irFilePath")) s.irFilePath = obj->getProperty("irFilePath").toString();
        return s;
    }

    std::unique_ptr<juce::XmlElement> toXml() const
    {
        auto xml = std::make_unique<juce::XmlElement>("PresetRackEffect");
        if (instanceId.isNotEmpty())
            xml->setAttribute("instanceId", instanceId);
        xml->setAttribute("effectType", effectType);
        xml->setAttribute("enabled", enabled ? 1 : 0);
        xml->setAttribute("wetDry", static_cast<double>(wetDry));
        juce::StringArray paramStrs;
        for (float p : parameters)
            paramStrs.add(juce::String(p, 6));
        xml->setAttribute("parameters", paramStrs.joinIntoString(","));
        if (scriptCode.isNotEmpty())
            xml->setAttribute("scriptCode", scriptCode);
        if (lfoTargetEffectId.isNotEmpty())
        {
            xml->setAttribute("lfoTargetEffectId", lfoTargetEffectId);
            xml->setAttribute("lfoTargetParamId", lfoTargetParamId);
            xml->setAttribute("lfoTargetLabel", lfoTargetLabel);
            xml->setAttribute("lfoTargetMin", static_cast<double>(lfoTargetMin));
            xml->setAttribute("lfoTargetMax", static_cast<double>(lfoTargetMax));
            xml->setAttribute("lfoTargetIsInt", lfoTargetIsInt ? 1 : 0);
        }
        if (irFilePath.isNotEmpty())
            xml->setAttribute("irFilePath", irFilePath);
        return xml;
    }

    static RackEffectState fromXml(const juce::XmlElement& xml)
    {
        RackEffectState s;
        s.instanceId = xml.getStringAttribute("instanceId");
        s.effectType = xml.getIntAttribute("effectType", 0);
        s.enabled = xml.getBoolAttribute("enabled", true);
        s.wetDry = static_cast<float>(xml.getDoubleAttribute("wetDry", 0.5));
        juce::StringArray paramStrs;
        paramStrs.addTokens(xml.getStringAttribute("parameters"), ",", "");
        paramStrs.removeEmptyStrings();
        for (const auto& ps : paramStrs)
            s.parameters.push_back(ps.getFloatValue());
        s.scriptCode = xml.getStringAttribute("scriptCode");
        s.lfoTargetEffectId = xml.getStringAttribute("lfoTargetEffectId");
        s.lfoTargetParamId = xml.getStringAttribute("lfoTargetParamId");
        s.lfoTargetLabel = xml.getStringAttribute("lfoTargetLabel");
        s.lfoTargetMin = static_cast<float>(xml.getDoubleAttribute("lfoTargetMin", 0.0));
        s.lfoTargetMax = static_cast<float>(xml.getDoubleAttribute("lfoTargetMax", 1.0));
        s.lfoTargetIsInt = xml.getBoolAttribute("lfoTargetIsInt", false);
        s.irFilePath = xml.getStringAttribute("irFilePath");
        return s;
    }
};

struct InstrumentDecorLabelState
{
    juce::String text;
    float xNorm { 0.0f };
    float yNorm { 0.0f };
    float wNorm { 0.3f };
    float hNorm { 0.08f };
    float fontSize { 14.0f };
    juce::String colourHex { "FFE4E8F0" };
    int hAlign { 0 }; // 0 = left, 1 = center, 2 = right
    int vAlign { 1 }; // 0 = top, 1 = center, 2 = bottom
    bool hasDsCoords { false };
    float dsX { 0.0f };
    float dsY { 0.0f };
    float dsW { 0.0f };
    float dsH { 0.0f };

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("text", text);
        obj->setProperty("xNorm", xNorm);
        obj->setProperty("yNorm", yNorm);
        obj->setProperty("wNorm", wNorm);
        obj->setProperty("hNorm", hNorm);
        obj->setProperty("fontSize", fontSize);
        obj->setProperty("colourHex", colourHex);
        obj->setProperty("hAlign", hAlign);
        obj->setProperty("vAlign", vAlign);
        obj->setProperty("hasDsCoords", hasDsCoords);
        obj->setProperty("dsX", dsX);
        obj->setProperty("dsY", dsY);
        obj->setProperty("dsW", dsW);
        obj->setProperty("dsH", dsH);
        return juce::var(obj);
    }

    static InstrumentDecorLabelState fromVar(const juce::var& v)
    {
        InstrumentDecorLabelState d;
        if (!v.isObject()) return d;
        auto* o = v.getDynamicObject();
        if (!o) return d;
        d.text = o->getProperty("text").toString();
        if (o->hasProperty("xNorm")) d.xNorm = static_cast<float>(o->getProperty("xNorm"));
        if (o->hasProperty("yNorm")) d.yNorm = static_cast<float>(o->getProperty("yNorm"));
        if (o->hasProperty("wNorm")) d.wNorm = static_cast<float>(o->getProperty("wNorm"));
        if (o->hasProperty("hNorm")) d.hNorm = static_cast<float>(o->getProperty("hNorm"));
        if (o->hasProperty("fontSize")) d.fontSize = static_cast<float>(o->getProperty("fontSize"));
        if (o->hasProperty("colourHex")) d.colourHex = o->getProperty("colourHex").toString();
        if (o->hasProperty("hAlign")) d.hAlign = static_cast<int>(o->getProperty("hAlign"));
        if (o->hasProperty("vAlign")) d.vAlign = static_cast<int>(o->getProperty("vAlign"));
        if (o->hasProperty("hasDsCoords")) d.hasDsCoords = static_cast<bool>(o->getProperty("hasDsCoords"));
        if (o->hasProperty("dsX")) d.dsX = static_cast<float>(o->getProperty("dsX"));
        if (o->hasProperty("dsY")) d.dsY = static_cast<float>(o->getProperty("dsY"));
        if (o->hasProperty("dsW")) d.dsW = static_cast<float>(o->getProperty("dsW"));
        if (o->hasProperty("dsH")) d.dsH = static_cast<float>(o->getProperty("dsH"));
        return d;
    }

    std::unique_ptr<juce::XmlElement> toXml() const
    {
        auto xml = std::make_unique<juce::XmlElement>("DecorLabel");
        xml->setAttribute("text", text);
        xml->setAttribute("xNorm", static_cast<double>(xNorm));
        xml->setAttribute("yNorm", static_cast<double>(yNorm));
        xml->setAttribute("wNorm", static_cast<double>(wNorm));
        xml->setAttribute("hNorm", static_cast<double>(hNorm));
        xml->setAttribute("fontSize", static_cast<double>(fontSize));
        xml->setAttribute("colourHex", colourHex);
        xml->setAttribute("hAlign", hAlign);
        xml->setAttribute("vAlign", vAlign);
        if (hasDsCoords)
        {
            xml->setAttribute("hasDsCoords", 1);
            xml->setAttribute("dsX", static_cast<double>(dsX));
            xml->setAttribute("dsY", static_cast<double>(dsY));
            xml->setAttribute("dsW", static_cast<double>(dsW));
            xml->setAttribute("dsH", static_cast<double>(dsH));
        }
        return xml;
    }

    static InstrumentDecorLabelState fromXml(const juce::XmlElement& xml)
    {
        InstrumentDecorLabelState d;
        d.text = xml.getStringAttribute("text");
        d.xNorm = static_cast<float>(xml.getDoubleAttribute("xNorm", 0.0));
        d.yNorm = static_cast<float>(xml.getDoubleAttribute("yNorm", 0.0));
        d.wNorm = static_cast<float>(xml.getDoubleAttribute("wNorm", 0.3));
        d.hNorm = static_cast<float>(xml.getDoubleAttribute("hNorm", 0.08));
        d.fontSize = static_cast<float>(xml.getDoubleAttribute("fontSize", 14.0));
        d.colourHex = xml.getStringAttribute("colourHex", "FFE4E8F0");
        d.hAlign = xml.getIntAttribute("hAlign", 0);
        d.vAlign = xml.getIntAttribute("vAlign", 1);
        d.hasDsCoords = xml.getBoolAttribute("hasDsCoords", false);
        d.dsX = static_cast<float>(xml.getDoubleAttribute("dsX", 0.0));
        d.dsY = static_cast<float>(xml.getDoubleAttribute("dsY", 0.0));
        d.dsW = static_cast<float>(xml.getDoubleAttribute("dsW", 0.0));
        d.dsH = static_cast<float>(xml.getDoubleAttribute("dsH", 0.0));
        return d;
    }
};

struct InstrumentDecorImageState
{
    juce::String imagePath;
    float xNorm { 0.0f };
    float yNorm { 0.0f };
    float wNorm { 0.2f };
    float hNorm { 0.2f };
    bool maintainAspect { true };
    bool hasDsCoords { false };
    float dsX { 0.0f };
    float dsY { 0.0f };
    float dsW { 0.0f };
    float dsH { 0.0f };

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("imagePath", imagePath);
        obj->setProperty("xNorm", xNorm);
        obj->setProperty("yNorm", yNorm);
        obj->setProperty("wNorm", wNorm);
        obj->setProperty("hNorm", hNorm);
        obj->setProperty("maintainAspect", maintainAspect);
        obj->setProperty("hasDsCoords", hasDsCoords);
        obj->setProperty("dsX", dsX);
        obj->setProperty("dsY", dsY);
        obj->setProperty("dsW", dsW);
        obj->setProperty("dsH", dsH);
        return juce::var(obj);
    }

    static InstrumentDecorImageState fromVar(const juce::var& v)
    {
        InstrumentDecorImageState d;
        if (!v.isObject()) return d;
        auto* o = v.getDynamicObject();
        if (!o) return d;
        d.imagePath = o->getProperty("imagePath").toString();
        if (o->hasProperty("xNorm")) d.xNorm = static_cast<float>(o->getProperty("xNorm"));
        if (o->hasProperty("yNorm")) d.yNorm = static_cast<float>(o->getProperty("yNorm"));
        if (o->hasProperty("wNorm")) d.wNorm = static_cast<float>(o->getProperty("wNorm"));
        if (o->hasProperty("hNorm")) d.hNorm = static_cast<float>(o->getProperty("hNorm"));
        if (o->hasProperty("maintainAspect")) d.maintainAspect = static_cast<bool>(o->getProperty("maintainAspect"));
        if (o->hasProperty("hasDsCoords")) d.hasDsCoords = static_cast<bool>(o->getProperty("hasDsCoords"));
        if (o->hasProperty("dsX")) d.dsX = static_cast<float>(o->getProperty("dsX"));
        if (o->hasProperty("dsY")) d.dsY = static_cast<float>(o->getProperty("dsY"));
        if (o->hasProperty("dsW")) d.dsW = static_cast<float>(o->getProperty("dsW"));
        if (o->hasProperty("dsH")) d.dsH = static_cast<float>(o->getProperty("dsH"));
        return d;
    }

    std::unique_ptr<juce::XmlElement> toXml() const
    {
        auto xml = std::make_unique<juce::XmlElement>("DecorImage");
        xml->setAttribute("imagePath", imagePath);
        xml->setAttribute("xNorm", static_cast<double>(xNorm));
        xml->setAttribute("yNorm", static_cast<double>(yNorm));
        xml->setAttribute("wNorm", static_cast<double>(wNorm));
        xml->setAttribute("hNorm", static_cast<double>(hNorm));
        xml->setAttribute("maintainAspect", maintainAspect ? 1 : 0);
        if (hasDsCoords)
        {
            xml->setAttribute("hasDsCoords", 1);
            xml->setAttribute("dsX", static_cast<double>(dsX));
            xml->setAttribute("dsY", static_cast<double>(dsY));
            xml->setAttribute("dsW", static_cast<double>(dsW));
            xml->setAttribute("dsH", static_cast<double>(dsH));
        }
        return xml;
    }

    static InstrumentDecorImageState fromXml(const juce::XmlElement& xml)
    {
        InstrumentDecorImageState d;
        d.imagePath = xml.getStringAttribute("imagePath");
        d.xNorm = static_cast<float>(xml.getDoubleAttribute("xNorm", 0.0));
        d.yNorm = static_cast<float>(xml.getDoubleAttribute("yNorm", 0.0));
        d.wNorm = static_cast<float>(xml.getDoubleAttribute("wNorm", 0.2));
        d.hNorm = static_cast<float>(xml.getDoubleAttribute("hNorm", 0.2));
        d.maintainAspect = xml.getBoolAttribute("maintainAspect", true);
        d.hasDsCoords = xml.getBoolAttribute("hasDsCoords", false);
        d.dsX = static_cast<float>(xml.getDoubleAttribute("dsX", 0.0));
        d.dsY = static_cast<float>(xml.getDoubleAttribute("dsY", 0.0));
        d.dsW = static_cast<float>(xml.getDoubleAttribute("dsW", 0.0));
        d.dsH = static_cast<float>(xml.getDoubleAttribute("dsH", 0.0));
        return d;
    }
};

struct InstrumentKnobState
{
    juce::String id;
    juce::String label { "Macro" };
    float value { 0.5f };
    float defaultValue { 0.5f };
    float xNorm { 0.5f };
    float yNorm { 0.5f };
    int sizePx { 84 };
    int widthPx { 0 };       // Optional explicit control width (0 = use sizePx)
    int heightPx { 0 };      // Optional explicit control height (0 = auto)
    bool hasDsCoords { false };
    float dsX { 0.0f };
    float dsY { 0.0f };
    bool showLabel { true };
    float textSize { 12.0f };
    int style { 0 };         // 0 = Modern Arc, 1 = Vintage Bakelite, 2 = Studio Minimal, 3 = Neon Ring, 4 = Custom Filmstrip
    int controlType { 0 };   // 0 = Rotary, 1 = Filmstrip, 2 = LinearVertical, 3 = LinearHorizontal, 4 = ToggleButton, 5 = Menu, 6 = XYPad, 7 = Drawbars
    juce::String colourHex { "FF00D4FF" };
    juce::String trackBgColourHex { "FF2A303C" };
    juce::String textColourHex { "FFE4E8F0" };
    juce::String filmstripImagePath;
    int filmstripNumFrames { 0 };      // 0 = auto-detect from aspect ratio
    bool filmstripHorizontal { false }; // false = vertical strip (DS default), true = horizontal strip
    juce::StringArray optionNames;      // For <menu><option name="..."/> or multi-state <button>
    juce::StringArray optionIrPaths;    // Resolved .wav/.aif/.flac IR paths per <menu><option>
    juce::String irTargetEffectId;      // Target ConvolutionReverb instanceId for IR switching
    float secondaryValue { 0.5f };      // For <xyPad> Y axis
    std::vector<InstrumentMacroTarget> targets;

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("id", id);
        obj->setProperty("label", label);
        obj->setProperty("value", value);
        obj->setProperty("defaultValue", defaultValue);
        obj->setProperty("xNorm", xNorm);
        obj->setProperty("yNorm", yNorm);
        obj->setProperty("sizePx", sizePx);
        obj->setProperty("widthPx", widthPx);
        obj->setProperty("heightPx", heightPx);
        obj->setProperty("hasDsCoords", hasDsCoords);
        obj->setProperty("dsX", dsX);
        obj->setProperty("dsY", dsY);
        obj->setProperty("showLabel", showLabel);
        obj->setProperty("textSize", textSize);
        obj->setProperty("style", style);
        obj->setProperty("controlType", controlType);
        obj->setProperty("colourHex", colourHex);
        obj->setProperty("trackBgColourHex", trackBgColourHex);
        obj->setProperty("textColourHex", textColourHex);
        if (filmstripImagePath.isNotEmpty())
            obj->setProperty("filmstripImagePath", filmstripImagePath);
        obj->setProperty("filmstripNumFrames", filmstripNumFrames);
        obj->setProperty("filmstripHorizontal", filmstripHorizontal);
        obj->setProperty("secondaryValue", secondaryValue);
        if (!optionNames.isEmpty())
        {
            juce::Array<juce::var> optArr;
            for (const auto& on : optionNames)
                optArr.add(on);
            obj->setProperty("optionNames", optArr);
        }
        if (!optionIrPaths.isEmpty())
        {
            juce::Array<juce::var> irArr;
            for (const auto& ip : optionIrPaths)
                irArr.add(ip);
            obj->setProperty("optionIrPaths", irArr);
        }
        if (irTargetEffectId.isNotEmpty())
            obj->setProperty("irTargetEffectId", irTargetEffectId);
        juce::Array<juce::var> targetArr;
        for (const auto& t : targets)
            targetArr.add(t.toVar());
        obj->setProperty("targets", targetArr);
        return juce::var(obj);
    }

    static InstrumentKnobState fromVar(const juce::var& v)
    {
        InstrumentKnobState k;
        if (!v.isObject()) return k;
        auto* obj = v.getDynamicObject();
        if (!obj) return k;

        k.id = obj->getProperty("id").toString();
        if (obj->hasProperty("label")) k.label = obj->getProperty("label").toString();
        if (obj->hasProperty("value")) k.value = static_cast<float>(obj->getProperty("value"));
        if (obj->hasProperty("defaultValue")) k.defaultValue = static_cast<float>(obj->getProperty("defaultValue"));
        if (obj->hasProperty("xNorm")) k.xNorm = static_cast<float>(obj->getProperty("xNorm"));
        if (obj->hasProperty("yNorm")) k.yNorm = static_cast<float>(obj->getProperty("yNorm"));
        if (obj->hasProperty("sizePx")) k.sizePx = static_cast<int>(obj->getProperty("sizePx"));
        if (obj->hasProperty("widthPx")) k.widthPx = static_cast<int>(obj->getProperty("widthPx"));
        if (obj->hasProperty("heightPx")) k.heightPx = static_cast<int>(obj->getProperty("heightPx"));
        if (obj->hasProperty("hasDsCoords")) k.hasDsCoords = static_cast<bool>(obj->getProperty("hasDsCoords"));
        if (obj->hasProperty("dsX")) k.dsX = static_cast<float>(obj->getProperty("dsX"));
        if (obj->hasProperty("dsY")) k.dsY = static_cast<float>(obj->getProperty("dsY"));
        if (obj->hasProperty("showLabel")) k.showLabel = static_cast<bool>(obj->getProperty("showLabel"));
        if (obj->hasProperty("textSize")) k.textSize = static_cast<float>(obj->getProperty("textSize"));
        if (obj->hasProperty("style")) k.style = static_cast<int>(obj->getProperty("style"));
        if (obj->hasProperty("controlType")) k.controlType = static_cast<int>(obj->getProperty("controlType"));
        if (obj->hasProperty("colourHex")) k.colourHex = obj->getProperty("colourHex").toString();
        if (obj->hasProperty("trackBgColourHex")) k.trackBgColourHex = obj->getProperty("trackBgColourHex").toString();
        if (obj->hasProperty("textColourHex")) k.textColourHex = obj->getProperty("textColourHex").toString();
        if (obj->hasProperty("filmstripImagePath")) k.filmstripImagePath = obj->getProperty("filmstripImagePath").toString();
        if (obj->hasProperty("filmstripNumFrames")) k.filmstripNumFrames = static_cast<int>(obj->getProperty("filmstripNumFrames"));
        if (obj->hasProperty("filmstripHorizontal")) k.filmstripHorizontal = static_cast<bool>(obj->getProperty("filmstripHorizontal"));
        if (obj->hasProperty("secondaryValue")) k.secondaryValue = static_cast<float>(obj->getProperty("secondaryValue"));
        if (obj->hasProperty("optionNames") && obj->getProperty("optionNames").isArray())
        {
            for (const auto& ov : *obj->getProperty("optionNames").getArray())
                k.optionNames.add(ov.toString());
        }
        if (obj->hasProperty("optionIrPaths") && obj->getProperty("optionIrPaths").isArray())
        {
            for (const auto& iv : *obj->getProperty("optionIrPaths").getArray())
                k.optionIrPaths.add(iv.toString());
        }
        if (obj->hasProperty("irTargetEffectId"))
            k.irTargetEffectId = obj->getProperty("irTargetEffectId").toString();
        if (obj->hasProperty("targets") && obj->getProperty("targets").isArray())
        {
            for (const auto& tv : *obj->getProperty("targets").getArray())
                k.targets.push_back(InstrumentMacroTarget::fromVar(tv));
        }
        return k;
    }

    std::unique_ptr<juce::XmlElement> toXml() const
    {
        auto xml = std::make_unique<juce::XmlElement>("Knob");
        xml->setAttribute("id", id);
        xml->setAttribute("label", label);
        xml->setAttribute("value", static_cast<double>(value));
        xml->setAttribute("defaultValue", static_cast<double>(defaultValue));
        xml->setAttribute("xNorm", static_cast<double>(xNorm));
        xml->setAttribute("yNorm", static_cast<double>(yNorm));
        xml->setAttribute("sizePx", sizePx);
        xml->setAttribute("widthPx", widthPx);
        xml->setAttribute("heightPx", heightPx);
        if (hasDsCoords)
        {
            xml->setAttribute("hasDsCoords", 1);
            xml->setAttribute("dsX", static_cast<double>(dsX));
            xml->setAttribute("dsY", static_cast<double>(dsY));
        }
        xml->setAttribute("showLabel", showLabel ? 1 : 0);
        xml->setAttribute("textSize", static_cast<double>(textSize));
        xml->setAttribute("style", style);
        xml->setAttribute("controlType", controlType);
        xml->setAttribute("colourHex", colourHex);
        xml->setAttribute("trackBgColourHex", trackBgColourHex);
        xml->setAttribute("textColourHex", textColourHex);
        if (filmstripImagePath.isNotEmpty())
            xml->setAttribute("filmstripImagePath", filmstripImagePath);
        xml->setAttribute("filmstripNumFrames", filmstripNumFrames);
        xml->setAttribute("filmstripHorizontal", filmstripHorizontal ? 1 : 0);
        xml->setAttribute("secondaryValue", static_cast<double>(secondaryValue));
        if (!optionNames.isEmpty())
            xml->setAttribute("optionNames", optionNames.joinIntoString("|"));
        if (!optionIrPaths.isEmpty())
            xml->setAttribute("optionIrPaths", optionIrPaths.joinIntoString("|"));
        if (irTargetEffectId.isNotEmpty())
            xml->setAttribute("irTargetEffectId", irTargetEffectId);
        for (const auto& t : targets)
            xml->addChildElement(t.toXml().release());
        return xml;
    }

    static InstrumentKnobState fromXml(const juce::XmlElement& xml)
    {
        InstrumentKnobState k;
        k.id = xml.getStringAttribute("id");
        k.label = xml.getStringAttribute("label", "Macro");
        k.value = static_cast<float>(xml.getDoubleAttribute("value", 0.5));
        k.defaultValue = static_cast<float>(xml.getDoubleAttribute("defaultValue", 0.5));
        k.xNorm = static_cast<float>(xml.getDoubleAttribute("xNorm", 0.5));
        k.yNorm = static_cast<float>(xml.getDoubleAttribute("yNorm", 0.5));
        k.sizePx = xml.getIntAttribute("sizePx", 84);
        k.widthPx = xml.getIntAttribute("widthPx", 0);
        k.heightPx = xml.getIntAttribute("heightPx", 0);
        k.hasDsCoords = xml.getBoolAttribute("hasDsCoords", false);
        k.dsX = static_cast<float>(xml.getDoubleAttribute("dsX", 0.0));
        k.dsY = static_cast<float>(xml.getDoubleAttribute("dsY", 0.0));
        k.showLabel = xml.getBoolAttribute("showLabel", true);
        k.textSize = static_cast<float>(xml.getDoubleAttribute("textSize", 12.0));
        k.style = xml.getIntAttribute("style", 0);
        k.controlType = xml.getIntAttribute("controlType", 0);
        k.colourHex = xml.getStringAttribute("colourHex", "FF00D4FF");
        k.trackBgColourHex = xml.getStringAttribute("trackBgColourHex", "FF2A303C");
        k.textColourHex = xml.getStringAttribute("textColourHex", "FFE4E8F0");
        k.filmstripImagePath = xml.getStringAttribute("filmstripImagePath");
        k.filmstripNumFrames = xml.getIntAttribute("filmstripNumFrames", 0);
        k.filmstripHorizontal = xml.getBoolAttribute("filmstripHorizontal", false);
        k.secondaryValue = static_cast<float>(xml.getDoubleAttribute("secondaryValue", 0.5));
        if (xml.hasAttribute("optionNames"))
            k.optionNames.addTokens(xml.getStringAttribute("optionNames"), "|", "");
        if (xml.hasAttribute("optionIrPaths"))
            k.optionIrPaths.addTokens(xml.getStringAttribute("optionIrPaths"), "|", "");
        k.irTargetEffectId = xml.getStringAttribute("irTargetEffectId");
        for (auto* child : xml.getChildIterator())
        {
            if (child->hasTagName("MacroTarget"))
                k.targets.push_back(InstrumentMacroTarget::fromXml(*child));
        }
        return k;
    }
};

struct InstrumentPanelState
{
    juce::String instrumentName { "Custom Instrument" };
    juce::String backgroundImagePath;
    juce::String bgColourHex { "FF12151C" };
    float backgroundDim { 0.35f };
    int backgroundFitMode { 0 }; // 0 = Cover, 1 = Contain, 2 = Stretch
    int dsCanvasWidth { 0 };
    int dsCanvasHeight { 0 };
    int dsSourceFullHeight { 0 }; // Full <ui height="..."> before cropping DS bottom keyboard strip
    juce::String dsBgMode { "top_left" };
    bool initialized { false };
    juce::StringArray bundledPresetPaths;
    int activeBundledPresetIndex { 0 };
    std::vector<InstrumentKnobState> knobs;
    std::vector<InstrumentDecorLabelState> decorLabels;
    std::vector<InstrumentDecorImageState> decorImages;

    static std::vector<InstrumentKnobState> createDefaultStarterKnobs()
    {
        auto makeKnob = [](const juce::String& lbl, float x, float y, const juce::String& hex,
                           int kind, int fxType, const juce::String& paramId, const juce::String& disp,
                           float defVal, float minR = 0.0f, float maxR = 1.0f) {
            InstrumentKnobState k;
            k.id = juce::Uuid().toString();
            k.label = lbl;
            k.xNorm = x;
            k.yNorm = y;
            k.sizePx = 86;
            k.style = 0;
            k.colourHex = hex;
            k.value = defVal;
            k.defaultValue = defVal;
            InstrumentMacroTarget t;
            t.targetKind = kind;
            t.effectType = fxType;
            t.paramId = paramId;
            t.displayName = disp;
            t.minRange = minR;
            t.maxRange = maxR;
            k.targets.push_back(t);
            return k;
        };

        return {
            makeKnob("Attack",  0.18f, 0.58f, "FF00D4FF", 0, 0, "attackMs",      "Sampler: Attack",  0.02f, 0.0f, 0.60f),
            makeKnob("Release", 0.39f, 0.58f, "FF2EE59D", 0, 0, "releaseMs",     "Sampler: Release", 0.12f, 0.0f, 0.80f),
            makeKnob("Tone",    0.61f, 0.58f, "FFFFB800", 1, 2, "cutoff",        "Multi-Mode Filter: Cutoff", 0.85f, 0.05f, 1.0f),
            makeKnob("Reverb",  0.82f, 0.58f, "FFA855F7", 1, 0, "mix",           "Studio Reverb: Mix", 0.25f, 0.0f, 1.0f)
        };
    }

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("instrumentName", instrumentName);
        obj->setProperty("backgroundImagePath", backgroundImagePath);
        obj->setProperty("bgColourHex", bgColourHex);
        obj->setProperty("backgroundDim", backgroundDim);
        obj->setProperty("backgroundFitMode", backgroundFitMode);
        obj->setProperty("dsCanvasWidth", dsCanvasWidth);
        obj->setProperty("dsCanvasHeight", dsCanvasHeight);
        obj->setProperty("dsSourceFullHeight", dsSourceFullHeight);
        obj->setProperty("dsBgMode", dsBgMode);
        obj->setProperty("initialized", true);
        obj->setProperty("activeBundledPresetIndex", activeBundledPresetIndex);
        if (!bundledPresetPaths.isEmpty())
        {
            juce::Array<juce::var> presetArr;
            for (const auto& p : bundledPresetPaths)
                presetArr.add(p);
            obj->setProperty("bundledPresetPaths", presetArr);
        }
        juce::Array<juce::var> knobArr;
        for (const auto& k : knobs)
            knobArr.add(k.toVar());
        obj->setProperty("knobs", knobArr);

        juce::Array<juce::var> lblArr;
        for (const auto& l : decorLabels)
            lblArr.add(l.toVar());
        obj->setProperty("decorLabels", lblArr);

        juce::Array<juce::var> imgArr;
        for (const auto& im : decorImages)
            imgArr.add(im.toVar());
        obj->setProperty("decorImages", imgArr);
        return juce::var(obj);
    }

    static InstrumentPanelState fromVar(const juce::var& v)
    {
        InstrumentPanelState inst;
        if (!v.isObject()) return inst;
        auto* obj = v.getDynamicObject();
        if (!obj) return inst;

        if (obj->hasProperty("instrumentName")) inst.instrumentName = obj->getProperty("instrumentName").toString();
        inst.backgroundImagePath = obj->getProperty("backgroundImagePath").toString();
        if (obj->hasProperty("bgColourHex")) inst.bgColourHex = obj->getProperty("bgColourHex").toString();
        if (obj->hasProperty("backgroundDim")) inst.backgroundDim = static_cast<float>(obj->getProperty("backgroundDim"));
        if (obj->hasProperty("backgroundFitMode")) inst.backgroundFitMode = static_cast<int>(obj->getProperty("backgroundFitMode"));
        if (obj->hasProperty("dsCanvasWidth")) inst.dsCanvasWidth = static_cast<int>(obj->getProperty("dsCanvasWidth"));
        if (obj->hasProperty("dsCanvasHeight")) inst.dsCanvasHeight = static_cast<int>(obj->getProperty("dsCanvasHeight"));
        if (obj->hasProperty("dsSourceFullHeight")) inst.dsSourceFullHeight = static_cast<int>(obj->getProperty("dsSourceFullHeight"));
        if (obj->hasProperty("dsBgMode")) inst.dsBgMode = obj->getProperty("dsBgMode").toString();
        if (obj->hasProperty("initialized")) inst.initialized = static_cast<bool>(obj->getProperty("initialized"));
        if (obj->hasProperty("activeBundledPresetIndex")) inst.activeBundledPresetIndex = static_cast<int>(obj->getProperty("activeBundledPresetIndex"));
        if (obj->hasProperty("bundledPresetPaths") && obj->getProperty("bundledPresetPaths").isArray())
        {
            for (const auto& pv : *obj->getProperty("bundledPresetPaths").getArray())
            {
                auto s = pv.toString();
                if (s.isNotEmpty())
                    inst.bundledPresetPaths.add(s);
            }
        }
        if (obj->hasProperty("knobs") && obj->getProperty("knobs").isArray())
        {
            inst.initialized = true;
            for (const auto& kv : *obj->getProperty("knobs").getArray())
                inst.knobs.push_back(InstrumentKnobState::fromVar(kv));
        }
        if (obj->hasProperty("decorLabels") && obj->getProperty("decorLabels").isArray())
        {
            for (const auto& lv : *obj->getProperty("decorLabels").getArray())
                inst.decorLabels.push_back(InstrumentDecorLabelState::fromVar(lv));
        }
        if (obj->hasProperty("decorImages") && obj->getProperty("decorImages").isArray())
        {
            for (const auto& iv : *obj->getProperty("decorImages").getArray())
                inst.decorImages.push_back(InstrumentDecorImageState::fromVar(iv));
        }
        return inst;
    }

    std::unique_ptr<juce::XmlElement> toXml() const
    {
        auto xml = std::make_unique<juce::XmlElement>("Instrument");
        xml->setAttribute("instrumentName", instrumentName);
        xml->setAttribute("backgroundImagePath", backgroundImagePath);
        xml->setAttribute("bgColourHex", bgColourHex);
        xml->setAttribute("backgroundDim", static_cast<double>(backgroundDim));
        xml->setAttribute("backgroundFitMode", backgroundFitMode);
        xml->setAttribute("dsCanvasWidth", dsCanvasWidth);
        xml->setAttribute("dsCanvasHeight", dsCanvasHeight);
        xml->setAttribute("dsSourceFullHeight", dsSourceFullHeight);
        xml->setAttribute("dsBgMode", dsBgMode);
        xml->setAttribute("activeBundledPresetIndex", activeBundledPresetIndex);
        xml->setAttribute("initialized", 1);
        for (const auto& bp : bundledPresetPaths)
        {
            auto* pe = xml->createNewChildElement("BundledPreset");
            pe->setAttribute("path", bp);
        }
        for (const auto& k : knobs)
            xml->addChildElement(k.toXml().release());
        for (const auto& l : decorLabels)
            xml->addChildElement(l.toXml().release());
        for (const auto& im : decorImages)
            xml->addChildElement(im.toXml().release());
        return xml;
    }

    static InstrumentPanelState fromXml(const juce::XmlElement& xml)
    {
        InstrumentPanelState inst;
        inst.instrumentName = xml.getStringAttribute("instrumentName", "Custom Instrument");
        inst.backgroundImagePath = xml.getStringAttribute("backgroundImagePath");
        inst.bgColourHex = xml.getStringAttribute("bgColourHex", "FF12151C");
        inst.backgroundDim = static_cast<float>(xml.getDoubleAttribute("backgroundDim", 0.35));
        inst.backgroundFitMode = xml.getIntAttribute("backgroundFitMode", 0);
        inst.dsCanvasWidth = xml.getIntAttribute("dsCanvasWidth", 0);
        inst.dsCanvasHeight = xml.getIntAttribute("dsCanvasHeight", 0);
        inst.dsSourceFullHeight = xml.getIntAttribute("dsSourceFullHeight", 0);
        inst.dsBgMode = xml.getStringAttribute("dsBgMode", "top_left");
        inst.activeBundledPresetIndex = xml.getIntAttribute("activeBundledPresetIndex", 0);
        inst.initialized = true;
        for (auto* child : xml.getChildIterator())
        {
            if (child->hasTagName("Knob"))
                inst.knobs.push_back(InstrumentKnobState::fromXml(*child));
            else if (child->hasTagName("DecorLabel"))
                inst.decorLabels.push_back(InstrumentDecorLabelState::fromXml(*child));
            else if (child->hasTagName("DecorImage"))
                inst.decorImages.push_back(InstrumentDecorImageState::fromXml(*child));
            else if (child->hasTagName("BundledPreset"))
            {
                auto bp = child->getStringAttribute("path");
                if (bp.isNotEmpty())
                    inst.bundledPresetPaths.add(bp);
            }
        }
        return inst;
    }
};

struct SampleMapState
{
    std::vector<SampleMapZoneState> zones;
    float globalAttackMs { 5.0f };
    float globalDecayMs { 100.0f };
    float globalSustainLevel { 1.0f };
    float globalReleaseMs { 200.0f };
    float samplerReverbAmount { 0.0f };
    bool pitchTrackingEnabled { true };
    bool oneShotEnabled { false };
    bool loopingEnabled { false };
    bool randomLoopPosition { false };
    bool triggerOnNoteOff { false };
    bool useLoopPoints { false };
    int roundRobinMode { 0 }; // 0 = Cycle, 1 = Random, 2 = Off
    int midiChannel { 0 };    // 0 = Omni (All Channels)
    int outputBus { 0 };      // Per-instrument output track: 0 = Out 1-2 (Main) .. 7 = Out 15-16
    float velocitySensitivity { 1.0f }; // 0.0 (flat/fixed) to 1.0 (full dynamic range)
    float velocityCurve { 0.0f };       // -1.0 (Hard/Log) to +1.0 (Soft/Exp), 0 = Linear
    int velocityCurveMode { 0 };        // 0 = Linear, 1 = Soft/Exp, 2 = Hard/Log, 3 = S-Curve, 4 = Fixed
    int velocityMinFloor { 0 };         // 0 to 127
    InstrumentPanelState instrument;
    bool hasPresetRackEffects { false };
    std::vector<RackEffectState> presetRackEffects;

    float computeVelocityResponse(float inVelocity, float zoneSensitivity = -1.0f) const
    {
        if (inVelocity <= 0.0001f) return 0.0f;

        float v = juce::jlimit(0.0f, 1.0f, inVelocity);
        float sens = (zoneSensitivity >= 0.0f) ? zoneSensitivity : velocitySensitivity;
        sens = juce::jlimit(0.0f, 1.0f, sens);

        float curved = v;
        if (velocityCurveMode == 4) // Fixed / Flat
        {
            curved = 1.0f;
        }
        else if (velocityCurveMode == 3) // S-Curve
        {
            curved = v * v * (3.0f - 2.0f * v);
            if (std::abs(velocityCurve) > 0.01f)
            {
                float c = juce::jlimit(-1.0f, 1.0f, velocityCurve);
                if (c > 0.0f)
                    curved = std::pow(curved, 1.0f + 2.5f * c);
                else
                    curved = std::pow(curved, 1.0f / (1.0f - 2.5f * c));
            }
        }
        else
        {
            float c = juce::jlimit(-1.0f, 1.0f, velocityCurve);
            if (velocityCurveMode == 1 && c <= 0.0f) c = 0.5f;       // Soft preset default
            else if (velocityCurveMode == 2 && c >= 0.0f) c = -0.5f; // Hard preset default

            if (c > 0.001f)
            {
                float gamma = 1.0f + 2.5f * c;
                curved = std::pow(v, gamma);
            }
            else if (c < -0.001f)
            {
                float gamma = 1.0f / (1.0f - 2.5f * c);
                curved = std::pow(v, gamma);
            }
            else
            {
                curved = v;
            }
        }

        // Blend according to sensitivity: 0 = constant 1.0 (flat), 1 = full dynamic response
        float out = (1.0f - sens) + sens * curved;

        // Apply min floor
        if (velocityMinFloor > 0)
        {
            float floorNorm = juce::jlimit(0.0f, 1.0f, static_cast<float>(velocityMinFloor) / 127.0f);
            out = floorNorm + (1.0f - floorNorm) * out;
        }

        return juce::jlimit(0.0f, 1.0f, out);
    }

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        juce::Array<juce::var> zoneArray;
        for (const auto& z : zones)
            zoneArray.add(z.toVar());
        obj->setProperty("zones", zoneArray);
        obj->setProperty("globalAttackMs", globalAttackMs);
        obj->setProperty("globalDecayMs", globalDecayMs);
        obj->setProperty("globalSustainLevel", globalSustainLevel);
        obj->setProperty("globalReleaseMs", globalReleaseMs);
        obj->setProperty("samplerReverbAmount", samplerReverbAmount);
        obj->setProperty("pitchTrackingEnabled", pitchTrackingEnabled);
        obj->setProperty("oneShotEnabled", oneShotEnabled);
        obj->setProperty("loopingEnabled", loopingEnabled);
        obj->setProperty("randomLoopPosition", randomLoopPosition);
        obj->setProperty("triggerOnNoteOff", triggerOnNoteOff);
        obj->setProperty("useLoopPoints", useLoopPoints);
        obj->setProperty("roundRobinMode", roundRobinMode);
        obj->setProperty("midiChannel", midiChannel);
        obj->setProperty("outputBus", outputBus);
        obj->setProperty("velocitySensitivity", velocitySensitivity);
        obj->setProperty("velocityCurve", velocityCurve);
        obj->setProperty("velocityCurveMode", velocityCurveMode);
        obj->setProperty("velocityMinFloor", velocityMinFloor);
        obj->setProperty("instrument", instrument.toVar());
        obj->setProperty("hasPresetRackEffects", hasPresetRackEffects);
        if (!presetRackEffects.empty())
        {
            juce::Array<juce::var> fxArr;
            for (const auto& fx : presetRackEffects)
                fxArr.add(fx.toVar());
            obj->setProperty("presetRackEffects", fxArr);
        }
        return juce::var(obj);
    }

    static SampleMapState fromVar(const juce::var& v)
    {
        SampleMapState s;
        if (!v.isObject()) return s;
        auto* obj = v.getDynamicObject();
        if (!obj) return s;

        if (obj->hasProperty("zones") && obj->getProperty("zones").isArray())
        {
            for (const auto& zv : *obj->getProperty("zones").getArray())
                s.zones.push_back(SampleMapZoneState::fromVar(zv));
        }
        if (obj->hasProperty("globalAttackMs")) s.globalAttackMs = static_cast<float>(obj->getProperty("globalAttackMs"));
        if (obj->hasProperty("globalDecayMs")) s.globalDecayMs = static_cast<float>(obj->getProperty("globalDecayMs"));
        if (obj->hasProperty("globalSustainLevel")) s.globalSustainLevel = static_cast<float>(obj->getProperty("globalSustainLevel"));
        if (obj->hasProperty("globalReleaseMs")) s.globalReleaseMs = static_cast<float>(obj->getProperty("globalReleaseMs"));
        if (obj->hasProperty("samplerReverbAmount")) s.samplerReverbAmount = static_cast<float>(obj->getProperty("samplerReverbAmount"));
        if (obj->hasProperty("pitchTrackingEnabled")) s.pitchTrackingEnabled = static_cast<bool>(obj->getProperty("pitchTrackingEnabled"));
        if (obj->hasProperty("oneShotEnabled")) s.oneShotEnabled = static_cast<bool>(obj->getProperty("oneShotEnabled"));
        if (obj->hasProperty("loopingEnabled")) s.loopingEnabled = static_cast<bool>(obj->getProperty("loopingEnabled"));
        if (obj->hasProperty("randomLoopPosition")) s.randomLoopPosition = static_cast<bool>(obj->getProperty("randomLoopPosition"));
        if (obj->hasProperty("triggerOnNoteOff")) s.triggerOnNoteOff = static_cast<bool>(obj->getProperty("triggerOnNoteOff"));
        if (obj->hasProperty("useLoopPoints")) s.useLoopPoints = static_cast<bool>(obj->getProperty("useLoopPoints"));
        if (obj->hasProperty("roundRobinMode")) s.roundRobinMode = static_cast<int>(obj->getProperty("roundRobinMode"));
        if (obj->hasProperty("midiChannel")) s.midiChannel = static_cast<int>(obj->getProperty("midiChannel"));
        else s.midiChannel = 0;
        if (obj->hasProperty("outputBus")) s.outputBus = juce::jlimit(0, 7, static_cast<int>(obj->getProperty("outputBus")));
        else s.outputBus = 0;
        if (obj->hasProperty("velocitySensitivity")) s.velocitySensitivity = static_cast<float>(obj->getProperty("velocitySensitivity"));
        if (obj->hasProperty("velocityCurve")) s.velocityCurve = static_cast<float>(obj->getProperty("velocityCurve"));
        if (obj->hasProperty("velocityCurveMode")) s.velocityCurveMode = static_cast<int>(obj->getProperty("velocityCurveMode"));
        if (obj->hasProperty("velocityMinFloor")) s.velocityMinFloor = static_cast<int>(obj->getProperty("velocityMinFloor"));
        if (obj->hasProperty("instrument")) s.instrument = InstrumentPanelState::fromVar(obj->getProperty("instrument"));
        if (obj->hasProperty("hasPresetRackEffects")) s.hasPresetRackEffects = static_cast<bool>(obj->getProperty("hasPresetRackEffects"));
        if (obj->hasProperty("presetRackEffects") && obj->getProperty("presetRackEffects").isArray())
        {
            s.hasPresetRackEffects = true;
            for (const auto& fxv : *obj->getProperty("presetRackEffects").getArray())
                s.presetRackEffects.push_back(RackEffectState::fromVar(fxv));
        }
        return s;
    }

    std::unique_ptr<juce::XmlElement> toXml(const juce::File& targetFile = {}) const
    {
        auto xml = std::make_unique<juce::XmlElement>("SampleMap");
        xml->setAttribute("version", "1.0");
        xml->setAttribute("globalAttackMs", static_cast<double>(globalAttackMs));
        xml->setAttribute("globalDecayMs", static_cast<double>(globalDecayMs));
        xml->setAttribute("globalSustainLevel", static_cast<double>(globalSustainLevel));
        xml->setAttribute("globalReleaseMs", static_cast<double>(globalReleaseMs));
        xml->setAttribute("samplerReverbAmount", static_cast<double>(samplerReverbAmount));
        xml->setAttribute("pitchTrackingEnabled", pitchTrackingEnabled ? 1 : 0);
        xml->setAttribute("oneShotEnabled", oneShotEnabled ? 1 : 0);
        xml->setAttribute("loopingEnabled", loopingEnabled ? 1 : 0);
        xml->setAttribute("randomLoopPosition", randomLoopPosition ? 1 : 0);
        xml->setAttribute("triggerOnNoteOff", triggerOnNoteOff ? 1 : 0);
        xml->setAttribute("useLoopPoints", useLoopPoints ? 1 : 0);
        xml->setAttribute("roundRobinMode", roundRobinMode);
        xml->setAttribute("midiChannel", midiChannel);
        xml->setAttribute("outputBus", outputBus);
        xml->setAttribute("velocitySensitivity", static_cast<double>(velocitySensitivity));
        xml->setAttribute("velocityCurve", static_cast<double>(velocityCurve));
        xml->setAttribute("velocityCurveMode", velocityCurveMode);
        xml->setAttribute("velocityMinFloor", velocityMinFloor);
        xml->setAttribute("hasPresetRackEffects", hasPresetRackEffects ? 1 : 0);
        xml->addChildElement(instrument.toXml().release());
        for (const auto& fx : presetRackEffects)
            xml->addChildElement(fx.toXml().release());

        auto baseDir = targetFile.getParentDirectory();
        for (const auto& z : zones)
        {
            auto zXml = z.toXml();
            if (baseDir.exists())
            {
                juce::File zFile(z.filePath);
                zXml->setAttribute("relativePath", zFile.getRelativePathFrom(baseDir));
            }
            xml->addChildElement(zXml.release());
        }
        return xml;
    }

    static SampleMapState fromXml(const juce::XmlElement& xml, const juce::File& sourceFile = {})
    {
        SampleMapState s;
        if (!xml.hasTagName("SampleMap") && !xml.hasTagName("samplemap") && !xml.hasTagName("OpenWavSampleMap"))
            return s;

        s.globalAttackMs = static_cast<float>(xml.getDoubleAttribute("globalAttackMs", 5.0));
        s.globalDecayMs = static_cast<float>(xml.hasAttribute("globalDecayMs") ? xml.getDoubleAttribute("globalDecayMs", 100.0) : xml.getDoubleAttribute("decayMs", 100.0));
        s.globalSustainLevel = static_cast<float>(xml.getDoubleAttribute("globalSustainLevel", 1.0));
        s.globalReleaseMs = static_cast<float>(xml.getDoubleAttribute("globalReleaseMs", 200.0));
        s.samplerReverbAmount = static_cast<float>(xml.getDoubleAttribute("samplerReverbAmount", 0.0));
        s.pitchTrackingEnabled = xml.getBoolAttribute("pitchTrackingEnabled", true);
        s.oneShotEnabled = xml.getBoolAttribute("oneShotEnabled", false);
        s.loopingEnabled = xml.getBoolAttribute("loopingEnabled", false);
        s.randomLoopPosition = xml.getBoolAttribute("randomLoopPosition", false);
        s.triggerOnNoteOff = xml.getBoolAttribute("triggerOnNoteOff", false);
        s.useLoopPoints = xml.getBoolAttribute("useLoopPoints", false);
        s.roundRobinMode = xml.getIntAttribute("roundRobinMode", 0);
        s.midiChannel = xml.getIntAttribute("midiChannel", 0);
        s.outputBus = juce::jlimit(0, 7, xml.getIntAttribute("outputBus", 0));
        s.velocitySensitivity = static_cast<float>(xml.getDoubleAttribute("velocitySensitivity", 1.0));
        s.velocityCurve = static_cast<float>(xml.getDoubleAttribute("velocityCurve", 0.0));
        s.velocityCurveMode = xml.getIntAttribute("velocityCurveMode", 0);
        s.velocityMinFloor = xml.getIntAttribute("velocityMinFloor", 0);
        s.hasPresetRackEffects = xml.getBoolAttribute("hasPresetRackEffects", false);

        auto baseDir = sourceFile.getParentDirectory();
        for (auto* child : xml.getChildIterator())
        {
            if (child->hasTagName("Zone") || child->hasTagName("zone"))
            {
                s.zones.push_back(SampleMapZoneState::fromXml(*child, baseDir));
            }
            else if (child->hasTagName("Instrument"))
            {
                s.instrument = InstrumentPanelState::fromXml(*child);
            }
            else if (child->hasTagName("PresetRackEffect"))
            {
                s.hasPresetRackEffects = true;
                s.presetRackEffects.push_back(RackEffectState::fromXml(*child));
            }
        }
        return s;
    }

    bool saveToFile(const juce::File& file) const
    {
        auto xml = toXml(file);
        if (xml == nullptr) return false;
        return xml->writeTo(file);
    }

    static SampleMapState loadFromFile(const juce::File& file)
    {
        if (!file.existsAsFile()) return {};
        auto xml = juce::XmlDocument::parse(file);
        if (xml == nullptr) return {};
        return fromXml(*xml, file);
    }
};

struct PerformanceRackState
{
    bool masterBypass { false };
    float masterGain { 1.0f };
    std::vector<RackEffectState> effects;

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("masterBypass", masterBypass);
        obj->setProperty("masterGain", masterGain);
        juce::Array<juce::var> effectArray;
        for (const auto& eff : effects)
            effectArray.add(eff.toVar());
        obj->setProperty("effects", effectArray);
        return juce::var(obj);
    }

    static PerformanceRackState fromVar(const juce::var& v)
    {
        PerformanceRackState s;
        if (!v.isObject()) return s;
        auto* obj = v.getDynamicObject();
        if (!obj) return s;
        if (obj->hasProperty("masterBypass")) s.masterBypass = static_cast<bool>(obj->getProperty("masterBypass"));
        if (obj->hasProperty("masterGain")) s.masterGain = static_cast<float>(static_cast<double>(obj->getProperty("masterGain")));
        if (obj->hasProperty("effects") && obj->getProperty("effects").isArray())
        {
            for (const auto& item : *obj->getProperty("effects").getArray())
                s.effects.push_back(RackEffectState::fromVar(item));
        }
        return s;
    }
};

struct SampleEditSettingsState
{
    juce::String filePath;
    double sampleStartRatio { 0.0 };
    double sampleEndRatio { 1.0 };
    double loopInRatio { 0.0 };
    double loopOutRatio { 1.0 };
    double loopCrossfadeMs { 0.0 };
    double fadeInMs { 0.0 };
    double fadeOutMs { 0.0 };
    int fadeInCurveType { 0 };
    int fadeOutCurveType { 0 };
    bool loopMarkersSet { false };
    bool isLooping { false };
    bool isReleaseTrigger { false };
    int outputBus { 0 }; // 0 = Out 1-2 (Main), 1 = Out 3-4, ..., 7 = Out 15-16

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("filePath", filePath);
        obj->setProperty("sampleStartRatio", sampleStartRatio);
        obj->setProperty("sampleEndRatio", sampleEndRatio);
        obj->setProperty("loopInRatio", loopInRatio);
        obj->setProperty("loopOutRatio", loopOutRatio);
        obj->setProperty("loopCrossfadeMs", loopCrossfadeMs);
        obj->setProperty("fadeInMs", fadeInMs);
        obj->setProperty("fadeOutMs", fadeOutMs);
        obj->setProperty("fadeInCurveType", fadeInCurveType);
        obj->setProperty("fadeOutCurveType", fadeOutCurveType);
        obj->setProperty("loopMarkersSet", loopMarkersSet);
        obj->setProperty("isLooping", isLooping);
        obj->setProperty("isReleaseTrigger", isReleaseTrigger);
        obj->setProperty("outputBus", outputBus);
        return juce::var(obj);
    }

    static SampleEditSettingsState fromVar(const juce::var& v)
    {
        SampleEditSettingsState s;
        if (!v.isObject()) return s;
        auto* obj = v.getDynamicObject();
        if (!obj) return s;
        if (obj->hasProperty("filePath")) s.filePath = obj->getProperty("filePath").toString();
        if (obj->hasProperty("sampleStartRatio")) s.sampleStartRatio = static_cast<double>(obj->getProperty("sampleStartRatio"));
        if (obj->hasProperty("sampleEndRatio")) s.sampleEndRatio = static_cast<double>(obj->getProperty("sampleEndRatio"));
        if (obj->hasProperty("loopInRatio")) s.loopInRatio = static_cast<double>(obj->getProperty("loopInRatio"));
        if (obj->hasProperty("loopOutRatio")) s.loopOutRatio = static_cast<double>(obj->getProperty("loopOutRatio"));
        if (obj->hasProperty("loopCrossfadeMs")) s.loopCrossfadeMs = static_cast<double>(obj->getProperty("loopCrossfadeMs"));
        if (obj->hasProperty("fadeInMs")) s.fadeInMs = static_cast<double>(obj->getProperty("fadeInMs"));
        if (obj->hasProperty("fadeOutMs")) s.fadeOutMs = static_cast<double>(obj->getProperty("fadeOutMs"));
        if (obj->hasProperty("fadeInCurveType")) s.fadeInCurveType = static_cast<int>(obj->getProperty("fadeInCurveType"));
        if (obj->hasProperty("fadeOutCurveType")) s.fadeOutCurveType = static_cast<int>(obj->getProperty("fadeOutCurveType"));
        if (obj->hasProperty("loopMarkersSet")) s.loopMarkersSet = static_cast<bool>(obj->getProperty("loopMarkersSet"));
        if (obj->hasProperty("isLooping")) s.isLooping = static_cast<bool>(obj->getProperty("isLooping"));
        return s;
    }
};

struct CueSheetEntryState
{
    juce::String fileName;
    juce::String filePath;
    double inSeconds { 0.0 };
    double outSeconds { 0.0 };
    double fullDurationSeconds { 0.0 };
    bool isPartialRegion { false };
    juce::String sourceContext;
    juce::String sceneTrack;
    juce::String notes;
    juce::String loggedAt;

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("fileName", fileName);
        obj->setProperty("filePath", filePath);
        obj->setProperty("inSeconds", inSeconds);
        obj->setProperty("outSeconds", outSeconds);
        obj->setProperty("fullDurationSeconds", fullDurationSeconds);
        obj->setProperty("isPartialRegion", isPartialRegion);
        obj->setProperty("sourceContext", sourceContext);
        obj->setProperty("sceneTrack", sceneTrack);
        obj->setProperty("notes", notes);
        obj->setProperty("loggedAt", loggedAt);
        return juce::var(obj);
    }

    static CueSheetEntryState fromVar(const juce::var& v)
    {
        CueSheetEntryState c;
        if (!v.isObject()) return c;
        auto* obj = v.getDynamicObject();
        if (!obj) return c;

        c.fileName = obj->getProperty("fileName").toString();
        c.filePath = obj->getProperty("filePath").toString();
        c.inSeconds = static_cast<double>(obj->getProperty("inSeconds"));
        c.outSeconds = static_cast<double>(obj->getProperty("outSeconds"));
        c.fullDurationSeconds = static_cast<double>(obj->getProperty("fullDurationSeconds"));
        c.isPartialRegion = static_cast<bool>(obj->getProperty("isPartialRegion"));
        c.sourceContext = obj->getProperty("sourceContext").toString();
        c.sceneTrack = obj->getProperty("sceneTrack").toString();
        c.notes = obj->getProperty("notes").toString();
        c.loggedAt = obj->getProperty("loggedAt").toString();
        return c;
    }
};

struct MixerStripState
{
    juce::String name;
    float gainDb { 0.0f };
    float pan { 0.0f };
    bool mute { false };
    bool solo { false };
    bool sendToFxRack { false };

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("name", name);
        obj->setProperty("gainDb", gainDb);
        obj->setProperty("pan", pan);
        obj->setProperty("mute", mute);
        obj->setProperty("solo", solo);
        obj->setProperty("sendToFxRack", sendToFxRack);
        return juce::var(obj);
    }

    static MixerStripState fromVar(const juce::var& v, const juce::String& fallbackName, bool defaultFx)
    {
        MixerStripState s;
        s.name = fallbackName;
        s.sendToFxRack = defaultFx;
        if (!v.isObject()) return s;
        auto* obj = v.getDynamicObject();
        if (!obj) return s;

        if (obj->hasProperty("name"))
        {
            juce::String n = obj->getProperty("name").toString();
            if (n.isNotEmpty()) s.name = n;
        }
        if (obj->hasProperty("gainDb")) s.gainDb = juce::jlimit(-60.0f, 6.0f, static_cast<float>(obj->getProperty("gainDb")));
        if (obj->hasProperty("pan")) s.pan = juce::jlimit(-1.0f, 1.0f, static_cast<float>(obj->getProperty("pan")));
        if (obj->hasProperty("mute")) s.mute = static_cast<bool>(obj->getProperty("mute"));
        if (obj->hasProperty("solo")) s.solo = static_cast<bool>(obj->getProperty("solo"));
        if (obj->hasProperty("sendToFxRack")) s.sendToFxRack = static_cast<bool>(obj->getProperty("sendToFxRack"));
        return s;
    }
};

struct MultiOutMixerState
{
    int defaultSamplerOutputBus { 0 };
    int viewLayoutMode { 0 }; // 0 = Split (Routing + Mixer), 1 = Routing Only, 2 = Mixer Only
    bool foldInactiveBusesToMain { true };
    float masterGainDb { 0.0f };
    float masterPan { 0.0f };
    bool masterMute { false };
    std::array<MixerStripState, 8> strips;

    MultiOutMixerState()
    {
        static const char* defaultNames[8] = {
            "Main 1-2", "Out 3-4", "Out 5-6", "Out 7-8",
            "Out 9-10", "Out 11-12", "Out 13-14", "Out 15-16"
        };
        for (size_t i = 0; i < 8; ++i)
        {
            strips[i].name = defaultNames[i];
            strips[i].sendToFxRack = (i == 0);
        }
    }

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("defaultSamplerOutputBus", defaultSamplerOutputBus);
        obj->setProperty("viewLayoutMode", viewLayoutMode);
        obj->setProperty("foldInactiveBusesToMain", foldInactiveBusesToMain);
        obj->setProperty("masterGainDb", masterGainDb);
        obj->setProperty("masterPan", masterPan);
        obj->setProperty("masterMute", masterMute);
        juce::Array<juce::var> stripArr;
        for (const auto& st : strips)
            stripArr.add(st.toVar());
        obj->setProperty("strips", stripArr);
        return juce::var(obj);
    }

    static MultiOutMixerState fromVar(const juce::var& v)
    {
        MultiOutMixerState m;
        if (!v.isObject()) return m;
        auto* obj = v.getDynamicObject();
        if (!obj) return m;

        if (obj->hasProperty("defaultSamplerOutputBus"))
            m.defaultSamplerOutputBus = juce::jlimit(0, 7, static_cast<int>(obj->getProperty("defaultSamplerOutputBus")));
        if (obj->hasProperty("viewLayoutMode"))
            m.viewLayoutMode = juce::jlimit(0, 2, static_cast<int>(obj->getProperty("viewLayoutMode")));
        if (obj->hasProperty("foldInactiveBusesToMain"))
            m.foldInactiveBusesToMain = static_cast<bool>(obj->getProperty("foldInactiveBusesToMain"));
        if (obj->hasProperty("masterGainDb"))
            m.masterGainDb = juce::jlimit(-60.0f, 6.0f, static_cast<float>(obj->getProperty("masterGainDb")));
        if (obj->hasProperty("masterPan"))
            m.masterPan = juce::jlimit(-1.0f, 1.0f, static_cast<float>(obj->getProperty("masterPan")));
        if (obj->hasProperty("masterMute"))
            m.masterMute = static_cast<bool>(obj->getProperty("masterMute"));

        if (obj->hasProperty("strips") && obj->getProperty("strips").isArray())
        {
            const auto& arr = *obj->getProperty("strips").getArray();
            for (int i = 0; i < std::min(8, arr.size()); ++i)
            {
                m.strips[static_cast<size_t>(i)] = MixerStripState::fromVar(
                    arr[i], m.strips[static_cast<size_t>(i)].name, i == 0);
            }
        }
        return m;
    }
};

struct SamplerRackSlotState
{
    juce::String id;
    juce::String name { "Sampler 1" };
    bool enabled { true };
    bool muted { false };
    bool soloed { false };
    bool triggerOnNoteOff { false };
    bool useLoopPoints { false };
    bool collapsed { false };
    int midiChannel { 0 };        // 0 = Omni, 1..16 = Ch 1..16
    int outputBus { 0 };          // Per-instrument output track: 0 = Out 1-2 (Main) .. 7 = Out 15-16
    float gainDb { 0.0f };        // -36.0 to +12.0 dB
    float pan { 0.0f };           // -1.0 to +1.0
    int transposeSemitones { 0 }; // -24 to +24
    juce::String accentHex { "FF00D4FF" };
    SampleMapState sampleMap;

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("id", id);
        obj->setProperty("name", name);
        obj->setProperty("enabled", enabled);
        obj->setProperty("muted", muted);
        obj->setProperty("soloed", soloed);
        obj->setProperty("triggerOnNoteOff", triggerOnNoteOff);
        obj->setProperty("useLoopPoints", useLoopPoints);
        obj->setProperty("collapsed", collapsed);
        obj->setProperty("midiChannel", midiChannel);
        obj->setProperty("outputBus", outputBus);
        obj->setProperty("gainDb", gainDb);
        obj->setProperty("pan", pan);
        obj->setProperty("transposeSemitones", transposeSemitones);
        obj->setProperty("accentHex", accentHex);
        obj->setProperty("sampleMap", sampleMap.toVar());
        return juce::var(obj);
    }

    static SamplerRackSlotState fromVar(const juce::var& v)
    {
        SamplerRackSlotState s;
        if (!v.isObject()) return s;
        auto* obj = v.getDynamicObject();
        if (!obj) return s;

        s.id = obj->getProperty("id").toString();
        if (obj->hasProperty("name")) s.name = obj->getProperty("name").toString();
        if (obj->hasProperty("enabled")) s.enabled = static_cast<bool>(obj->getProperty("enabled"));
        if (obj->hasProperty("muted")) s.muted = static_cast<bool>(obj->getProperty("muted"));
        if (obj->hasProperty("soloed")) s.soloed = static_cast<bool>(obj->getProperty("soloed"));
        if (obj->hasProperty("triggerOnNoteOff")) s.triggerOnNoteOff = static_cast<bool>(obj->getProperty("triggerOnNoteOff"));
        if (obj->hasProperty("useLoopPoints")) s.useLoopPoints = static_cast<bool>(obj->getProperty("useLoopPoints"));
        if (obj->hasProperty("collapsed")) s.collapsed = static_cast<bool>(obj->getProperty("collapsed"));
        if (obj->hasProperty("midiChannel")) s.midiChannel = juce::jlimit(0, 16, static_cast<int>(obj->getProperty("midiChannel")));
        if (obj->hasProperty("outputBus")) s.outputBus = juce::jlimit(0, 7, static_cast<int>(obj->getProperty("outputBus")));
        if (obj->hasProperty("gainDb")) s.gainDb = juce::jlimit(-36.0f, 12.0f, static_cast<float>(obj->getProperty("gainDb")));
        if (obj->hasProperty("pan")) s.pan = juce::jlimit(-1.0f, 1.0f, static_cast<float>(obj->getProperty("pan")));
        if (obj->hasProperty("transposeSemitones")) s.transposeSemitones = juce::jlimit(-24, 24, static_cast<int>(obj->getProperty("transposeSemitones")));
        if (obj->hasProperty("accentHex")) s.accentHex = obj->getProperty("accentHex").toString();
        if (obj->hasProperty("sampleMap")) s.sampleMap = SampleMapState::fromVar(obj->getProperty("sampleMap"));
        return s;
    }
};

struct SamplerRackState
{
    std::vector<SamplerRackSlotState> slots;
    int activeEditSlotIndex { -1 };

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("activeEditSlotIndex", activeEditSlotIndex);
        juce::Array<juce::var> arr;
        for (const auto& sl : slots)
            arr.add(sl.toVar());
        obj->setProperty("slots", arr);
        return juce::var(obj);
    }

    static SamplerRackState fromVar(const juce::var& v)
    {
        SamplerRackState r;
        if (!v.isObject()) return r;
        auto* obj = v.getDynamicObject();
        if (!obj) return r;

        if (obj->hasProperty("activeEditSlotIndex"))
            r.activeEditSlotIndex = std::max(-1, static_cast<int>(obj->getProperty("activeEditSlotIndex")));
        if (obj->hasProperty("slots") && obj->getProperty("slots").isArray())
        {
            for (const auto& item : *obj->getProperty("slots").getArray())
                r.slots.push_back(SamplerRackSlotState::fromVar(item));
        }
        return r;
    }
};

struct PluginFullState
{
    int version { 2 };
    int currentViewMode { 0 };
    juce::String currentLoadedFilePath;
    std::vector<double> transportSliceRatios;
    juce::String searchText;
    std::vector<juce::String> selectedTags;
    int tagPanelWidth { 220 };

    EditComponentState edit;
    SampleMapState sampleMap;
    SamplerRackState samplerRack;
    PerformanceRackState performance;
    MultiOutMixerState mixer;
    std::vector<SampleEditSettingsState> perSampleEditSettings;
    std::vector<CueSheetEntryState> cueSheetEntries;

    juce::var toVar() const
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty("version", version);
        obj->setProperty("currentViewMode", currentViewMode);
        obj->setProperty("currentLoadedFilePath", currentLoadedFilePath);

        juce::Array<juce::var> sliceArray;
        for (double r : transportSliceRatios)
            sliceArray.add(r);
        obj->setProperty("transportSliceRatios", sliceArray);

        obj->setProperty("searchText", searchText);

        juce::Array<juce::var> tagArray;
        for (const auto& t : selectedTags)
            tagArray.add(t);
        obj->setProperty("selectedTags", tagArray);

        obj->setProperty("tagPanelWidth", tagPanelWidth);

        obj->setProperty("edit", edit.toVar());
        obj->setProperty("sampleMap", sampleMap.toVar());
        obj->setProperty("samplerRack", samplerRack.toVar());
        obj->setProperty("performance", performance.toVar());
        obj->setProperty("mixer", mixer.toVar());

        juce::Array<juce::var> sampleSettingsArray;
        for (const auto& ss : perSampleEditSettings)
            sampleSettingsArray.add(ss.toVar());
        obj->setProperty("perSampleEditSettings", sampleSettingsArray);

        juce::Array<juce::var> cueArray;
        for (const auto& cue : cueSheetEntries)
            cueArray.add(cue.toVar());
        obj->setProperty("cueSheetEntries", cueArray);
        return juce::var(obj);
    }

    static PluginFullState fromVar(const juce::var& v)
    {
        PluginFullState s;
        if (!v.isObject()) return s;
        auto* obj = v.getDynamicObject();
        if (!obj) return s;

        s.version = static_cast<int>(obj->getProperty("version"));
        if (obj->hasProperty("currentViewMode"))
            s.currentViewMode = static_cast<int>(obj->getProperty("currentViewMode"));
        if (obj->hasProperty("currentLoadedFilePath"))
            s.currentLoadedFilePath = obj->getProperty("currentLoadedFilePath").toString();

        if (obj->hasProperty("transportSliceRatios") && obj->getProperty("transportSliceRatios").isArray())
        {
            for (const auto& r : *obj->getProperty("transportSliceRatios").getArray())
                s.transportSliceRatios.push_back(static_cast<double>(r));
        }

        if (obj->hasProperty("searchText"))
            s.searchText = obj->getProperty("searchText").toString();

        if (obj->hasProperty("selectedTags") && obj->getProperty("selectedTags").isArray())
        {
            for (const auto& t : *obj->getProperty("selectedTags").getArray())
                s.selectedTags.push_back(t.toString());
        }

        if (obj->hasProperty("tagPanelWidth"))
            s.tagPanelWidth = static_cast<int>(obj->getProperty("tagPanelWidth"));

        if (obj->hasProperty("edit")) s.edit = EditComponentState::fromVar(obj->getProperty("edit"));
        if (obj->hasProperty("cueSheetEntries") && obj->getProperty("cueSheetEntries").isArray())
        {
            for (const auto& c : *obj->getProperty("cueSheetEntries").getArray())
                s.cueSheetEntries.push_back(CueSheetEntryState::fromVar(c));
        }
        if (obj->hasProperty("sampleMap")) s.sampleMap = SampleMapState::fromVar(obj->getProperty("sampleMap"));
        if (obj->hasProperty("samplerRack")) s.samplerRack = SamplerRackState::fromVar(obj->getProperty("samplerRack"));
        if (obj->hasProperty("performance")) s.performance = PerformanceRackState::fromVar(obj->getProperty("performance"));
        if (obj->hasProperty("mixer")) s.mixer = MultiOutMixerState::fromVar(obj->getProperty("mixer"));
        if (obj->hasProperty("perSampleEditSettings") && obj->getProperty("perSampleEditSettings").isArray())
        {
            for (const auto& item : *obj->getProperty("perSampleEditSettings").getArray())
                s.perSampleEditSettings.push_back(SampleEditSettingsState::fromVar(item));
        }
        return s;
    }
};

} // namespace openwav
