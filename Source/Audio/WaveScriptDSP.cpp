#include "WaveScriptDSP.h"
#include <cmath>
#include <algorithm>
#include <map>

namespace openwav
{

// ─────────────────────────────────────────────────────────────────────────────
//  WaveScriptRuntimeState Implementation (100% Lock-Free & Allocation-Free in process)
// ─────────────────────────────────────────────────────────────────────────────

void WaveScriptRuntimeState::prepare(double sampleRate, int maxDelaySeconds)
{
    currentSr = (sampleRate > 1000.0) ? sampleRate : 44100.0;
    const int neededSamples = std::max(4096, static_cast<int>(std::ceil(currentSr * std::max(1, maxDelaySeconds))) + 8);
    int pow2 = 4096;
    while (pow2 < neededSamples && pow2 < (1 << 20))
        pow2 <<= 1;

    for (auto& dl : delays)
    {
        dl.buffer.assign(static_cast<size_t>(pow2), 0.0f);
        dl.mask = pow2 - 1;
        dl.writePos = 0;
    }

    reset();
}

void WaveScriptRuntimeState::reset()
{
    for (size_t i = WaveScriptProgram::FirstUserReg; i < regs.size(); ++i)
        regs[i] = 0.0;

    for (auto& dl : delays)
    {
        std::fill(dl.buffer.begin(), dl.buffer.end(), 0.0f);
        dl.writePos = 0;
    }
    svfs.fill({});
    onePoles.fill({});
    dcBlocks.fill({});
    oscPhases.fill(0.0);
    envStates.fill(0.0);
    sampleCounter = 0;
    initExecuted = false;
    rngState = 0x9E3779B9u;
}

double WaveScriptRuntimeState::nextRandomBipolar()
{
    uint32_t x = rngState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState = x;
    return (static_cast<double>(x) / 2147483648.0) - 1.0;
}

double WaveScriptRuntimeState::readDelayHermite(int slot, double delaySamples) const
{
    const int idx = std::clamp(slot, 0, NumDelaySlots - 1);
    const auto& dl = delays[static_cast<size_t>(idx)];
    if (dl.buffer.empty() || dl.mask <= 0)
        return 0.0;

    const double maxD = static_cast<double>(dl.mask - 4);
    const double clampedD = std::clamp(delaySamples, 0.0, maxD);
    const double readPos = static_cast<double>(dl.writePos) - clampedD;
    const int iPos = static_cast<int>(std::floor(readPos));
    const double frac = readPos - static_cast<double>(iPos);

    const double ym1 = dl.buffer[static_cast<size_t>((iPos - 1) & dl.mask)];
    const double y0  = dl.buffer[static_cast<size_t>((iPos)     & dl.mask)];
    const double y1  = dl.buffer[static_cast<size_t>((iPos + 1) & dl.mask)];
    const double y2  = dl.buffer[static_cast<size_t>((iPos + 2) & dl.mask)];

    const double c0 = y0;
    const double c1 = 0.5 * (y1 - ym1);
    const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
    const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
    return ((c3 * frac + c2) * frac + c1) * frac + c0;
}

void WaveScriptRuntimeState::writeDelay(int slot, double sample)
{
    const int idx = std::clamp(slot, 0, NumDelaySlots - 1);
    auto& dl = delays[static_cast<size_t>(idx)];
    if (dl.buffer.empty())
        return;

    const double safeVal = std::isfinite(sample) ? std::clamp(sample, -8.0, 8.0) : 0.0;
    dl.buffer[static_cast<size_t>(dl.writePos & dl.mask)] = static_cast<float>(safeVal);
}

void WaveScriptRuntimeState::advanceDelayWriteHeads()
{
    for (auto& dl : delays)
    {
        if (dl.mask > 0)
            dl.writePos = (dl.writePos + 1) & dl.mask;
    }
}

double WaveScriptRuntimeState::runOnePole(int slot, double x, double cutoffHz)
{
    const int idx = std::clamp(slot, 0, NumFilterSlots - 1);
    const double fc = std::clamp(cutoffHz, 10.0, currentSr * 0.49);
    const double g = 1.0 - std::exp(-2.0 * juce::MathConstants<double>::pi * fc / currentSr);
    auto& st = onePoles[static_cast<size_t>(idx)];
    st.z1 += g * (x - st.z1);
    if (!std::isfinite(st.z1)) st.z1 = 0.0;
    return st.z1;
}

double WaveScriptRuntimeState::runDcBlock(int slot, double x)
{
    const int idx = std::clamp(slot, 0, NumFilterSlots - 1);
    auto& st = dcBlocks[static_cast<size_t>(idx)];
    const double R = 1.0 - (2.0 * juce::MathConstants<double>::pi * 15.0 / currentSr);
    const double y = x - st.x1 + R * st.y1;
    st.x1 = x;
    st.y1 = std::isfinite(y) ? y : 0.0;
    return st.y1;
}

double WaveScriptRuntimeState::runSvf(int slot, double x, double cutoffHz, double q, int mode)
{
    // Cytomic / Andrew Simper linear trapezoidal integrated SVF (unconditionally stable)
    const int idx = std::clamp(slot, 0, NumFilterSlots - 1);
    auto& st = svfs[static_cast<size_t>(idx)];
    const double fc = std::clamp(cutoffHz, 15.0, currentSr * 0.485);
    const double resQ = std::clamp(q, 0.25, 24.0);

    const double g = std::tan(juce::MathConstants<double>::pi * fc / currentSr);
    const double k = 1.0 / resQ;
    const double a1 = 1.0 / (1.0 + g * (g + k));
    const double a2 = g * a1;
    const double a3 = g * a2;

    const double v3 = x - st.ic2eq;
    const double v1 = a1 * st.ic1eq + a2 * v3;
    const double v2 = st.ic2eq + a2 * st.ic1eq + a3 * v3;
    st.ic1eq = 2.0 * v1 - st.ic1eq;
    st.ic2eq = 2.0 * v2 - st.ic2eq;

    if (!std::isfinite(st.ic1eq) || !std::isfinite(st.ic2eq))
    {
        st.ic1eq = 0.0;
        st.ic2eq = 0.0;
        return 0.0;
    }

    switch (mode)
    {
        case 0: return v2;                   // Lowpass
        case 1: return x - k * v1 - v2;      // Highpass
        case 2: return v1;                   // Bandpass
        default: return x - k * v1;          // Notch
    }
}

double WaveScriptRuntimeState::runOsc(int slot, double freqHz, int mode)
{
    const int idx = std::clamp(slot, 0, NumOscSlots - 1);
    double& ph = oscPhases[static_cast<size_t>(idx)];
    const double inc = std::clamp(freqHz, -currentSr * 0.49, currentSr * 0.49) / currentSr;
    const double cur = ph;
    ph += inc;
    ph -= std::floor(ph);

    if (mode == 0) // Phasor 0..1
        return cur;
    if (mode == 1) // Sine -1..+1
        return std::sin(cur * juce::MathConstants<double>::twoPi);
    // Triangle -1..+1
    return 1.0 - 4.0 * std::abs(cur - 0.5);
}

double WaveScriptRuntimeState::runEnvFollow(int slot, double x, double attackMs, double releaseMs)
{
    const int idx = std::clamp(slot, 0, NumEnvSlots - 1);
    double& env = envStates[static_cast<size_t>(idx)];
    const double absX = std::abs(x);
    const double atkSamples = std::max(1.0, (std::max(0.05, attackMs) * 0.001) * currentSr);
    const double relSamples = std::max(1.0, (std::max(0.5, releaseMs) * 0.001) * currentSr);
    const double coeff = (absX > env) ? std::exp(-1.0 / atkSamples) : std::exp(-1.0 / relSamples);
    env = coeff * env + (1.0 - coeff) * absX;
    if (!std::isfinite(env)) env = 0.0;
    return env;
}

void WaveScriptRuntimeState::executeSection(const std::vector<WaveInstruction>& code)
{
    const int n = static_cast<int>(code.size());
    int pc = 0;
    int safetySteps = 0;
    const int maxSteps = n + 64;

    while (pc >= 0 && pc < n && safetySteps++ < maxSteps)
    {
        const auto& ins = code[static_cast<size_t>(pc)];
        switch (ins.op)
        {
            case WaveOp::LoadConst:
                regs[ins.dst] = ins.imm;
                ++pc;
                break;
            case WaveOp::CopyReg:
                regs[ins.dst] = regs[ins.a];
                ++pc;
                break;
            case WaveOp::Neg:
                regs[ins.dst] = -regs[ins.a];
                ++pc;
                break;
            case WaveOp::Not:
                regs[ins.dst] = (std::abs(regs[ins.a]) < 1e-12) ? 1.0 : 0.0;
                ++pc;
                break;
            case WaveOp::Add:
                regs[ins.dst] = regs[ins.a] + regs[ins.b];
                ++pc;
                break;
            case WaveOp::Sub:
                regs[ins.dst] = regs[ins.a] - regs[ins.b];
                ++pc;
                break;
            case WaveOp::Mul:
                regs[ins.dst] = regs[ins.a] * regs[ins.b];
                ++pc;
                break;
            case WaveOp::Div:
            {
                const double denom = regs[ins.b];
                regs[ins.dst] = (std::abs(denom) > 1e-15) ? (regs[ins.a] / denom) : 0.0;
                ++pc;
                break;
            }
            case WaveOp::Mod:
            {
                const double denom = regs[ins.b];
                regs[ins.dst] = (std::abs(denom) > 1e-15) ? std::fmod(regs[ins.a], denom) : 0.0;
                ++pc;
                break;
            }
            case WaveOp::Eq:  regs[ins.dst] = (std::abs(regs[ins.a] - regs[ins.b]) < 1e-9) ? 1.0 : 0.0; ++pc; break;
            case WaveOp::Neq: regs[ins.dst] = (std::abs(regs[ins.a] - regs[ins.b]) >= 1e-9) ? 1.0 : 0.0; ++pc; break;
            case WaveOp::Lt:  regs[ins.dst] = (regs[ins.a] <  regs[ins.b]) ? 1.0 : 0.0; ++pc; break;
            case WaveOp::Lte: regs[ins.dst] = (regs[ins.a] <= regs[ins.b]) ? 1.0 : 0.0; ++pc; break;
            case WaveOp::Gt:  regs[ins.dst] = (regs[ins.a] >  regs[ins.b]) ? 1.0 : 0.0; ++pc; break;
            case WaveOp::Gte: regs[ins.dst] = (regs[ins.a] >= regs[ins.b]) ? 1.0 : 0.0; ++pc; break;

            case WaveOp::JumpIfZero:
                if (std::abs(regs[ins.a]) < 1e-12)
                    pc = std::max(pc + 1, static_cast<int>(ins.jumpTarget));
                else
                    ++pc;
                break;

            case WaveOp::Jump:
                pc = std::max(pc + 1, static_cast<int>(ins.jumpTarget));
                break;

            case WaveOp::CallBuiltin0:
                regs[ins.dst] = nextRandomBipolar();
                ++pc;
                break;

            case WaveOp::CallBuiltin1:
            {
                const double x = regs[ins.a];
                double r = 0.0;
                switch (ins.builtin)
                {
                    case WaveBuiltin::Sin:      r = std::sin(x); break;
                    case WaveBuiltin::Cos:      r = std::cos(x); break;
                    case WaveBuiltin::Tan:      r = std::tan(std::clamp(x, -1.55, 1.55)); break;
                    case WaveBuiltin::Tanh:     r = std::tanh(x); break;
                    case WaveBuiltin::Atan:     r = std::atan(x); break;
                    case WaveBuiltin::Abs:      r = std::abs(x); break;
                    case WaveBuiltin::Sqrt:     r = std::sqrt(std::max(0.0, x)); break;
                    case WaveBuiltin::Exp:      r = std::exp(std::clamp(x, -40.0, 40.0)); break;
                    case WaveBuiltin::Log:      r = std::log(std::max(1e-15, x)); break;
                    case WaveBuiltin::Log10:    r = std::log10(std::max(1e-15, x)); break;
                    case WaveBuiltin::Floor:    r = std::floor(x); break;
                    case WaveBuiltin::Ceil:     r = std::ceil(x); break;
                    case WaveBuiltin::Round:    r = std::round(x); break;
                    case WaveBuiltin::Fract:    r = x - std::floor(x); break;
                    case WaveBuiltin::Sign:     r = (x > 0.0) ? 1.0 : ((x < 0.0) ? -1.0 : 0.0); break;
                    case WaveBuiltin::Db2Gain:  r = std::pow(10.0, std::clamp(x, -120.0, 48.0) / 20.0); break;
                    case WaveBuiltin::Gain2Db:  r = 20.0 * std::log10(std::max(1e-6, std::abs(x))); break;
                    case WaveBuiltin::Mtof:     r = 440.0 * std::pow(2.0, (std::clamp(x, 0.0, 135.0) - 69.0) / 12.0); break;
                    case WaveBuiltin::SoftClip: r = x / (1.0 + std::abs(x)); break;
                    default: break;
                }
                regs[ins.dst] = r;
                ++pc;
                break;
            }

            case WaveOp::CallBuiltin2:
            {
                const double x = regs[ins.a];
                const double y = regs[ins.b];
                double r = 0.0;
                switch (ins.builtin)
                {
                    case WaveBuiltin::Pow:        r = std::pow(std::max(0.0, x), std::clamp(y, -32.0, 32.0)); break;
                    case WaveBuiltin::Min:        r = std::min(x, y); break;
                    case WaveBuiltin::Max:        r = std::max(x, y); break;
                    case WaveBuiltin::Atan2:      r = std::atan2(x, y); break;
                    case WaveBuiltin::DelayRead:  r = readDelayHermite(static_cast<int>(std::round(x)), y); break;
                    case WaveBuiltin::DelayWrite: writeDelay(static_cast<int>(std::round(x)), y); r = y; break;
                    case WaveBuiltin::Phasor:     r = runOsc(static_cast<int>(std::round(x)), y, 0); break;
                    case WaveBuiltin::LfoSin:     r = runOsc(static_cast<int>(std::round(x)), y, 1); break;
                    case WaveBuiltin::LfoTri:     r = runOsc(static_cast<int>(std::round(x)), y, 2); break;
                    case WaveBuiltin::DcBlock:    r = runDcBlock(static_cast<int>(std::round(x)), y); break;
                    default: break;
                }
                regs[ins.dst] = r;
                ++pc;
                break;
            }

            case WaveOp::CallBuiltin3:
            {
                const double a = regs[ins.a];
                const double b = regs[ins.b];
                const double c = regs[ins.c];
                double r = 0.0;
                switch (ins.builtin)
                {
                    case WaveBuiltin::Clamp:
                    {
                        const double lo = std::min(b, c);
                        const double hi = std::max(b, c);
                        r = std::clamp(a, lo, hi);
                        break;
                    }
                    case WaveBuiltin::Mix:
                        r = a + (b - a) * std::clamp(c, 0.0, 1.0);
                        break;
                    case WaveBuiltin::Wrap:
                    {
                        const double lo = std::min(b, c);
                        const double span = std::max(1e-9, std::max(b, c) - lo);
                        r = lo + std::fmod(std::fmod(a - lo, span) + span, span);
                        break;
                    }
                    case WaveBuiltin::OnePole:
                        r = runOnePole(static_cast<int>(std::round(a)), b, c);
                        break;
                    default:
                        break;
                }
                regs[ins.dst] = r;
                ++pc;
                break;
            }

            case WaveOp::CallBuiltin4:
            {
                const int slot = static_cast<int>(std::round(regs[ins.a]));
                const double x = regs[ins.b];
                const double p1 = regs[ins.c];
                const double p2 = regs[ins.d];
                double r = 0.0;
                switch (ins.builtin)
                {
                    case WaveBuiltin::SvfLp:     r = runSvf(slot, x, p1, p2, 0); break;
                    case WaveBuiltin::SvfHp:     r = runSvf(slot, x, p1, p2, 1); break;
                    case WaveBuiltin::SvfBp:     r = runSvf(slot, x, p1, p2, 2); break;
                    case WaveBuiltin::SvfNotch:  r = runSvf(slot, x, p1, p2, 3); break;
                    case WaveBuiltin::EnvFollow: r = runEnvFollow(slot, x, p1, p2); break;
                    default: break;
                }
                regs[ins.dst] = r;
                ++pc;
                break;
            }
        }
    }
}

// ─────────────────────────────────────────────────────────────────────────────
//  WaveScript Recursive-Descent Compiler -> Flat Register Bytecode
// ─────────────────────────────────────────────────────────────────────────────

namespace
{

enum class TokKind
{
    End, Number, Ident, Section,
    LParen, RParen, LBrace, RBrace, Comma, Semi, Question, Colon,
    Assign, PlusEq, MinusEq, StarEq, SlashEq,
    Plus, Minus, Star, Slash, Percent,
    Eq, Neq, Lt, Lte, Gt, Gte, And, Or, Bang,
    KwIf, KwElse
};

struct Token
{
    TokKind kind { TokKind::End };
    juce::String text;
    double numVal { 0.0 };
    int line { 1 };
    int col { 1 };
};

class Lexer
{
public:
    explicit Lexer(const juce::String& src, WaveScriptProgram& progToPopulateMeta)
        : source(src), prog(progToPopulateMeta)
    {
        parseHeaderCommentsAndTokenize();
    }

    const std::vector<Token>& getTokens() const { return tokens; }
    bool hasError() const { return errLine > 0; }
    int errorLine() const { return errLine; }
    int errorCol() const { return errCol; }
    const juce::String& errorMsg() const { return errMsg; }

private:
    void parseDirectiveLine(const juce::String& commentText)
    {
        auto t = commentText.trim();
        if (!t.startsWithChar('@'))
            return;

        if (t.startsWithIgnoreCase("@name "))
        {
            auto nm = t.substring(6).trim().unquoted();
            if (nm.isNotEmpty())
                prog.scriptName = nm;
            return;
        }

        if (t.startsWithIgnoreCase("@param "))
        {
            juce::StringArray parts;
            parts.addTokens(t.substring(7).trim(), true);
            parts.removeEmptyStrings();
            if (parts.size() >= 2)
            {
                const juce::String pid = parts[0].trim().toLowerCase();
                int idx = -1;
                if (pid == "p1") idx = 0;
                else if (pid == "p2") idx = 1;
                else if (pid == "p3") idx = 2;
                else if (pid == "p4") idx = 3;

                if (idx >= 0)
                {
                    auto& spec = prog.paramSpecs[static_cast<size_t>(idx)];
                    spec.name = parts[1].unquoted();
                    if (parts.size() >= 4)
                    {
                        spec.minValue = parts[2].getFloatValue();
                        spec.maxValue = parts[3].getFloatValue();
                        if (spec.maxValue <= spec.minValue)
                            spec.maxValue = spec.minValue + 1.0f;
                    }
                    if (parts.size() >= 5)
                        spec.defaultValue = juce::jlimit(spec.minValue, spec.maxValue, parts[4].getFloatValue());
                    else
                        spec.defaultValue = 0.5f * (spec.minValue + spec.maxValue);
                    if (parts.size() >= 6)
                        spec.suffix = parts[5].unquoted();
                }
            }
        }
    }

    void parseHeaderCommentsAndTokenize()
    {
        const int len = source.length();
        int i = 0;
        int line = 1;
        int col = 1;

        auto advance = [&](int count = 1) {
            for (int k = 0; k < count && i < len; ++k)
            {
                if (source[i] == '\n') { ++line; col = 1; }
                else { ++col; }
                ++i;
            }
        };

        while (i < len)
        {
            const juce::juce_wchar ch = source[i];
            if (juce::CharacterFunctions::isWhitespace(ch))
            {
                advance();
                continue;
            }

            // Line comment (may contain @name / @param directive!)
            if (ch == '/' && i + 1 < len && source[i + 1] == '/')
            {
                advance(2);
                const int startIdx = i;
                while (i < len && source[i] != '\n')
                    advance();
                parseDirectiveLine(source.substring(startIdx, i));
                continue;
            }

            // Block comment
            if (ch == '/' && i + 1 < len && source[i + 1] == '*')
            {
                const int startL = line, startC = col;
                advance(2);
                bool closed = false;
                while (i < len)
                {
                    if (source[i] == '*' && i + 1 < len && source[i + 1] == '/')
                    {
                        advance(2);
                        closed = true;
                        break;
                    }
                    advance();
                }
                if (!closed)
                {
                    errLine = startL; errCol = startC;
                    errMsg = "Unterminated /* ... */ block comment.";
                    return;
                }
                continue;
            }

            const int tokLine = line;
            const int tokCol = col;

            // Section marker: @init, @block, @sample
            if (ch == '@')
            {
                advance();
                const int s0 = i;
                while (i < len && (juce::CharacterFunctions::isLetterOrDigit(source[i]) || source[i] == '_'))
                    advance();
                const juce::String sec = source.substring(s0, i).toLowerCase();
                if (sec == "init" || sec == "block" || sec == "sample")
                {
                    tokens.push_back({ TokKind::Section, sec, 0.0, tokLine, tokCol });
                    continue;
                }
                errLine = tokLine; errCol = tokCol;
                errMsg = "Unknown section '@" + sec + "' (expected @init, @block, or @sample; put // before @name/@param directives).";
                return;
            }

            // Number literal
            if (juce::CharacterFunctions::isDigit(ch) || (ch == '.' && i + 1 < len && juce::CharacterFunctions::isDigit(source[i + 1])))
            {
                const int s0 = i;
                bool seenDot = false;
                while (i < len && (juce::CharacterFunctions::isDigit(source[i]) || (!seenDot && source[i] == '.')))
                {
                    if (source[i] == '.') seenDot = true;
                    advance();
                }
                if (i < len && (source[i] == 'e' || source[i] == 'E'))
                {
                    advance();
                    if (i < len && (source[i] == '+' || source[i] == '-'))
                        advance();
                    while (i < len && juce::CharacterFunctions::isDigit(source[i]))
                        advance();
                }
                const juce::String numStr = source.substring(s0, i);
                tokens.push_back({ TokKind::Number, numStr, numStr.getDoubleValue(), tokLine, tokCol });
                continue;
            }

            // Identifier / Keyword
            if (juce::CharacterFunctions::isLetter(ch) || ch == '_')
            {
                const int s0 = i;
                while (i < len && (juce::CharacterFunctions::isLetterOrDigit(source[i]) || source[i] == '_'))
                    advance();
                const juce::String id = source.substring(s0, i);
                if (id == "if")
                    tokens.push_back({ TokKind::KwIf, id, 0.0, tokLine, tokCol });
                else if (id == "else")
                    tokens.push_back({ TokKind::KwElse, id, 0.0, tokLine, tokCol });
                else
                    tokens.push_back({ TokKind::Ident, id, 0.0, tokLine, tokCol });
                continue;
            }

            // Two-character operators
            const juce::juce_wchar next = (i + 1 < len) ? source[i + 1] : 0;
            if (ch == '+' && next == '=') { advance(2); tokens.push_back({ TokKind::PlusEq, "+=", 0.0, tokLine, tokCol }); continue; }
            if (ch == '-' && next == '=') { advance(2); tokens.push_back({ TokKind::MinusEq, "-=", 0.0, tokLine, tokCol }); continue; }
            if (ch == '*' && next == '=') { advance(2); tokens.push_back({ TokKind::StarEq, "*=", 0.0, tokLine, tokCol }); continue; }
            if (ch == '/' && next == '=') { advance(2); tokens.push_back({ TokKind::SlashEq, "/=", 0.0, tokLine, tokCol }); continue; }
            if (ch == '=' && next == '=') { advance(2); tokens.push_back({ TokKind::Eq, "==", 0.0, tokLine, tokCol }); continue; }
            if (ch == '!' && next == '=') { advance(2); tokens.push_back({ TokKind::Neq, "!=", 0.0, tokLine, tokCol }); continue; }
            if (ch == '<' && next == '=') { advance(2); tokens.push_back({ TokKind::Lte, "<=", 0.0, tokLine, tokCol }); continue; }
            if (ch == '>' && next == '=') { advance(2); tokens.push_back({ TokKind::Gte, ">=", 0.0, tokLine, tokCol }); continue; }
            if (ch == '&' && next == '&') { advance(2); tokens.push_back({ TokKind::And, "&&", 0.0, tokLine, tokCol }); continue; }
            if (ch == '|' && next == '|') { advance(2); tokens.push_back({ TokKind::Or, "||", 0.0, tokLine, tokCol }); continue; }

            // Single-character operators
            advance();
            switch (ch)
            {
                case '(': tokens.push_back({ TokKind::LParen, "(", 0.0, tokLine, tokCol }); break;
                case ')': tokens.push_back({ TokKind::RParen, ")", 0.0, tokLine, tokCol }); break;
                case '{': tokens.push_back({ TokKind::LBrace, "{", 0.0, tokLine, tokCol }); break;
                case '}': tokens.push_back({ TokKind::RBrace, "}", 0.0, tokLine, tokCol }); break;
                case ',': tokens.push_back({ TokKind::Comma, ",", 0.0, tokLine, tokCol }); break;
                case ';': tokens.push_back({ TokKind::Semi, ";", 0.0, tokLine, tokCol }); break;
                case '?': tokens.push_back({ TokKind::Question, "?", 0.0, tokLine, tokCol }); break;
                case ':': tokens.push_back({ TokKind::Colon, ":", 0.0, tokLine, tokCol }); break;
                case '=': tokens.push_back({ TokKind::Assign, "=", 0.0, tokLine, tokCol }); break;
                case '+': tokens.push_back({ TokKind::Plus, "+", 0.0, tokLine, tokCol }); break;
                case '-': tokens.push_back({ TokKind::Minus, "-", 0.0, tokLine, tokCol }); break;
                case '*': tokens.push_back({ TokKind::Star, "*", 0.0, tokLine, tokCol }); break;
                case '/': tokens.push_back({ TokKind::Slash, "/", 0.0, tokLine, tokCol }); break;
                case '%': tokens.push_back({ TokKind::Percent, "%", 0.0, tokLine, tokCol }); break;
                case '<': tokens.push_back({ TokKind::Lt, "<", 0.0, tokLine, tokCol }); break;
                case '>': tokens.push_back({ TokKind::Gt, ">", 0.0, tokLine, tokCol }); break;
                case '!': tokens.push_back({ TokKind::Bang, "!", 0.0, tokLine, tokCol }); break;
                default:
                    errLine = tokLine; errCol = tokCol;
                    errMsg = "Unexpected character '" + juce::String::charToString(ch) + "'.";
                    return;
            }
        }

        tokens.push_back({ TokKind::End, "", 0.0, line, col });
    }

    juce::String source;
    WaveScriptProgram& prog;
    std::vector<Token> tokens;
    int errLine { 0 };
    int errCol { 0 };
    juce::String errMsg;
};

struct BuiltinEntry
{
    WaveBuiltin id;
    int arity;
};

const std::map<juce::String, BuiltinEntry>& getBuiltinTable()
{
    static const std::map<juce::String, BuiltinEntry> table = {
        { "rand",       { WaveBuiltin::Rand,       0 } },
        { "sin",        { WaveBuiltin::Sin,        1 } },
        { "cos",        { WaveBuiltin::Cos,        1 } },
        { "tan",        { WaveBuiltin::Tan,        1 } },
        { "tanh",       { WaveBuiltin::Tanh,       1 } },
        { "atan",       { WaveBuiltin::Atan,       1 } },
        { "abs",        { WaveBuiltin::Abs,        1 } },
        { "sqrt",       { WaveBuiltin::Sqrt,       1 } },
        { "exp",        { WaveBuiltin::Exp,        1 } },
        { "log",        { WaveBuiltin::Log,        1 } },
        { "log10",      { WaveBuiltin::Log10,      1 } },
        { "floor",      { WaveBuiltin::Floor,      1 } },
        { "ceil",       { WaveBuiltin::Ceil,       1 } },
        { "round",      { WaveBuiltin::Round,      1 } },
        { "fract",      { WaveBuiltin::Fract,      1 } },
        { "sign",       { WaveBuiltin::Sign,       1 } },
        { "db2gain",    { WaveBuiltin::Db2Gain,    1 } },
        { "gain2db",    { WaveBuiltin::Gain2Db,    1 } },
        { "mtof",       { WaveBuiltin::Mtof,       1 } },
        { "softclip",   { WaveBuiltin::SoftClip,   1 } },
        { "pow",        { WaveBuiltin::Pow,        2 } },
        { "min",        { WaveBuiltin::Min,        2 } },
        { "max",        { WaveBuiltin::Max,        2 } },
        { "atan2",      { WaveBuiltin::Atan2,      2 } },
        { "delayRead",  { WaveBuiltin::DelayRead,  2 } },
        { "delayWrite", { WaveBuiltin::DelayWrite, 2 } },
        { "phasor",     { WaveBuiltin::Phasor,     2 } },
        { "lfoSin",     { WaveBuiltin::LfoSin,     2 } },
        { "lfoTri",     { WaveBuiltin::LfoTri,     2 } },
        { "dcblock",    { WaveBuiltin::DcBlock,    2 } },
        { "clamp",      { WaveBuiltin::Clamp,      3 } },
        { "mix",        { WaveBuiltin::Mix,        3 } },
        { "wrap",       { WaveBuiltin::Wrap,       3 } },
        { "onepole",    { WaveBuiltin::OnePole,    3 } },
        { "svfLp",      { WaveBuiltin::SvfLp,      4 } },
        { "svfHp",      { WaveBuiltin::SvfHp,      4 } },
        { "svfBp",      { WaveBuiltin::SvfBp,      4 } },
        { "svfNotch",   { WaveBuiltin::SvfNotch,   4 } },
        { "envFollow",  { WaveBuiltin::EnvFollow,  4 } }
    };
    return table;
}

class Parser
{
public:
    Parser(const std::vector<Token>& toks, WaveScriptProgram& targetProg)
        : tokens(toks), prog(targetProg)
    {
        symTable["inL"]         = { WaveScriptProgram::RegInL,         true };
        symTable["inR"]         = { WaveScriptProgram::RegInR,         true };
        symTable["outL"]        = { WaveScriptProgram::RegOutL,        false };
        symTable["outR"]        = { WaveScriptProgram::RegOutR,        false };
        symTable["sr"]          = { WaveScriptProgram::RegSampleRate,  true };
        symTable["srate"]       = { WaveScriptProgram::RegSampleRate,  true };
        symTable["time"]        = { WaveScriptProgram::RegTime,        true };
        symTable["sampleIndex"] = { WaveScriptProgram::RegSampleIndex, true };
        symTable["blockSize"]   = { WaveScriptProgram::RegBlockSize,   true };
        symTable["pi"]          = { WaveScriptProgram::RegPi,          true };
        symTable["twopi"]       = { WaveScriptProgram::RegTwoPi,       true };
        symTable["p1"]          = { WaveScriptProgram::RegP1,          true };
        symTable["p2"]          = { WaveScriptProgram::RegP2,          true };
        symTable["p3"]          = { WaveScriptProgram::RegP3,          true };
        symTable["p4"]          = { WaveScriptProgram::RegP4,          true };
        symTable["wet"]         = { WaveScriptProgram::RegMix,         true };
    }

    bool parseProgram(WaveScriptCompileResult& res)
    {
        curCode = &prog.sampleCode; // Default to @sample if no section tag precedes statements

        while (!check(TokKind::End))
        {
            if (check(TokKind::Section))
            {
                const juce::String sec = advance().text;
                if (sec == "init")        curCode = &prog.initCode;
                else if (sec == "block")  curCode = &prog.blockCode;
                else                      curCode = &prog.sampleCode;
                continue;
            }

            if (!parseStatement())
                break;
        }

        if (failed)
        {
            res.ok = false;
            res.errorLine = errLine;
            res.errorColumn = errCol;
            res.errorMessage = errMsg;
            return false;
        }

        prog.totalRegistersUsed = nextReg;
        res.ok = true;
        res.instructionCount = static_cast<int>(prog.initCode.size() + prog.blockCode.size() + prog.sampleCode.size());
        return true;
    }

private:
    struct SymInfo
    {
        uint16_t reg { 0 };
        bool readOnly { false };
    };

    const Token& peek(int offset = 0) const
    {
        const size_t idx = std::min(pos + static_cast<size_t>(offset), tokens.size() - 1);
        return tokens[idx];
    }

    bool check(TokKind k) const { return peek().kind == k; }
    const Token& advance() { const auto& t = peek(); if (pos + 1 < tokens.size()) ++pos; return t; }

    bool match(TokKind k)
    {
        if (check(k)) { advance(); return true; }
        return false;
    }

    void fail(const Token& tok, const juce::String& msg)
    {
        if (!failed)
        {
            failed = true;
            errLine = tok.line;
            errCol = tok.col;
            errMsg = msg;
        }
    }

    uint16_t allocTemp()
    {
        if (nextReg >= WaveScriptProgram::MaxRegisters)
        {
            fail(peek(), "Script exceeds maximum register limit (256 variables/temporaries). Simplify expressions.");
            return WaveScriptProgram::MaxRegisters - 1;
        }
        return nextReg++;
    }

    uint16_t getOrCreateUserVar(const Token& identTok, bool forWrite)
    {
        auto it = symTable.find(identTok.text);
        if (it != symTable.end())
        {
            if (forWrite && it->second.readOnly)
                fail(identTok, "Cannot assign to read-only built-in input '" + identTok.text + "'.");
            return it->second.reg;
        }

        if (getBuiltinTable().count(identTok.text) > 0)
        {
            fail(identTok, "'" + identTok.text + "' is a built-in DSP function; call it with '(...)'.");
            return 0;
        }

        const uint16_t r = allocTemp();
        symTable[identTok.text] = { r, false };
        return r;
    }

    int emit(const WaveInstruction& ins)
    {
        curCode->push_back(ins);
        return static_cast<int>(curCode->size()) - 1;
    }

    bool parseStatement()
    {
        if (failed) return false;

        if (match(TokKind::Semi))
            return true;

        if (match(TokKind::LBrace))
        {
            while (!check(TokKind::RBrace) && !check(TokKind::End) && !check(TokKind::Section))
            {
                if (!parseStatement())
                    return false;
            }
            if (!match(TokKind::RBrace))
            {
                fail(peek(), "Expected '}' to close block.");
                return false;
            }
            return true;
        }

        if (match(TokKind::KwIf))
        {
            if (!match(TokKind::LParen))
            {
                fail(peek(), "Expected '(' after 'if'.");
                return false;
            }
            const uint16_t condReg = parseExpr();
            if (failed) return false;
            if (!match(TokKind::RParen))
            {
                fail(peek(), "Expected ')' after if condition.");
                return false;
            }

            WaveInstruction jz;
            jz.op = WaveOp::JumpIfZero;
            jz.a = condReg;
            const int jzIdx = emit(jz);

            if (!parseStatement())
                return false;

            if (match(TokKind::KwElse))
            {
                WaveInstruction jmpEnd;
                jmpEnd.op = WaveOp::Jump;
                const int jmpIdx = emit(jmpEnd);
                (*curCode)[static_cast<size_t>(jzIdx)].jumpTarget = static_cast<int32_t>(curCode->size());

                if (!parseStatement())
                    return false;

                (*curCode)[static_cast<size_t>(jmpIdx)].jumpTarget = static_cast<int32_t>(curCode->size());
            }
            else
            {
                (*curCode)[static_cast<size_t>(jzIdx)].jumpTarget = static_cast<int32_t>(curCode->size());
            }
            return true;
        }

        // Assignment statement: ident = expr; or ident += expr;
        if (check(TokKind::Ident))
        {
            const TokKind nextK = peek(1).kind;
            if (nextK == TokKind::Assign || nextK == TokKind::PlusEq
                || nextK == TokKind::MinusEq || nextK == TokKind::StarEq || nextK == TokKind::SlashEq)
            {
                const Token idTok = advance();
                const TokKind opK = advance().kind;
                const uint16_t lhsReg = getOrCreateUserVar(idTok, true);
                if (failed) return false;

                const uint16_t rhsReg = parseExpr();
                if (failed) return false;

                if (opK == TokKind::Assign)
                {
                    WaveInstruction copy;
                    copy.op = WaveOp::CopyReg;
                    copy.dst = lhsReg;
                    copy.a = rhsReg;
                    emit(copy);
                }
                else
                {
                    WaveInstruction bin;
                    bin.dst = lhsReg;
                    bin.a = lhsReg;
                    bin.b = rhsReg;
                    if (opK == TokKind::PlusEq)       bin.op = WaveOp::Add;
                    else if (opK == TokKind::MinusEq) bin.op = WaveOp::Sub;
                    else if (opK == TokKind::StarEq)  bin.op = WaveOp::Mul;
                    else                              bin.op = WaveOp::Div;
                    emit(bin);
                }

                if (!match(TokKind::Semi))
                {
                    fail(peek(), "Expected ';' at end of assignment.");
                    return false;
                }
                return true;
            }
        }

        // Standalone expression statement (e.g. delayWrite(0, inL);)
        parseExpr();
        if (failed) return false;
        if (!match(TokKind::Semi))
        {
            fail(peek(), "Expected ';' after statement.");
            return false;
        }
        return true;
    }

    uint16_t parseExpr() { return parseTernary(); }

    uint16_t parseTernary()
    {
        uint16_t cond = parseLogicalOr();
        if (failed) return 0;
        if (match(TokKind::Question))
        {
            const uint16_t outReg = allocTemp();
            WaveInstruction jz;
            jz.op = WaveOp::JumpIfZero;
            jz.a = cond;
            const int jzIdx = emit(jz);

            const uint16_t trueVal = parseExpr();
            if (failed) return 0;
            {
                WaveInstruction cp; cp.op = WaveOp::CopyReg; cp.dst = outReg; cp.a = trueVal; emit(cp);
            }
            WaveInstruction jmpEnd; jmpEnd.op = WaveOp::Jump;
            const int jmpIdx = emit(jmpEnd);

            if (!match(TokKind::Colon))
            {
                fail(peek(), "Expected ':' in ternary '? :' expression.");
                return 0;
            }
            (*curCode)[static_cast<size_t>(jzIdx)].jumpTarget = static_cast<int32_t>(curCode->size());
            const uint16_t falseVal = parseTernary();
            if (failed) return 0;
            {
                WaveInstruction cp; cp.op = WaveOp::CopyReg; cp.dst = outReg; cp.a = falseVal; emit(cp);
            }
            (*curCode)[static_cast<size_t>(jmpIdx)].jumpTarget = static_cast<int32_t>(curCode->size());
            return outReg;
        }
        return cond;
    }

    uint16_t parseLogicalOr()
    {
        uint16_t left = parseLogicalAnd();
        while (!failed && match(TokKind::Or))
        {
            const uint16_t right = parseLogicalAnd();
            const uint16_t sum = allocTemp();
            {
                WaveInstruction a1; a1.op = WaveOp::Not; a1.dst = sum; a1.a = left; emit(a1);
                WaveInstruction n1; n1.op = WaveOp::Not; n1.dst = sum; n1.a = sum; emit(n1);
                const uint16_t rBool = allocTemp();
                WaveInstruction a2; a2.op = WaveOp::Not; a2.dst = rBool; a2.a = right; emit(a2);
                WaveInstruction n2; n2.op = WaveOp::Not; n2.dst = rBool; n2.a = rBool; emit(n2);
                WaveInstruction add; add.op = WaveOp::Add; add.dst = sum; add.a = sum; add.b = rBool; emit(add);
                const uint16_t zero = allocTemp();
                WaveInstruction zc; zc.op = WaveOp::LoadConst; zc.dst = zero; zc.imm = 0.0; emit(zc);
                WaveInstruction gt; gt.op = WaveOp::Gt; gt.dst = sum; gt.a = sum; gt.b = zero; emit(gt);
            }
            left = sum;
        }
        return left;
    }

    uint16_t parseLogicalAnd()
    {
        uint16_t left = parseEquality();
        while (!failed && match(TokKind::And))
        {
            const uint16_t right = parseEquality();
            const uint16_t lBool = allocTemp();
            const uint16_t rBool = allocTemp();
            WaveInstruction a1; a1.op = WaveOp::Not; a1.dst = lBool; a1.a = left; emit(a1);
            WaveInstruction n1; n1.op = WaveOp::Not; n1.dst = lBool; n1.a = lBool; emit(n1);
            WaveInstruction a2; a2.op = WaveOp::Not; a2.dst = rBool; a2.a = right; emit(a2);
            WaveInstruction n2; n2.op = WaveOp::Not; n2.dst = rBool; n2.a = rBool; emit(n2);
            WaveInstruction mul; mul.op = WaveOp::Mul; mul.dst = lBool; mul.a = lBool; mul.b = rBool; emit(mul);
            left = lBool;
        }
        return left;
    }

    uint16_t parseEquality()
    {
        uint16_t left = parseRelational();
        while (!failed && (check(TokKind::Eq) || check(TokKind::Neq)))
        {
            const TokKind k = advance().kind;
            const uint16_t right = parseRelational();
            const uint16_t dst = allocTemp();
            WaveInstruction ins;
            ins.op = (k == TokKind::Eq) ? WaveOp::Eq : WaveOp::Neq;
            ins.dst = dst; ins.a = left; ins.b = right;
            emit(ins);
            left = dst;
        }
        return left;
    }

    uint16_t parseRelational()
    {
        uint16_t left = parseAdditive();
        while (!failed && (check(TokKind::Lt) || check(TokKind::Lte) || check(TokKind::Gt) || check(TokKind::Gte)))
        {
            const TokKind k = advance().kind;
            const uint16_t right = parseAdditive();
            const uint16_t dst = allocTemp();
            WaveInstruction ins;
            if (k == TokKind::Lt)       ins.op = WaveOp::Lt;
            else if (k == TokKind::Lte) ins.op = WaveOp::Lte;
            else if (k == TokKind::Gt)  ins.op = WaveOp::Gt;
            else                        ins.op = WaveOp::Gte;
            ins.dst = dst; ins.a = left; ins.b = right;
            emit(ins);
            left = dst;
        }
        return left;
    }

    uint16_t parseAdditive()
    {
        uint16_t left = parseMultiplicative();
        while (!failed && (check(TokKind::Plus) || check(TokKind::Minus)))
        {
            const TokKind k = advance().kind;
            const uint16_t right = parseMultiplicative();
            const uint16_t dst = allocTemp();
            WaveInstruction ins;
            ins.op = (k == TokKind::Plus) ? WaveOp::Add : WaveOp::Sub;
            ins.dst = dst; ins.a = left; ins.b = right;
            emit(ins);
            left = dst;
        }
        return left;
    }

    uint16_t parseMultiplicative()
    {
        uint16_t left = parseUnary();
        while (!failed && (check(TokKind::Star) || check(TokKind::Slash) || check(TokKind::Percent)))
        {
            const TokKind k = advance().kind;
            const uint16_t right = parseUnary();
            const uint16_t dst = allocTemp();
            WaveInstruction ins;
            if (k == TokKind::Star)       ins.op = WaveOp::Mul;
            else if (k == TokKind::Slash) ins.op = WaveOp::Div;
            else                          ins.op = WaveOp::Mod;
            ins.dst = dst; ins.a = left; ins.b = right;
            emit(ins);
            left = dst;
        }
        return left;
    }

    uint16_t parseUnary()
    {
        if (match(TokKind::Plus))
            return parseUnary();
        if (match(TokKind::Minus))
        {
            const uint16_t v = parseUnary();
            const uint16_t dst = allocTemp();
            WaveInstruction ins; ins.op = WaveOp::Neg; ins.dst = dst; ins.a = v; emit(ins);
            return dst;
        }
        if (match(TokKind::Bang))
        {
            const uint16_t v = parseUnary();
            const uint16_t dst = allocTemp();
            WaveInstruction ins; ins.op = WaveOp::Not; ins.dst = dst; ins.a = v; emit(ins);
            return dst;
        }
        return parsePrimary();
    }

    uint16_t parsePrimary()
    {
        if (failed) return 0;

        if (check(TokKind::Number))
        {
            const Token t = advance();
            const uint16_t dst = allocTemp();
            WaveInstruction ins;
            ins.op = WaveOp::LoadConst;
            ins.dst = dst;
            ins.imm = t.numVal;
            emit(ins);
            return dst;
        }

        if (match(TokKind::LParen))
        {
            const uint16_t inner = parseExpr();
            if (!match(TokKind::RParen))
                fail(peek(), "Expected ')' to close parenthesized expression.");
            return inner;
        }

        if (check(TokKind::Ident))
        {
            const Token idTok = advance();
            if (match(TokKind::LParen))
            {
                const auto& builtins = getBuiltinTable();
                auto bit = builtins.find(idTok.text);
                if (bit == builtins.end())
                {
                    fail(idTok, "Unknown DSP function '" + idTok.text + "()'.");
                    return 0;
                }

                std::vector<uint16_t> args;
                if (!check(TokKind::RParen))
                {
                    do
                    {
                        args.push_back(parseExpr());
                        if (failed) return 0;
                    } while (match(TokKind::Comma));
                }
                if (!match(TokKind::RParen))
                {
                    fail(peek(), "Expected ')' after arguments to '" + idTok.text + "()'.");
                    return 0;
                }

                if (static_cast<int>(args.size()) != bit->second.arity)
                {
                    fail(idTok, "Function '" + idTok.text + "()' expects " + juce::String(bit->second.arity)
                                + " argument(s), got " + juce::String(static_cast<int>(args.size())) + ".");
                    return 0;
                }

                const uint16_t dst = allocTemp();
                WaveInstruction ins;
                ins.builtin = bit->second.id;
                ins.dst = dst;
                switch (bit->second.arity)
                {
                    case 0: ins.op = WaveOp::CallBuiltin0; break;
                    case 1: ins.op = WaveOp::CallBuiltin1; ins.a = args[0]; break;
                    case 2: ins.op = WaveOp::CallBuiltin2; ins.a = args[0]; ins.b = args[1]; break;
                    case 3: ins.op = WaveOp::CallBuiltin3; ins.a = args[0]; ins.b = args[1]; ins.c = args[2]; break;
                    case 4: ins.op = WaveOp::CallBuiltin4; ins.a = args[0]; ins.b = args[1]; ins.c = args[2]; ins.d = args[3]; break;
                }
                emit(ins);
                return dst;
            }

            return getOrCreateUserVar(idTok, false);
        }

        fail(peek(), "Unexpected token '" + peek().text + "' in expression.");
        return 0;
    }

    const std::vector<Token>& tokens;
    WaveScriptProgram& prog;
    std::vector<WaveInstruction>* curCode { nullptr };
    std::map<juce::String, SymInfo> symTable;
    size_t pos { 0 };
    uint16_t nextReg { WaveScriptProgram::FirstUserReg };
    bool failed { false };
    int errLine { 0 };
    int errCol { 0 };
    juce::String errMsg;
};

} // namespace

std::shared_ptr<const WaveScriptProgram> WaveScriptCompiler::compile(
    const juce::String& sourceCode,
    WaveScriptCompileResult& outResult)
{
    outResult = {};
    auto prog = std::make_shared<WaveScriptProgram>();
    prog->sourceCode = sourceCode;
    prog->paramSpecs[0] = { "p1", "Param 1", 0.0f, 1.0f, 0.5f, "" };
    prog->paramSpecs[1] = { "p2", "Param 2", 0.0f, 1.0f, 0.5f, "" };
    prog->paramSpecs[2] = { "p3", "Param 3", 0.0f, 1.0f, 0.5f, "" };
    prog->paramSpecs[3] = { "p4", "Param 4", 0.0f, 1.0f, 0.5f, "" };

    Lexer lexer(sourceCode, *prog);
    if (lexer.hasError())
    {
        outResult.ok = false;
        outResult.errorLine = lexer.errorLine();
        outResult.errorColumn = lexer.errorCol();
        outResult.errorMessage = lexer.errorMsg();
        return nullptr;
    }

    Parser parser(lexer.getTokens(), *prog);
    if (!parser.parseProgram(outResult))
        return nullptr;

    return prog;
}

bool WaveScriptCompiler::processBufferOffline(
    const juce::String& sourceCode,
    juce::AudioBuffer<float>& buffer,
    double sampleRate,
    const std::array<float, 4>& paramValues,
    float wetMix,
    WaveScriptCompileResult& outResult)
{
    auto prog = compile(sourceCode, outResult);
    if (!prog || !outResult.ok)
        return false;

    const int numChannels = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numChannels <= 0 || numSamples <= 0)
        return true;

    WaveScriptRuntimeState vm;
    vm.prepare(sampleRate);
    vm.regs[WaveScriptProgram::RegSampleRate] = vm.currentSr;
    vm.regs[WaveScriptProgram::RegBlockSize]  = static_cast<double>(numSamples);
    vm.regs[WaveScriptProgram::RegPi]         = juce::MathConstants<double>::pi;
    vm.regs[WaveScriptProgram::RegTwoPi]      = juce::MathConstants<double>::twoPi;
    vm.regs[WaveScriptProgram::RegP1]         = paramValues[0];
    vm.regs[WaveScriptProgram::RegP2]         = paramValues[1];
    vm.regs[WaveScriptProgram::RegP3]         = paramValues[2];
    vm.regs[WaveScriptProgram::RegP4]         = paramValues[3];
    vm.regs[WaveScriptProgram::RegMix]        = juce::jlimit(0.0f, 1.0f, wetMix);

    if (!prog->initCode.empty())
        vm.executeSection(prog->initCode);
    if (!prog->blockCode.empty())
        vm.executeSection(prog->blockCode);

    float* chL = buffer.getWritePointer(0);
    float* chR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;
    const float mix = juce::jlimit(0.0f, 1.0f, wetMix);

    for (int i = 0; i < numSamples; ++i)
    {
        const double dryL = chL[i];
        const double dryR = (chR != nullptr) ? chR[i] : dryL;

        vm.regs[WaveScriptProgram::RegInL]         = dryL;
        vm.regs[WaveScriptProgram::RegInR]         = dryR;
        vm.regs[WaveScriptProgram::RegOutL]        = dryL;
        vm.regs[WaveScriptProgram::RegOutR]        = dryR;
        vm.regs[WaveScriptProgram::RegSampleIndex] = static_cast<double>(i);
        vm.regs[WaveScriptProgram::RegTime]        = static_cast<double>(i) / vm.currentSr;

        vm.executeSection(prog->sampleCode);
        vm.advanceDelayWriteHeads();

        double wetL = vm.regs[WaveScriptProgram::RegOutL];
        double wetR = vm.regs[WaveScriptProgram::RegOutR];
        if (!std::isfinite(wetL)) wetL = 0.0;
        if (!std::isfinite(wetR)) wetR = 0.0;
        wetL = std::clamp(wetL, -4.0, 4.0);
        wetR = std::clamp(wetR, -4.0, 4.0);

        chL[i] = static_cast<float>(dryL + (wetL - dryL) * mix);
        if (chR != nullptr)
            chR[i] = static_cast<float>(dryR + (wetR - dryR) * mix);
    }

    return true;
}

const std::vector<WaveScriptCompiler::FactoryPreset>& WaveScriptCompiler::getFactoryPresets()
{
    static const std::vector<FactoryPreset> presets = {
        {
            "Tube Foldback Saturator",
R"(// @name Tube Foldback Saturator
// @param p1 "Drive" 0 24 9.5 " dB"
// @param p2 "Fold" 0 100 30 "%"
// @param p3 "Tone" 400 18000 7800 " Hz"
// @param p4 "Trim" -18 6 -1.5 " dB"

@block
drive = db2gain(p1);
foldAmt = p2 * 0.01;
trim = db2gain(p4);

@sample
xL = inL * drive;
xR = inR * drive;

// Warm asymmetric triode curve + harmonic sine wavefolder
tubeL = tanh(xL + 0.14 * xL * xL) - 0.08;
tubeR = tanh(xR + 0.14 * xR * xR) - 0.08;
foldL = sin(xL * (1.0 + foldAmt * 2.2));
foldR = sin(xR * (1.0 + foldAmt * 2.2));

satL = dcblock(0, mix(tubeL, foldL, foldAmt));
satR = dcblock(1, mix(tubeR, foldR, foldAmt));

outL = svfLp(0, satL, p3, 0.75) * trim;
outR = svfLp(1, satR, p3, 0.75) * trim;
)"
        },
        {
            "Ping-Pong Mod Delay",
R"(// @name Ping-Pong Mod Delay
// @param p1 "Time" 30 950 320 " ms"
// @param p2 "Feedback" 0 92 48 "%"
// @param p3 "Mod Depth" 0 100 28 "%"
// @param p4 "Damping" 600 14000 4800 " Hz"

@block
baseSamples = (p1 * 0.001) * sr;
fb = p2 * 0.01;
modSamples = (p3 * 0.01) * (0.0025 * sr);

@sample
modL = lfoSin(0, 0.65) * modSamples;
modR = lfoSin(1, 0.71) * modSamples;

tapL = delayRead(0, baseSamples + modL);
tapR = delayRead(1, baseSamples * 0.75 - modR);

// Cross-feed L <-> R with warm one-pole tape high-cut
dampL = onepole(0, inL + tapR * fb, p4);
dampR = onepole(1, inR + tapL * fb, p4);

delayWrite(0, softclip(dampL));
delayWrite(1, softclip(dampR));

outL = tapL;
outR = tapR;
)"
        },
        {
            "Acid Envelope SVF Filter",
R"(// @name Acid Envelope SVF Filter
// @param p1 "Cutoff" 60 6000 380 " Hz"
// @param p2 "Env Mod" 0 8000 3400 " Hz"
// @param p3 "Resonance" 0.6 14 5.5 ""
// @param p4 "Drive" 0 18 6 " dB"

@block
preGain = db2gain(p4);

@sample
mono = 0.5 * (inL + inR);
env = envFollow(0, mono, 2.5, 130.0);
fc = clamp(p1 + env * p2 * 2.4, 40.0, 18000.0);

fltL = svfLp(0, tanh(inL * preGain), fc, p3);
fltR = svfLp(1, tanh(inR * preGain), fc, p3);

outL = softclip(fltL);
outR = softclip(fltR);
)"
        },
        {
            "Mid/Side Air & Width",
R"(// @name Mid/Side Air & Width
// @param p1 "Width" 0 200 145 "%"
// @param p2 "Air Freq" 2000 14000 6500 " Hz"
// @param p3 "Air Boost" -6 12 4.5 " dB"
// @param p4 "Bass Mono" 20 350 130 " Hz"

@block
width = p1 * 0.01;
airGain = db2gain(p3) - 1.0;

@sample
mid  = 0.5 * (inL + inR);
side = 0.5 * (inL - inR);

// Keep sub-bass centered & boost high-frequency stereo air
sideHigh = svfHp(0, side, p4, 0.707) * width;
airL = svfHp(1, inL, p2, 0.707) * airGain;
airR = svfHp(2, inR, p2, 0.707) * airGain;

outL = mid + sideHigh + airL;
outR = mid - sideHigh + airR;
)"
        },
        {
            "Sub-Octave Ring Synth",
R"(// @name Sub-Octave Ring Synth
// @param p1 "Sub Level" 0 100 55 "%"
// @param p2 "Ring Freq" 20 1200 180 " Hz"
// @param p3 "Ring Amt" 0 100 25 "%"
// @param p4 "Tone" 120 8000 1400 " Hz"

@init
prevL = 0;
flip = 1;

@block
subAmt = p1 * 0.01;
ringAmt = p3 * 0.01;

@sample
cleanL = svfLp(0, inL, 450.0, 0.8);
if (prevL <= 0 && cleanL > 0) {
    flip = -flip;
}
prevL = cleanL;

env = envFollow(0, 0.5 * (inL + inR), 2.0, 80.0);
subWave = svfLp(1, flip * env * 1.6, p4, 1.1);

carrier = lfoSin(0, p2);
ringL = inL * carrier;
ringR = inR * carrier;

outL = mix(inL, ringL, ringAmt) + subWave * subAmt;
outR = mix(inR, ringR, ringAmt) + subWave * subAmt;
)"
        },
        {
            "Lo-Fi Vinyl & Bit Reducer",
R"(// @name Lo-Fi Vinyl & Bit Reducer
// @param p1 "Downsample" 1 32 5 "x"
// @param p2 "Bits" 4 16 10 " bit"
// @param p3 "Flutter" 0 100 35 "%"
// @param p4 "Tone" 800 14000 5200 " Hz"

@init
holdCount = 0;
heldL = 0;
heldR = 0;

@block
step = max(1.0, round(p1));
levels = pow(2.0, p2);
flutterDepth = (p3 * 0.01) * (0.003 * sr);

@sample
wobble = (lfoSin(0, 0.9) * 0.7 + lfoSin(1, 5.4) * 0.3) * flutterDepth + 8.0;
delayWrite(0, inL);
delayWrite(1, inR);
wL = delayRead(0, wobble);
wR = delayRead(1, wobble);

holdCount += 1;
if (holdCount >= step) {
    holdCount = 0;
    heldL = round(wL * levels) / levels;
    heldR = round(wR * levels) / levels;
}

outL = svfLp(0, heldL, p4, 0.8);
outR = svfLp(1, heldR, p4, 0.8);
)"
        },
        {
            "Dimension Ensemble Chorus",
R"(// @name Dimension Ensemble Chorus
// @param p1 "Rate" 0.1 5.0 0.85 " Hz"
// @param p2 "Depth" 0.5 14.0 5.5 " ms"
// @param p3 "Feedback" 0 65 20 "%"
// @param p4 "Warmth" 1500 16000 9500 " Hz"

@block
centerSamp = 0.009 * sr;
depthSamp = (p2 * 0.001) * sr;
fb = p3 * 0.01;

@sample
lfoA = lfoTri(0, p1);
lfoB = lfoSin(1, p1 * 1.13);

cL = delayRead(0, centerSamp + lfoA * depthSamp);
cR = delayRead(1, centerSamp - lfoA * depthSamp);
cL2 = delayRead(2, centerSamp * 1.45 + lfoB * depthSamp * 0.8);
cR2 = delayRead(3, centerSamp * 1.45 - lfoB * depthSamp * 0.8);

delayWrite(0, inL + cL * fb);
delayWrite(1, inR + cR * fb);
delayWrite(2, inR);
delayWrite(3, inL);

outL = onepole(0, 0.6 * cL + 0.5 * cL2, p4);
outR = onepole(1, 0.6 * cR + 0.5 * cR2, p4);
)"
        },
        {
            "Transient Punch Sculptor",
R"(// @name Transient Punch Sculptor
// @param p1 "Attack" -100 100 45 "%"
// @param p2 "Sustain" -100 100 10 "%"
// @param p3 "Clip Guard" 0 100 35 "%"
// @param p4 "Output" -12 12 0 " dB"

@block
atkAmt = p1 * 0.015;
susAmt = p2 * 0.012;
clipMix = p3 * 0.01;
outGain = db2gain(p4);

@sample
det = 0.5 * (abs(inL) + abs(inR));
fast = envFollow(0, det, 0.8, 35.0);
slow = envFollow(1, det, 28.0, 160.0);
tail = envFollow(2, det, 5.0, 420.0);

transient = max(0.0, fast - slow) / (fast + 0.001);
body = max(0.0, tail - transient * 0.5);

gain = clamp(1.0 + transient * atkAmt * 2.2 + body * susAmt * 1.8, 0.15, 3.5);
yL = inL * gain * outGain;
yR = inR * gain * outGain;

outL = mix(yL, tanh(yL), clipMix);
outR = mix(yR, tanh(yR), clipMix);
)"
        }
    };
    return presets;
}

juce::String WaveScriptCompiler::getLanguageQuickReference()
{
    return
        "HEADERS:  // @name Title   |   // @param p1 \"Drive\" 0 24 9 \" dB\"  (p1..p4)\n"
        "SECTIONS: @init (once)  |  @block (once per buffer)  |  @sample (every stereo frame)\n"
        "BUILT-IN VARS: inL, inR (read), outL, outR (write), sr, time, sampleIndex, blockSize, p1..p4, wet, pi, twopi\n"
        "MATH: sin cos tan tanh atan atan2 abs sqrt pow exp log floor ceil round fract sign min max clamp(x,lo,hi) mix(a,b,t) db2gain gain2db mtof softclip rand()\n"
        "STATEFUL DSP: delayWrite(0..3, x) delayRead(0..3, samp)  |  svfLp/svfHp/svfBp/svfNotch(0..7, x, hz, q)  |  onepole(0..7, x, hz)  |  dcblock(0..7, x)  |  phasor/lfoSin/lfoTri(0..7, hz)  |  envFollow(0..3, x, atkMs, relMs)";
}

} // namespace openwav
