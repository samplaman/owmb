#include "WaveScriptEditorDialog.h"
#include "OpenWavLookAndFeel.h"
#include "ToastOverlay.h"
#include <set>
#include <map>
#include <algorithm>
#include <cmath>

namespace openwav
{

//==============================================================================
// WaveScriptCodeTokeniser Implementation
//==============================================================================
namespace
{

const std::set<juce::String>& getWsKeywords()
{
    static const std::set<juce::String> s = { "if", "else" };
    return s;
}

const std::set<juce::String>& getWsBuiltinVars()
{
    static const std::set<juce::String> s = {
        "inL", "inR", "outL", "outR",
        "sr", "srate", "time", "sampleIndex", "blockSize",
        "pi", "twopi", "p1", "p2", "p3", "p4", "wet"
    };
    return s;
}

const std::set<juce::String>& getWsBuiltinFunctions()
{
    static const std::set<juce::String> s = {
        "rand",
        "sin", "cos", "tan", "tanh", "atan", "abs", "sqrt", "exp", "log", "log10",
        "floor", "ceil", "round", "fract", "sign", "db2gain", "gain2db", "mtof", "softclip",
        "pow", "min", "max", "atan2",
        "delayRead", "delayWrite", "phasor", "lfoSin", "lfoTri", "dcblock",
        "clamp", "mix", "wrap", "onepole",
        "svfLp", "svfHp", "svfBp", "svfNotch", "svfAp", "svfPeak", "allpassDelay", "envFollow"
    };
    return s;
}

bool isIdentStart(juce::juce_wchar c)
{
    return juce::CharacterFunctions::isLetter(c) || c == '_';
}

bool isIdentBody(juce::juce_wchar c)
{
    return juce::CharacterFunctions::isLetterOrDigit(c) || c == '_';
}

} // namespace

int WaveScriptCodeTokeniser::readNextToken(juce::CodeDocument::Iterator& source)
{
    source.skipWhitespace();
    const juce::juce_wchar first = source.peekNextChar();

    if (first == 0)
        return Token_Error;

    // Comments & // @name / // @param directives
    if (first == '/')
    {
        source.skip();
        const juce::juce_wchar second = source.peekNextChar();
        if (second == '/')
        {
            source.skip();
            while (source.peekNextChar() == ' ' || source.peekNextChar() == '\t')
                source.skip();

            const bool isDirective = (source.peekNextChar() == '@');
            source.skipToEndOfLine();
            return isDirective ? Token_Directive : Token_Comment;
        }
        if (second == '*')
        {
            source.skip();
            juce::juce_wchar prev = 0;
            while (!source.isEOF())
            {
                const juce::juce_wchar c = source.nextChar();
                if (prev == '*' && c == '/')
                    break;
                prev = c;
            }
            return Token_Comment;
        }
        if (second == '=')
            source.skip();
        return Token_Operator;
    }

    // Section tags: @init, @block, @sample
    if (first == '@')
    {
        source.skip();
        while (isIdentBody(source.peekNextChar()))
            source.skip();
        return Token_Section;
    }

    // String literals
    if (first == '"')
    {
        source.skip();
        while (!source.isEOF())
        {
            const juce::juce_wchar c = source.nextChar();
            if (c == '"' || c == '\n' || c == '\r')
                break;
            if (c == '\\' && !source.isEOF())
                source.skip();
        }
        return Token_String;
    }

    // Numbers
    if (juce::CharacterFunctions::isDigit(first)
        || (first == '.' && juce::CharacterFunctions::isDigit(source.peekNextChar())))
    {
        if (first == '.')
        {
            source.skip();
            if (!juce::CharacterFunctions::isDigit(source.peekNextChar()))
                return Token_Punctuation;
        }
        while (juce::CharacterFunctions::isDigit(source.peekNextChar()) || source.peekNextChar() == '.')
            source.skip();
        if (source.peekNextChar() == 'e' || source.peekNextChar() == 'E')
        {
            source.skip();
            if (source.peekNextChar() == '+' || source.peekNextChar() == '-')
                source.skip();
            while (juce::CharacterFunctions::isDigit(source.peekNextChar()))
                source.skip();
        }
        return Token_Number;
    }

    // Identifiers, Keywords, Built-in Variables & Built-in DSP Functions
    if (isIdentStart(first))
    {
        juce::String ident;
        while (isIdentBody(source.peekNextChar()))
            ident += source.nextChar();

        if (getWsKeywords().count(ident) > 0)
            return Token_Keyword;
        if (getWsBuiltinVars().count(ident) > 0)
            return Token_BuiltinVar;
        if (getWsBuiltinFunctions().count(ident) > 0)
            return Token_BuiltinFn;
        return Token_Identifier;
    }

    // Brackets & Punctuation
    if (first == '(' || first == ')' || first == '{' || first == '}' || first == '[' || first == ']')
    {
        source.skip();
        return Token_Bracket;
    }
    if (first == ';' || first == ',' || first == ':' || first == '?')
    {
        source.skip();
        return Token_Punctuation;
    }

    // Operators
    source.skip();
    const juce::juce_wchar next = source.peekNextChar();
    if (next == '=' || (first == '&' && next == '&') || (first == '|' && next == '|'))
        source.skip();
    return Token_Operator;
}

juce::CodeEditorComponent::ColourScheme WaveScriptCodeTokeniser::getDefaultColourScheme()
{
    juce::CodeEditorComponent::ColourScheme cs;
    cs.set("Error",       juce::Colour(0xFFF85149));
    cs.set("Comment",     juce::Colour(0xFF7EE787));
    cs.set("Directive",   juce::Colour(0xFFF2CC60));
    cs.set("Section",     juce::Colour(0xFF56D4DD));
    cs.set("Keyword",     juce::Colour(0xFFFF7B72));
    cs.set("BuiltinVar",  juce::Colour(0xFFD2A8FF));
    cs.set("BuiltinFn",   juce::Colour(0xFF79C0FF));
    cs.set("Identifier",  juce::Colour(0xFFE6EDF3));
    cs.set("Number",      juce::Colour(0xFFA5D6FF));
    cs.set("String",      juce::Colour(0xFFFFA657));
    cs.set("Operator",    juce::Colour(0xFF79C0FF));
    cs.set("Bracket",     juce::Colour(0xFF9DA7B3));
    cs.set("Punctuation", juce::Colour(0xFF8B949E));
    return cs;
}

//==============================================================================
// WaveScriptCodeEditor Implementation
//==============================================================================
WaveScriptCodeEditor::WaveScriptCodeEditor(juce::CodeDocument& doc, juce::CodeTokeniser* tok)
    : juce::CodeEditorComponent(doc, tok)
{
    if (tok != nullptr)
        setColourScheme(tok->getDefaultColourScheme());
}

void WaveScriptCodeEditor::setErrorLine(int line1Based)
{
    if (errorLine1Based != line1Based)
    {
        errorLine1Based = line1Based;
        repaint();
    }
}

juce::String WaveScriptCodeEditor::getLineText(int lineIndex0Based) const
{
    auto& doc = getDocument();
    if (lineIndex0Based < 0 || lineIndex0Based >= doc.getNumLines())
        return {};
    return doc.getLine(lineIndex0Based).trimCharactersAtEnd("\r\n");
}

void WaveScriptCodeEditor::paintOverChildren(juce::Graphics& g)
{
    const int firstVis = getFirstLineOnScreen();
    const int numVis = getNumLinesOnScreen() + 2;
    const int curLine0 = getCaretPos().getLineNumber();

    // Subtle active caret line highlight (when no multi-char selection is active)
    if (!isHighlightActive() && curLine0 >= firstVis && curLine0 < firstVis + numVis)
    {
        const auto chBounds = getCharacterBounds(juce::CodeDocument::Position(getDocument(), curLine0, 0));
        if (chBounds.getHeight() > 0)
        {
            g.setColour(juce::Colours::white.withAlpha(0.035f));
            g.fillRect(0, chBounds.getY(), getWidth(), chBounds.getHeight());
        }
    }

    // Error line highlight + left gutter accent bar
    if (errorLine1Based > 0)
    {
        const int err0 = errorLine1Based - 1;
        if (err0 >= firstVis && err0 < firstVis + numVis && err0 < getDocument().getNumLines())
        {
            const auto errBounds = getCharacterBounds(juce::CodeDocument::Position(getDocument(), err0, 0));
            if (errBounds.getHeight() > 0)
            {
                g.setColour(juce::Colour(0xFFF85149).withAlpha(0.16f));
                g.fillRect(0, errBounds.getY(), getWidth(), errBounds.getHeight());
                g.setColour(juce::Colour(0xFFF85149));
                g.fillRect(0, errBounds.getY(), 3, errBounds.getHeight());
            }
        }
    }
}

void WaveScriptCodeEditor::insertTextAtCaret(const juce::String& textToInsert)
{
    // Strip any accidental non-printable control chars except tab/newline
    if (textToInsert.length() == 1 && !isHighlightActive())
    {
        const juce::juce_wchar ch = textToInsert[0];
        const auto caret = getCaretPos();
        const juce::juce_wchar nextCh = caret.getCharacter();

        // Step over auto-closed ), }, or " if already right ahead of caret
        if ((ch == ')' || ch == '}' || ch == '"') && nextCh == ch)
        {
            moveCaretRight(false, false);
            if (onCaretMovedCallback) onCaretMovedCallback();
            return;
        }

        // Auto-close (, {, and "
        if (ch == '(' && !isIdentBody(nextCh))
        {
            juce::CodeEditorComponent::insertTextAtCaret("()");
            moveCaretLeft(false, false);
            if (onCaretMovedCallback) onCaretMovedCallback();
            return;
        }
        if (ch == '{' && !isIdentBody(nextCh))
        {
            juce::CodeEditorComponent::insertTextAtCaret("{}");
            moveCaretLeft(false, false);
            if (onCaretMovedCallback) onCaretMovedCallback();
            return;
        }
        if (ch == '"' && nextCh != '"' && !isIdentBody(nextCh))
        {
            juce::CodeEditorComponent::insertTextAtCaret("\"\"");
            moveCaretLeft(false, false);
            if (onCaretMovedCallback) onCaretMovedCallback();
            return;
        }
    }

    juce::CodeEditorComponent::insertTextAtCaret(textToInsert);
    if (onCaretMovedCallback) onCaretMovedCallback();
}

bool WaveScriptCodeEditor::keyPressed(const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const int kc = key.getKeyCode();

    // Cmd/Ctrl + Enter -> Compile & Hot-Swap
    if (kc == juce::KeyPress::returnKey && mods.isCommandDown())
    {
        if (onCompileShortcut) onCompileShortcut();
        return true;
    }

    // Cmd/Ctrl + F -> Find & Replace Bar
    if ((kc == 'f' || kc == 'F') && mods.isCommandDown() && !mods.isShiftDown() && !mods.isAltDown())
    {
        if (onFindShortcut) onFindShortcut();
        return true;
    }

    // Ctrl + Space or Alt + Space -> Autocomplete Popup
    if (kc == juce::KeyPress::spaceKey && (mods.isCtrlDown() || mods.isAltDown()))
    {
        if (onAutoCompleteShortcut) onAutoCompleteShortcut();
        return true;
    }

    // Cmd/Ctrl + / -> Toggle Line Comments
    if ((kc == '/' || key.getTextCharacter() == '/') && mods.isCommandDown())
    {
        toggleCommentSelection();
        return true;
    }

    // Cmd/Ctrl + D -> Duplicate Line / Selection
    if ((kc == 'd' || kc == 'D') && mods.isCommandDown())
    {
        duplicateCurrentLineOrSelection();
        return true;
    }

    // Alt + Up / Down -> Move Current Line Up / Down
    if (mods.isAltDown() && !mods.isCommandDown() && !mods.isShiftDown())
    {
        if (kc == juce::KeyPress::upKey)   { moveCurrentLine(-1); return true; }
        if (kc == juce::KeyPress::downKey) { moveCurrentLine(1);  return true; }
    }

    // Shift + Alt + F -> Format Document
    if ((kc == 'f' || kc == 'F') && mods.isShiftDown() && mods.isAltDown())
    {
        formatDocument();
        return true;
    }

    // Cmd/Ctrl + = / - / 0 -> Zoom Font
    if (mods.isCommandDown())
    {
        if (kc == '=' || kc == '+' || key.getTextCharacter() == '+')
        {
            if (onZoomFontShortcut) onZoomFontShortcut(1);
            return true;
        }
        if (kc == '-' || key.getTextCharacter() == '-')
        {
            if (onZoomFontShortcut) onZoomFontShortcut(-1);
            return true;
        }
        if (kc == '0')
        {
            if (onZoomFontShortcut) onZoomFontShortcut(0);
            return true;
        }
    }

    // Tab / Shift+Tab multi-line indent/unindent
    if (kc == juce::KeyPress::tabKey)
    {
        if (mods.isShiftDown())
        {
            unindentSelection();
            return true;
        }
        if (isHighlightActive())
        {
            indentSelection();
            return true;
        }
    }

    // Smart Auto-Indent on Return/Enter
    if (kc == juce::KeyPress::returnKey && !mods.isAnyModifierKeyDown())
    {
        auto& doc = getDocument();
        doc.newTransaction();

        const auto caret = getCaretPos();
        const int lineNum = caret.getLineNumber();
        const juce::String curLine = getLineText(lineNum);
        const juce::String beforeCaret = curLine.substring(0, caret.getIndexInLine());
        const juce::String afterCaret = curLine.substring(caret.getIndexInLine());

        int indentSpaces = 0;
        while (indentSpaces < curLine.length() && curLine[indentSpaces] == ' ')
            ++indentSpaces;

        const juce::String trimmedBefore = beforeCaret.trim();
        const bool opensBrace = trimmedBefore.endsWithChar('{');

        if (opensBrace && afterCaret.trimStart().startsWithChar('}'))
        {
            const juce::String innerIndent = juce::String::repeatedString(" ", indentSpaces + 4);
            const juce::String outerIndent = juce::String::repeatedString(" ", indentSpaces);
            juce::CodeEditorComponent::insertTextAtCaret("\n" + innerIndent + "\n" + outerIndent);
            moveCaretUp(false);
            moveCaretToEndOfLine(false);
        }
        else
        {
            const int newIndent = indentSpaces + (opensBrace ? 4 : 0);
            juce::CodeEditorComponent::insertTextAtCaret("\n" + juce::String::repeatedString(" ", newIndent));
        }

        if (onCaretMovedCallback) onCaretMovedCallback();
        repaint();
        return true;
    }

    const bool handled = juce::CodeEditorComponent::keyPressed(key);
    if (onCaretMovedCallback) onCaretMovedCallback();
    repaint();
    return handled;
}

void WaveScriptCodeEditor::toggleCommentSelection()
{
    auto& doc = getDocument();
    doc.newTransaction();

    const int startLine = isHighlightActive() ? getSelectionStart().getLineNumber() : getCaretPos().getLineNumber();
    int endLine = isHighlightActive() ? getSelectionEnd().getLineNumber() : startLine;
    if (isHighlightActive() && getSelectionEnd().getIndexInLine() == 0 && endLine > startLine)
        --endLine;

    bool allCommented = true;
    for (int ln = startLine; ln <= endLine; ++ln)
    {
        const juce::String t = getLineText(ln).trimStart();
        if (t.isNotEmpty() && !t.startsWith("//"))
        {
            allCommented = false;
            break;
        }
    }

    for (int ln = startLine; ln <= endLine; ++ln)
    {
        const juce::String line = getLineText(ln);
        const juce::CodeDocument::Position lineStart(doc, ln, 0);
        const juce::CodeDocument::Position lineEnd(doc, ln, line.length());

        if (allCommented)
        {
            int idx = line.indexOf("//");
            if (idx >= 0)
            {
                int removeLen = (idx + 2 < line.length() && line[idx + 2] == ' ') ? 3 : 2;
                doc.deleteSection(juce::CodeDocument::Position(doc, ln, idx),
                                  juce::CodeDocument::Position(doc, ln, idx + removeLen));
            }
        }
        else if (line.trim().isNotEmpty())
        {
            int firstNonSpace = 0;
            while (firstNonSpace < line.length() && line[firstNonSpace] == ' ')
                ++firstNonSpace;
            doc.insertText(juce::CodeDocument::Position(doc, ln, firstNonSpace), "// ");
        }
        juce::ignoreUnused(lineStart, lineEnd);
    }
}

void WaveScriptCodeEditor::duplicateCurrentLineOrSelection()
{
    auto& doc = getDocument();
    doc.newTransaction();

    if (isHighlightActive())
    {
        const auto s = getSelectionStart();
        const auto e = getSelectionEnd();
        const juce::String sel = doc.getTextBetween(s, e);
        doc.insertText(e, sel);
    }
    else
    {
        const int ln = getCaretPos().getLineNumber();
        const int col = getCaretPos().getIndexInLine();
        const juce::String line = getLineText(ln);
        const juce::CodeDocument::Position endOfLine(doc, ln, line.length());
        doc.insertText(endOfLine, "\n" + line);
        moveCaretTo(juce::CodeDocument::Position(doc, ln + 1, col), false);
    }
}

void WaveScriptCodeEditor::moveCurrentLine(int deltaLines)
{
    auto& doc = getDocument();
    const int ln = getCaretPos().getLineNumber();
    const int col = getCaretPos().getIndexInLine();
    const int target = ln + deltaLines;
    if (target < 0 || target >= doc.getNumLines())
        return;

    doc.newTransaction();
    const juce::String lineA = getLineText(ln);
    const juce::String lineB = getLineText(target);

    const int first = std::min(ln, target);
    const int second = std::max(ln, target);
    const juce::CodeDocument::Position p0(doc, first, 0);
    const juce::CodeDocument::Position p1(doc, second, getLineText(second).length());

    const juce::String swapped = (ln < target) ? (lineB + "\n" + lineA) : (lineA + "\n" + lineB);
    doc.replaceSection(p0.getPosition(), p1.getPosition(), swapped);
    moveCaretTo(juce::CodeDocument::Position(doc, target, col), false);
}

void WaveScriptCodeEditor::formatDocument()
{
    auto& doc = getDocument();
    juce::StringArray lines;
    lines.addLines(doc.getAllContent());

    juce::StringArray formatted;
    int braceDepth = 0;

    for (const auto& raw : lines)
    {
        juce::String t = raw.trim();
        if (t.isEmpty())
        {
            formatted.add({});
            continue;
        }

        if (t.startsWithChar('}'))
            braceDepth = std::max(0, braceDepth - 1);

        const bool isSection = t.startsWithChar('@');
        const int indent = isSection ? 0 : (braceDepth * 4);
        formatted.add(juce::String::repeatedString(" ", indent) + t);

        if (!t.startsWith("//"))
        {
            for (int i = 0; i < t.length(); ++i)
            {
                if (t[i] == '{') ++braceDepth;
                else if (t[i] == '}' && i > 0) braceDepth = std::max(0, braceDepth - 1);
            }
        }
    }

    const int savedLine = getCaretPos().getLineNumber();
    const int savedCol = getCaretPos().getIndexInLine();
    doc.replaceAllContent(formatted.joinIntoString("\n"));
    moveCaretTo(juce::CodeDocument::Position(doc, std::min(savedLine, doc.getNumLines() - 1), savedCol), false);
}

//==============================================================================
// WaveScriptEditorDialog Implementation
//==============================================================================
WaveScriptEditorDialog::WaveScriptEditorDialog(
    std::shared_ptr<RackScriptDSP> targetEffect,
    std::function<void()> onScriptAppliedCallback)
    : scriptEffect(std::move(targetEffect)),
      onScriptApplied(std::move(onScriptAppliedCallback))
{
    setSize(980, 660);
    setWantsKeyboardFocus(true);

    // Populate API Reference & Code Snippets Database (100% pure ASCII)
    allApiEntries = {
        // Snippets
        { "Snippet", "@param Header Template", "// @param p1 \"Amount\" 0 100 50 \"%\"\n", "Declares a rack knob (p1..p4) with label, min, max, default, and unit suffix." },
        { "Snippet", "Stereo SVF Lowpass Block", "outL = svfLp(0, inL, 1800.0, 0.85);\noutR = svfLp(1, inR, 1800.0, 0.85);", "Zero-delay trapezoidal 12dB/oct stereo lowpass filter." },
        { "Snippet", "Ping-Pong Delay Loop", "tapL = delayRead(0, 0.25 * sr);\ntapR = delayRead(1, 0.375 * sr);\ndelayWrite(0, onepole(0, inL + tapR * 0.45, 5500.0));\ndelayWrite(1, onepole(1, inR + tapL * 0.45, 5500.0));\noutL = tapL;\noutR = tapR;", "Hermite-interpolated stereo cross-feedback delay with warm high-cut." },
        { "Snippet", "Allpass Reverb Diffuser", "d1 = allpassDelay(0, inL, 0.0073 * sr, 0.68);\nd2 = allpassDelay(1, d1,  0.0139 * sr, 0.65);", "Cascaded Schroeder/Dattorro unity-gain allpass diffusion stages." },
        { "Snippet", "Mid/Side Encode & Decode", "mid  = 0.5 * (inL + inR);\nside = 0.5 * (inL - inR) * 1.35;\noutL = mid + side;\noutR = mid - side;", "Splits stereo into Mid (center) and Side (width), processes, and recombines." },
        { "Snippet", "Dual-Grain Pitch Shifter", "phA = phasor(0, 14.0);\nphB = fract(phA + 0.5);\nwA = 0.5 - 0.5 * cos(phA * twopi);\nwB = 0.5 - 0.5 * cos(phB * twopi);\ndelayWrite(0, inL);\noctL = delayRead(0, (1.0 - phA) * 2400.0 + 4.0) * wA + delayRead(0, (1.0 - phB) * 2400.0 + 4.0) * wB;", "Windowed overlapping Hann grain pitch shifter with zero clicks." },
        { "Snippet", "Envelope Follower Duck/Mod", "env = envFollow(0, 0.5 * (abs(inL) + abs(inR)), 2.0, 140.0);", "Tracks stereo amplitude with independent attack (ms) and release (ms)." },

        // Stateful DSP Functions
        { "Filter", "svfLp(slot, x, hz, q)", "svfLp(0, inL, 1200.0, 0.8)", "12dB/oct Cytomic SVF Lowpass (slot 0..15, cutoff Hz, Q 0.25..24)." },
        { "Filter", "svfHp(slot, x, hz, q)", "svfHp(0, inL, 120.0, 0.707)", "12dB/oct Cytomic SVF Highpass (slot 0..15, cutoff Hz, Q)." },
        { "Filter", "svfBp(slot, x, hz, q)", "svfBp(0, inL, 950.0, 2.5)", "Constant-skirt Bandpass filter (slot 0..15, center Hz, Q)." },
        { "Filter", "svfPeak(slot, x, hz, q)", "svfPeak(0, inL, 2400.0, 3.0)", "Normalized unity-gain Bell/Formant peak filter (slot 0..15, Hz, Q)." },
        { "Filter", "svfNotch(slot, x, hz, q)", "svfNotch(0, inL, 800.0, 2.0)", "Band-reject Notch filter (slot 0..15, center Hz, Q)." },
        { "Filter", "svfAp(slot, x, hz, q)", "svfAp(0, inL, 650.0, 0.85)", "2-pole Allpass phase shifter for phasers & dispersion (slot 0..15)." },
        { "Filter", "onepole(slot, x, hz)", "onepole(0, inL, 6000.0)", "Smooth 6dB/oct one-pole lowpass / parameter smoother (slot 0..15)." },
        { "Filter", "dcblock(slot, x)", "dcblock(0, x)", "15 Hz DC offset blocker after asymmetric waveshaping (slot 0..15)." },

        // Delays & Oscillators
        { "Delay", "delayRead(slot, samples)", "delayRead(0, 0.25 * sr)", "4-point Hermite cubic interpolated delay read (slot 0..7, up to 2 sec)." },
        { "Delay", "delayWrite(slot, x)", "delayWrite(0, inL);", "Writes sample into delay ring buffer (slot 0..7); auto-advances each frame." },
        { "Delay", "allpassDelay(slot, x, samp, g)", "allpassDelay(0, inL, 0.012 * sr, 0.68)", "Delay-line Schroeder allpass diffuser (slot 0..7, delay samples, g -0.95..0.95)." },
        { "Osc", "lfoSin(slot, hz)", "lfoSin(0, 0.85)", "Phase-continuous bipolar (-1..+1) sine oscillator (slot 0..15)." },
        { "Osc", "lfoTri(slot, hz)", "lfoTri(0, 0.5)", "Phase-continuous bipolar (-1..+1) triangle oscillator (slot 0..15)." },
        { "Osc", "phasor(slot, hz)", "phasor(0, 2.0)", "Unipolar (0..1) ramp phasor supporting negative frequencies (slot 0..15)." },
        { "Env", "envFollow(slot, x, atkMs, relMs)", "envFollow(0, abs(inL), 2.5, 120.0)", "Peak/RMS envelope follower with attack & release in milliseconds (slot 0..7)." },

        // Audio Math & Conversions
        { "Math", "db2gain(db)", "db2gain(p1)", "Converts decibels (-120..+48 dB) to linear amplitude." },
        { "Math", "gain2db(lin)", "gain2db(env)", "Converts linear amplitude to decibels." },
        { "Math", "mtof(midiNote)", "mtof(60)", "Converts MIDI note number (e.g. 60 = C4) to frequency in Hz." },
        { "Math", "tanh(x)", "tanh(x)", "Smooth hyperbolic tangent analog saturation curve." },
        { "Math", "softclip(x)", "softclip(x)", "Fast x / (1 + abs(x)) soft clipper." },
        { "Math", "mix(a, b, t)", "mix(inL, wetL, 0.5)", "Linear crossfade from a (t=0) to b (t=1)." },
        { "Math", "clamp(x, lo, hi)", "clamp(x, -1.0, 1.0)", "Clamps value x within [lo, hi]." },
        { "Math", "wrap(x, lo, hi)", "wrap(x, -1.0, 1.0)", "Wraps x modularly into [lo, hi]." },
        { "Math", "rand()", "rand()", "Fast real-time xorshift bipolar white noise (-1..+1)." },

        // Built-in Variables
        { "I/O", "inL / inR", "inL", "Current stereo input sample frame (read-only)." },
        { "I/O", "outL / outR", "outL = inL;", "Current stereo output sample frame (assign in @sample)." },
        { "I/O", "sr / time / sampleIndex", "sr", "Host sample rate (Hz), elapsed seconds, and 64-bit sample counter." },
        { "I/O", "p1, p2, p3, p4, wet", "p1", "Live parameter values from the 4 custom rack knobs and Mix." }
    };

    // Title & Top Toolbar
    titleLabel.setFont(OpenWavLookAndFeel::getTitleFont(15.5f));
    titleLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(titleLabel);

    examplesBtn.setTooltip("Browse 100 categorized factory WaveScript DSP examples");
    examplesBtn.onClick = [this] { showCategorizedExamplesMenu(); };
    addAndMakeVisible(examplesBtn);

    newBtn.setTooltip("Start a clean WaveScript template");
    newBtn.onClick = [this] { createNewBlankScript(); };
    addAndMakeVisible(newBtn);

    loadFileBtn.setTooltip("Load a WaveScript (.owdsp / .txt) file from disk");
    loadFileBtn.onClick = [this] { loadScriptFromDisk(); };
    addAndMakeVisible(loadFileBtn);

    saveFileBtn.setTooltip("Save this WaveScript (.owdsp) file to disk");
    saveFileBtn.onClick = [this] { saveScriptToDisk(); };
    addAndMakeVisible(saveFileBtn);

    formatBtn.setTooltip("Auto-format code indentation (Shift+Alt+F)");
    formatBtn.onClick = [this] {
        if (codeEditor != nullptr)
            codeEditor->formatDocument();
    };
    addAndMakeVisible(formatBtn);

    findToggleBtn.setTooltip("Toggle Find & Replace bar (Cmd/Ctrl+F)");
    findToggleBtn.onClick = [this] { toggleFindBar(false); };
    addAndMakeVisible(findToggleBtn);

    fontMinusBtn.setTooltip("Decrease editor font size (Cmd/Ctrl+-)");
    fontMinusBtn.onClick = [this] { adjustEditorFontSize(-1); };
    addAndMakeVisible(fontMinusBtn);

    fontPlusBtn.setTooltip("Increase editor font size (Cmd/Ctrl+=)");
    fontPlusBtn.onClick = [this] { adjustEditorFontSize(1); };
    addAndMakeVisible(fontPlusBtn);

    OpenWavLookAndFeel::groupButtons({ &newBtn, &loadFileBtn, &saveFileBtn });
    OpenWavLookAndFeel::groupButtons({ &formatBtn, &findToggleBtn, &fontMinusBtn, &fontPlusBtn });

    autoRunToggle.setTooltip("Automatically hot-swap valid code onto the audio thread as you type");
    autoRunToggle.setToggleState(false, juce::dontSendNotification);
    addAndMakeVisible(autoRunToggle);

    sidebarToggleBtn.setClickingTogglesState(true);
    sidebarToggleBtn.setToggleState(true, juce::dontSendNotification);
    sidebarToggleBtn.setTooltip("Show or hide the Live Parameter Test Bench & API Reference sidebar");
    sidebarToggleBtn.onClick = [this] {
        showSidebar = sidebarToggleBtn.getToggleState();
        resized();
        repaint();
    };
    addAndMakeVisible(sidebarToggleBtn);

    compileBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(16, 185, 129).withAlpha(0.32f));
    compileBtn.setColour(juce::TextButton::textColourOffId, juce::Colour(52, 211, 153));
    compileBtn.setTooltip("Compile WaveScript to register bytecode and hot-swap onto the audio thread (Cmd/Ctrl+Enter)");
    compileBtn.onClick = [this] { compileAndApply(false); };
    addAndMakeVisible(compileBtn);

    // Find & Replace Bar Controls
    findInput.setTextToShowWhenEmpty("Find text...", OpenWavLookAndFeel::textSecondary);
    findInput.onReturnKey = [this] { findNext(true); };
    findInput.onEscapeKey = [this] { toggleFindBar(false); };
    addChildComponent(findInput);

    replaceInput.setTextToShowWhenEmpty("Replace with...", OpenWavLookAndFeel::textSecondary);
    replaceInput.onReturnKey = [this] { replaceCurrent(); };
    replaceInput.onEscapeKey = [this] { toggleFindBar(false); };
    addChildComponent(replaceInput);

    findPrevBtn.onClick = [this] { findNext(false); };
    findNextBtn.onClick = [this] { findNext(true); };
    replaceBtn.onClick = [this] { replaceCurrent(); };
    replaceAllBtn.onClick = [this] { replaceAllMatches(); };
    closeFindBtn.onClick = [this] { toggleFindBar(false); };

    addChildComponent(findPrevBtn);
    addChildComponent(findNextBtn);
    addChildComponent(replaceBtn);
    addChildComponent(replaceAllBtn);
    addChildComponent(caseSensitiveToggle);
    addChildComponent(closeFindBtn);

    // Code Editor Setup
    if (scriptEffect)
        codeDoc.replaceAllContent(scriptEffect->getScriptSourceCode());

    codeDoc.addListener(this);

    codeEditor = std::make_unique<WaveScriptCodeEditor>(codeDoc, &wsTokeniser);
    codeEditor->setFont(OpenWavLookAndFeel::getMonoFont(editorFontPt));
    codeEditor->setTabSize(4, true);
    codeEditor->setLineNumbersShown(true);
    codeEditor->setColour(juce::CodeEditorComponent::backgroundColourId, juce::Colour(0xFF0D1016));
    codeEditor->setColour(juce::CodeEditorComponent::highlightColourId, OpenWavLookAndFeel::accentCyan.withAlpha(0.26f));
    codeEditor->setColour(juce::CodeEditorComponent::defaultTextColourId, juce::Colour(0xFFE6EDF3));
    codeEditor->setColour(juce::CodeEditorComponent::lineNumberBackgroundId, juce::Colour(0xFF131720));
    codeEditor->setColour(juce::CodeEditorComponent::lineNumberTextId, juce::Colour(0xFF6E7681));
    codeEditor->setColour(juce::CaretComponent::caretColourId, OpenWavLookAndFeel::accentCyan);

    codeEditor->onCompileShortcut = [this] { compileAndApply(false); };
    codeEditor->onFindShortcut = [this] { toggleFindBar(true); };
    codeEditor->onAutoCompleteShortcut = [this] { showAutoCompletePopup(); };
    codeEditor->onZoomFontShortcut = [this](int delta) {
        if (delta == 0) { editorFontPt = 13.0f; adjustEditorFontSize(0); }
        else adjustEditorFontSize(delta);
    };
    codeEditor->onCaretMovedCallback = [this] { updateCaretTelemetry(); };
    addAndMakeVisible(*codeEditor);

    // Right Sidebar: Live Parameter Test Bench
    benchHeaderLabel.setFont(OpenWavLookAndFeel::getSectionHeaderFont(10.5f));
    benchHeaderLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    addAndMakeVisible(benchHeaderLabel);

    const char* paramIds[5] = { "p1", "p2", "p3", "p4", "mix" };
    for (size_t i = 0; i < 5; ++i)
    {
        auto& row = benchRows[i];
        row.paramId = paramIds[i];
        row.nameLabel.setFont(OpenWavLookAndFeel::getBodyFont(11.0f, true));
        row.nameLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textPrimary);
        addAndMakeVisible(row.nameLabel);

        row.slider.setSliderStyle(juce::Slider::LinearHorizontal);
        row.slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 18);
        row.slider.onValueChange = [this, i] {
            if (scriptEffect)
            {
                scriptEffect->setParameter(benchRows[i].paramId, static_cast<float>(benchRows[i].slider.getValue()));
                if (onScriptApplied)
                    onScriptApplied();
            }
        };
        addAndMakeVisible(row.slider);
    }

    // Right Sidebar: Searchable API & Snippets
    apiHeaderLabel.setFont(OpenWavLookAndFeel::getSectionHeaderFont(10.5f));
    apiHeaderLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::accentCyan);
    addAndMakeVisible(apiHeaderLabel);

    apiSearchBox.setTextToShowWhenEmpty("Search functions & snippets...", OpenWavLookAndFeel::textSecondary);
    apiSearchBox.onTextChange = [this] { rebuildFilteredApiList(); };
    addAndMakeVisible(apiSearchBox);

    apiListBox.setRowHeight(22);
    apiListBox.setColour(juce::ListBox::backgroundColourId, juce::Colour(0xFF0E1218));
    apiListBox.setColour(juce::ListBox::outlineColourId, OpenWavLookAndFeel::borderColour);
    apiListBox.setOutlineThickness(1);
    addAndMakeVisible(apiListBox);

    apiDetailLabel.setFont(OpenWavLookAndFeel::getBodyFont(11.0f, false));
    apiDetailLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    apiDetailLabel.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(apiDetailLabel);

    insertSnippetBtn.setTooltip("Insert selected function or DSP snippet at caret (or double-click item)");
    insertSnippetBtn.onClick = [this] { insertSelectedApiEntry(); };
    addAndMakeVisible(insertSnippetBtn);

    // Bottom Status Bar (clickable to jump to compile error line!)
    statusBanner.setFont(OpenWavLookAndFeel::getMonoFont(11.5f));
    addAndMakeVisible(statusBanner);

    telemetryLabel.setFont(OpenWavLookAndFeel::getMonoFont(11.0f));
    telemetryLabel.setColour(juce::Label::textColourId, OpenWavLookAndFeel::textSecondary);
    telemetryLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(telemetryLabel);

    rebuildFilteredApiList();
    if (!filteredApiIndices.empty())
        apiListBox.selectRow(0);

    syncTestBenchFromEffect(true);
    runLiveSyntaxCheck();
    updateCaretTelemetry();
    startTimerHz(15);
}

WaveScriptEditorDialog::~WaveScriptEditorDialog()
{
    stopTimer();
    codeDoc.removeListener(this);
}

void WaveScriptEditorDialog::codeDocumentTextInserted(const juce::String&, int)
{
    if (suppressDocListener) return;
    dirtyForLiveCheck = true;
    debounceTicks = 5; // ~330 ms at 15 Hz
}

void WaveScriptEditorDialog::codeDocumentTextDeleted(int, int)
{
    if (suppressDocListener) return;
    dirtyForLiveCheck = true;
    debounceTicks = 5;
}

void WaveScriptEditorDialog::timerCallback()
{
    updateCaretTelemetry();

    if (dirtyForLiveCheck)
    {
        if (--debounceTicks <= 0)
        {
            dirtyForLiveCheck = false;
            if (autoRunToggle.getToggleState())
                compileAndApply(false);
            else
                runLiveSyntaxCheck();
        }
    }

    syncTestBenchFromEffect(false);
}

bool WaveScriptEditorDialog::keyPressed(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::returnKey && key.getModifiers().isCommandDown())
    {
        compileAndApply(false);
        return true;
    }
    if ((key.getKeyCode() == 'f' || key.getKeyCode() == 'F') && key.getModifiers().isCommandDown())
    {
        toggleFindBar(true);
        return true;
    }
    return false;
}

void WaveScriptEditorDialog::runLiveSyntaxCheck()
{
    WaveScriptCompileResult res;
    auto prog = WaveScriptCompiler::compile(codeDoc.getAllContent(), res);
    const int regs = (prog != nullptr) ? static_cast<int>(prog->totalRegistersUsed) : lastRegistersUsed;
    updateStatusBanner(res, regs, res.ok ? "Syntax valid - press Cmd+Enter to hot-swap" : "");
}

void WaveScriptEditorDialog::compileAndApply(bool applyDefaults)
{
    if (!scriptEffect)
        return;

    const juce::String src = codeDoc.getAllContent();
    WaveScriptCompileResult previewRes;
    auto prog = WaveScriptCompiler::compile(src, previewRes);
    const int regs = (prog != nullptr) ? static_cast<int>(prog->totalRegistersUsed) : 16;

    const auto res = scriptEffect->compileAndSetScript(src, applyDefaults);
    updateStatusBanner(res, regs, res.ok ? "Live on audio thread" : "");

    if (res.ok)
    {
        syncTestBenchFromEffect(true);
        if (onScriptApplied)
            onScriptApplied();
    }
    else if (res.errorLine > 0 && codeEditor != nullptr)
    {
        juce::CodeDocument::Position errPos(codeDoc, res.errorLine - 1, std::max(0, res.errorColumn - 1));
        codeEditor->moveCaretTo(errPos, false);
        codeEditor->scrollToKeepCaretOnScreen();
    }
}

void WaveScriptEditorDialog::updateStatusBanner(
    const WaveScriptCompileResult& res,
    int regsUsed,
    const juce::String& modeTag)
{
    lastCompileOk = res.ok;
    lastErrorLine = res.errorLine;
    lastErrorCol = res.errorColumn;

    if (codeEditor != nullptr)
        codeEditor->setErrorLine(res.ok ? 0 : res.errorLine);

    if (res.ok)
    {
        lastInstructionCount = res.instructionCount;
        lastRegistersUsed = regsUsed;
        juce::String txt = "OK";
        if (modeTag.isNotEmpty())
            txt += " (" + modeTag + ")";
        statusBanner.setText(txt, juce::dontSendNotification);
        statusBanner.setColour(juce::Label::textColourId, juce::Colour(52, 211, 153));
    }
    else
    {
        statusBanner.setText("Error [Ln " + juce::String(res.errorLine) + ", Col "
                             + juce::String(res.errorColumn) + "]: " + res.errorMessage,
                             juce::dontSendNotification);
        statusBanner.setColour(juce::Label::textColourId, OpenWavLookAndFeel::favoriteRed.brighter(0.2f));
    }

    updateCaretTelemetry();
    repaint();
}

void WaveScriptEditorDialog::updateCaretTelemetry()
{
    if (codeEditor == nullptr)
        return;

    const auto caret = codeEditor->getCaretPos();
    const int ln = caret.getLineNumber() + 1;
    const int col = caret.getIndexInLine() + 1;

    juce::String info = "Ln " + juce::String(ln) + ", Col " + juce::String(col)
                      + "  |  Ops: " + juce::String(lastInstructionCount)
                      + "  |  Regs: " + juce::String(lastRegistersUsed) + "/1024"
                      + "  |  " + juce::String( static_cast<int>(std::round(editorFontPt)) ) + "pt";
    telemetryLabel.setText(info, juce::dontSendNotification);
}

void WaveScriptEditorDialog::syncTestBenchFromEffect(bool rebuildRanges)
{
    if (!scriptEffect)
        return;

    const auto infos = scriptEffect->getParameterInfos();
    for (size_t i = 0; i < benchRows.size() && i < infos.size(); ++i)
    {
        auto& row = benchRows[i];
        const auto& info = infos[i];

        if (rebuildRanges)
        {
            row.nameLabel.setText(info.name, juce::dontSendNotification);
            const double span = std::max(0.0001, static_cast<double>(info.maxValue - info.minValue));
            row.slider.setRange(info.minValue, info.maxValue, span / 250.0);
            row.slider.setTextValueSuffix(info.suffix);
        }

        if (!row.slider.isMouseButtonDown())
            row.slider.setValue(scriptEffect->getParameter(row.paramId), juce::dontSendNotification);
    }
}

void WaveScriptEditorDialog::showCategorizedExamplesMenu()
{
    const auto& presets = WaveScriptCompiler::getFactoryPresets();
    juce::PopupMenu root;

    std::vector<juce::String> categoryOrder;
    std::map<juce::String, juce::PopupMenu> subMenus;

    const juce::String curSrc = codeDoc.getAllContent().trim();

    for (size_t i = 0; i < presets.size(); ++i)
    {
        const auto& p = presets[i];
        const juce::String cat = p.category.isNotEmpty() ? p.category : "General";
        if (subMenus.find(cat) == subMenus.end())
            categoryOrder.push_back(cat);

        const bool isActive = (currentPresetIdx == static_cast<int>(i)) || (p.code.trim() == curSrc);
        subMenus[cat].addItem(static_cast<int>(i) + 1, p.name, true, isActive);
    }

    for (const auto& cat : categoryOrder)
        root.addSubMenu(cat, subMenus[cat]);

    root.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&examplesBtn),
                       [this](int result) {
        if (result <= 0)
            return;
        const int idx = result - 1;
        const auto& list = WaveScriptCompiler::getFactoryPresets();
        if (idx >= 0 && idx < static_cast<int>(list.size()))
        {
            currentPresetIdx = idx;
            suppressDocListener = true;
            if (codeEditor != nullptr)
                codeEditor->loadContent(list[static_cast<size_t>(idx)].code);
            else
                codeDoc.replaceAllContent(list[static_cast<size_t>(idx)].code);
            suppressDocListener = false;

            examplesBtn.setButtonText(list[static_cast<size_t>(idx)].name);
            compileAndApply(true);
        }
    });
}

void WaveScriptEditorDialog::showAutoCompletePopup()
{
    if (codeEditor == nullptr)
        return;

    const auto caret = codeEditor->getCaretPos();
    const juce::String line = codeDoc.getLine(caret.getLineNumber());
    const int col = caret.getIndexInLine();

    int startCol = col;
    while (startCol > 0 && isIdentBody(line[startCol - 1]))
        --startCol;
    const juce::String prefix = line.substring(startCol, col);

    juce::PopupMenu menu;
    std::vector<juce::String> completions;

    for (const auto& entry : allApiEntries)
    {
        if (entry.category == "Snippet" && prefix.isNotEmpty())
            continue;
        if (prefix.isEmpty() || entry.title.startsWithIgnoreCase(prefix) || entry.insertText.startsWithIgnoreCase(prefix))
        {
            completions.push_back(entry.insertText);
            menu.addItem(static_cast<int>(completions.size()),
                         entry.title + "   [" + entry.category + "]");
        }
    }

    if (completions.empty())
        return;

    const auto caretRect = codeEditor->getCharacterBounds(caret);
    const auto screenPt = codeEditor->localPointToGlobal(caretRect.getBottomLeft());

    const int replaceStartPos = juce::CodeDocument::Position(codeDoc, caret.getLineNumber(), startCol).getPosition();
    const int replaceEndPos = caret.getPosition();

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(screenPt.x, screenPt.y, 2, 2)),
                       [this, completions, replaceStartPos, replaceEndPos](int res) {
        if (res <= 0 || res > static_cast<int>(completions.size()) || codeEditor == nullptr)
            return;
        const juce::String chosen = completions[static_cast<size_t>(res - 1)];
        codeDoc.newTransaction();
        codeDoc.replaceSection(replaceStartPos, replaceEndPos, chosen);
        codeEditor->moveCaretTo(juce::CodeDocument::Position(codeDoc, replaceStartPos + chosen.length()), false);
        codeEditor->grabKeyboardFocus();
    });
}

void WaveScriptEditorDialog::createNewBlankScript()
{
    static const char* kStarterTemplate =
R"(// @name My Custom Effect
// @param p1 "Drive" 0 18 6.0 " dB"
// @param p2 "Cutoff" 120 16000 3200 " Hz"
// @param p3 "Resonance" 0.5 8.0 1.4 ""
// @param p4 "Output" -12 6 0.0 " dB"

@init
// Runs once when compiled or reset

@block
// Runs once per audio buffer
gainIn = db2gain(p1);
gainOut = db2gain(p4);

@sample
// Runs every stereo sample frame (zero allocations)
xL = tanh(inL * gainIn);
xR = tanh(inR * gainIn);

outL = svfLp(0, xL, p2, p3) * gainOut;
outR = svfLp(1, xR, p2, p3) * gainOut;
)";

    currentPresetIdx = -1;
    examplesBtn.setButtonText("Examples (100)...");
    suppressDocListener = true;
    if (codeEditor != nullptr)
        codeEditor->loadContent(kStarterTemplate);
    else
        codeDoc.replaceAllContent(kStarterTemplate);
    suppressDocListener = false;
    compileAndApply(true);
}

void WaveScriptEditorDialog::adjustEditorFontSize(int deltaPt)
{
    editorFontPt = juce::jlimit(10.0f, 22.0f, editorFontPt + static_cast<float>(deltaPt));
    if (codeEditor != nullptr)
        codeEditor->setFont(OpenWavLookAndFeel::getMonoFont(editorFontPt));
    updateCaretTelemetry();
}

void WaveScriptEditorDialog::toggleFindBar(bool forceShow)
{
    findBarVisible = forceShow ? true : !findBarVisible;
    findInput.setVisible(findBarVisible);
    replaceInput.setVisible(findBarVisible);
    findPrevBtn.setVisible(findBarVisible);
    findNextBtn.setVisible(findBarVisible);
    replaceBtn.setVisible(findBarVisible);
    replaceAllBtn.setVisible(findBarVisible);
    caseSensitiveToggle.setVisible(findBarVisible);
    closeFindBtn.setVisible(findBarVisible);

    resized();
    repaint();

    if (findBarVisible)
        findInput.grabKeyboardFocus();
    else if (codeEditor != nullptr)
        codeEditor->grabKeyboardFocus();
}

void WaveScriptEditorDialog::findNext(bool forward)
{
    if (codeEditor == nullptr)
        return;

    const juce::String needle = findInput.getText();
    if (needle.isEmpty())
        return;

    const juce::String hay = codeDoc.getAllContent();
    const bool cs = caseSensitiveToggle.getToggleState();
    int curPos = forward ? codeEditor->getSelectionEnd().getPosition()
                         : (codeEditor->getSelectionStart().getPosition() - 1);

    int matchIdx = -1;
    if (forward)
    {
        matchIdx = cs ? hay.indexOf(curPos, needle) : hay.indexOfIgnoreCase(curPos, needle);
        if (matchIdx < 0)
            matchIdx = cs ? hay.indexOf(0, needle) : hay.indexOfIgnoreCase(0, needle);
    }
    else
    {
        const juce::String prefix = hay.substring(0, std::max(0, curPos));
        matchIdx = cs ? prefix.lastIndexOf(needle) : prefix.lastIndexOfIgnoreCase(needle);
        if (matchIdx < 0)
            matchIdx = cs ? hay.lastIndexOf(needle) : hay.lastIndexOfIgnoreCase(needle);
    }

    if (matchIdx >= 0)
    {
        codeEditor->selectRegion(juce::CodeDocument::Position(codeDoc, matchIdx),
                                 juce::CodeDocument::Position(codeDoc, matchIdx + needle.length()));
        codeEditor->scrollToKeepCaretOnScreen();
    }
}

void WaveScriptEditorDialog::replaceCurrent()
{
    if (codeEditor == nullptr)
        return;

    const juce::String needle = findInput.getText();
    if (needle.isEmpty())
        return;

    if (codeEditor->isHighlightActive())
    {
        const auto s = codeEditor->getSelectionStart();
        const auto e = codeEditor->getSelectionEnd();
        const juce::String sel = codeDoc.getTextBetween(s, e);
        const bool matches = caseSensitiveToggle.getToggleState()
                           ? (sel == needle)
                           : sel.equalsIgnoreCase(needle);
        if (matches)
        {
            codeDoc.newTransaction();
            codeDoc.replaceSection(s.getPosition(), e.getPosition(), replaceInput.getText());
        }
    }
    findNext(true);
}

void WaveScriptEditorDialog::replaceAllMatches()
{
    const juce::String needle = findInput.getText();
    if (needle.isEmpty())
        return;

    const juce::String repl = replaceInput.getText();
    const juce::String src = codeDoc.getAllContent();
    const juce::String updated = caseSensitiveToggle.getToggleState()
                               ? src.replace(needle, repl, false)
                               : src.replace(needle, repl, true);
    if (updated != src)
    {
        codeDoc.newTransaction();
        codeDoc.replaceAllContent(updated);
    }
}

//==============================================================================
// ListBoxModel (API Reference & Snippets)
//==============================================================================
void WaveScriptEditorDialog::rebuildFilteredApiList()
{
    filteredApiIndices.clear();
    const juce::String q = apiSearchBox.getText().trim();

    for (size_t i = 0; i < allApiEntries.size(); ++i)
    {
        const auto& e = allApiEntries[i];
        if (q.isEmpty()
            || e.title.containsIgnoreCase(q)
            || e.category.containsIgnoreCase(q)
            || e.description.containsIgnoreCase(q))
        {
            filteredApiIndices.push_back(static_cast<int>(i));
        }
    }
    apiListBox.updateContent();
    apiListBox.repaint();
}

int WaveScriptEditorDialog::getNumRows()
{
    return static_cast<int>(filteredApiIndices.size());
}

void WaveScriptEditorDialog::paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (rowNumber < 0 || rowNumber >= static_cast<int>(filteredApiIndices.size()))
        return;

    const auto& entry = allApiEntries[static_cast<size_t>(filteredApiIndices[static_cast<size_t>(rowNumber)])];

    if (rowIsSelected)
        g.fillAll(OpenWavLookAndFeel::accentCyan.withAlpha(0.20f));
    else if (rowNumber % 2 == 1)
        g.fillAll(juce::Colours::white.withAlpha(0.02f));

    auto r = juce::Rectangle<int>(6, 0, width - 12, height);
    auto badgeRect = r.removeFromRight(52).reduced(2, 3);

    g.setColour(OpenWavLookAndFeel::accentCyan.withAlpha(0.16f));
    g.fillRoundedRectangle(badgeRect.toFloat(), 3.0f);
    g.setColour(OpenWavLookAndFeel::accentCyan);
    g.setFont(OpenWavLookAndFeel::getBodyFont(9.5f, true));
    g.drawText(entry.category, badgeRect, juce::Justification::centred, true);

    g.setColour(rowIsSelected ? juce::Colours::white : juce::Colour(0xFFD8DEE9));
    g.setFont(OpenWavLookAndFeel::getMonoFont(11.0f));
    g.drawText(entry.title, r, juce::Justification::centredLeft, true);
}

void WaveScriptEditorDialog::selectedRowsChanged(int lastRowSelected)
{
    if (lastRowSelected >= 0 && lastRowSelected < static_cast<int>(filteredApiIndices.size()))
    {
        const auto& e = allApiEntries[static_cast<size_t>(filteredApiIndices[static_cast<size_t>(lastRowSelected)])];
        apiDetailLabel.setText(e.title + "\n" + e.description, juce::dontSendNotification);
    }
}

void WaveScriptEditorDialog::listBoxItemDoubleClicked(int, const juce::MouseEvent&)
{
    insertSelectedApiEntry();
}

void WaveScriptEditorDialog::insertSelectedApiEntry()
{
    if (codeEditor == nullptr)
        return;

    const int sel = apiListBox.getSelectedRow();
    if (sel < 0 || sel >= static_cast<int>(filteredApiIndices.size()))
        return;

    const auto& entry = allApiEntries[static_cast<size_t>(filteredApiIndices[static_cast<size_t>(sel)])];
    codeDoc.newTransaction();
    codeEditor->juce::CodeEditorComponent::insertTextAtCaret(entry.insertText);
    codeEditor->grabKeyboardFocus();
}

void WaveScriptEditorDialog::loadScriptFromDisk()
{
    auto chooser = std::make_shared<juce::FileChooser>(
        "Load WaveScript DSP File",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        "*.owdsp;*.wsdsp;*.txt");

    juce::Component::SafePointer<WaveScriptEditorDialog> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto f = fc.getResult();
        if (f.existsAsFile())
        {
            safeThis->suppressDocListener = true;
            if (safeThis->codeEditor != nullptr)
                safeThis->codeEditor->loadContent(f.loadFileAsString());
            else
                safeThis->codeDoc.replaceAllContent(f.loadFileAsString());
            safeThis->suppressDocListener = false;
            safeThis->compileAndApply(true);
            ToastOverlay::show("Loaded WaveScript: " + f.getFileName());
        }
    });
}

void WaveScriptEditorDialog::saveScriptToDisk()
{
    auto chooser = std::make_shared<juce::FileChooser>(
        "Save WaveScript DSP File",
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("MyEffect.owdsp"),
        "*.owdsp");

    juce::Component::SafePointer<WaveScriptEditorDialog> safeThis(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
                         [safeThis, chooser](const juce::FileChooser& fc) {
        if (safeThis == nullptr) return;
        auto f = fc.getResult();
        if (f == juce::File()) return;
        if (f.getFileExtension().isEmpty())
            f = f.withFileExtension("owdsp");

        if (f.replaceWithText(safeThis->codeDoc.getAllContent()))
            ToastOverlay::show("Saved WaveScript: " + f.getFileName());
    });
}

void WaveScriptEditorDialog::paint(juce::Graphics& g)
{
    g.fillAll(OpenWavLookAndFeel::bgDark);

    OpenWavLookAndFeel::drawButtonGroup(g, { &newBtn, &loadFileBtn, &saveFileBtn });
    OpenWavLookAndFeel::drawButtonGroup(g, { &formatBtn, &findToggleBtn, &fontMinusBtn, &fontPlusBtn });

    if (showSidebar)
    {
        auto sideRect = juce::Rectangle<int>(getWidth() - 282, 50, 268, getHeight() - 90).toFloat();
        g.setColour(OpenWavLookAndFeel::bgCard);
        g.fillRoundedRectangle(sideRect, 6.0f);
        g.setColour(OpenWavLookAndFeel::borderColour.withAlpha(0.75f));
        g.drawRoundedRectangle(sideRect, 6.0f, 1.0f);
    }

    // Bottom status bar pill
    auto statusBarRect = statusBanner.getBounds().getUnion(telemetryLabel.getBounds()).toFloat();
    if (!statusBarRect.isEmpty())
    {
        const auto col = lastCompileOk ? juce::Colour(16, 185, 129) : OpenWavLookAndFeel::favoriteRed;
        g.setColour(col.withAlpha(0.11f));
        g.fillRoundedRectangle(statusBarRect, 5.0f);
        g.setColour(col.withAlpha(0.42f));
        g.drawRoundedRectangle(statusBarRect, 5.0f, 1.0f);
    }
}

void WaveScriptEditorDialog::resized()
{
    auto area = getLocalBounds().reduced(14, 10);

    // 1. Top IDE Toolbar
    auto topBar = area.removeFromTop(28);
    compileBtn.setBounds(topBar.removeFromRight(186));
    topBar.removeFromRight(6);
    sidebarToggleBtn.setBounds(topBar.removeFromRight(62));
    topBar.removeFromRight(6);
    autoRunToggle.setBounds(topBar.removeFromRight(92));
    topBar.removeFromRight(8);

    fontPlusBtn.setBounds(topBar.removeFromRight(30));
    fontMinusBtn.setBounds(topBar.removeFromRight(30));
    findToggleBtn.setBounds(topBar.removeFromRight(46));
    formatBtn.setBounds(topBar.removeFromRight(56));
    topBar.removeFromRight(8);

    saveFileBtn.setBounds(topBar.removeFromRight(48));
    loadFileBtn.setBounds(topBar.removeFromRight(48));
    newBtn.setBounds(topBar.removeFromRight(44));
    topBar.removeFromRight(8);

    titleLabel.setBounds(topBar.removeFromLeft(142));
    topBar.removeFromLeft(6);
    examplesBtn.setBounds(topBar.withWidth(juce::jmin(210, topBar.getWidth())));

    area.removeFromTop(10);

    // 2. Bottom Status Bar
    auto bottomBar = area.removeFromBottom(26);
    telemetryLabel.setBounds(bottomBar.removeFromRight(330).reduced(6, 0));
    statusBanner.setBounds(bottomBar.reduced(6, 0));

    area.removeFromBottom(8);

    // 3. Right IDE Sidebar (Live Test Bench + API/Snippets)
    for (auto& r : benchRows)
    {
        r.nameLabel.setVisible(showSidebar);
        r.slider.setVisible(showSidebar);
    }
    benchHeaderLabel.setVisible(showSidebar);
    apiHeaderLabel.setVisible(showSidebar);
    apiSearchBox.setVisible(showSidebar);
    apiListBox.setVisible(showSidebar);
    apiDetailLabel.setVisible(showSidebar);
    insertSnippetBtn.setVisible(showSidebar);

    if (showSidebar)
    {
        auto side = area.removeFromRight(268).reduced(10, 8);
        area.removeFromRight(10);

        benchHeaderLabel.setBounds(side.removeFromTop(16));
        side.removeFromTop(4);

        for (auto& r : benchRows)
        {
            auto rowArea = side.removeFromTop(22);
            r.nameLabel.setBounds(rowArea.removeFromLeft(82));
            r.slider.setBounds(rowArea);
            side.removeFromTop(3);
        }

        side.removeFromTop(8);
        apiHeaderLabel.setBounds(side.removeFromTop(16));
        side.removeFromTop(4);
        apiSearchBox.setBounds(side.removeFromTop(24));
        side.removeFromTop(6);

        insertSnippetBtn.setBounds(side.removeFromBottom(26));
        side.removeFromBottom(6);
        apiDetailLabel.setBounds(side.removeFromBottom(52));
        side.removeFromBottom(6);

        apiListBox.setBounds(side);
    }

    // 4. Optional Find & Replace Bar
    if (findBarVisible)
    {
        auto fb = area.removeFromTop(26);
        closeFindBtn.setBounds(fb.removeFromRight(26));
        fb.removeFromRight(4);
        caseSensitiveToggle.setBounds(fb.removeFromRight(44));
        fb.removeFromRight(4);
        replaceAllBtn.setBounds(fb.removeFromRight(38));
        fb.removeFromRight(4);
        replaceBtn.setBounds(fb.removeFromRight(62));
        fb.removeFromRight(6);

        const int halfW = std::max(80, (fb.getWidth() - 62) / 2);
        findInput.setBounds(fb.removeFromLeft(halfW));
        fb.removeFromLeft(4);
        findPrevBtn.setBounds(fb.removeFromLeft(24));
        fb.removeFromLeft(2);
        findNextBtn.setBounds(fb.removeFromLeft(24));
        fb.removeFromLeft(6);
        replaceInput.setBounds(fb);

        area.removeFromTop(6);
    }

    // 5. Main Code Editor
    if (codeEditor != nullptr)
        codeEditor->setBounds(area);
}

void WaveScriptEditorDialog::showDialog(
    juce::Component* parentComponent,
    std::shared_ptr<RackScriptDSP> targetEffect,
    std::function<void()> onScriptAppliedCallback)
{
    auto* content = new WaveScriptEditorDialog(std::move(targetEffect), std::move(onScriptAppliedCallback));

    juce::DialogWindow::LaunchOptions opts;
    opts.content.setOwned(content);
    opts.dialogTitle = "WaveScript DSP IDE - Real-Time Audio Scripting";
    opts.dialogBackgroundColour = OpenWavLookAndFeel::bgDark;
    opts.escapeKeyTriggersCloseButton = true;
    opts.useNativeTitleBar = true;
    opts.resizable = true;
    opts.componentToCentreAround = parentComponent;

    if (auto* dw = opts.launchAsync())
        dw->setResizeLimits(760, 500, 1800, 1300);
}

} // namespace openwav
