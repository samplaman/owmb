#include "SoundFont2Format.h"
#include "../Audio/AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

namespace openwav
{

namespace
{

// SoundFont 2 Generator IDs
constexpr uint16_t kGenStartAddrsOffset      = 0;
constexpr uint16_t kGenEndAddrsOffset        = 1;
constexpr uint16_t kGenStartLoopAddrsOffset  = 2;
constexpr uint16_t kGenEndLoopAddrsOffset    = 3;
constexpr uint16_t kGenStartAddrsCoarse      = 4;
constexpr uint16_t kGenEndAddrsCoarse        = 12;
constexpr uint16_t kGenPan                   = 17;
constexpr uint16_t kGenVolEnvAttack          = 34;
constexpr uint16_t kGenVolEnvHold            = 35;
constexpr uint16_t kGenVolEnvDecay           = 36;
constexpr uint16_t kGenVolEnvSustain         = 37;
constexpr uint16_t kGenVolEnvRelease         = 38;
constexpr uint16_t kGenInstrument            = 41;
constexpr uint16_t kGenKeyRange              = 43;
constexpr uint16_t kGenVelRange              = 44;
constexpr uint16_t kGenStartLoopAddrsCoarse  = 45;
constexpr uint16_t kGenInitialAttenuation    = 48;
constexpr uint16_t kGenEndLoopAddrsCoarse    = 50;
constexpr uint16_t kGenCoarseTune            = 51;
constexpr uint16_t kGenFineTune              = 52;
constexpr uint16_t kGenSampleId              = 53;
constexpr uint16_t kGenSampleModes           = 54;
constexpr uint16_t kGenScaleTuning           = 56;
constexpr uint16_t kGenOverridingRootKey     = 58;

constexpr uint16_t kSfSampleMono  = 1;
constexpr uint16_t kSfSampleRight = 2;
constexpr uint16_t kSfSampleLeft  = 4;

constexpr int kSf2SamplePadding = 46; // Mandatory 46 zero sample frames after each sample

uint16_t readLE16(const uint8_t* p)
{
    return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8));
}

int16_t readLES16(const uint8_t* p)
{
    return static_cast<int16_t>(readLE16(p));
}

uint32_t readLE32(const uint8_t* p)
{
    return static_cast<uint32_t>(p[0])
         | (static_cast<uint32_t>(p[1]) << 8)
         | (static_cast<uint32_t>(p[2]) << 16)
         | (static_cast<uint32_t>(p[3]) << 24);
}

juce::String readFixedAscii(const uint8_t* p, size_t maxLen)
{
    size_t len = 0;
    while (len < maxLen && p[len] != 0)
        ++len;
    return juce::String::fromUTF8(reinterpret_cast<const char*>(p), static_cast<int>(len)).trim();
}

struct ChunkSpan
{
    const uint8_t* data { nullptr };
    size_t size { 0 };
};

float timecentsToMs(int tc, float fallbackMs)
{
    if (tc <= -11999)
        return 0.0f;
    if (tc > 12000)
        return fallbackMs;
    const double sec = std::pow(2.0, static_cast<double>(tc) / 1200.0);
    if (!std::isfinite(sec))
        return fallbackMs;
    return static_cast<float>(sec * 1000.0);
}

int16_t msToTimecents(float ms)
{
    if (ms <= 0.1f)
        return -12000;
    const double sec = static_cast<double>(ms) / 1000.0;
    const int tc = juce::roundToInt(1200.0 * std::log2(sec));
    return static_cast<int16_t>(juce::jlimit(-12000, 8000, tc));
}

float centibelsToSustain(int cb)
{
    if (cb <= 0)
        return 1.0f;
    if (cb >= 1000)
        return 0.0f;
    return juce::jlimit(0.0f, 1.0f, static_cast<float>(std::pow(10.0, -static_cast<double>(cb) / 200.0)));
}

int16_t sustainToCentibels(float sustain)
{
    if (sustain >= 0.999f)
        return 0;
    if (sustain <= 0.0001f)
        return 1000;
    const int cb = juce::roundToInt(-200.0 * std::log10(static_cast<double>(sustain)));
    return static_cast<int16_t>(juce::jlimit(0, 1000, cb));
}

struct Sf2PresetRec
{
    juce::String name;
    uint16_t preset { 0 };
    uint16_t bank { 0 };
    uint16_t bagIdx { 0 };
};

struct Sf2BagRec
{
    uint16_t genIdx { 0 };
    uint16_t modIdx { 0 };
};

struct Sf2GenRec
{
    uint16_t oper { 0 };
    uint16_t uAmount { 0 };
    int16_t sAmount() const { return static_cast<int16_t>(uAmount); }
    int loByte() const { return static_cast<int>(uAmount & 0xFFu); }
    int hiByte() const { return static_cast<int>((uAmount >> 8) & 0xFFu); }
};

struct Sf2InstRec
{
    juce::String name;
    uint16_t bagIdx { 0 };
};

struct Sf2SampleRec
{
    juce::String name;
    uint32_t start { 0 };
    uint32_t end { 0 };
    uint32_t startLoop { 0 };
    uint32_t endLoop { 0 };
    uint32_t sampleRate { 44100 };
    uint8_t originalPitch { 60 };
    int8_t pitchCorrection { 0 };
    uint16_t sampleLink { 0 };
    uint16_t sampleType { 1 };
};

struct Sf2WriterBuf
{
    std::vector<uint8_t> bytes;

    void writeU8(uint8_t v) { bytes.push_back(v); }
    void writeS8(int8_t v)  { bytes.push_back(static_cast<uint8_t>(v)); }

    void writeU16(uint16_t v)
    {
        bytes.push_back(static_cast<uint8_t>(v & 0xFFu));
        bytes.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    }

    void writeS16(int16_t v) { writeU16(static_cast<uint16_t>(v)); }

    void writeU32(uint32_t v)
    {
        bytes.push_back(static_cast<uint8_t>(v & 0xFFu));
        bytes.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
        bytes.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
        bytes.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
    }

    void writeFourCC(const char* cc)
    {
        for (int i = 0; i < 4; ++i)
            bytes.push_back(static_cast<uint8_t>(cc[i]));
    }

    void writeFixedAscii(const juce::String& text, size_t fixedLen)
    {
        const auto utf8 = text.toRawUTF8();
        const size_t rawLen = std::strlen(utf8);
        const size_t copyLen = std::min(rawLen, fixedLen > 0 ? fixedLen - 1 : 0);
        for (size_t i = 0; i < copyLen; ++i)
        {
            const unsigned char ch = static_cast<unsigned char>(utf8[i]);
            bytes.push_back((ch >= 32 && ch < 127) ? ch : static_cast<uint8_t>('_'));
        }
        for (size_t i = copyLen; i < fixedLen; ++i)
            bytes.push_back(0);
    }

    void writeChunk(const char* id, const std::vector<uint8_t>& payload)
    {
        writeFourCC(id);
        writeU32(static_cast<uint32_t>(payload.size()));
        bytes.insert(bytes.end(), payload.begin(), payload.end());
        if ((payload.size() & 1u) != 0)
            bytes.push_back(0);
    }

    void writeListChunk(const char* listType, const std::vector<uint8_t>& body)
    {
        writeFourCC("LIST");
        writeU32(static_cast<uint32_t>(4 + body.size()));
        writeFourCC(listType);
        bytes.insert(bytes.end(), body.begin(), body.end());
        if ((body.size() & 1u) != 0)
            bytes.push_back(0);
    }

    void writeInfoTextSubchunk(const char* id, const juce::String& text)
    {
        std::vector<uint8_t> payload;
        const auto utf8 = text.toRawUTF8();
        const size_t rawLen = std::strlen(utf8);
        for (size_t i = 0; i < rawLen; ++i)
        {
            const unsigned char ch = static_cast<unsigned char>(utf8[i]);
            payload.push_back((ch >= 32 && ch < 127) ? ch : static_cast<uint8_t>(' '));
        }
        payload.push_back(0); // NUL terminator
        if ((payload.size() & 1u) != 0)
            payload.push_back(0); // SF2 INFO zstr must be even length including NUL(s)
        writeChunk(id, payload);
    }
};

bool writeSf2ExtractedWav(const juce::File& destFile,
                          const uint8_t* smplBytes,
                          size_t smplSize,
                          const uint8_t* sm24Bytes,
                          size_t sm24Size,
                          const Sf2SampleRec& leftRec,
                          const Sf2SampleRec* rightRec)
{
    const size_t totalSmplFrames = smplSize / 2;
    if (leftRec.end <= leftRec.start || leftRec.end > totalSmplFrames)
        return false;

    size_t numFrames = static_cast<size_t>(leftRec.end - leftRec.start);
    bool stereo = false;
    if (rightRec != nullptr && rightRec->end > rightRec->start && rightRec->end <= totalSmplFrames)
    {
        numFrames = std::min(numFrames, static_cast<size_t>(rightRec->end - rightRec->start));
        stereo = true;
    }

    if (numFrames == 0 || numFrames > 100000000u)
        return false;

    const bool hasSm24 = (sm24Bytes != nullptr && sm24Size >= totalSmplFrames);
    juce::AudioBuffer<float> buf(stereo ? 2 : 1, static_cast<int>(numFrames));

    auto decodeSample = [&](uint32_t frameIdx) -> float {
        const int16_t hi16 = readLES16(smplBytes + static_cast<size_t>(frameIdx) * 2);
        if (hasSm24)
        {
            const int32_t val24 = (static_cast<int32_t>(hi16) << 8) | static_cast<int32_t>(sm24Bytes[frameIdx]);
            return static_cast<float>(val24) / 8388608.0f;
        }
        return static_cast<float>(hi16) / 32768.0f;
    };

    float* ch0 = buf.getWritePointer(0);
    for (size_t i = 0; i < numFrames; ++i)
        ch0[i] = decodeSample(leftRec.start + static_cast<uint32_t>(i));

    if (stereo)
    {
        float* ch1 = buf.getWritePointer(1);
        for (size_t i = 0; i < numFrames; ++i)
            ch1[i] = decodeSample(rightRec->start + static_cast<uint32_t>(i));
    }

    destFile.deleteFile();
    juce::WavAudioFormat wavFormat;
    std::unique_ptr<juce::FileOutputStream> fos(destFile.createOutputStream());
    if (fos == nullptr || !fos->openedOk())
        return false;

    const double sr = (leftRec.sampleRate > 0) ? static_cast<double>(leftRec.sampleRate) : 44100.0;
    const int bits = hasSm24 ? 24 : 16;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wavFormat.createWriterFor(fos.get(), sr, static_cast<unsigned int>(buf.getNumChannels()), bits, {}, 0));
    if (writer == nullptr)
        return false;

    fos.release();
    if (!writer->writeFromAudioSampleBuffer(buf, 0, buf.getNumSamples()))
        return false;

    writer.reset();
    return destFile.existsAsFile();
}

} // namespace

bool SoundFont2Format::isSoundFont2File(const juce::File& file)
{
    if (!file.existsAsFile() || file.getSize() < 12)
        return false;

    juce::FileInputStream in(file);
    if (!in.openedOk())
        return false;

    char hdr[12] = {};
    if (in.read(hdr, 12) != 12)
        return false;

    return std::memcmp(hdr, "RIFF", 4) == 0 && std::memcmp(hdr + 8, "sfbk", 4) == 0;
}

namespace
{
constexpr const char* kSf2PresetRefMarker = "#sf2preset:";
}

juce::String SoundFont2Format::makePresetRef(const juce::File& sf2File,
                                             uint16_t bank,
                                             uint16_t program,
                                             const juce::String& name)
{
    return sf2File.getFullPathName()
        + kSf2PresetRefMarker
        + juce::String(bank) + ":"
        + juce::String(program) + ":"
        + name;
}

bool SoundFont2Format::isPresetRef(const juce::String& ref)
{
    return ref.contains(kSf2PresetRefMarker);
}

bool SoundFont2Format::parsePresetRef(const juce::String& ref,
                                      juce::File& outSf2File,
                                      uint16_t& outBank,
                                      uint16_t& outProgram,
                                      juce::String& outName)
{
    const int markerIdx = ref.indexOf(kSf2PresetRefMarker);
    if (markerIdx <= 0)
        return false;

    const juce::String pathPart = ref.substring(0, markerIdx);
    const juce::String rest = ref.substring(markerIdx + static_cast<int>(std::strlen(kSf2PresetRefMarker)));
    const int c1 = rest.indexOfChar(':');
    if (c1 <= 0)
        return false;
    const int c2 = rest.indexOfChar(c1 + 1, ':');
    if (c2 <= c1 + 1)
        return false;

    outSf2File = juce::File(pathPart);
    outBank = static_cast<uint16_t>(juce::jlimit(0, 65535, rest.substring(0, c1).getIntValue()));
    outProgram = static_cast<uint16_t>(juce::jlimit(0, 65535, rest.substring(c1 + 1, c2).getIntValue()));
    outName = rest.substring(c2 + 1).trim();
    return true;
}

juce::String SoundFont2Format::getDisplayNameForPresetRef(const juce::String& ref)
{
    juce::File f;
    uint16_t bank = 0;
    uint16_t program = 0;
    juce::String name;
    if (parsePresetRef(ref, f, bank, program, name))
    {
        if (name.isEmpty())
            name = f.getFileNameWithoutExtension();
        return juce::String::formatted("%03d:%03d ", static_cast<int>(bank), static_cast<int>(program)) + name;
    }
    return juce::File(ref).getFileNameWithoutExtension();
}

bool SoundFont2Format::presetRefFileExists(const juce::String& ref)
{
    juce::File f;
    uint16_t bank = 0;
    uint16_t program = 0;
    juce::String name;
    if (parsePresetRef(ref, f, bank, program, name))
        return f.existsAsFile();
    return juce::File(ref).existsAsFile();
}

bool SoundFont2Format::parsePresetRefFile(const juce::String& presetRef,
                                          SampleMapState& outState,
                                          juce::String& outError)
{
    juce::File sf2File;
    uint16_t bank = 0;
    uint16_t program = 0;
    juce::String name;
    if (!parsePresetRef(presetRef, sf2File, bank, program, name))
    {
        outError = "Invalid SoundFont 2 preset reference.";
        return false;
    }
    return parseFile(sf2File, outState, outError, static_cast<int>(bank), static_cast<int>(program));
}

bool SoundFont2Format::parseFile(const juce::File& sf2File,
                                 SampleMapState& outState,
                                 juce::String& outError,
                                 int targetBank,
                                 int targetProgram)
{
    if (!sf2File.existsAsFile())
    {
        outError = "SoundFont 2 file does not exist.";
        return false;
    }

    juce::MemoryBlock data;
    if (!sf2File.loadFileAsData(data) || data.getSize() < 64)
    {
        outError = "SoundFont 2 file is empty or too small.";
        return false;
    }

    const auto* base = static_cast<const uint8_t*>(data.getData());
    const size_t totalSize = data.getSize();

    if (std::memcmp(base, "RIFF", 4) != 0 || std::memcmp(base + 8, "sfbk", 4) != 0)
    {
        outError = "Not a valid SoundFont 2 (RIFF/sfbk) file.";
        return false;
    }

    ChunkSpan smplChunk, sm24Chunk;
    std::map<juce::String, ChunkSpan> pdtaChunks;
    juce::String bankName = sf2File.getFileNameWithoutExtension();

    auto parseSubchunks = [&](const uint8_t* ptr, size_t len, const juce::String& listType) {
        size_t pos = 0;
        while (pos + 8 <= len)
        {
            const juce::String cid = juce::String::fromUTF8(reinterpret_cast<const char*>(ptr + pos), 4);
            const uint32_t csize = readLE32(ptr + pos + 4);
            pos += 8;
            const size_t avail = std::min(static_cast<size_t>(csize), len - pos);

            if (listType == "INFO" && cid == "INAM" && avail > 0)
            {
                const juce::String s = readFixedAscii(ptr + pos, avail);
                if (s.isNotEmpty())
                    bankName = s;
            }
            else if (listType == "sdta")
            {
                if (cid == "smpl")
                    smplChunk = { ptr + pos, avail };
                else if (cid == "sm24")
                    sm24Chunk = { ptr + pos, avail };
            }
            else if (listType == "pdta")
            {
                pdtaChunks[cid] = { ptr + pos, avail };
            }

            pos += avail;
            if ((avail & 1u) != 0 && pos < len)
                ++pos;
        }
    };

    // Walk top-level RIFF chunks after "RIFF" + size + "sfbk"
    size_t pos = 12;
    while (pos + 8 <= totalSize)
    {
        const juce::String cid = juce::String::fromUTF8(reinterpret_cast<const char*>(base + pos), 4);
        const uint32_t csize = readLE32(base + pos + 4);
        pos += 8;
        const size_t avail = std::min(static_cast<size_t>(csize), totalSize - pos);

        if (cid == "LIST" && avail >= 4)
        {
            const juce::String listType = juce::String::fromUTF8(reinterpret_cast<const char*>(base + pos), 4);
            parseSubchunks(base + pos + 4, avail - 4, listType);
        }

        pos += avail;
        if ((avail & 1u) != 0 && pos < totalSize)
            ++pos;
    }

    if (smplChunk.data == nullptr || smplChunk.size < 4)
    {
        outError = "SoundFont 2 file contains no PCM sample data (sdta/smpl).";
        return false;
    }

    auto getPdta = [&](const char* name) -> ChunkSpan {
        auto it = pdtaChunks.find(name);
        return (it != pdtaChunks.end()) ? it->second : ChunkSpan {};
    };

    const ChunkSpan phdrSpan = getPdta("phdr");
    const ChunkSpan pbagSpan = getPdta("pbag");
    const ChunkSpan pgenSpan = getPdta("pgen");
    const ChunkSpan instSpan = getPdta("inst");
    const ChunkSpan ibagSpan = getPdta("ibag");
    const ChunkSpan igenSpan = getPdta("igen");
    const ChunkSpan shdrSpan = getPdta("shdr");

    if (phdrSpan.size < 38 || instSpan.size < 22 || shdrSpan.size < 46)
    {
        outError = "SoundFont 2 preset/instrument/sample tables (pdta) are missing or truncated.";
        return false;
    }

    std::vector<Sf2PresetRec> presets;
    for (size_t off = 0; off + 38 <= phdrSpan.size; off += 38)
    {
        Sf2PresetRec rec;
        rec.name = readFixedAscii(phdrSpan.data + off, 20);
        rec.preset = readLE16(phdrSpan.data + off + 20);
        rec.bank = readLE16(phdrSpan.data + off + 22);
        rec.bagIdx = readLE16(phdrSpan.data + off + 24);
        presets.push_back(std::move(rec));
    }

    std::vector<Sf2BagRec> pbags;
    for (size_t off = 0; off + 4 <= pbagSpan.size; off += 4)
        pbags.push_back({ readLE16(pbagSpan.data + off), readLE16(pbagSpan.data + off + 2) });

    std::vector<Sf2GenRec> pgens;
    for (size_t off = 0; off + 4 <= pgenSpan.size; off += 4)
        pgens.push_back({ readLE16(pgenSpan.data + off), readLE16(pgenSpan.data + off + 2) });

    std::vector<Sf2InstRec> insts;
    for (size_t off = 0; off + 22 <= instSpan.size; off += 22)
        insts.push_back({ readFixedAscii(instSpan.data + off, 20), readLE16(instSpan.data + off + 20) });

    std::vector<Sf2BagRec> ibags;
    for (size_t off = 0; off + 4 <= ibagSpan.size; off += 4)
        ibags.push_back({ readLE16(ibagSpan.data + off), readLE16(ibagSpan.data + off + 2) });

    std::vector<Sf2GenRec> igens;
    for (size_t off = 0; off + 4 <= igenSpan.size; off += 4)
        igens.push_back({ readLE16(igenSpan.data + off), readLE16(igenSpan.data + off + 2) });

    std::vector<Sf2SampleRec> shdrs;
    for (size_t off = 0; off + 46 <= shdrSpan.size; off += 46)
    {
        Sf2SampleRec s;
        s.name = readFixedAscii(shdrSpan.data + off, 20);
        s.start = readLE32(shdrSpan.data + off + 20);
        s.end = readLE32(shdrSpan.data + off + 24);
        s.startLoop = readLE32(shdrSpan.data + off + 28);
        s.endLoop = readLE32(shdrSpan.data + off + 32);
        s.sampleRate = readLE32(shdrSpan.data + off + 36);
        s.originalPitch = shdrSpan.data[off + 40];
        s.pitchCorrection = static_cast<int8_t>(shdrSpan.data[off + 41]);
        s.sampleLink = readLE16(shdrSpan.data + off + 42);
        s.sampleType = readLE16(shdrSpan.data + off + 44);
        shdrs.push_back(std::move(s));
    }

    if (presets.size() < 2 || insts.size() < 2 || shdrs.size() < 2)
    {
        outError = "SoundFont 2 contains no usable presets or instruments.";
        return false;
    }

    // Prepare persistent base extraction directory (per-preset subdir is created after preset selection)
    const juce::String safeStem = juce::File::createLegalFileName(sf2File.getFileNameWithoutExtension());
    const juce::File extractBaseDir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                                          .getChildFile("OpenWav")
                                          .getChildFile("ImportedMaps")
                                          .getChildFile("SF2_" + (safeStem.isNotEmpty() ? safeStem : "Bank"));

    struct RawZoneSpec
    {
        int sampleIdx { -1 };
        int keyLow { 0 };
        int keyHigh { 127 };
        int velLow { 0 };
        int velHigh { 127 };
        int rootOverride { -1 };
        int coarseTune { 0 };
        int fineTune { 0 };
        int attenuationCb { 0 };
        int sampleModes { 0 };
        int scaleTuning { 100 };
        int startOff { 0 };
        int endOff { 0 };
        int loopStartOff { 0 };
        int loopEndOff { 0 };
        int atkTc { -12000 };
        int holdTc { -12000 };
        int decTc { -12000 };
        int susCb { 0 };
        int relTc { -12000 };
        bool hasAtk { false };
        bool hasHold { false };
        bool hasDec { false };
        bool hasSus { false };
        bool hasRel { false };
    };

    auto applyGenToZone = [](RawZoneSpec& z, const Sf2GenRec& g, bool additive) {
        switch (g.oper)
        {
            case kGenKeyRange:
                if (additive)
                {
                    z.keyLow = std::max(z.keyLow, g.loByte());
                    z.keyHigh = std::min(z.keyHigh, g.hiByte());
                }
                else
                {
                    z.keyLow = g.loByte();
                    z.keyHigh = g.hiByte();
                }
                break;
            case kGenVelRange:
                if (additive)
                {
                    z.velLow = std::max(z.velLow, g.loByte());
                    z.velHigh = std::min(z.velHigh, g.hiByte());
                }
                else
                {
                    z.velLow = g.loByte();
                    z.velHigh = g.hiByte();
                }
                break;
            case kGenStartAddrsOffset:      z.startOff += g.sAmount(); break;
            case kGenStartAddrsCoarse:      z.startOff += static_cast<int>(g.sAmount()) * 32768; break;
            case kGenEndAddrsOffset:        z.endOff += g.sAmount(); break;
            case kGenEndAddrsCoarse:        z.endOff += static_cast<int>(g.sAmount()) * 32768; break;
            case kGenStartLoopAddrsOffset:  z.loopStartOff += g.sAmount(); break;
            case kGenStartLoopAddrsCoarse:  z.loopStartOff += static_cast<int>(g.sAmount()) * 32768; break;
            case kGenEndLoopAddrsOffset:    z.loopEndOff += g.sAmount(); break;
            case kGenEndLoopAddrsCoarse:    z.loopEndOff += static_cast<int>(g.sAmount()) * 32768; break;
            case kGenOverridingRootKey:
                if (!additive && g.sAmount() >= 0 && g.sAmount() <= 127)
                    z.rootOverride = g.sAmount();
                break;
            case kGenCoarseTune:
                z.coarseTune = additive ? (z.coarseTune + g.sAmount()) : g.sAmount();
                break;
            case kGenFineTune:
                z.fineTune = additive ? (z.fineTune + g.sAmount()) : g.sAmount();
                break;
            case kGenInitialAttenuation:
                z.attenuationCb = additive ? (z.attenuationCb + g.sAmount()) : g.sAmount();
                break;
            case kGenSampleModes:
                if (!additive)
                    z.sampleModes = g.sAmount();
                break;
            case kGenScaleTuning:
                z.scaleTuning = additive ? (z.scaleTuning + g.sAmount()) : g.sAmount();
                break;
            case kGenVolEnvAttack:
                z.atkTc = additive ? (z.atkTc + g.sAmount()) : g.sAmount();
                z.hasAtk = true;
                break;
            case kGenVolEnvHold:
                z.holdTc = additive ? (z.holdTc + g.sAmount()) : g.sAmount();
                z.hasHold = true;
                break;
            case kGenVolEnvDecay:
                z.decTc = additive ? (z.decTc + g.sAmount()) : g.sAmount();
                z.hasDec = true;
                break;
            case kGenVolEnvSustain:
                z.susCb = additive ? (z.susCb + g.sAmount()) : g.sAmount();
                z.hasSus = true;
                break;
            case kGenVolEnvRelease:
                z.relTc = additive ? (z.relTc + g.sAmount()) : g.sAmount();
                z.hasRel = true;
                break;
            default:
                break;
        }
    };

    // Pick first preset (bank 0 preferred, otherwise first non-empty preset)
    std::vector<RawZoneSpec> collectedZones;
    juce::String chosenPresetName = bankName;

    auto extractPresetZones = [&](size_t presetIdx) {
        const size_t pBagStart = presets[presetIdx].bagIdx;
        const size_t pBagEnd = std::min(pbags.size(), static_cast<size_t>(presets[presetIdx + 1].bagIdx));
        if (pBagStart >= pBagEnd)
            return;

        std::vector<Sf2GenRec> globalPresetGens;
        for (size_t pb = pBagStart; pb < pBagEnd; ++pb)
        {
            const size_t pgStart = pbags[pb].genIdx;
            const size_t pgEnd = (pb + 1 < pbags.size()) ? std::min(pgens.size(), static_cast<size_t>(pbags[pb + 1].genIdx)) : pgens.size();
            int instIdx = -1;
            std::vector<Sf2GenRec> pZoneGens;
            for (size_t g = pgStart; g < pgEnd; ++g)
            {
                if (pgens[g].oper == kGenInstrument)
                    instIdx = static_cast<int>(pgens[g].uAmount);
                else
                    pZoneGens.push_back(pgens[g]);
            }

            if (instIdx < 0)
            {
                if (pb == pBagStart)
                    globalPresetGens = std::move(pZoneGens);
                continue;
            }
            if (static_cast<size_t>(instIdx) + 1 >= insts.size())
                continue;

            const size_t iBagStart = insts[static_cast<size_t>(instIdx)].bagIdx;
            const size_t iBagEnd = std::min(ibags.size(), static_cast<size_t>(insts[static_cast<size_t>(instIdx) + 1].bagIdx));
            if (iBagStart >= iBagEnd)
                continue;

            std::vector<Sf2GenRec> globalInstGens;
            for (size_t ib = iBagStart; ib < iBagEnd; ++ib)
            {
                const size_t igStart = ibags[ib].genIdx;
                const size_t igEnd = (ib + 1 < ibags.size()) ? std::min(igens.size(), static_cast<size_t>(ibags[ib + 1].genIdx)) : igens.size();
                int smpIdx = -1;
                std::vector<Sf2GenRec> iZoneGens;
                for (size_t g = igStart; g < igEnd; ++g)
                {
                    if (igens[g].oper == kGenSampleId)
                        smpIdx = static_cast<int>(igens[g].uAmount);
                    else
                        iZoneGens.push_back(igens[g]);
                }

                if (smpIdx < 0)
                {
                    if (ib == iBagStart)
                        globalInstGens = std::move(iZoneGens);
                    continue;
                }
                if (static_cast<size_t>(smpIdx) + 1 >= shdrs.size())
                    continue;

                RawZoneSpec z;
                z.sampleIdx = smpIdx;
                for (const auto& g : globalInstGens) applyGenToZone(z, g, false);
                for (const auto& g : iZoneGens)      applyGenToZone(z, g, false);
                for (const auto& g : globalPresetGens) applyGenToZone(z, g, true);
                for (const auto& g : pZoneGens)        applyGenToZone(z, g, true);

                if (z.keyLow <= z.keyHigh && z.velLow <= z.velHigh)
                    collectedZones.push_back(z);
            }
        }
    };

    // Sort preset order: bank 0 / lowest program first
    std::vector<size_t> presetOrder;
    for (size_t i = 0; i + 1 < presets.size(); ++i)
        presetOrder.push_back(i);
    std::sort(presetOrder.begin(), presetOrder.end(), [&](size_t a, size_t b) {
        if (presets[a].bank != presets[b].bank)
            return presets[a].bank < presets[b].bank;
        return presets[a].preset < presets[b].preset;
    });

    struct PlayablePresetEntry
    {
        size_t phdrIdx { 0 };
        uint16_t bank { 0 };
        uint16_t program { 0 };
        juce::String name;
    };

    std::vector<PlayablePresetEntry> playablePresets;
    int selectedPlayableIdx = -1;
    std::vector<RawZoneSpec> chosenZones;

    for (size_t idx : presetOrder)
    {
        collectedZones.clear();
        extractPresetZones(idx);
        if (collectedZones.empty())
            continue;

        const auto& p = presets[idx];
        juce::String pName = (p.name.isNotEmpty() && !p.name.equalsIgnoreCase("EOP"))
                                 ? p.name
                                 : (bankName + " " + juce::String(p.bank) + ":" + juce::String(p.preset));

        const int entryIdx = static_cast<int>(playablePresets.size());
        playablePresets.push_back({ idx, p.bank, p.preset, pName });

        const bool matchesTarget = (targetBank >= 0 && targetProgram >= 0
                                    && static_cast<int>(p.bank) == targetBank
                                    && static_cast<int>(p.preset) == targetProgram);
        if (matchesTarget)
        {
            selectedPlayableIdx = entryIdx;
            chosenZones = collectedZones;
        }
        else if (selectedPlayableIdx < 0)
        {
            selectedPlayableIdx = entryIdx;
            chosenZones = collectedZones;
        }
    }

    if (selectedPlayableIdx < 0 || chosenZones.empty())
    {
        outError = "No playable sample zones found in SoundFont 2 file.";
        return false;
    }

    const auto& selectedPreset = playablePresets[static_cast<size_t>(selectedPlayableIdx)];
    chosenPresetName = selectedPreset.name;
    collectedZones = std::move(chosenZones);

    juce::File extractDir = extractBaseDir.getChildFile(
        juce::String::formatted("B%u_P%u", static_cast<unsigned>(selectedPreset.bank),
                                static_cast<unsigned>(selectedPreset.program)));
    extractDir.deleteRecursively();
    extractDir.createDirectory();

    // Re-pair linked stereo L/R zones into single stereo zones
    std::vector<bool> consumed(collectedZones.size(), false);
    std::map<std::pair<int, int>, juce::File> extractedWavCache;
    std::set<juce::String> usedNames;

    SampleMapState parsed;
    parsed.instrument.instrumentName = chosenPresetName;
    if (!playablePresets.empty())
    {
        parsed.instrument.bundledPresetPaths.clear();
        for (const auto& pe : playablePresets)
            parsed.instrument.bundledPresetPaths.add(makePresetRef(sf2File, pe.bank, pe.program, pe.name));
        parsed.instrument.activeBundledPresetIndex = selectedPlayableIdx;
    }
    parsed.pitchTrackingEnabled = true;
    parsed.oneShotEnabled = false;
    parsed.loopingEnabled = false;
    parsed.useLoopPoints = false;
    parsed.roundRobinMode = 0;

    bool setGlobalAtk = false;
    bool setGlobalDec = false;
    bool setGlobalSus = false;
    bool setGlobalRel = false;
    int pitchOffCount = 0;
    int totalZones = 0;

    for (size_t i = 0; i < collectedZones.size(); ++i)
    {
        if (consumed[i])
            continue;
        consumed[i] = true;

        const auto& rz = collectedZones[i];
        const auto& smp = shdrs[static_cast<size_t>(rz.sampleIdx)];
        if ((smp.sampleType & 0x8000u) != 0)
            continue; // Skip ROM samples

        int leftIdx = rz.sampleIdx;
        int rightIdx = -1;

        if (smp.sampleType == kSfSampleLeft || smp.sampleType == kSfSampleRight)
        {
            const int linkedIdx = static_cast<int>(smp.sampleLink);
            for (size_t j = i + 1; j < collectedZones.size(); ++j)
            {
                if (!consumed[j] && collectedZones[j].sampleIdx == linkedIdx
                    && collectedZones[j].keyLow == rz.keyLow && collectedZones[j].keyHigh == rz.keyHigh
                    && collectedZones[j].velLow == rz.velLow && collectedZones[j].velHigh == rz.velHigh)
                {
                    consumed[j] = true;
                    if (smp.sampleType == kSfSampleLeft)
                    {
                        leftIdx = rz.sampleIdx;
                        rightIdx = linkedIdx;
                    }
                    else
                    {
                        leftIdx = linkedIdx;
                        rightIdx = rz.sampleIdx;
                    }
                    break;
                }
            }
        }

        const auto cacheKey = std::make_pair(leftIdx, rightIdx);
        juce::File wavFile;
        auto itWav = extractedWavCache.find(cacheKey);
        if (itWav != extractedWavCache.end())
        {
            wavFile = itWav->second;
        }
        else
        {
            const auto& lRec = shdrs[static_cast<size_t>(leftIdx)];
            const Sf2SampleRec* rRec = (rightIdx >= 0 && static_cast<size_t>(rightIdx) < shdrs.size())
                                           ? &shdrs[static_cast<size_t>(rightIdx)]
                                           : nullptr;

            juce::String stem = juce::File::createLegalFileName(lRec.name);
            if (stem.isEmpty())
                stem = "sf2_sample_" + juce::String(leftIdx + 1);
            juce::String wavName = stem + ".wav";
            int suffix = 2;
            while (usedNames.count(wavName.toLowerCase()) > 0)
                wavName = stem + "_" + juce::String(suffix++) + ".wav";
            usedNames.insert(wavName.toLowerCase());

            wavFile = extractDir.getChildFile(wavName);
            if (!writeSf2ExtractedWav(wavFile, smplChunk.data, smplChunk.size,
                                      sm24Chunk.data, sm24Chunk.size, lRec, rRec))
                continue;

            extractedWavCache[cacheKey] = wavFile;
        }

        const auto& lRec = shdrs[static_cast<size_t>(leftIdx)];
        const juce::int64 totalFrames = static_cast<juce::int64>(lRec.end) - static_cast<juce::int64>(lRec.start);
        if (totalFrames <= 0)
            continue;

        SampleMapZoneState z;
        z.filePath = wavFile.getFullPathName();
        z.sampleName = wavFile.getFileName();
        z.keyLow = juce::jlimit(0, 127, rz.keyLow);
        z.keyHigh = juce::jlimit(z.keyLow, 127, rz.keyHigh);
        z.velLow = juce::jlimit(0, 127, rz.velLow);
        z.velHigh = juce::jlimit(z.velLow, 127, rz.velHigh);

        const int baseRoot = (rz.rootOverride >= 0 && rz.rootOverride <= 127)
                                 ? rz.rootOverride
                                 : ((lRec.originalPitch <= 127) ? static_cast<int>(lRec.originalPitch) : 60);
        z.rootNote = juce::jlimit(0, 127, baseRoot - rz.coarseTune);
        z.fineTuneCents = juce::jlimit(-100.0f, 100.0f, static_cast<float>(rz.fineTune + static_cast<int>(lRec.pitchCorrection)));
        z.gainDb = juce::jlimit(-24.0f, 12.0f, -static_cast<float>(rz.attenuationCb) / 10.0f);

        const float holdMs = rz.hasHold ? juce::jlimit(0.0f, 8000.0f, timecentsToMs(rz.holdTc, 0.0f)) : 0.0f;
        z.attackMs = rz.hasAtk ? juce::jlimit(0.0f, 10000.0f, timecentsToMs(rz.atkTc, 5.0f)) : parsed.globalAttackMs;
        z.decayMs = (rz.hasDec || rz.hasHold)
                        ? juce::jlimit(0.0f, 12000.0f, timecentsToMs(rz.decTc, 100.0f) + holdMs)
                        : parsed.globalDecayMs;
        z.sustainLevel = rz.hasSus ? centibelsToSustain(rz.susCb) : parsed.globalSustainLevel;
        z.releaseMs = rz.hasRel ? juce::jlimit(5.0f, 15000.0f, timecentsToMs(rz.relTc, 200.0f)) : parsed.globalReleaseMs;

        if (rz.hasAtk && !setGlobalAtk)
        {
            parsed.globalAttackMs = z.attackMs;
            setGlobalAtk = true;
        }
        if (rz.hasDec && !setGlobalDec)
        {
            parsed.globalDecayMs = z.decayMs;
            setGlobalDec = true;
        }
        if (rz.hasSus && !setGlobalSus)
        {
            parsed.globalSustainLevel = z.sustainLevel;
            setGlobalSus = true;
        }
        if (rz.hasRel && !setGlobalRel)
        {
            parsed.globalReleaseMs = z.releaseMs;
            setGlobalRel = true;
        }

        if (rz.scaleTuning <= 0)
            ++pitchOffCount;

        if (totalFrames > 8)
        {
            const juce::int64 relStart = juce::jlimit<juce::int64>(0, totalFrames - 1, rz.startOff);
            const juce::int64 relEnd = juce::jlimit<juce::int64>(relStart + 1, totalFrames, totalFrames + rz.endOff);
            if (relStart > 0)
                z.sampleStartRatio = juce::jlimit(0.0, 0.999, static_cast<double>(relStart) / static_cast<double>(totalFrames));
            if (relEnd < totalFrames)
                z.sampleEndRatio = juce::jlimit(z.sampleStartRatio + 0.001, 1.0, static_cast<double>(relEnd) / static_cast<double>(totalFrames));

            const bool loopEnabled = (rz.sampleModes == 1 || rz.sampleModes == 3);
            if (loopEnabled && lRec.endLoop > lRec.startLoop)
            {
                const juce::int64 ls = juce::jlimit<juce::int64>(
                    0, totalFrames - 2,
                    static_cast<juce::int64>(lRec.startLoop) - static_cast<juce::int64>(lRec.start) + rz.loopStartOff);
                const juce::int64 le = juce::jlimit<juce::int64>(
                    ls + 1, totalFrames,
                    static_cast<juce::int64>(lRec.endLoop) - static_cast<juce::int64>(lRec.start) + rz.loopEndOff);
                if (le > ls + 4)
                {
                    z.loopInRatio = juce::jlimit(0.0, 0.999, static_cast<double>(ls) / static_cast<double>(totalFrames));
                    z.loopOutRatio = juce::jlimit(z.loopInRatio + 0.001, 1.0, static_cast<double>(le) / static_cast<double>(totalFrames));

                    // Compute an automatic phase-locked loop crossfade duration sized to the loop region
                    // and available pre-loop lead-in so sustained SF2 loops transition seamlessly without
                    // timbre jumps, clicks, or level bumps.
                    const double sr = (lRec.sampleRate > 0) ? static_cast<double>(lRec.sampleRate) : 44100.0;
                    const double loopDurMs = (static_cast<double>(le - ls) / sr) * 1000.0;
                    const double preLoopMs = (static_cast<double>(ls) / sr) * 1000.0;
                    double targetXfadeMs = (loopDurMs >= 20.0)
                        ? juce::jlimit(4.0, 45.0, loopDurMs * 0.25)
                        : juce::jlimit(0.5, 4.0, loopDurMs * 0.15);
                    if (preLoopMs >= 2.0)
                        targetXfadeMs = std::min(targetXfadeMs, preLoopMs * 0.85);
                    z.loopCrossfadeMs = juce::jlimit(0.5, 45.0, targetXfadeMs);

                    z.loopMarkersSet = true;
                    z.isLooping = true;
                }
            }
        }

        parsed.zones.push_back(std::move(z));
        ++totalZones;
    }

    if (parsed.zones.empty())
    {
        outError = "Could not extract any playable audio zones from SoundFont 2 file.";
        return false;
    }

    if (totalZones > 0 && pitchOffCount == totalZones)
        parsed.pitchTrackingEnabled = false;

    outState = std::move(parsed);
    return true;
}

bool SoundFont2Format::exportPresetWithSamples(const SampleMapState& state,
                                               const juce::File& targetSf2File,
                                               AudioEngine* audioEngine,
                                               juce::String& outError)
{
    if (state.zones.empty())
    {
        outError = "No sample zones mapped to export.";
        return false;
    }

    juce::File sf2File = targetSf2File;
    if (!sf2File.hasFileExtension("sf2"))
        sf2File = sf2File.withFileExtension("sf2");

    const juce::String presetName = sf2File.getFileNameWithoutExtension().isNotEmpty()
                                        ? sf2File.getFileNameWithoutExtension()
                                        : "OWMB_SoundFont";

    // Build PCM 16-bit sample pool (smpl), shdr table, and instrument zones (ibag/igen)
    std::vector<uint8_t> smplBytes;
    std::vector<Sf2SampleRec> shdrs;
    std::vector<std::vector<Sf2GenRec>> instZoneGens;

    struct CachedSf2Sample
    {
        int leftIdx { -1 };
        int rightIdx { -1 };
        uint32_t frames { 0 };
    };
    std::map<juce::String, CachedSf2Sample> sampleCache;

    auto appendMonoChannel = [&](const float* samples, int numFrames,
                                 const juce::String& name, uint32_t sr,
                                 uint8_t rootNote, uint32_t relLoopStart, uint32_t relLoopEnd,
                                 uint16_t sampleType, uint16_t sampleLink) -> int {
        const uint32_t startOffset = static_cast<uint32_t>(smplBytes.size() / 2);
        const size_t oldSize = smplBytes.size();
        smplBytes.resize(oldSize + static_cast<size_t>(numFrames + kSf2SamplePadding) * 2, 0);

        uint8_t* dst = smplBytes.data() + oldSize;
        for (int i = 0; i < numFrames; ++i)
        {
            const float clamped = juce::jlimit(-1.0f, 1.0f, samples[i]);
            const int16_t s16 = static_cast<int16_t>(juce::jlimit(-32768, 32767, juce::roundToInt(clamped * 32767.0f)));
            dst[i * 2] = static_cast<uint8_t>(static_cast<uint16_t>(s16) & 0xFFu);
            dst[i * 2 + 1] = static_cast<uint8_t>((static_cast<uint16_t>(s16) >> 8) & 0xFFu);
        }

        Sf2SampleRec rec;
        rec.name = name;
        rec.start = startOffset;
        rec.end = startOffset + static_cast<uint32_t>(numFrames);
        rec.startLoop = startOffset + relLoopStart;
        rec.endLoop = startOffset + relLoopEnd;
        rec.sampleRate = sr;
        rec.originalPitch = rootNote;
        rec.pitchCorrection = 0;
        rec.sampleLink = sampleLink;
        rec.sampleType = sampleType;

        const int idx = static_cast<int>(shdrs.size());
        shdrs.push_back(std::move(rec));
        return idx;
    };

    for (size_t i = 0; i < state.zones.size(); ++i)
    {
        const auto& z = state.zones[i];
        if (z.isReleaseTrigger)
            continue;

        const juce::String cacheKey = z.filePath + "|" + juce::String(z.loopInRatio, 4)
                                    + "|" + juce::String(z.loopOutRatio, 4)
                                    + "|" + juce::String(z.rootNote);

        CachedSf2Sample cached;
        auto it = sampleCache.find(cacheKey);
        if (it != sampleCache.end())
        {
            cached = it->second;
        }
        else
        {
            juce::AudioBuffer<float> buf;
            double sr = 44100.0;
            juce::File src(z.filePath);
            if (src.existsAsFile())
            {
                if (auto reader = AudioEngine::createAudioReaderForFile(src))
                {
                    if (reader->lengthInSamples > 0 && reader->numChannels > 0)
                    {
                        sr = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
                        buf.setSize(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
                        reader->read(&buf, 0, static_cast<int>(reader->lengthInSamples), 0, true, true);
                    }
                }
            }
            if (buf.getNumSamples() == 0 && audioEngine != nullptr && z.filePath.isNotEmpty())
                audioEngine->getCachedSampleCopy(z.filePath, buf, sr);

            if (buf.getNumSamples() <= 0 || buf.getNumChannels() <= 0)
                continue;

            const int numFrames = buf.getNumSamples();
            const uint32_t sampleRate = static_cast<uint32_t>(std::max(8000, juce::roundToInt(sr)));
            const uint8_t origPitch = static_cast<uint8_t>(juce::jlimit(0, 127, z.rootNote));

            uint32_t ls = 0;
            uint32_t le = (numFrames > 8) ? static_cast<uint32_t>(numFrames - 1) : 0;
            if ((z.isLooping || z.loopMarkersSet || state.loopingEnabled) && numFrames > 8)
            {
                ls = static_cast<uint32_t>(juce::jlimit(0, numFrames - 2,
                    juce::roundToInt(z.loopInRatio * static_cast<double>(numFrames))));
                le = static_cast<uint32_t>(juce::jlimit(static_cast<int>(ls) + 1, numFrames - 1,
                    juce::roundToInt(z.loopOutRatio * static_cast<double>(numFrames))));
            }

            juce::String baseName = juce::File::createLegalFileName(
                juce::File(z.sampleName.isNotEmpty() ? z.sampleName : src.getFileName()).getFileNameWithoutExtension());
            if (baseName.isEmpty())
                baseName = "smp_" + juce::String(static_cast<int>(i + 1));

            if (buf.getNumChannels() >= 2)
            {
                const int lIdx = static_cast<int>(shdrs.size());
                const int rIdx = lIdx + 1;
                appendMonoChannel(buf.getReadPointer(0), numFrames, baseName.substring(0, 17) + "_L",
                                  sampleRate, origPitch, ls, le, kSfSampleLeft, static_cast<uint16_t>(rIdx));
                appendMonoChannel(buf.getReadPointer(1), numFrames, baseName.substring(0, 17) + "_R",
                                  sampleRate, origPitch, ls, le, kSfSampleRight, static_cast<uint16_t>(lIdx));
                cached.leftIdx = lIdx;
                cached.rightIdx = rIdx;
            }
            else
            {
                cached.leftIdx = appendMonoChannel(buf.getReadPointer(0), numFrames, baseName.substring(0, 19),
                                                   sampleRate, origPitch, ls, le, kSfSampleMono, 0);
                cached.rightIdx = -1;
            }
            cached.frames = static_cast<uint32_t>(numFrames);
            sampleCache[cacheKey] = cached;
        }

        auto addZoneForChannel = [&](int sampleIdx, int panVal) {
            std::vector<Sf2GenRec> gens;

            // Mandatory SF2 generator order: keyRange first, velRange second, ..., sampleID LAST
            const uint16_t keyRangeVal = static_cast<uint16_t>(
                (juce::jlimit(0, 127, z.keyLow) & 0xFF) | ((juce::jlimit(0, 127, z.keyHigh) & 0xFF) << 8));
            gens.push_back({ kGenKeyRange, keyRangeVal });

            if (z.velLow > 0 || z.velHigh < 127)
            {
                const uint16_t velRangeVal = static_cast<uint16_t>(
                    (juce::jlimit(0, 127, z.velLow) & 0xFF) | ((juce::jlimit(0, 127, z.velHigh) & 0xFF) << 8));
                gens.push_back({ kGenVelRange, velRangeVal });
            }

            if (cached.frames > 8)
            {
                const int startOff = juce::jlimit(0, static_cast<int>(cached.frames) - 1,
                    juce::roundToInt(z.sampleStartRatio * static_cast<double>(cached.frames)));
                const int endTarget = juce::jlimit(startOff + 1, static_cast<int>(cached.frames),
                    juce::roundToInt(z.sampleEndRatio * static_cast<double>(cached.frames)));
                const int endDelta = endTarget - static_cast<int>(cached.frames); // <= 0

                if (startOff > 0)
                {
                    const int coarse = startOff / 32768;
                    const int fine = startOff % 32768;
                    if (fine != 0)
                        gens.push_back({ kGenStartAddrsOffset, static_cast<uint16_t>(static_cast<int16_t>(fine)) });
                    if (coarse != 0)
                        gens.push_back({ kGenStartAddrsCoarse, static_cast<uint16_t>(static_cast<int16_t>(coarse)) });
                }
                if (endDelta < 0)
                {
                    const int coarse = endDelta / 32768;
                    const int fine = endDelta % 32768;
                    if (fine != 0)
                        gens.push_back({ kGenEndAddrsOffset, static_cast<uint16_t>(static_cast<int16_t>(fine)) });
                    if (coarse != 0)
                        gens.push_back({ kGenEndAddrsCoarse, static_cast<uint16_t>(static_cast<int16_t>(coarse)) });
                }
            }

            if (panVal != 0)
                gens.push_back({ kGenPan, static_cast<uint16_t>(static_cast<int16_t>(panVal)) });

            gens.push_back({ kGenVolEnvAttack, static_cast<uint16_t>(msToTimecents(z.attackMs)) });
            gens.push_back({ kGenVolEnvDecay, static_cast<uint16_t>(msToTimecents(z.decayMs)) });
            gens.push_back({ kGenVolEnvSustain, static_cast<uint16_t>(sustainToCentibels(z.sustainLevel)) });
            gens.push_back({ kGenVolEnvRelease, static_cast<uint16_t>(msToTimecents(z.releaseMs)) });

            if (z.gainDb < -0.05f)
            {
                const int16_t attenCb = static_cast<int16_t>(juce::jlimit(0, 1440, juce::roundToInt(-z.gainDb * 10.0f)));
                gens.push_back({ kGenInitialAttenuation, static_cast<uint16_t>(attenCb) });
            }

            if (std::abs(z.fineTuneCents) > 0.5f)
            {
                const int16_t ft = static_cast<int16_t>(juce::jlimit(-99, 99, juce::roundToInt(z.fineTuneCents)));
                gens.push_back({ kGenFineTune, static_cast<uint16_t>(ft) });
            }

            const bool zoneLoops = z.isLooping || state.loopingEnabled || (state.useLoopPoints && z.loopMarkersSet);
            gens.push_back({ kGenSampleModes, static_cast<uint16_t>(zoneLoops ? 1 : 0) });

            if (!state.pitchTrackingEnabled)
                gens.push_back({ kGenScaleTuning, 0 });

            gens.push_back({ kGenOverridingRootKey, static_cast<uint16_t>(juce::jlimit(0, 127, z.rootNote)) });
            gens.push_back({ kGenSampleId, static_cast<uint16_t>(sampleIdx) }); // MUST BE LAST

            instZoneGens.push_back(std::move(gens));
        };

        if (cached.rightIdx >= 0)
        {
            addZoneForChannel(cached.leftIdx, -500);
            addZoneForChannel(cached.rightIdx, 500);
        }
        else
        {
            addZoneForChannel(cached.leftIdx, 0);
        }
    }

    if (shdrs.empty() || instZoneGens.empty())
    {
        outError = "Could not export any audio samples into SoundFont 2 file.";
        return false;
    }

    // 1. INFO LIST chunk
    Sf2WriterBuf infoBody;
    {
        // ifil: version 2.01 (4 bytes LE: major=2, minor=1)
        std::vector<uint8_t> ifil = { 2, 0, 1, 0 };
        infoBody.writeChunk("ifil", ifil);
        infoBody.writeInfoTextSubchunk("isng", "EMU8000");
        infoBody.writeInfoTextSubchunk("INAM", presetName);
        infoBody.writeInfoTextSubchunk("ISFT", "OWMB (OpenWav)");
    }

    // 2. sdta LIST chunk
    Sf2WriterBuf sdtaBody;
    sdtaBody.writeChunk("smpl", smplBytes);

    // 3. pdta LIST chunk
    Sf2WriterBuf pdtaBody;

    // 3a. phdr (1 preset + EOP)
    {
        Sf2WriterBuf phdr;
        phdr.writeFixedAscii(presetName, 20);
        phdr.writeU16(0); // wPreset
        phdr.writeU16(0); // wBank
        phdr.writeU16(0); // wPresetBagNdx
        phdr.writeU32(0);
        phdr.writeU32(0);
        phdr.writeU32(0);

        phdr.writeFixedAscii("EOP", 20);
        phdr.writeU16(0);
        phdr.writeU16(0);
        phdr.writeU16(1); // terminal pbag index
        phdr.writeU32(0);
        phdr.writeU32(0);
        phdr.writeU32(0);
        pdtaBody.writeChunk("phdr", phdr.bytes);
    }

    // 3b. pbag (1 preset zone + terminal)
    {
        Sf2WriterBuf pbag;
        pbag.writeU16(0); pbag.writeU16(0);
        pbag.writeU16(1); pbag.writeU16(0);
        pdtaBody.writeChunk("pbag", pbag.bytes);
    }

    // 3c. pmod (1 terminal 10-byte zero record)
    {
        std::vector<uint8_t> pmod(10, 0);
        pdtaBody.writeChunk("pmod", pmod);
    }

    // 3d. pgen (instrument=0 + terminal)
    {
        Sf2WriterBuf pgen;
        pgen.writeU16(kGenInstrument); pgen.writeU16(0);
        pgen.writeU16(0); pgen.writeU16(0);
        pdtaBody.writeChunk("pgen", pgen.bytes);
    }

    // 3e. inst (1 instrument + EOI)
    {
        Sf2WriterBuf inst;
        inst.writeFixedAscii(presetName, 20);
        inst.writeU16(0);

        inst.writeFixedAscii("EOI", 20);
        inst.writeU16(static_cast<uint16_t>(instZoneGens.size()));
        pdtaBody.writeChunk("inst", inst.bytes);
    }

    // 3f. ibag + igen
    {
        Sf2WriterBuf ibag;
        Sf2WriterBuf igen;
        uint16_t genCursor = 0;
        for (const auto& zGens : instZoneGens)
        {
            ibag.writeU16(genCursor);
            ibag.writeU16(0);
            for (const auto& g : zGens)
            {
                igen.writeU16(g.oper);
                igen.writeU16(g.uAmount);
                ++genCursor;
            }
        }
        // Terminal ibag & igen
        ibag.writeU16(genCursor);
        ibag.writeU16(0);
        igen.writeU16(0);
        igen.writeU16(0);

        pdtaBody.writeChunk("ibag", ibag.bytes);

        std::vector<uint8_t> imod(10, 0);
        pdtaBody.writeChunk("imod", imod);

        pdtaBody.writeChunk("igen", igen.bytes);
    }

    // 3g. shdr (samples + EOS)
    {
        Sf2WriterBuf shdr;
        for (const auto& s : shdrs)
        {
            shdr.writeFixedAscii(s.name, 20);
            shdr.writeU32(s.start);
            shdr.writeU32(s.end);
            shdr.writeU32(s.startLoop);
            shdr.writeU32(s.endLoop);
            shdr.writeU32(s.sampleRate);
            shdr.writeU8(s.originalPitch);
            shdr.writeS8(s.pitchCorrection);
            shdr.writeU16(s.sampleLink);
            shdr.writeU16(s.sampleType);
        }
        // Terminal EOS
        shdr.writeFixedAscii("EOS", 20);
        shdr.writeU32(0);
        shdr.writeU32(0);
        shdr.writeU32(0);
        shdr.writeU32(0);
        shdr.writeU32(0);
        shdr.writeU8(0);
        shdr.writeS8(0);
        shdr.writeU16(0);
        shdr.writeU16(0);
        pdtaBody.writeChunk("shdr", shdr.bytes);
    }

    // Assemble complete RIFF sfbk container
    Sf2WriterBuf body;
    body.writeListChunk("INFO", infoBody.bytes);
    body.writeListChunk("sdta", sdtaBody.bytes);
    body.writeListChunk("pdta", pdtaBody.bytes);

    Sf2WriterBuf riff;
    riff.writeFourCC("RIFF");
    riff.writeU32(static_cast<uint32_t>(4 + body.bytes.size()));
    riff.writeFourCC("sfbk");
    riff.bytes.insert(riff.bytes.end(), body.bytes.begin(), body.bytes.end());

    sf2File.deleteFile();
    if (!sf2File.replaceWithData(riff.bytes.data(), riff.bytes.size()))
    {
        outError = "Failed to write SoundFont 2 file: " + sf2File.getFullPathName();
        return false;
    }

    return true;
}

} // namespace openwav
