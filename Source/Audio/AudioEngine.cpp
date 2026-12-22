#if defined(OWMB_HAS_SIGNALSMITH_DSP)
#include "signalsmith-dsp/spectral.h"
#endif
#if defined(OWMB_HAS_SIGNALSMITH_STRETCH)
#include "signalsmith-stretch/signalsmith-stretch.h"
#endif

#include "AudioEngine.h"
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace openwav
{

static int getRootNoteFromFilename(const juce::String& filename)
{
    return -1;
}

static int getRootNoteFromWavSmplHeader(const juce::File& file)
{
    if (file.getFileExtension().equalsIgnoreCase(".wav"))
    {
        juce::FileInputStream stream(file);
        if (stream.openedOk())
        {
            char riffHead[4];
            if (stream.read(riffHead, 4) < 4 || std::memcmp(riffHead, "RIFF", 4) != 0)
                return -1;

            stream.skipNextBytes(4); // Skip RIFF size

            char waveHead[4];
            if (stream.read(waveHead, 4) < 4 || std::memcmp(waveHead, "WAVE", 4) != 0)
                return -1;

            int safetyCounter = 0;
            while (!stream.isExhausted() && ++safetyCounter < 500)
            {
                char chunkID[4];
                if (stream.read(chunkID, 4) < 4)
                    break;

                uint8_t sizeBytes[4];
                if (stream.read(sizeBytes, 4) < 4)
                    break;

                uint32_t chunkSize = static_cast<uint32_t>(sizeBytes[0]) |
                                    (static_cast<uint32_t>(sizeBytes[1]) << 8) |
                                    (static_cast<uint32_t>(sizeBytes[2]) << 16) |
                                    (static_cast<uint32_t>(sizeBytes[3]) << 24);

                if (std::memcmp(chunkID, "smpl", 4) == 0)
                {
                    if (chunkSize >= 16)
                    {
                        stream.skipNextBytes(12);
                        if (stream.read(sizeBytes, 4) == 4)
                        {
                            int32_t rootNote = static_cast<int32_t>(
                                static_cast<uint32_t>(sizeBytes[0]) |
                                (static_cast<uint32_t>(sizeBytes[1]) << 8) |
                                (static_cast<uint32_t>(sizeBytes[2]) << 16) |
                                (static_cast<uint32_t>(sizeBytes[3]) << 24));
                            if (rootNote >= 0 && rootNote <= 127)
                                return rootNote;
                        }
                    }
                    break;
                }
                else
                {
                    int64_t bytesToSkip = (static_cast<int64_t>(chunkSize) + 1) & ~1;
                    if (bytesToSkip <= 0)
                        break;
                    auto prevPos = stream.getPosition();
                    stream.skipNextBytes(bytesToSkip);
                    if (stream.getPosition() <= prevPos)
                        break;
                }
            }
        }
    }
    return -1;
}

std::unique_ptr<juce::AudioFormatReader> AudioEngine::createAudioReaderForFile(const juce::File& file)
{
    if (!file.existsAsFile() || file.hasFileExtension("mid;midi"))
        return nullptr;

    juce::AudioFormatManager localFm;
    localFm.registerBasicFormats();

    if (auto* r = localFm.createReaderFor(file))
    {
        if (r->lengthInSamples > 0 && r->numChannels > 0)
            return std::unique_ptr<juce::AudioFormatReader>(r);
        delete r;
    }

   #if JUCE_MAC || JUCE_IOS
    {
        const juce::String ext = file.getFileExtension().toLowerCase();
        juce::CoreAudioFormat::StreamKind hint = juce::CoreAudioFormat::StreamKind::kNone;
        if (ext == ".mp3")      hint = juce::CoreAudioFormat::StreamKind::kMp3;
        else if (ext == ".m4a") hint = juce::CoreAudioFormat::StreamKind::kM4a;
        else if (ext == ".mp4") hint = juce::CoreAudioFormat::StreamKind::kMpeg4;
        else if (ext == ".aac") hint = juce::CoreAudioFormat::StreamKind::kAacAdts;
        else if (ext == ".caf") hint = juce::CoreAudioFormat::StreamKind::kCaf;
        else if (ext == ".aifc" || ext == ".aiff" || ext == ".aif")
                                hint = juce::CoreAudioFormat::StreamKind::kAifc;
        else if (ext == ".wav") hint = juce::CoreAudioFormat::StreamKind::kWave;

        if (hint != juce::CoreAudioFormat::StreamKind::kNone)
        {
            juce::CoreAudioFormat caFmt(hint);
            if (auto in = file.createInputStream())
            {
                if (auto* r = caFmt.createReaderFor(in.release(), true))
                {
                    if (r->lengthInSamples > 0 && r->numChannels > 0)
                        return std::unique_ptr<juce::AudioFormatReader>(r);
                    delete r;
                }
            }
        }
    }
   #endif

   #if JUCE_USE_MP3AUDIOFORMAT
    if (file.hasFileExtension("mp3;wav"))
    {
        juce::MP3AudioFormat mp3Fmt;
        if (auto in = file.createInputStream())
        {
            if (auto* r = mp3Fmt.createReaderFor(in.release(), true))
            {
                if (r->lengthInSamples > 0 && r->numChannels > 0)
                    return std::unique_ptr<juce::AudioFormatReader>(r);
                delete r;
            }
        }
    }
   #endif

    // Magic-byte stream fallback across all codecs (handles mislabeled extensions in sample packs)
    if (auto in = file.createInputStream())
    {
        if (auto* r = localFm.createReaderFor(std::move(in)))
        {
            if (r->lengthInSamples > 0 && r->numChannels > 0)
                return std::unique_ptr<juce::AudioFormatReader>(r);
            delete r;
        }
    }

    return nullptr;
}

void AudioEngine::initDefaultMidiSynthSample()
{
    constexpr double sr = 44100.0;
    constexpr int numSamples = static_cast<int>(sr * 3.2);
    constexpr double f0 = 261.6255653006; // C4 (MIDI 60)

    auto synth = std::make_shared<CachedSample>();
    synth->sampleRate = sr;
    synth->rootNote = 60;
    synth->buffer.setSize(2, numSamples);

    float* chL = synth->buffer.getWritePointer(0);
    float* chR = synth->buffer.getWritePointer(1);
    const double detuneL = std::pow(2.0, -1.5 / 1200.0);
    const double detuneR = std::pow(2.0,  1.5 / 1200.0);
    const double twoPi = juce::MathConstants<double>::twoPi;

    for (int i = 0; i < numSamples; ++i)
    {
        const double t = static_cast<double>(i) / sr;
        const double atk = std::min(1.0, t / 0.004);
        const double bodyEnv = atk * (0.34 * std::exp(-t * 0.55) + 0.66 * std::exp(-t * 2.1));
        const double tineEnv = atk * std::exp(-t * 14.0);
        const double endFade = (t > 2.8) ? std::max(0.0, (3.2 - t) / 0.4) : 1.0;

        auto renderChannel = [&](double det) -> float {
            const double w = twoPi * f0 * det * t;
            const double sig = 0.62 * std::sin(w)
                             + 0.24 * std::sin(2.0 * w + 0.25 * std::sin(w) * std::exp(-t * 3.5))
                             + 0.10 * std::sin(3.0 * w)
                             + 0.04 * std::sin(4.0 * w)
                             + 0.09 * std::sin(7.0 * w) * tineEnv;
            return static_cast<float>(sig * bodyEnv * endFade * 0.52);
        };

        chL[i] = renderChannel(detuneL);
        chR[i] = renderChannel(detuneR);
    }

    defaultMidiSynthSample = std::move(synth);
}

juce::String AudioEngine::getDefaultOutputBusName(int busIdx)
{
    static const char* kBusNames[MaxOutputBuses] = {
        "Out 1-2 (Main)", "Out 3-4", "Out 5-6", "Out 7-8",
        "Out 9-10", "Out 11-12", "Out 13-14", "Out 15-16"
    };
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        return kBusNames[busIdx];
    return "Out 1-2 (Main)";
}

AudioEngine::AudioEngine()
{
    formatManager.registerBasicFormats();
    hoverFormatManager.registerBasicFormats();
    initDefaultMidiSynthSample();

    for (int b = 0; b < MaxOutputBuses; ++b)
    {
        busGainDbAtomic[static_cast<size_t>(b)].store(0.0f, std::memory_order_relaxed);
        busPanAtomic[static_cast<size_t>(b)].store(0.0f, std::memory_order_relaxed);
        busMuteAtomic[static_cast<size_t>(b)].store(false, std::memory_order_relaxed);
        busSoloAtomic[static_cast<size_t>(b)].store(false, std::memory_order_relaxed);
        busSendToFxRackAtomic[static_cast<size_t>(b)].store(b == 0, std::memory_order_relaxed);
        busPeakLeftAtomic[static_cast<size_t>(b)].store(0.0f, std::memory_order_relaxed);
        busPeakRightAtomic[static_cast<size_t>(b)].store(0.0f, std::memory_order_relaxed);
        hostBusActiveAtomic[static_cast<size_t>(b)].store(b == 0, std::memory_order_relaxed);
    }

    for (int s = 0; s < MaxSamplerRackSlots; ++s)
        rackSlotPeakAtomic[static_cast<size_t>(s)].store(0.0f, std::memory_order_relaxed);

    float baseFreqs[9] = { 60.0f, 120.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f };
    for (int i = 0; i < 9; ++i)
    {
        eqFreqs[i].store(baseFreqs[i], std::memory_order_relaxed);
        eqGains[i].store(0.0f, std::memory_order_relaxed);
    }

    // Pre-allocate recording buffer for 10 minutes stereo @ 44.1kHz default
    recordingBuffer.setSize(2, static_cast<int>(44100.0 * 600.0), false, true, false);
    recordingBuffer.clear();

    backgroundThread.startThread(juce::Thread::Priority::high);
    hoverWorker.startThread(juce::Thread::Priority::high);
    startTimerHz(30);
}

AudioEngine::~AudioEngine()
{
    isShuttingDown.store(true, std::memory_order_release);
    engineAliveToken->store(false, std::memory_order_release);
    cancelPendingHoverAudition();
    hoverWorker.signalThreadShouldExit();
    hoverWakeEvent.signal();
    hoverWorker.stopThread(500);
    currentLoadId++;
    stopTimer();
    stop();
    stopRecording();
    thumbnail.setSource(nullptr);
    thumbnailCache.clear();
    backgroundThread.signalThreadShouldExit();
    backgroundThread.stopThread(200);

    // Wait briefly for any active preload workers to observe isShuttingDown and exit
    int waitLimit = 50;
    while (activePreloadThreads.load(std::memory_order_acquire) > 0 && --waitLimit >= 0)
    {
        juce::Thread::sleep(10);
    }

    listeners.clear();
}

void AudioEngine::timerCallback()
{
    bool currentlyPlaying = isPlayingAtomic.load(std::memory_order_relaxed);
    if (currentlyPlaying != lastNotifiedPlayingState)
    {
        lastNotifiedPlayingState = currentlyPlaying;
        listeners.call([currentlyPlaying](AudioEngineListener& l) {
            l.playbackStateChanged(currentlyPlaying);
        });
    }
}

void AudioEngine::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    if (sampleRate > 0.0)
    {
        engineSampleRateAtomic.store(sampleRate, std::memory_order_relaxed);
        // Pre-allocate recording buffer for 10 minutes at the current hardware sample rate
        recordingBuffer.setSize(2, static_cast<int>(sampleRate * 600.0), false, true, false);
        recordingBuffer.clear();
        int blockSize = samplesPerBlock > 0 ? samplesPerBlock : 512;
        zoneBuffer.setSize(2, blockSize, false, true, false);
        zoneBuffer.clear();
        for (auto& busBuf : busBuffers)
        {
            busBuf.setSize(2, blockSize, false, true, false);
            busBuf.clear();
        }
        performanceRack.prepare(sampleRate, blockSize);
    }
}

void AudioEngine::releaseResources()
{
    performanceRack.reset();
    zoneBuffer.setSize(0, 0);
    for (auto& busBuf : busBuffers)
        busBuf.setSize(0, 0);
}

bool AudioEngine::pushCommand(const EngineCommand& cmd)
{
    const juce::SpinLock::ScopedLockType sl(commandProducerLock);
    uint32_t currentWrite = commandWriteIdx.load(std::memory_order_relaxed);
    uint32_t nextWrite = (currentWrite + 1) % CommandQueueCapacity;
    if (nextWrite == commandReadIdx.load(std::memory_order_acquire))
    {
        return false; // Ring buffer is full
    }
    commandQueue[currentWrite] = cmd;
    commandWriteIdx.store(nextWrite, std::memory_order_release);
    return true;
}

void AudioEngine::drainCommandsOnAudioThread()
{
    uint32_t currentRead = commandReadIdx.load(std::memory_order_relaxed);
    uint32_t currentWrite = commandWriteIdx.load(std::memory_order_acquire);

    while (currentRead != currentWrite)
    {
        const auto& cmd = commandQueue[currentRead];
        switch (cmd.type)
        {
            case EngineCommandType::Play:
            {
                startPlaybackInternal(cmd.doubleVal1);
                break;
            }
            case EngineCommandType::Pause:
            {
                for (auto& slot : voicePool)
                {
                    if (slot.active && !slot.isZoneVoice && !slot.isMetronome && slot.sample != nullptr)
                    {
                        double sr = engineSampleRateAtomic.load(std::memory_order_relaxed);
                        if (sr > 0.0 && slot.ratio > 0.0)
                        {
                            stoppedPositionSecs.store((slot.readPosition / slot.ratio) / sr, std::memory_order_relaxed);
                        }
                        slot.active = false;
                    }
                }
                break;
            }
            case EngineCommandType::Stop:
            {
                stopPlaybackInternal();
                break;
            }
            case EngineCommandType::RestartPreview:
            {
                if (cmd.sampleData != nullptr)
                    activePreviewSampleOnAudioThread = cmd.sampleData;
                stopPlaybackInternal();
                startPlaybackInternal(sampleStartRatioAtomic.load(std::memory_order_relaxed));
                break;
            }
            case EngineCommandType::SeekRatio:
            {
                double clamped = juce::jlimit(sampleStartRatioAtomic.load(std::memory_order_relaxed),
                                              sampleEndRatioAtomic.load(std::memory_order_relaxed),
                                              cmd.doubleVal1);
                for (auto& slot : voicePool)
                {
                    if (slot.active && !slot.isZoneVoice && !slot.isMetronome && slot.sample != nullptr)
                    {
                        slot.readPosition = clamped * slot.sample->buffer.getNumSamples();
                    }
                }
                break;
            }
            case EngineCommandType::SetLooping:
            {
                for (auto& slot : voicePool)
                {
                    if ((!slot.isZoneVoice || slot.matchesEditorSample) && !slot.isMetronome)
                    {
                        const bool keepAutoLoop = slot.isZoneVoice && !slot.isOneShot && slot.hasCustomLoopPoints;
                        slot.isLooping = cmd.boolVal1 || keepAutoLoop;
                    }
                }
                break;
            }
            case EngineCommandType::SetGain:
            {
                break;
            }
            case EngineCommandType::SetSampleRange:
            {
                for (auto& slot : voicePool)
                {
                    if ((!slot.isZoneVoice || slot.matchesEditorSample) && !slot.isMetronome && slot.sample != nullptr)
                    {
                        slot.startRatio = cmd.doubleVal1;
                        slot.endRatio = cmd.doubleVal2;
                        int numSamples = slot.sample->buffer.getNumSamples();
                        double startPos = slot.startRatio * numSamples;
                        double endPos = slot.endRatio * numSamples;
                        if (slot.readPosition < startPos || slot.readPosition > endPos)
                            slot.readPosition = startPos;
                    }
                }
                break;
            }
            case EngineCommandType::SetLoopPoints:
            {
                for (auto& slot : voicePool)
                {
                    if ((!slot.isZoneVoice || slot.matchesEditorSample) && !slot.isMetronome)
                    {
                        slot.loopInRatio = cmd.doubleVal1;
                        slot.loopOutRatio = cmd.doubleVal2;
                    }
                }
                break;
            }
            case EngineCommandType::SetLoopCrossfadeMs:
            {
                for (auto& slot : voicePool)
                {
                    if ((!slot.isZoneVoice || slot.matchesEditorSample) && !slot.isMetronome)
                    {
                        slot.loopCrossfadeMs = cmd.doubleVal1;
                        slot.cachedLoopCorr = -2.0f;
                    }
                }
                break;
            }
            case EngineCommandType::SetFades:
            {
                for (auto& slot : voicePool)
                {
                    if ((!slot.isZoneVoice || slot.matchesEditorSample) && !slot.isMetronome)
                    {
                        slot.fadeInMs = cmd.doubleVal1;
                        slot.fadeInCurveType = cmd.intVal1;
                        slot.fadeOutMs = cmd.doubleVal2;
                        slot.fadeOutCurveType = cmd.intVal2;
                    }
                }
                break;
            }
            case EngineCommandType::LoadPreviewSample:
            {
                activePreviewSampleOnAudioThread = cmd.sampleData;
                if (cmd.boolVal1)
                {
                    startPlaybackInternal(sampleStartRatioAtomic.load(std::memory_order_relaxed));
                }
                break;
            }
            case EngineCommandType::PlayZoneVoice:
            {
                if (cmd.sampleData != nullptr && cmd.sampleData->buffer.getNumSamples() > 0)
                {
                    int targetSlot = -1;
                    for (int i = 0; i < MaxActiveVoices; ++i)
                    {
                        if (!voicePool[i].active)
                        {
                            targetSlot = i;
                            break;
                        }
                    }
                    if (targetSlot == -1)
                    {
                        // Steal the oldest active voice rather than always overwriting slot 0
                        uint64_t oldestOrder = std::numeric_limits<uint64_t>::max();
                        targetSlot = 0;
                        for (int i = 0; i < MaxActiveVoices; ++i)
                        {
                            if (!voicePool[i].isMetronome && voicePool[i].startOrder < oldestOrder)
                            {
                                oldestOrder = voicePool[i].startOrder;
                                targetSlot = i;
                            }
                        }
                    }

                    auto& slot = voicePool[targetSlot];
                    static uint64_t sVoiceStartCounter = 1;
                    slot.startOrder = sVoiceStartCounter++;
                    slot.sample = cmd.sampleData;
                    slot.matchesEditorSample = cmd.boolVal3;
                    slot.startRatio = cmd.editSettings.sampleStartRatio;
                    slot.endRatio = cmd.editSettings.sampleEndRatio;
                    slot.readPosition = slot.startRatio * cmd.sampleData->buffer.getNumSamples();
                    slot.loopInRatio = cmd.editSettings.loopInRatio;
                    slot.loopOutRatio = cmd.editSettings.loopOutRatio;
                    slot.loopCrossfadeMs = cmd.editSettings.loopCrossfadeMs;
                    slot.fadeInMs = cmd.editSettings.fadeInMs;
                    slot.fadeOutMs = cmd.editSettings.fadeOutMs;
                    slot.fadeInCurveType = cmd.editSettings.fadeInCurveType;
                    slot.fadeOutCurveType = cmd.editSettings.fadeOutCurveType;
                    const bool hasCustomLoopPoints = cmd.editSettings.loopMarkersSet
                        || ((slot.loopOutRatio - slot.loopInRatio) > 0.0005
                            && (slot.loopInRatio > 0.0001 || slot.loopOutRatio < 0.9999));
                    slot.isZoneVoice = true;
                    slot.outputBus = juce::jlimit(0, MaxOutputBuses - 1, cmd.outputBus);
                    slot.rackSlotIndex = cmd.rackSlotIndex;
                    slot.voicePan = juce::jlimit(-1.0f, 1.0f, cmd.voicePan);
                    slot.isOneShot = cmd.boolVal2;
                    slot.pitchTrackingEnabled = cmd.pitchTrackingEnabled;
                    slot.randomLoopEnabled = cmd.randomLoopEnabled;
                    slot.hasCustomLoopPoints = hasCustomLoopPoints;
                    slot.isMetronome = false;
                    slot.isLooping = cmd.boolVal1 || cmd.editSettings.isLooping
                        || (!slot.isOneShot && hasCustomLoopPoints);
                    slot.activeLoopStartSample = -1;
                    slot.nextLoopStartSample = -1;
                    slot.cachedLoopCorr = -2.0f;
                    slot.cachedXfadeStart = -1;
                    slot.cachedXfadeEnd = -1;
                    slot.cachedXfadeLen = -1;
                    slot.rngState = static_cast<uint32_t>(slot.startOrder * 2654435761u)
                                  ^ static_cast<uint32_t>((cmd.intVal1 + 17) * 2246822519u)
                                  ^ 0x9E3779B9u;
                    if (slot.rngState == 0) slot.rngState = 0x6D2B79F5u;
                    slot.active = true;
                    slot.rootNote = cmd.intVal2;
                    slot.triggerMidiNote = cmd.intVal1;
                    slot.fineTuneCents = cmd.floatVal1;
                    slot.bufferSampleRate = cmd.sampleData->sampleRate;

                    double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
                    if (engineSr <= 0.0) engineSr = 44100.0;

                    double semitoneDiff = (slot.pitchTrackingEnabled ? (slot.triggerMidiNote - slot.rootNote) : 0.0) + (slot.fineTuneCents / 100.0);
                    double srRatio = (slot.bufferSampleRate > 0.0 && engineSr > 0.0) ? (slot.bufferSampleRate / engineSr) : 1.0;
                    slot.ratio = srRatio * std::pow(2.0, semitoneDiff / 12.0);

                    slot.gain = cmd.floatVal2;

                    juce::ADSR::Parameters adsrParams;
                    adsrParams.attack = cmd.floatVal3;
                    adsrParams.decay = cmd.floatVal4;
                    adsrParams.sustain = cmd.floatVal5;
                    adsrParams.release = cmd.floatVal6;
                    slot.adsr.setSampleRate(engineSr);
                    slot.adsr.setParameters(adsrParams);
                    slot.adsr.noteOn();
                }
                break;
            }
            case EngineCommandType::StopZoneVoice:
            {
                int triggerNote = cmd.intVal1;
                int targetRackSlot = cmd.rackSlotIndex;
                for (auto& slot : voicePool)
                {
                    if (slot.active && slot.isZoneVoice && slot.triggerMidiNote == triggerNote
                        && (targetRackSlot < 0 || slot.rackSlotIndex == targetRackSlot))
                    {
                        if (!slot.isOneShot)
                        {
                            slot.adsr.noteOff();
                            slot.isLooping = false;
                        }
                    }
                }
                break;
            }
            case EngineCommandType::StopAllZoneVoices:
            {
                const bool immediateCut = cmd.boolVal1;
                for (auto& slot : voicePool)
                {
                    if (slot.active && slot.isZoneVoice)
                    {
                        if (immediateCut)
                        {
                            slot.active = false;
                            slot.adsr.reset();
                        }
                        else
                        {
                            slot.adsr.noteOff();
                            slot.isLooping = false;
                        }
                    }
                }
                break;
            }
            case EngineCommandType::PlayMetronome:
            {
                bool isAccent = (cmd.intVal1 != 0);
                double sr = engineSampleRateAtomic.load(std::memory_order_relaxed);
                if (sr <= 0.0) sr = 44100.0;
                int clickLen = static_cast<int>(sr * 0.015);
                if (clickLen > 0)
                {
                    int targetSlot = -1;
                    for (int i = MaxActiveVoices - 1; i >= 0; --i)
                    {
                        if (!voicePool[i].active)
                        {
                            targetSlot = i;
                            break;
                        }
                    }
                    if (targetSlot == -1) targetSlot = MaxActiveVoices - 1;

                    auto& slot = voicePool[targetSlot];
                    if (slot.sample == nullptr || slot.sample->buffer.getNumSamples() < clickLen)
                    {
                        slot.sample = std::make_shared<CachedSample>();
                        slot.sample->buffer.setSize(2, clickLen);
                    }
                    slot.sample->sampleRate = sr;
                    slot.sample->buffer.setSize(2, clickLen, false, false, true);

                    double freq = isAccent ? 1200.0 : 800.0;
                    float gain = isAccent ? 0.65f : 0.45f;
                    for (int s = 0; s < clickLen; ++s)
                    {
                        float env = std::exp(-static_cast<float>(s) / (sr * 0.003f));
                        float smp = static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * freq * (s / sr)) * env * gain);
                        slot.sample->buffer.setSample(0, s, smp);
                        slot.sample->buffer.setSample(1, s, smp);
                    }

                    slot.readPosition = 0.0;
                    slot.ratio = 1.0;
                    slot.isLooping = false;
                    slot.active = true;
                    slot.startRatio = 0.0;
                    slot.endRatio = 1.0;
                    slot.rootNote = 60;
                    slot.triggerMidiNote = -1;
                    slot.gain = 1.0f;
                    slot.fineTuneCents = 0.0f;
                    slot.bufferSampleRate = sr;
                    slot.isZoneVoice = false;
                    slot.isOneShot = true;
                    slot.isMetronome = true;
                    slot.adsr.reset();
                }
                break;
            }
            case EngineCommandType::UpdateVoiceRatios:
            {
                double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
                if (engineSr <= 0.0) engineSr = 44100.0;
                bool globalPitchTrack = pitchTrackingEnabled.load(std::memory_order_relaxed);

                for (auto& slot : voicePool)
                {
                    if (slot.active && slot.sample != nullptr)
                    {
                        double sr = (slot.bufferSampleRate > 0.0) ? slot.bufferSampleRate : slot.sample->sampleRate;
                        double baseRatio = (engineSr > 0.0 && sr > 0.0) ? (sr / engineSr) : 1.0;
                        const bool usePt = slot.isZoneVoice ? slot.pitchTrackingEnabled : globalPitchTrack;
                        double pitchOffsetSemis = (usePt ? (slot.triggerMidiNote - slot.rootNote) : 0.0) + (slot.fineTuneCents / 100.0);
                        slot.ratio = baseRatio * std::pow(2.0, pitchOffsetSemis / 12.0);
                    }
                }
                break;
            }
            default:
                break;
        }

        currentRead = (currentRead + 1) % CommandQueueCapacity;
    }

    commandReadIdx.store(currentRead, std::memory_order_release);
}

void AudioEngine::startPlaybackInternal(double startRatio)
{
    if (activePreviewSampleOnAudioThread == nullptr || activePreviewSampleOnAudioThread->buffer.getNumSamples() == 0)
        return;

    for (auto& slot : voicePool)
    {
        if (!slot.isZoneVoice && !slot.isMetronome)
        {
            slot.active = false;
            slot.adsr.reset();
        }
    }

    auto& slot = voicePool[0];
    slot.sample = activePreviewSampleOnAudioThread;
    slot.readPosition = juce::jlimit(0.0, 1.0, startRatio) * slot.sample->buffer.getNumSamples();
    
    double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
    if (engineSr <= 0.0) engineSr = 44100.0;
    double fileSr = slot.sample->sampleRate;
    slot.ratio = (engineSr > 0.0) ? (fileSr / engineSr) : 1.0;
    slot.isLooping = isLoopingAtomic.load(std::memory_order_relaxed);
    slot.active = true;
    slot.startRatio = sampleStartRatioAtomic.load(std::memory_order_relaxed);
    slot.endRatio = sampleEndRatioAtomic.load(std::memory_order_relaxed);
    slot.loopInRatio = loopInRatioAtomic.load(std::memory_order_relaxed);
    slot.loopOutRatio = loopOutRatioAtomic.load(std::memory_order_relaxed);
    slot.activeLoopStartSample = -1;
    slot.nextLoopStartSample = -1;
    slot.cachedLoopCorr = -2.0f;
    slot.cachedXfadeStart = -1;
    slot.cachedXfadeEnd = -1;
    slot.cachedXfadeLen = -1;
    slot.rngState = static_cast<uint32_t>(slot.startOrder * 2654435761u) ^ 0xA5A5F00Du;
    if (slot.rngState == 0) slot.rngState = 0x6D2B79F5u;
    slot.loopCrossfadeMs = loopCrossfadeMsAtomic.load(std::memory_order_relaxed);
    slot.fadeInMs = fadeInMsAtomic.load(std::memory_order_relaxed);
    slot.fadeOutMs = fadeOutMsAtomic.load(std::memory_order_relaxed);
    slot.fadeInCurveType = fadeInCurveAtomic.load(std::memory_order_relaxed);
    slot.fadeOutCurveType = fadeOutCurveAtomic.load(std::memory_order_relaxed);
    slot.rootNote = slot.sample->rootNote;
    slot.triggerMidiNote = -1;
    slot.fineTuneCents = 0.0f;
    slot.bufferSampleRate = fileSr;
    slot.isZoneVoice = false;
    slot.isOneShot = oneShotEnabled.load(std::memory_order_relaxed);
    slot.isMetronome = false;
    slot.gain = 1.0f;

    juce::ADSR::Parameters defaultAdsr;
    defaultAdsr.attack = 0.005f;
    defaultAdsr.decay = 0.1f;
    defaultAdsr.sustain = 1.0f;
    defaultAdsr.release = 0.05f;
    slot.adsr.setSampleRate(engineSr);
    slot.adsr.setParameters(defaultAdsr);
    slot.adsr.noteOn();
}

void AudioEngine::stopPlaybackInternal()
{
    for (auto& slot : voicePool)
    {
        slot.active = false;
        slot.adsr.reset();
    }
    double totalLen = totalDurationAtomic.load(std::memory_order_relaxed);
    stoppedPositionSecs.store(sampleStartRatioAtomic.load(std::memory_order_relaxed) * totalLen, std::memory_order_relaxed);
}

void AudioEngine::processNextAudioBlock(juce::AudioBuffer<float>& outputBuffer, juce::MidiBuffer& midiMessages)
{
    processNextAudioBlock(outputBuffer, nullptr, 0, midiMessages);
}

void AudioEngine::processNextAudioBlock(juce::AudioBuffer<float>& outputBuffer,
                                        juce::AudioBuffer<float>* auxBusBuffers,
                                        int numAuxBuses,
                                        juce::MidiBuffer& /*midiMessages*/)
{
    // 1. Drain Lock-Free Commands
    drainCommandsOnAudioThread();

    // 2. Incoming MIDI note events are cleanly processed in OpenWavAudioProcessor::processBlock

    // 2b. Drain commands immediately so note on events start rendering in the current block
    drainCommandsOnAudioThread();

    // 3. Live Input Processing & Monitoring
    int inChannels = outputBuffer.getNumChannels();
    int numSamples = outputBuffer.getNumSamples();
    bool monitorInput = !inputMuted.load(std::memory_order_relaxed);
    bool listenInput = monitorInput || inputListeningEnabled.load(std::memory_order_relaxed) || recordingActive.load(std::memory_order_relaxed);

    if (inChannels > 0 && numSamples > 0)
    {
        if (listenInput)
        {
            float inputGainDb = inputGainDbAtomic.load(std::memory_order_relaxed);
            if (std::abs(inputGainDb) > 0.05f)
            {
                outputBuffer.applyGain(juce::Decibels::decibelsToGain(inputGainDb));
            }
            bool lowCut = eqLowCutEnabled.load(std::memory_order_relaxed);

            struct BiquadCoeffs
            {
                float b0 { 1.0f }, b1 { 0.0f }, b2 { 0.0f }, a1 { 0.0f }, a2 { 0.0f };
            };

            double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);

            auto calcCoeffs = [fs = engineSr](int type, float f0, float gainDb, float Q) -> BiquadCoeffs {
                BiquadCoeffs c;
                if (fs <= 0.0) return c;
                float clampedF0 = juce::jlimit(10.0f, static_cast<float>(fs) * 0.45f, f0);
                float w0 = 2.0f * juce::MathConstants<float>::pi * clampedF0 / static_cast<float>(fs);
                float cosW = std::cos(w0);
                float sinW = std::sin(w0);
                float alpha = sinW / (2.0f * Q);
                float A = std::pow(10.0f, gainDb / 40.0f);

                float a0 = 1.0f;
                if (type == 0) // Low Cut (80Hz High Pass)
                {
                    c.b0 = (1.0f + cosW) * 0.5f;
                    c.b1 = -(1.0f + cosW);
                    c.b2 = (1.0f + cosW) * 0.5f;
                    a0 = 1.0f + alpha;
                    c.a1 = -2.0f * cosW;
                    c.a2 = 1.0f - alpha;
                }
                else if (type == 1) // Low Shelf
                {
                    float beta = std::sqrt(A) / Q;
                    c.b0 = A * ((A + 1.0f) - (A - 1.0f) * cosW + beta * sinW);
                    c.b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cosW);
                    c.b2 = A * ((A + 1.0f) - (A - 1.0f) * cosW - beta * sinW);
                    a0 = (A + 1.0f) + (A - 1.0f) * cosW + beta * sinW;
                    c.a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cosW);
                    c.a2 = (A + 1.0f) - (A - 1.0f) * cosW - beta * sinW;
                }
                else if (type == 2) // Mid Peak/Bell
                {
                    c.b0 = 1.0f + alpha * A;
                    c.b1 = -2.0f * cosW;
                    c.b2 = 1.0f - alpha * A;
                    a0 = 1.0f + alpha / A;
                    c.a1 = -2.0f * cosW;
                    c.a2 = 1.0f - alpha / A;
                }
                else if (type == 3) // High Shelf
                {
                    float beta = std::sqrt(A) / Q;
                    c.b0 = A * ((A + 1.0f) + (A - 1.0f) * cosW + beta * sinW);
                    c.b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cosW);
                    c.b2 = A * ((A + 1.0f) + (A - 1.0f) * cosW - beta * sinW);
                    a0 = (A + 1.0f) - (A - 1.0f) * cosW + beta * sinW;
                    c.a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cosW);
                    c.a2 = (A + 1.0f) - (A - 1.0f) * cosW - beta * sinW;
                }

                if (std::abs(a0) > 1e-6f)
                {
                    c.b0 /= a0;
                    c.b1 /= a0;
                    c.b2 /= a0;
                    c.a1 /= a0;
                    c.a2 /= a0;
                }
                return c;
            };

            auto processFilter = [numSamples](float* samples, const BiquadCoeffs& c, BiquadState& s) {
                for (int i = 0; i < numSamples; ++i)
                {
                    float x = samples[i];
                    float y = c.b0 * x + c.b1 * s.x1 + c.b2 * s.x2 - c.a1 * s.y1 - c.a2 * s.y2;
                    s.x2 = s.x1;
                    s.x1 = x;
                    s.y2 = s.y1;
                    s.y1 = y;
                    samples[i] = y;
                }
            };

            if (lowCut)
            {
                auto c = calcCoeffs(0, 80.0f, 0.0f, 0.707f);
                for (int ch = 0; ch < inChannels; ++ch)
                    processFilter(outputBuffer.getWritePointer(ch), c, inputFilterStates[0][std::min(ch, 1)]);
            }

            for (int band = 0; band < 9; ++band)
            {
                float f = eqFreqs[band].load(std::memory_order_relaxed);
                float g = eqGains[band].load(std::memory_order_relaxed);
                
                if (std::abs(g) > 0.05f)
                {
                    int filterType = (band == 0) ? 1 : (band == 8 ? 3 : 2);
                    auto c = calcCoeffs(filterType, f, g, 1.414f);
                    for (int ch = 0; ch < inChannels; ++ch)
                        processFilter(outputBuffer.getWritePointer(ch), c, inputFilterStates[1 + band][std::min(ch, 1)]);
                }
            }

            float maxL = outputBuffer.getMagnitude(0, 0, numSamples);
            float maxR = (inChannels >= 2) ? outputBuffer.getMagnitude(1, 0, numSamples) : maxL;
            liveInputLeft.store(maxL, std::memory_order_relaxed);
            liveInputRight.store(maxR, std::memory_order_relaxed);

            // Feed lock-free mono ring buffer for Recorder view live chromatic tuner
            {
                const float* ch0 = outputBuffer.getReadPointer(0);
                const float* ch1 = (inChannels >= 2) ? outputBuffer.getReadPointer(1) : nullptr;
                int wp = tunerWritePosition.load(std::memory_order_relaxed);
                for (int i = 0; i < numSamples; ++i)
                {
                    const float mono = ch1 ? (0.5f * (ch0[i] + ch1[i])) : ch0[i];
                    tunerRingBuffer[static_cast<size_t>(wp & (kTunerRingSize - 1))] = mono;
                    ++wp;
                }
                tunerWritePosition.store(wp & (kTunerRingSize - 1), std::memory_order_release);
            }

            if (recordingActive.load(std::memory_order_relaxed))
            {
                int currentWrite = recordingWritePosition.load(std::memory_order_relaxed);
                int spaceLeft = recordingBuffer.getNumSamples() - currentWrite;
                int toWrite = std::min(numSamples, spaceLeft);

                if (toWrite > 0)
                {
                    auto mode = channelMode.load(std::memory_order_relaxed);
                    if (mode == RecordingChannelMode::MonoLeft)
                    {
                        recordingBuffer.copyFrom(0, currentWrite, outputBuffer, 0, 0, toWrite);
                        recordingBuffer.copyFrom(1, currentWrite, outputBuffer, 0, 0, toWrite);
                    }
                    else if (mode == RecordingChannelMode::MonoRight)
                    {
                        int srcCh = std::min(1, inChannels - 1);
                        recordingBuffer.copyFrom(0, currentWrite, outputBuffer, srcCh, 0, toWrite);
                        recordingBuffer.copyFrom(1, currentWrite, outputBuffer, srcCh, 0, toWrite);
                    }
                    else
                    {
                        for (int ch = 0; ch < recordingBuffer.getNumChannels(); ++ch)
                        {
                            int srcCh = std::min(ch, inChannels - 1);
                            recordingBuffer.copyFrom(ch, currentWrite, outputBuffer, srcCh, 0, toWrite);
                        }
                    }
                    recordingWritePosition.store(currentWrite + toWrite, std::memory_order_relaxed);
                }
                else
                {
                    recordingActive.store(false, std::memory_order_relaxed);
                }
            }
        }
        else
        {
            liveInputLeft.store(0.0f, std::memory_order_relaxed);
            liveInputRight.store(0.0f, std::memory_order_relaxed);
        }
    }

    if (!monitorInput)
    {
        outputBuffer.clear();
    }

    // 4. Render Active Voices (Lock-Free!)
    int outChannels = outputBuffer.getNumChannels();
    if (outChannels <= 0 || numSamples <= 0)
        return;

    float globalGain = gainLevelAtomic.load(std::memory_order_relaxed);
    bool hasActiveVoices = false;
    std::array<bool, MaxOutputBuses> busHasVoices {};
    double latestPreviewPosSec = -1.0;
    uint64_t bestVoiceOrder = 0;
    bool bestMatchesEditor = false;
    const CachedSample* editorSamplePtr = activeEditorSamplePtr.load(std::memory_order_relaxed);

    if (zoneBuffer.getNumChannels() < 2 || zoneBuffer.getNumSamples() < numSamples)
        zoneBuffer.setSize(2, numSamples, false, false, true);
    zoneBuffer.clear();

    for (auto& busBuf : busBuffers)
    {
        if (busBuf.getNumChannels() < 2 || busBuf.getNumSamples() < numSamples)
            busBuf.setSize(2, numSamples, false, false, true);
        busBuf.clear();
    }

    float rackAtk = 0.005f, rackDec = 0.2f, rackSus = 1.0f, rackRel = 0.3f;
    bool hasRackAdsr = performanceRack.getActiveADSREnvelope(rackAtk, rackDec, rackSus, rackRel);
    juce::ADSR::Parameters rackAdsrParams;
    if (hasRackAdsr)
    {
        rackAdsrParams.attack = rackAtk;
        rackAdsrParams.decay = rackDec;
        rackAdsrParams.sustain = rackSus;
        rackAdsrParams.release = rackRel;
    }

    for (auto& slot : voicePool)
    {
        if (!slot.active || slot.sample == nullptr)
            continue;

        if (slot.isZoneVoice && hasRackAdsr)
        {
            slot.adsr.setParameters(rackAdsrParams);
        }

        const auto& voiceBuf = slot.sample->buffer;
        int voiceChannels = voiceBuf.getNumChannels();
        int voiceLength = voiceBuf.getNumSamples();
        if (voiceChannels == 0 || voiceLength == 0)
        {
            slot.active = false;
            continue;
        }

        hasActiveVoices = true;
        const int voiceBusIdx = slot.isZoneVoice ? juce::jlimit(0, MaxOutputBuses - 1, slot.outputBus) : 0;
        if (slot.isZoneVoice)
            busHasVoices[static_cast<size_t>(voiceBusIdx)] = true;

        auto& destBuffer = slot.isZoneVoice ? busBuffers[static_cast<size_t>(voiceBusIdx)] : outputBuffer;
        const int destChannels = destBuffer.getNumChannels();
        const float vPan = slot.isZoneVoice ? juce::jlimit(-1.0f, 1.0f, slot.voicePan) : 0.0f;
        const float vPanL = (vPan > 0.0f) ? (1.0f - vPan) : 1.0f;
        const float vPanR = (vPan < 0.0f) ? (1.0f + vPan) : 1.0f;
        float slotBlockPeak = 0.0f;
        double pos = slot.readPosition;
        double ratio = (slot.ratio > 0.0) ? slot.ratio : 1.0;
        if (slot.isZoneVoice && slot.pitchTrackingEnabled)
            ratio *= pitchBendMultiplierAtomic.load(std::memory_order_relaxed);

        int startSample = static_cast<int>(slot.startRatio * voiceLength);
        int endSample = static_cast<int>(slot.endRatio * voiceLength);
        if (endSample <= startSample) endSample = voiceLength;

        int baseLoopStart = static_cast<int>(slot.loopInRatio * voiceLength);
        int baseLoopEnd = static_cast<int>(slot.loopOutRatio * voiceLength);
        if (baseLoopEnd <= baseLoopStart)
        {
            baseLoopStart = startSample;
            baseLoopEnd = endSample;
        }
        baseLoopStart = juce::jlimit(startSample, std::max(startSample, endSample - 1), baseLoopStart);
        baseLoopEnd   = juce::jlimit(baseLoopStart + 1, std::max(baseLoopStart + 1, endSample), baseLoopEnd);
        int loopLen = baseLoopEnd - baseLoopStart;

        const bool voiceRandLoop = slot.isZoneVoice ? slot.randomLoopEnabled : randomLoopEnabledAtomic.load(std::memory_order_relaxed);
        const bool randLoop = voiceRandLoop
                              && slot.isLooping && !slot.isMetronome
                              && (endSample - startSample) > 128;

        int roamMin = startSample;
        int roamMax = startSample;
        auto pickNextRandomLoopStart = [&](int currentStart) -> int {
            if (roamMax <= roamMin)
                return roamMin;
            uint32_t x = (slot.rngState != 0) ? slot.rngState : 0x9E3779B9u;
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            slot.rngState = x;
            const int span = roamMax - roamMin + 1;
            int candidate = roamMin + static_cast<int>(x % static_cast<uint32_t>(span));
            // Nudge if too close to current window so each pass shifts audibly
            const int minShift = std::min(span / 3, std::max(32, loopLen / 6));
            if (minShift > 0 && std::abs(candidate - currentStart) < minShift)
            {
                candidate = roamMin + ((candidate - roamMin + span / 2) % span);
            }
            return juce::jlimit(roamMin, roamMax, candidate);
        };

        int loopStartSample = baseLoopStart;
        int loopEndSample = baseLoopEnd;
        int nextPassLoopStart = baseLoopStart;

        if (randLoop)
        {
            // Preserve exact loop length if sub-region loop markers exist; otherwise use a 45% window so full samples can roam
            if (!slot.hasCustomLoopPoints && loopLen >= (endSample - startSample) - 32)
            {
                loopLen = std::max(64, static_cast<int>((endSample - startSample) * 0.45));
            }
            loopLen = std::min(loopLen, std::max(64, endSample - startSample));
            roamMin = (baseLoopStart > startSample)
                          ? std::min(baseLoopStart, startSample + (endSample - startSample) / 16)
                          : startSample;
            roamMax = std::max(roamMin, endSample - loopLen);

            if (slot.activeLoopStartSample < 0)
                slot.activeLoopStartSample = juce::jlimit(roamMin, roamMax, baseLoopStart);
            loopStartSample = juce::jlimit(roamMin, roamMax, slot.activeLoopStartSample);
            loopEndSample = std::min(endSample, loopStartSample + loopLen);
            slot.activeLoopStartSample = loopStartSample;

            if (slot.nextLoopStartSample < 0)
                slot.nextLoopStartSample = pickNextRandomLoopStart(loopStartSample);
            nextPassLoopStart = juce::jlimit(roamMin, roamMax, slot.nextLoopStartSample);

            if (voiceLength > 0)
            {
                activeRandomLoopStartAtomic.store(static_cast<double>(loopStartSample) / static_cast<double>(voiceLength), std::memory_order_relaxed);
                activeRandomLoopEndAtomic.store(static_cast<double>(loopEndSample) / static_cast<double>(voiceLength), std::memory_order_relaxed);
            }
        }
        else
        {
            slot.activeLoopStartSample = -1;
            slot.nextLoopStartSample = -1;
        }

        // Loop crossfade length & mode:
        // Prefer phase-locked pre-loop crossfading (blending [loopEnd - xfade .. loopEnd] with
        // [loopStart - xfade .. loopStart] and wrapping cleanly to loopStart) whenever pre-loop
        // lead-in audio exists so loop length and waveform phase stay 100% intact (no comb-filtering
        // or timbre jump on SF2 / sustained sampler loops).
        double bufSr = (slot.bufferSampleRate > 0.0) ? slot.bufferSampleRate : 44100.0;
        int xfadeLen = 0;
        bool usePreLoopXfade = false;
        if (slot.isLooping && loopLen >= 64)
        {
            int desiredXfade = static_cast<int>((slot.loopCrossfadeMs / 1000.0) * bufSr);
            if (desiredXfade == 0)
            {
                if (randLoop)
                    desiredXfade = static_cast<int>(0.015 * bufSr);
                else if (slot.isZoneVoice && !slot.matchesEditorSample)
                    desiredXfade = static_cast<int>(0.005 * bufSr);
            }

            const int availablePreRoll = std::max(0, loopStartSample - startSample);
            if (!randLoop && availablePreRoll >= 16 && desiredXfade > 0)
            {
                usePreLoopXfade = true;
                xfadeLen = std::min(desiredXfade, std::min(loopLen / 2, availablePreRoll));
            }
            else
            {
                xfadeLen = std::min(desiredXfade, loopLen / 2);
            }
        }

        // Compute/cache normalized waveform correlation across the crossfade window once per voice
        // so crossfade weights maintain exact 0 dB loudness for both phase-locked tonal loops (r ~ 1)
        // and evolving/uncorrelated pad or string loops (r ~ 0).
        float xfadeCorr = 0.0f;
        if (slot.isLooping && xfadeLen > 0)
        {
            if (slot.cachedLoopCorr < -1.5f
                || slot.cachedXfadeStart != loopStartSample
                || slot.cachedXfadeEnd != loopEndSample
                || slot.cachedXfadeLen != xfadeLen)
            {
                const int outBase = std::max(0, loopEndSample - xfadeLen);
                const int inBase = usePreLoopXfade
                    ? std::max(0, loopStartSample - xfadeLen)
                    : std::max(0, (randLoop ? nextPassLoopStart : loopStartSample));
                const int probeSteps = std::min(64, xfadeLen);
                double dotAB = 0.0, energyA = 0.0, energyB = 0.0;
                for (int p = 0; p < probeSteps; ++p)
                {
                    const int k = (probeSteps > 1) ? ((p * (xfadeLen - 1)) / (probeSteps - 1)) : 0;
                    const int idxA = juce::jlimit(0, voiceLength - 1, outBase + k);
                    const int idxB = juce::jlimit(0, voiceLength - 1, inBase + k);
                    const double sa = static_cast<double>(voiceBuf.getSample(0, idxA));
                    const double sb = static_cast<double>(voiceBuf.getSample(0, idxB));
                    dotAB += sa * sb;
                    energyA += sa * sa;
                    energyB += sb * sb;
                }
                const double denom = std::sqrt(energyA * energyB);
                slot.cachedLoopCorr = (denom > 1e-9)
                    ? juce::jlimit(0.0f, 1.0f, static_cast<float>(dotAB / denom))
                    : 0.5f;
                slot.cachedXfadeStart = loopStartSample;
                slot.cachedXfadeEnd = loopEndSample;
                slot.cachedXfadeLen = xfadeLen;
            }
            xfadeCorr = slot.cachedLoopCorr;
        }

        if (pos < startSample) pos = startSample;

        bool hasAdsr = !slot.isMetronome;

        int fadeInSamples = static_cast<int>((slot.fadeInMs / 1000.0) * bufSr);
        int fadeOutSamples = static_cast<int>((slot.fadeOutMs / 1000.0) * bufSr);

        auto evalFadeCurve = [](float t, int type) -> float {
            t = juce::jlimit(0.0f, 1.0f, t);
            if (type == 1) return std::sin(t * juce::MathConstants<float>::halfPi);
            if (type == 2) return t * t;
            return t;
        };

        auto getInterpolatedSample = [&](int ch, double readPos) -> float {
            if (readPos < 0.0) readPos = 0.0;
            if (readPos >= voiceLength - 1)
                return voiceBuf.getSample(ch, voiceLength - 1);
            int i1 = static_cast<int>(readPos);
            int i2 = std::min(i1 + 1, voiceLength - 1);
            float f = static_cast<float>(readPos - i1);
            float v1 = voiceBuf.getSample(ch, i1);
            float v2 = voiceBuf.getSample(ch, i2);
            return v1 + f * (v2 - v1);
        };

        for (int i = 0; i < numSamples; ++i)
        {
            float envVal = hasAdsr ? slot.adsr.getNextSample() : 1.0f;
            bool adsrActive = hasAdsr ? slot.adsr.isActive() : true;
            int boundarySample = slot.isLooping ? loopEndSample : endSample;

            if (pos >= boundarySample || !adsrActive)
            {
                if (slot.isLooping && loopLen > 0 && adsrActive)
                {
                    double overshoot = pos - loopEndSample;
                    if (randLoop)
                    {
                        loopStartSample = nextPassLoopStart;
                        loopEndSample = std::min(endSample, loopStartSample + loopLen);
                        slot.activeLoopStartSample = loopStartSample;
                        slot.nextLoopStartSample = pickNextRandomLoopStart(loopStartSample);
                        nextPassLoopStart = slot.nextLoopStartSample;
                        if (voiceLength > 0)
                        {
                            activeRandomLoopStartAtomic.store(static_cast<double>(loopStartSample) / static_cast<double>(voiceLength), std::memory_order_relaxed);
                            activeRandomLoopEndAtomic.store(static_cast<double>(loopEndSample) / static_cast<double>(voiceLength), std::memory_order_relaxed);
                        }
                    }
                    pos = usePreLoopXfade
                        ? (loopStartSample + overshoot)
                        : (loopStartSample + xfadeLen + overshoot);
                    if (pos >= loopEndSample) pos = loopStartSample;
                }
                else
                {
                    slot.active = false;
                    break;
                }
            }

            double curPos = pos;
            if (curPos >= voiceLength) curPos = voiceLength - 1;

            float fadeGain = 1.0f;
            if (fadeInSamples > 0 && curPos >= startSample && curPos < (startSample + fadeInSamples))
            {
                if (!slot.isLooping || curPos < loopStartSample || loopStartSample > startSample)
                {
                    float t = static_cast<float>((curPos - startSample) / fadeInSamples);
                    fadeGain *= evalFadeCurve(t, slot.fadeInCurveType);
                }
            }
            if (fadeOutSamples > 0 && curPos <= endSample && curPos > (endSample - fadeOutSamples))
            {
                if (!slot.isLooping || loopEndSample < endSample)
                {
                    float t = static_cast<float>((endSample - curPos) / fadeOutSamples);
                    fadeGain *= evalFadeCurve(t, slot.fadeOutCurveType);
                }
            }

            float voiceVol = globalGain * slot.gain * envVal * fadeGain;

            if (slot.isLooping && xfadeLen > 0 && curPos >= (loopEndSample - xfadeLen))
            {
                double delta = curPos - (loopEndSample - xfadeLen);
                float u = static_cast<float>(juce::jlimit(0.0, 1.0, delta / static_cast<double>(xfadeLen)));
                float s = 0.5f - 0.5f * std::cos(u * juce::MathConstants<float>::pi);
                float a = 1.0f - s;
                float b = s;
                float normInv = 1.0f / std::sqrt(std::max(1e-6f, a * a + b * b + 2.0f * xfadeCorr * a * b));
                float wOut = a * normInv;
                float wIn = b * normInv;

                double inPos = usePreLoopXfade
                    ? (static_cast<double>(loopStartSample - xfadeLen) + delta)
                    : (static_cast<double>(randLoop ? nextPassLoopStart : loopStartSample) + delta);
                if (inPos < 0.0) inPos = 0.0;
                if (inPos >= voiceLength) inPos = voiceLength - 1;

                for (int ch = 0; ch < destChannels; ++ch)
                {
                    int srcCh = std::min(ch, voiceChannels - 1);
                    float sOut = getInterpolatedSample(srcCh, curPos);
                    float sIn = getInterpolatedSample(srcCh, inPos);
                    float sampleVal = (sOut * wOut + sIn * wIn) * voiceVol * (ch == 0 ? vPanL : vPanR);
                    destBuffer.addSample(ch, i, sampleVal);
                    float absVal = std::abs(sampleVal);
                    if (absVal > slotBlockPeak) slotBlockPeak = absVal;
                }
            }
            else
            {
                for (int ch = 0; ch < destChannels; ++ch)
                {
                    int srcCh = std::min(ch, voiceChannels - 1);
                    float sampleVal = getInterpolatedSample(srcCh, curPos) * voiceVol * (ch == 0 ? vPanL : vPanR);
                    destBuffer.addSample(ch, i, sampleVal);
                    float absVal = std::abs(sampleVal);
                    if (absVal > slotBlockPeak) slotBlockPeak = absVal;
                }
            }

            pos += ratio;
        }

        slot.readPosition = pos;

        if (slot.isZoneVoice && slot.rackSlotIndex >= 0 && slot.rackSlotIndex < MaxSamplerRackSlots && slotBlockPeak > 0.0f)
        {
            const size_t rIdx = static_cast<size_t>(slot.rackSlotIndex);
            if (slotBlockPeak > rackSlotPeakAtomic[rIdx].load(std::memory_order_relaxed))
                rackSlotPeakAtomic[rIdx].store(slotBlockPeak, std::memory_order_relaxed);
        }

        if (!slot.isMetronome && slot.active)
        {
            const bool matchesDisplayed = (!slot.isZoneVoice)
                || (editorSamplePtr != nullptr && slot.sample.get() == editorSamplePtr)
                || slot.matchesEditorSample;

            if ((matchesDisplayed && !bestMatchesEditor)
                || (matchesDisplayed == bestMatchesEditor && slot.startOrder >= bestVoiceOrder))
            {
                const double voiceSr = (slot.bufferSampleRate > 0.0)
                    ? slot.bufferSampleRate
                    : ((slot.sample != nullptr && slot.sample->sampleRate > 0.0)
                        ? slot.sample->sampleRate
                        : engineSampleRateAtomic.load(std::memory_order_relaxed));
                if (voiceSr > 0.0)
                {
                    latestPreviewPosSec = slot.readPosition / voiceSr;
                    bestVoiceOrder = slot.startOrder;
                    bestMatchesEditor = matchesDisplayed;
                }
            }
        }
    }

    // 5. Update Real-Time Telemetry Atomics
    isPlayingAtomic.store(hasActiveVoices, std::memory_order_relaxed);
    if (!hasActiveVoices || !randomLoopEnabledAtomic.load(std::memory_order_relaxed))
    {
        activeRandomLoopStartAtomic.store(-1.0, std::memory_order_relaxed);
        activeRandomLoopEndAtomic.store(-1.0, std::memory_order_relaxed);
    }
    if (latestPreviewPosSec >= 0.0)
    {
        currentPositionAtomic.store(latestPreviewPosSec, std::memory_order_relaxed);
    }
    else if (!hasActiveVoices)
    {
        currentPositionAtomic.store(stoppedPositionSecs.load(std::memory_order_relaxed), std::memory_order_relaxed);
    }

    // 6. Process Reverb & Performance Effects Rack on Main Bus (Bus 0) if enabled
    if (busSendToFxRackAtomic[0].load(std::memory_order_relaxed))
    // Render external in-memory sampler instances (e.g. TinySoundFont SF2 rack slots)
    // BEFORE sampler reverb, Performance/FX Rack, and 8-bus mixer strips.
    if (onRenderPreFxInstruments)
    {
        if (onRenderPreFxInstruments(busBuffers[0], busBuffers.data() + 1, MaxOutputBuses - 1))
            busHasVoices[0] = true;
    }

    {
        float revAmount = samplerReverbAmount.load(std::memory_order_relaxed);
        if (revAmount > 0.001f && busBuffers[0].getNumChannels() >= 2 && busHasVoices[0])
        {
            reverbParams.roomSize = 0.4f + revAmount * 0.5f;
            reverbParams.damping = 0.5f;
            reverbParams.wetLevel = revAmount * 0.5f;
            reverbParams.dryLevel = 1.0f - (revAmount * 0.2f);
            reverbParams.width = 1.0f;
            reverbDSP.setParameters(reverbParams);
            reverbDSP.processStereo(busBuffers[0].getWritePointer(0), busBuffers[0].getWritePointer(1), numSamples);
        }

        performanceRack.process(busBuffers[0]);
    }

    // 7. Apply 8-Bus Mixer Strips (Mute / Solo / Gain / Pan) & Route to Multi-Outputs
    bool anySolo = false;
    for (int b = 0; b < MaxOutputBuses; ++b)
    {
        if (busSoloAtomic[static_cast<size_t>(b)].load(std::memory_order_relaxed))
        {
            anySolo = true;
            break;
        }
    }

    const bool foldInactive = foldInactiveBusesToMainAtomic.load(std::memory_order_relaxed);
    const bool masterMuted = masterMixerMuteAtomic.load(std::memory_order_relaxed);
    const float masterDb = masterMixerGainDbAtomic.load(std::memory_order_relaxed);
    const float masterLin = masterMuted ? 0.0f : ((masterDb <= -59.5f) ? 0.0f : juce::Decibels::decibelsToGain(masterDb));
    const float masterPan = juce::jlimit(-1.0f, 1.0f, masterMixerPanAtomic.load(std::memory_order_relaxed));
    const float masterGainL = masterLin * (masterPan > 0.0f ? (1.0f - masterPan) : 1.0f);
    const float masterGainR = masterLin * (masterPan < 0.0f ? (1.0f + masterPan) : 1.0f);

    for (int b = 0; b < MaxOutputBuses; ++b)
    {
        const size_t idx = static_cast<size_t>(b);
        auto& bBuf = busBuffers[idx];
        const bool audible = !masterMuted
            && !busMuteAtomic[idx].load(std::memory_order_relaxed)
            && (!anySolo || busSoloAtomic[idx].load(std::memory_order_relaxed));

        if (!audible)
        {
            bBuf.clear(0, numSamples);
        }
        else
        {
            const float db = busGainDbAtomic[idx].load(std::memory_order_relaxed);
            const float lin = (db <= -59.5f) ? 0.0f : juce::Decibels::decibelsToGain(db);
            const float pan = juce::jlimit(-1.0f, 1.0f, busPanAtomic[idx].load(std::memory_order_relaxed));
            const float gL = lin * (pan > 0.0f ? (1.0f - pan) : 1.0f);
            const float gR = lin * (pan < 0.0f ? (1.0f + pan) : 1.0f);
            if (std::abs(gL - 1.0f) > 0.0001f)
                bBuf.applyGain(0, 0, numSamples, gL);
            if (bBuf.getNumChannels() >= 2 && std::abs(gR - 1.0f) > 0.0001f)
                bBuf.applyGain(1, 0, numSamples, gR);
        }

        const float pkL = bBuf.getMagnitude(0, 0, numSamples);
        const float pkR = (bBuf.getNumChannels() >= 2) ? bBuf.getMagnitude(1, 0, numSamples) : pkL;
        float prevL = busPeakLeftAtomic[idx].load(std::memory_order_relaxed);
        if (pkL > prevL)
            busPeakLeftAtomic[idx].store(pkL, std::memory_order_relaxed);
        float prevR = busPeakRightAtomic[idx].load(std::memory_order_relaxed);
        if (pkR > prevR)
            busPeakRightAtomic[idx].store(pkR, std::memory_order_relaxed);

        if (b == 0)
        {
            for (int ch = 0; ch < outChannels; ++ch)
            {
                int srcCh = std::min(ch, bBuf.getNumChannels() - 1);
                outputBuffer.addFrom(ch, 0, bBuf, srcCh, 0, numSamples);
            }
        }
        else
        {
            const int auxIdx = b - 1;
            const bool hasHostBus = (auxBusBuffers != nullptr
                                     && auxIdx >= 0 && auxIdx < numAuxBuses
                                     && auxBusBuffers[auxIdx].getNumChannels() > 0
                                     && auxBusBuffers[auxIdx].getNumSamples() >= numSamples);
            if (hasHostBus)
            {
                auto& destAux = auxBusBuffers[auxIdx];
                const int auxChs = destAux.getNumChannels();
                for (int ch = 0; ch < auxChs; ++ch)
                {
                    int srcCh = std::min(ch, bBuf.getNumChannels() - 1);
                    destAux.addFrom(ch, 0, bBuf, srcCh, 0, numSamples, ch == 0 ? masterGainL : masterGainR);
                }
            }
            else if (foldInactive)
            {
                for (int ch = 0; ch < outChannels; ++ch)
                {
                    int srcCh = std::min(ch, bBuf.getNumChannels() - 1);
                    outputBuffer.addFrom(ch, 0, bBuf, srcCh, 0, numSamples);
                }
            }
        }
    }

    // 8. Apply Master Fader / Pan / Mute to Main Output & Update Master Peak Meters
    if (masterMuted)
    {
        outputBuffer.clear(0, numSamples);
    }
    else
    {
        if (std::abs(masterGainL - 1.0f) > 0.0001f)
            outputBuffer.applyGain(0, 0, numSamples, masterGainL);
        if (outChannels >= 2 && std::abs(masterGainR - 1.0f) > 0.0001f)
            outputBuffer.applyGain(1, 0, numSamples, masterGainR);
    }

    // Mix independent Editor preview voice (completely separate from main transport)
    if (editorPreviewPlaying.load(std::memory_order_relaxed) && outChannels > 0 && numSamples > 0)
    {
        const juce::ScopedTryLock sl(editorPreviewLock);
        if (sl.isLocked() && editorPreviewBuffer.getNumSamples() > 1)
        {
            const int srcTotal = editorPreviewBuffer.getNumSamples();
            const int srcCh = editorPreviewBuffer.getNumChannels();
            const int startS = juce::jlimit(0, srcTotal - 1, editorPreviewStart.load(std::memory_order_relaxed));
            const int endS = juce::jlimit(startS + 1, srcTotal, editorPreviewEnd.load(std::memory_order_relaxed));
            const bool loop = editorPreviewLoop.load(std::memory_order_relaxed);
            const double engSr = std::max(1000.0, engineSampleRateAtomic.load(std::memory_order_relaxed));
            const double rateRatio = (editorPreviewSampleRate > 0.0 ? editorPreviewSampleRate : engSr) / engSr;

            double pos = editorPreviewPos.load(std::memory_order_relaxed);
            const float* srcL = editorPreviewBuffer.getReadPointer(0);
            const float* srcR = (srcCh >= 2) ? editorPreviewBuffer.getReadPointer(1) : srcL;
            float* dstL = outputBuffer.getWritePointer(0);
            float* dstR = (outChannels >= 2) ? outputBuffer.getWritePointer(1) : nullptr;

            bool stillPlaying = true;
            for (int i = 0; i < numSamples; ++i)
            {
                if (pos >= static_cast<double>(endS))
                {
                    if (loop)
                        pos = static_cast<double>(startS) + std::fmod(pos - static_cast<double>(startS),
                                                                      static_cast<double>(std::max(1, endS - startS)));
                    else
                    {
                        stillPlaying = false;
                        break;
                    }
                }
                const int idx0 = juce::jlimit(0, srcTotal - 1, static_cast<int>(pos));
                const int idx1 = std::min(srcTotal - 1, idx0 + 1);
                const float frac = static_cast<float>(pos - static_cast<double>(idx0));
                const float sL = srcL[idx0] + (srcL[idx1] - srcL[idx0]) * frac;
                dstL[i] += sL;
                if (dstR != nullptr)
                {
                    const float sR = srcR[idx0] + (srcR[idx1] - srcR[idx0]) * frac;
                    dstR[i] += sR;
                }
                pos += rateRatio;
            }

            editorPreviewPos.store(pos, std::memory_order_relaxed);
            if (!stillPlaying)
                editorPreviewPlaying.store(false, std::memory_order_relaxed);
        }
    }

    // Mix independent per-lane Recorder transport voices
    if (outChannels > 0 && numSamples > 0)
    {
        const double engSr = std::max(1000.0, engineSampleRateAtomic.load(std::memory_order_relaxed));
        float* dstL = outputBuffer.getWritePointer(0);
        float* dstR = (outChannels >= 2) ? outputBuffer.getWritePointer(1) : nullptr;

        for (auto& lv : lanePreviewVoices)
        {
            if (!lv.playing.load(std::memory_order_relaxed))
                continue;
            const juce::ScopedTryLock sl(lv.lock);
            if (!sl.isLocked() || lv.buffer.getNumSamples() <= 1)
                continue;

            const int srcTotal = lv.buffer.getNumSamples();
            const int srcCh = lv.buffer.getNumChannels();
            const int startS = juce::jlimit(0, srcTotal - 1, lv.start.load(std::memory_order_relaxed));
            const int endS = juce::jlimit(startS + 1, srcTotal, lv.end.load(std::memory_order_relaxed));
            const double rateRatio = (lv.sampleRate > 0.0 ? lv.sampleRate : engSr) / engSr;

            double pos = lv.pos.load(std::memory_order_relaxed);
            const float* srcL = lv.buffer.getReadPointer(0);
            const float* srcR = (srcCh >= 2) ? lv.buffer.getReadPointer(1) : srcL;

            bool stillPlaying = true;
            for (int i = 0; i < numSamples; ++i)
            {
                if (pos >= static_cast<double>(endS))
                {
                    stillPlaying = false;
                    break;
                }
                const int idx0 = juce::jlimit(0, srcTotal - 1, static_cast<int>(pos));
                const int idx1 = std::min(srcTotal - 1, idx0 + 1);
                const float frac = static_cast<float>(pos - static_cast<double>(idx0));
                dstL[i] += srcL[idx0] + (srcL[idx1] - srcL[idx0]) * frac;
                if (dstR != nullptr)
                    dstR[i] += srcR[idx0] + (srcR[idx1] - srcR[idx0]) * frac;
                pos += rateRatio;
            }

            lv.pos.store(pos, std::memory_order_relaxed);
            if (!stillPlaying)
                lv.playing.store(false, std::memory_order_relaxed);
        }
    }

    const float mainPkL = outputBuffer.getMagnitude(0, 0, numSamples);
    const float mainPkR = (outChannels >= 2) ? outputBuffer.getMagnitude(1, 0, numSamples) : mainPkL;
    if (mainPkL > masterPeakLeftAtomic.load(std::memory_order_relaxed))
        masterPeakLeftAtomic.store(mainPkL, std::memory_order_relaxed);
    if (mainPkR > masterPeakRightAtomic.load(std::memory_order_relaxed))
        masterPeakRightAtomic.store(mainPkR, std::memory_order_relaxed);
}

void AudioEngine::preloadSampleFiles(const std::vector<juce::File>& files)
{
    if (isShuttingDown.load(std::memory_order_acquire))
        return;

    activePreloadThreads.fetch_add(1, std::memory_order_relaxed);
    std::thread([this, files, token = engineAliveToken]() {
        struct ThreadExitGuard {
            std::atomic<int>& counter;
            ~ThreadExitGuard() { counter.fetch_sub(1, std::memory_order_relaxed); }
        } guard { activePreloadThreads };

        for (const auto& file : files)
        {
            if (!token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
                break;

            if (!file.existsAsFile()) continue;

            juce::String filePath = file.getFullPathName();

            {
                const juce::ScopedLock sl(cacheLock);
                auto it = sampleCache.find(filePath);
                if (it != sampleCache.end() && it->second != nullptr && it->second->buffer.getNumSamples() > 0)
                {
                    continue;
                }
            }

            if (!token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
                break;

            std::unique_ptr<juce::AudioFormatReader> reader = createAudioReaderForFile(file);
            if (reader != nullptr && reader->lengthInSamples > 0 && reader->numChannels > 0)
            {
                int metaRoot = -1;
                seedLoopSettingsFromMetadataIfUnset(filePath, reader.get(), &metaRoot);

                auto cached = std::make_shared<CachedSample>();
                cached->sampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
                cached->rootNote = (metaRoot >= 0 && metaRoot <= 127) ? metaRoot : getRootNoteFromWavSmplHeader(file);
                if (cached->rootNote < 0 || cached->rootNote > 127) cached->rootNote = 60;
                cached->buffer.setSize(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
                reader->read(&cached->buffer, 0, static_cast<int>(reader->lengthInSamples), 0, true, true);

                if (!token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
                    break;

                const juce::ScopedLock sl(cacheLock);
                while (sampleCache.size() >= 320)
                    sampleCache.erase(sampleCache.begin());
                sampleCache[filePath] = cached;
            }
        }
    }).detach();
}

void AudioEngine::putSampleInCache(const juce::String& filePath, double sampleRate, const juce::AudioBuffer<float>& buf)
{
    const juce::ScopedLock sl(cacheLock);
    while (sampleCache.size() >= 320)
        sampleCache.erase(sampleCache.begin());
    auto cached = std::make_shared<CachedSample>();
    cached->sampleRate = sampleRate;
    cached->buffer.makeCopyOf(buf);
    cached->rootNote = 60;
    sampleCache[filePath] = cached;
}

bool AudioEngine::getCachedSampleCopy(const juce::String& filePath, juce::AudioBuffer<float>& destBuffer, double& sampleRate) const
{
    const juce::ScopedLock sl(cacheLock);
    auto it = sampleCache.find(filePath);
    if (it != sampleCache.end() && it->second != nullptr && it->second->buffer.getNumSamples() > 0)
    {
        destBuffer.makeCopyOf(it->second->buffer);
        sampleRate = it->second->sampleRate;
        return true;
    }
    return false;
}

void AudioEngine::playZoneVoice(const juce::File& file, int triggerMidiNote, int rootNote, float fineTuneCents, float gainDb, float velocity,
                               float attackSec, float decaySec, float sustainLevel, float releaseSec, bool isOneShot, bool isLooping,
                               bool updateEditorUi, int outputBus, int rackSlotIndex, float voicePan,
                               const SampleEditSettings* explicitEditSettings,
                               int pitchTrackingOverride,
                               int randomLoopOverride,
                               bool useExplicitOneShot)
{
    juce::String filePath = file.getFullPathName();
    if (filePath.isEmpty()) return;

    std::shared_ptr<CachedSample> cached;
    bool matchesEditor = false;

    {
        const juce::ScopedLock sl(uiDataLock);
        matchesEditor = (currentFile == file);
    }

    {
        const juce::ScopedLock sl(cacheLock);
        auto it = sampleCache.find(filePath);
        if (it != sampleCache.end())
        {
            cached = it->second;
        }
    }

    if (cached == nullptr || cached->buffer.getNumSamples() == 0)
    {
        if (!file.existsAsFile()) return;

        std::unique_ptr<juce::AudioFormatReader> reader = createAudioReaderForFile(file);
        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels <= 0) return;

        seedLoopSettingsFromMetadataIfUnset(filePath, reader.get(), nullptr);

        cached = std::make_shared<CachedSample>();
        cached->sampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
        cached->rootNote = rootNote;
        cached->buffer.setSize(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
        reader->read(&cached->buffer, 0, static_cast<int>(reader->lengthInSamples), 0, true, true);

        const juce::ScopedLock sl(cacheLock);
        while (sampleCache.size() >= 320)
            sampleCache.erase(sampleCache.begin());
        sampleCache[filePath] = cached;
    }

    if (cached == nullptr || cached->buffer.getNumSamples() == 0) return;

    float effectiveAttack = attackSec;
    float effectiveDecay = decaySec;
    float effectiveSustain = sustainLevel;
    float effectiveRelease = releaseSec;

    float rackAtk, rackDec, rackSus, rackRel;
    if (performanceRack.getActiveADSREnvelope(rackAtk, rackDec, rackSus, rackRel))
    {
        effectiveAttack = rackAtk;
        effectiveDecay = rackDec;
        effectiveSustain = rackSus;
        effectiveRelease = rackRel;
    }

    EngineCommand cmd;
    cmd.type = EngineCommandType::PlayZoneVoice;
    cmd.sampleData = cached;
    cmd.intVal1 = triggerMidiNote;
    cmd.intVal2 = rootNote;
    cmd.floatVal1 = fineTuneCents;
    cmd.floatVal2 = velocity * std::pow(10.0f, gainDb / 20.0f);
    cmd.floatVal3 = effectiveAttack;
    cmd.floatVal4 = effectiveDecay;
    cmd.floatVal5 = effectiveSustain;
    cmd.floatVal6 = effectiveRelease;
    cmd.boolVal1 = isLooping;
    cmd.boolVal2 = useExplicitOneShot ? isOneShot : (isOneShot || oneShotEnabled.load(std::memory_order_relaxed));
    cmd.boolVal3 = (explicitEditSettings == nullptr) && matchesEditor;
    cmd.pitchTrackingEnabled = (pitchTrackingOverride >= 0) ? (pitchTrackingOverride != 0) : pitchTrackingEnabled.load(std::memory_order_relaxed);
    cmd.randomLoopEnabled = (randomLoopOverride >= 0) ? (randomLoopOverride != 0) : randomLoopEnabledAtomic.load(std::memory_order_relaxed);
    cmd.outputBus = juce::jlimit(0, MaxOutputBuses - 1, outputBus);
    cmd.rackSlotIndex = rackSlotIndex;
    cmd.voicePan = juce::jlimit(-1.0f, 1.0f, voicePan);
    if (explicitEditSettings != nullptr)
    {
        cmd.editSettings = *explicitEditSettings;
    }
    else if (matchesEditor)
    {
        cmd.editSettings.sampleStartRatio = sampleStartRatioAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.sampleEndRatio = sampleEndRatioAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.loopInRatio = loopInRatioAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.loopOutRatio = loopOutRatioAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.loopCrossfadeMs = loopCrossfadeMsAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.fadeInMs = fadeInMsAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.fadeOutMs = fadeOutMsAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.fadeInCurveType = fadeInCurveAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.fadeOutCurveType = fadeOutCurveAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.loopMarkersSet = loopMarkersSetAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.isLooping = isLoopingAtomic.load(std::memory_order_relaxed);
    }
    else
    {
        const juce::ScopedLock sl(cacheLock);
        auto itSettings = perSampleEditSettings.find(filePath);
        if (itSettings != perSampleEditSettings.end())
            cmd.editSettings = itSettings->second;
    }
    pushCommand(cmd);

    if (updateEditorUi)
    {
        juce::MessageManager::callAsync([this, token = engineAliveToken, triggerMidiNote, file, cached]() {
            if (!token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
                return;
            syncUiToPlayedSample(file, cached);
            int sliceIdx = (triggerMidiNote >= 36 && triggerMidiNote < 100) ? (triggerMidiNote - 36) : -1;
            listeners.call([sliceIdx](AudioEngineListener& l) {
                l.activeSliceTriggered(sliceIdx);
            });
        });
    }
}

void AudioEngine::stopZoneVoice(int triggerMidiNote, int rackSlotIndex)
{
    EngineCommand cmd;
    cmd.type = EngineCommandType::StopZoneVoice;
    cmd.intVal1 = triggerMidiNote;
    cmd.rackSlotIndex = rackSlotIndex;
    pushCommand(cmd);
}

float AudioEngine::consumeRackSlotPeak(int slotIdx)
{
    if (slotIdx >= 0 && slotIdx < MaxSamplerRackSlots)
        return rackSlotPeakAtomic[static_cast<size_t>(slotIdx)].exchange(0.0f, std::memory_order_relaxed);
    return 0.0f;
}

void AudioEngine::stopAllZoneVoices(bool immediateCut)
{
    EngineCommand cmd;
    cmd.type = EngineCommandType::StopAllZoneVoices;
    cmd.boolVal1 = immediateCut;
    pushCommand(cmd);
}

void AudioEngine::stopAllVoices()
{
    stop();
    stopAllZoneVoices(true);
}

void AudioEngine::triggerNoteOn(int midiNoteNumber, float velocity)
{
    if (!midiInputEnabled.load(std::memory_order_relaxed))
        return;

    std::shared_ptr<CachedSample> master;
    juce::File playedFile;
    bool usingFallbackSynth = false;
    {
        const juce::ScopedLock sl(uiDataLock);
        master = currentMasterSample;
        playedFile = currentFile;
    }

    if (master == nullptr || master->buffer.getNumSamples() == 0)
    {
        master = defaultMidiSynthSample;
        usingFallbackSynth = true;
    }

    if (master == nullptr || master->buffer.getNumSamples() == 0)
        return;

    float effectiveGain = juce::jlimit(0.0f, 1.0f, velocity);

    EngineCommand cmd;
    cmd.type = EngineCommandType::PlayZoneVoice;
    cmd.sampleData = master;
    cmd.intVal1 = midiNoteNumber;
    cmd.intVal2 = master->rootNote;
    cmd.floatVal1 = 0.0f;
    cmd.floatVal2 = effectiveGain;
    cmd.floatVal3 = 0.005f;
    cmd.floatVal4 = 0.1f;
    cmd.floatVal5 = 1.0f;
    cmd.floatVal6 = usingFallbackSynth ? 0.18f : 0.08f;
    cmd.boolVal1 = usingFallbackSynth ? false : isLoopingAtomic.load(std::memory_order_relaxed);
    cmd.boolVal2 = usingFallbackSynth ? false : oneShotEnabled.load(std::memory_order_relaxed);
    cmd.boolVal3 = !usingFallbackSynth;
    cmd.outputBus = defaultSamplerBusAtomic.load(std::memory_order_relaxed);
    if (!usingFallbackSynth)
    {
        cmd.editSettings.sampleStartRatio = sampleStartRatioAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.sampleEndRatio = sampleEndRatioAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.loopInRatio = loopInRatioAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.loopOutRatio = loopOutRatioAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.loopCrossfadeMs = loopCrossfadeMsAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.fadeInMs = fadeInMsAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.fadeOutMs = fadeOutMsAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.fadeInCurveType = fadeInCurveAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.fadeOutCurveType = fadeOutCurveAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.loopMarkersSet = loopMarkersSetAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.isLooping = isLoopingAtomic.load(std::memory_order_relaxed);
    }
    pushCommand(cmd);

    juce::MessageManager::callAsync([this, token = engineAliveToken, usingFallbackSynth, playedFile, master] {
        if (!token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
            return;
        if (usingFallbackSynth)
            syncUiToSynthSample("__builtin_midi_synth__", master);
        else if (playedFile.existsAsFile())
            syncUiToPlayedSample(playedFile, master);
        listeners.call([](AudioEngineListener& l) { l.playbackStateChanged(true); });
    });
}

void AudioEngine::triggerMidiAuditionNoteOn(int midiNoteNumber, float velocity)
{
    std::shared_ptr<CachedSample> sampleToUse;
    juce::File playedFile;
    bool usingFallbackSynth = false;
    {
        const juce::ScopedLock sl(uiDataLock);
        if (currentMasterSample != nullptr && currentMasterSample->buffer.getNumSamples() > 0)
        {
            const double sr = currentMasterSample->sampleRate > 0.0 ? currentMasterSample->sampleRate : 44100.0;
            const double durSec = static_cast<double>(currentMasterSample->buffer.getNumSamples()) / sr;
            const bool inSampler = isLoadedInSampler.load(std::memory_order_relaxed);
            const bool hasCustomSustainLoop = loopMarkersSetAtomic.load(std::memory_order_relaxed);
            // Avoid pitching long unmapped stems/drum loops across polyphonic MIDI files unless explicitly loaded in Sampler
            if (inSampler || hasCustomSustainLoop || durSec <= 4.0)
            {
                sampleToUse = currentMasterSample;
                playedFile = currentFile;
            }
        }
    }

    if (sampleToUse == nullptr || sampleToUse->buffer.getNumSamples() == 0)
    {
        sampleToUse = defaultMidiSynthSample;
        usingFallbackSynth = true;
    }

    if (sampleToUse == nullptr || sampleToUse->buffer.getNumSamples() == 0)
        return;

    const float effectiveGain = juce::jlimit(0.0f, 1.0f, velocity);

    EngineCommand cmd;
    cmd.type = EngineCommandType::PlayZoneVoice;
    cmd.sampleData = sampleToUse;
    cmd.intVal1 = midiNoteNumber;
    cmd.intVal2 = sampleToUse->rootNote;
    cmd.floatVal1 = 0.0f;
    cmd.floatVal2 = effectiveGain;
    cmd.floatVal3 = 0.005f;
    cmd.floatVal4 = 0.12f;
    cmd.floatVal5 = 0.92f;
    cmd.floatVal6 = 0.18f;
    cmd.boolVal1 = usingFallbackSynth ? false : (loopMarkersSetAtomic.load(std::memory_order_relaxed) && isLoopingAtomic.load(std::memory_order_relaxed));
    cmd.boolVal2 = false; // Always honor MIDI Note-Off during .mid file audition
    cmd.boolVal3 = !usingFallbackSynth;
    cmd.outputBus = defaultSamplerBusAtomic.load(std::memory_order_relaxed);
    if (!usingFallbackSynth)
    {
        cmd.editSettings.sampleStartRatio = sampleStartRatioAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.sampleEndRatio = sampleEndRatioAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.loopInRatio = loopInRatioAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.loopOutRatio = loopOutRatioAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.loopCrossfadeMs = loopCrossfadeMsAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.fadeInMs = fadeInMsAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.fadeOutMs = fadeOutMsAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.fadeInCurveType = fadeInCurveAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.fadeOutCurveType = fadeOutCurveAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.loopMarkersSet = loopMarkersSetAtomic.load(std::memory_order_relaxed);
        cmd.editSettings.isLooping = cmd.boolVal1;
    }
    pushCommand(cmd);

    juce::MessageManager::callAsync([this, token = engineAliveToken, usingFallbackSynth, playedFile, sampleToUse] {
        if (!token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
            return;
        if (usingFallbackSynth)
            syncUiToSynthSample("__builtin_midi_synth__", sampleToUse);
        else if (playedFile.existsAsFile())
            syncUiToPlayedSample(playedFile, sampleToUse);
    });
}

void AudioEngine::triggerNoteOff(int midiNoteNumber)
{
    EngineCommand cmd;
    cmd.type = EngineCommandType::StopZoneVoice;
    cmd.intVal1 = midiNoteNumber;
    pushCommand(cmd);
}

bool AudioEngine::loadFile(const juce::File& audioFile, bool autoPlay, bool isSamplerSample)
{
    cancelPendingHoverAudition();

    if (audioFile.hasFileExtension("mid;midi"))
    {
        ++currentLoadId;
        loadInProgress.store(false, std::memory_order_release);
        EngineCommand stopCmd;
        stopCmd.type = EngineCommandType::Stop;
        pushCommand(stopCmd);
        lastNotifiedPlayingState = false;
        listeners.call([](AudioEngineListener& l) { l.playbackStateChanged(false); });
        if (autoPlay && onMidiFileAudition)
            onMidiFileAudition(audioFile);
        return true;
    }

    isLoadedInSampler.store(isSamplerSample, std::memory_order_relaxed);

    // Fast Path A: Requested file is ALREADY the active master sample in memory -> zero-latency cut-off & restart!
    {
        std::shared_ptr<CachedSample> existingMaster;
        bool needsUiSync = false;
        {
            const juce::ScopedLock sl(uiDataLock);
            if (loadedMasterFile == audioFile && currentMasterSample != nullptr && currentMasterSample->buffer.getNumSamples() > 0)
            {
                existingMaster = currentMasterSample;
                currentFile = audioFile;
                activeEditorSamplePtr.store(currentMasterSample.get(), std::memory_order_relaxed);
                loadInProgress.store(false, std::memory_order_relaxed);
                needsUiSync = (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0
                               || cachedWaveformPeaks.numPoints == 0
                               || lastNotifiedSampleId != audioFile.getFullPathName());
                lastNotifiedSampleId = audioFile.getFullPathName();
            }
        }
        if (existingMaster != nullptr)
        {
            applyEditSettingsAtomicsForFile(audioFile.getFullPathName());
            stoppedPositionSecs.store(0.0, std::memory_order_relaxed);

            if (autoPlay)
            {
                restartPlayback();
            }
            else
            {
                stop();
            }

            if (needsUiSync)
            {
                syncUiToPlayedSample(audioFile, existingMaster);
            }
            else
            {
                listeners.call([fp = audioFile.getFullPathName()](AudioEngineListener& l) {
                    l.sampleLoaded(fp);
                });
            }
            return true;
        }
    }

    const juce::String filePath = audioFile.getFullPathName();

    // Fast Path B: Requested file is ALREADY in sampleCache -> cut off old audio & start new audio IMMEDIATELY!
    std::shared_ptr<CachedSample> cachedSample;
    {
        const juce::ScopedLock sl(cacheLock);
        auto it = sampleCache.find(filePath);
        if (it != sampleCache.end() && it->second != nullptr && it->second->buffer.getNumSamples() > 0)
        {
            cachedSample = it->second;
        }
    }

    if (cachedSample != nullptr)
    {
        currentFile = audioFile;
        loadInProgress.store(false, std::memory_order_release);
        auto loadId = ++currentLoadId;

        applyEditSettingsAtomicsForFile(filePath);
        stoppedPositionSecs.store(0.0, std::memory_order_relaxed);

        const double fileSampleRate = cachedSample->sampleRate;
        const int numSamples = cachedSample->buffer.getNumSamples();
        const int numChannels = cachedSample->buffer.getNumChannels();

        {
            const juce::ScopedLock sl(uiDataLock);
            currentMasterSample = cachedSample;
            loadedMasterFile = audioFile;
            currentFileSampleRateAtomic.store(fileSampleRate, std::memory_order_relaxed);
            numChannelsAtomic.store(numChannels, std::memory_order_relaxed);

            double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
            if (engineSr <= 0.0) engineSr = 44100.0;
            double ratio = (engineSr > 0.0) ? (fileSampleRate / engineSr) : 1.0;
            double totalLen = (numSamples / ratio) / engineSr;
            totalDurationAtomic.store(totalLen, std::memory_order_relaxed);
        }

        if (autoPlay)
        {
            EngineCommand cmd;
            cmd.type = EngineCommandType::RestartPreview;
            cmd.sampleData = cachedSample;
            pushCommand(cmd);
            lastNotifiedPlayingState = true;
            listeners.call([](AudioEngineListener& l) { l.playbackStateChanged(true); });
        }
        else
        {
            EngineCommand stopCmd;
            stopCmd.type = EngineCommandType::Stop;
            pushCommand(stopCmd);

            EngineCommand loadCmd;
            loadCmd.type = EngineCommandType::LoadPreviewSample;
            loadCmd.sampleData = cachedSample;
            loadCmd.boolVal1 = false;
            pushCommand(loadCmd);
            lastNotifiedPlayingState = false;
            listeners.call([](AudioEngineListener& l) { l.playbackStateChanged(false); });
        }

        // Update UI waveform peaks & edit buffers asynchronously without re-triggering audio
        std::thread([this, audioFile, loadId, cachedSample, fileSampleRate, numSamples, numChannels, token = engineAliveToken]() {
            if (!token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
                return;
            if (loadId != currentLoadId.load(std::memory_order_relaxed))
                return;

            WaveformPeaks peaks;
            peaks.numChannels = numChannels;
            peaks.numPoints = 2048;
            peaks.minLeft.resize(2048, 0.0f);
            peaks.maxLeft.resize(2048, 0.0f);
            peaks.minRight.resize(2048, 0.0f);
            peaks.maxRight.resize(2048, 0.0f);

            for (int p = 0; p < 2048; ++p)
            {
                int sStart = static_cast<int>((static_cast<double>(p) / 2048.0) * numSamples);
                int sEnd = static_cast<int>((static_cast<double>(p + 1) / 2048.0) * numSamples);
                sEnd = juce::jlimit(sStart + 1, numSamples, sEnd);
                int numRead = sEnd - sStart;

                auto rL = cachedSample->buffer.findMinMax(0, sStart, numRead);
                peaks.minLeft[p] = rL.getStart();
                peaks.maxLeft[p] = rL.getEnd();

                if (numChannels >= 2)
                {
                    auto rR = cachedSample->buffer.findMinMax(1, sStart, numRead);
                    peaks.minRight[p] = rR.getStart();
                    peaks.maxRight[p] = rR.getEnd();
                }
                else
                {
                    peaks.minRight[p] = peaks.minLeft[p];
                    peaks.maxRight[p] = peaks.maxLeft[p];
                }
            }

            if (loadId != currentLoadId.load(std::memory_order_relaxed) || !token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
                return;

            juce::MessageManager::callAsync([this, token, audioFile, loadId, cachedSample, fileSampleRate, peaks = std::move(peaks)]() mutable {
                if (!token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
                    return;
                if (loadId != currentLoadId.load(std::memory_order_relaxed))
                    return;

                thumbnail.setSource(new juce::FileInputSource(audioFile));

                {
                    const juce::ScopedLock sl(uiDataLock);
                    const juce::String fpKey = audioFile.getFullPathName();
                    if (fpKey.isNotEmpty())
                    {
                        if (waveformPeaksCache.size() >= 128 && waveformPeaksCache.find(fpKey) == waveformPeaksCache.end())
                            waveformPeaksCache.erase(waveformPeaksCache.begin());
                        waveformPeaksCache[fpKey] = peaks;
                    }
                    cachedWaveformPeaks = std::move(peaks);
                    lastNotifiedSampleId = fpKey;
                    activeEditorSamplePtr.store(cachedSample.get(), std::memory_order_relaxed);

                    double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
                    if (engineSr <= 0.0) engineSr = 44100.0;
                    double ratio = (engineSr > 0.0) ? (fileSampleRate / engineSr) : 1.0;

                    loadedVoice = std::make_shared<AudioVoice>();
                    loadedVoice->buffer.makeCopyOf(cachedSample->buffer);
                    loadedVoice->ratio = ratio;
                    loadedVoice->rootNote = cachedSample->rootNote;
                    loadedVoice->bufferSampleRate = fileSampleRate;

                    originalEditBuffer.makeCopyOf(cachedSample->buffer);
                    originalEditSampleRate = fileSampleRate;
                    originalSnapshotValid = true;
                }

                listeners.call([fp = audioFile.getFullPathName()](AudioEngineListener& l) {
                    l.sampleLoaded(fp);
                });
            });
        }).detach();

        return true;
    }

    // Path C: Uncached file on disk.
    // If a disk read for this EXACT file is already in flight, coalesce instead of spawning duplicate loads!
    if (currentFile == audioFile && loadInProgress.load(std::memory_order_acquire))
    {
        pendingAutoPlay.store(autoPlay, std::memory_order_relaxed);
        EngineCommand stopCmd;
        stopCmd.type = EngineCommandType::Stop;
        pushCommand(stopCmd);
        return true;
    }

    // Immediately silence any previous playback before starting disk read!
    {
        EngineCommand stopCmd;
        stopCmd.type = EngineCommandType::Stop;
        pushCommand(stopCmd);
    }

    currentFile = audioFile;
    pendingAutoPlay.store(autoPlay, std::memory_order_relaxed);
    loadInProgress.store(true, std::memory_order_release);
    auto loadId = ++currentLoadId;

    applyEditSettingsAtomicsForFile(filePath);
    stoppedPositionSecs.store(0.0, std::memory_order_relaxed);

    std::thread([this, audioFile, loadId, token = engineAliveToken]() {
        auto clearInProgressIfCurrent = [this, loadId]() {
            if (loadId == currentLoadId.load(std::memory_order_relaxed))
                loadInProgress.store(false, std::memory_order_release);
        };

        if (!token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
            return;
        if (loadId != currentLoadId.load(std::memory_order_relaxed))
            return;

        juce::String fp = audioFile.getFullPathName();
        std::unique_ptr<juce::AudioFormatReader> reader = createAudioReaderForFile(audioFile);
        if (reader == nullptr || loadId != currentLoadId.load(std::memory_order_relaxed))
        {
            clearInProgressIfCurrent();
            return;
        }

        double fileSampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
        int64_t numSamples64 = reader->lengthInSamples;
        int numChannels = static_cast<int>(reader->numChannels);

        if (numSamples64 <= 0 || numSamples64 > 0x7FFFFFFF || numChannels <= 0)
        {
            clearInProgressIfCurrent();
            return;
        }

        int numSamples = static_cast<int>(numSamples64);
        int rootNoteVal = -1;
        const bool seededLoopMeta = seedLoopSettingsFromMetadataIfUnset(fp, reader.get(), &rootNoteVal);
        if (rootNoteVal < 0 || rootNoteVal > 127)
            rootNoteVal = getRootNoteFromWavSmplHeader(audioFile);
        if (rootNoteVal < 0 || rootNoteVal > 127) rootNoteVal = 60;

        if (seededLoopMeta && loadId == currentLoadId.load(std::memory_order_relaxed))
        {
            applyEditSettingsAtomicsForFile(fp);
        }

        if (loadId != currentLoadId.load(std::memory_order_relaxed))
            return;

        auto sampleData = std::make_shared<CachedSample>();
        sampleData->sampleRate = fileSampleRate;
        sampleData->rootNote = rootNoteVal;
        sampleData->buffer.setSize(numChannels, numSamples);
        reader->read(&sampleData->buffer, 0, numSamples, 0, true, true);

        float loadMaxPeak = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto range = sampleData->buffer.findMinMax(ch, 0, numSamples);
            float peak = std::max(std::abs(range.getStart()), std::abs(range.getEnd()));
            if (peak > loadMaxPeak)
                loadMaxPeak = peak;
        }
        if (loadMaxPeak > 1.0f)
        {
            sampleData->buffer.applyGain(1.0f / loadMaxPeak);
        }

        if (numSamples <= static_cast<int>(fileSampleRate * 15.0))
        {
            const juce::ScopedLock sl(cacheLock);
            while (sampleCache.size() >= 320)
                sampleCache.erase(sampleCache.begin());
            sampleCache[fp] = sampleData;
        }

        bool audioStartedEarly = false;
        if (loadId == currentLoadId.load(std::memory_order_relaxed) &&
            !isShuttingDown.load(std::memory_order_relaxed) &&
            pendingAutoPlay.load(std::memory_order_relaxed))
        {
            {
                const juce::ScopedLock sl(uiDataLock);
                currentMasterSample = sampleData;
                currentFileSampleRateAtomic.store(fileSampleRate, std::memory_order_relaxed);
                numChannelsAtomic.store(numChannels, std::memory_order_relaxed);

                double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
                if (engineSr <= 0.0) engineSr = 44100.0;
                double ratio = (engineSr > 0.0) ? (fileSampleRate / engineSr) : 1.0;
                double totalLen = (numSamples / ratio) / engineSr;
                totalDurationAtomic.store(totalLen, std::memory_order_relaxed);
                stoppedPositionSecs.store(0.0, std::memory_order_relaxed);
            }

            EngineCommand cmd;
            cmd.type = EngineCommandType::RestartPreview;
            cmd.sampleData = sampleData;
            pushCommand(cmd);
            audioStartedEarly = true;
        }

        WaveformPeaks peaks;
        peaks.numChannels = numChannels;
        peaks.numPoints = 2048;
        peaks.minLeft.resize(2048, 0.0f);
        peaks.maxLeft.resize(2048, 0.0f);
        peaks.minRight.resize(2048, 0.0f);
        peaks.maxRight.resize(2048, 0.0f);

        for (int p = 0; p < 2048; ++p)
        {
            int sStart = static_cast<int>((static_cast<double>(p) / 2048.0) * numSamples);
            int sEnd = static_cast<int>((static_cast<double>(p + 1) / 2048.0) * numSamples);
            sEnd = juce::jlimit(sStart + 1, numSamples, sEnd);
            int numRead = sEnd - sStart;

            auto rL = sampleData->buffer.findMinMax(0, sStart, numRead);
            peaks.minLeft[p] = rL.getStart();
            peaks.maxLeft[p] = rL.getEnd();

            if (numChannels >= 2)
            {
                auto rR = sampleData->buffer.findMinMax(1, sStart, numRead);
                peaks.minRight[p] = rR.getStart();
                peaks.maxRight[p] = rR.getEnd();
            }
            else
            {
                peaks.minRight[p] = peaks.minLeft[p];
                peaks.maxRight[p] = peaks.maxLeft[p];
            }
        }

        if (loadId != currentLoadId.load(std::memory_order_relaxed) || !token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
            return;

        juce::MessageManager::callAsync([this, token, audioFile, loadId, sampleData, fileSampleRate, audioStartedEarly, peaks = std::move(peaks)]() mutable {
            if (!token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
                return;
            if (loadId != currentLoadId.load(std::memory_order_relaxed))
                return;

            thumbnail.setSource(new juce::FileInputSource(audioFile));
            const bool shouldAutoPlay = pendingAutoPlay.load(std::memory_order_relaxed);

            {
                const juce::ScopedLock sl(uiDataLock);
                const juce::String fpKey = audioFile.getFullPathName();
                if (fpKey.isNotEmpty())
                {
                    if (waveformPeaksCache.size() >= 128 && waveformPeaksCache.find(fpKey) == waveformPeaksCache.end())
                        waveformPeaksCache.erase(waveformPeaksCache.begin());
                    waveformPeaksCache[fpKey] = peaks;
                }
                currentMasterSample = sampleData;
                loadedMasterFile = audioFile;
                lastNotifiedSampleId = fpKey;
                activeEditorSamplePtr.store(sampleData.get(), std::memory_order_relaxed);
                loadInProgress.store(false, std::memory_order_release);
                cachedWaveformPeaks = std::move(peaks);
                currentFileSampleRateAtomic.store(fileSampleRate, std::memory_order_relaxed);
                numChannelsAtomic.store(sampleData->buffer.getNumChannels(), std::memory_order_relaxed);

                double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
                if (engineSr <= 0.0) engineSr = 44100.0;
                double ratio = (engineSr > 0.0) ? (fileSampleRate / engineSr) : 1.0;
                double totalLen = (sampleData->buffer.getNumSamples() / ratio) / engineSr;
                totalDurationAtomic.store(totalLen, std::memory_order_relaxed);
                if (!audioStartedEarly)
                    stoppedPositionSecs.store(0.0, std::memory_order_relaxed);

                loadedVoice = std::make_shared<AudioVoice>();
                loadedVoice->buffer.makeCopyOf(sampleData->buffer);
                loadedVoice->ratio = ratio;
                loadedVoice->rootNote = sampleData->rootNote;
                loadedVoice->bufferSampleRate = fileSampleRate;

                originalEditBuffer.makeCopyOf(sampleData->buffer);
                originalEditSampleRate = fileSampleRate;
                originalSnapshotValid = true;
            }

            if (shouldAutoPlay)
            {
                if (!audioStartedEarly)
                {
                    EngineCommand cmd;
                    cmd.type = EngineCommandType::RestartPreview;
                    cmd.sampleData = sampleData;
                    pushCommand(cmd);
                }
                lastNotifiedPlayingState = true;
            }
            else
            {
                if (audioStartedEarly)
                {
                    EngineCommand stopCmd;
                    stopCmd.type = EngineCommandType::Stop;
                    pushCommand(stopCmd);
                }
                EngineCommand cmd;
                cmd.type = EngineCommandType::LoadPreviewSample;
                cmd.sampleData = sampleData;
                cmd.boolVal1 = false;
                pushCommand(cmd);
                lastNotifiedPlayingState = false;
            }

            listeners.call([fp2 = audioFile.getFullPathName(), shouldAutoPlay](AudioEngineListener& l) {
                l.sampleLoaded(fp2);
                l.playbackStateChanged(shouldAutoPlay);
            });
        });
    }).detach();

    return true;
}

bool AudioEngine::loadAudioBuffer(const juce::String& displayName, const juce::AudioBuffer<float>& buffer, double sampleRate, int rootNote, bool isSamplerSample)
{
    if (buffer.getNumSamples() == 0 || buffer.getNumChannels() == 0)
        return false;

    stop();

    if (sampleRate <= 0.0)
        sampleRate = 44100.0;

    int numChannels = buffer.getNumChannels();
    int numSamples = buffer.getNumSamples();

    auto sampleData = std::make_shared<CachedSample>();
    sampleData->sampleRate = sampleRate;
    sampleData->rootNote = rootNote;
    sampleData->buffer.makeCopyOf(buffer);

    WaveformPeaks peaks;
    peaks.numChannels = numChannels;
    peaks.numPoints = std::min(1024, numSamples);
    peaks.minLeft.resize(static_cast<size_t>(peaks.numPoints));
    peaks.maxLeft.resize(static_cast<size_t>(peaks.numPoints));
    peaks.minRight.resize(static_cast<size_t>(peaks.numPoints));
    peaks.maxRight.resize(static_cast<size_t>(peaks.numPoints));

    int blockSize = numSamples / peaks.numPoints;
    if (blockSize <= 0) blockSize = 1;

    for (int p = 0; p < peaks.numPoints; ++p)
    {
        int sStart = p * blockSize;
        int numRead = std::min(blockSize, numSamples - sStart);
        if (numRead <= 0) break;

        auto rL = sampleData->buffer.findMinMax(0, sStart, numRead);
        peaks.minLeft[static_cast<size_t>(p)] = rL.getStart();
        peaks.maxLeft[static_cast<size_t>(p)] = rL.getEnd();

        if (numChannels >= 2)
        {
            auto rR = sampleData->buffer.findMinMax(1, sStart, numRead);
            peaks.minRight[static_cast<size_t>(p)] = rR.getStart();
            peaks.maxRight[static_cast<size_t>(p)] = rR.getEnd();
        }
        else
        {
            peaks.minRight[static_cast<size_t>(p)] = peaks.minLeft[static_cast<size_t>(p)];
            peaks.maxRight[static_cast<size_t>(p)] = peaks.maxLeft[static_cast<size_t>(p)];
        }
    }

    double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
    if (engineSr <= 0.0) engineSr = 44100.0;
    double ratio = (engineSr > 0.0) ? (sampleRate / engineSr) : 1.0;
    double totalLen = (numSamples / ratio) / engineSr;

    {
        const juce::ScopedLock sl(uiDataLock);
        currentMasterSample = sampleData;
        loadedMasterFile = juce::File();
        loadInProgress.store(false, std::memory_order_relaxed);
        cachedWaveformPeaks = std::move(peaks);
        currentFileSampleRateAtomic.store(sampleRate, std::memory_order_relaxed);
        numChannelsAtomic.store(numChannels, std::memory_order_relaxed);
        totalDurationAtomic.store(totalLen, std::memory_order_relaxed);
        stoppedPositionSecs.store(0.0, std::memory_order_relaxed);
        sampleStartRatioAtomic.store(0.0, std::memory_order_relaxed);
        sampleEndRatioAtomic.store(1.0, std::memory_order_relaxed);

        loadedVoice = std::make_shared<AudioVoice>();
        loadedVoice->buffer.makeCopyOf(sampleData->buffer);
        loadedVoice->ratio = ratio;
        loadedVoice->rootNote = rootNote;
        loadedVoice->bufferSampleRate = sampleRate;

        // Snapshot this independent slice buffer for non-destructive revert!
        originalEditBuffer.makeCopyOf(sampleData->buffer);
        originalEditSampleRate = sampleRate;
        originalSnapshotValid = true;
        lastNotifiedSampleId = displayName;
        activeEditorSamplePtr.store(sampleData.get(), std::memory_order_relaxed);
        isLoadedInSampler.store(isSamplerSample, std::memory_order_relaxed);
    }

    EngineCommand cmd;
    cmd.type = EngineCommandType::LoadPreviewSample;
    cmd.sampleData = sampleData;
    cmd.boolVal1 = false;
    pushCommand(cmd);

    listeners.call([displayName](AudioEngineListener& l) {
        l.sampleLoaded(displayName);
        l.playbackStateChanged(false);
    });

    return true;
}

void AudioEngine::play()
{
    double currentRatio = sampleStartRatioAtomic.load(std::memory_order_relaxed);
    double totalLen = totalDurationAtomic.load(std::memory_order_relaxed);
    double stoppedPos = stoppedPositionSecs.load(std::memory_order_relaxed);
    if (totalLen > 0.0)
    {
        double r = stoppedPos / totalLen;
        if (r >= currentRatio && r < sampleEndRatioAtomic.load(std::memory_order_relaxed))
            currentRatio = r;
    }

    EngineCommand cmd;
    cmd.type = EngineCommandType::Play;
    cmd.doubleVal1 = currentRatio;
    pushCommand(cmd);

    listeners.call([](AudioEngineListener& l) {
        l.playbackStateChanged(true);
    });
    lastNotifiedPlayingState = true;
}

void AudioEngine::pause()
{
    cancelPendingHoverAudition();

    EngineCommand cmd;
    cmd.type = EngineCommandType::Pause;
    pushCommand(cmd);

    lastNotifiedPlayingState = false;
    listeners.call([](AudioEngineListener& l) { l.playbackStateChanged(false); });
}

void AudioEngine::stop()
{
    cancelPendingHoverAudition();
    ++currentLoadId; // Immediately cancel any active or pending background load tasks!
    loadInProgress.store(false, std::memory_order_release);
    stoppedPositionSecs.store(0.0, std::memory_order_relaxed);
    double totalLen = totalDurationAtomic.load(std::memory_order_relaxed);
    stoppedPositionSecs.store(sampleStartRatioAtomic.load(std::memory_order_relaxed) * totalLen, std::memory_order_relaxed);

    EngineCommand cmd;
    cmd.type = EngineCommandType::Stop;
    pushCommand(cmd);

    lastNotifiedPlayingState = false;
    listeners.call([](AudioEngineListener& l) { l.playbackStateChanged(false); });
    if (onStopped)
        onStopped();
}

void AudioEngine::restartPlayback()
{
    cancelPendingHoverAudition();
    if (loadInProgress.exchange(false, std::memory_order_acq_rel))
    {
        ++currentLoadId; // Cancel any pending uncached disk load
    }
    stoppedPositionSecs.store(0.0, std::memory_order_relaxed);
    sampleStartRatioAtomic.store(0.0, std::memory_order_relaxed);

    EngineCommand cmd;
    cmd.type = EngineCommandType::RestartPreview;
    {
        const juce::ScopedLock sl(uiDataLock);
        cmd.sampleData = currentMasterSample;
    }
    pushCommand(cmd);

    lastNotifiedPlayingState = true;
    listeners.call([](AudioEngineListener& l) {
        l.playbackStateChanged(true);
    });
}

void AudioEngine::auditionFile(const juce::File& audioFile)
{
    if (audioFile.hasFileExtension("mid;midi"))
    {
        cancelPendingHoverAudition();
        ++currentLoadId;
        loadInProgress.store(false, std::memory_order_release);
        EngineCommand cmd;
        cmd.type = EngineCommandType::Stop;
        pushCommand(cmd);
        lastNotifiedPlayingState = false;
        listeners.call([](AudioEngineListener& l) { l.playbackStateChanged(false); });
        if (onMidiFileAudition)
            onMidiFileAudition(audioFile);
        return;
    }

    if (onStopped)
        onStopped();
    loadFile(audioFile, true, false);
}

void AudioEngine::cancelPendingHoverAudition()
{
    hoverCancelGeneration.fetch_add(1, std::memory_order_acq_rel);
    const juce::ScopedLock sl(hoverLock);
    pendingHoverFile = juce::File();
    hoverProcessedSeq = hoverRequestSeq;
}

void AudioEngine::auditionHover(const juce::File& audioFile)
{
    const juce::String filePath = audioFile.getFullPathName();
    if (isShuttingDown.load(std::memory_order_acquire) || filePath.isEmpty())
        return;

    if (audioFile.hasFileExtension("mid;midi"))
    {
        cancelPendingHoverAudition();
        EngineCommand cmd;
        cmd.type = EngineCommandType::Stop;
        pushCommand(cmd);
        lastNotifiedPlayingState = false;
        listeners.call([](AudioEngineListener& l) { l.playbackStateChanged(false); });
        if (onMidiFileAudition)
            onMidiFileAudition(audioFile);
        return;
    }

    if (onStopped)
        onStopped();

    isLoadedInSampler.store(false, std::memory_order_relaxed);
    sampleStartRatioAtomic.store(0.0, std::memory_order_relaxed);
    sampleEndRatioAtomic.store(1.0, std::memory_order_relaxed);
    stoppedPositionSecs.store(0.0, std::memory_order_relaxed);

    // 1. Zero-latency synchronous trigger if already master sample or in sampleCache
    std::shared_ptr<CachedSample> cachedSample;
    {
        const juce::ScopedLock sl(uiDataLock);
        if (loadedMasterFile == audioFile && currentMasterSample != nullptr && currentMasterSample->buffer.getNumSamples() > 0)
        {
            cachedSample = currentMasterSample;
        }
    }

    if (cachedSample == nullptr)
    {
        const juce::ScopedLock sl(cacheLock);
        auto it = sampleCache.find(filePath);
        if (it != sampleCache.end() && it->second != nullptr && it->second->buffer.getNumSamples() > 0)
        {
            cachedSample = it->second;
        }
    }

    if (cachedSample != nullptr)
    {
        cancelPendingHoverAudition();
        if (loadInProgress.exchange(false, std::memory_order_acq_rel))
            ++currentLoadId;

        const double fileSampleRate = cachedSample->sampleRate;
        const int numSamples = cachedSample->buffer.getNumSamples();
        const int numChannels = cachedSample->buffer.getNumChannels();

        {
            const juce::ScopedLock sl(uiDataLock);
            currentMasterSample = cachedSample;
            if (loadedMasterFile != audioFile)
                loadedMasterFile = juce::File();
            currentFile = audioFile;
            currentFileSampleRateAtomic.store(fileSampleRate, std::memory_order_relaxed);
            numChannelsAtomic.store(numChannels, std::memory_order_relaxed);

            double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
            if (engineSr <= 0.0) engineSr = 44100.0;
            double ratio = (engineSr > 0.0) ? (fileSampleRate / engineSr) : 1.0;
            double totalLen = (numSamples / ratio) / engineSr;
            totalDurationAtomic.store(totalLen, std::memory_order_relaxed);
        }

        EngineCommand cmd;
        cmd.type = EngineCommandType::RestartPreview;
        cmd.sampleData = cachedSample;
        pushCommand(cmd);

        activeEditorSamplePtr.store(cachedSample.get(), std::memory_order_relaxed);
        juce::MessageManager::callAsync([this, token = engineAliveToken, audioFile, cachedSample]() {
            if (!token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
                return;
            syncUiToPlayedSample(audioFile, cachedSample);
        });
        return;
    }

    // 2. Uncached on disk: hand off non-blockingly to dedicated high-priority hoverWorker
    // (never sends a premature Stop command and never waits on MessageManager::callAsync!)
    if (loadInProgress.exchange(false, std::memory_order_acq_rel))
        ++currentLoadId;

    {
        const juce::ScopedLock sl(hoverLock);
        pendingHoverFile = audioFile;
        ++hoverRequestSeq;
    }
    hoverWakeEvent.signal();
}

void AudioEngine::runHoverAuditionLoop()
{
    uint32_t lastPushMs = 0;

    while (!hoverWorker.threadShouldExit() && !isShuttingDown.load(std::memory_order_acquire))
    {
        juce::File fileToLoad;
        uint64_t seq = 0;
        uint64_t cancelGen = 0;

        {
            const juce::ScopedLock sl(hoverLock);
            if (hoverRequestSeq != hoverProcessedSeq)
            {
                fileToLoad = pendingHoverFile;
                seq = hoverRequestSeq;
                hoverProcessedSeq = seq;
                cancelGen = hoverCancelGeneration.load(std::memory_order_acquire);
            }
        }

        if (fileToLoad == juce::File())
        {
            hoverWakeEvent.wait(50);
            continue;
        }

        const juce::String fp = fileToLoad.getFullPathName();
        std::shared_ptr<CachedSample> sampleData;
        bool isFullFileRead = false;

        {
            const juce::ScopedLock sl(cacheLock);
            auto it = sampleCache.find(fp);
            if (it != sampleCache.end() && it->second != nullptr && it->second->buffer.getNumSamples() > 0)
            {
                sampleData = it->second;
                isFullFileRead = true;
            }
        }

        if (sampleData == nullptr)
        {
            std::unique_ptr<juce::AudioFormatReader> reader = createAudioReaderForFile(fileToLoad);
            if (reader == nullptr)
                continue;

            const double fileSampleRate = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
            const int64_t totalLength64 = reader->lengthInSamples;
            const int numChannels = static_cast<int>(reader->numChannels);
            if (totalLength64 <= 0 || numChannels <= 0)
                continue;

            // Cap uncached hover preview decode at 15 seconds so even huge multi-minute stems decode quickly
            const int64_t maxPreviewFrames = static_cast<int64_t>(fileSampleRate * 15.0);
            const int numSamples = static_cast<int>(std::min<int64_t>(totalLength64, std::min<int64_t>(maxPreviewFrames, 0x3FFFFFFF)));
            isFullFileRead = (numSamples == totalLength64);

            int rootNoteVal = getRootNoteFromWavSmplHeader(fileToLoad);
            if (rootNoteVal < 0 || rootNoteVal > 127) rootNoteVal = 60;

            auto loaded = std::make_shared<CachedSample>();
            loaded->sampleRate = fileSampleRate;
            loaded->rootNote = rootNoteVal;
            loaded->buffer.setSize(numChannels, numSamples, false, true, true);

            bool abortedMidRead = false;
            const bool isUncompressedPcm = fileToLoad.hasFileExtension("wav");
            if (isUncompressedPcm && numSamples > 131072)
            {
                constexpr int chunkSize = 65536;
                int offset = 0;
                while (offset < numSamples)
                {
                    if (hoverWorker.threadShouldExit() || isShuttingDown.load(std::memory_order_acquire) ||
                        hoverCancelGeneration.load(std::memory_order_acquire) != cancelGen)
                    {
                        abortedMidRead = true;
                        break;
                    }
                    if (offset > 0)
                    {
                        const juce::ScopedLock sl(hoverLock);
                        if (hoverRequestSeq != seq)
                        {
                            abortedMidRead = true;
                            break;
                        }
                    }
                    const int toRead = std::min(chunkSize, numSamples - offset);
                    reader->read(&loaded->buffer, offset, toRead, offset, true, true);
                    offset += toRead;
                }
            }
            else
            {
                // Read compressed formats (MP3, FLAC, OGG, AIFF/AIFC, M4A, CAF, AAC) sequentially without mid-stream seeks
                reader->read(&loaded->buffer, 0, numSamples, 0, true, true);
            }

            if (abortedMidRead)
                continue;

            float loadMaxPeak = 0.0f;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto range = loaded->buffer.findMinMax(ch, 0, numSamples);
                float peak = std::max(std::abs(range.getStart()), std::abs(range.getEnd()));
                if (peak > loadMaxPeak)
                    loadMaxPeak = peak;
            }
            if (loadMaxPeak > 1.0f)
            {
                loaded->buffer.applyGain(1.0f / loadMaxPeak);
            }

            if (isFullFileRead && numSamples <= static_cast<int>(fileSampleRate * 10.0))
            {
                const juce::ScopedLock sl(cacheLock);
                while (sampleCache.size() >= 320)
                    sampleCache.erase(sampleCache.begin());
                sampleCache[fp] = loaded;
            }

            sampleData = std::move(loaded);
        }

        if (hoverCancelGeneration.load(std::memory_order_acquire) != cancelGen ||
            isShuttingDown.load(std::memory_order_acquire))
        {
            continue;
        }

        bool isLatestRequest = true;
        {
            const juce::ScopedLock sl(hoverLock);
            isLatestRequest = (hoverRequestSeq == seq);
        }

        const uint32_t nowMs = juce::Time::getMillisecondCounter();
        if (!isLatestRequest && (nowMs - lastPushMs) < 22)
            continue;

        lastPushMs = nowMs;

        const double fileSr = sampleData->sampleRate;
        const int nFrames = sampleData->buffer.getNumSamples();
        const int nCh = sampleData->buffer.getNumChannels();

        {
            const juce::ScopedLock sl(uiDataLock);
            currentMasterSample = sampleData;
            if (loadedMasterFile != fileToLoad)
                loadedMasterFile = juce::File();
            currentFile = fileToLoad;
            currentFileSampleRateAtomic.store(fileSr, std::memory_order_relaxed);
            numChannelsAtomic.store(nCh, std::memory_order_relaxed);

            double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
            if (engineSr <= 0.0) engineSr = 44100.0;
            double ratio = (engineSr > 0.0) ? (fileSr / engineSr) : 1.0;
            double totalLen = (nFrames / ratio) / engineSr;
            totalDurationAtomic.store(totalLen, std::memory_order_relaxed);
        }

        EngineCommand cmd;
        cmd.type = EngineCommandType::RestartPreview;
        cmd.sampleData = sampleData;
        pushCommand(cmd);

        juce::MessageManager::callAsync([this, token = engineAliveToken, fileToLoad, sampleData]() {
            if (!token->load(std::memory_order_acquire) || isShuttingDown.load(std::memory_order_relaxed))
                return;
            syncUiToPlayedSample(fileToLoad, sampleData);
        });
    }
}

void AudioEngine::syncUiToPlayedSample(const juce::File& audioFile, const std::shared_ptr<CachedSample>& cached)
{
    if (cached == nullptr || cached->buffer.getNumSamples() == 0 || !audioFile.existsAsFile())
        return;

    activeEditorSamplePtr.store(cached.get(), std::memory_order_relaxed);
    const juce::String fp = audioFile.getFullPathName();
    {
        const juce::ScopedLock sl(uiDataLock);
        if (currentFile == audioFile
            && loadedVoice != nullptr && loadedVoice->buffer.getNumSamples() > 0
            && cachedWaveformPeaks.numPoints > 0
            && lastNotifiedSampleId == fp)
        {
            isLoadedInSampler.store(true, std::memory_order_relaxed);
            return;
        }

        currentFile = audioFile;
        currentMasterSample = cached;
        loadedMasterFile = audioFile;
        lastNotifiedSampleId = fp;
        isLoadedInSampler.store(true, std::memory_order_relaxed);

        const double fileSr = cached->sampleRate > 0.0 ? cached->sampleRate : 44100.0;
        const int nFrames = cached->buffer.getNumSamples();
        const int nCh = cached->buffer.getNumChannels();
        currentFileSampleRateAtomic.store(fileSr, std::memory_order_relaxed);
        numChannelsAtomic.store(nCh, std::memory_order_relaxed);

        double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
        if (engineSr <= 0.0) engineSr = 44100.0;
        double ratio = (engineSr > 0.0) ? (fileSr / engineSr) : 1.0;
        double totalLen = (nFrames / ratio) / engineSr;
        totalDurationAtomic.store(totalLen, std::memory_order_relaxed);

        loadedVoice = std::make_shared<AudioVoice>();
        loadedVoice->buffer.makeCopyOf(cached->buffer);
        loadedVoice->ratio = ratio;
        loadedVoice->rootNote = cached->rootNote;
        loadedVoice->bufferSampleRate = fileSr;

        originalEditBuffer.makeCopyOf(cached->buffer);
        originalEditSampleRate = fileSr;
        originalSnapshotValid = true;

        auto itPeaks = waveformPeaksCache.find(fp);
        if (itPeaks != waveformPeaksCache.end() && itPeaks->second.numPoints > 0)
        {
            cachedWaveformPeaks = itPeaks->second;
        }
        else
        {
            rebuildWaveformPeaks();
        }
    }

    applyEditSettingsAtomicsForFile(fp);
    const bool midiAuditionActive = (isMidiFileCurrentlyPlaying && isMidiFileCurrentlyPlaying(juce::File()));
    if (!midiAuditionActive)
        thumbnail.setSource(new juce::FileInputSource(audioFile));

    listeners.call([fp](AudioEngineListener& l) {
        l.sampleLoaded(fp);
    });
}

void AudioEngine::syncUiToSynthSample(const juce::String& displayLabel, const std::shared_ptr<CachedSample>& sample)
{
    if (sample == nullptr || sample->buffer.getNumSamples() == 0 || displayLabel.isEmpty())
        return;

    activeEditorSamplePtr.store(sample.get(), std::memory_order_relaxed);
    {
        const juce::ScopedLock sl(uiDataLock);
        if (lastNotifiedSampleId == displayLabel
            && loadedVoice != nullptr && loadedVoice->buffer.getNumSamples() > 0
            && cachedWaveformPeaks.numPoints > 0)
        {
            isLoadedInSampler.store(true, std::memory_order_relaxed);
            return;
        }

        currentFile = juce::File();
        loadedMasterFile = juce::File();
        lastNotifiedSampleId = displayLabel;
        isLoadedInSampler.store(true, std::memory_order_relaxed);

        const double fileSr = sample->sampleRate > 0.0 ? sample->sampleRate : 44100.0;
        const int nFrames = sample->buffer.getNumSamples();
        const int nCh = sample->buffer.getNumChannels();
        currentFileSampleRateAtomic.store(fileSr, std::memory_order_relaxed);
        numChannelsAtomic.store(nCh, std::memory_order_relaxed);

        double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
        if (engineSr <= 0.0) engineSr = 44100.0;
        double ratio = (engineSr > 0.0) ? (fileSr / engineSr) : 1.0;
        double totalLen = (nFrames / ratio) / engineSr;
        totalDurationAtomic.store(totalLen, std::memory_order_relaxed);

        loadedVoice = std::make_shared<AudioVoice>();
        loadedVoice->buffer.makeCopyOf(sample->buffer);
        loadedVoice->ratio = ratio;
        loadedVoice->rootNote = sample->rootNote;
        loadedVoice->bufferSampleRate = fileSr;

        originalEditBuffer.makeCopyOf(sample->buffer);
        originalEditSampleRate = fileSr;
        originalSnapshotValid = true;

        auto itPeaks = waveformPeaksCache.find(displayLabel);
        if (itPeaks != waveformPeaksCache.end() && itPeaks->second.numPoints > 0)
        {
            cachedWaveformPeaks = itPeaks->second;
        }
        else
        {
            rebuildWaveformPeaks();
            waveformPeaksCache[displayLabel] = cachedWaveformPeaks;
        }
    }

    listeners.call([displayLabel](AudioEngineListener& l) {
        l.sampleLoaded(displayLabel);
    });
}

juce::String AudioEngine::getLastPlayedSampleId() const
{
    const juce::ScopedLock sl(uiDataLock);
    return lastNotifiedSampleId;
}

void AudioEngine::clearMasterSample()
{
    {
        const juce::ScopedLock sl(uiDataLock);
        currentMasterSample = nullptr;
        loadedMasterFile = juce::File();
        lastNotifiedSampleId.clear();
        activeEditorSamplePtr.store(nullptr, std::memory_order_relaxed);
        loadInProgress.store(false, std::memory_order_relaxed);
        loadedVoice = nullptr;
        currentFile = juce::File();
        cachedWaveformPeaks = WaveformPeaks();
        originalSnapshotValid = false;
        totalDurationAtomic.store(0.0, std::memory_order_relaxed);
    }
    thumbnail.setSource(nullptr);
    stop();
    listeners.call([](AudioEngineListener& l) { l.sampleLoaded({}); });
}

void AudioEngine::setPositionRatio(double ratio)
{
    double startR = sampleStartRatioAtomic.load(std::memory_order_relaxed);
    double endR = sampleEndRatioAtomic.load(std::memory_order_relaxed);
    double clamped = juce::jlimit(startR, endR, ratio);

    double totalLen = totalDurationAtomic.load(std::memory_order_relaxed);
    stoppedPositionSecs.store(clamped * totalLen, std::memory_order_relaxed);

    EngineCommand cmd;
    cmd.type = EngineCommandType::SeekRatio;
    cmd.doubleVal1 = clamped;
    pushCommand(cmd);
}

void AudioEngine::setPitchTrackingEnabled(bool enabled)
{
    pitchTrackingEnabled.store(enabled, std::memory_order_relaxed);
    updateVoiceRatios();
    listeners.call([enabled](AudioEngineListener& l) { l.pitchTrackingStateChanged(enabled); });
}

void AudioEngine::setOneShotEnabled(bool enabled)
{
    oneShotEnabled.store(enabled, std::memory_order_relaxed);
    listeners.call([enabled](AudioEngineListener& l) { l.oneShotStateChanged(enabled); });
}

void AudioEngine::setLooping(bool shouldLoop)
{
    isLoopingAtomic.store(shouldLoop, std::memory_order_relaxed);
    updateCurrentSampleEditSettings();
    EngineCommand cmd;
    cmd.type = EngineCommandType::SetLooping;
    cmd.boolVal1 = shouldLoop;
    pushCommand(cmd);
    listeners.call([shouldLoop](AudioEngineListener& l) { l.loopingStateChanged(shouldLoop); });
}

void AudioEngine::setGain(float newGain)
{
    float g = juce::jlimit(0.0f, 1.5f, newGain);
    gainLevelAtomic.store(g, std::memory_order_relaxed);
    EngineCommand cmd;
    cmd.type = EngineCommandType::SetGain;
    cmd.floatVal1 = g;
    pushCommand(cmd);
}

double AudioEngine::getCurrentPositionSeconds() const
{
    return currentPositionAtomic.load(std::memory_order_relaxed);
}

void AudioEngine::getMinMaxForTimeRange(double startTimeSecs, double endTimeSecs, float& minVal, float& maxVal, int channel) const
{
    minVal = 0.0f;
    maxVal = 0.0f;

    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return;

    const auto& buffer = loadedVoice->buffer;
    int numSamples = buffer.getNumSamples();
    if (numSamples <= 0) return;

    double totalLen = totalDurationAtomic.load(std::memory_order_relaxed);
    if (totalLen <= 0.0) return;

    int startSample = juce::jlimit(0, numSamples - 1, static_cast<int>((startTimeSecs / totalLen) * numSamples));
    int endSample = juce::jlimit(startSample + 1, numSamples, static_cast<int>((endTimeSecs / totalLen) * numSamples));
    int numToRead = endSample - startSample;
    if (numToRead <= 0) return;

    int numChannels = buffer.getNumChannels();
    if (channel >= 0)
    {
        int ch = std::min(channel, numChannels - 1);
        auto range = buffer.findMinMax(ch, startSample, numToRead);
        minVal = range.getStart();
        maxVal = range.getEnd();
    }
    else
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto range = buffer.findMinMax(ch, startSample, numToRead);
            if (range.getStart() < minVal) minVal = range.getStart();
            if (range.getEnd() > maxVal) maxVal = range.getEnd();
        }
    }
}

void AudioEngine::getMinMaxForRatioRange(double startRatio, double endRatio, float& minVal, float& maxVal, int channel) const
{
    minVal = 0.0f;
    maxVal = 0.0f;

    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return;

    const auto& buffer = loadedVoice->buffer;
    int numSamples = buffer.getNumSamples();
    if (numSamples <= 0) return;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio) endRatio = std::min(1.0, startRatio + 0.001);

    int startSample = juce::jlimit(0, numSamples - 1, static_cast<int>(startRatio * numSamples));
    int endSample = juce::jlimit(startSample + 1, numSamples, static_cast<int>(endRatio * numSamples));
    int numToRead = endSample - startSample;
    if (numToRead <= 0) return;

    int numChannels = buffer.getNumChannels();
    if (channel >= 0)
    {
        int ch = std::min(channel, numChannels - 1);
        auto range = buffer.findMinMax(ch, startSample, numToRead);
        minVal = range.getStart();
        maxVal = range.getEnd();
    }
    else
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto range = buffer.findMinMax(ch, startSample, numToRead);
            if (range.getStart() < minVal) minVal = range.getStart();
            if (range.getEnd() > maxVal) maxVal = range.getEnd();
        }
    }
}

WaveformPeaks AudioEngine::getWaveformPeaks() const
{
    const juce::ScopedLock sl(uiDataLock);
    return cachedWaveformPeaks;
}

void AudioEngine::changeListenerCallback(juce::ChangeBroadcaster* /*source*/)
{
}

void AudioEngine::addListener(AudioEngineListener* listener)
{
    listeners.add(listener);
}

void AudioEngine::removeListener(AudioEngineListener* listener)
{
    listeners.remove(listener);
}

void AudioEngine::setSampleRange(double startRatio, double endRatio)
{
    double start = juce::jlimit(0.0, 1.0, startRatio);
    double end = juce::jlimit(0.0, 1.0, endRatio);
    if (end < start) std::swap(start, end);

    if (end - start < 0.0001)
    {
        if (start <= 0.9999) end = std::min(1.0, start + 0.0001);
        else start = std::max(0.0, end - 0.0001);
    }

    sampleStartRatioAtomic.store(start, std::memory_order_relaxed);
    sampleEndRatioAtomic.store(end, std::memory_order_relaxed);
    updateCurrentSampleEditSettings();

    EngineCommand cmd;
    cmd.type = EngineCommandType::SetSampleRange;
    cmd.doubleVal1 = start;
    cmd.doubleVal2 = end;
    pushCommand(cmd);
}

void AudioEngine::setLoopPoints(double inRatio, double outRatio)
{
    double inR = juce::jlimit(0.0, 1.0, inRatio);
    double outR = juce::jlimit(0.0, 1.0, outRatio);
    if (outR < inR) std::swap(inR, outR);

    loopInRatioAtomic.store(inR, std::memory_order_relaxed);
    loopOutRatioAtomic.store(outR, std::memory_order_relaxed);
    updateCurrentSampleEditSettings();

    EngineCommand cmd;
    cmd.type = EngineCommandType::SetLoopPoints;
    cmd.doubleVal1 = inR;
    cmd.doubleVal2 = outR;
    pushCommand(cmd);
}

void AudioEngine::setLoopMarkersSet(bool active)
{
    loopMarkersSetAtomic.store(active, std::memory_order_relaxed);
    updateCurrentSampleEditSettings();
}

void AudioEngine::setLoopCrossfadeMs(double ms)
{
    double xms = std::max(0.0, ms);
    loopCrossfadeMsAtomic.store(xms, std::memory_order_relaxed);
    updateCurrentSampleEditSettings();

    EngineCommand cmd;
    cmd.type = EngineCommandType::SetLoopCrossfadeMs;
    cmd.doubleVal1 = xms;
    pushCommand(cmd);
}

void AudioEngine::setFades(double inMs, int inCurve, double outMs, int outCurve)
{
    double fIn = std::max(0.0, inMs);
    double fOut = std::max(0.0, outMs);

    fadeInMsAtomic.store(fIn, std::memory_order_relaxed);
    fadeInCurveAtomic.store(inCurve, std::memory_order_relaxed);
    fadeOutMsAtomic.store(fOut, std::memory_order_relaxed);
    fadeOutCurveAtomic.store(outCurve, std::memory_order_relaxed);
    updateCurrentSampleEditSettings();

    EngineCommand cmd;
    cmd.type = EngineCommandType::SetFades;
    cmd.doubleVal1 = fIn;
    cmd.intVal1 = inCurve;
    cmd.doubleVal2 = fOut;
    cmd.intVal2 = outCurve;
    pushCommand(cmd);
}

void AudioEngine::updateCurrentSampleEditSettings()
{
    juce::String fp;
    {
        const juce::ScopedLock sl(uiDataLock);
        fp = currentFile.getFullPathName();
    }
    if (fp.isEmpty()) return;

    SampleEditSettings s;
    s.sampleStartRatio = sampleStartRatioAtomic.load(std::memory_order_relaxed);
    s.sampleEndRatio = sampleEndRatioAtomic.load(std::memory_order_relaxed);
    s.loopInRatio = loopInRatioAtomic.load(std::memory_order_relaxed);
    s.loopOutRatio = loopOutRatioAtomic.load(std::memory_order_relaxed);
    s.loopCrossfadeMs = loopCrossfadeMsAtomic.load(std::memory_order_relaxed);
    s.fadeInMs = fadeInMsAtomic.load(std::memory_order_relaxed);
    s.fadeOutMs = fadeOutMsAtomic.load(std::memory_order_relaxed);
    s.fadeInCurveType = fadeInCurveAtomic.load(std::memory_order_relaxed);
    s.fadeOutCurveType = fadeOutCurveAtomic.load(std::memory_order_relaxed);
    s.loopMarkersSet = loopMarkersSetAtomic.load(std::memory_order_relaxed);
    s.isLooping = isLoopingAtomic.load(std::memory_order_relaxed);

    const juce::ScopedLock sl(cacheLock);
    perSampleEditSettings[fp] = s;
}

void AudioEngine::setSampleEditSettings(const juce::String& filePath, const SampleEditSettings& settings)
{
    if (filePath.isEmpty()) return;
    const juce::ScopedLock sl(cacheLock);
    perSampleEditSettings[filePath] = settings;
}

bool AudioEngine::getSampleEditSettings(const juce::String& filePath, SampleEditSettings& outSettings) const
{
    if (filePath.isEmpty()) return false;
    const juce::ScopedLock sl(cacheLock);
    auto it = perSampleEditSettings.find(filePath);
    if (it == perSampleEditSettings.end()) return false;
    outSettings = it->second;
    return true;
}

std::map<juce::String, SampleEditSettings> AudioEngine::getAllSampleEditSettings() const
{
    const juce::ScopedLock sl(cacheLock);
    return perSampleEditSettings;
}

void AudioEngine::setAllSampleEditSettings(const std::map<juce::String, SampleEditSettings>& settingsMap)
{
    const juce::ScopedLock sl(cacheLock);
    perSampleEditSettings = settingsMap;
}

void AudioEngine::applyEditSettingsAtomicsForFile(const juce::String& filePath)
{
    SampleEditSettings s;
    if (filePath.isNotEmpty())
    {
        const juce::ScopedLock sl(cacheLock);
        auto it = perSampleEditSettings.find(filePath);
        if (it != perSampleEditSettings.end())
            s = it->second;
    }

    sampleStartRatioAtomic.store(s.sampleStartRatio, std::memory_order_relaxed);
    sampleEndRatioAtomic.store(s.sampleEndRatio, std::memory_order_relaxed);
    loopInRatioAtomic.store(s.loopInRatio, std::memory_order_relaxed);
    loopOutRatioAtomic.store(s.loopOutRatio, std::memory_order_relaxed);
    loopCrossfadeMsAtomic.store(s.loopCrossfadeMs, std::memory_order_relaxed);
    fadeInMsAtomic.store(s.fadeInMs, std::memory_order_relaxed);
    fadeOutMsAtomic.store(s.fadeOutMs, std::memory_order_relaxed);
    fadeInCurveAtomic.store(s.fadeInCurveType, std::memory_order_relaxed);
    fadeOutCurveAtomic.store(s.fadeOutCurveType, std::memory_order_relaxed);
    loopMarkersSetAtomic.store(s.loopMarkersSet, std::memory_order_relaxed);
    if (isLoadedInSampler.load(std::memory_order_relaxed))
        isLoopingAtomic.store(s.isLooping, std::memory_order_relaxed);
    else if (!s.isLooping)
        isLoopingAtomic.store(false, std::memory_order_relaxed);
}

bool AudioEngine::extractMetadataLoopAndRoot(const juce::File& file,
                                             const juce::AudioFormatReader* existingReader,
                                             double& outLoopInRatio,
                                             double& outLoopOutRatio,
                                             double& outLoopCrossfadeMs,
                                             bool& outHasLoopPoints,
                                             int& outRootNote)
{
    outLoopInRatio = 0.0;
    outLoopOutRatio = 1.0;
    outLoopCrossfadeMs = 0.0;
    outHasLoopPoints = false;
    outRootNote = -1;

    std::unique_ptr<juce::AudioFormatReader> ownedReader;
    const juce::AudioFormatReader* r = existingReader;
    if (r == nullptr)
    {
        if (!file.existsAsFile())
            return false;
        ownedReader = createAudioReaderForFile(file);
        r = ownedReader.get();
    }
    if (r == nullptr || r->lengthInSamples <= 8)
        return false;

    const int64_t totalSamples = r->lengthInSamples;
    const double sr = (r->sampleRate > 0.0) ? r->sampleRate : 44100.0;
    const auto& meta = r->metadataValues;

    if (meta.containsKey("MidiUnityNote"))
    {
        int unity = meta.getValue("MidiUnityNote", "-1").getIntValue();
        if (unity >= 0 && unity <= 127)
            outRootNote = unity;
    }
    else if (meta.getValue(juce::WavAudioFormat::acidRootSet, "0").getIntValue() != 0 &&
             meta.containsKey(juce::WavAudioFormat::acidRootNote))
    {
        int acidNote = meta.getValue(juce::WavAudioFormat::acidRootNote, "-1").getIntValue();
        if (acidNote >= 0 && acidNote <= 127)
            outRootNote = acidNote;
    }

    int64_t resolvedLoopStartFrame = 0;
    int64_t resolvedLoopEndFrame = totalSamples;

    // 1. WAV 'smpl' chunk loop points (Loop0Start .. Loop0End in sample frames)
    const int numSampleLoops = meta.getValue("NumSampleLoops", "0").getIntValue();
    const juce::String rawLoop0Start = meta.getValue("Loop0Start", "").trim();
    const juce::String rawLoop0End   = meta.getValue("Loop0End", "").trim();
    if (numSampleLoops > 0 && rawLoop0Start.isNotEmpty() && rawLoop0End.isNotEmpty())
    {
        const int64_t rawStart = rawLoop0Start.getLargeIntValue();
        const int64_t rawEnd   = rawLoop0End.getLargeIntValue();
        if (rawStart >= 0 && rawEnd > rawStart)
        {
            int64_t startFrame = juce::jlimit<int64_t>(0, totalSamples - 1, rawStart);
            int64_t endFrame   = juce::jlimit<int64_t>(0, totalSamples, rawEnd + 1); // RIFF smpl dwEnd is inclusive
            if (endFrame > startFrame + 8)
            {
                resolvedLoopStartFrame = startFrame;
                resolvedLoopEndFrame   = endFrame;
                outLoopInRatio  = static_cast<double>(startFrame) / static_cast<double>(totalSamples);
                outLoopOutRatio = static_cast<double>(endFrame) / static_cast<double>(totalSamples);
                outHasLoopPoints = true;
            }
        }
    }

    // 2. AIFF / AIFC 'INST' + 'MARK' sustain loop (Loop0Type > 0, Start/End Cue Identifiers -> Cue<N>Offset)
    if (!outHasLoopPoints && meta.getValue("Loop0Type", "0").getIntValue() > 0 &&
        meta.containsKey("Loop0StartIdentifier") && meta.containsKey("Loop0EndIdentifier"))
    {
        const int startId = meta.getValue("Loop0StartIdentifier", "-1").getIntValue();
        const int endId   = meta.getValue("Loop0EndIdentifier", "-1").getIntValue();
        const int numCues = meta.getValue("NumCuePoints", "0").getIntValue();
        int64_t startFrame = -1;
        int64_t endFrame   = -1;

        for (int i = 0; i < numCues; ++i)
        {
            const juce::String prefix = "Cue" + juce::String(i);
            const int cueId = meta.getValue(prefix + "Identifier", "-2").getIntValue();
            if (cueId == startId)
                startFrame = meta.getValue(prefix + "Offset", "-1").getLargeIntValue();
            if (cueId == endId)
                endFrame = meta.getValue(prefix + "Offset", "-1").getLargeIntValue();
        }

        if (startFrame >= 0 && endFrame > startFrame + 8)
        {
            startFrame = juce::jlimit<int64_t>(0, totalSamples - 1, startFrame);
            endFrame   = juce::jlimit<int64_t>(0, totalSamples, endFrame);
            if (endFrame > startFrame + 8)
            {
                resolvedLoopStartFrame = startFrame;
                resolvedLoopEndFrame   = endFrame;
                outLoopInRatio  = static_cast<double>(startFrame) / static_cast<double>(totalSamples);
                outLoopOutRatio = static_cast<double>(endFrame) / static_cast<double>(totalSamples);
                outHasLoopPoints = true;
            }
        }
    }

    // 3. WAV 'cue ' + 'adtl' 'ltxt' CueRegion loop (CueRegion0Identifier -> Cue<N>Offset + SampleLength)
    const int numCuePoints  = meta.getValue("NumCuePoints", "0").getIntValue();
    const int numCueLabels  = meta.getValue("NumCueLabels", "0").getIntValue();
    const int numCueNotes   = meta.getValue("NumCueNotes", "0").getIntValue();
    const int numCueRegions = meta.getValue("NumCueRegions", "0").getIntValue();

    auto getCueTextForId = [&](int targetId) -> juce::String {
        for (int i = 0; i < numCueLabels; ++i)
        {
            const juce::String p = "CueLabel" + juce::String(i);
            if (meta.getValue(p + "Identifier", "-2").getIntValue() == targetId)
                return meta.getValue(p + "Text", "");
        }
        for (int i = 0; i < numCueNotes; ++i)
        {
            const juce::String p = "CueNote" + juce::String(i);
            if (meta.getValue(p + "Identifier", "-2").getIntValue() == targetId)
                return meta.getValue(p + "Text", "");
        }
        return {};
    };

    auto isXfadeLabel = [](const juce::String& txt) -> bool {
        const auto lower = txt.trim().toLowerCase();
        return lower.contains("xfade") || lower.contains("x-fade") ||
               lower.contains("crossfade") || lower.contains("cross-fade") ||
               lower.contains("loopfade");
    };

    auto isExplicitLoopCue = [&](int regId, const juce::String& purpose) -> bool {
        const auto pLower = purpose.trim().toLowerCase();
        if (pLower.contains("loop"))
            return true;
        const auto labelLower = getCueTextForId(regId).trim().toLowerCase();
        if (labelLower.isEmpty() || isXfadeLabel(labelLower))
            return false;
        return labelLower.contains("loop") || labelLower.contains("sustain");
    };

    if (!outHasLoopPoints && numCueRegions > 0)
    {
        for (int rIdx = 0; rIdx < numCueRegions; ++rIdx)
        {
            const juce::String rPrefix = "CueRegion" + juce::String(rIdx);
            const int regId = meta.getValue(rPrefix + "Identifier", "-1").getIntValue();
            const int64_t regLen = meta.getValue(rPrefix + "SampleLength", "0").getLargeIntValue();
            const juce::String purpose = meta.getValue(rPrefix + "Purpose", "");
            if (regId < 0 || regLen <= 8)
                continue;
            // Only apply CueRegion as loop points if its metadata explicitly marks it as a loop
            if (!isExplicitLoopCue(regId, purpose))
                continue;

            for (int i = 0; i < numCuePoints; ++i)
            {
                const juce::String prefix = "Cue" + juce::String(i);
                if (meta.getValue(prefix + "Identifier", "-2").getIntValue() == regId)
                {
                    int64_t startFrame = juce::jlimit<int64_t>(0, totalSamples - 1, meta.getValue(prefix + "Offset", "0").getLargeIntValue());
                    int64_t endFrame   = juce::jlimit<int64_t>(0, totalSamples, startFrame + regLen);
                    if (endFrame > startFrame + 8)
                    {
                        resolvedLoopStartFrame = startFrame;
                        resolvedLoopEndFrame   = endFrame;
                        outLoopInRatio  = static_cast<double>(startFrame) / static_cast<double>(totalSamples);
                        outLoopOutRatio = static_cast<double>(endFrame) / static_cast<double>(totalSamples);
                        outHasLoopPoints = true;
                    }
                    break;
                }
            }
            if (outHasLoopPoints)
                break;
        }
    }

    // 4. Extract Loop Crossfade (X-Fade) from Cue Markers / Cue Regions / Metadata Keys / Text & XMP Tags
    double foundXfadeMs = 0.0;

    // 4a. CueRegion labeled as xfade/crossfade -> region SampleLength is exact xfade duration
    for (int rIdx = 0; rIdx < numCueRegions && foundXfadeMs <= 0.0; ++rIdx)
    {
        const juce::String rPrefix = "CueRegion" + juce::String(rIdx);
        const int regId = meta.getValue(rPrefix + "Identifier", "-1").getIntValue();
        const int64_t regLen = meta.getValue(rPrefix + "SampleLength", "0").getLargeIntValue();
        if (regId >= 0 && regLen > 0 && isXfadeLabel(getCueTextForId(regId)))
        {
            foundXfadeMs = (static_cast<double>(regLen) / sr) * 1000.0;
        }
    }

    // 4b. Cue point marker labeled as xfade/x-fade/crossfade (e.g. Reaper / Sound Forge / Loop Auditioneer)
    if (foundXfadeMs <= 0.0 && outHasLoopPoints && numCuePoints > 0)
    {
        for (int i = 0; i < numCuePoints; ++i)
        {
            const juce::String prefix = "Cue" + juce::String(i);
            const int cueId = meta.getValue(prefix + "Identifier", "-2").getIntValue();
            if (!isXfadeLabel(getCueTextForId(cueId)))
                continue;

            const int64_t offset = meta.getValue(prefix + "Offset", "-1").getLargeIntValue();
            if (offset > resolvedLoopStartFrame && offset < resolvedLoopEndFrame)
            {
                // Standard X-Fade start marker before Loop Out (or symmetric after Loop In)
                const int64_t distToEnd   = resolvedLoopEndFrame - offset;
                const int64_t distFromIn  = offset - resolvedLoopStartFrame;
                const int64_t xfadeFrames = std::min(distToEnd, (distToEnd <= (resolvedLoopEndFrame - resolvedLoopStartFrame) / 2) ? distToEnd : distFromIn);
                if (xfadeFrames > 0)
                {
                    foundXfadeMs = (static_cast<double>(xfadeFrames) / sr) * 1000.0;
                    break;
                }
            }
            else if (offset >= 0 && offset < resolvedLoopStartFrame)
            {
                // Pre-loop crossfade marker placed before Loop Start
                const int64_t xfadeFrames = resolvedLoopStartFrame - offset;
                if (xfadeFrames > 0)
                {
                    foundXfadeMs = (static_cast<double>(xfadeFrames) / sr) * 1000.0;
                    break;
                }
            }
        }
    }

    // 4c. Explicit metadata dictionary keys (e.g. LoopCrossfadeMs, loop_crossfade, Loop0Crossfade, xfade)
    auto parseCrossfadeValueString = [&](const juce::String& keyLower, const juce::String& rawVal) -> double {
        juce::String v = rawVal.trim().toLowerCase();
        if (v.isEmpty()) return 0.0;
        const double num = v.getDoubleValue();
        if (num <= 0.0) return 0.0;
        if (v.endsWith("ms") || keyLower.contains("ms"))
            return num;
        if (v.endsWith("smp") || v.endsWith("samples") || keyLower.contains("sample") || keyLower.contains("frame"))
            return (num / sr) * 1000.0;
        if (v.endsWith("s"))
            return num * 1000.0;
        // Heuristic: SFZ / Kontakt 'loop_crossfade' is in seconds when <= 5.0; sample frames when integer >= 16 and > loopms
        if (keyLower.contains("loop_crossfade") || (num < 5.0 && v.containsChar('.')))
            return num * 1000.0;
        if (keyLower.startsWith("loop0") && num >= 32.0)
            return (num / sr) * 1000.0;
        return num; // Default milliseconds
    };

    if (foundXfadeMs <= 0.0)
    {
        const auto& allKeys = meta.getAllKeys();
        for (int k = 0; k < allKeys.size(); ++k)
        {
            const juce::String keyLower = allKeys[k].toLowerCase();
            if (keyLower.contains("crossfade") || keyLower.contains("xfade") || keyLower.contains("x-fade"))
            {
                foundXfadeMs = parseCrossfadeValueString(keyLower, meta.getValue(allKeys[k], ""));
                if (foundXfadeMs > 0.0)
                    break;
            }
        }
    }

    // 4d. Embedded key=value or XML tags inside Comment / BWF Description / iXML / Tracktion info
    if (foundXfadeMs <= 0.0)
    {
        const char* textFields[] = {
            juce::WavAudioFormat::riffInfoComment,
            juce::WavAudioFormat::riffInfoComments,
            juce::WavAudioFormat::bwavDescription,
            juce::WavAudioFormat::aswgNotes,
            juce::WavAudioFormat::aswgUserData,
            juce::WavAudioFormat::tracktionLoopInfo
        };
        for (const char* tf : textFields)
        {
            const juce::String blob = meta.getValue(tf, "");
            if (blob.isEmpty()) continue;
            const juce::String lower = blob.toLowerCase();
            const char* tokens[] = { "loop_crossfade", "loopcrossfadems", "loopcrossfade", "xfade_ms", "xfade", "crossfade" };
            for (const char* tok : tokens)
            {
                int idx = lower.indexOf(tok);
                if (idx >= 0)
                {
                    int eq = idx + static_cast<int>(std::strlen(tok));
                    while (eq < lower.length() && (lower[eq] == ' ' || lower[eq] == '=' || lower[eq] == ':' || lower[eq] == '"' || lower[eq] == '>'))
                        ++eq;
                    int endPos = eq;
                    while (endPos < lower.length() && ((lower[endPos] >= '0' && lower[endPos] <= '9') || lower[endPos] == '.' || lower[endPos] == 'm' || lower[endPos] == 's'))
                        ++endPos;
                    if (endPos > eq)
                    {
                        foundXfadeMs = parseCrossfadeValueString(tok, lower.substring(eq, endPos));
                        if (foundXfadeMs > 0.0)
                            break;
                    }
                }
            }
            if (foundXfadeMs > 0.0)
                break;
        }
    }

    if (foundXfadeMs > 0.0 && outHasLoopPoints)
    {
        const double loopDurationMs = (static_cast<double>(resolvedLoopEndFrame - resolvedLoopStartFrame) / sr) * 1000.0;
        const double maxAllowedMs   = std::min(500.0, std::max(0.0, loopDurationMs * 0.5));
        outLoopCrossfadeMs = juce::jlimit(0.0, maxAllowedMs, foundXfadeMs);
    }

    return outHasLoopPoints || (outRootNote >= 0);
}

bool AudioEngine::seedLoopSettingsFromMetadataIfUnset(const juce::String& filePath,
                                                      const juce::AudioFormatReader* reader,
                                                      int* outRootNote)
{
    if (filePath.isEmpty())
        return false;

    {
        const juce::ScopedLock sl(cacheLock);
        if (perSampleEditSettings.find(filePath) != perSampleEditSettings.end())
        {
            if (outRootNote != nullptr && reader != nullptr && reader->metadataValues.containsKey("MidiUnityNote"))
            {
                int u = reader->metadataValues.getValue("MidiUnityNote", "-1").getIntValue();
                if (u >= 0 && u <= 127)
                    *outRootNote = u;
            }
            return false;
        }
    }

    double loopIn = 0.0, loopOut = 1.0, loopXfadeMs = 0.0;
    bool hasLoopPoints = false;
    int metaRoot = -1;
    extractMetadataLoopAndRoot(juce::File(filePath), reader, loopIn, loopOut, loopXfadeMs, hasLoopPoints, metaRoot);

    if (outRootNote != nullptr && metaRoot >= 0 && metaRoot <= 127)
        *outRootNote = metaRoot;

    if (!hasLoopPoints)
        return false;

    SampleEditSettings s;
    s.loopInRatio = loopIn;
    s.loopOutRatio = loopOut;
    s.loopCrossfadeMs = loopXfadeMs;
    s.loopMarkersSet = true;
    s.isLooping = true;

    {
        const juce::ScopedLock sl(cacheLock);
        if (perSampleEditSettings.find(filePath) == perSampleEditSettings.end())
            perSampleEditSettings[filePath] = s;
    }
    return true;
}

bool AudioEngine::getAudioBufferCopy(juce::AudioBuffer<float>& destBuffer, double& sampleRate) const
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    destBuffer.makeCopyOf(loadedVoice->buffer);
    sampleRate = engineSampleRateAtomic.load(std::memory_order_relaxed);
    return true;
}

void AudioEngine::snapshotOriginalForEditing()
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return;

    originalEditBuffer.makeCopyOf(loadedVoice->buffer);
    originalEditSampleRate = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    originalSnapshotValid = true;
}

bool AudioEngine::restoreOriginal()
{
    const juce::ScopedLock sl(uiDataLock);
    if (!originalSnapshotValid || originalEditBuffer.getNumSamples() == 0)
        return false;
    if (loadedVoice == nullptr)
        return false;

    loadedVoice->buffer.makeCopyOf(originalEditBuffer);

    sampleStartRatioAtomic.store(0.0, std::memory_order_relaxed);
    sampleEndRatioAtomic.store(1.0, std::memory_order_relaxed);
    stoppedPositionSecs.store(0.0, std::memory_order_relaxed);

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::restoreBufferSnapshot(const juce::AudioBuffer<float>& buf, double sr)
{
    const juce::ScopedLock sl(uiDataLock);
    if (buf.getNumSamples() == 0 || loadedVoice == nullptr)
        return false;

    loadedVoice->buffer.makeCopyOf(buf);
    if (sr > 0.0)
        currentFileSampleRateAtomic.store(sr, std::memory_order_relaxed);

    stoppedPositionSecs.store(0.0, std::memory_order_relaxed);
    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::hasOriginalSnapshot() const
{
    const juce::ScopedLock sl(uiDataLock);
    return originalSnapshotValid && originalEditBuffer.getNumSamples() > 0;
}

bool AudioEngine::cropLoadedSample(double startRatio, double endRatio)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int newNumSamples = endSample - startSample;
    if (newNumSamples <= 0)
        return false;

    juce::AudioBuffer<float> croppedBuffer(loadedVoice->buffer.getNumChannels(), newNumSamples);
    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        croppedBuffer.copyFrom(ch, 0, loadedVoice->buffer, ch, startSample, newNumSamples);
    }

    loadedVoice->buffer = std::move(croppedBuffer);
    sampleStartRatioAtomic.store(0.0, std::memory_order_relaxed);
    sampleEndRatioAtomic.store(1.0, std::memory_order_relaxed);
    stoppedPositionSecs.store(0.0, std::memory_order_relaxed);

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::normalizeLoadedSample()
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    float maxPeak = 0.0f;
    int numChannels = loadedVoice->buffer.getNumChannels();
    int numSamples = loadedVoice->buffer.getNumSamples();

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto range = loadedVoice->buffer.findMinMax(ch, 0, numSamples);
        float peak = std::max(std::abs(range.getStart()), std::abs(range.getEnd()));
        if (peak > maxPeak)
            maxPeak = peak;
    }

    if (maxPeak <= 0.00001f || std::abs(maxPeak - 1.0f) < 0.001f)
    {
        return false;
    }

    float scaleFactor = 1.0f / maxPeak;
    loadedVoice->buffer.applyGain(scaleFactor);
    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

void AudioEngine::rebuildWaveformPeaks()
{
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return;

    float maxPeak = 0.0f;
    int totalSamples = loadedVoice->buffer.getNumSamples();
    int numChannels = loadedVoice->buffer.getNumChannels();

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto range = loadedVoice->buffer.findMinMax(ch, 0, totalSamples);
        float peak = std::max(std::abs(range.getStart()), std::abs(range.getEnd()));
        if (peak > maxPeak)
            maxPeak = peak;
    }

    if (maxPeak > 1.0f)
    {
        float scaleFactor = 1.0f / maxPeak;
        loadedVoice->buffer.applyGain(scaleFactor);
    }

    WaveformPeaks peaks;
    peaks.numChannels = numChannels;
    peaks.numPoints = 2048;
    peaks.minLeft.resize(2048, 0.0f);
    peaks.maxLeft.resize(2048, 0.0f);
    peaks.minRight.resize(2048, 0.0f);
    peaks.maxRight.resize(2048, 0.0f);

    for (int p = 0; p < 2048; ++p)
    {
        int sStart = static_cast<int>((static_cast<double>(p) / 2048.0) * totalSamples);
        int sEnd = static_cast<int>((static_cast<double>(p + 1) / 2048.0) * totalSamples);
        sEnd = juce::jlimit(sStart + 1, totalSamples, sEnd);
        int numRead = sEnd - sStart;

        auto rL = loadedVoice->buffer.findMinMax(0, sStart, numRead);
        peaks.minLeft[p] = rL.getStart();
        peaks.maxLeft[p] = rL.getEnd();

        if (numChannels >= 2)
        {
            auto rR = loadedVoice->buffer.findMinMax(1, sStart, numRead);
            peaks.minRight[p] = rR.getStart();
            peaks.maxRight[p] = rR.getEnd();
        }
        else
        {
            peaks.minRight[p] = peaks.minLeft[p];
            peaks.maxRight[p] = peaks.maxLeft[p];
        }
    }

    const juce::String fpKey = currentFile.getFullPathName();
    if (fpKey.isNotEmpty())
    {
        if (waveformPeaksCache.size() >= 128 && waveformPeaksCache.find(fpKey) == waveformPeaksCache.end())
            waveformPeaksCache.erase(waveformPeaksCache.begin());
        waveformPeaksCache[fpKey] = peaks;
    }
    cachedWaveformPeaks = std::move(peaks);
}

bool AudioEngine::silenceSelection(double startRatio, double endRatio)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numToSilence = endSample - startSample;
    if (numToSilence <= 0)
        return false;

    int numChannels = loadedVoice->buffer.getNumChannels();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        loadedVoice->buffer.clear(ch, startSample, numToSilence);
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::silenceSpectralRegion(double startRatio, double endRatio, float minFreqHz, float maxFreqHz)
{
    return adjustSpectralRegionGain(startRatio, endRatio, minFreqHz, maxFreqHz, -120.0f);
}

#if defined(OWMB_HAS_SIGNALSMITH_DSP)
namespace
{
// Zero-phase overlap-add STFT frequency-band processor using Signalsmith DSP.
// insideGain scales bins inside [minFreqHz, maxFreqHz]; outsideGain scales bins outside.
void applySignalsmithStftBandMask(juce::AudioBuffer<float>& buffer,
                                  int startSample,
                                  int numSamples,
                                  double sampleRate,
                                  float minFreqHz,
                                  float maxFreqHz,
                                  float insideGain,
                                  float outsideGain)
{
    if (numSamples < 64 || sampleRate <= 0.0)
        return;

    constexpr int fftSize = 2048;
    constexpr int hopSize = fftSize / 4; // 75% overlap for smooth COLA reconstruction
    constexpr int numBins = fftSize / 2;

    signalsmith::spectral::WindowedFFT<float> stft;
    // Periodic Hann window (exact constant overlap-add with 4x overlap)
    stft.setSize(fftSize, [](double x) {
        return 0.5f - 0.5f * std::cos(static_cast<float>(2.0 * M_PI * x));
    }, 0.5f);

    // Precompute smooth bin gain curve with 4-bin cosine feathering at band edges
    const float loHz = std::max(10.0f, std::min(minFreqHz, maxFreqHz));
    const float hiHz = std::min(static_cast<float>(sampleRate * 0.495), std::max(minFreqHz, maxFreqHz));
    constexpr float featherBins = 4.0f;
    const float loBin = loHz * static_cast<float>(fftSize) / static_cast<float>(sampleRate) - 0.5f;
    const float hiBin = hiHz * static_cast<float>(fftSize) / static_cast<float>(sampleRate) - 0.5f;

    std::vector<float> binGain(static_cast<size_t>(numBins), outsideGain);
    for (int b = 0; b < numBins; ++b)
    {
        const float bf = static_cast<float>(b);
        float insideWeight = 0.0f;
        if (bf >= loBin && bf <= hiBin)
        {
            insideWeight = 1.0f;
        }
        else if (bf > loBin - featherBins && bf < loBin)
        {
            const float t = (bf - (loBin - featherBins)) / featherBins;
            insideWeight = 0.5f - 0.5f * std::cos(static_cast<float>(M_PI) * t);
        }
        else if (bf > hiBin && bf < hiBin + featherBins)
        {
            const float t = 1.0f - (bf - hiBin) / featherBins;
            insideWeight = 0.5f - 0.5f * std::cos(static_cast<float>(M_PI) * t);
        }
        binGain[static_cast<size_t>(b)] = outsideGain + (insideGain - outsideGain) * insideWeight;
    }

    const int pad = fftSize;
    const int workLen = numSamples + pad * 2;
    std::vector<float> inWork(static_cast<size_t>(workLen), 0.0f);
    std::vector<float> outWork(static_cast<size_t>(workLen), 0.0f);
    std::vector<float> winSum(static_cast<size_t>(workLen), 0.0f);
    std::vector<float> frameIn(static_cast<size_t>(fftSize), 0.0f);
    std::vector<float> frameOut(static_cast<size_t>(fftSize), 0.0f);
    std::vector<std::complex<float>> spectrum(static_cast<size_t>(numBins));
    const auto& win = stft.window();

    const int xfadeLen = std::min(numSamples / 4, static_cast<int>(sampleRate * 0.004));
    const int numChannels = buffer.getNumChannels();

    for (int ch = 0; ch < numChannels; ++ch)
    {
        std::fill(inWork.begin(), inWork.end(), 0.0f);
        std::fill(outWork.begin(), outWork.end(), 0.0f);
        std::fill(winSum.begin(), winSum.end(), 0.0f);

        float* dst = buffer.getWritePointer(ch, startSample);
        std::copy(dst, dst + numSamples, inWork.begin() + pad);

        for (int pos = 0; pos + fftSize <= workLen; pos += hopSize)
        {
            std::copy(inWork.begin() + pos, inWork.begin() + pos + fftSize, frameIn.begin());
            stft.fft<true, false>(frameIn, spectrum);

            for (int b = 0; b < numBins; ++b)
                spectrum[static_cast<size_t>(b)] *= binGain[static_cast<size_t>(b)];

            stft.ifft<true, true>(spectrum, frameOut);

            for (int i = 0; i < fftSize; ++i)
            {
                const size_t idx = static_cast<size_t>(pos + i);
                outWork[idx] += frameOut[static_cast<size_t>(i)];
                const float w = win[static_cast<size_t>(i)];
                winSum[idx] += w * w;
            }
        }

        for (int i = 0; i < numSamples; ++i)
        {
            const size_t idx = static_cast<size_t>(pad + i);
            const float norm = (winSum[idx] > 1e-6f) ? (1.0f / winSum[idx]) : 1.0f;
            float processed = outWork[idx] * norm;

            if (xfadeLen > 0)
            {
                float mix = 1.0f;
                if (i < xfadeLen)
                    mix = static_cast<float>(i) / static_cast<float>(xfadeLen);
                else if (i >= numSamples - xfadeLen)
                    mix = static_cast<float>(numSamples - 1 - i) / static_cast<float>(xfadeLen);
                processed = dst[i] * (1.0f - mix) + processed * mix;
            }

            dst[i] = processed;
        }
    }
}
} // anonymous namespace
#endif

bool AudioEngine::adjustSpectralRegionGain(double startRatio, double endRatio, float minFreqHz, float maxFreqHz, float gaindB)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numSamples = endSample - startSample;
    if (numSamples < 256)
        return false;

    double fileSr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (fileSr <= 0.0) fileSr = 44100.0;

#if defined(OWMB_HAS_SIGNALSMITH_DSP)
    const float insideGain = (gaindB <= -90.0f) ? 0.0f : juce::Decibels::decibelsToGain(gaindB);
    applySignalsmithStftBandMask(loadedVoice->buffer, startSample, numSamples, fileSr,
                                 minFreqHz, maxFreqHz, insideGain, 1.0f);
#else
    float centerFreq = std::sqrt(std::max(20.0f, minFreqHz) * std::min(static_cast<float>(fileSr * 0.49), maxFreqHz));
    float bandwidth = std::max(20.0f, maxFreqHz - minFreqHz);
    float q = std::max(0.1f, centerFreq / bandwidth);

    int numChannels = loadedVoice->buffer.getNumChannels();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        juce::dsp::IIR::Coefficients<float>::Ptr coeffs;
        if (gaindB <= -90.0f)
            coeffs = juce::dsp::IIR::Coefficients<float>::makeNotch(fileSr, centerFreq, q);
        else
            coeffs = juce::dsp::IIR::Coefficients<float>::makePeakFilter(fileSr, centerFreq, q, juce::Decibels::decibelsToGain(gaindB));

        juce::dsp::IIR::Filter<float> filter;
        filter.coefficients = coeffs;
        filter.reset();

        float* channelData = loadedVoice->buffer.getWritePointer(ch, startSample);
        for (int i = 0; i < numSamples; ++i)
            channelData[i] = filter.processSample(channelData[i]);
    }
#endif

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::isolateSpectralRegion(double startRatio, double endRatio, float minFreqHz, float maxFreqHz)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numSamples = endSample - startSample;
    if (numSamples < 256)
        return false;

    double fileSr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (fileSr <= 0.0) fileSr = 44100.0;

#if defined(OWMB_HAS_SIGNALSMITH_DSP)
    applySignalsmithStftBandMask(loadedVoice->buffer, startSample, numSamples, fileSr,
                                 minFreqHz, maxFreqHz, 1.0f, 0.0f);
#else
    float centerFreq = std::sqrt(std::max(20.0f, minFreqHz) * std::min(static_cast<float>(fileSr * 0.49), maxFreqHz));
    float bandwidth = std::max(20.0f, maxFreqHz - minFreqHz);
    float q = std::max(0.1f, centerFreq / bandwidth);

    int numChannels = loadedVoice->buffer.getNumChannels();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto coeffs = juce::dsp::IIR::Coefficients<float>::makeBandPass(fileSr, centerFreq, q);
        juce::dsp::IIR::Filter<float> filter;
        filter.coefficients = coeffs;
        filter.reset();

        float* channelData = loadedVoice->buffer.getWritePointer(ch, startSample);
        for (int i = 0; i < numSamples; ++i)
            channelData[i] = filter.processSample(channelData[i]);
    }
#endif

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::repairSpectralRegion(double startRatio, double endRatio, float minFreqHz, float maxFreqHz)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numSamples = endSample - startSample;
    if (numSamples < 64)
        return false;

    double fileSr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (fileSr <= 0.0) fileSr = 44100.0;
    float centerFreq = std::sqrt(std::max(20.0f, minFreqHz) * std::min(static_cast<float>(fileSr * 0.49), maxFreqHz));
    float bandwidth = std::max(20.0f, maxFreqHz - minFreqHz);
    float q = std::max(0.2f, centerFreq / bandwidth);

    int numChannels = loadedVoice->buffer.getNumChannels();
    int contextSamples = std::min(numSamples, static_cast<int>(fileSr * 0.04)); // 40ms context
    if (contextSamples <= 0) contextSamples = 16;

    for (int ch = 0; ch < numChannels; ++ch)
    {
        // 1. Isolate the target band using a bandpass filter
        auto bpCoeffs = juce::dsp::IIR::Coefficients<float>::makeBandPass(fileSr, centerFreq, q);
        juce::dsp::IIR::Filter<float> bpFilter;
        bpFilter.coefficients = bpCoeffs;
        bpFilter.reset();

        std::vector<float> bandData(static_cast<size_t>(numSamples));
        const float* src = loadedVoice->buffer.getReadPointer(ch, startSample);
        for (int i = 0; i < numSamples; ++i)
            bandData[static_cast<size_t>(i)] = bpFilter.processSample(src[i]);

        // 2. Sample pre-context and post-context in this band
        int preStart = std::max(0, startSample - contextSamples);
        int postEnd = std::min(totalSamples, endSample + contextSamples);

        float preEnergy = 0.0f;
        int preCount = startSample - preStart;
        if (preCount > 0)
        {
            const float* preSrc = loadedVoice->buffer.getReadPointer(ch, preStart);
            for (int i = 0; i < preCount; ++i) preEnergy += std::abs(preSrc[i]);
            preEnergy /= preCount;
        }

        float postEnergy = 0.0f;
        int postCount = postEnd - endSample;
        if (postCount > 0)
        {
            const float* postSrc = loadedVoice->buffer.getReadPointer(ch, endSample);
            for (int i = 0; i < postCount; ++i) postEnergy += std::abs(postSrc[i]);
            postEnergy /= postCount;
        }

        // 3. Smooth inpaint / healing interpolation across the region
        float* dst = loadedVoice->buffer.getWritePointer(ch, startSample);
        for (int i = 0; i < numSamples; ++i)
        {
            float t = static_cast<float>(i) / static_cast<float>(numSamples);
            float targetEnergy = (1.0f - t) * preEnergy + t * postEnergy;
            float currentBandVal = bandData[static_cast<size_t>(i)];
            float currentAbs = std::abs(currentBandVal) + 1e-6f;
            float scale = std::min(1.0f, targetEnergy / currentAbs);

            // Replace corrupted band component with smoothed inpaint fill
            dst[i] = (dst[i] - currentBandVal) + currentBandVal * scale;
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::removeSpectralHarmonics(double startRatio, double endRatio, float fundamentalFreqHz)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numSamples = endSample - startSample;
    if (numSamples < 64)
        return false;

    double fileSr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (fileSr <= 0.0) fileSr = 44100.0;
    float maxNyquist = static_cast<float>(fileSr * 0.49);

    int numChannels = loadedVoice->buffer.getNumChannels();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        float* channelData = loadedVoice->buffer.getWritePointer(ch, startSample);

        // Notch out fundamental and first 4 integer harmonics
        for (int h = 1; h <= 5; ++h)
        {
            float freq = fundamentalFreqHz * static_cast<float>(h);
            if (freq < 20.0f || freq >= maxNyquist)
                break;

            auto notchCoeffs = juce::dsp::IIR::Coefficients<float>::makeNotch(fileSr, freq, 8.0f);
            juce::dsp::IIR::Filter<float> notchFilter;
            notchFilter.coefficients = notchCoeffs;
            notchFilter.reset();

            for (int i = 0; i < numSamples; ++i)
                channelData[i] = notchFilter.processSample(channelData[i]);
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::denoiseSpectralRegion(double startRatio, double endRatio, float minFreqHz, float maxFreqHz, float reductionDb)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numSamples = endSample - startSample;
    if (numSamples < 64)
        return false;

    double fileSr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (fileSr <= 0.0) fileSr = 44100.0;
    float attenGain = juce::Decibels::decibelsToGain(-std::abs(reductionDb));

#if defined(OWMB_HAS_SIGNALSMITH_DSP)
    applySignalsmithStftBandMask(loadedVoice->buffer, startSample, numSamples, fileSr,
                                 minFreqHz, maxFreqHz, attenGain, 1.0f);
#else
    float centerFreq = std::sqrt(std::max(20.0f, minFreqHz) * std::min(static_cast<float>(fileSr * 0.49), maxFreqHz));
    float bandwidth = std::max(20.0f, maxFreqHz - minFreqHz);
    float q = std::max(0.2f, centerFreq / bandwidth);

    int numChannels = loadedVoice->buffer.getNumChannels();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto bpCoeffs = juce::dsp::IIR::Coefficients<float>::makeBandPass(fileSr, centerFreq, q);
        juce::dsp::IIR::Filter<float> bpFilter;
        bpFilter.coefficients = bpCoeffs;
        bpFilter.reset();

        float* channelData = loadedVoice->buffer.getWritePointer(ch, startSample);
        for (int i = 0; i < numSamples; ++i)
        {
            float bandVal = bpFilter.processSample(channelData[i]);
            channelData[i] = (channelData[i] - bandVal) + bandVal * attenGain;
        }
    }
#endif

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::deClickSpectralRegion(double startRatio, double endRatio, float /*minFreqHz*/, float /*maxFreqHz*/, float sensitivity)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() < 64)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(startRatio * totalSamples));
    const int endIdx = juce::jlimit(startIdx + 16, totalSamples, static_cast<int>(endRatio * totalSamples));
    const int len = endIdx - startIdx;
    const float sens = juce::jlimit(0.1f, 1.0f, sensitivity);
    const float threshMult = 8.0f - 5.0f * sens; // 7.5 down to 3.0

    int repairedCount = 0;
    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
        // Compute local energy threshold using a rolling absolute-derivative estimate
        double sumAbsDiff = 0.0;
        for (int i = 1; i < len; ++i)
            sumAbsDiff += std::abs(data[i] - data[i - 1]);
        const float avgDiff = static_cast<float>(sumAbsDiff / std::max(1, len - 1));
        const float spikeThresh = std::max(0.08f, avgDiff * threshMult);

        int i = 2;
        while (i < len - 3)
        {
            const float d1 = std::abs(data[i] - data[i - 1]);
            const float d2 = std::abs(data[i + 1] - data[i]);
            if (d1 > spikeThresh && d2 > spikeThresh * 0.6f)
            {
                const int clickStart = std::max(0, i - 1);
                int clickEnd = std::min(len - 1, i + 2);
                while (clickEnd < len - 2 && clickEnd - clickStart < 24 &&
                       std::abs(data[clickEnd] - data[clickEnd - 1]) > spikeThresh * 0.7f)
                    ++clickEnd;

                // Smooth linear/Hermite bridge across the detected click
                const float y0 = data[clickStart];
                const float y1 = data[clickEnd];
                const int span = clickEnd - clickStart;
                for (int k = 1; k < span; ++k)
                {
                    const float t = static_cast<float>(k) / static_cast<float>(span);
                    data[clickStart + k] = y0 + (y1 - y0) * t;
                }
                ++repairedCount;
                i = clickEnd + 1;
            }
            else
            {
                ++i;
            }
        }
    }

    if (repairedCount > 0)
    {
        rebuildWaveformPeaks();
        replaceEditedSampleInMemory();
    }
    return true;
}

bool AudioEngine::deClipSpectralRegion(double startRatio, double endRatio, float threshold)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() < 32)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(startRatio * totalSamples));
    const int endIdx = juce::jlimit(startIdx + 16, totalSamples, static_cast<int>(endRatio * totalSamples));
    const int len = endIdx - startIdx;
    const float thresh = juce::jlimit(0.5f, 0.999f, threshold);

    bool anyChanged = false;
    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
        int i = 2;
        while (i < len - 3)
        {
            if (std::abs(data[i]) >= thresh)
            {
                const int cStart = std::max(1, i - 1);
                int cEnd = i;
                while (cEnd < len - 2 && cEnd - cStart < 64 && std::abs(data[cEnd]) >= thresh)
                    ++cEnd;

                // Estimate entry and exit slopes to reconstruct a rounded peak crest
                const float y0 = data[cStart];
                const float y1 = data[cEnd];
                const float m0 = (data[cStart] - data[cStart - 1]);
                const float m1 = (data[cEnd + 1] - data[cEnd]);
                const float span = static_cast<float>(cEnd - cStart);
                if (span >= 1.0f)
                {
                    for (int k = 1; k < cEnd - cStart; ++k)
                    {
                        const float t = static_cast<float>(k) / span;
                        const float t2 = t * t;
                        const float t3 = t2 * t;
                        const float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
                        const float h10 = t3 - 2.0f * t2 + t;
                        const float h01 = -2.0f * t3 + 3.0f * t2;
                        const float h11 = t3 - t2;
                        const float val = h00 * y0 + h10 * (m0 * span * 0.5f) + h01 * y1 + h11 * (m1 * span * 0.5f);
                        data[cStart + k] = juce::jlimit(-1.0f, 1.0f, val);
                    }
                    anyChanged = true;
                }
                i = cEnd + 1;
            }
            else
            {
                ++i;
            }
        }
    }

    if (anyChanged)
    {
        rebuildWaveformPeaks();
        replaceEditedSampleInMemory();
    }
    return true;
}

bool AudioEngine::dePlosiveSpectralRegion(double startRatio, double endRatio, float cutoffHz, float reductionDb)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() < 64)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(startRatio * totalSamples));
    const int endIdx = juce::jlimit(startIdx + 32, totalSamples, static_cast<int>(endRatio * totalSamples));
    const int len = endIdx - startIdx;
    const double sr = (loadedVoice->bufferSampleRate > 0.0) ? loadedVoice->bufferSampleRate : 44100.0;
    const float atten = juce::Decibels::decibelsToGain(-std::abs(reductionDb));

#if defined(OWMB_HAS_SIGNALSMITH_DSP)
    applySignalsmithStftBandMask(loadedVoice->buffer, startIdx, len, sr, 20.0f, cutoffHz, atten, 1.0f);
#else
    const float alpha = static_cast<float>(std::exp(-2.0 * juce::MathConstants<double>::pi * cutoffHz / sr));
    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
        float lp = 0.0f;
        for (int i = 0; i < len; ++i)
        {
            const float x = data[i];
            lp = (1.0f - alpha) * x + alpha * lp;
            const float hp = x - lp;
            data[i] = hp + lp * atten;
        }
    }
#endif

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::deEssSpectralRegion(double startRatio, double endRatio, float minFreqHz, float maxFreqHz, float reductionDb)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() < 64)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(startRatio * totalSamples));
    const int endIdx = juce::jlimit(startIdx + 32, totalSamples, static_cast<int>(endRatio * totalSamples));
    const int len = endIdx - startIdx;
    const double sr = (loadedVoice->bufferSampleRate > 0.0) ? loadedVoice->bufferSampleRate : 44100.0;
    const float minGain = juce::Decibels::decibelsToGain(-std::abs(reductionDb));

    const float centerFreq = std::sqrt(std::max(1000.0f, minFreqHz) * std::min(static_cast<float>(sr * 0.48), maxFreqHz));
    const float bandwidth = std::max(500.0f, maxFreqHz - minFreqHz);
    const float q = std::max(0.4f, centerFreq / bandwidth);
    const float envAtk = static_cast<float>(std::exp(-1.0 / (0.002 * sr)));
    const float envRel = static_cast<float>(std::exp(-1.0 / (0.035 * sr)));
    const float sibThresh = 0.06f;

    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        auto bpCoeffs = juce::dsp::IIR::Coefficients<float>::makeBandPass(sr, centerFreq, q);
        juce::dsp::IIR::Filter<float> bp;
        bp.coefficients = bpCoeffs;
        bp.reset();

        float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
        float env = 0.0f;
        for (int i = 0; i < len; ++i)
        {
            const float x = data[i];
            const float sib = bp.processSample(x);
            const float mag = std::abs(sib);
            env = (mag > env) ? (envAtk * env + (1.0f - envAtk) * mag)
                              : (envRel * env + (1.0f - envRel) * mag);
            const float excess = (env > sibThresh) ? juce::jlimit(0.0f, 1.0f, (env - sibThresh) / (sibThresh * 2.0f)) : 0.0f;
            const float g = 1.0f - excess * (1.0f - minGain);
            data[i] = (x - sib) + sib * g;
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::learnSpectralNoiseProfile(double startRatio, double endRatio)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() < 64)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(startRatio * totalSamples));
    const int endIdx = juce::jlimit(startIdx + 64, totalSamples, static_cast<int>(endRatio * totalSamples));
    const int len = endIdx - startIdx;
    const int numCh = loadedVoice->buffer.getNumChannels();

    constexpr int fftOrder = 10; // 1024-pt FFT
    constexpr int fftSize = 1 << fftOrder;
    constexpr int numBins = fftSize / 2 + 1;
    juce::dsp::FFT fft(fftOrder);
    juce::dsp::WindowingFunction<float> window(fftSize, juce::dsp::WindowingFunction<float>::hann);

    learnedNoiseProfile.assign(numBins, 0.0f);
    learnedNoiseFftSize = fftSize;
    std::vector<float> fftBuf(fftSize * 2, 0.0f);
    int frames = 0;

    for (int pos = 0; pos + fftSize <= std::max(len, fftSize); pos += fftSize / 2)
    {
        std::fill(fftBuf.begin(), fftBuf.end(), 0.0f);
        for (int i = 0; i < fftSize && (pos + i) < len; ++i)
        {
            float s = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
                s += loadedVoice->buffer.getSample(ch, startIdx + pos + i);
            fftBuf[static_cast<size_t>(i)] = s / static_cast<float>(numCh);
        }
        window.multiplyWithWindowingTable(fftBuf.data(), fftSize);
        fft.performFrequencyOnlyForwardTransform(fftBuf.data());
        for (int b = 0; b < numBins; ++b)
            learnedNoiseProfile[static_cast<size_t>(b)] += fftBuf[static_cast<size_t>(b)];
        ++frames;
        if (pos + fftSize >= len)
            break;
    }

    if (frames <= 0)
    {
        learnedNoiseProfile.clear();
        return false;
    }

    for (float& v : learnedNoiseProfile)
        v /= static_cast<float>(frames);
    return true;
}

bool AudioEngine::hasLearnedNoiseProfile() const
{
    const juce::ScopedLock sl(uiDataLock);
    return !learnedNoiseProfile.empty();
}

bool AudioEngine::applyLearnedNoiseReduction(double startRatio, double endRatio, float reductionDb)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() < 64 || learnedNoiseProfile.empty())
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(startRatio * totalSamples));
    const int endIdx = juce::jlimit(startIdx + 64, totalSamples, static_cast<int>(endRatio * totalSamples));
    const int len = endIdx - startIdx;
    const int numCh = loadedVoice->buffer.getNumChannels();

    constexpr int fftOrder = 10;
    constexpr int fftSize = 1 << fftOrder;
    constexpr int hop = fftSize / 4; // 75% overlap-add for clean reconstruction
    constexpr int numBins = fftSize / 2 + 1;
    if (static_cast<int>(learnedNoiseProfile.size()) != numBins)
        return false;

    juce::dsp::FFT fft(fftOrder);
    juce::dsp::WindowingFunction<float> window(fftSize, juce::dsp::WindowingFunction<float>::hann);
    const float floorGain = juce::Decibels::decibelsToGain(-std::abs(reductionDb));
    constexpr float overSub = 1.6f;

    std::vector<float> fftBuf(fftSize * 2, 0.0f);
    std::vector<float> outAccum(static_cast<size_t>(len), 0.0f);
    std::vector<float> winAccum(static_cast<size_t>(len), 0.0f);
    std::vector<float> winWeights(fftSize, 1.0f);
    window.multiplyWithWindowingTable(winWeights.data(), fftSize);

    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* src = loadedVoice->buffer.getReadPointer(ch, startIdx);
        std::fill(outAccum.begin(), outAccum.end(), 0.0f);
        std::fill(winAccum.begin(), winAccum.end(), 0.0f);

        for (int pos = 0; pos < len; pos += hop)
        {
            std::fill(fftBuf.begin(), fftBuf.end(), 0.0f);
            const int avail = std::min(fftSize, len - pos);
            for (int i = 0; i < avail; ++i)
                fftBuf[static_cast<size_t>(i)] = src[pos + i] * winWeights[static_cast<size_t>(i)];

            fft.performRealOnlyForwardTransform(fftBuf.data(), true);

            for (int b = 0; b < numBins; ++b)
            {
                const float re = fftBuf[static_cast<size_t>(b * 2)];
                const float im = fftBuf[static_cast<size_t>(b * 2 + 1)];
                const float mag = std::sqrt(re * re + im * im);
                const float noise = learnedNoiseProfile[static_cast<size_t>(b)] * overSub;
                const float gain = (mag > 1.0e-6f)
                                       ? juce::jlimit(floorGain, 1.0f, (mag - noise) / mag)
                                       : floorGain;
                fftBuf[static_cast<size_t>(b * 2)] = re * gain;
                fftBuf[static_cast<size_t>(b * 2 + 1)] = im * gain;
            }

            fft.performRealOnlyInverseTransform(fftBuf.data());
            for (int i = 0; i < avail; ++i)
            {
                outAccum[static_cast<size_t>(pos + i)] += fftBuf[static_cast<size_t>(i)] * winWeights[static_cast<size_t>(i)];
                winAccum[static_cast<size_t>(pos + i)] += winWeights[static_cast<size_t>(i)] * winWeights[static_cast<size_t>(i)];
            }
        }

        float* dst = loadedVoice->buffer.getWritePointer(ch, startIdx);
        for (int i = 0; i < len; ++i)
        {
            const float norm = winAccum[static_cast<size_t>(i)];
            if (norm > 1.0e-5f)
                dst[i] = juce::jlimit(-1.0f, 1.0f, outAccum[static_cast<size_t>(i)] / norm);
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::spectralDeBleedRegion(double startRatio, double endRatio, float minFreqHz, float maxFreqHz, float reductionDb)
{
    return denoiseSpectralRegion(startRatio, endRatio, minFreqHz, maxFreqHz, reductionDb);
}

bool AudioEngine::findBestLoopPoints(double& outLoopInRatio, double& outLoopOutRatio, double minLoopMs)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() < 256)
        return false;

    const int total = loadedVoice->buffer.getNumSamples();
    const int numCh = loadedVoice->buffer.getNumChannels();
    const double sr = (loadedVoice->bufferSampleRate > 0.0) ? loadedVoice->bufferSampleRate : 44100.0;
    const int minLoopSamples = std::max(128, static_cast<int>(std::llround((minLoopMs / 1000.0) * sr)));
    if (total < minLoopSamples + 256)
        return false;

    // Build mono analysis signal for fast correlation
    std::vector<float> mono(static_cast<size_t>(total), 0.0f);
    const float invCh = 1.0f / static_cast<float>(numCh);
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* rd = loadedVoice->buffer.getReadPointer(ch);
        for (int i = 0; i < total; ++i)
            mono[static_cast<size_t>(i)] += rd[i] * invCh;
    }

    // Collect upward zero-crossings in the sustain start region (15%..55%) and end region (50%..95%)
    const int sMin = static_cast<int>(total * 0.15);
    const int sMax = static_cast<int>(total * 0.55);
    const int eMin = std::max(sMin + minLoopSamples, static_cast<int>(total * 0.50));
    const int eMax = std::min(total - 64, static_cast<int>(total * 0.95));

    const int winLen = std::clamp(static_cast<int>(sr * 0.015), 64, 512); // 15 ms correlation window

    auto gatherCrossings = [&](int lo, int hi, int maxCount) {
        std::vector<int> pts;
        const int step = std::max(1, (hi - lo) / 2000);
        for (int i = std::max(1, lo); i < hi - winLen; i += step)
        {
            if (mono[static_cast<size_t>(i - 1)] <= 0.0f && mono[static_cast<size_t>(i)] > 0.0f)
                pts.push_back(i);
            if (static_cast<int>(pts.size()) >= maxCount)
                break;
        }
        return pts;
    };

    auto starts = gatherCrossings(sMin, sMax, 48);
    auto ends = gatherCrossings(eMin, eMax, 64);
    if (starts.empty() || ends.empty())
    {
        // Fallback: safe evenly spaced ratios
        outLoopInRatio = 0.25;
        outLoopOutRatio = 0.85;
        setLoopPoints(outLoopInRatio, outLoopOutRatio);
        setLoopMarkersSet(true);
        setLooping(true);
        return true;
    }

    double bestScore = -2.0;
    int bestStart = starts.front();
    int bestEnd = ends.back();

    for (int sIdx : starts)
    {
        double normS = 0.0;
        for (int k = 0; k < winLen; ++k)
        {
            const double v = mono[static_cast<size_t>(sIdx + k)];
            normS += v * v;
        }
        if (normS < 1.0e-7)
            continue;

        for (int eIdx : ends)
        {
            if (eIdx - sIdx < minLoopSamples)
                continue;

            double dot = 0.0;
            double normE = 0.0;
            for (int k = 0; k < winLen; ++k)
            {
                const double vs = mono[static_cast<size_t>(sIdx + k)];
                const double ve = mono[static_cast<size_t>(eIdx + k)];
                dot += vs * ve;
                normE += ve * ve;
            }
            if (normE < 1.0e-7)
                continue;

            const double corr = dot / std::sqrt(normS * normE);
            // Slightly prefer longer loops when correlation is nearly identical
            const double lenBonus = 0.03 * (static_cast<double>(eIdx - sIdx) / static_cast<double>(total));
            const double score = corr + lenBonus;
            if (score > bestScore)
            {
                bestScore = score;
                bestStart = sIdx;
                bestEnd = eIdx;
            }
        }
    }

    outLoopInRatio = juce::jlimit(0.0, 0.99, static_cast<double>(bestStart) / static_cast<double>(total));
    outLoopOutRatio = juce::jlimit(outLoopInRatio + 0.005, 1.0, static_cast<double>(bestEnd) / static_cast<double>(total));
    setLoopPoints(outLoopInRatio, outLoopOutRatio);
    setLoopMarkersSet(true);
    setLooping(true);
    return true;
}

bool AudioEngine::separateHarmonicPercussive(double startRatio, double endRatio, bool keepHarmonic)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() < 512)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(startRatio * totalSamples));
    const int endIdx = juce::jlimit(startIdx + 256, totalSamples, static_cast<int>(endRatio * totalSamples));
    const int len = endIdx - startIdx;
    const int numCh = loadedVoice->buffer.getNumChannels();

    constexpr int fftOrder = 10; // 1024-pt FFT
    constexpr int fftSize = 1 << fftOrder;
    constexpr int hop = fftSize / 4;
    constexpr int numBins = fftSize / 2 + 1;

    if (len < fftSize)
        return false;

    const int numFrames = 1 + (len - 1) / hop;
    juce::dsp::FFT fft(fftOrder);
    juce::dsp::WindowingFunction<float> window(fftSize, juce::dsp::WindowingFunction<float>::hann);

    std::vector<float> winWeights(fftSize, 1.0f);
    window.multiplyWithWindowingTable(winWeights.data(), fftSize);

    // 1. Compute mono magnitude spectrogram [frame * numBins + bin]
    std::vector<float> magSpec(static_cast<size_t>(numFrames) * numBins, 0.0f);
    std::vector<float> fftBuf(fftSize * 2, 0.0f);

    for (int f = 0; f < numFrames; ++f)
    {
        const int pos = f * hop;
        const int avail = std::min(fftSize, len - pos);
        std::fill(fftBuf.begin(), fftBuf.end(), 0.0f);
        for (int i = 0; i < avail; ++i)
        {
            float s = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
                s += loadedVoice->buffer.getSample(ch, startIdx + pos + i);
            fftBuf[static_cast<size_t>(i)] = (s / static_cast<float>(numCh)) * winWeights[static_cast<size_t>(i)];
        }
        fft.performRealOnlyForwardTransform(fftBuf.data(), true);
        for (int b = 0; b < numBins; ++b)
        {
            const float re = fftBuf[static_cast<size_t>(b * 2)];
            const float im = fftBuf[static_cast<size_t>(b * 2 + 1)];
            magSpec[static_cast<size_t>(f) * numBins + static_cast<size_t>(b)] = std::sqrt(re * re + im * im);
        }
    }

    // 2. Compute soft HPSS mask using horizontal (time) and vertical (freq) median filters
    constexpr int halfWin = 4; // 9-tap median filter
    std::vector<float> mask(static_cast<size_t>(numFrames) * numBins, 0.5f);
    std::array<float, halfWin * 2 + 1> scratch {};

    auto medianOf = [&](int count) -> float {
        std::nth_element(scratch.begin(), scratch.begin() + count / 2, scratch.begin() + count);
        return scratch[static_cast<size_t>(count / 2)];
    };

    for (int f = 0; f < numFrames; ++f)
    {
        const int fLo = std::max(0, f - halfWin);
        const int fHi = std::min(numFrames - 1, f + halfWin);
        for (int b = 0; b < numBins; ++b)
        {
            int hc = 0;
            for (int ff = fLo; ff <= fHi; ++ff)
                scratch[static_cast<size_t>(hc++)] = magSpec[static_cast<size_t>(ff) * numBins + static_cast<size_t>(b)];
            const float hMed = medianOf(hc);

            const int bLo = std::max(0, b - halfWin);
            const int bHi = std::min(numBins - 1, b + halfWin);
            int pc = 0;
            for (int bb = bLo; bb <= bHi; ++bb)
                scratch[static_cast<size_t>(pc++)] = magSpec[static_cast<size_t>(f) * numBins + static_cast<size_t>(bb)];
            const float pMed = medianOf(pc);

            const float h2 = hMed * hMed;
            const float p2 = pMed * pMed;
            const float mH = (h2 + p2 > 1.0e-12f) ? (h2 / (h2 + p2)) : 0.5f;
            mask[static_cast<size_t>(f) * numBins + static_cast<size_t>(b)] = keepHarmonic ? mH : (1.0f - mH);
        }
    }

    // 3. Apply shared phase-coherent HPSS mask to every channel via overlap-add
    std::vector<float> outAccum(static_cast<size_t>(len), 0.0f);
    std::vector<float> winAccum(static_cast<size_t>(len), 0.0f);

    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* src = loadedVoice->buffer.getReadPointer(ch, startIdx);
        std::fill(outAccum.begin(), outAccum.end(), 0.0f);
        std::fill(winAccum.begin(), winAccum.end(), 0.0f);

        for (int f = 0; f < numFrames; ++f)
        {
            const int pos = f * hop;
            const int avail = std::min(fftSize, len - pos);
            std::fill(fftBuf.begin(), fftBuf.end(), 0.0f);
            for (int i = 0; i < avail; ++i)
                fftBuf[static_cast<size_t>(i)] = src[pos + i] * winWeights[static_cast<size_t>(i)];

            fft.performRealOnlyForwardTransform(fftBuf.data(), true);
            const size_t rowOff = static_cast<size_t>(f) * numBins;
            for (int b = 0; b < numBins; ++b)
            {
                const float g = mask[rowOff + static_cast<size_t>(b)];
                fftBuf[static_cast<size_t>(b * 2)] *= g;
                fftBuf[static_cast<size_t>(b * 2 + 1)] *= g;
            }
            fft.performRealOnlyInverseTransform(fftBuf.data());

            for (int i = 0; i < avail; ++i)
            {
                outAccum[static_cast<size_t>(pos + i)] += fftBuf[static_cast<size_t>(i)] * winWeights[static_cast<size_t>(i)];
                winAccum[static_cast<size_t>(pos + i)] += winWeights[static_cast<size_t>(i)] * winWeights[static_cast<size_t>(i)];
            }
        }

        float* dst = loadedVoice->buffer.getWritePointer(ch, startIdx);
        for (int i = 0; i < len; ++i)
        {
            const float norm = winAccum[static_cast<size_t>(i)];
            if (norm > 1.0e-5f)
                dst[i] = juce::jlimit(-1.0f, 1.0f, outAccum[static_cast<size_t>(i)] / norm);
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::timeStretchAndPitchShift(double stretchRatio, float semitones)
{
#if defined(OWMB_HAS_SIGNALSMITH_STRETCH)
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() < 64)
        return false;

    const double clampedStretch = juce::jlimit(0.25, 4.0, stretchRatio);
    const float clampedSemi = juce::jlimit(-24.0f, 24.0f, semitones);

    const int numChannels = loadedVoice->buffer.getNumChannels();
    const int inSamples = loadedVoice->buffer.getNumSamples();
    const int outSamples = std::max(64, static_cast<int>(std::llround(static_cast<double>(inSamples) * clampedStretch)));

    double fileSr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (fileSr <= 0.0) fileSr = 44100.0;

    signalsmith::stretch::SignalsmithStretch<float> stretch;
    stretch.presetDefault(numChannels, static_cast<float>(fileSr));
    stretch.setTransposeSemitones(clampedSemi);

    const int inLat = stretch.inputLatency();
    const int outLat = stretch.outputLatency();
    const int paddedInLen = inSamples + inLat + outLat;
    const int paddedOutLen = outSamples + outLat;

    juce::AudioBuffer<float> paddedIn(numChannels, paddedInLen);
    paddedIn.clear();
    for (int ch = 0; ch < numChannels; ++ch)
        paddedIn.copyFrom(ch, inLat, loadedVoice->buffer, ch, 0, inSamples);

    juce::AudioBuffer<float> paddedOut(numChannels, paddedOutLen);
    paddedOut.clear();

    std::vector<const float*> inPtrs(static_cast<size_t>(numChannels));
    std::vector<float*> outPtrs(static_cast<size_t>(numChannels));
    for (int ch = 0; ch < numChannels; ++ch)
    {
        inPtrs[static_cast<size_t>(ch)] = paddedIn.getReadPointer(ch);
        outPtrs[static_cast<size_t>(ch)] = paddedOut.getWritePointer(ch);
    }

    stretch.process(inPtrs, paddedInLen, outPtrs, paddedOutLen);

    juce::AudioBuffer<float> finalBuf(numChannels, outSamples);
    for (int ch = 0; ch < numChannels; ++ch)
        finalBuf.copyFrom(ch, 0, paddedOut, ch, outLat, outSamples);

    loadedVoice->buffer = std::move(finalBuf);
    sampleStartRatioAtomic.store(0.0, std::memory_order_relaxed);
    sampleEndRatioAtomic.store(1.0, std::memory_order_relaxed);
    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
#else
    juce::ignoreUnused(stretchRatio, semitones);
    return false;
#endif
}

bool AudioEngine::widenSpectralRegion(double startRatio, double endRatio, float minFreqHz, float maxFreqHz, float widthFactor)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0 || loadedVoice->buffer.getNumChannels() < 2)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numSamples = endSample - startSample;
    if (numSamples < 64)
        return false;

    double fileSr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (fileSr <= 0.0) fileSr = 44100.0;
    float centerFreq = std::sqrt(std::max(20.0f, minFreqHz) * std::min(static_cast<float>(fileSr * 0.49), maxFreqHz));
    float bandwidth = std::max(20.0f, maxFreqHz - minFreqHz);
    float q = std::max(0.2f, centerFreq / bandwidth);

    auto bpCoeffsL = juce::dsp::IIR::Coefficients<float>::makeBandPass(fileSr, centerFreq, q);
    auto bpCoeffsR = juce::dsp::IIR::Coefficients<float>::makeBandPass(fileSr, centerFreq, q);
    juce::dsp::IIR::Filter<float> filterL, filterR;
    filterL.coefficients = bpCoeffsL; filterL.reset();
    filterR.coefficients = bpCoeffsR; filterR.reset();

    float* dataL = loadedVoice->buffer.getWritePointer(0, startSample);
    float* dataR = loadedVoice->buffer.getWritePointer(1, startSample);

    for (int i = 0; i < numSamples; ++i)
    {
        float bL = filterL.processSample(dataL[i]);
        float bR = filterR.processSample(dataR[i]);

        float mid = 0.5f * (bL + bR);
        float side = 0.5f * (bL - bR) * widthFactor;

        float newBL = mid + side;
        float newBR = mid - side;

        dataL[i] = (dataL[i] - bL) + newBL;
        dataR[i] = (dataR[i] - bR) + newBR;
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::saturateSpectralRegion(double startRatio, double endRatio, float minFreqHz, float maxFreqHz, float driveAmount)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numSamples = endSample - startSample;
    if (numSamples < 64)
        return false;

    double fileSr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (fileSr <= 0.0) fileSr = 44100.0;
    float centerFreq = std::sqrt(std::max(20.0f, minFreqHz) * std::min(static_cast<float>(fileSr * 0.49), maxFreqHz));
    float bandwidth = std::max(20.0f, maxFreqHz - minFreqHz);
    float q = std::max(0.2f, centerFreq / bandwidth);

    float drive = 1.0f + juce::jlimit(0.1f, 2.0f, driveAmount) * 2.5f;

    int numChannels = loadedVoice->buffer.getNumChannels();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto bpCoeffs = juce::dsp::IIR::Coefficients<float>::makeBandPass(fileSr, centerFreq, q);
        juce::dsp::IIR::Filter<float> bpFilter;
        bpFilter.coefficients = bpCoeffs;
        bpFilter.reset();

        float* channelData = loadedVoice->buffer.getWritePointer(ch, startSample);
        for (int i = 0; i < numSamples; ++i)
        {
            float bandVal = bpFilter.processSample(channelData[i]);
            float satVal = std::tanh(bandVal * drive) / std::sqrt(drive);
            channelData[i] = (channelData[i] - bandVal) + satVal;
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::reverseSelection(double startRatio, double endRatio)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numSamples = endSample - startSample;
    if (numSamples <= 1)
        return false;

    int numChannels = loadedVoice->buffer.getNumChannels();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startSample);
        std::reverse(data, data + numSamples);
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::deverbSelection(double startRatio, double endRatio, float amount)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numSamples = endSample - startSample;
    if (numSamples <= 100)
        return false;

    double fileSr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (fileSr <= 0.0) fileSr = 44100.0;
    float sr = static_cast<float>(fileSr);

    // Time constants for envelope tracking and anti-pop gain smoothing
    float attackTime = 0.004f;        // 4ms smooth transient attack
    float releaseFast = 0.020f;       // 20ms short-term energy follower
    float decaySlow = 0.140f;         // 140ms reverberant tail decay tracker
    float gainSmoothingTime = 0.010f; // 10ms gain smoothing to eliminate all clicks & AM pops

    float aFastAttack = std::exp(-1.0f / (sr * attackTime));
    float aFastRelease = std::exp(-1.0f / (sr * releaseFast));
    float aSlowDecay = std::exp(-1.0f / (sr * decaySlow));
    float aGainSmooth = 1.0f - std::exp(-1.0f / (sr * gainSmoothingTime));

    float suppressionStrength = juce::jlimit(0.0f, 1.0f, amount);
    float gainFloor = juce::jmax(0.15f, 1.0f - suppressionStrength * 0.82f); // Gentle gain floor (-16dB max)

    int numChannels = loadedVoice->buffer.getNumChannels();
    std::vector<float> smoothedGains(static_cast<size_t>(numSamples), 1.0f);

    // 5ms crossfade at region boundaries to prevent edge clicks
    int crossfadeLen = std::min(numSamples / 4, static_cast<int>(sr * 0.005f));

    for (int ch = 0; ch < numChannels; ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startSample);

        float fastEnv = 0.0f;
        float slowEnv = 0.0f;
        float currentGain = 1.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            float absVal = std::abs(data[i]);

            // Short-term envelope (smoothed to prevent wave-cycle tracking)
            if (absVal > fastEnv)
                fastEnv = aFastAttack * fastEnv + (1.0f - aFastAttack) * absVal;
            else
                fastEnv = aFastRelease * fastEnv + (1.0f - aFastRelease) * absVal;

            // Long-term reverberant tail envelope
            if (absVal > slowEnv)
                slowEnv = aFastAttack * slowEnv + (1.0f - aFastAttack) * absVal;
            else
                slowEnv = aSlowDecay * slowEnv + (1.0f - aSlowDecay) * absVal;

            // Compute target attenuation based on transient-to-tail ratio
            float targetGain = 1.0f;
            if (slowEnv > 1e-5f)
            {
                float ratio = fastEnv / slowEnv;
                if (ratio < 1.0f)
                {
                    float atten = std::pow(ratio, 1.4f * suppressionStrength);
                    targetGain = gainFloor + (1.0f - gainFloor) * atten;
                }
            }

            // Low-pass filter the gain curve (eliminates clicking, buzzing and pops)
            currentGain += aGainSmooth * (targetGain - currentGain);
            smoothedGains[static_cast<size_t>(i)] = currentGain;
        }

        // Apply smoothed gain curve with boundary cosine crossfades
        for (int i = 0; i < numSamples; ++i)
        {
            float g = smoothedGains[static_cast<size_t>(i)];

            if (crossfadeLen > 0)
            {
                if (i < crossfadeLen)
                {
                    float fade = 0.5f * (1.0f - std::cos(juce::MathConstants<float>::pi * (static_cast<float>(i) / static_cast<float>(crossfadeLen))));
                    g = 1.0f + fade * (g - 1.0f);
                }
                else if (i >= numSamples - crossfadeLen)
                {
                    float remaining = static_cast<float>(numSamples - 1 - i);
                    float fade = 0.5f * (1.0f - std::cos(juce::MathConstants<float>::pi * (remaining / static_cast<float>(crossfadeLen))));
                    g = 1.0f + fade * (g - 1.0f);
                }
            }

            data[i] *= g;
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::adjustGainSelection(double startRatio, double endRatio, float gaindB)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numSamples = endSample - startSample;
    if (numSamples <= 0)
        return false;

    float gainLinear = juce::Decibels::decibelsToGain(gaindB);
    int numChannels = loadedVoice->buffer.getNumChannels();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        loadedVoice->buffer.applyGain(ch, startSample, numSamples, gainLinear);
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::applyHighPassFilter(double startRatio, double endRatio, float cutoffHz)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numSamples = endSample - startSample;
    if (numSamples < 32)
        return false;

    double fileSr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (fileSr <= 0.0) fileSr = 44100.0;
    auto coeffs = juce::dsp::IIR::Coefficients<float>::makeHighPass(fileSr, cutoffHz, 0.707f);

    int numChannels = loadedVoice->buffer.getNumChannels();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        juce::dsp::IIR::Filter<float> filter;
        filter.coefficients = coeffs;
        filter.reset();

        float* channelData = loadedVoice->buffer.getWritePointer(ch, startSample);
        for (int i = 0; i < numSamples; ++i)
        {
            channelData[i] = filter.processSample(channelData[i]);
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::autoTrimSilence()
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int numChannels = loadedVoice->buffer.getNumChannels();
    float threshold = 0.002f; // -54 dBFS

    int startSample = 0;
    for (int i = 0; i < totalSamples; ++i)
    {
        float maxSample = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float s = std::abs(loadedVoice->buffer.getSample(ch, i));
            if (s > maxSample) maxSample = s;
        }
        if (maxSample >= threshold)
        {
            startSample = std::max(0, i - 64);
            break;
        }
    }

    int endSample = totalSamples - 1;
    for (int i = totalSamples - 1; i >= startSample; --i)
    {
        float maxSample = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float s = std::abs(loadedVoice->buffer.getSample(ch, i));
            if (s > maxSample) maxSample = s;
        }
        if (maxSample >= threshold)
        {
            endSample = std::min(totalSamples, i + 64);
            break;
        }
    }

    if (endSample <= startSample) return false;
    double startR = static_cast<double>(startSample) / totalSamples;
    double endR = static_cast<double>(endSample) / totalSamples;
    return cropLoadedSample(startR, endR);
}

bool AudioEngine::invertPhaseSelection(double startRatio, double endRatio)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    startRatio = juce::jlimit(0.0, 1.0, startRatio);
    endRatio = juce::jlimit(0.0, 1.0, endRatio);
    if (endRatio <= startRatio + 0.0001)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startSample = static_cast<int>(startRatio * totalSamples);
    int endSample = static_cast<int>(endRatio * totalSamples);
    int numSamples = endSample - startSample;
    if (numSamples <= 0)
        return false;

    int numChannels = loadedVoice->buffer.getNumChannels();
    for (int ch = 0; ch < numChannels; ++ch)
    {
        loadedVoice->buffer.applyGain(ch, startSample, numSamples, -1.0f);
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::changeSampleSpeed(double speedMultiplier)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0 || speedMultiplier <= 0.05 || speedMultiplier >= 20.0)
        return false;

    int origSamples = loadedVoice->buffer.getNumSamples();
    int numChannels = loadedVoice->buffer.getNumChannels();
    int newNumSamples = static_cast<int>(origSamples / speedMultiplier);
    if (newNumSamples <= 10) return false;

    juce::AudioBuffer<float> resampledBuffer(numChannels, newNumSamples);
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const float* src = loadedVoice->buffer.getReadPointer(ch);
        float* dst = resampledBuffer.getWritePointer(ch);
        for (int i = 0; i < newNumSamples; ++i)
        {
            double srcPos = i * speedMultiplier;
            int srcIdx = static_cast<int>(srcPos);
            double frac = srcPos - srcIdx;
            if (srcIdx >= origSamples - 1)
            {
                dst[i] = src[origSamples - 1];
            }
            else
            {
                dst[i] = static_cast<float>((1.0 - frac) * src[srcIdx] + frac * src[srcIdx + 1]);
            }
        }
    }

    loadedVoice->buffer = std::move(resampledBuffer);
    sampleStartRatioAtomic.store(0.0, std::memory_order_relaxed);
    sampleEndRatioAtomic.store(1.0, std::memory_order_relaxed);
    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::applyFadesToBuffer(double fadeInMs, int fadeInType, double fadeOutMs, int fadeOutType)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    int numSamples = loadedVoice->buffer.getNumSamples();
    int startIdx = juce::jlimit(0, numSamples - 1, static_cast<int>(sampleStartRatioAtomic.load(std::memory_order_relaxed) * numSamples));
    int endIdx = juce::jlimit(startIdx + 1, numSamples, static_cast<int>(sampleEndRatioAtomic.load(std::memory_order_relaxed) * numSamples));
    int selSamples = endIdx - startIdx;
    if (selSamples <= 0) return false;

    double sr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (sr <= 0.0) sr = 44100.0;
    int fadeInSamples = std::min(selSamples, static_cast<int>((fadeInMs / 1000.0) * sr));
    int fadeOutSamples = std::min(selSamples, static_cast<int>((fadeOutMs / 1000.0) * sr));

    auto evalCurve = [](float t, int type) -> float {
        t = juce::jlimit(0.0f, 1.0f, t);
        if (type == 1) return std::sin(t * juce::MathConstants<float>::halfPi);
        if (type == 2) return t * t;
        return t;
    };

    int numChannels = loadedVoice->buffer.getNumChannels();

    if (fadeInSamples > 0)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
            for (int i = 0; i < fadeInSamples; ++i)
            {
                float gain = evalCurve(static_cast<float>(i) / fadeInSamples, fadeInType);
                data[i] *= gain;
            }
        }
    }

    if (fadeOutSamples > 0)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float* data = loadedVoice->buffer.getWritePointer(ch, endIdx - fadeOutSamples);
            for (int i = 0; i < fadeOutSamples; ++i)
            {
                float t = static_cast<float>(i) / fadeOutSamples;
                float gain = evalCurve(1.0f - t, fadeOutType);
                data[i] *= gain;
            }
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::applyLowPassFilter(double startRatio, double endRatio, float cutoffHz)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(startRatio * totalSamples));
    int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(endRatio * totalSamples));
    int len = endIdx - startIdx;
    if (len <= 2) return false;

    double sr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (sr <= 0.0) sr = 44100.0;

    auto coeffs = juce::IIRCoefficients::makeLowPass(sr, juce::jlimit(100.0, sr * 0.45, static_cast<double>(cutoffHz)));
    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        juce::IIRFilter filter;
        filter.setCoefficients(coeffs);
        filter.processSamples(loadedVoice->buffer.getWritePointer(ch, startIdx), len);
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::removeDcOffsetSelection(double startRatio, double endRatio)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(startRatio * totalSamples));
    int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(endRatio * totalSamples));
    int len = endIdx - startIdx;
    if (len <= 0) return false;

    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
        double sum = 0.0;
        for (int i = 0; i < len; ++i)
            sum += data[i];
        float mean = static_cast<float>(sum / static_cast<double>(len));
        for (int i = 0; i < len; ++i)
            data[i] -= mean;
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::monoSumSelection(double startRatio, double endRatio)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;
    if (loadedVoice->buffer.getNumChannels() < 2)
        return true;

    int totalSamples = loadedVoice->buffer.getNumSamples();
    int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(startRatio * totalSamples));
    int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(endRatio * totalSamples));
    int len = endIdx - startIdx;
    if (len <= 0) return false;

    float* left = loadedVoice->buffer.getWritePointer(0, startIdx);
    float* right = loadedVoice->buffer.getWritePointer(1, startIdx);
    for (int i = 0; i < len; ++i)
    {
        float mid = 0.5f * (left[i] + right[i]);
        left[i] = mid;
        right[i] = mid;
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::swapStereoChannelsSelection(double startRatio, double endRatio)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0 || loadedVoice->buffer.getNumChannels() < 2)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    if (len <= 0) return false;

    float* left = loadedVoice->buffer.getWritePointer(0, startIdx);
    float* right = loadedVoice->buffer.getWritePointer(1, startIdx);
    for (int i = 0; i < len; ++i)
        std::swap(left[i], right[i]);

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::invertChannelPhaseSelection(double startRatio, double endRatio, int channelIndex)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;
    if (channelIndex < 0 || channelIndex >= loadedVoice->buffer.getNumChannels())
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    if (len <= 0) return false;

    float* data = loadedVoice->buffer.getWritePointer(channelIndex, startIdx);
    for (int i = 0; i < len; ++i)
        data[i] = -data[i];

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::adjustStereoWidthSelection(double startRatio, double endRatio, float widthFactor)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0 || loadedVoice->buffer.getNumChannels() < 2)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    if (len <= 0) return false;

    const float w = juce::jlimit(0.0f, 3.0f, widthFactor);
    float* left = loadedVoice->buffer.getWritePointer(0, startIdx);
    float* right = loadedVoice->buffer.getWritePointer(1, startIdx);
    for (int i = 0; i < len; ++i)
    {
        const float mid = 0.5f * (left[i] + right[i]);
        const float side = 0.5f * (left[i] - right[i]) * w;
        left[i] = juce::jlimit(-1.0f, 1.0f, mid + side);
        right[i] = juce::jlimit(-1.0f, 1.0f, mid - side);
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::softClipSelection(double startRatio, double endRatio, float driveDb)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    if (len <= 0) return false;

    const float drive = juce::Decibels::decibelsToGain(juce::jlimit(0.5f, 24.0f, driveDb));
    const float norm = 1.0f / std::max(0.001f, std::tanh(drive));

    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
        for (int i = 0; i < len; ++i)
            data[i] = std::tanh(data[i] * drive) * norm;
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::hardLimitSelection(double startRatio, double endRatio, float ceilingDb)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    if (len <= 0) return false;

    const float ceiling = juce::Decibels::decibelsToGain(juce::jlimit(-24.0f, 0.0f, ceilingDb));
    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
        for (int i = 0; i < len; ++i)
            data[i] = juce::jlimit(-ceiling, ceiling, data[i]);
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::tiltEqSelection(double startRatio, double endRatio, float tiltDb)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    if (len <= 0) return false;

    const double sr = (loadedVoice->bufferSampleRate > 0.0) ? loadedVoice->bufferSampleRate : 44100.0;
    const float highGain = juce::Decibels::decibelsToGain(juce::jlimit(-12.0f, 12.0f, tiltDb));
    const float lowGain = juce::Decibels::decibelsToGain(juce::jlimit(-12.0f, 12.0f, -tiltDb));
    const float alpha = static_cast<float>(std::exp(-2.0 * juce::MathConstants<double>::pi * 1000.0 / sr));

    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
        float lp = 0.0f;
        for (int i = 0; i < len; ++i)
        {
            const float x = data[i];
            lp = (1.0f - alpha) * x + alpha * lp;
            const float hp = x - lp;
            data[i] = juce::jlimit(-1.0f, 1.0f, lp * lowGain + hp * highGain);
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::bitcrushSelection(double startRatio, double endRatio, int bits, int downsample)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    if (len <= 0) return false;

    const int effBits = juce::jlimit(4, 16, bits);
    const int effHold = juce::jlimit(1, 16, downsample);
    const float levels = static_cast<float>(1 << (effBits - 1));

    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
        float held = 0.0f;
        for (int i = 0; i < len; ++i)
        {
            if ((i % effHold) == 0)
                held = std::round(data[i] * levels) / levels;
            data[i] = juce::jlimit(-1.0f, 1.0f, held);
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::deClickEdgesSelection(double startRatio, double endRatio, double fadeMs)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    if (len < 4) return false;

    const double sr = (loadedVoice->bufferSampleRate > 0.0) ? loadedVoice->bufferSampleRate : 44100.0;
    const int fadeSamples = juce::jlimit(1, len / 2, static_cast<int>(std::llround((fadeMs / 1000.0) * sr)));

    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
        for (int i = 0; i < fadeSamples; ++i)
        {
            const float phase = static_cast<float>(i) / static_cast<float>(fadeSamples);
            const float env = 0.5f * (1.0f - std::cos(phase * juce::MathConstants<float>::pi));
            data[i] *= env;
            data[len - 1 - i] *= env;
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::copySelectionToClipboard(double startRatio, double endRatio)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    if (len <= 0) return false;

    const int numCh = loadedVoice->buffer.getNumChannels();
    editClipboardBuffer.setSize(numCh, len);
    for (int ch = 0; ch < numCh; ++ch)
        editClipboardBuffer.copyFrom(ch, 0, loadedVoice->buffer, ch, startIdx, len);
    editClipboardSampleRate = (loadedVoice->bufferSampleRate > 0.0) ? loadedVoice->bufferSampleRate : 44100.0;
    return true;
}

bool AudioEngine::hasEditClipboard() const
{
    const juce::ScopedLock sl(uiDataLock);
    return editClipboardBuffer.getNumSamples() > 0;
}

bool AudioEngine::pasteClipboardAt(double insertRatio, double endRatio, bool replaceSelection)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0 || editClipboardBuffer.getNumSamples() == 0)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int numCh = loadedVoice->buffer.getNumChannels();
    const int insertIdx = juce::jlimit(0, totalSamples, static_cast<int>(insertRatio * totalSamples));
    const int cutEndIdx = replaceSelection ? juce::jlimit(insertIdx, totalSamples, static_cast<int>(endRatio * totalSamples)) : insertIdx;
    const int clipLen = editClipboardBuffer.getNumSamples();
    const int tailLen = totalSamples - cutEndIdx;
    const int newTotal = insertIdx + clipLen + tailLen;
    if (newTotal <= 0) return false;

    juce::AudioBuffer<float> newBuf(numCh, newTotal);
    newBuf.clear();
    const int clipCh = editClipboardBuffer.getNumChannels();
    for (int ch = 0; ch < numCh; ++ch)
    {
        if (insertIdx > 0)
            newBuf.copyFrom(ch, 0, loadedVoice->buffer, ch, 0, insertIdx);
        newBuf.copyFrom(ch, insertIdx, editClipboardBuffer, std::min(ch, clipCh - 1), 0, clipLen);
        if (tailLen > 0)
            newBuf.copyFrom(ch, insertIdx + clipLen, loadedVoice->buffer, ch, cutEndIdx, tailLen);
    }

    loadedVoice->buffer = std::move(newBuf);
    stoppedPositionSecs.store(0.0, std::memory_order_relaxed);
    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::deleteSelection(double startRatio, double endRatio)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int tailLen = totalSamples - endIdx;
    const int newTotal = startIdx + tailLen;
    if (newTotal < 16) return false; // Never delete the entire buffer to zero

    const int numCh = loadedVoice->buffer.getNumChannels();
    juce::AudioBuffer<float> newBuf(numCh, newTotal);
    for (int ch = 0; ch < numCh; ++ch)
    {
        if (startIdx > 0)
            newBuf.copyFrom(ch, 0, loadedVoice->buffer, ch, 0, startIdx);
        if (tailLen > 0)
            newBuf.copyFrom(ch, startIdx, loadedVoice->buffer, ch, endIdx, tailLen);
    }

    loadedVoice->buffer = std::move(newBuf);
    sampleStartRatioAtomic.store(0.0, std::memory_order_relaxed);
    sampleEndRatioAtomic.store(1.0, std::memory_order_relaxed);
    stoppedPositionSecs.store(0.0, std::memory_order_relaxed);
    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::insertSilenceAt(double insertRatio, double durationSeconds)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0 || durationSeconds <= 0.0)
        return false;

    const double sr = (loadedVoice->bufferSampleRate > 0.0) ? loadedVoice->bufferSampleRate : 44100.0;
    const int silenceLen = juce::jlimit(1, static_cast<int>(sr * 30.0), static_cast<int>(std::llround(durationSeconds * sr)));
    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int insertIdx = juce::jlimit(0, totalSamples, static_cast<int>(insertRatio * totalSamples));
    const int tailLen = totalSamples - insertIdx;
    const int numCh = loadedVoice->buffer.getNumChannels();

    juce::AudioBuffer<float> newBuf(numCh, totalSamples + silenceLen);
    newBuf.clear();
    for (int ch = 0; ch < numCh; ++ch)
    {
        if (insertIdx > 0)
            newBuf.copyFrom(ch, 0, loadedVoice->buffer, ch, 0, insertIdx);
        if (tailLen > 0)
            newBuf.copyFrom(ch, insertIdx + silenceLen, loadedVoice->buffer, ch, insertIdx, tailLen);
    }

    loadedVoice->buffer = std::move(newBuf);
    stoppedPositionSecs.store(0.0, std::memory_order_relaxed);
    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::duplicateSelection(double startRatio, double endRatio)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    const int tailLen = totalSamples - endIdx;
    const int numCh = loadedVoice->buffer.getNumChannels();
    if (len <= 0 || totalSamples + len > 48000 * 600) return false;

    juce::AudioBuffer<float> newBuf(numCh, totalSamples + len);
    for (int ch = 0; ch < numCh; ++ch)
    {
        newBuf.copyFrom(ch, 0, loadedVoice->buffer, ch, 0, endIdx);
        newBuf.copyFrom(ch, endIdx, loadedVoice->buffer, ch, startIdx, len);
        if (tailLen > 0)
            newBuf.copyFrom(ch, endIdx + len, loadedVoice->buffer, ch, endIdx, tailLen);
    }

    loadedVoice->buffer = std::move(newBuf);
    stoppedPositionSecs.store(0.0, std::memory_order_relaxed);
    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::fadeSelectionLinear(double startRatio, double endRatio, bool isFadeIn)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    if (len < 2) return false;

    const float denom = static_cast<float>(len - 1);
    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
        for (int i = 0; i < len; ++i)
        {
            const float t = static_cast<float>(i) / denom;
            data[i] *= isFadeIn ? t : (1.0f - t);
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::normalizeRmsSelection(double startRatio, double endRatio, float targetRmsDb)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    const int numCh = loadedVoice->buffer.getNumChannels();
    if (len <= 0 || numCh <= 0) return false;

    double sumSq = 0.0;
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* data = loadedVoice->buffer.getReadPointer(ch, startIdx);
        for (int i = 0; i < len; ++i)
            sumSq += static_cast<double>(data[i]) * static_cast<double>(data[i]);
    }
    const double rms = std::sqrt(sumSq / static_cast<double>(len * numCh));
    if (rms < 1.0e-6) return false;

    const float targetGain = static_cast<float>(juce::Decibels::decibelsToGain(targetRmsDb) / rms);
    const float clampedGain = juce::jlimit(0.01f, 32.0f, targetGain);
    for (int ch = 0; ch < numCh; ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch, startIdx);
        for (int i = 0; i < len; ++i)
            data[i] = juce::jlimit(-1.0f, 1.0f, data[i] * clampedGain);
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::noiseGateSelection(double startRatio, double endRatio, float thresholdDb)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    const int numCh = loadedVoice->buffer.getNumChannels();
    if (len <= 0) return false;

    const float thresh = juce::Decibels::decibelsToGain(thresholdDb);
    const double sr = (loadedVoice->bufferSampleRate > 0.0) ? loadedVoice->bufferSampleRate : 44100.0;
    const float relCoeff = static_cast<float>(std::exp(-1.0 / (0.04 * sr)));
    float env = 0.0f;

    for (int i = 0; i < len; ++i)
    {
        float mag = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
            mag = std::max(mag, std::abs(loadedVoice->buffer.getSample(ch, startIdx + i)));

        if (mag > thresh)
            env = 1.0f;
        else
            env *= relCoeff;

        for (int ch = 0; ch < numCh; ++ch)
            loadedVoice->buffer.getWritePointer(ch, startIdx)[i] *= env;
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::extractChannelToBoth(double startRatio, double endRatio, int sourceChannel)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() == 0)
        return false;
    const int numCh = loadedVoice->buffer.getNumChannels();
    if (numCh < 2 || sourceChannel < 0 || sourceChannel >= numCh)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const int startIdx = juce::jlimit(0, totalSamples - 1, static_cast<int>(std::llround(startRatio * totalSamples)));
    const int endIdx = juce::jlimit(startIdx + 1, totalSamples, static_cast<int>(std::llround(endRatio * totalSamples)));
    const int len = endIdx - startIdx;
    if (len <= 0) return false;

    const int otherCh = (sourceChannel == 0) ? 1 : 0;
    loadedVoice->buffer.copyFrom(otherCh, startIdx, loadedVoice->buffer, sourceChannel, startIdx, len);

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

bool AudioEngine::bakeLoopCrossfade(double fadeMs)
{
    const juce::ScopedLock sl(uiDataLock);
    if (loadedVoice == nullptr || loadedVoice->buffer.getNumSamples() < 64)
        return false;

    const int totalSamples = loadedVoice->buffer.getNumSamples();
    const double sr = (loadedVoice->bufferSampleRate > 0.0) ? loadedVoice->bufferSampleRate : 44100.0;
    const int loopStart = juce::jlimit(0, totalSamples - 32, static_cast<int>(getLoopInRatio() * totalSamples));
    const int loopEnd = juce::jlimit(loopStart + 32, totalSamples, static_cast<int>(getLoopOutRatio() * totalSamples));
    const int loopLen = loopEnd - loopStart;
    const int xfLen = juce::jlimit(8, std::min(loopLen / 4, std::max(8, loopStart)),
                                   static_cast<int>(std::llround((fadeMs / 1000.0) * sr)));
    if (xfLen < 8 || loopStart < xfLen)
        return false;

    // Equal-power crossfade the pre-loop region into the loop tail for a click-free seam
    for (int ch = 0; ch < loadedVoice->buffer.getNumChannels(); ++ch)
    {
        float* data = loadedVoice->buffer.getWritePointer(ch);
        for (int i = 0; i < xfLen; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(xfLen - 1);
            const float gainTail = std::cos(t * juce::MathConstants<float>::halfPi);
            const float gainPre = std::sin(t * juce::MathConstants<float>::halfPi);
            const int tailIdx = loopEnd - xfLen + i;
            const int preIdx = loopStart - xfLen + i;
            data[tailIdx] = data[tailIdx] * gainTail + data[preIdx] * gainPre;
        }
    }

    rebuildWaveformPeaks();
    replaceEditedSampleInMemory();
    return true;
}

void AudioEngine::replaceEditedSampleInMemory()
{
    if (loadedVoice == nullptr)
        return;

    float maxPeak = 0.0f;
    int numChannels = loadedVoice->buffer.getNumChannels();
    int totalSamples = loadedVoice->buffer.getNumSamples();

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto range = loadedVoice->buffer.findMinMax(ch, 0, totalSamples);
        float peak = std::max(std::abs(range.getStart()), std::abs(range.getEnd()));
        if (peak > maxPeak)
            maxPeak = peak;
    }

    if (maxPeak > 1.0f)
    {
        float scaleFactor = 1.0f / maxPeak;
        loadedVoice->buffer.applyGain(scaleFactor);
    }

    double fileSr = currentFileSampleRateAtomic.load(std::memory_order_relaxed);
    if (fileSr <= 0.0) fileSr = 44100.0;

    auto newSampleData = std::make_shared<CachedSample>();
    newSampleData->sampleRate = fileSr;
    newSampleData->rootNote = loadedVoice->rootNote;
    newSampleData->buffer.makeCopyOf(loadedVoice->buffer);

    {
        const juce::ScopedLock sl(uiDataLock);
        currentMasterSample = newSampleData;
        loadedMasterFile = currentFile;
    }

    juce::String currentPath = currentFile.getFullPathName();
    if (currentPath.isNotEmpty())
    {
        const juce::ScopedLock sl(cacheLock);
        sampleCache[currentPath] = newSampleData;
    }

    numChannelsAtomic.store(numChannels, std::memory_order_relaxed);
    double engineSr = engineSampleRateAtomic.load(std::memory_order_relaxed);
    if (engineSr <= 0.0) engineSr = 44100.0;
    double ratio = (engineSr > 0.0) ? (fileSr / engineSr) : 1.0;
    totalDurationAtomic.store((totalSamples / ratio) / engineSr, std::memory_order_relaxed);

    rebuildWaveformPeaks();

    EngineCommand cmd;
    cmd.type = EngineCommandType::LoadPreviewSample;
    cmd.sampleData = newSampleData;
    cmd.boolVal1 = false;
    pushCommand(cmd);
}

void AudioEngine::setSampleBpm(double bpm)
{
    sampleBpm.store(bpm, std::memory_order_relaxed);
    updateVoiceRatios();
}

void AudioEngine::setHostBpm(double bpm)
{
    hostBpm.store(bpm, std::memory_order_relaxed);
    updateVoiceRatios();
}

void AudioEngine::setHostSyncEnabled(bool enabled)
{
    hostSyncEnabled.store(enabled, std::memory_order_relaxed);
    updateVoiceRatios();
    listeners.call([enabled](AudioEngineListener& l) { l.transportSyncChanged(enabled); });
}

void AudioEngine::toggleHostSync()
{
    setHostSyncEnabled(!hostSyncEnabled.load(std::memory_order_relaxed));
}

void AudioEngine::setInternalBpm(double bpm)
{
    double clamped = juce::jlimit(20.0, 300.0, bpm);
    internalBpm.store(clamped, std::memory_order_relaxed);
    updateVoiceRatios();
    listeners.call([clamped](AudioEngineListener& l) { l.bpmChanged(clamped); });
}

void AudioEngine::setHostTransportState(bool isPlaying, double bpm, double positionSec, double ppqPosition)
{
    bool prevHostPlaying = isHostPlaying.load(std::memory_order_relaxed);
    isHostPlaying.store(isPlaying, std::memory_order_relaxed);
    if (bpm > 20.0 && bpm <= 400.0)
    {
        hostBpm.store(bpm, std::memory_order_relaxed);
    }
    hostPositionSeconds.store(positionSec, std::memory_order_relaxed);
    hostPpqPosition.store(ppqPosition, std::memory_order_relaxed);

    if (hostSyncEnabled.load(std::memory_order_relaxed))
    {
        if (isPlaying && !prevHostPlaying)
        {
            play();
        }
        else if (!isPlaying && prevHostPlaying)
        {
            pause();
        }
    }
}

void AudioEngine::togglePlay()
{
    if (isPlaying())
        pause();
    else
        play();
}

void AudioEngine::toggleLoop()
{
    setLooping(!isLooping());
}

void AudioEngine::setRandomLoopPositionEnabled(bool enabled)
{
    randomLoopEnabledAtomic.store(enabled, std::memory_order_relaxed);
    if (!enabled)
    {
        activeRandomLoopStartAtomic.store(-1.0, std::memory_order_relaxed);
        activeRandomLoopEndAtomic.store(-1.0, std::memory_order_relaxed);
    }
    listeners.call([enabled](AudioEngineListener& l) {
        l.randomLoopStateChanged(enabled);
    });
}

bool AudioEngine::getActiveRandomLoopWindow(double& outStartRatio, double& outEndRatio) const
{
    if (!randomLoopEnabledAtomic.load(std::memory_order_relaxed) || !isPlayingAtomic.load(std::memory_order_relaxed))
        return false;
    const double s = activeRandomLoopStartAtomic.load(std::memory_order_relaxed);
    const double e = activeRandomLoopEndAtomic.load(std::memory_order_relaxed);
    if (s < 0.0 || e <= s)
        return false;
    outStartRatio = s;
    outEndRatio = e;
    return true;
}

void AudioEngine::updateVoiceRatios()
{
    EngineCommand cmd;
    cmd.type = EngineCommandType::UpdateVoiceRatios;
    pushCommand(cmd);
}

void AudioEngine::startRecording(bool resetPosition)
{
    if (resetPosition)
        recordingWritePosition.store(0, std::memory_order_relaxed);
    recordingActive.store(true, std::memory_order_relaxed);
}

void AudioEngine::pauseRecording()
{
    recordingActive.store(false, std::memory_order_relaxed);
}

void AudioEngine::stopRecording()
{
    recordingActive.store(false, std::memory_order_relaxed);
}

void AudioEngine::clearRecording()
{
    recordingActive.store(false, std::memory_order_relaxed);
    recordingWritePosition.store(0, std::memory_order_relaxed);
}

bool AudioEngine::trimRecording(double startRatio, double endRatio)
{
    if (recordingActive.load(std::memory_order_relaxed))
        return false;

    int total = recordingWritePosition.load(std::memory_order_relaxed);
    if (total <= 1)
        return false;

    double sR = juce::jlimit(0.0, 1.0, std::min(startRatio, endRatio));
    double eR = juce::jlimit(0.0, 1.0, std::max(startRatio, endRatio));
    int startSample = juce::jlimit(0, total - 1, static_cast<int>(std::round(sR * total)));
    int endSample = juce::jlimit(startSample + 1, total, static_cast<int>(std::round(eR * total)));
    int newLen = endSample - startSample;
    if (newLen <= 0 || newLen >= total)
        return false;

    for (int ch = 0; ch < recordingBuffer.getNumChannels(); ++ch)
    {
        float* ptr = recordingBuffer.getWritePointer(ch);
        std::memmove(ptr, ptr + startSample, static_cast<size_t>(newLen) * sizeof(float));
    }
    recordingWritePosition.store(newLen, std::memory_order_relaxed);
    return true;
}

double AudioEngine::getRecordingDurationSeconds() const
{
    double sr = engineSampleRateAtomic.load(std::memory_order_relaxed);
    if (sr <= 0.0) sr = 44100.0;
    return static_cast<double>(recordingWritePosition.load(std::memory_order_relaxed)) / sr;
}

void AudioEngine::getLiveInputLevels(float& leftLevel, float& rightLevel) const
{
    leftLevel = liveInputLeft.load(std::memory_order_relaxed);
    rightLevel = liveInputRight.load(std::memory_order_relaxed);
}

bool AudioEngine::getRecentInputSamplesForTuner(float* dest, int numSamples, double& sampleRate) const
{
    if (dest == nullptr || numSamples <= 0 || numSamples > kTunerRingSize)
        return false;

    const double sr = engineSampleRateAtomic.load(std::memory_order_relaxed);
    if (sr <= 0.0)
        return false;

    sampleRate = sr;
    const int wp = tunerWritePosition.load(std::memory_order_acquire);
    int readPos = (wp - numSamples) & (kTunerRingSize - 1);
    for (int i = 0; i < numSamples; ++i)
    {
        dest[i] = tunerRingBuffer[static_cast<size_t>(readPos)];
        readPos = (readPos + 1) & (kTunerRingSize - 1);
    }
    return true;
}

void AudioEngine::playEditorPreview(const juce::AudioBuffer<float>& buffer, double sampleRate,
                                    double startRatio, double endRatio, bool loop)
{
    if (buffer.getNumSamples() <= 1 || buffer.getNumChannels() <= 0)
        return;

    const juce::ScopedLock sl(editorPreviewLock);
    editorPreviewBuffer.makeCopyOf(buffer);
    editorPreviewSampleRate = (sampleRate > 0.0) ? sampleRate : 44100.0;
    const int total = editorPreviewBuffer.getNumSamples();
    const int s0 = juce::jlimit(0, total - 1, static_cast<int>(juce::jlimit(0.0, 0.999, startRatio) * total));
    const int s1 = juce::jlimit(s0 + 1, total, static_cast<int>(juce::jlimit(0.001, 1.0, endRatio) * total));
    editorPreviewStart.store(s0, std::memory_order_relaxed);
    editorPreviewEnd.store(s1, std::memory_order_relaxed);
    editorPreviewPos.store(static_cast<double>(s0), std::memory_order_relaxed);
    editorPreviewLoop.store(loop, std::memory_order_relaxed);
    editorPreviewPlaying.store(true, std::memory_order_relaxed);
}

void AudioEngine::stopEditorPreview()
{
    editorPreviewPlaying.store(false, std::memory_order_relaxed);
    editorPreviewPos.store(static_cast<double>(editorPreviewStart.load(std::memory_order_relaxed)),
                           std::memory_order_relaxed);
}

void AudioEngine::setEditorPreviewLooping(bool loop)
{
    editorPreviewLoop.store(loop, std::memory_order_relaxed);
}

void AudioEngine::setEditorPreviewRange(double startRatio, double endRatio)
{
    const juce::ScopedTryLock sl(editorPreviewLock);
    if (!sl.isLocked() || editorPreviewBuffer.getNumSamples() <= 1)
        return;
    const int total = editorPreviewBuffer.getNumSamples();
    const int s0 = juce::jlimit(0, total - 1, static_cast<int>(juce::jlimit(0.0, 0.999, startRatio) * total));
    const int s1 = juce::jlimit(s0 + 1, total, static_cast<int>(juce::jlimit(0.001, 1.0, endRatio) * total));
    editorPreviewStart.store(s0, std::memory_order_relaxed);
    editorPreviewEnd.store(s1, std::memory_order_relaxed);
}

double AudioEngine::getEditorPreviewPositionRatio() const
{
    const juce::ScopedTryLock sl(editorPreviewLock);
    if (!sl.isLocked() || editorPreviewBuffer.getNumSamples() <= 0)
        return 0.0;
    return juce::jlimit(0.0, 1.0,
                        editorPreviewPos.load(std::memory_order_relaxed)
                            / static_cast<double>(editorPreviewBuffer.getNumSamples()));
}

void AudioEngine::setEditorPreviewPositionRatio(double ratio)
{
    const juce::ScopedTryLock sl(editorPreviewLock);
    if (!sl.isLocked() || editorPreviewBuffer.getNumSamples() <= 0)
        return;
    const int total = editorPreviewBuffer.getNumSamples();
    editorPreviewPos.store(juce::jlimit(0.0, 1.0, ratio) * static_cast<double>(total - 1),
                           std::memory_order_relaxed);
}

void AudioEngine::playLanePreview(int laneIndex, const juce::AudioBuffer<float>& buffer, double sampleRate,
                                  double startRatio, double endRatio)
{
    if (laneIndex < 0 || buffer.getNumSamples() <= 1 || buffer.getNumChannels() <= 0)
        return;

    auto& lv = lanePreviewVoices[static_cast<size_t>(laneIndex % kMaxLaneVoices)];
    const juce::ScopedLock sl(lv.lock);
    lv.buffer.makeCopyOf(buffer);
    lv.sampleRate = (sampleRate > 0.0) ? sampleRate : 44100.0;
    const int total = lv.buffer.getNumSamples();
    const int s0 = juce::jlimit(0, total - 1, static_cast<int>(juce::jlimit(0.0, 0.999, startRatio) * total));
    const int s1 = juce::jlimit(s0 + 1, total, static_cast<int>(juce::jlimit(0.001, 1.0, endRatio) * total));
    lv.start.store(s0, std::memory_order_relaxed);
    lv.end.store(s1, std::memory_order_relaxed);
    lv.pos.store(static_cast<double>(s0), std::memory_order_relaxed);
    lv.playing.store(true, std::memory_order_relaxed);
}

void AudioEngine::stopLanePreview(int laneIndex)
{
    if (laneIndex < 0)
        return;
    auto& lv = lanePreviewVoices[static_cast<size_t>(laneIndex % kMaxLaneVoices)];
    lv.playing.store(false, std::memory_order_relaxed);
    lv.pos.store(static_cast<double>(lv.start.load(std::memory_order_relaxed)), std::memory_order_relaxed);
}

void AudioEngine::stopAllLanePreviews()
{
    for (auto& lv : lanePreviewVoices)
    {
        lv.playing.store(false, std::memory_order_relaxed);
        lv.pos.store(static_cast<double>(lv.start.load(std::memory_order_relaxed)), std::memory_order_relaxed);
    }
}

bool AudioEngine::isLanePreviewPlaying(int laneIndex) const
{
    if (laneIndex < 0)
        return false;
    return lanePreviewVoices[static_cast<size_t>(laneIndex % kMaxLaneVoices)].playing.load(std::memory_order_relaxed);
}

double AudioEngine::getLanePreviewPositionRatio(int laneIndex) const
{
    if (laneIndex < 0)
        return 0.0;
    const auto& lv = lanePreviewVoices[static_cast<size_t>(laneIndex % kMaxLaneVoices)];
    const juce::ScopedTryLock sl(lv.lock);
    if (!sl.isLocked() || lv.buffer.getNumSamples() <= 0)
        return 0.0;
    return juce::jlimit(0.0, 1.0, lv.pos.load(std::memory_order_relaxed) / static_cast<double>(lv.buffer.getNumSamples()));
}

bool AudioEngine::getRecordedBufferCopy(juce::AudioBuffer<float>& destBuffer, double& sampleRate) const
{
    int writePos = recordingWritePosition.load(std::memory_order_relaxed);
    if (writePos <= 0)
        return false;

    destBuffer.setSize(2, writePos);
    for (int ch = 0; ch < 2; ++ch)
    {
        destBuffer.copyFrom(ch, 0, recordingBuffer, ch, 0, writePos);
    }
    sampleRate = engineSampleRateAtomic.load(std::memory_order_relaxed);
    return true;
}

juce::File AudioEngine::saveRecordingToWav(const juce::String& baseFileName)
{
    juce::AudioBuffer<float> copyBuf;
    double sr = engineSampleRateAtomic.load(std::memory_order_relaxed);
    if (sr <= 0.0) sr = 44100.0;
    if (!getRecordedBufferCopy(copyBuf, sr) || copyBuf.getNumSamples() == 0)
        return {};

    juce::File recDir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("OWMB_Recordings");
    recDir.createDirectory();

    juce::String cleanName = juce::File::createLegalFileName(baseFileName);
    if (cleanName.isEmpty())
        cleanName = "Rec_" + juce::Time::getCurrentTime().formatted("%Y%m%d_%H%M%S");
    if (!cleanName.endsWithIgnoreCase(".wav"))
        cleanName += ".wav";

    juce::File destFile = recDir.getChildFile(cleanName);
    if (destFile.existsAsFile())
        destFile.deleteFile();

    juce::WavAudioFormat wavFormat;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wavFormat.createWriterFor(new juce::FileOutputStream(destFile),
                                  sr,
                                  copyBuf.getNumChannels(),
                                  24, // 24-bit PCM WAV
                                  {},
                                  0)
    );

    if (writer != nullptr)
    {
        writer->writeFromAudioSampleBuffer(copyBuf, 0, copyBuf.getNumSamples());
        writer.reset();
        return destFile;
    }

    return {};
}

void AudioEngine::playMetronomeClick(bool isAccent)
{
    EngineCommand cmd;
    cmd.type = EngineCommandType::PlayMetronome;
    cmd.intVal1 = isAccent ? 1 : 0;
    pushCommand(cmd);
}

void AudioEngine::setInputParametricEq(const std::array<float, 9>& freqs, const std::array<float, 9>& gains, bool lowCut)
{
    for (int i = 0; i < 9; ++i)
    {
        eqFreqs[i].store(freqs[i], std::memory_order_relaxed);
        eqGains[i].store(gains[i], std::memory_order_relaxed);
    }
    eqLowCutEnabled.store(lowCut, std::memory_order_relaxed);
}

void AudioEngine::setBusGainDb(int busIdx, float db)
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        busGainDbAtomic[static_cast<size_t>(busIdx)].store(juce::jlimit(-60.0f, 6.0f, db), std::memory_order_relaxed);
}

float AudioEngine::getBusGainDb(int busIdx) const
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        return busGainDbAtomic[static_cast<size_t>(busIdx)].load(std::memory_order_relaxed);
    return 0.0f;
}

void AudioEngine::setBusPan(int busIdx, float pan)
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        busPanAtomic[static_cast<size_t>(busIdx)].store(juce::jlimit(-1.0f, 1.0f, pan), std::memory_order_relaxed);
}

float AudioEngine::getBusPan(int busIdx) const
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        return busPanAtomic[static_cast<size_t>(busIdx)].load(std::memory_order_relaxed);
    return 0.0f;
}

void AudioEngine::setBusMute(int busIdx, bool muted)
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        busMuteAtomic[static_cast<size_t>(busIdx)].store(muted, std::memory_order_relaxed);
}

bool AudioEngine::getBusMute(int busIdx) const
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        return busMuteAtomic[static_cast<size_t>(busIdx)].load(std::memory_order_relaxed);
    return false;
}

void AudioEngine::setBusSolo(int busIdx, bool soloed)
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        busSoloAtomic[static_cast<size_t>(busIdx)].store(soloed, std::memory_order_relaxed);
}

bool AudioEngine::getBusSolo(int busIdx) const
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        return busSoloAtomic[static_cast<size_t>(busIdx)].load(std::memory_order_relaxed);
    return false;
}

void AudioEngine::setBusSendToFxRack(int busIdx, bool enabled)
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        busSendToFxRackAtomic[static_cast<size_t>(busIdx)].store(enabled, std::memory_order_relaxed);
}

bool AudioEngine::getBusSendToFxRack(int busIdx) const
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        return busSendToFxRackAtomic[static_cast<size_t>(busIdx)].load(std::memory_order_relaxed);
    return false;
}

void AudioEngine::setHostBusActive(int busIdx, bool active)
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        hostBusActiveAtomic[static_cast<size_t>(busIdx)].store(active, std::memory_order_relaxed);
}

bool AudioEngine::isHostBusActive(int busIdx) const
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
        return hostBusActiveAtomic[static_cast<size_t>(busIdx)].load(std::memory_order_relaxed);
    return false;
}

void AudioEngine::consumeBusPeaks(int busIdx, float& outLeft, float& outRight)
{
    if (busIdx >= 0 && busIdx < MaxOutputBuses)
    {
        outLeft = busPeakLeftAtomic[static_cast<size_t>(busIdx)].exchange(0.0f, std::memory_order_relaxed);
        outRight = busPeakRightAtomic[static_cast<size_t>(busIdx)].exchange(0.0f, std::memory_order_relaxed);
    }
    else
    {
        outLeft = 0.0f;
        outRight = 0.0f;
    }
}

void AudioEngine::consumeMasterPeaks(float& outLeft, float& outRight)
{
    outLeft = masterPeakLeftAtomic.exchange(0.0f, std::memory_order_relaxed);
    outRight = masterPeakRightAtomic.exchange(0.0f, std::memory_order_relaxed);
}

} // namespace openwav
