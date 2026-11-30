#pragma once

#if __has_include(<JuceHeader.h>)
 #include <JuceHeader.h>
#else
 #include <juce_core/juce_core.h>
 #include <juce_audio_basics/juce_audio_basics.h>
#endif

#include <array>
#include <vector>
#include <memory>
#include <atomic>
#include <cstdint>

namespace openwav
{

struct WaveScriptParamSpec
{
    juce::String id;          // "p1" .. "p4"
    juce::String name;        // e.g. "Drive"
    float minValue { 0.0f };
    float maxValue { 1.0f };
    float defaultValue { 0.5f };
    juce::String suffix;      // e.g. " dB", " Hz", "%"
};

struct WaveScriptCompileResult
{
    bool ok { false };
    int errorLine { 0 };
    int errorColumn { 0 };
    juce::String errorMessage;
    int instructionCount { 0 };
};

enum class WaveOp : uint8_t
{
    LoadConst = 0,
    CopyReg,
    Neg,
    Not,
    Add,
    Sub,
    Mul,
    Div,
    Mod,
    Eq,
    Neq,
    Lt,
    Lte,
    Gt,
    Gte,
    JumpIfZero,
    Jump,
    CallBuiltin0,
    CallBuiltin1,
    CallBuiltin2,
    CallBuiltin3,
    CallBuiltin4
};

enum class WaveBuiltin : uint8_t
{
    // 0-arg
    Rand = 0,
    // 1-arg
    Sin, Cos, Tan, Tanh, Atan, Abs, Sqrt, Exp, Log, Log10,
    Floor, Ceil, Round, Fract, Sign, Db2Gain, Gain2Db, Mtof, SoftClip,
    // 2-arg
    Pow, Min, Max, Atan2,
    DelayRead, DelayWrite, Phasor, LfoSin, LfoTri, DcBlock,
    // 3-arg
    Clamp, Mix, Wrap, OnePole,
    // 4-arg
    SvfLp, SvfHp, SvfBp, SvfNotch, SvfAp, SvfPeak, AllpassDelay, EnvFollow
};

struct WaveInstruction
{
    WaveOp op { WaveOp::LoadConst };
    WaveBuiltin builtin { WaveBuiltin::Rand };
    uint16_t dst { 0 };
    uint16_t a { 0 };
    uint16_t b { 0 };
    uint16_t c { 0 };
    uint16_t d { 0 };
    int32_t jumpTarget { 0 };
    double imm { 0.0 };
};

struct WaveScriptProgram
{
    static constexpr uint16_t RegInL         = 0;
    static constexpr uint16_t RegInR         = 1;
    static constexpr uint16_t RegOutL        = 2;
    static constexpr uint16_t RegOutR        = 3;
    static constexpr uint16_t RegSampleRate  = 4;
    static constexpr uint16_t RegTime        = 5;
    static constexpr uint16_t RegSampleIndex = 6;
    static constexpr uint16_t RegBlockSize   = 7;
    static constexpr uint16_t RegPi          = 8;
    static constexpr uint16_t RegTwoPi       = 9;
    static constexpr uint16_t RegP1          = 10;
    static constexpr uint16_t RegP2          = 11;
    static constexpr uint16_t RegP3          = 12;
    static constexpr uint16_t RegP4          = 13;
    static constexpr uint16_t RegMix         = 14;
    static constexpr uint16_t FirstUserReg   = 16;
    static constexpr uint16_t MaxRegisters   = 1024;

    juce::String scriptName { "Custom WaveScript" };
    juce::String sourceCode;
    std::array<WaveScriptParamSpec, 4> paramSpecs;

    std::vector<WaveInstruction> initCode;
    std::vector<WaveInstruction> blockCode;
    std::vector<WaveInstruction> sampleCode;
    uint16_t totalRegistersUsed { FirstUserReg };
};

// Pre-allocated real-time execution state (zero heap allocations during audio processing)
class WaveScriptRuntimeState
{
public:
    static constexpr int NumDelaySlots = 8;
    static constexpr int NumFilterSlots = 16;
    static constexpr int NumOscSlots = 16;
    static constexpr int NumEnvSlots = 8;

    void prepare(double sampleRate, int maxDelaySeconds = 2);
    void reset();

    void executeSection(const std::vector<WaveInstruction>& code);

    double readDelayHermite(int slot, double delaySamples) const;
    void writeDelay(int slot, double sample);
    double runAllpassDelay(int slot, double x, double delaySamples, double g);
    void advanceDelayWriteHeads();

    double runOnePole(int slot, double x, double cutoffHz);
    double runDcBlock(int slot, double x);
    double runSvf(int slot, double x, double cutoffHz, double q, int mode); // 0=LP, 1=HP, 2=BP, 3=Notch, 4=AP, 5=Peak
    double runOsc(int slot, double freqHz, int mode); // 0=Phasor, 1=Sin, 2=Tri
    double runEnvFollow(int slot, double x, double attackMs, double releaseMs);
    double nextRandomBipolar();

    std::array<double, WaveScriptProgram::MaxRegisters> regs {};
    double currentSr { 44100.0 };
    uint64_t sampleCounter { 0 };
    bool initExecuted { false };

private:
    struct DelayLine
    {
        std::vector<float> buffer;
        int mask { 0 };
        int writePos { 0 };
    };
    struct SvfState
    {
        double ic1eq { 0.0 };
        double ic2eq { 0.0 };
    };
    struct OnePoleState
    {
        double z1 { 0.0 };
    };
    struct DcBlockState
    {
        double x1 { 0.0 };
        double y1 { 0.0 };
    };

    std::array<DelayLine, NumDelaySlots> delays;
    std::array<SvfState, NumFilterSlots> svfs {};
    std::array<OnePoleState, NumFilterSlots> onePoles {};
    std::array<DcBlockState, NumFilterSlots> dcBlocks {};
    std::array<double, NumOscSlots> oscPhases {};
    std::array<double, NumEnvSlots> envStates {};
    uint32_t rngState { 0x12345678u };
};

class WaveScriptCompiler
{
public:
    static std::shared_ptr<const WaveScriptProgram> compile(
        const juce::String& sourceCode,
        WaveScriptCompileResult& outResult);

    struct FactoryPreset
    {
        juce::String category;
        juce::String name;
        juce::String code;
    };

    static const std::vector<FactoryPreset>& getFactoryPresets();
    static juce::String getLanguageQuickReference();

    // Convenience helper to process an AudioBuffer offline (e.g. from Sample Editor or preview)
    static bool processBufferOffline(
        const juce::String& sourceCode,
        juce::AudioBuffer<float>& buffer,
        double sampleRate,
        const std::array<float, 4>& paramValues,
        float wetMix,
        WaveScriptCompileResult& outResult);
};

} // namespace openwav
