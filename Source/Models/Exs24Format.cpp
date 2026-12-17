#include "Exs24Format.h"
#include "../Audio/AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace openwav
{

namespace
{

constexpr int kExsBlockTypeInstrument = 0x00;
constexpr int kExsBlockTypeZone       = 0x01;
constexpr int kExsBlockTypeGroup      = 0x02;
constexpr int kExsBlockTypeSample     = 0x03;
constexpr int kExsBlockTypeParams     = 0x04;

// EXS24 Amplitude Envelope (ENV1) & common global parameter IDs
constexpr int kParamMasterVolume      = 0x07;
constexpr int kParamPolyphonyVoices   = 0x05;
constexpr int kParamPitchBendUp       = 0x03;
constexpr int kParamPitchBendDown     = 0x04;
constexpr int kParamFilterCutoff      = 0x1e;
constexpr int kParamFilterDrive       = 0x4b;
constexpr int kParamEnv1Type          = 0x6b;
constexpr int kParamEnv1Sustain       = 0x51;
constexpr int kParamEnv1AtkHiVel      = 0x52;
constexpr int kParamEnv1AtkLoVel      = 0x53;
constexpr int kParamEnv1Decay         = 0x54;
constexpr int kParamEnv1Release       = 0x55;
constexpr int kParamEnv1VelSens       = 0x5a;

constexpr int kParamCountOld          = 100;
constexpr int kParamCountNew          = 200;

struct BinaryReader
{
    const uint8_t* data { nullptr };
    size_t size { 0 };
    size_t pos { 0 };

    size_t remaining() const { return (pos < size) ? (size - pos) : 0; }

    bool canRead(size_t n) const { return remaining() >= n; }

    void skip(size_t n)
    {
        pos = std::min(size, pos + n);
    }

    uint8_t readU8()
    {
        if (!canRead(1)) return 0;
        return data[pos++];
    }

    int8_t readS8()
    {
        return static_cast<int8_t>(readU8());
    }

    uint16_t readU16(bool bigEndian)
    {
        if (!canRead(2)) { pos = size; return 0; }
        const uint16_t b0 = data[pos++];
        const uint16_t b1 = data[pos++];
        return bigEndian ? static_cast<uint16_t>((b0 << 8) | b1)
                         : static_cast<uint16_t>(b0 | (b1 << 8));
    }

    int16_t readS16(bool bigEndian)
    {
        return static_cast<int16_t>(readU16(bigEndian));
    }

    uint32_t readU32(bool bigEndian)
    {
        if (!canRead(4)) { pos = size; return 0; }
        const uint32_t b0 = data[pos++];
        const uint32_t b1 = data[pos++];
        const uint32_t b2 = data[pos++];
        const uint32_t b3 = data[pos++];
        return bigEndian ? ((b0 << 24) | (b1 << 16) | (b2 << 8) | b3)
                         : (b0 | (b1 << 8) | (b2 << 16) | (b3 << 24));
    }

    int32_t readS32(bool bigEndian)
    {
        return static_cast<int32_t>(readU32(bigEndian));
    }

    juce::String readFixedAscii(size_t len)
    {
        const size_t avail = std::min(len, remaining());
        if (avail == 0)
            return {};

        size_t nulLen = 0;
        while (nulLen < avail && data[pos + nulLen] != 0)
            ++nulLen;

        juce::String result = juce::String::fromUTF8(reinterpret_cast<const char*>(data + pos),
                                                     static_cast<int>(nulLen));
        pos += avail;
        return result;
    }
};

struct BinaryWriter
{
    std::vector<uint8_t> bytes;

    void writeU8(uint8_t v) { bytes.push_back(v); }
    void writeS8(int8_t v)  { bytes.push_back(static_cast<uint8_t>(v)); }

    void writePad(size_t count)
    {
        bytes.insert(bytes.end(), count, 0);
    }

    void writeU16(uint16_t v, bool bigEndian)
    {
        if (bigEndian)
        {
            bytes.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
            bytes.push_back(static_cast<uint8_t>(v & 0xFF));
        }
        else
        {
            bytes.push_back(static_cast<uint8_t>(v & 0xFF));
            bytes.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        }
    }

    void writeU32(uint32_t v, bool bigEndian)
    {
        if (bigEndian)
        {
            bytes.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
            bytes.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
            bytes.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
            bytes.push_back(static_cast<uint8_t>(v & 0xFF));
        }
        else
        {
            bytes.push_back(static_cast<uint8_t>(v & 0xFF));
            bytes.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
            bytes.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
            bytes.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
        }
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
        if (copyLen < fixedLen)
            writePad(fixedLen - copyLen);
    }

    void writeFourCC(const char* fourcc)
    {
        for (int i = 0; i < 4; ++i)
            bytes.push_back(static_cast<uint8_t>(fourcc[i]));
    }

    void append(const BinaryWriter& other)
    {
        bytes.insert(bytes.end(), other.bytes.begin(), other.bytes.end());
    }
};

void writeExsBlock(BinaryWriter& out,
                   int blockType,
                   uint32_t blockIndex,
                   const juce::String& name,
                   const BinaryWriter& content,
                   bool bigEndian)
{
    out.writeU8(bigEndian ? 0 : 1);
    out.writeU8(1);
    out.writeU8(0);
    out.writeU8(static_cast<uint8_t>(blockType & 0x0F));
    out.writeU32(static_cast<uint32_t>(content.bytes.size()), bigEndian);
    out.writeU32(blockIndex, bigEndian);
    out.writeU32(0, bigEndian);
    out.writeFourCC(bigEndian ? "SOBT" : "TBOS");
    out.writeFixedAscii(name, 64);
    out.append(content);
}

bool isValidExsMagic(const juce::String& magic, bool bigEndian)
{
    if (bigEndian)
        return magic == "SOBT" || magic == "SOBJ";
    return magic == "TBOS" || magic == "JBOS";
}

struct ParsedExsZone
{
    juce::String name;
    bool pitchTrack { true };
    bool oneShot { false };
    bool reverse { false };
    bool velocityRangeOn { false };
    int key { 60 };
    int fineTuning { 0 };
    int pan { 0 };
    int volumeAdjust { 0 };
    int keyLow { 0 };
    int keyHigh { 127 };
    int velocityLow { 0 };
    int velocityHigh { 127 };
    uint32_t sampleStart { 0 };
    uint32_t sampleEnd { 0 };
    uint32_t loopStart { 0 };
    uint32_t loopEnd { 0 };
    uint32_t loopCrossfade { 0 };
    bool loopOn { false };
    int coarseTuning { 0 };
    int output { -1 };
    int32_t groupIndex { -1 };
    int32_t sampleIndex { -1 };
};

struct ParsedExsGroup
{
    int blockIndex { 0 };
    juce::String name;
    int volume { 0 };
    int pan { 0 };
    bool muted { false };
    int minVelocity { 0 };
    int maxVelocity { 127 };
    bool releaseTrigger { false };
    int output { 0 };
    int32_t roundRobinPrevGroup { -1 };
    int enableByType { 0 }; // 2 = round robin
};

struct ParsedExsSample
{
    juce::String blockName;
    uint32_t length { 0 };
    uint32_t sampleRate { 44100 };
    uint32_t bitDepth { 16 };
    uint32_t channels { 2 };
    juce::String filePath;
    juce::String fileName;
};

// Convert EXS24 0..127 envelope time parameter to milliseconds (logarithmic curve: 0 -> 0ms, 127 -> 10000ms)
float exsTimeParamToMs(int paramVal)
{
    const int clamped = juce::jlimit(0, 127, paramVal);
    if (clamped == 0)
        return 0.0f;
    const double norm = static_cast<double>(clamped) / 127.0;
    return static_cast<float>(10000.0 * norm * norm * norm);
}

int msToExsTimeParam(float ms)
{
    if (ms <= 0.05f)
        return 0;
    const double norm = std::cbrt(juce::jlimit(0.0, 1.0, static_cast<double>(ms) / 10000.0));
    return juce::jlimit(0, 127, juce::roundToInt(norm * 127.0));
}

// Find byte offset of PCM 'data' payload inside a WAV file (returns 44 if standard PCM WAV)
uint32_t findWavDataPayloadOffset(const juce::File& wavFile)
{
    juce::FileInputStream in(wavFile);
    if (!in.openedOk() || in.getTotalLength() < 44)
        return 44;

    char header[12] = {};
    if (in.read(header, 12) != 12)
        return 44;

    if (std::memcmp(header, "RIFF", 4) != 0 || std::memcmp(header + 8, "WAVE", 4) != 0)
        return 44;

    while (!in.isExhausted())
    {
        char chunkId[4] = {};
        if (in.read(chunkId, 4) != 4)
            break;
        uint8_t szBytes[4] = {};
        if (in.read(szBytes, 4) != 4)
            break;
        const uint32_t chunkSize = static_cast<uint32_t>(szBytes[0])
                                 | (static_cast<uint32_t>(szBytes[1]) << 8)
                                 | (static_cast<uint32_t>(szBytes[2]) << 16)
                                 | (static_cast<uint32_t>(szBytes[3]) << 24);

        if (std::memcmp(chunkId, "data", 4) == 0)
            return static_cast<uint32_t>(in.getPosition());

        const juce::int64 nextPos = in.getPosition() + static_cast<juce::int64>(chunkSize) + static_cast<juce::int64>(chunkSize & 1u);
        if (nextPos <= in.getPosition() || nextPos > in.getTotalLength())
            break;
        in.setPosition(nextPos);
    }

    return 44;
}

class SampleFileResolver
{
public:
    explicit SampleFileResolver(const juce::File& exsFile)
        : exsDir(exsFile.getParentDirectory()),
          exsStem(exsFile.getFileNameWithoutExtension())
    {
    }

    juce::File resolve(const juce::String& rawDirPath, const juce::String& rawFileName)
    {
        juce::String fileName = rawFileName.trim();
        juce::String dirPath = rawDirPath.trim().replaceCharacter('\\', '/');

        // Handle classic Mac HFS colon paths (e.g. "Macintosh HD:Samples:Piano:")
        if (dirPath.containsChar(':') && !dirPath.containsChar('/') && dirPath.indexOfChar(':') != 1)
            dirPath = "/" + dirPath.replaceCharacter(':', '/');

        if (fileName.isEmpty() && dirPath.isNotEmpty())
        {
            fileName = dirPath.fromLastOccurrenceOf("/", false, false);
            dirPath = dirPath.upToLastOccurrenceOf("/", false, false);
        }

        if (fileName.isEmpty())
            return {};

        // 1. Exact path stored inside the .exs sample block
        if (dirPath.isNotEmpty())
        {
            juce::File direct(dirPath);
            juce::File candidate = direct.isDirectory() ? direct.getChildFile(fileName) : juce::File(dirPath + "/" + fileName);
            if (candidate.existsAsFile())
                return candidate;
        }

        // 2. Same directory or common companion sample folders next to the .exs file
        const juce::String lastDirSegment = dirPath.trimCharactersAtEnd("/").fromLastOccurrenceOf("/", false, false);
        std::vector<juce::File> searchDirs = {
            exsDir,
            exsDir.getChildFile(exsStem),
            exsDir.getChildFile(exsStem + " Samples"),
            exsDir.getChildFile("Samples"),
            exsDir.getChildFile("Audio"),
            exsDir.getChildFile("Audio Files"),
            exsDir.getParentDirectory().getChildFile("Samples"),
            exsDir.getParentDirectory().getChildFile(exsStem),
            exsDir.getParentDirectory().getChildFile(exsStem + " Samples")
        };
        if (lastDirSegment.isNotEmpty())
        {
            searchDirs.push_back(exsDir.getChildFile(lastDirSegment));
            searchDirs.push_back(exsDir.getParentDirectory().getChildFile(lastDirSegment));
            searchDirs.push_back(exsDir.getParentDirectory().getChildFile("Samples").getChildFile(lastDirSegment));
        }

        for (const auto& d : searchDirs)
        {
            if (d.isDirectory())
            {
                auto f = d.getChildFile(fileName);
                if (f.existsAsFile())
                    return f;
            }
        }

        // 3. Lazy recursive filename index under exsDir (and sibling parent if small)
        ensureIndexed();

        const juce::String lowerName = fileName.toLowerCase();
        auto itExact = byLowerFilename.find(lowerName);
        if (itExact != byLowerFilename.end())
            return itExact->second;

        // 4. Fallback: stem match (e.g. .aif converted to .wav or .flac)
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

        auto indexRoot = [&](const juce::File& root) {
            if (!root.isDirectory())
                return;
            juce::Array<juce::File> files;
            root.findChildFiles(files, juce::File::findFiles, true,
                                "*.wav;*.aif;*.aiff;*.aifc;*.caf;*.flac;*.mp3;*.ogg;*.m4a");
            for (const auto& f : files)
            {
                const auto fn = f.getFileName();
                if (fn.startsWith("._") || fn.startsWith(".") || f.getFullPathName().contains("__MACOSX"))
                    continue;
                byLowerFilename.emplace(fn.toLowerCase(), f);
                byLowerStem.emplace(f.getFileNameWithoutExtension().toLowerCase(), f);
            }
        };

        indexRoot(exsDir);

        // Also scan parent directory if exsDir is a subfolder like "Sampler Instruments" / "EXS24"
        auto parent = exsDir.getParentDirectory();
        if (parent.isDirectory() && parent != exsDir)
        {
            const auto dirLower = exsDir.getFileName().toLowerCase();
            if (dirLower.contains("exs") || dirLower.contains("instrument") || dirLower.contains("preset") || dirLower.contains("sampler"))
            {
                indexRoot(parent);
            }
            else
            {
                // Always index a sibling Samples folder under parent if present
                indexRoot(parent.getChildFile("Samples"));
                indexRoot(parent.getChildFile(exsStem));
                indexRoot(parent.getChildFile(exsStem + " Samples"));
            }
        }
    }

    juce::File exsDir;
    juce::String exsStem;
    bool indexed { false };
    std::map<juce::String, juce::File> byLowerFilename;
    std::map<juce::String, juce::File> byLowerStem;
};

bool writeNormalizedWavForExs(const SampleMapZoneState& z,
                              const juce::File& sourceFile,
                              const juce::File& destWavFile,
                              AudioEngine* audioEngine,
                              uint32_t& outFrames,
                              uint32_t& outSampleRate,
                              uint32_t& outBitDepth,
                              uint32_t& outChannels)
{
    outFrames = 0;
    outSampleRate = 44100;
    outBitDepth = 24;
    outChannels = 2;

    juce::AudioBuffer<float> buffer;
    double sr = 44100.0;
    int bits = 24;

    if (sourceFile.existsAsFile())
    {
        auto reader = AudioEngine::createAudioReaderForFile(sourceFile);
        if (reader != nullptr && reader->lengthInSamples > 0 && reader->numChannels > 0)
        {
            sr = (reader->sampleRate > 0.0) ? reader->sampleRate : 44100.0;
            bits = (reader->bitsPerSample >= 16 && reader->bitsPerSample <= 24)
                       ? static_cast<int>(reader->bitsPerSample)
                       : 24;
            buffer.setSize(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
            reader->read(&buffer, 0, static_cast<int>(reader->lengthInSamples), 0, true, true);
        }
    }

    if (buffer.getNumSamples() == 0 && audioEngine != nullptr && z.filePath.isNotEmpty())
    {
        audioEngine->getCachedSampleCopy(z.filePath, buffer, sr);
    }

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

    fos.release(); // writer owns fos
    if (!writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples()))
        return false;

    writer.reset();

    outFrames = static_cast<uint32_t>(totalFrames);
    outSampleRate = static_cast<uint32_t>(juce::roundToInt(sr));
    outBitDepth = static_cast<uint32_t>(bits);
    outChannels = static_cast<uint32_t>(buffer.getNumChannels());
    return destWavFile.existsAsFile();
}

} // namespace

bool Exs24Format::isExs24File(const juce::File& file)
{
    if (!file.existsAsFile() || file.getSize() < 84)
        return false;

    juce::FileInputStream in(file);
    if (!in.openedOk())
        return false;

    uint8_t hdr[20] = {};
    if (in.read(hdr, 20) != 20)
        return false;

    const bool bigEndian = (hdr[0] == 0);
    const bool littleEndian = (hdr[0] == 1);
    if (!bigEndian && !littleEndian)
        return false;

    const juce::String magic = juce::String::fromUTF8(reinterpret_cast<const char*>(hdr + 16), 4);
    return isValidExsMagic(magic, bigEndian);
}

bool Exs24Format::parseFile(const juce::File& exsFile,
                            SampleMapState& outState,
                            juce::String& outError)
{
    if (!exsFile.existsAsFile())
    {
        outError = "EXS24 file does not exist.";
        return false;
    }

    juce::MemoryBlock fileData;
    if (!exsFile.loadFileAsData(fileData) || fileData.getSize() < 84)
    {
        outError = "EXS24 file is empty or too small.";
        return false;
    }

    BinaryReader r;
    r.data = static_cast<const uint8_t*>(fileData.getData());
    r.size = fileData.getSize();
    r.pos = 0;

    juce::String instrumentName = exsFile.getFileNameWithoutExtension();
    std::vector<ParsedExsZone> zones;
    std::map<int, ParsedExsGroup> groupsByIndex;
    std::vector<ParsedExsGroup> groupsOrdered;
    std::vector<ParsedExsSample> samples;
    std::map<int, int> params;

    int parsedBlocks = 0;
    while (r.remaining() >= 84)
    {
        const uint8_t endianByte = r.readU8();
        if (endianByte != 0 && endianByte != 1)
        {
            if (parsedBlocks == 0)
            {
                outError = "Not a valid EXS24 binary instrument file.";
                return false;
            }
            break;
        }
        const bool isBigEndian = (endianByte == 0);
        const uint8_t v1 = r.readU8();
        const uint8_t v2 = r.readU8();
        if (v1 != 1 && v2 != 0)
        {
            if (parsedBlocks == 0)
            {
                outError = "Unsupported EXS24 header version.";
                return false;
            }
            break;
        }

        const uint8_t typeAndFlags = r.readU8();
        const int blockType = typeAndFlags & 0x0F;

        uint32_t blockSize = r.readU32(isBigEndian);
        if ((typeAndFlags & 0x80) != 0)
            blockSize &= 0x7FFFu;

        const uint32_t blockIndex = r.readU32(isBigEndian);
        r.skip(4); // flags

        const juce::String magic = r.readFixedAscii(4);
        if (!isValidExsMagic(magic, isBigEndian))
        {
            if (parsedBlocks == 0)
            {
                outError = "Invalid EXS24 block magic ('" + magic + "').";
                return false;
            }
            break;
        }

        const juce::String blockName = r.readFixedAscii(64).trim();
        const size_t payloadSize = std::min(static_cast<size_t>(blockSize), r.remaining());
        BinaryReader br { r.data + r.pos, payloadSize, 0 };
        r.skip(payloadSize);
        ++parsedBlocks;

        if (blockType == kExsBlockTypeInstrument)
        {
            if (blockName.isNotEmpty())
                instrumentName = blockName;
        }
        else if (blockType == kExsBlockTypeZone)
        {
            if (br.size < 96)
                continue;

            ParsedExsZone z;
            z.name = blockName;

            const uint8_t zoneOpts = br.readU8();
            z.oneShot = (zoneOpts & 0x01) != 0;
            z.pitchTrack = (zoneOpts & 0x02) == 0;
            z.reverse = (zoneOpts & 0x04) != 0;
            z.velocityRangeOn = (zoneOpts & 0x08) != 0;

            z.key = br.readU8();
            z.fineTuning = br.readS8();
            z.pan = br.readS8();
            z.volumeAdjust = br.readS8();
            br.skip(1); // volumeScale
            z.keyLow = br.readU8();
            z.keyHigh = br.readU8();
            br.skip(1);
            z.velocityLow = br.readU8();
            z.velocityHigh = br.readU8();
            br.skip(1);
            z.sampleStart = br.readU32(isBigEndian);
            z.sampleEnd = br.readU32(isBigEndian);
            z.loopStart = br.readU32(isBigEndian);
            z.loopEnd = br.readU32(isBigEndian);
            z.loopCrossfade = br.readU32(isBigEndian);
            br.skip(1); // loopTune

            const uint8_t loopOpts = br.readU8();
            z.loopOn = (loopOpts & 0x01) != 0;

            br.skip(1);  // loopDirection
            br.skip(42); // reserved / unused
            br.skip(3);  // flexOptions, flexSpeed, tailTune
            z.coarseTuning = br.readS8();
            br.skip(1);
            const uint8_t outByte = br.readU8();
            z.output = ((zoneOpts & 0x40) != 0) ? static_cast<int>(outByte) : -1;
            br.skip(5);
            z.groupIndex = br.readS32(isBigEndian);
            z.sampleIndex = br.readS32(isBigEndian);

            zones.push_back(std::move(z));
        }
        else if (blockType == kExsBlockTypeGroup)
        {
            if (br.size < 76)
                continue;

            ParsedExsGroup g;
            g.blockIndex = static_cast<int>(blockIndex);
            g.name = blockName;
            g.volume = br.readS8();
            g.pan = br.readS8();
            br.skip(1); // polyphony
            const uint8_t opts = br.readU8();
            g.muted = (opts & 16) != 0;
            br.skip(1); // exclusive
            g.minVelocity = br.readU8();
            g.maxVelocity = br.readU8();
            br.skip(1); // sampleSelectRandomOffset
            br.skip(8);
            br.skip(2); // releaseTriggerTime
            br.skip(14);
            br.skip(4); // vel/key xfade
            br.skip(2);
            br.skip(2); // tempo low/high
            br.skip(1);
            br.skip(1); // cutoffOffset
            br.skip(1);
            br.skip(1); // resoOffset
            br.skip(12);
            br.skip(16); // env1 offsets
            br.skip(1);
            g.releaseTrigger = br.readU8() > 0;
            g.output = br.readU8();
            br.skip(1); // enableByNoteValue

            if (br.remaining() >= 9)
            {
                br.skip(4);
                g.roundRobinPrevGroup = br.readS32(isBigEndian);
                g.enableByType = br.readU8();
            }

            const int seqIdx = static_cast<int>(groupsOrdered.size());
            groupsOrdered.push_back(g);
            groupsByIndex[seqIdx] = g;
            if (g.blockIndex >= 0 && groupsByIndex.find(g.blockIndex) == groupsByIndex.end())
                groupsByIndex[g.blockIndex] = g;
        }
        else if (blockType == kExsBlockTypeSample)
        {
            if (br.size < 336)
                continue;

            ParsedExsSample s;
            s.blockName = blockName;
            br.skip(4); // waveDataStart
            s.length = br.readU32(isBigEndian);
            s.sampleRate = br.readU32(isBigEndian);
            s.bitDepth = br.readU32(isBigEndian);
            s.channels = br.readU32(isBigEndian);
            br.skip(4); // channels2
            br.skip(4);
            br.skip(4); // type FOURCC
            br.skip(4); // size
            br.skip(4); // isCompressed
            br.skip(40);
            s.filePath = br.readFixedAscii(256).trim();
            if (br.remaining() >= 256)
                s.fileName = br.readFixedAscii(256).trim();
            if (s.fileName.isEmpty())
                s.fileName = blockName;

            samples.push_back(std::move(s));
        }
        else if (blockType == kExsBlockTypeParams)
        {
            if (br.remaining() < 4)
                continue;
            const uint32_t oldCount = br.readU32(isBigEndian);
            const size_t oldBytes = static_cast<size_t>(oldCount) * 3;
            if (oldCount <= 4096 && br.canRead(oldBytes))
            {
                const uint8_t* pData = br.data + br.pos;
                for (uint32_t i = 0; i < oldCount; ++i)
                {
                    const int pid = pData[i];
                    if (pid != 0)
                    {
                        const size_t vOff = oldCount + 2 * i;
                        const uint16_t rawV = isBigEndian
                            ? static_cast<uint16_t>((static_cast<uint16_t>(pData[vOff]) << 8) | pData[vOff + 1])
                            : static_cast<uint16_t>(pData[vOff] | (static_cast<uint16_t>(pData[vOff + 1]) << 8));
                        params[pid] = static_cast<int>(static_cast<int16_t>(rawV));
                    }
                }
                br.skip(oldBytes);
            }

            if (br.remaining() >= 4)
            {
                const uint32_t newCount = br.readU32(isBigEndian);
                const size_t newBytes = static_cast<size_t>(newCount) * 4;
                if (newCount <= 4096 && br.canRead(newBytes))
                {
                    for (uint32_t i = 0; i < newCount; ++i)
                    {
                        const int pid = br.readU16(isBigEndian);
                        const int val = br.readS16(isBigEndian);
                        if (pid != 0)
                            params[pid] = val;
                    }
                }
            }
        }
    }

    if (zones.empty())
    {
        outError = "No sample zones found in EXS24 file.";
        return false;
    }

    // Reconstruct Round-Robin chain positions (1..8) per group
    std::map<int, int> groupRrIndex;
    for (int gIdx = 0; gIdx < static_cast<int>(groupsOrdered.size()); ++gIdx)
    {
        const auto& grp = groupsOrdered[static_cast<size_t>(gIdx)];
        if (grp.enableByType == 2) // Round Robin
        {
            int chainDepth = 1;
            int prev = grp.roundRobinPrevGroup;
            std::set<int> visited;
            visited.insert(gIdx);
            while (prev >= 0 && prev < static_cast<int>(groupsOrdered.size()) && visited.insert(prev).second && chainDepth < 8)
            {
                ++chainDepth;
                const auto& prevGrp = groupsOrdered[static_cast<size_t>(prev)];
                prev = (prevGrp.enableByType == 2) ? prevGrp.roundRobinPrevGroup : -1;
            }
            groupRrIndex[gIdx] = juce::jlimit(1, 8, chainDepth);
        }
        else
        {
            groupRrIndex[gIdx] = 1;
        }
    }

    // Global ADSR from ENV1 parameters (if present)
    SampleMapState parsed;
    parsed.instrument.instrumentName = instrumentName;
    parsed.pitchTrackingEnabled = true;
    parsed.oneShotEnabled = false;
    parsed.loopingEnabled = false;
    parsed.useLoopPoints = false; // Respect per-sampler Loop Pts default OFF
    parsed.roundRobinMode = 0;

    if (params.count(kParamEnv1AtkHiVel) > 0)
        parsed.globalAttackMs = juce::jlimit(0.0f, 2000.0f, exsTimeParamToMs(params[kParamEnv1AtkHiVel]));
    if (params.count(kParamEnv1Decay) > 0)
        parsed.globalDecayMs = juce::jlimit(0.0f, 2000.0f, exsTimeParamToMs(params[kParamEnv1Decay]));
    if (params.count(kParamEnv1Sustain) > 0)
        parsed.globalSustainLevel = juce::jlimit(0.0f, 1.0f, static_cast<float>(params[kParamEnv1Sustain]) / 127.0f);
    if (params.count(kParamEnv1Release) > 0)
        parsed.globalReleaseMs = juce::jlimit(5.0f, 5000.0f, exsTimeParamToMs(params[kParamEnv1Release]));

    SampleFileResolver resolver(exsFile);
    int resolvedCount = 0;
    int oneShotCount = 0;
    int pitchOffCount = 0;

    for (const auto& ez : zones)
    {
        if (ez.sampleIndex < 0 || ez.sampleIndex >= static_cast<int>(samples.size()))
            continue;

        const auto& es = samples[static_cast<size_t>(ez.sampleIndex)];
        const ParsedExsGroup* grp = nullptr;
        if (ez.groupIndex >= 0 && ez.groupIndex < static_cast<int>(groupsOrdered.size()))
            grp = &groupsOrdered[static_cast<size_t>(ez.groupIndex)];
        else if (ez.groupIndex >= 0 && groupsByIndex.count(ez.groupIndex) > 0)
            grp = &groupsByIndex[ez.groupIndex];

        if (grp != nullptr && grp->muted)
            continue;

        juce::File resolvedFile = resolver.resolve(es.filePath, es.fileName);
        if (!resolvedFile.existsAsFile())
            continue;

        ++resolvedCount;

        SampleMapZoneState z;
        z.filePath = resolvedFile.getFullPathName();
        z.sampleName = resolvedFile.getFileName();

        const int adjustedRoot = juce::jlimit(0, 127, ez.key - ez.coarseTuning);
        z.rootNote = adjustedRoot;
        z.keyLow = juce::jlimit(0, 127, ez.keyLow);
        z.keyHigh = juce::jlimit(z.keyLow, 127, ez.keyHigh);
        z.fineTuneCents = juce::jlimit(-100.0f, 100.0f, static_cast<float>(ez.fineTuning));

        int velLo = ez.velocityRangeOn ? juce::jlimit(0, 127, ez.velocityLow) : 0;
        int velHi = ez.velocityRangeOn ? juce::jlimit(velLo, 127, ez.velocityHigh) : 127;
        if (grp != nullptr)
        {
            velLo = std::max(velLo, juce::jlimit(0, 127, grp->minVelocity));
            velHi = std::min(velHi, juce::jlimit(0, 127, grp->maxVelocity));
            if (velHi < velLo)
                velHi = velLo;
        }
        z.velLow = velLo;
        z.velHigh = velHi;

        float combinedDb = static_cast<float>(ez.volumeAdjust);
        if (grp != nullptr)
            combinedDb += static_cast<float>(grp->volume);
        z.gainDb = juce::jlimit(-24.0f, 12.0f, combinedDb);

        z.attackMs = parsed.globalAttackMs;
        z.decayMs = parsed.globalDecayMs;
        z.sustainLevel = parsed.globalSustainLevel;
        z.releaseMs = parsed.globalReleaseMs;

        if (grp != nullptr)
        {
            z.isReleaseTrigger = grp->releaseTrigger;
            if (ez.groupIndex >= 0 && groupRrIndex.count(ez.groupIndex) > 0)
                z.roundRobinIndex = groupRrIndex[ez.groupIndex];
        }

        if (ez.oneShot)
            ++oneShotCount;
        if (!ez.pitchTrack)
            ++pitchOffCount;

        // Read actual file length to accurately map trim/loop frame positions
        juce::int64 totalFrames = static_cast<juce::int64>(es.length);
        std::unique_ptr<juce::AudioFormatReader> reader = AudioEngine::createAudioReaderForFile(resolvedFile);
        if (reader != nullptr && reader->lengthInSamples > 8)
        {
            totalFrames = reader->lengthInSamples;
        }

        if (totalFrames > 8)
        {
            if (ez.sampleStart > 0 && static_cast<juce::int64>(ez.sampleStart) < totalFrames - 8)
                z.sampleStartRatio = juce::jlimit(0.0, 0.999, static_cast<double>(ez.sampleStart) / static_cast<double>(totalFrames));

            if (ez.sampleEnd > 0 && static_cast<juce::int64>(ez.sampleEnd) > static_cast<juce::int64>(ez.sampleStart) + 8
                && static_cast<juce::int64>(ez.sampleEnd) < totalFrames)
            {
                z.sampleEndRatio = juce::jlimit(z.sampleStartRatio + 0.001, 1.0,
                                                static_cast<double>(ez.sampleEnd) / static_cast<double>(totalFrames));
            }

            if (ez.loopOn)
            {
                if (ez.loopEnd > ez.loopStart + 8 && static_cast<juce::int64>(ez.loopStart) < totalFrames - 8)
                {
                    const juce::int64 le = std::min<juce::int64>(totalFrames, static_cast<juce::int64>(ez.loopEnd));
                    z.loopInRatio = juce::jlimit(0.0, 0.999, static_cast<double>(ez.loopStart) / static_cast<double>(totalFrames));
                    z.loopOutRatio = juce::jlimit(z.loopInRatio + 0.001, 1.0, static_cast<double>(le) / static_cast<double>(totalFrames));
                    if (ez.loopCrossfade > 0)
                        z.loopCrossfadeMs = juce::jlimit(0.0, 500.0, static_cast<double>(ez.loopCrossfade));
                    z.loopMarkersSet = true;
                    z.isLooping = true;
                }
                else
                {
                    // EXS24 loopOn without explicit frame bounds: only apply embedded WAV/AIFF loop points if they exist
                    double metaIn = 0.0, metaOut = 1.0, metaXf = 0.0;
                    bool metaHasLoop = false;
                    int metaRoot = -1;
                    if (AudioEngine::extractMetadataLoopAndRoot(resolvedFile, reader.get(),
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
    }

    if (parsed.zones.empty())
    {
        outError = "EXS24 instrument parsed (" + juce::String(static_cast<int>(zones.size()))
                 + " zones), but none of its referenced audio sample files could be found nearby.";
        return false;
    }

    if (resolvedCount > 0 && oneShotCount == resolvedCount)
        parsed.oneShotEnabled = true;
    if (resolvedCount > 0 && pitchOffCount == resolvedCount)
        parsed.pitchTrackingEnabled = false;

    outState = std::move(parsed);
    return true;
}

bool Exs24Format::exportPresetWithSamples(const SampleMapState& state,
                                          const juce::File& targetExsFile,
                                          AudioEngine* audioEngine,
                                          juce::String& outError)
{
    if (state.zones.empty())
    {
        outError = "No sample zones mapped to export.";
        return false;
    }

    juce::File exsFile = targetExsFile;
    if (!exsFile.hasFileExtension("exs"))
        exsFile = exsFile.withFileExtension("exs");

    const juce::String presetName = exsFile.getFileNameWithoutExtension().isNotEmpty()
                                        ? exsFile.getFileNameWithoutExtension()
                                        : "OWMB_Instrument";
    const juce::File parentDir = exsFile.getParentDirectory();
    if (!parentDir.createDirectory())
    {
        outError = "Could not create destination directory: " + parentDir.getFullPathName();
        return false;
    }

    const juce::File samplesDir = parentDir.getChildFile(presetName + " Samples");
    if (!samplesDir.createDirectory())
    {
        outError = "Could not create companion Samples folder: " + samplesDir.getFullPathName();
        return false;
    }

    constexpr bool kBigEndian = false; // Standard modern Intel/Apple Silicon EXS24 little-endian ('TBOS')

    struct ExportedSampleInfo
    {
        int sampleIndex { 0 };
        juce::File wavFile;
        uint32_t waveDataStart { 44 };
        uint32_t frames { 0 };
        uint32_t sampleRate { 44100 };
        uint32_t bitDepth { 24 };
        uint32_t channels { 2 };
        uint32_t fileSize { 0 };
    };

    std::vector<ExportedSampleInfo> exportedSamples;
    std::map<juce::String, int> samplePathToIndex;
    std::set<juce::String> usedWavNames;

    // Collect distinct groups: Note-On RR groups (1..N) + optional Release Trigger group
    std::set<int> noteOnRrGroups;
    bool hasReleaseGroup = false;
    for (const auto& z : state.zones)
    {
        if (z.isReleaseTrigger)
            hasReleaseGroup = true;
        else
            noteOnRrGroups.insert(juce::jlimit(1, 8, z.roundRobinIndex));
    }
    if (noteOnRrGroups.empty() && !hasReleaseGroup)
        noteOnRrGroups.insert(1);

    struct ExportGroupDef
    {
        int exsGroupIndex { 0 };
        juce::String name;
        bool isRelease { false };
        bool isRoundRobin { false };
        int32_t prevRrGroup { -1 };
    };

    std::vector<ExportGroupDef> groups;
    std::map<int, int> rrToGroupIndex;
    const bool useRrChain = (noteOnRrGroups.size() > 1);
    int32_t prevRr = -1;
    for (int rr : noteOnRrGroups)
    {
        ExportGroupDef g;
        g.exsGroupIndex = static_cast<int>(groups.size());
        g.name = useRrChain ? ("RR " + juce::String(rr)) : "Group 1";
        g.isRelease = false;
        g.isRoundRobin = useRrChain;
        g.prevRrGroup = prevRr;
        prevRr = g.exsGroupIndex;
        rrToGroupIndex[rr] = g.exsGroupIndex;
        groups.push_back(std::move(g));
    }

    int releaseGroupIndex = -1;
    if (hasReleaseGroup)
    {
        ExportGroupDef g;
        g.exsGroupIndex = static_cast<int>(groups.size());
        g.name = "Release";
        g.isRelease = true;
        g.isRoundRobin = false;
        g.prevRrGroup = -1;
        releaseGroupIndex = g.exsGroupIndex;
        groups.push_back(std::move(g));
    }

    struct ExportZoneEntry
    {
        SampleMapZoneState zone;
        int groupIndex { 0 };
        int sampleIndex { 0 };
    };

    std::vector<ExportZoneEntry> exportZones;
    exportZones.reserve(state.zones.size());

    for (size_t i = 0; i < state.zones.size(); ++i)
    {
        const auto& z = state.zones[i];
        juce::File srcFile(z.filePath);

        // Deduplicate by source file + loop settings key so shared samples aren't duplicated unnecessarily
        const juce::String dedupKey = z.filePath + "|" + juce::String(z.isLooping ? 1 : 0)
                                    + "|" + juce::String(z.loopInRatio, 4) + "|" + juce::String(z.loopOutRatio, 4);

        int smpIdx = -1;
        auto it = samplePathToIndex.find(dedupKey);
        if (it != samplePathToIndex.end())
        {
            smpIdx = it->second;
        }
        else
        {
            juce::String baseName = juce::File::createLegalFileName(
                juce::File(z.sampleName.isNotEmpty() ? z.sampleName : srcFile.getFileName()).getFileNameWithoutExtension());
            if (baseName.isEmpty())
                baseName = "sample_" + juce::String(static_cast<int>(i + 1));

            juce::String wavName = baseName + ".wav";
            int suffix = 2;
            while (usedWavNames.count(wavName.toLowerCase()) > 0)
                wavName = baseName + "_" + juce::String(suffix++) + ".wav";
            usedWavNames.insert(wavName.toLowerCase());

            juce::File destWav = samplesDir.getChildFile(wavName);
            uint32_t frames = 0, sr = 44100, bits = 24, ch = 2;
            if (!writeNormalizedWavForExs(z, srcFile, destWav, audioEngine, frames, sr, bits, ch))
                continue;

            ExportedSampleInfo info;
            info.sampleIndex = static_cast<int>(exportedSamples.size());
            info.wavFile = destWav;
            info.waveDataStart = findWavDataPayloadOffset(destWav);
            info.frames = frames;
            info.sampleRate = sr;
            info.bitDepth = bits;
            info.channels = ch;
            info.fileSize = static_cast<uint32_t>(destWav.getSize());

            smpIdx = info.sampleIndex;
            samplePathToIndex[dedupKey] = smpIdx;
            exportedSamples.push_back(std::move(info));
        }

        ExportZoneEntry entry;
        entry.zone = z;
        entry.sampleIndex = smpIdx;
        if (z.isReleaseTrigger && releaseGroupIndex >= 0)
            entry.groupIndex = releaseGroupIndex;
        else
            entry.groupIndex = rrToGroupIndex[juce::jlimit(1, 8, z.roundRobinIndex)];

        exportZones.push_back(std::move(entry));
    }

    if (exportZones.empty() || exportedSamples.empty())
    {
        outError = "Could not export any audio samples for the EXS24 instrument.";
        return false;
    }

    BinaryWriter fileOut;

    // 1. Instrument Header Block (type 0x00)
    {
        BinaryWriter inst;
        inst.writeU32(0, kBigEndian);
        inst.writeU32(static_cast<uint32_t>(exportZones.size()), kBigEndian);
        inst.writeU32(static_cast<uint32_t>(groups.size()), kBigEndian);
        inst.writeU32(static_cast<uint32_t>(exportedSamples.size()), kBigEndian);
        inst.writeU32(1, kBigEndian); // 1 parameters block
        inst.writeU32(0, kBigEndian);
        inst.writeU32(0, kBigEndian);
        inst.writeU32(0, kBigEndian);
        inst.writeU32(0, kBigEndian);
        inst.writeU32(0, kBigEndian);
        writeExsBlock(fileOut, kExsBlockTypeInstrument, 0, presetName, inst, kBigEndian);
    }

    // 2. Zone Blocks (type 0x01)
    for (uint32_t zi = 0; zi < static_cast<uint32_t>(exportZones.size()); ++zi)
    {
        const auto& ez = exportZones[zi];
        const auto& z = ez.zone;
        const auto& smp = exportedSamples[static_cast<size_t>(ez.sampleIndex)];

        const bool hasVelSplit = (z.velLow > 0 || z.velHigh < 127);
        const bool isOneShot = state.oneShotEnabled || z.isReleaseTrigger;
        const bool pitchTrack = state.pitchTrackingEnabled;

        const uint8_t zoneOpts = static_cast<uint8_t>((isOneShot ? 1 : 0)
                                                    | (pitchTrack ? 0 : 2)
                                                    | (hasVelSplit ? 8 : 0));

        const uint32_t smpStart = static_cast<uint32_t>(
            juce::jlimit<juce::int64>(0, std::max<juce::int64>(0, static_cast<juce::int64>(smp.frames) - 1),
                                      static_cast<juce::int64>(std::llround(z.sampleStartRatio * static_cast<double>(smp.frames)))));
        const uint32_t smpEnd = static_cast<uint32_t>(
            juce::jlimit<juce::int64>(static_cast<juce::int64>(smpStart) + 1,
                                      std::max<juce::int64>(static_cast<juce::int64>(smpStart) + 1, static_cast<juce::int64>(smp.frames)),
                                      static_cast<juce::int64>(std::llround(z.sampleEndRatio * static_cast<double>(smp.frames)))));

        const bool hasLoopBounds = (z.isLooping || z.loopMarkersSet || state.loopingEnabled);
        const bool zoneLoops = z.isLooping || state.loopingEnabled || (state.useLoopPoints && z.loopMarkersSet);
        uint32_t loopStart = 0;
        uint32_t loopEnd = 0;
        if (hasLoopBounds && smp.frames > 8)
        {
            loopStart = static_cast<uint32_t>(
                juce::jlimit<juce::int64>(0, static_cast<juce::int64>(smp.frames) - 2,
                                          static_cast<juce::int64>(std::llround(z.loopInRatio * static_cast<double>(smp.frames)))));
            loopEnd = static_cast<uint32_t>(
                juce::jlimit<juce::int64>(static_cast<juce::int64>(loopStart) + 1, static_cast<juce::int64>(smp.frames),
                                          static_cast<juce::int64>(std::llround(z.loopOutRatio * static_cast<double>(smp.frames)))));
        }

        BinaryWriter zb;
        zb.writeU8(zoneOpts);
        zb.writeU8(static_cast<uint8_t>(juce::jlimit(0, 127, z.rootNote)));
        zb.writeS8(static_cast<int8_t>(juce::jlimit(-50, 50, juce::roundToInt(z.fineTuneCents))));
        zb.writeS8(0); // pan
        zb.writeS8(static_cast<int8_t>(juce::jlimit(-96, 12, juce::roundToInt(z.gainDb))));
        zb.writeU8(0); // volumeScale
        zb.writeU8(static_cast<uint8_t>(juce::jlimit(0, 127, z.keyLow)));
        zb.writeU8(static_cast<uint8_t>(juce::jlimit(0, 127, z.keyHigh)));
        zb.writePad(1);
        zb.writeU8(static_cast<uint8_t>(juce::jlimit(0, 127, z.velLow)));
        zb.writeU8(static_cast<uint8_t>(juce::jlimit(0, 127, z.velHigh)));
        zb.writePad(1);
        zb.writeU32(smpStart, kBigEndian);
        zb.writeU32(smpEnd, kBigEndian);
        zb.writeU32(loopStart, kBigEndian);
        zb.writeU32(loopEnd, kBigEndian);
        zb.writeU32(static_cast<uint32_t>(juce::jlimit(0, 500, juce::roundToInt(z.loopCrossfadeMs))), kBigEndian);
        zb.writeU8(0); // loopTune
        zb.writeU8(zoneLoops ? 1 : 0); // loopOn
        zb.writeU8(0); // loopDirection (forward)
        zb.writePad(42);
        zb.writeU8(0); // flexOptions
        zb.writeU8(0); // flexSpeed
        zb.writeU8(0); // tailTune
        zb.writeS8(0); // coarseTuning
        zb.writePad(1);
        zb.writeU8(0); // output
        zb.writePad(5);
        zb.writeU32(static_cast<uint32_t>(ez.groupIndex), kBigEndian);
        zb.writeU32(static_cast<uint32_t>(ez.sampleIndex), kBigEndian);

        writeExsBlock(fileOut, kExsBlockTypeZone, zi, smp.wavFile.getFileNameWithoutExtension(), zb, kBigEndian);
    }

    // 3. Group Blocks (type 0x02)
    for (const auto& g : groups)
    {
        BinaryWriter gb;
        gb.writeS8(0);    // volume
        gb.writeS8(0);    // pan
        gb.writeU8(0);    // polyphony (0 = Max)
        gb.writeU8(0);    // options
        gb.writeU8(0);    // exclusive
        gb.writeU8(0);    // minVelocity
        gb.writeU8(127);  // maxVelocity
        gb.writeU8(0);    // sampleSelectRandomOffset
        gb.writePad(8);
        gb.writeU16(0, kBigEndian); // releaseTriggerTime
        gb.writePad(14);
        gb.writeU8(128);  // velocityRangeXFade (0 + 128)
        gb.writeU8(0);    // velocityRangeXFadeType
        gb.writeU8(0);    // keyRangeXFadeType
        gb.writeU8(128);  // keyRangeXFade (0 + 128)
        gb.writePad(2);
        gb.writeU8(80);   // enableByTempoLow
        gb.writeU8(140);  // enableByTempoHigh
        gb.writePad(1);
        gb.writeU8(0);    // cutoffOffset
        gb.writePad(1);
        gb.writeU8(0);    // resoOffset
        gb.writePad(12);
        gb.writeU32(0, kBigEndian); // env1AttackOffset
        gb.writeU32(0, kBigEndian); // env1DecayOffset
        gb.writeU32(0, kBigEndian); // env1SustainOffset
        gb.writeU32(0, kBigEndian); // env1ReleaseOffset
        gb.writePad(1);
        gb.writeU8(g.isRelease ? 1 : 0); // releaseTrigger
        gb.writeU8(0);                   // output
        gb.writeU8(0);                   // enableByNoteValue
        gb.writePad(4);
        gb.writeU32(static_cast<uint32_t>(g.prevRrGroup), kBigEndian);
        gb.writeU8(g.isRoundRobin ? 2 : 0); // enableByType (2 = Round Robin)
        gb.writeU8(0);                      // enableByControlValue
        gb.writeU8(0);                      // enableByControlLow
        gb.writeU8(127);                    // enableByControlHigh
        gb.writeU8(0);                      // startNote
        gb.writeU8(127);                    // endNote
        gb.writeU8(0);                      // enableByMidiChannel
        gb.writeU8(0);                      // enableByArticulationValue

        writeExsBlock(fileOut, kExsBlockTypeGroup, static_cast<uint32_t>(g.exsGroupIndex), g.name, gb, kBigEndian);
    }

    // 4. Sample Blocks (type 0x03)
    const juce::String samplesFolderPath = samplesDir.getFullPathName().replaceCharacter('\\', '/');
    for (const auto& smp : exportedSamples)
    {
        BinaryWriter sb;
        sb.writeU32(smp.waveDataStart, kBigEndian);
        sb.writeU32(smp.frames, kBigEndian);
        sb.writeU32(smp.sampleRate, kBigEndian);
        sb.writeU32(smp.bitDepth, kBigEndian);
        sb.writeU32(smp.channels, kBigEndian);
        sb.writeU32(smp.channels, kBigEndian);
        sb.writePad(4);
        sb.writeFourCC(kBigEndian ? "WAVE" : "EVAW");
        sb.writeU32(smp.fileSize, kBigEndian);
        sb.writeU32(0, kBigEndian); // isCompressed = false
        sb.writePad(40);
        sb.writeFixedAscii(samplesFolderPath, 256);
        sb.writeFixedAscii(smp.wavFile.getFileName(), 256);

        writeExsBlock(fileOut, kExsBlockTypeSample, static_cast<uint32_t>(smp.sampleIndex),
                      smp.wavFile.getFileName(), sb, kBigEndian);
    }

    // 5. Parameters Block (type 0x04)
    {
        std::map<int, int> params;
        params[kParamMasterVolume]    = 0;
        params[kParamPolyphonyVoices] = 64;
        params[kParamPitchBendUp]     = 2;
        params[kParamPitchBendDown]   = -2;
        params[kParamFilterCutoff]    = 1000;
        params[kParamFilterDrive]     = 100;
        params[kParamEnv1Type]        = 2; // ADSR
        params[kParamEnv1AtkHiVel]    = msToExsTimeParam(state.globalAttackMs);
        params[kParamEnv1AtkLoVel]    = msToExsTimeParam(state.globalAttackMs);
        params[kParamEnv1Decay]       = msToExsTimeParam(state.globalDecayMs);
        params[kParamEnv1Sustain]     = juce::jlimit(0, 127, juce::roundToInt(state.globalSustainLevel * 127.0f));
        params[kParamEnv1Release]     = msToExsTimeParam(state.globalReleaseMs);
        params[kParamEnv1VelSens]     = juce::jlimit(-60, 0, -juce::roundToInt(state.velocitySensitivity * 60.0f));

        BinaryWriter oldIds;
        BinaryWriter oldVals;
        int writtenOld = 0;
        for (const auto& [k, v] : params)
        {
            if (k <= 0xFF && writtenOld < kParamCountOld)
            {
                oldIds.writeU8(static_cast<uint8_t>(k));
                oldVals.writeU16(static_cast<uint16_t>(static_cast<int16_t>(v)), kBigEndian);
                ++writtenOld;
            }
        }
        for (int i = writtenOld; i < kParamCountOld; ++i)
        {
            oldIds.writeU8(0);
            oldVals.writeU16(0, kBigEndian);
        }

        BinaryWriter newPairs;
        int writtenNew = 0;
        for (const auto& [k, v] : params)
        {
            if (k > 0xFF && writtenNew < kParamCountNew)
            {
                newPairs.writeU16(static_cast<uint16_t>(k), kBigEndian);
                newPairs.writeU16(static_cast<uint16_t>(static_cast<int16_t>(v)), kBigEndian);
                ++writtenNew;
            }
        }
        for (int i = writtenNew; i < kParamCountNew; ++i)
        {
            newPairs.writeU16(0, kBigEndian);
            newPairs.writeU16(0, kBigEndian);
        }

        BinaryWriter pb;
        pb.writeU32(static_cast<uint32_t>(kParamCountOld), kBigEndian);
        pb.append(oldIds);
        pb.append(oldVals);
        pb.writeU32(static_cast<uint32_t>(kParamCountNew), kBigEndian);
        pb.append(newPairs);

        writeExsBlock(fileOut, kExsBlockTypeParams, 0, presetName, pb, kBigEndian);
    }

    exsFile.deleteFile();
    if (!exsFile.replaceWithData(fileOut.bytes.data(), fileOut.bytes.size()))
    {
        outError = "Failed to write EXS24 file: " + exsFile.getFullPathName();
        return false;
    }

    return true;
}

} // namespace openwav
