#include "WaveScriptDSP.h"

namespace openwav
{

const std::vector<WaveScriptCompiler::FactoryPreset>& WaveScriptCompiler::getFactoryPresets()
{
    static const std::vector<FactoryPreset> presets = {
        // =====================================================================
        //  1. SATURATION, TUBE & WAVESHAPING (10)
        // =====================================================================
        {
            "Saturation & Tube",
            "Tube Foldback Saturator",
R"WS(// @name Tube Foldback Saturator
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

tubeL = tanh(xL + 0.14 * xL * xL) - 0.08;
tubeR = tanh(xR + 0.14 * xR * xR) - 0.08;
foldL = sin(xL * (1.0 + foldAmt * 2.2));
foldR = sin(xR * (1.0 + foldAmt * 2.2));

satL = dcblock(0, mix(tubeL, foldL, foldAmt));
satR = dcblock(1, mix(tubeR, foldR, foldAmt));

outL = svfLp(0, satL, p3, 0.75) * trim;
outR = svfLp(1, satR, p3, 0.75) * trim;
)WS"
        },
        {
            "Saturation & Tube",
            "Tape Hysteresis Warmth",
R"WS(// @name Tape Hysteresis Warmth
// @param p1 "Input" 0 20 7.5 " dB"
// @param p2 "Head Bump" 0 9 3.5 " dB"
// @param p3 "Speed Tone" 2500 18000 11500 " Hz"
// @param p4 "Output" -15 6 -1.5 " dB"

@init
magL = 0;
magR = 0;

@block
drv = db2gain(p1);
bumpGain = db2gain(p2) - 1.0;
outGain = db2gain(p4);

@sample
// Simplified magnetic hysteresis memory loop + head bump at 72 Hz
xL = inL * drv + 0.18 * magL;
xR = inR * drv + 0.18 * magR;
magL = tanh(xL);
magR = tanh(xR);

bumpL = magL + svfPeak(0, magL, 72.0, 1.4) * bumpGain;
bumpR = magR + svfPeak(1, magR, 72.0, 1.4) * bumpGain;

outL = onepole(0, dcblock(0, bumpL), p3) * outGain;
outR = onepole(1, dcblock(1, bumpR), p3) * outGain;
)WS"
        },
        {
            "Saturation & Tube",
            "Class-A Console Transformer",
R"WS(// @name Class-A Console Transformer
// @param p1 "Iron Drive" 0 18 6.0 " dB"
// @param p2 "Asymmetry" 0 100 35 "%"
// @param p3 "Sub Weight" 30 160 85 " Hz"
// @param p4 "Sheen" -6 9 2.5 " dB"

@block
gainIn = db2gain(p1);
asym = p2 * 0.0025;
sheenGain = db2gain(p4) - 1.0;

@sample
// Low frequencies saturate transformer core harder than highs
lfL = onepole(0, inL, p3);
lfR = onepole(1, inR, p3);
coreL = tanh((inL + lfL * 0.65) * gainIn + asym) - asym;
coreR = tanh((inR + lfR * 0.65) * gainIn + asym) - asym;

cleanL = dcblock(0, coreL);
cleanR = dcblock(1, coreR);

airL = svfHp(0, cleanL, 7500.0, 0.707) * sheenGain;
airR = svfHp(1, cleanR, 7500.0, 0.707) * sheenGain;

outL = softclip(cleanL + airL);
outR = softclip(cleanR + airR);
)WS"
        },
        {
            "Saturation & Tube",
            "West-Coast Buchla Wavefolder",
R"WS(// @name West-Coast Buchla Wavefolder
// @param p1 "Timbre" 1.0 10.0 3.4 "x"
// @param p2 "Symmetry" -50 50 12 "%"
// @param p3 "Stages" 0 100 55 "%"
// @param p4 "Lowpass" 300 16000 6500 " Hz"

@block
sym = p2 * 0.006;
stageMix = p3 * 0.01;

@sample
xL = inL * p1 + sym;
xR = inR * p1 - sym;

f1L = sin(xL * 1.5707963);
f1R = sin(xR * 1.5707963);
f2L = sin(f1L * 2.6 + xL * 0.5);
f2R = sin(f1R * 2.6 + xR * 0.5);

yL = dcblock(0, mix(f1L, f2L, stageMix));
yR = dcblock(1, mix(f1R, f2R, stageMix));

outL = svfLp(0, yL, p4, 0.9) * 0.75;
outR = svfLp(1, yR, p4, 0.9) * 0.75;
)WS"
        },
        {
            "Saturation & Tube",
            "Germanium Fuzz Pedal",
R"WS(// @name Germanium Fuzz Pedal
// @param p1 "Fuzz" 6 36 22 " dB"
// @param p2 "Bias Gate" 0 100 28 "%"
// @param p3 "Tone Tilt" 0 100 52 "%"
// @param p4 "Level" -18 6 -3 " dB"

@block
fuzzGain = db2gain(p1);
bias = p2 * 0.004;
tilt = p3 * 0.01;
lvl = db2gain(p4);

@sample
hpL = svfHp(0, inL, 95.0, 0.7);
hpR = svfHp(1, inR, 95.0, 0.7);

dL = hpL * fuzzGain + bias;
dR = hpR * fuzzGain + bias;
clipL = (dL >= 0) ? tanh(dL * 1.6) : (softclip(dL * 0.85) * 0.8);
clipR = (dR >= 0) ? tanh(dR * 1.6) : (softclip(dR * 0.85) * 0.8);

darkL = svfLp(2, dcblock(0, clipL), 950.0, 0.8);
darkR = svfLp(3, dcblock(1, clipR), 950.0, 0.8);
brightL = svfHp(4, clipL, 1250.0, 0.9);
brightR = svfHp(5, clipR, 1250.0, 0.9);

outL = svfLp(6, mix(darkL, brightL, tilt), 6200.0, 0.75) * lvl;
outR = svfLp(7, mix(darkR, brightR, tilt), 6200.0, 0.75) * lvl;
)WS"
        },
        {
            "Saturation & Tube",
            "Chebyshev Harmonic Exciter",
R"WS(// @name Chebyshev Harmonic Exciter
// @param p1 "2nd Warmth" 0 100 40 "%"
// @param p2 "3rd Bite" 0 100 35 "%"
// @param p3 "5th Sparkle" 0 100 20 "%"
// @param p4 "Crossover" 800 8000 2600 " Hz"

@block
g2 = p1 * 0.0045;
g3 = p2 * 0.0040;
g5 = p3 * 0.0025;

@sample
hiL = clamp(svfHp(0, inL, p4, 0.707) * 2.2, -1.0, 1.0);
hiR = clamp(svfHp(1, inR, p4, 0.707) * 2.2, -1.0, 1.0);

// Chebyshev polynomials T2(x), T3(x), T5(x)
x2L = hiL * hiL;
t2L = 2.0 * x2L - 1.0;
t3L = hiL * (4.0 * x2L - 3.0);
t5L = hiL * (16.0 * x2L * x2L - 20.0 * x2L + 5.0);

x2R = hiR * hiR;
t2R = 2.0 * x2R - 1.0;
t3R = hiR * (4.0 * x2R - 3.0);
t5R = hiR * (16.0 * x2R * x2R - 20.0 * x2R + 5.0);

harmL = dcblock(0, t2L * g2 + t3L * g3 + t5L * g5);
harmR = dcblock(1, t2R * g2 + t3R * g3 + t5R * g5);

outL = softclip(inL + harmL);
outR = softclip(inR + harmR);
)WS"
        },
        {
            "Saturation & Tube",
            "Multiband Bass/Top Overdrive",
R"WS(// @name Multiband Bass/Top Overdrive
// @param p1 "Split Freq" 80 500 210 " Hz"
// @param p2 "Sub Tight" 0 12 3.0 " dB"
// @param p3 "Top Crunch" 0 30 14.0 " dB"
// @param p4 "Cabinet Cut" 2500 16000 7200 " Hz"

@block
subDrv = db2gain(p2);
topDrv = db2gain(p3);

@sample
lowL = svfLp(0, inL, p1, 0.707);
lowR = svfLp(1, inR, p1, 0.707);
hiL  = svfHp(2, inL, p1, 0.707);
hiR  = svfHp(3, inR, p1, 0.707);

monoSub = softclip(0.5 * (lowL + lowR) * subDrv);
gritL = svfLp(4, tanh(hiL * topDrv), p4, 0.85) * 0.7;
gritR = svfLp(5, tanh(hiR * topDrv), p4, 0.85) * 0.7;

outL = monoSub + gritL;
outR = monoSub + gritR;
)WS"
        },
        {
            "Saturation & Tube",
            "Soft-Knee Mastering Clipper",
R"WS(// @name Soft-Knee Mastering Clipper
// @param p1 "Push" 0 15 4.5 " dB"
// @param p2 "Ceiling" -12 0 -0.3 " dB"
// @param p3 "Knee Soft" 0 100 45 "%"
// @param p4 "DC Filter" 0 1 1 ""

@block
push = db2gain(p1);
ceilLin = db2gain(p2);
invCeil = 1.0 / max(0.05, ceilLin);
softAmt = p3 * 0.01;

@sample
xL = (inL * push) * invCeil;
xR = (inR * push) * invCeil;

hardL = clamp(xL, -1.0, 1.0);
hardR = clamp(xR, -1.0, 1.0);
cubicL = hardL - (hardL * hardL * hardL) * 0.333333;
cubicR = hardR - (hardR * hardR * hardR) * 0.333333;

yL = mix(hardL, cubicL * 1.48, softAmt) * ceilLin;
yR = mix(hardR, cubicR * 1.48, softAmt) * ceilLin;

outL = (p4 >= 0.5) ? dcblock(0, yL) : yL;
outR = (p4 >= 0.5) ? dcblock(1, yR) : yR;
)WS"
        },
        {
            "Saturation & Tube",
            "Rectifier Octave Fuzz",
R"WS(// @name Rectifier Octave Fuzz
// @param p1 "Gain" 6 36 20 " dB"
// @param p2 "Octave Blend" 0 100 65 "%"
// @param p3 "Resonance" 0.7 6.0 1.8 ""
// @param p4 "Tone" 500 10000 3200 " Hz"

@block
drv = db2gain(p1);
octMix = p2 * 0.01;

@sample
xL = tanh(inL * drv);
xR = tanh(inR * drv);

// Full-wave analog diode bridge rectification doubles fundamental pitch
rectL = dcblock(0, abs(xL) * 1.75);
rectR = dcblock(1, abs(xR) * 1.75);

blendL = mix(xL, rectL, octMix);
blendR = mix(xR, rectR, octMix);

outL = svfLp(0, blendL, p4, p3) * 0.65;
outR = svfLp(1, blendR, p4, p3) * 0.65;
)WS"
        },
        {
            "Saturation & Tube",
            "Cold Digital Hard-Shaper",
R"WS(// @name Cold Digital Hard-Shaper
// @param p1 "Pre-Gain" 0 30 14 " dB"
// @param p2 "Quant Steps" 2 64 12 ""
// @param p3 "Fold Edge" 0 100 40 "%"
// @param p4 "Post Cutoff" 400 16000 5400 " Hz"

@block
pre = db2gain(p1);
steps = max(2.0, round(p2));
edge = p3 * 0.01;

@sample
xL = inL * pre;
xR = inR * pre;

qL = round(clamp(xL, -1.5, 1.5) * steps) / steps;
qR = round(clamp(xR, -1.5, 1.5) * steps) / steps;
wL = wrap(xL, -1.0, 1.0);
wR = wrap(xR, -1.0, 1.0);

outL = svfLp(0, mix(qL, wL, edge), p4, 1.2) * 0.75;
outR = svfLp(1, mix(qR, wR, edge), p4, 1.2) * 0.75;
)WS"
        },

        // =====================================================================
        //  2. ANALOG & VOCAL FILTERS (10)
        // =====================================================================
        {
            "Analog & Vocal Filters",
            "Acid Envelope SVF Filter",
R"WS(// @name Acid Envelope SVF Filter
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
)WS"
        },
        {
            "Analog & Vocal Filters",
            "Vowel Formant Morph (A-E-I-O-U)",
R"WS(// @name Vowel Formant Morph (A-E-I-O-U)
// @param p1 "Vowel (A..U)" 0 4 0.8 ""
// @param p2 "Gender Shift" -12 12 0 " st"
// @param p3 "Formant Q" 2.0 16.0 7.5 ""
// @param p4 "Env Sweep" -2 2 0.6 ""

@block
shift = pow(2.0, p2 / 12.0);

@sample
env = envFollow(0, 0.5 * (abs(inL) + abs(inR)), 8.0, 140.0);
v = clamp(p1 + env * p4 * 2.5, 0.0, 4.0);

// Smoothly interpolate F1, F2, F3 across A(0), E(1), I(2), O(3), U(4)
f1 = (v < 1.0) ? mix(730.0, 530.0, v)
   : (v < 2.0) ? mix(530.0, 270.0, v - 1.0)
   : (v < 3.0) ? mix(270.0, 570.0, v - 2.0)
               : mix(570.0, 300.0, v - 3.0);

f2 = (v < 1.0) ? mix(1090.0, 1840.0, v)
   : (v < 2.0) ? mix(1840.0, 2290.0, v - 1.0)
   : (v < 3.0) ? mix(2290.0, 840.0, v - 2.0)
               : mix(840.0, 870.0, v - 3.0);

f3 = (v < 2.0) ? mix(2440.0, 3010.0, v * 0.5) : mix(3010.0, 2240.0, (v - 2.0) * 0.5);

sL = tanh(inL * 1.8);
sR = tanh(inR * 1.8);

yL = svfPeak(0, sL, f1 * shift, p3) * 1.1 + svfPeak(1, sL, f2 * shift, p3 * 1.15) * 0.9 + svfPeak(2, sL, f3 * shift, p3 * 1.2) * 0.55;
yR = svfPeak(3, sR, f1 * shift, p3) * 1.1 + svfPeak(4, sR, f2 * shift, p3 * 1.15) * 0.9 + svfPeak(5, sR, f3 * shift, p3 * 1.2) * 0.55;

outL = softclip(yL * 1.4);
outR = softclip(yR * 1.4);
)WS"
        },
        {
            "Analog & Vocal Filters",
            "Talking Wah Pedal",
R"WS(// @name Talking Wah Pedal
// @param p1 "Pedal Pos" 0 100 35 "%"
// @param p2 "Touch Sens" 0 100 60 "%"
// @param p3 "Throat Q" 1.5 14.0 6.2 ""
// @param p4 "Growl" 0 18 5.0 " dB"

@block
drv = db2gain(p4);
basePos = p1 * 0.01;
sens = p2 * 0.022;

@sample
env = envFollow(0, 0.5 * (abs(inL) + abs(inR)), 4.0, 110.0);
pos = clamp(basePos + env * sens, 0.0, 1.0);

fLow  = mix(320.0, 980.0, pos);
fHigh = mix(780.0, 2650.0, pos);

xL = tanh(inL * drv);
xR = tanh(inR * drv);

outL = softclip((svfBp(0, xL, fLow, p3) + svfBp(1, xL, fHigh, p3 * 0.9) * 0.85) * 2.2);
outR = softclip((svfBp(2, xR, fLow, p3) + svfBp(3, xR, fHigh, p3 * 0.9) * 0.85) * 2.2);
)WS"
        },
        {
            "Analog & Vocal Filters",
            "Dual-Peak Resonant Twin Filter",
R"WS(// @name Dual-Peak Resonant Twin Filter
// @param p1 "Base Freq" 80 8000 720 " Hz"
// @param p2 "Twin Offset" -24 24 7.0 " st"
// @param p3 "Resonance" 0.8 16.0 5.0 ""
// @param p4 "Stereo Spread" 0 100 45 "%"

@block
ratio2 = pow(2.0, p2 / 12.0);
spread = 1.0 + (p4 * 0.01) * 0.18;

@sample
fc1 = clamp(p1, 40.0, 16000.0);
fc2 = clamp(p1 * ratio2, 40.0, 16000.0);

xL = tanh(inL * 1.6);
xR = tanh(inR * 1.6);

aL = svfLp(0, xL, fc1, p3);
bL = svfBp(1, xL, fc2 / spread, p3);
aR = svfLp(2, xR, fc1 * spread, p3);
bR = svfBp(3, xR, fc2, p3);

outL = softclip(aL * 0.75 + bL * 0.85);
outR = softclip(aR * 0.75 + bR * 0.85);
)WS"
        },
        {
            "Analog & Vocal Filters",
            "24dB Ladder Lowpass Drive",
R"WS(// @name 24dB Ladder Lowpass Drive
// @param p1 "Cutoff" 40 16000 1250 " Hz"
// @param p2 "Resonance" 0.5 10.0 2.8 ""
// @param p3 "Ladder Drive" 0 24 8.0 " dB"
// @param p4 "Bass Comp" 0 100 65 "%"

@block
drv = db2gain(p3);
comp = p4 * 0.01;
qStage = sqrt(p2);

@sample
subL = onepole(0, inL, 140.0) * comp * (p2 * 0.12);
subR = onepole(1, inR, 140.0) * comp * (p2 * 0.12);

s1L = tanh(svfLp(0, (inL + subL) * drv, p1, qStage));
s1R = tanh(svfLp(1, (inR + subR) * drv, p1, qStage));

outL = svfLp(2, s1L, p1, qStage);
outR = svfLp(3, s1R, p1, qStage);
)WS"
        },
        {
            "Analog & Vocal Filters",
            "DJ Isolator Tilt Filter",
R"WS(// @name DJ Isolator Tilt Filter
// @param p1 "DJ Sweep" -100 100 0 "%"
// @param p2 "Resonance" 0.6 8.0 1.9 ""
// @param p3 "Edge Drive" 0 12 3.0 " dB"
// @param p4 "Stereo Skew" 0 40 8 "%"

@block
norm = p1 * 0.01;
drv = db2gain(p3);
skew = 1.0 + p4 * 0.005;

@sample
xL = tanh(inL * drv);
xR = tanh(inR * drv);

if (norm < -0.02) {
    t = clamp(1.0 + norm, 0.0, 1.0);
    fc = 55.0 * pow(320.0, t);
    outL = svfLp(0, xL, fc, p2);
    outR = svfLp(1, xR, fc * skew, p2);
} else if (norm > 0.02) {
    t = clamp(norm, 0.0, 1.0);
    fc = 25.0 * pow(420.0, t);
    outL = svfHp(2, xL, fc * skew, p2);
    outR = svfHp(3, xR, fc, p2);
} else {
    outL = xL;
    outR = xR;
}
)WS"
        },
        {
            "Analog & Vocal Filters",
            "LFO Tempo-Feel Wobble Filter",
R"WS(// @name LFO Tempo-Feel Wobble Filter
// @param p1 "Rate" 0.2 16.0 3.2 " Hz"
// @param p2 "Base Freq" 50 3000 180 " Hz"
// @param p3 "Wobble Span" 100 10000 3600 " Hz"
// @param p4 "Resonance" 0.7 12.0 4.2 ""

@sample
lfo = 0.5 + 0.5 * lfoSin(0, p1);
shaped = lfo * lfo;
fc = clamp(p2 + shaped * p3, 45.0, 17500.0);

outL = softclip(svfLp(0, tanh(inL * 1.9), fc, p4));
outR = softclip(svfLp(1, tanh(inR * 1.9), fc * 1.04, p4));
)WS"
        },
        {
            "Analog & Vocal Filters",
            "Sample & Hold Stepped Filter",
R"WS(// @name Sample & Hold Stepped Filter
// @param p1 "Step Rate" 0.5 24.0 7.5 " Hz"
// @param p2 "Center Freq" 120 6000 950 " Hz"
// @param p3 "Rand Range" 0 48 24 " st"
// @param p4 "Resonance" 1.0 16.0 6.5 ""

@init
prevPh = 1.0;
heldSemiL = 0.0;
heldSemiR = 0.0;

@sample
ph = phasor(0, p1);
if (ph < prevPh) {
    heldSemiL = rand() * p3 * 0.5;
    heldSemiR = rand() * p3 * 0.5;
}
prevPh = ph;

fcL = onepole(0, clamp(p2 * pow(2.0, heldSemiL / 12.0), 60.0, 15000.0), 120.0);
fcR = onepole(1, clamp(p2 * pow(2.0, heldSemiR / 12.0), 60.0, 15000.0), 120.0);

outL = softclip(svfLp(0, inL * 1.4, fcL, p4));
outR = softclip(svfLp(1, inR * 1.4, fcR, p4));
)WS"
        },
        {
            "Analog & Vocal Filters",
            "Notch Phase Comb Sculptor",
R"WS(// @name Notch Phase Comb Sculptor
// @param p1 "Center" 150 6000 1100 " Hz"
// @param p2 "Sweep Rate" 0.05 4.0 0.42 " Hz"
// @param p3 "Sweep Oct" 0.1 3.0 1.6 " oct"
// @param p4 "Notch Q" 0.5 10.0 2.2 ""

@sample
mL = lfoTri(0, p2) * p3;
mR = -mL;

f1L = clamp(p1 * pow(2.0, mL), 50.0, 16000.0);
f2L = clamp(f1L * 2.15, 80.0, 17500.0);
f1R = clamp(p1 * pow(2.0, mR), 50.0, 16000.0);
f2R = clamp(f1R * 2.15, 80.0, 17500.0);

outL = svfNotch(1, svfNotch(0, inL, f1L, p4), f2L, p4);
outR = svfNotch(3, svfNotch(2, inR, f1R, p4), f2R, p4);
)WS"
        },
        {
            "Analog & Vocal Filters",
            "Sub-Boom Resonator Boost",
R"WS(// @name Sub-Boom Resonator Boost
// @param p1 "Sub Tune" 32 110 55 " Hz"
// @param p2 "Boom Gain" 0 18 8.5 " dB"
// @param p3 "Tightness Q" 1.2 10.0 3.8 ""
// @param p4 "Mud Cut" 0 100 35 "%"

@block
boomAmt = db2gain(p2) - 1.0;
mudAmt = p4 * 0.007;

@sample
monoLow = 0.5 * (inL + inR);
boom = tanh(svfPeak(0, monoLow, p1, p3) * boomAmt * 1.3);

mudL = svfPeak(1, inL, p1 * 3.8, 1.4) * mudAmt;
mudR = svfPeak(2, inR, p1 * 3.8, 1.4) * mudAmt;

outL = softclip(inL - mudL + boom);
outR = softclip(inR - mudR + boom);
)WS"
        },

        // =====================================================================
        //  3. DELAYS & RHYTHMIC ECHOES (10)
        // =====================================================================
        {
            "Delays & Echoes",
            "Ping-Pong Mod Delay",
R"WS(// @name Ping-Pong Mod Delay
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

dampL = onepole(0, inL + tapR * fb, p4);
dampR = onepole(1, inR + tapL * fb, p4);

delayWrite(0, softclip(dampL));
delayWrite(1, softclip(dampR));

outL = tapL;
outR = tapR;
)WS"
        },
        {
            "Delays & Echoes",
            "BBD Bucket-Brigade Analog Delay",
R"WS(// @name BBD Bucket-Brigade Analog Delay
// @param p1 "Delay Time" 25 650 280 " ms"
// @param p2 "Regen" 0 95 55 "%"
// @param p3 "Clock Dark" 800 7000 2600 " Hz"
// @param p4 "Chorus Drift" 0 100 40 "%"

@block
dSamp = (p1 * 0.001) * sr;
fb = p2 * 0.01;
drift = (p4 * 0.01) * (0.0022 * sr);

@sample
// Compander pre-emphasis + warm dark BBD chip rolloff
wobL = lfoTri(0, 0.48) * drift;
wobR = lfoTri(1, 0.53) * drift;

rdL = delayRead(0, dSamp + wobL);
rdR = delayRead(1, dSamp * 1.03 - wobR);

bbdL = svfLp(0, tanh((inL + rdL * fb) * 1.35) + rand() * 0.0004, p3, 0.85);
bbdR = svfLp(1, tanh((inR + rdR * fb) * 1.35) + rand() * 0.0004, p3, 0.85);

delayWrite(0, dcblock(0, bbdL));
delayWrite(1, dcblock(1, bbdR));

outL = rdL;
outR = rdR;
)WS"
        },
        {
            "Delays & Echoes",
            "Dub Reggae Siren Tape Echo",
R"WS(// @name Dub Reggae Siren Tape Echo
// @param p1 "Tape Speed" 60 850 375 " ms"
// @param p2 "Runaway FB" 0 112 78 "%"
// @param p3 "Filter Sweep" 250 4500 1150 " Hz"
// @param p4 "Tape Grit" 0 18 7.5 " dB"

@block
targetSamp = (p1 * 0.001) * sr;
fb = p2 * 0.01;
grit = db2gain(p4);

@sample
// Slew-smoothed delay time gives authentic tape pitch bends when tweaked!
smoothSamp = onepole(0, targetSamp, 4.5);
flutter = lfoSin(0, 3.8) * (0.0006 * sr);

echoL = delayRead(0, smoothSamp + flutter);
echoR = delayRead(1, smoothSamp * 0.6667 - flutter);

bpL = svfBp(0, inL + echoR * fb, p3, 1.35);
bpR = svfBp(1, inR + echoL * fb, p3 * 1.12, 1.35);

delayWrite(0, tanh(bpL * grit) * 0.88);
delayWrite(1, tanh(bpR * grit) * 0.88);

outL = echoL;
outR = echoR;
)WS"
        },
        {
            "Delays & Echoes",
            "Golden Ratio Multi-Tap Cluster",
R"WS(// @name Golden Ratio Multi-Tap Cluster
// @param p1 "Cluster Span" 40 900 420 " ms"
// @param p2 "Feedback" 0 85 38 "%"
// @param p3 "Tone" 800 16000 7500 " Hz"
// @param p4 "Diffusion" 0 70 35 "%"

@block
span = (p1 * 0.001) * sr;
fb = p2 * 0.01;
diffG = p4 * 0.01;

@sample
// Golden ratio taps: 0.236, 0.382, 0.618, 0.786, 1.000, 1.272
t1 = delayRead(0, span * 0.236);
t2 = delayRead(1, span * 0.382);
t3 = delayRead(0, span * 0.618);
t4 = delayRead(1, span * 0.786);
t5 = delayRead(0, span * 1.000);
t6 = delayRead(1, span * 1.272);

sumL = t1 * 0.75 + t3 * 0.6 + t5 * 0.45;
sumR = t2 * 0.75 + t4 * 0.6 + t6 * 0.45;

delayWrite(0, onepole(0, inL + t6 * fb, p3));
delayWrite(1, onepole(1, inR + t5 * fb, p3));

outL = allpassDelay(2, sumL, 0.0073 * sr, diffG);
outR = allpassDelay(3, sumR, 0.0089 * sr, diffG);
)WS"
        },
        {
            "Delays & Echoes",
            "Ducking Vocal/Lead Delay",
R"WS(// @name Ducking Vocal/Lead Delay
// @param p1 "Time" 50 900 360 " ms"
// @param p2 "Feedback" 0 88 45 "%"
// @param p3 "Duck Amount" 0 100 75 "%"
// @param p4 "Release" 40 800 240 " ms"

@block
dSamp = (p1 * 0.001) * sr;
fb = p2 * 0.01;
duckStrength = p3 * 0.01;

@sample
det = envFollow(0, 0.5 * (abs(inL) + abs(inR)), 2.0, p4);
duckGain = clamp(1.0 - det * duckStrength * 4.5, 0.08, 1.0);

tapL = delayRead(0, dSamp);
tapR = delayRead(1, dSamp * 0.75);

delayWrite(0, onepole(0, inL + tapR * fb, 5500.0));
delayWrite(1, onepole(1, inR + tapL * fb, 5500.0));

outL = inL + tapL * duckGain * 0.65;
outR = inR + tapR * duckGain * 0.65;
)WS"
        },
        {
            "Delays & Echoes",
            "Slapback Rockabilly Sun Studio",
R"WS(// @name Slapback Rockabilly Sun Studio
// @param p1 "Head A" 35 180 78 " ms"
// @param p2 "Head B Ratio" 1.0 2.0 1.38 "x"
// @param p3 "Tape Drive" 0 18 8.0 " dB"
// @param p4 "Hi-Cut" 1500 10000 4200 " Hz"

@block
dA = (p1 * 0.001) * sr;
dB = dA * p2;
drv = db2gain(p3);

@sample
sL = tanh(inL * drv);
sR = tanh(inR * drv);
delayWrite(0, sL);
delayWrite(1, sR);

slapL = svfHp(0, svfLp(2, delayRead(0, dA), p4, 0.8), 160.0, 0.7);
slapR = svfHp(1, svfLp(3, delayRead(1, dB), p4, 0.8), 160.0, 0.7);

outL = inL * 0.75 + slapL * 0.7;
outR = inR * 0.75 + slapR * 0.7;
)WS"
        },
        {
            "Delays & Echoes",
            "Filtered Bandpass Dub Matrix",
R"WS(// @name Filtered Bandpass Dub Matrix
// @param p1 "Left Time" 40 900 290 " ms"
// @param p2 "Right Time" 40 900 435 " ms"
// @param p3 "Feedback" 0 92 62 "%"
// @param p4 "Resonance" 0.8 8.0 2.6 ""

@block
dL = (p1 * 0.001) * sr;
dR = (p2 * 0.001) * sr;
fb = p3 * 0.01;

@sample
sweep = 900.0 + lfoSin(0, 0.28) * 650.0;
tL = delayRead(0, dL);
tR = delayRead(1, dR);

fL = svfBp(0, inL + (tL * 0.4 + tR * 0.6) * fb, sweep, p4);
fR = svfBp(1, inR + (tR * 0.4 + tL * 0.6) * fb, sweep * 1.25, p4);

delayWrite(0, softclip(fL * 1.5));
delayWrite(1, softclip(fR * 1.5));

outL = tL;
outR = tR;
)WS"
        },
        {
            "Delays & Echoes",
            "Swelling Reverse-Feel Bloom Echo",
R"WS(// @name Swelling Reverse-Feel Bloom Echo
// @param p1 "Bloom Time" 80 850 380 " ms"
// @param p2 "Sustain" 0 90 58 "%"
// @param p3 "Swell Speed" 30 600 220 " ms"
// @param p4 "Warmth" 1200 12000 5200 " Hz"

@block
tBase = (p1 * 0.001) * sr;
fb = p2 * 0.01;

@sample
// Transient detector ducks attack so multi-allpass diffused tail swells in smoothly
fast = envFollow(0, 0.5 * (abs(inL) + abs(inR)), 1.0, 35.0);
slow = envFollow(1, 0.5 * (abs(inL) + abs(inR)), p3, 350.0);
swellEnv = clamp(1.0 - max(0.0, fast - slow) * 6.0, 0.05, 1.0);

ap1L = allpassDelay(0, inL * swellEnv, tBase * 0.29, 0.68);
ap2L = allpassDelay(1, ap1L, tBase * 0.47, 0.68);
ap1R = allpassDelay(2, inR * swellEnv, tBase * 0.31, 0.68);
ap2R = allpassDelay(3, ap1R, tBase * 0.53, 0.68);

dL = delayRead(4, tBase);
dR = delayRead(5, tBase * 1.09);
delayWrite(4, onepole(0, ap2L + dR * fb, p4));
delayWrite(5, onepole(1, ap2R + dL * fb, p4));

outL = ap2L * 0.5 + dL * 0.85;
outR = ap2R * 0.5 + dR * 0.85;
)WS"
        },
        {
            "Delays & Echoes",
            "Haas Micro-Delay Doubler",
R"WS(// @name Haas Micro-Delay Doubler
// @param p1 "Haas Offset" 1.0 35.0 14.5 " ms"
// @param p2 "Micro Detune" 0 100 35 "%"
// @param p3 "Side Highpass" 40 600 180 " Hz"
// @param p4 "Width Mix" 0 100 75 "%"

@block
haasSamp = (p1 * 0.001) * sr;
detuneSamp = (p2 * 0.01) * (0.0014 * sr);
wMix = p4 * 0.01;

@sample
delayWrite(0, inL);
delayWrite(1, inR);

mL = 8.0 + (1.0 + lfoTri(0, 0.37)) * detuneSamp;
mR = haasSamp + (1.0 - lfoTri(1, 0.41)) * detuneSamp;

dblL = svfHp(0, delayRead(0, mL), p3, 0.707);
dblR = svfHp(1, delayRead(1, mR), p3, 0.707);

outL = mix(inL, dblL, wMix * 0.5);
outR = mix(inR, dblR, wMix);
)WS"
        },
        {
            "Delays & Echoes",
            "Stutter Glitch Buffer Repeater",
R"WS(// @name Stutter Glitch Buffer Repeater
// @param p1 "Slice Size" 12 220 68 " ms"
// @param p2 "Repeats FB" 0 96 78 "%"
// @param p3 "Filter Cutoff" 200 16000 4200 " Hz"
// @param p4 "Stereo Skew" 0.5 2.0 1.0 "x"

@block
sliceL = (p1 * 0.001) * sr;
sliceR = clamp(sliceL * p4, 64.0, sr * 0.5);
fb = p2 * 0.01;

@sample
rL = delayRead(0, sliceL);
rR = delayRead(1, sliceR);

delayWrite(0, softclip(inL * (1.0 - fb * 0.55) + rL * fb));
delayWrite(1, softclip(inR * (1.0 - fb * 0.55) + rR * fb));

outL = svfLp(0, rL, p3, 1.4);
outR = svfLp(1, rR, p3, 1.4);
)WS"
        },

        // =====================================================================
        //  4. ALGORITHMIC & CREATIVE REVERBS (10)
        // =====================================================================
        {
            "Algorithmic Reverbs",
            "Dattorro Lush Plate Reverb",
R"WS(// @name Dattorro Lush Plate Reverb
// @param p1 "Decay" 15 97 78 "%"
// @param p2 "Pre-Delay" 0 120 18 " ms"
// @param p3 "Damping" 1000 16000 6800 " Hz"
// @param p4 "Modulation" 0 100 40 "%"

@block
decay = p1 * 0.01;
preSamp = max(2.0, (p2 * 0.001) * sr);
modAmp = (p4 * 0.01) * (0.0012 * sr);

@sample
mono = 0.5 * (inL + inR);
delayWrite(0, mono);
pre = delayRead(0, preSamp);

// Input allpass diffusion cascade
d1 = allpassDelay(1, pre, 0.00477 * sr, 0.72);
d2 = allpassDelay(2, d1,  0.00359 * sr, 0.72);
d3 = allpassDelay(3, d2,  0.01273 * sr, 0.62);

// Figure-8 modulated stereo plate tank
tL = delayRead(4, 0.0672 * sr + lfoSin(0, 0.73) * modAmp);
tR = delayRead(5, 0.0893 * sr + lfoSin(1, 0.89) * modAmp);

apTankL = allpassDelay(6, d3 + onepole(0, tR, p3) * decay, 0.0297 * sr, -0.55);
apTankR = allpassDelay(7, d3 + onepole(1, tL, p3) * decay, 0.0358 * sr, -0.55);

delayWrite(4, softclip(apTankL));
delayWrite(5, softclip(apTankR));

outL = apTankL * 0.6 + tR * 0.5;
outR = apTankR * 0.6 + tL * 0.5;
)WS"
        },
        {
            "Algorithmic Reverbs",
            "4x4 FDN Concert Hall",
R"WS(// @name 4x4 FDN Concert Hall
// @param p1 "Hall Size" 40 160 100 "%"
// @param p2 "Decay" 20 97 82 "%"
// @param p3 "Air Absorb" 1200 15000 5800 " Hz"
// @param p4 "Chorus Mod" 0 100 32 "%"

@block
sz = p1 * 0.01;
fb = (p2 * 0.01) * 0.5; // 0.5 normalizes 4x4 orthogonal Hadamard matrix
mAmp = (p4 * 0.01) * (0.0011 * sr);

@sample
// Pre-diffuser
uL = allpassDelay(4, inL, 0.0079 * sr, 0.65);
uR = allpassDelay(5, inR, 0.0091 * sr, 0.65);

c0 = onepole(0, delayRead(0, 0.0373 * sr * sz + lfoSin(0, 0.51) * mAmp), p3);
c1 = onepole(1, delayRead(1, 0.0499 * sr * sz + lfoSin(1, 0.63) * mAmp), p3);
c2 = onepole(2, delayRead(2, 0.0641 * sr * sz - lfoSin(0, 0.51) * mAmp), p3);
c3 = onepole(3, delayRead(3, 0.0797 * sr * sz - lfoSin(1, 0.63) * mAmp), p3);

// 4x4 Hadamard orthogonal mixing matrix
s01 = c0 + c1; d01 = c0 - c1;
s23 = c2 + c3; d23 = c2 - c3;

delayWrite(0, softclip(uL + (s01 + s23) * fb));
delayWrite(1, softclip(uR + (d01 + d23) * fb));
delayWrite(2, softclip(uL + (s01 - s23) * fb));
delayWrite(3, softclip(uR + (d01 - d23) * fb));

outL = (c0 + c2) * 0.65;
outR = (c1 + c3) * 0.65;
)WS"
        },
        {
            "Algorithmic Reverbs",
            "Spring Tank Surf Reverb",
R"WS(// @name Spring Tank Surf Reverb
// @param p1 "Spring Dwell" 20 92 68 "%"
// @param p2 "Chirp Boing" 400 3500 1450 " Hz"
// @param p3 "Tank Tension" 25 85 52 " ms"
// @param p4 "Tone" 1200 10000 4600 " Hz"

@block
fb = p1 * 0.01;
lenA = (p3 * 0.001) * sr;
lenB = lenA * 1.137;

@sample
mono = tanh(0.5 * (inL + inR) * 1.5);
spA = delayRead(0, lenA + lfoSin(0, 2.3) * 6.0);
spB = delayRead(1, lenB - lfoSin(1, 2.9) * 6.0);

// Cascaded dispersive SVF allpasses create iconic metallic spring "drip/chirp"
dispA = svfAp(3, svfAp(2, svfAp(1, svfAp(0, mono + spB * fb, p2, 1.8), p2 * 1.15, 1.8), p2 * 0.85, 1.8), p2, 1.8);
dispB = svfAp(7, svfAp(6, svfAp(5, svfAp(4, mono + spA * fb, p2 * 1.08, 1.8), p2 * 1.25, 1.8), p2 * 0.9, 1.8), p2, 1.8);

delayWrite(0, svfHp(8, onepole(0, dispA, p4), 130.0, 0.7));
delayWrite(1, svfHp(9, onepole(1, dispB, p4), 130.0, 0.7));

outL = spA * 0.85 + spB * 0.25;
outR = spB * 0.85 + spA * 0.25;
)WS"
        },
        {
            "Algorithmic Reverbs",
            "80s Gated Drum Reverb",
R"WS(// @name 80s Gated Drum Reverb
// @param p1 "Room Density" 20 90 72 "%"
// @param p2 "Gate Thresh" -48 -6 -24 " dB"
// @param p3 "Gate Release" 15 450 85 " ms"
// @param p4 "Bright Snap" 1500 14000 7200 " Hz"

@block
dens = p1 * 0.0095;
thresh = db2gain(p2);

@sample
// Trigger gate detector from dry drum transient, apply chop to dense nonlinear room!
det = envFollow(0, 0.5 * (abs(inL) + abs(inR)), 0.5, p3);
rawGate = (det > thresh) ? 1.0 : 0.0;
gateEnv = envFollow(1, rawGate, 1.5, p3 * 0.45);

a1L = allpassDelay(0, inL, 0.0113 * sr, 0.7);
a2L = allpassDelay(1, a1L, 0.0239 * sr, 0.68);
a3L = allpassDelay(2, a2L + delayRead(6, 0.041 * sr) * dens, 0.0347 * sr, 0.65);

a1R = allpassDelay(3, inR, 0.0127 * sr, 0.7);
a2R = allpassDelay(4, a1R, 0.0263 * sr, 0.68);
a3R = allpassDelay(5, a2R + delayRead(7, 0.047 * sr) * dens, 0.0379 * sr, 0.65);

delayWrite(6, onepole(0, softclip(a3R), p4));
delayWrite(7, onepole(1, softclip(a3L), p4));

outL = a3L * gateEnv;
outR = a3R * gateEnv;
)WS"
        },
        {
            "Algorithmic Reverbs",
            "Octave-Up Shimmer Halo",
R"WS(// @name Octave-Up Shimmer Halo
// @param p1 "Decay" 30 96 84 "%"
// @param p2 "Shimmer +12st" 0 100 55 "%"
// @param p3 "Grain Window" 30 120 68 " ms"
// @param p4 "Velvet Tone" 1500 14000 6200 " Hz"

@block
dec = p1 * 0.01;
shim = p2 * 0.01;
winSamp = (p3 * 0.001) * sr;
rateHz = -1.0 / (p3 * 0.001); // -1.0x relative read drift = +2.0x pitch (+12st)!

@sample
phA = phasor(0, abs(rateHz));
phB = fract(phA + 0.5);
wA = 0.5 - 0.5 * cos(phA * twopi);
wB = 0.5 - 0.5 * cos(phB * twopi);

// Dual-grain +12st octave shifter inside feedback loop
tankL = delayRead(2, 0.071 * sr + lfoSin(1, 0.6) * 28.0);
tankR = delayRead(3, 0.083 * sr + lfoSin(2, 0.7) * 28.0);

delayWrite(0, 0.5 * (inL + inR) + 0.5 * (tankL + tankR) * shim);
oct = delayRead(0, (1.0 - phA) * winSamp + 4.0) * wA + delayRead(0, (1.0 - phB) * winSamp + 4.0) * wB;

diffL = allpassDelay(4, inL + oct * 0.45 + onepole(0, tankR, p4) * dec, 0.019 * sr, 0.65);
diffR = allpassDelay(5, inR + oct * 0.45 + onepole(1, tankL, p4) * dec, 0.023 * sr, 0.65);

delayWrite(2, softclip(diffL));
delayWrite(3, softclip(diffR));

outL = diffL;
outR = diffR;
)WS"
        },
        {
            "Algorithmic Reverbs",
            "Sub-Abyss Dark Drone Verb",
R"WS(// @name Sub-Abyss Dark Drone Verb
// @param p1 "Cavern Decay" 40 98 88 "%"
// @param p2 "Sub -12st" 0 100 50 "%"
// @param p3 "Darkness" 300 5000 1400 " Hz"
// @param p4 "Drift" 0 100 55 "%"

@block
dec = p1 * 0.01;
subAmt = p2 * 0.01;
winSamp = 0.085 * sr;
drift = (p4 * 0.01) * 55.0;

@sample
// +0.5x backward grain drift = 0.5x playback speed (-12 semitones sub-octave!)
phA = phasor(0, 0.5 / 0.085);
phB = fract(phA + 0.5);
wA = 0.5 - 0.5 * cos(phA * twopi);
wB = 0.5 - 0.5 * cos(phB * twopi);

delayWrite(0, 0.5 * (inL + inR));
subGrain = delayRead(0, phA * winSamp + 4.0) * wA + delayRead(0, phB * winSamp + 4.0) * wB;

tL = delayRead(2, 0.113 * sr + lfoSin(1, 0.31) * drift);
tR = delayRead(3, 0.137 * sr + lfoSin(2, 0.37) * drift);

dL = allpassDelay(4, inL * 0.5 + subGrain * subAmt + onepole(0, tR, p3) * dec, 0.031 * sr, 0.7);
dR = allpassDelay(5, inR * 0.5 + subGrain * subAmt + onepole(1, tL, p3) * dec, 0.037 * sr, 0.7);

delayWrite(2, softclip(dL));
delayWrite(3, softclip(dR));

outL = tL;
outR = tR;
)WS"
        },
        {
            "Algorithmic Reverbs",
            "Small Wooden Studio Room",
R"WS(// @name Small Wooden Studio Room
// @param p1 "Room Size" 30 150 85 "%"
// @param p2 "Wood Absorb" 1500 14000 5400 " Hz"
// @param p3 "Decay" 10 75 38 "%"
// @param p4 "Width" 0 150 110 "%"

@block
sz = p1 * 0.01;
fb = p3 * 0.008;
w = p4 * 0.01;

@sample
erL = allpassDelay(0, inL, 0.0043 * sr * sz, 0.55);
erR = allpassDelay(1, inR, 0.0057 * sr * sz, 0.55);

c1 = delayRead(2, 0.0149 * sr * sz);
c2 = delayRead(3, 0.0193 * sr * sz);
c3 = delayRead(4, 0.0241 * sr * sz);
c4 = delayRead(5, 0.0293 * sr * sz);

delayWrite(2, onepole(0, erL + c4 * fb, p2));
delayWrite(3, onepole(1, erR + c3 * fb, p2));
delayWrite(4, onepole(2, erL + c2 * fb, p2));
delayWrite(5, onepole(3, erR + c1 * fb, p2));

rawL = (c1 + c3) * 0.6;
rawR = (c2 + c4) * 0.6;
mid = 0.5 * (rawL + rawR);
side = 0.5 * (rawL - rawR) * w;

outL = svfHp(0, mid + side, 110.0, 0.7);
outR = svfHp(1, mid - side, 110.0, 0.7);
)WS"
        },
        {
            "Algorithmic Reverbs",
            "Infinite Freeze Velvet Pad",
R"WS(// @name Infinite Freeze Velvet Pad
// @param p1 "Freeze Hold" 0 1 0 ""
// @param p2 "Decay (Live)" 50 99 93 "%"
// @param p3 "Velvet Filter" 400 12000 3400 " Hz"
// @param p4 "Shimmer Mod" 0 100 50 "%"

@block
freezing = (p1 >= 0.5) ? 1.0 : 0.0;
fb = freezing ? 0.9985 : (p2 * 0.01);
inScale = freezing ? 0.0 : 0.45;
mDepth = (p4 * 0.01) * 42.0;

@sample
tL = delayRead(0, 0.089 * sr + lfoSin(0, 0.43) * mDepth);
tR = delayRead(1, 0.107 * sr + lfoSin(1, 0.57) * mDepth);
tL2 = delayRead(2, 0.131 * sr - lfoSin(0, 0.43) * mDepth);
tR2 = delayRead(3, 0.149 * sr - lfoSin(1, 0.57) * mDepth);

apL = allpassDelay(4, inL * inScale + tR * fb, 0.023 * sr, 0.68);
apR = allpassDelay(5, inR * inScale + tL * fb, 0.029 * sr, 0.68);

delayWrite(0, dcblock(0, softclip(apL)));
delayWrite(1, dcblock(1, softclip(apR)));
delayWrite(2, apR);
delayWrite(3, apL);

outL = svfLp(0, 0.6 * tL + 0.5 * tL2, p3, 0.75);
outR = svfLp(1, 0.6 * tR + 0.5 * tR2, p3, 0.75);
)WS"
        },
        {
            "Algorithmic Reverbs",
            "Bloom Reverse Swell Space",
R"WS(// @name Bloom Reverse Swell Space
// @param p1 "Bloom Length" 20 100 70 "%"
// @param p2 "Feedback" 0 75 32 "%"
// @param p3 "Glide Wobble" 0 100 45 "%"
// @param p4 "Tone" 800 14000 5500 " Hz"

@block
scale = 0.4 + (p1 * 0.01) * 1.4;
fb = p2 * 0.01;
glide = (p3 * 0.01) * 48.0;

@sample
// 6-stage increasing prime allpass cascade smears transients into rising reverse blooms!
wob = lfoTri(0, 0.62) * glide;
s = 0.5 * (inL + inR) + delayRead(6, 0.095 * sr) * fb;

s = allpassDelay(0, s, 0.0089 * sr * scale, 0.74);
s = allpassDelay(1, s, 0.0163 * sr * scale, 0.74);
s = allpassDelay(2, s, 0.0277 * sr * scale + wob, 0.74);
s = allpassDelay(3, s, 0.0431 * sr * scale - wob, 0.74);

sL = allpassDelay(4, s, 0.0613 * sr * scale + wob, 0.72);
sR = allpassDelay(5, s, 0.0677 * sr * scale - wob, 0.72);
delayWrite(6, onepole(0, 0.5 * (sL + sR), p4));

outL = svfLp(0, sL, p4, 0.8);
outR = svfLp(1, sR, p4, 0.8);
)WS"
        },
        {
            "Algorithmic Reverbs",
            "Metallic Oil Can Ambience",
R"WS(// @name Metallic Oil Can Ambience
// @param p1 "Can Speed" 80 420 210 " ms"
// @param p2 "Sustain" 0 90 64 "%"
// @param p3 "Oil Warble" 0 100 58 "%"
// @param p4 "Resonance" 400 4000 1200 " Hz"

@block
baseD = (p1 * 0.001) * sr;
fb = p2 * 0.01;
warb = (p3 * 0.01) * (0.0045 * sr);

@sample
modA = lfoSin(0, 1.35) * warb + lfoSin(1, 5.2) * (warb * 0.22);
modB = lfoSin(2, 1.48) * warb - lfoSin(3, 4.9) * (warb * 0.22);

cL = delayRead(0, baseD + modA);
cR = delayRead(1, baseD * 1.18 + modB);

canL = svfBp(0, tanh((inL + cR * fb) * 1.5), p4, 1.35);
canR = svfBp(1, tanh((inR + cL * fb) * 1.5), p4 * 1.15, 1.35);

delayWrite(0, canL * 1.35);
delayWrite(1, canR * 1.35);

outL = cL;
outR = cR;
)WS"
        },

        // =====================================================================
        //  5. MODULATION, CHORUS & ENSEMBLES (10)
        // =====================================================================
        {
            "Modulation & Ensembles",
            "Dimension Ensemble Chorus",
R"WS(// @name Dimension Ensemble Chorus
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
)WS"
        },
        {
            "Modulation & Ensembles",
            "Solina 3-Phase String Ensemble",
R"WS(// @name Solina 3-Phase String Ensemble
// @param p1 "Slow Rate" 0.2 2.5 0.68 " Hz"
// @param p2 "Fast Vibrato" 3.0 8.5 5.8 " Hz"
// @param p3 "Ensemble Depth" 0 100 65 "%"
// @param p4 "String Sheen" 2000 16000 8500 " Hz"

@block
dSlow = (p3 * 0.01) * (0.0028 * sr);
dFast = (p3 * 0.01) * (0.00075 * sr);
center = 0.0065 * sr;

@sample
// Classic 120-degree 3-phase dual-rate BBD string synth chorus!
pSlow = phasor(0, p1) * twopi;
pFast = phasor(1, p2) * twopi;

m1 = sin(pSlow) * dSlow + sin(pFast) * dFast;
m2 = sin(pSlow + 2.094395) * dSlow + sin(pFast + 2.094395) * dFast;
m3 = sin(pSlow + 4.188790) * dSlow + sin(pFast + 4.188790) * dFast;

delayWrite(0, inL);
delayWrite(1, inR);

v1 = delayRead(0, center + m1);
v2 = delayRead(0, center + m2);
v3 = delayRead(0, center + m3);
v4 = delayRead(1, center + m2);
v5 = delayRead(1, center + m3);
v6 = delayRead(1, center + m1);

outL = onepole(0, (v1 + v2 + v3) * 0.42, p4);
outR = onepole(1, (v4 + v5 + v6) * 0.42, p4);
)WS"
        },
        {
            "Modulation & Ensembles",
            "Through-Zero Tape Flanger",
R"WS(// @name Through-Zero Tape Flanger
// @param p1 "Sweep Rate" 0.03 3.0 0.22 " Hz"
// @param p2 "Zero Depth" 0.2 8.0 3.2 " ms"
// @param p3 "Jet Polarity" -100 100 -85 "%"
// @param p4 "Tape Drive" 0 15 4.5 " dB"

@block
refSamp = 0.0045 * sr;
sweepSamp = min(refSamp - 3.0, (p2 * 0.001) * sr);
pol = p3 * 0.01;
drv = db2gain(p4);

@sample
// Fixed reference deck vs modulated deck crossing right through zero delay!
sL = tanh(inL * drv);
sR = tanh(inR * drv);
delayWrite(0, sL);
delayWrite(1, sR);

refL = delayRead(0, refSamp);
refR = delayRead(1, refSamp);

modL = delayRead(0, refSamp + lfoTri(0, p1) * sweepSamp);
modR = delayRead(1, refSamp - lfoTri(0, p1) * sweepSamp);

outL = (refL + modL * pol) * 0.7;
outR = (refR + modR * pol) * 0.7;
)WS"
        },
        {
            "Modulation & Ensembles",
            "8-Stage Krautrock Phaser",
R"WS(// @name 8-Stage Krautrock Phaser
// @param p1 "Rate" 0.04 4.0 0.32 " Hz"
// @param p2 "Center Freq" 200 3000 780 " Hz"
// @param p3 "Sweep Oct" 0.5 4.0 2.6 " oct"
// @param p4 "Resonance FB" -85 85 58 "%"

@init
fbL = 0;
fbR = 0;

@block
fb = p4 * 0.01;

@sample
ph = phasor(0, p1);
lfoL = sin(ph * twopi) * p3 * 0.5;
lfoR = cos(ph * twopi) * p3 * 0.5;

fcL = clamp(p2 * pow(2.0, lfoL), 80.0, 14000.0);
fcR = clamp(p2 * pow(2.0, lfoR), 80.0, 14000.0);

yL = inL + fbL * fb;
yL = svfAp(0, yL, fcL * 0.6, 0.85);
yL = svfAp(1, yL, fcL * 0.85, 0.85);
yL = svfAp(2, yL, fcL * 1.25, 0.85);
yL = svfAp(3, yL, fcL * 1.85, 0.85);
fbL = tanh(yL);

yR = inR + fbR * fb;
yR = svfAp(4, yR, fcR * 0.6, 0.85);
yR = svfAp(5, yR, fcR * 0.85, 0.85);
yR = svfAp(6, yR, fcR * 1.25, 0.85);
yR = svfAp(7, yR, fcR * 1.85, 0.85);
fbR = tanh(yR);

outL = 0.55 * (inL + yL);
outR = 0.55 * (inR + yR);
)WS"
        },
        {
            "Modulation & Ensembles",
            "Rotary Leslie Horn & Drum",
R"WS(// @name Rotary Leslie Horn & Drum
// @param p1 "Fast/Chorale" 0 100 75 "%"
// @param p2 "Doppler Depth" 0 100 65 "%"
// @param p3 "Tube Growl" 0 18 6.5 " dB"
// @param p4 "Crossover" 400 1500 800 " Hz"

@block
spd = p1 * 0.01;
hornHz = mix(0.85, 6.65, spd);
drumHz = mix(0.68, 5.45, spd);
dop = (p2 * 0.01) * (0.0011 * sr);
drv = db2gain(p3);

@sample
mono = tanh(0.5 * (inL + inR) * drv);
drum = svfLp(0, mono, p4, 0.707);
horn = svfHp(1, mono, p4, 0.707);

delayWrite(0, horn);
delayWrite(1, drum);

hPh = phasor(0, hornHz) * twopi;
dPh = phasor(1, drumHz) * twopi;

hSin = sin(hPh); hCos = cos(hPh);
dSin = sin(dPh); dCos = cos(dPh);

hornL = delayRead(0, 24.0 + hSin * dop) * (0.7 + 0.3 * hSin);
hornR = delayRead(0, 24.0 + hCos * dop) * (0.7 + 0.3 * hCos);
drumL = delayRead(1, 24.0 + dSin * dop * 0.5) * (0.75 + 0.25 * dSin);
drumR = delayRead(1, 24.0 + dCos * dop * 0.5) * (0.75 + 0.25 * dCos);

outL = hornL + drumL;
outR = hornR + drumR;
)WS"
        },
        {
            "Modulation & Ensembles",
            "Vintage Optical Uni-Vibe",
R"WS(// @name Vintage Optical Uni-Vibe
// @param p1 "Speed" 0.2 8.0 1.35 " Hz"
// @param p2 "Intensity" 0 100 78 "%"
// @param p3 "Chorus/Vibrato" 0 100 20 "%"
// @param p4 "Lamp Throb" 0.8 3.0 1.75 ""

@block
depth = p2 * 0.01;
vibMode = p3 * 0.01;

@sample
// Asymmetric incandescent bulb filament throb curve
raw = 0.5 + 0.5 * lfoSin(0, p1);
bulb = pow(raw, p4) * depth;

// Staggered 4-stage Shin-Ei photocell pole frequencies!
f1 = mix(95.0,  520.0,  bulb);
f2 = mix(240.0, 1450.0, bulb);
f3 = mix(580.0, 3400.0, bulb);
f4 = mix(1400.0, 7200.0, bulb);

sL = svfAp(3, svfAp(2, svfAp(1, svfAp(0, inL, f1, 0.8), f2, 0.8), f3, 0.8), f4, 0.8);
sR = svfAp(7, svfAp(6, svfAp(5, svfAp(4, inR, f1 * 1.08, 0.8), f2 * 1.08, 0.8), f3 * 1.08, 0.8), f4 * 1.08, 0.8);

chorusL = 0.55 * (inL + sL);
chorusR = 0.55 * (inR + sR);

outL = mix(chorusL, sL, vibMode);
outR = mix(chorusR, sR, vibMode);
)WS"
        },
        {
            "Modulation & Ensembles",
            "True Pitch Vibrato Scanner",
R"WS(// @name True Pitch Vibrato Scanner
// @param p1 "Vibrato Rate" 0.3 10.0 4.8 " Hz"
// @param p2 "Depth Cents" 0 100 32 "%"
// @param p3 "Stereo Phase" 0 180 45 " deg"
// @param p4 "Tone Warmth" 1500 18000 12000 " Hz"

@block
depthSamp = (p2 * 0.01) * (0.0024 * sr);
phaseRad = (p3 / 180.0) * pi;
center = depthSamp + 12.0;

@sample
ph = phasor(0, p1) * twopi;
dL = center + sin(ph) * depthSamp;
dR = center + sin(ph + phaseRad) * depthSamp;

delayWrite(0, inL);
delayWrite(1, inR);

outL = onepole(0, delayRead(0, dL), p4);
outR = onepole(1, delayRead(1, dR), p4);
)WS"
        },
        {
            "Modulation & Ensembles",
            "Barberpole Endless Phaser",
R"WS(// @name Barberpole Endless Phaser
// @param p1 "Direction/Rate" -2.0 2.0 0.35 " Hz"
// @param p2 "Center Freq" 250 2500 650 " Hz"
// @param p3 "Resonance" 0.6 8.0 2.8 ""
// @param p4 "Depth" 0 100 80 "%"

@block
dep = p4 * 0.01;

@sample
// Two Hann-crossfaded phasors offset by 180 degrees sweep endlessly in one direction!
phA = phasor(0, p1);
phB = fract(phA + 0.5);
wA = 0.5 - 0.5 * cos(phA * twopi);
wB = 0.5 - 0.5 * cos(phB * twopi);

fA = clamp(p2 * pow(2.0, (phA - 0.5) * 3.5), 70.0, 15000.0);
fB = clamp(p2 * pow(2.0, (phB - 0.5) * 3.5), 70.0, 15000.0);

bAL = svfNotch(1, svfNotch(0, inL, fA, p3), fA * 2.0, p3);
bBL = svfNotch(3, svfNotch(2, inL, fB, p3), fB * 2.0, p3);

bAR = svfNotch(5, svfNotch(4, inR, fA * 1.12, p3), fA * 2.24, p3);
bBR = svfNotch(7, svfNotch(6, inR, fB * 1.12, p3), fB * 2.24, p3);

outL = mix(inL, bAL * wA + bBL * wB, dep);
outR = mix(inR, bAR * wA + bBR * wB, dep);
)WS"
        },
        {
            "Modulation & Ensembles",
            "Harmonic Brownface Tremolo",
R"WS(// @name Harmonic Brownface Tremolo
// @param p1 "Speed" 0.3 12.0 3.6 " Hz"
// @param p2 "Depth" 0 100 78 "%"
// @param p3 "Crossover" 250 1800 680 " Hz"
// @param p4 "Tube Bias" 0 12 4.0 " dB"

@block
dep = p2 * 0.01;
drv = db2gain(p4);

@sample
// Classic Fender 1960 Harmonic Tremolo: lows and highs alternate 180 deg out of phase!
lfo = lfoSin(0, p1) * dep;
gLow = 1.0 + lfo * 0.85;
gHi  = 1.0 - lfo * 0.85;

sL = tanh(inL * drv);
sR = tanh(inR * drv);

loL = svfLp(0, sL, p3, 0.707);
hiL = svfHp(1, sL, p3, 0.707);
loR = svfLp(2, sR, p3, 0.707);
hiR = svfHp(3, sR, p3, 0.707);

outL = (loL * gLow + hiL * gHi) * 0.75;
outR = (loR * (1.0 - lfo * 0.45) + hiR * (1.0 + lfo * 0.45)) * 0.75;
)WS"
        },
        {
            "Modulation & Ensembles",
            "Quadrature Auto-Pan & Swirl",
R"WS(// @name Quadrature Auto-Pan & Swirl
// @param p1 "Orbit Rate" 0.1 10.0 1.2 " Hz"
// @param p2 "Depth" 0 100 80 "%"
// @param p3 "Bass Anchor" 40 400 150 " Hz"
// @param p4 "Shape (Sin/Sq)" 0 100 20 "%"

@block
dep = p2 * 0.01;
sq = 1.0 + (p4 * 0.01) * 5.0;

@sample
lowMono = 0.5 * (svfLp(0, inL, p3, 0.707) + svfLp(1, inR, p3, 0.707));
hiL = svfHp(2, inL, p3, 0.707);
hiR = svfHp(3, inR, p3, 0.707);

pan = tanh(lfoSin(0, p1) * sq) * dep;
angle = (pan * 0.5 + 0.5) * 1.5707963;

outL = lowMono + hiL * cos(angle) * 1.35;
outR = lowMono + hiR * sin(angle) * 1.35;
)WS"
        },

        // =====================================================================
        //  6. PITCH, HARMONICS & RESONATORS (10)
        // =====================================================================
        {
            "Pitch & Resonators",
            "Sub-Octave Ring Synth",
R"WS(// @name Sub-Octave Ring Synth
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
)WS"
        },
        {
            "Pitch & Resonators",
            "Dual-Grain Octave Up Doubler",
R"WS(// @name Dual-Grain Octave Up Doubler
// @param p1 "Octave +12st" 0 100 60 "%"
// @param p2 "Grain Size" 25 110 58 " ms"
// @param p3 "Sparkle Tone" 1200 16000 7800 " Hz"
// @param p4 "Stereo Detune" 0 100 30 "%"

@block
octAmt = p1 * 0.01;
winSec = p2 * 0.001;
winSamp = winSec * sr;
rateL = 1.0 / winSec;
rateR = (1.0 + (p4 * 0.01) * 0.025) / winSec;

@sample
delayWrite(0, inL);
delayWrite(1, inR);

phAL = phasor(0, rateL);
phBL = fract(phAL + 0.5);
wAL = 0.5 - 0.5 * cos(phAL * twopi);
wBL = 0.5 - 0.5 * cos(phBL * twopi);
octL = delayRead(0, (1.0 - phAL) * winSamp + 4.0) * wAL + delayRead(0, (1.0 - phBL) * winSamp + 4.0) * wBL;

phAR = phasor(1, rateR);
phBR = fract(phAR + 0.5);
wAR = 0.5 - 0.5 * cos(phAR * twopi);
wBR = 0.5 - 0.5 * cos(phBR * twopi);
octR = delayRead(1, (1.0 - phAR) * winSamp + 4.0) * wAR + delayRead(1, (1.0 - phBR) * winSamp + 4.0) * wBR;

outL = inL + onepole(0, octL, p3) * octAmt;
outR = inR + onepole(1, octR, p3) * octAmt;
)WS"
        },
        {
            "Pitch & Resonators",
            "Fifth Power-Chord Harmonizer",
R"WS(// @name Fifth Power-Chord Harmonizer
// @param p1 "Interval" -12 12 7 " st"
// @param p2 "Harmony Mix" 0 100 50 "%"
// @param p3 "Grain Window" 30 120 65 " ms"
// @param p4 "Tone" 1000 16000 7200 " Hz"

@block
ratio = pow(2.0, p1 / 12.0);
winSec = p3 * 0.001;
winSamp = winSec * sr;
driftHz = (1.0 - ratio) / winSec;
hMix = p2 * 0.01;

@sample
delayWrite(0, inL);
delayWrite(1, inR);

phA = phasor(0, driftHz);
phB = fract(phA + 0.5);
wA = 0.5 - 0.5 * cos(phA * twopi);
wB = 0.5 - 0.5 * cos(phB * twopi);

pL = delayRead(0, phA * winSamp + 4.0) * wA + delayRead(0, phB * winSamp + 4.0) * wB;
pR = delayRead(1, phA * winSamp + 8.0) * wA + delayRead(1, phB * winSamp + 8.0) * wB;

outL = mix(inL, onepole(0, pL, p4), hMix);
outR = mix(inR, onepole(1, pR, p4), hMix);
)WS"
        },
        {
            "Pitch & Resonators",
            "Micro-Shift Eventide Detune",
R"WS(// @name Micro-Shift Eventide Detune
// @param p1 "Detune Cents" 1 35 11 " ct"
// @param p2 "Base Delay" 5 40 16 " ms"
// @param p3 "Blend" 0 100 55 "%"
// @param p4 "Air Cut" 2000 18000 11000 " Hz"

@block
ratioUp = pow(2.0,  p1 / 1200.0);
ratioDn = pow(2.0, -p1 / 1200.0);
winSec = 0.055;
winSamp = winSec * sr;
baseSamp = (p2 * 0.001) * sr;
blend = p3 * 0.01;

@sample
delayWrite(0, inL);
delayWrite(1, inR);

// Left shifts +cents, Right shifts -cents for lush studio H3000 vocal/synth widening!
phUpA = phasor(0, (1.0 - ratioUp) / winSec);
phUpB = fract(phUpA + 0.5);
wUpA = 0.5 - 0.5 * cos(phUpA * twopi);
wUpB = 0.5 - 0.5 * cos(phUpB * twopi);
upL = delayRead(0, baseSamp + phUpA * winSamp) * wUpA + delayRead(0, baseSamp + phUpB * winSamp) * wUpB;

phDnA = phasor(1, (1.0 - ratioDn) / winSec);
phDnB = fract(phDnA + 0.5);
wDnA = 0.5 - 0.5 * cos(phDnA * twopi);
wDnB = 0.5 - 0.5 * cos(phDnB * twopi);
dnR = delayRead(1, baseSamp + phDnA * winSamp) * wDnA + delayRead(1, baseSamp + phDnB * winSamp) * wDnB;

outL = inL * (1.0 - blend * 0.4) + onepole(0, upL, p4) * blend;
outR = inR * (1.0 - blend * 0.4) + onepole(1, dnR, p4) * blend;
)WS"
        },
        {
            "Pitch & Resonators",
            "Bode-Style Frequency Shifter",
R"WS(// @name Bode-Style Frequency Shifter
// @param p1 "Shift Hz" -500 500 18.0 " Hz"
// @param p2 "Feedback" 0 80 25 "%"
// @param p3 "Up/Down Side" -100 100 100 "%"
// @param p4 "Delay Barber" 0 120 12 " ms"

@block
fb = p2 * 0.01;
sideSign = p3 * 0.01;
dSamp = max(2.0, (p4 * 0.001) * sr);

@sample
// Approximate 90-degree quadrature Hilbert pair via staggered allpass networks
x = 0.5 * (inL + inR) + delayRead(0, dSamp) * fb;
re = svfAp(1, svfAp(0, x, 190.0, 0.72), 1450.0, 0.72);
im = svfAp(3, svfAp(2, x, 520.0, 0.72), 4100.0, 0.72);

ph = phasor(0, p1) * twopi;
c = cos(ph);
s = sin(ph);

ssbUp = re * c - im * s;
ssbDn = re * c + im * s;
shiftedL = mix(ssbDn, ssbUp, 0.5 + 0.5 * sideSign);
shiftedR = mix(ssbUp, ssbDn, 0.5 + 0.5 * sideSign);

delayWrite(0, softclip(shiftedL));

outL = shiftedL;
outR = shiftedR;
)WS"
        },
        {
            "Pitch & Resonators",
            "Karplus-Strong Plucked Resonator",
R"WS(// @name Karplus-Strong Plucked Resonator
// @param p1 "MIDI Pitch" 24 96 60 " note"
// @param p2 "String Decay" 50 99.6 97.5 "%"
// @param p3 "Brightness" 800 16000 6800 " Hz"
// @param p4 "Stereo Detune" 0 30 7 " ct"

@block
freqL = mtof(p1 - p4 * 0.01);
freqR = mtof(p1 + p4 * 0.01);
perL = max(2.1, sr / freqL);
perR = max(2.1, sr / freqR);
fb = p2 * 0.01;

@sample
rdL = delayRead(0, perL);
rdR = delayRead(1, perR);

strL = dcblock(0, onepole(0, inL * 0.35 + rdL * fb, p3));
strR = dcblock(1, onepole(1, inR * 0.35 + rdR * fb, p3));

delayWrite(0, softclip(strL));
delayWrite(1, softclip(strR));

outL = strL;
outR = strR;
)WS"
        },
        {
            "Pitch & Resonators",
            "Minor Chord Sympathetic Strings",
R"WS(// @name Minor Chord Sympathetic Strings
// @param p1 "Root Note" 36 84 57 " note"
// @param p2 "Resonance" 50 99.2 95.5 "%"
// @param p3 "Damping" 1000 14000 5400 " Hz"
// @param p4 "String Blend" 0 100 55 "%"

@block
pRoot  = max(2.1, sr / mtof(p1));
pMin3  = max(2.1, sr / mtof(p1 + 3.0));
pFifth = max(2.1, sr / mtof(p1 + 7.0));
pOct   = max(2.1, sr / mtof(p1 + 12.0));
fb = p2 * 0.01;
blend = p4 * 0.01;

@sample
excite = 0.22 * (inL + inR);

s0 = onepole(0, excite + delayRead(0, pRoot)  * fb, p3);
s1 = onepole(1, excite + delayRead(1, pMin3)  * fb, p3);
s2 = onepole(2, excite + delayRead(2, pFifth) * fb, p3);
s3 = onepole(3, excite + delayRead(3, pOct)   * fb, p3);

delayWrite(0, dcblock(0, softclip(s0)));
delayWrite(1, dcblock(1, softclip(s1)));
delayWrite(2, dcblock(2, softclip(s2)));
delayWrite(3, dcblock(3, softclip(s3)));

outL = inL + (s0 * 0.7 + s2 * 0.6) * blend;
outR = inR + (s1 * 0.7 + s3 * 0.6) * blend;
)WS"
        },
        {
            "Pitch & Resonators",
            "Sub-Harmonic Cinema Boom",
R"WS(// @name Sub-Harmonic Cinema Boom
// @param p1 "-1 Oct Level" 0 100 60 "%"
// @param p2 "-2 Oct Abyss" 0 100 35 "%"
// @param p3 "Track Cutoff" 60 240 130 " Hz"
// @param p4 "Punch Drive" 0 12 4.0 " dB"

@init
prev = 0;
div1 = 1;
div2 = 1;
edgeCount = 0;

@block
g1 = p1 * 0.01;
g2 = p2 * 0.01;
drv = db2gain(p4);

@sample
mono = 0.5 * (inL + inR);
band = svfLp(0, svfHp(1, mono, 32.0, 0.7), p3, 0.9);

if (prev <= 0 && band > 0) {
    div1 = -div1;
    edgeCount += 1;
    if (edgeCount >= 2) {
        edgeCount = 0;
        div2 = -div2;
    }
}
prev = band;

env = envFollow(0, abs(band), 3.0, 95.0);
subSum = svfLp(2, (div1 * g1 + div2 * g2) * env * 2.2, p3 * 0.95, 1.0);
boom = tanh(subSum * drv);

outL = softclip(inL + boom);
outR = softclip(inR + boom);
)WS"
        },
        {
            "Pitch & Resonators",
            "Shepard Shimmer Riser",
R"WS(// @name Shepard Shimmer Riser
// @param p1 "Rise Speed" -1.5 1.5 0.25 " Hz"
// @param p2 "Base Freq" 110 440 220 " Hz"
// @param p3 "Peak Q" 2.0 14.0 6.5 ""
// @param p4 "Effect Blend" 0 100 70 "%"

@block
blend = p4 * 0.01;

@sample
// 3 octave-spaced bell peaks crossfaded by bell-shaped Hann windows for endless pitch illusion!
pA = phasor(0, p1);
pB = fract(pA + 0.333333);
pC = fract(pA + 0.666667);

wA = 0.5 - 0.5 * cos(pA * twopi);
wB = 0.5 - 0.5 * cos(pB * twopi);
wC = 0.5 - 0.5 * cos(pC * twopi);

fA = p2 * pow(8.0, pA);
fB = p2 * pow(8.0, pB);
fC = p2 * pow(8.0, pC);

rL = svfPeak(0, inL, fA, p3) * wA + svfPeak(1, inL, fB, p3) * wB + svfPeak(2, inL, fC, p3) * wC;
rR = svfPeak(3, inR, fA * 1.03, p3) * wA + svfPeak(4, inR, fB * 1.03, p3) * wB + svfPeak(5, inR, fC * 1.03, p3) * wC;

outL = mix(inL, rL * 1.8, blend);
outR = mix(inR, rR * 1.8, blend);
)WS"
        },
        {
            "Pitch & Resonators",
            "Octave Up + Down Organ Maker",
R"WS(// @name Octave Up + Down Organ Maker
// @param p1 "16ft Sub (-12)" 0 100 55 "%"
// @param p2 "8ft Principal" 0 100 85 "%"
// @param p3 "4ft Flute (+12)" 0 100 50 "%"
// @param p4 "Rotary Chorus" 0 100 45 "%"

@block
gSub = p1 * 0.01;
gDry = p2 * 0.01;
gOct = p3 * 0.01;
rotDepth = (p4 * 0.01) * (0.0016 * sr);
win = 0.055 * sr;

@sample
delayWrite(0, 0.5 * (inL + inR));

// -12st grain pair
pDnA = phasor(0, 0.5 / 0.055);
pDnB = fract(pDnA + 0.5);
sub = delayRead(0, pDnA * win + 4.0) * (0.5 - 0.5 * cos(pDnA * twopi))
    + delayRead(0, pDnB * win + 4.0) * (0.5 - 0.5 * cos(pDnB * twopi));

// +12st grain pair
pUpA = phasor(1, 1.0 / 0.055);
pUpB = fract(pUpA + 0.5);
oct = delayRead(0, (1.0 - pUpA) * win + 4.0) * (0.5 - 0.5 * cos(pUpA * twopi))
    + delayRead(0, (1.0 - pUpB) * win + 4.0) * (0.5 - 0.5 * cos(pUpB * twopi));

organ = svfLp(0, sub * gSub, 900.0, 0.8) + 0.5 * (inL + inR) * gDry + onepole(0, oct * gOct, 6500.0);
delayWrite(2, organ);

outL = delayRead(2, 24.0 + lfoSin(2, 5.8) * rotDepth);
outR = delayRead(2, 24.0 + lfoSin(3, 5.95) * rotDepth);
)WS"
        },

        // =====================================================================
        //  7. DYNAMICS, TRANSIENTS & SCULPTING (10)
        // =====================================================================
        {
            "Dynamics & Transients",
            "Transient Punch Sculptor",
R"WS(// @name Transient Punch Sculptor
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
)WS"
        },
        {
            "Dynamics & Transients",
            "OTT-Style Up/Down Enhancer",
R"WS(// @name OTT-Style Up/Down Enhancer
// @param p1 "Depth" 0 100 55 "%"
// @param p2 "Upward Lift" 0 100 60 "%"
// @param p3 "High Sparkle" -6 12 3.5 " dB"
// @param p4 "Output" -12 12 0 " dB"

@block
dep = p1 * 0.01;
upLift = p2 * 0.01;
hiTrim = db2gain(p3);
outTrim = db2gain(p4);

@sample
// 3-band stereo split: Low (<180Hz), Mid (180..3200Hz), High (>3200Hz)
loL = svfLp(0, inL, 180.0, 0.707);
loR = svfLp(1, inR, 180.0, 0.707);
hiL = svfHp(2, inL, 3200.0, 0.707);
hiR = svfHp(3, inR, 3200.0, 0.707);
mdL = inL - loL - hiL;
mdR = inR - loR - hiR;

eLo = envFollow(0, 0.5 * (abs(loL) + abs(loR)), 8.0, 140.0);
eMd = envFollow(1, 0.5 * (abs(mdL) + abs(mdR)), 5.0, 100.0);
eHi = envFollow(2, 0.5 * (abs(hiL) + abs(hiR)), 2.0, 75.0);

// Simultaneous upward boost of quiet detail + downward ceiling clamp
gLo = clamp((0.18 + upLift * 0.12) / (eLo + 0.04), 0.35, 2.8);
gMd = clamp((0.16 + upLift * 0.12) / (eMd + 0.035), 0.35, 3.0);
gHi = clamp((0.12 + upLift * 0.14) / (eHi + 0.02), 0.35, 3.5) * hiTrim;

wetL = loL * gLo + mdL * gMd + hiL * gHi;
wetR = loR * gLo + mdR * gMd + hiR * gHi;

outL = softclip(mix(inL, wetL, dep) * outTrim);
outR = softclip(mix(inR, wetR, dep) * outTrim);
)WS"
        },
        {
            "Dynamics & Transients",
            "FET 1176 Slam Compressor",
R"WS(// @name FET 1176 Slam Compressor
// @param p1 "Input Drive" 0 30 14.0 " dB"
// @param p2 "Release" 30 600 95 " ms"
// @param p3 "All-Buttons Grit" 0 100 35 "%"
// @param p4 "Output" -18 12 -2.0 " dB"

@block
inGain = db2gain(p1);
grit = p3 * 0.01;
outGain = db2gain(p4);

@sample
xL = inL * inGain;
xR = inR * inGain;

peak = max(abs(xL), abs(xR));
env = envFollow(0, peak, 0.35, p2);
overDb = max(0.0, gain2db(env + 0.0001) + 14.0);
grDb = -overDb * mix(0.75, 0.94, grit);
gain = db2gain(grDb);

cL = xL * gain;
cR = xR * gain;

// FET harmonic saturation when pushed into All-Buttons-In mode
satL = tanh(cL * (1.0 + grit * 1.4));
satR = tanh(cR * (1.0 + grit * 1.4));

outL = mix(cL, satL, grit) * outGain;
outR = mix(cR, satR, grit) * outGain;
)WS"
        },
        {
            "Dynamics & Transients",
            "Rhythmic Sidechain Pumper",
R"WS(// @name Rhythmic Sidechain Pumper
// @param p1 "Pump Rate" 0.5 8.0 2.0 " Hz"
// @param p2 "Duck Depth" 0 100 82 "%"
// @param p3 "Curve Slope" 0.4 4.0 1.6 ""
// @param p4 "Sub Extra Duck" 0 100 30 "%"

@block
dep = p2 * 0.01;
subExtra = p4 * 0.01;

@sample
ph = phasor(0, p1);
// Smooth click-free ducking envelope dipping at ph=0 and rising smoothly
curve = pow(sin(clamp(ph, 0.0, 1.0) * 1.5707963), p3);
gainFull = 1.0 - dep * (1.0 - curve);
gainSub  = 1.0 - clamp(dep + subExtra * 0.25, 0.0, 1.0) * (1.0 - curve * curve);

loL = svfLp(0, inL, 140.0, 0.707);
loR = svfLp(1, inR, 140.0, 0.707);
hiL = inL - loL;
hiR = inR - loR;

outL = loL * gainSub + hiL * gainFull;
outR = loR * gainSub + hiR * gainFull;
)WS"
        },
        {
            "Dynamics & Transients",
            "Dynamic De-Esser & Harsh Tamer",
R"WS(// @name Dynamic De-Esser & Harsh Tamer
// @param p1 "Sibilance Hz" 3000 11000 6400 " Hz"
// @param p2 "Threshold" -42 -3 -20 " dB"
// @param p3 "Reduction" 0 100 70 "%"
// @param p4 "Band Q" 0.8 6.0 2.2 ""

@block
thresh = db2gain(p2);
strength = p3 * 0.01;

@sample
sibL = svfPeak(0, inL, p1, p4);
sibR = svfPeak(1, inR, p1, p4);

det = envFollow(0, max(abs(sibL), abs(sibR)), 0.6, 45.0);
excess = max(0.0, det - thresh) / (det + 0.0001);
cutAmt = clamp(excess * strength * 1.6, 0.0, 0.95);

outL = inL - sibL * cutAmt;
outR = inR - sibR * cutAmt;
)WS"
        },
        {
            "Dynamics & Transients",
            "Percussion Noise Gate & Snap",
R"WS(// @name Percussion Noise Gate & Snap
// @param p1 "Threshold" -60 -6 -32 " dB"
// @param p2 "Release" 10 800 120 " ms"
// @param p3 "Floor Range" -80 0 -48 " dB"
// @param p4 "Click Snap" 0 100 25 "%"

@block
thresh = db2gain(p1);
floorGain = db2gain(p3);
snap = p4 * 0.01;

@sample
peak = max(abs(inL), abs(inR));
det = envFollow(0, peak, 0.3, p2);
openTarget = (det >= thresh) ? 1.0 : floorGain;
gateGain = envFollow(1, openTarget, 0.8, p2 * 0.6);

fast = envFollow(2, peak, 0.4, 15.0);
slow = envFollow(3, peak, 15.0, 80.0);
clickBoost = 1.0 + max(0.0, fast - slow) * snap * 4.0;

outL = inL * gateGain * clickBoost;
outR = inR * gateGain * clickBoost;
)WS"
        },
        {
            "Dynamics & Transients",
            "Auto-Volume Swell (Slow Gear)",
R"WS(// @name Auto-Volume Swell (Slow Gear)
// @param p1 "Swell Attack" 40 1500 380 " ms"
// @param p2 "Sensitivity" -54 -12 -34 " dB"
// @param p3 "Reset Speed" 15 300 65 " ms"
// @param p4 "Velvet Tone" 1500 18000 9500 " Hz"

@block
trig = db2gain(p2);

@sample
det = envFollow(0, max(abs(inL), abs(inR)), 1.0, p3);
noteActive = (det > trig) ? 1.0 : 0.0;
swell = envFollow(1, noteActive, p1, p3);
curved = swell * swell;

outL = onepole(0, inL * curved, p4);
outR = onepole(1, inR * curved, p4);
)WS"
        },
        {
            "Dynamics & Transients",
            "Tape Bus Glue & Limiter",
R"WS(// @name Tape Bus Glue & Limiter
// @param p1 "Glue Threshold" -24 0 -10 " dB"
// @param p2 "Makeup Gain" 0 18 4.5 " dB"
// @param p3 "Tape Warmth" 0 100 40 "%"
// @param p4 "Ceiling" -6 0 -0.2 " dB"

@block
threshDb = p1;
makeup = db2gain(p2);
warmth = p3 * 0.01;
ceilLin = db2gain(p4);

@sample
det = envFollow(0, 0.5 * (abs(inL) + abs(inR)), 18.0, 180.0);
overDb = max(0.0, gain2db(det + 0.00001) - threshDb);
glueGain = db2gain(-overDb * 0.6) * makeup;

xL = inL * glueGain;
xR = inR * glueGain;

warmL = mix(xL, tanh(xL * 1.35) * 0.85, warmth);
warmR = mix(xR, tanh(xR * 1.35) * 0.85, warmth);

outL = tanh(warmL / ceilLin) * ceilLin;
outR = tanh(warmR / ceilLin) * ceilLin;
)WS"
        },
        {
            "Dynamics & Transients",
            "Upward Micro-Detail Sustainer",
R"WS(// @name Upward Micro-Detail Sustainer
// @param p1 "Detail Lift" 0 24 11.0 " dB"
// @param p2 "Noise Floor" -72 -30 -52 " dB"
// @param p3 "Release" 40 600 220 " ms"
// @param p4 "Air Focus" 0 100 40 "%"

@block
maxBoost = db2gain(p1) - 1.0;
floorLin = db2gain(p2);
airAmt = p4 * 0.01;

@sample
env = envFollow(0, 0.5 * (abs(inL) + abs(inR)), 4.0, p3);
// Bell-shaped upward gain: zero below noise floor, maximum on quiet detail, zero on loud peaks!
aboveFloor = clamp((env - floorLin) / (floorLin * 3.0 + 0.0001), 0.0, 1.0);
quietness = 1.0 - clamp(env * 3.2, 0.0, 1.0);
boost = aboveFloor * quietness * maxBoost;

airL = svfHp(0, inL, 2400.0, 0.707);
airR = svfHp(1, inR, 2400.0, 0.707);

outL = softclip(inL + mix(inL, airL * 1.4, airAmt) * boost);
outR = softclip(inR + mix(inR, airR * 1.4, airAmt) * boost);
)WS"
        },
        {
            "Dynamics & Transients",
            "Dynamic Loudness Contour",
R"WS(// @name Dynamic Loudness Contour
// @param p1 "Sub Contour" 0 12 5.5 " dB"
// @param p2 "Air Contour" 0 12 4.5 " dB"
// @param p3 "Dynamic Track" 0 100 65 "%"
// @param p4 "Sub Freq" 45 140 75 " Hz"

@block
subMax = db2gain(p1) - 1.0;
airMax = db2gain(p2) - 1.0;
dynAmt = p3 * 0.01;

@sample
env = envFollow(0, 0.5 * (abs(inL) + abs(inR)), 15.0, 250.0);
// Boost lows & highs more when signal is soft (Fletcher-Munson equal-loudness curve)
scale = mix(1.0, 1.0 - clamp(env * 2.2, 0.0, 0.85), dynAmt);

subL = svfLp(0, inL, p4, 0.9) * subMax * scale;
subR = svfLp(1, inR, p4, 0.9) * subMax * scale;
airL = svfHp(2, inL, 6800.0, 0.75) * airMax * scale;
airR = svfHp(3, inR, 6800.0, 0.75) * airMax * scale;

outL = softclip(inL + subL + airL);
outR = softclip(inR + subR + airR);
)WS"
        },

        // =====================================================================
        //  8. LO-FI, CASSETTE, VINYL & RETRO DIGITAL (10)
        // =====================================================================
        {
            "Lo-Fi & Retro Digital",
            "Lo-Fi Vinyl & Bit Reducer",
R"WS(// @name Lo-Fi Vinyl & Bit Reducer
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
)WS"
        },
        {
            "Lo-Fi & Retro Digital",
            "Worn Cassette Deck 4-Track",
R"WS(// @name Worn Cassette Deck 4-Track
// @param p1 "Wow & Flutter" 0 100 45 "%"
// @param p2 "Tape Hiss" 0 100 22 "%"
// @param p3 "Head Saturation" 0 18 7.5 " dB"
// @param p4 "Azimuth Wear" 1500 12000 4800 " Hz"

@block
wf = (p1 * 0.01) * (0.0028 * sr);
hissAmt = (p2 * 0.01) * 0.012;
drv = db2gain(p3);

@sample
// Independent L/R capstan & azimuth phase drift
dL = 12.0 + (lfoSin(0, 0.72) * 0.75 + lfoSin(1, 6.3) * 0.25) * wf;
dR = 16.0 + (lfoSin(0, 0.72) * 0.75 + lfoSin(2, 6.8) * 0.25) * wf;

delayWrite(0, tanh(inL * drv));
delayWrite(1, tanh(inR * drv));

hissL = svfHp(0, rand() * hissAmt, 1800.0, 0.7);
hissR = svfHp(1, rand() * hissAmt, 1800.0, 0.7);

tL = svfHp(2, svfLp(4, delayRead(0, dL) + hissL, p4, 0.9), 65.0, 0.8);
tR = svfHp(3, svfLp(5, delayRead(1, dR) + hissR, p4 * 0.92, 0.9), 65.0, 0.8);

outL = tL;
outR = tR;
)WS"
        },
        {
            "Lo-Fi & Retro Digital",
            "1987 12-Bit Sampler Crunch",
R"WS(// @name 1987 12-Bit Sampler Crunch
// @param p1 "Clock Rate" 4000 32000 26040 " Hz"
// @param p2 "Input Grit" 0 18 6.5 " dB"
// @param p3 "Filter Cutoff" 1200 15000 7200 " Hz"
// @param p4 "Filter Res" 0.7 6.0 1.65 ""

@init
prevPh = 1.0;
sL = 0;
sR = 0;

@block
drv = db2gain(p2);

@sample
// True fractional-clock S&H emulation of classic 26.04 kHz 12-bit drum sampler!
ph = phasor(0, p1);
if (ph < prevPh) {
    cL = tanh(inL * drv);
    cR = tanh(inR * drv);
    // 12-bit = 4096 steps (-2048..+2048)
    sL = round(cL * 2048.0) / 2048.0;
    sR = round(cR * 2048.0) / 2048.0;
}
prevPh = ph;

// Warm analog SSM2044-style 4-pole post-DAC reconstruction filter
outL = svfLp(1, svfLp(0, sL, p3, p4), p3, 0.707);
outR = svfLp(3, svfLp(2, sR, p3, p4), p3, 0.707);
)WS"
        },
        {
            "Lo-Fi & Retro Digital",
            "Vinyl Dust, Crackle & Warp",
R"WS(// @name Vinyl Dust, Crackle & Warp
// @param p1 "33 RPM Warp" 0 100 40 "%"
// @param p2 "Dust Crackle" 0 100 35 "%"
// @param p3 "Surface Rumble" 0 100 25 "%"
// @param p4 "Stylus Wear" 1800 15000 6800 " Hz"

@block
warpSamp = (p1 * 0.01) * (0.0032 * sr);
crackleAmt = p2 * 0.01;
rumbleAmt = (p3 * 0.01) * 0.015;

@sample
// 33.3 RPM = 0.555 Hz rotation warp + pinch harmonic
warp = 10.0 + (0.75 * lfoSin(0, 0.555) + 0.25 * lfoSin(1, 1.11)) * warpSamp;
delayWrite(0, inL);
delayWrite(1, inR);

// Sparse impulse crackle + low turntable bearing rumble
r = rand();
pop = (abs(r) > (0.9992 - crackleAmt * 0.004)) ? (r * 0.18 * crackleAmt) : 0.0;
dust = svfBp(0, pop + r * 0.003 * crackleAmt, 3800.0, 1.6);
rumble = svfLp(1, rand() * rumbleAmt, 55.0, 1.4);

vL = svfHp(2, svfLp(4, delayRead(0, warp), p4, 0.85), 42.0, 0.8) + dust + rumble;
vR = svfHp(3, svfLp(5, delayRead(1, warp * 1.02), p4, 0.85), 42.0, 0.8) + dust * 0.85 + rumble;

outL = softclip(vL);
outR = softclip(vR);
)WS"
        },
        {
            "Lo-Fi & Retro Digital",
            "Broken Radio AM Shortwave",
R"WS(// @name Broken Radio AM Shortwave
// @param p1 "Tuning Band" 500 3500 1450 " Hz"
// @param p2 "Signal Fade" 0 100 45 "%"
// @param p3 "Static Noise" 0 100 30 "%"
// @param p4 "Speaker Grit" 0 24 12 " dB"

@block
fadeAmt = p2 * 0.01;
noiseAmt = (p3 * 0.01) * 0.045;
drv = db2gain(p4);

@sample
mono = 0.5 * (inL + inR);
fade = 1.0 - fadeAmt * (0.5 + 0.5 * lfoSin(0, 0.43));
whine = lfoSin(1, p1 * 1.45) * (noiseAmt * 0.35);
staticN = rand() * noiseAmt * (1.2 - fade * 0.7);

am = tanh((mono * fade + staticN + whine) * drv);
box = svfLp(1, svfHp(0, svfBp(2, am, p1, 1.4), 380.0, 0.9), 3100.0, 1.1);

outL = box * 0.85;
outR = box * 0.85;
)WS"
        },
        {
            "Lo-Fi & Retro Digital",
            "VHS Hi-Fi Tracking Glitch",
R"WS(// @name VHS Hi-Fi Tracking Glitch
// @param p1 "Tracking Err" 0 100 42 "%"
// @param p2 "Head Switch" 0 100 30 "%"
// @param p3 "Tape Softness" 1200 12000 5400 " Hz"
// @param p4 "Compand Crush" 0 18 6.0 " dB"

@block
err = p1 * 0.01;
buzzAmt = (p2 * 0.01) * 0.025;
drv = db2gain(p4);

@sample
// Occasional tracking slip jumps + 60Hz NTSC head-switching pulse
slipGate = max(0.0, lfoSin(0, 0.31) - (1.0 - err * 0.7));
jitter = 12.0 + lfoSin(1, 1.9) * (err * 35.0) + slipGate * (180.0 + rand() * 40.0);

delayWrite(0, tanh(inL * drv));
delayWrite(1, tanh(inR * drv));

headPulse = pow(phasor(2, 59.94), 12.0) * buzzAmt;

outL = onepole(0, delayRead(0, jitter) + headPulse, p3);
outR = onepole(1, delayRead(1, jitter * 1.03) + headPulse, p3);
)WS"
        },
        {
            "Lo-Fi & Retro Digital",
            "8-Bit Arcade Chiptuneizer",
R"WS(// @name 8-Bit Arcade Chiptuneizer
// @param p1 "Pulse Mix" 0 100 65 "%"
// @param p2 "Pulse Bias" -40 40 15 "%"
// @param p3 "Clock Div" 1 24 6 "x"
// @param p4 "Tone" 1000 16000 6800 " Hz"

@init
cnt = 0;
hL = 0;
hR = 0;

@block
pMix = p1 * 0.01;
bias = p2 * 0.005;
divStep = max(1.0, round(p3));

@sample
env = envFollow(0, 0.5 * (abs(inL) + abs(inR)), 1.5, 65.0);
sqL = ((inL > bias) ? 1.0 : -1.0) * env * 1.35;
sqR = ((inR > bias) ? 1.0 : -1.0) * env * 1.35;

cnt += 1;
if (cnt >= divStep) {
    cnt = 0;
    hL = round(mix(inL, sqL, pMix) * 8.0) / 8.0;
    hR = round(mix(inR, sqR, pMix) * 8.0) / 8.0;
}

outL = svfLp(0, dcblock(0, hL), p4, 0.85);
outR = svfLp(1, dcblock(1, hR), p4, 0.85);
)WS"
        },
        {
            "Lo-Fi & Retro Digital",
            "Underwater Muffled Club Wall",
R"WS(// @name Underwater Muffled Club Wall
// @param p1 "Wall Muffler" 90 1200 280 " Hz"
// @param p2 "Wall Resonance" 0.7 6.0 2.1 ""
// @param p3 "Hallway Echo" 0 70 35 "%"
// @param p4 "Sub Thump" 0 12 5.0 " dB"

@block
echoMix = p3 * 0.01;
thump = db2gain(p4);

@sample
// 24dB/oct muffled wall filter + resonant hallway reflection
mufL = svfLp(1, svfLp(0, inL * thump, p1, p2), p1 * 1.2, 0.8);
mufR = svfLp(3, svfLp(2, inR * thump, p1, p2), p1 * 1.2, 0.8);

hallL = allpassDelay(0, mufL, 0.023 * sr, 0.6);
hallR = allpassDelay(1, mufR, 0.029 * sr, 0.6);

outL = softclip(mix(mufL, hallL, echoMix));
outR = softclip(mix(mufR, hallR, echoMix));
)WS"
        },
        {
            "Lo-Fi & Retro Digital",
            "Aliasing Ring-Sample Decimator",
R"WS(// @name Aliasing Ring-Sample Decimator
// @param p1 "Sample Rate" 300 18000 3400 " Hz"
// @param p2 "Formant Peak" 300 8000 1800 " Hz"
// @param p3 "Peak Q" 0.7 10.0 3.2 ""
// @param p4 "Grit Drive" 0 18 6.0 " dB"

@init
lastPh = 1.0;
latchedL = 0;
latchedR = 0;

@block
drv = db2gain(p4);

@sample
ph = phasor(0, p1);
if (ph < lastPh) {
    latchedL = tanh(inL * drv);
    latchedR = tanh(inR * drv);
}
lastPh = ph;

outL = softclip(latchedL * 0.6 + svfPeak(0, latchedL, p2, p3) * 0.9);
outR = softclip(latchedR * 0.6 + svfPeak(1, latchedR, p2, p3) * 0.9);
)WS"
        },
        {
            "Lo-Fi & Retro Digital",
            "Gramophone 78 RPM Shellac Horn",
R"WS(// @name Gramophone 78 RPM Shellac Horn
// @param p1 "Horn Throat" 450 2200 980 " Hz"
// @param p2 "Shellac Hiss" 0 100 40 "%"
// @param p3 "Governor Wobble" 0 100 45 "%"
// @param p4 "Needle Drive" 0 24 11 " dB"

@block
hiss = (p2 * 0.01) * 0.03;
wob = (p3 * 0.01) * (0.0025 * sr);
drv = db2gain(p4);

@sample
// 78 RPM = 1.3 Hz rotation wobble + dual acoustic brass horn formants
d = 10.0 + lfoSin(0, 1.3) * wob + lfoSin(1, 7.8) * (wob * 0.18);
mono = 0.5 * (inL + inR);
delayWrite(0, mono);

raw = tanh((delayRead(0, d) + rand() * hiss) * drv);
horn = svfBp(0, raw, p1, 2.4) * 1.4 + svfBp(1, raw, p1 * 2.35, 3.0) * 0.9;

outL = softclip(horn);
outR = softclip(horn);
)WS"
        },

        // =====================================================================
        //  9. STEREO, SPATIAL, EQ & MASTERING (10)
        // =====================================================================
        {
            "Stereo, EQ & Mastering",
            "Mid/Side Air & Width",
R"WS(// @name Mid/Side Air & Width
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

sideHigh = svfHp(0, side, p4, 0.707) * width;
airL = svfHp(1, inL, p2, 0.707) * airGain;
airR = svfHp(2, inR, p2, 0.707) * airGain;

outL = mid + sideHigh + airL;
outR = mid - sideHigh + airR;
)WS"
        },
        {
            "Stereo, EQ & Mastering",
            "Pultec Low-End Trickster",
R"WS(// @name Pultec Low-End Trickster
// @param p1 "Sub Boost" 0 12 5.5 " dB"
// @param p2 "Mud Atten" 0 12 4.5 " dB"
// @param p3 "Corner Freq" 30 120 60 " Hz"
// @param p4 "Silky Air" 0 12 3.5 " dB"

@block
boostG = db2gain(p1) - 1.0;
attenG = 1.0 - (1.0 / db2gain(p2));
airG = db2gain(p4) - 1.0;

@sample
// Famous Pultec EQP-1A curve: boost sub shelf while dipping slightly higher mud!
lowBoostL = svfLp(0, inL, p3 * 1.15, 0.85) * boostG;
lowBoostR = svfLp(1, inR, p3 * 1.15, 0.85) * boostG;

mudDipL = svfPeak(2, inL, p3 * 3.4, 1.1) * attenG;
mudDipR = svfPeak(3, inR, p3 * 3.4, 1.1) * attenG;

airL = svfPeak(4, inL, 10500.0, 0.65) * airG;
airR = svfPeak(5, inR, 10500.0, 0.65) * airG;

outL = tanh((inL + lowBoostL - mudDipL + airL) * 1.05);
outR = tanh((inR + lowBoostR - mudDipR + airR) * 1.05);
)WS"
        },
        {
            "Stereo, EQ & Mastering",
            "Baxandall Sweet Tilt EQ",
R"WS(// @name Baxandall Sweet Tilt EQ
// @param p1 "Tilt (Dark/Bri)" -12 12 3.0 " dB"
// @param p2 "Pivot Freq" 250 3000 850 " Hz"
// @param p3 "Low Cut" 15 200 28 " Hz"
// @param p4 "Output Trim" -12 12 0 " dB"

@block
hiGain = db2gain(p1 * 0.5);
loGain = db2gain(-p1 * 0.5);
trim = db2gain(p4);

@sample
cleanL = svfHp(0, inL, p3, 0.707);
cleanR = svfHp(1, inR, p3, 0.707);

loL = onepole(0, cleanL, p2);
loR = onepole(1, cleanR, p2);
hiL = cleanL - loL;
hiR = cleanR - loR;

outL = (loL * loGain + hiL * hiGain) * trim;
outR = (loR * loGain + hiR * hiGain) * trim;
)WS"
        },
        {
            "Stereo, EQ & Mastering",
            "Psychoacoustic Comb Widener",
R"WS(// @name Psychoacoustic Comb Widener
// @param p1 "Width" 0 100 65 "%"
// @param p2 "Comb Space" 3.0 28.0 11.5 " ms"
// @param p3 "Bass Mono" 40 400 160 " Hz"
// @param p4 "Warmth" 2000 18000 11000 " Hz"

@block
amt = p1 * 0.01;
dSamp = (p2 * 0.001) * sr;

@sample
// 100% mono-compatible Lauridsen stereoizer: +side on L, -side on R cancels cleanly in mono!
mono = 0.5 * (inL + inR);
hiMono = svfHp(0, mono, p3, 0.707);
delayWrite(0, onepole(0, hiMono, p4));

sideSynth = allpassDelay(1, delayRead(0, dSamp), 0.0043 * sr, 0.5) * amt * 0.65;

outL = inL + sideSynth;
outR = inR - sideSynth;
)WS"
        },
        {
            "Stereo, EQ & Mastering",
            "Binaural Pinna Room Cues",
R"WS(// @name Binaural Pinna Room Cues
// @param p1 "Azimuth Angle" -90 90 35 " deg"
// @param p2 "Elevation" -45 60 15 " deg"
// @param p3 "Head Shadow" 0 100 75 "%"
// @param p4 "Room Early" 0 60 22 "%"

@block
normAz = p1 / 90.0;
itdMax = 0.00068 * sr; // ~0.68ms human interaural time difference
dL = 4.0 + max(0.0, -normAz) * itdMax;
dR = 4.0 + max(0.0,  normAz) * itdMax;

shadow = p3 * 0.01;
fcL = mix(18000.0, 2600.0, max(0.0, -normAz) * shadow);
fcR = mix(18000.0, 2600.0, max(0.0,  normAz) * shadow);
pinnaNotch = 6800.0 + p2 * 38.0;
early = p4 * 0.01;

@sample
mono = 0.5 * (inL + inR);
delayWrite(0, mono);

earL = svfNotch(0, onepole(0, delayRead(0, dL), fcL), pinnaNotch, 3.0) * (1.0 + normAz * 0.22);
earR = svfNotch(1, onepole(1, delayRead(0, dR), fcR), pinnaNotch * 1.05, 3.0) * (1.0 - normAz * 0.22);

roomL = allpassDelay(1, earR, 0.013 * sr, 0.5) * early;
roomR = allpassDelay(2, earL, 0.017 * sr, 0.5) * early;

outL = earL + roomL;
outR = earR + roomR;
)WS"
        },
        {
            "Stereo, EQ & Mastering",
            "Mid/Side Dynamic Saturator",
R"WS(// @name Mid/Side Dynamic Saturator
// @param p1 "Mid Punch" 0 18 4.0 " dB"
// @param p2 "Side Glow" 0 24 10.5 " dB"
// @param p3 "Side Width" 50 180 120 "%"
// @param p4 "Output Trim" -12 6 -1.5 " dB"

@block
mDrv = db2gain(p1);
sDrv = db2gain(p2);
sWidth = p3 * 0.01;
trim = db2gain(p4);

@sample
mid  = 0.5 * (inL + inR);
side = 0.5 * (inL - inR);

satMid  = tanh(mid * mDrv) / tanh(max(0.5, mDrv));
satSide = tanh(svfHp(0, side, 120.0, 0.707) * sDrv) * 0.85 * sWidth;

outL = (satMid + satSide) * trim;
outR = (satMid - satSide) * trim;
)WS"
        },
        {
            "Stereo, EQ & Mastering",
            "Sub-Bass Mono Anchor & Punch",
R"WS(// @name Sub-Bass Mono Anchor & Punch
// @param p1 "Mono Below" 40 300 135 " Hz"
// @param p2 "Upper Harmonics" 0 100 40 "%"
// @param p3 "Sub Tight Cut" 15 55 28 " Hz"
// @param p4 "Sub Gain" -6 9 2.0 " dB"

@block
harmAmt = p2 * 0.01;
subGain = db2gain(p4);

@sample
loL = svfLp(0, inL, p1, 0.707);
loR = svfLp(1, inR, p1, 0.707);
hiL = svfHp(2, inL, p1, 0.707);
hiR = svfHp(3, inR, p1, 0.707);

monoSub = svfHp(4, 0.5 * (loL + loR), p3, 0.8) * subGain;
// Generate subtle 2nd/3rd upper-bass harmonics so small laptop speakers hear the bassline!
harm = svfBp(5, tanh(monoSub * 2.8), p1 * 1.6, 1.2) * harmAmt;

outL = softclip(monoSub + harm + hiL);
outR = softclip(monoSub + harm + hiR);
)WS"
        },
        {
            "Stereo, EQ & Mastering",
            "Presence & Vocal Exciter",
R"WS(// @name Presence & Vocal Exciter
// @param p1 "Presence Hz" 1500 6000 3200 " Hz"
// @param p2 "Presence Lift" 0 12 4.5 " dB"
// @param p3 "Silk Air" 0 100 45 "%"
// @param p4 "Body Warmth" -6 6 1.5 " dB"

@block
presG = db2gain(p2) - 1.0;
silk = (p3 * 0.01) * 0.45;
bodyG = db2gain(p4) - 1.0;

@sample
bodyL = svfPeak(0, inL, 240.0, 0.9) * bodyG;
bodyR = svfPeak(1, inR, 240.0, 0.9) * bodyG;

presL = svfPeak(2, inL, p1, 1.1) * presG;
presR = svfPeak(3, inR, p1, 1.1) * presG;

airL = tanh(svfHp(4, inL, 7200.0, 0.707) * 2.2) * silk;
airR = tanh(svfHp(5, inR, 7200.0, 0.707) * 2.2) * silk;

outL = softclip(inL + bodyL + presL + airL);
outR = softclip(inR + bodyR + presR + airR);
)WS"
        },
        {
            "Stereo, EQ & Mastering",
            "Stereo Phase Rotator & Allpass",
R"WS(// @name Stereo Phase Rotator & Allpass
// @param p1 "Center Freq" 80 1200 240 " Hz"
// @param p2 "Spread Skew" 0 100 25 "%"
// @param p3 "Soft Ceiling" 0 12 3.0 " dB"
// @param p4 "Blend" 0 100 100 "%"

@block
skew = 1.0 + (p2 * 0.01) * 0.35;
drv = db2gain(p3);
blend = p4 * 0.01;

@sample
// Broadcast symmetrical phase rotator: reduces asymmetrical brass/voice peak-to-RMS ratio!
rL = svfAp(3, svfAp(2, svfAp(1, svfAp(0, inL, p1 * 0.5, 0.707), p1, 0.707), p1 * 2.0, 0.707), p1 * 4.0, 0.707);
rR = svfAp(7, svfAp(6, svfAp(5, svfAp(4, inR, p1 * 0.5 * skew, 0.707), p1 * skew, 0.707), p1 * 2.0 * skew, 0.707), p1 * 4.0 * skew, 0.707);

outL = tanh(mix(inL, rL, blend) * drv) / tanh(max(0.5, drv));
outR = tanh(mix(inR, rR, blend) * drv) / tanh(max(0.5, drv));
)WS"
        },
        {
            "Stereo, EQ & Mastering",
            "Mastering Finalizer Polish",
R"WS(// @name Mastering Finalizer Polish
// @param p1 "Loudness Push" 0 12 3.5 " dB"
// @param p2 "Stereo Width" 50 160 115 "%"
// @param p3 "Air Sheen" 0 8 2.0 " dB"
// @param p4 "Ceiling" -6 0 -0.2 " dB"

@block
push = db2gain(p1);
width = p2 * 0.01;
air = db2gain(p3) - 1.0;
ceilLin = db2gain(p4);

@sample
// 1. Sub-rumble clean highpass at 26 Hz
cL = svfHp(0, inL, 26.0, 0.707);
cR = svfHp(1, inR, 26.0, 0.707);

// 2. Bass-anchored M/S stereo width
mid  = 0.5 * (cL + cR);
side = svfHp(2, 0.5 * (cL - cR), 120.0, 0.707) * width;

wL = mid + side;
wR = mid - side;

// 3. Silky 9.5 kHz air + soft mastering ceiling
sL = (wL + svfHp(3, wL, 9500.0, 0.7) * air) * push;
sR = (wR + svfHp(4, wR, 9500.0, 0.7) * air) * push;

outL = tanh(sL / ceilLin) * ceilLin;
outR = tanh(sR / ceilLin) * ceilLin;
)WS"
        },

        // =====================================================================
        //  10. EXPERIMENTAL, GLITCH, SCI-FI & SOUND DESIGN (10)
        // =====================================================================
        {
            "Experimental & Sci-Fi",
            "Ring-Mod Dalek & Droid Voice",
R"WS(// @name Ring-Mod Dalek & Droid Voice
// @param p1 "Carrier Hz" 15 900 42 " Hz"
// @param p2 "LFO Sweep" 0 100 20 "%"
// @param p3 "Tube Diode" 0 18 8.0 " dB"
// @param p4 "Metallic Tank" 0 80 35 "%"

@block
sweep = p2 * 0.01;
drv = db2gain(p3);
tank = p4 * 0.01;

@sample
freq = p1 * (1.0 + lfoSin(0, 2.2) * sweep * 0.6);
car = lfoSin(1, freq);

rmL = tanh(inL * drv) * car;
rmR = tanh(inR * drv) * car;

combL = allpassDelay(0, rmL, 0.0083 * sr, 0.7);
combR = allpassDelay(1, rmR, 0.0097 * sr, 0.7);

outL = mix(rmL, combL, tank);
outR = mix(rmR, combR, tank);
)WS"
        },
        {
            "Experimental & Sci-Fi",
            "Chaotic Feedback Network",
R"WS(// @name Chaotic Feedback Network
// @param p1 "Chaos Gain" 50 135 96 "%"
// @param p2 "Delay Orbit A" 3 80 19 " ms"
// @param p3 "Delay Orbit B" 3 80 31 " ms"
// @param p4 "Damping" 400 12000 3800 " Hz"

@block
g = p1 * 0.01;
dA = max(2.1, (p2 * 0.001) * sr);
dB = max(2.1, (p3 * 0.001) * sr);

@sample
a = delayRead(0, dA + lfoSin(0, 0.41) * 8.0);
b = delayRead(1, dB + lfoSin(1, 0.53) * 8.0);

// Bounded logistic/sine nonlinear cross-coupling keeps chaos musical without blowing up!
nextA = dcblock(0, onepole(0, tanh(inL + sin(b * 2.1) * g), p4));
nextB = dcblock(1, onepole(1, tanh(inR + sin(a * 2.1) * g), p4));

delayWrite(0, nextA);
delayWrite(1, nextB);

outL = nextA * 0.8;
outR = nextB * 0.8;
)WS"
        },
        {
            "Experimental & Sci-Fi",
            "Spectral Comb Chord Bank",
R"WS(// @name Spectral Comb Chord Bank
// @param p1 "Root MIDI" 36 84 60 " note"
// @param p2 "Chord Type" 0 2 1 ""
// @param p3 "Decay FB" 30 98 90 "%"
// @param p4 "Tone" 800 14000 6200 " Hz"

@block
// 0 = Min7 (0,3,7,10), 1 = Maj7 (0,4,7,11), 2 = Sus9 (0,5,7,14)
third = (p2 < 0.5) ? 3.0 : ((p2 < 1.5) ? 4.0 : 5.0);
sev   = (p2 < 0.5) ? 10.0 : ((p2 < 1.5) ? 11.0 : 14.0);

d0 = max(2.1, sr / mtof(p1));
d1 = max(2.1, sr / mtof(p1 + third));
d2 = max(2.1, sr / mtof(p1 + 7.0));
d3 = max(2.1, sr / mtof(p1 + sev));
fb = p3 * 0.01;

@sample
inMono = 0.25 * (inL + inR);
v0 = onepole(0, inMono + delayRead(0, d0) * fb, p4);
v1 = onepole(1, inMono + delayRead(1, d1) * fb, p4);
v2 = onepole(2, inMono + delayRead(2, d2) * fb, p4);
v3 = onepole(3, inMono + delayRead(3, d3) * fb, p4);

delayWrite(0, dcblock(0, softclip(v0)));
delayWrite(1, dcblock(1, softclip(v1)));
delayWrite(2, dcblock(2, softclip(v2)));
delayWrite(3, dcblock(3, softclip(v3)));

outL = (v0 + v2) * 0.7;
outR = (v1 + v3) * 0.7;
)WS"
        },
        {
            "Experimental & Sci-Fi",
            "Laser Dispersive Chirp Zap",
R"WS(// @name Laser Dispersive Chirp Zap
// @param p1 "Chirp Freq" 200 4000 1100 " Hz"
// @param p2 "Env Sweep" 0 8000 4200 " Hz"
// @param p3 "Dispersion Q" 0.8 10.0 3.8 ""
// @param p4 "FeedbackPew" 0 85 52 "%"

@init
fbL = 0;
fbR = 0;

@block
fb = p4 * 0.01;

@sample
env = envFollow(0, 0.5 * (abs(inL) + abs(inR)), 0.5, 95.0);
fc = clamp(p1 + env * p2 * 2.5, 80.0, 15000.0);

// 6 cascaded high-Q allpass filters turn sharp transients into Star Wars blaster chirps!
zL = inL + fbL * fb;
zL = svfAp(5, svfAp(4, svfAp(3, svfAp(2, svfAp(1, svfAp(0, zL, fc, p3), fc, p3), fc, p3), fc, p3), fc, p3), fc, p3);
fbL = tanh(zL);

zR = inR + fbR * fb;
zR = svfAp(11, svfAp(10, svfAp(9, svfAp(8, svfAp(7, svfAp(6, zR, fc * 1.08, p3), fc * 1.08, p3), fc * 1.08, p3), fc * 1.08, p3), fc * 1.08, p3), fc * 1.08, p3);
fbR = tanh(zR);

outL = zL;
outR = zR;
)WS"
        },
        {
            "Experimental & Sci-Fi",
            "Rhythmic Trance Gate Chopper",
R"WS(// @name Rhythmic Trance Gate Chopper
// @param p1 "Gate Rate" 1.0 20.0 8.0 " Hz"
// @param p2 "Duty Width" 10 90 48 "%"
// @param p3 "Smooth Edge" 1.0 40.0 6.0 " ms"
// @param p4 "Stereo Ping" 0 50 25 "%"

@block
duty = p2 * 0.01;
stOffset = p4 * 0.01;

@sample
phL = phasor(0, p1);
phR = fract(phL + stOffset);

rawL = (phL < duty) ? 1.0 : 0.0;
rawR = (phR < duty) ? 1.0 : 0.0;

gL = envFollow(0, rawL, p3, p3 * 1.8);
gR = envFollow(1, rawR, p3, p3 * 1.8);

outL = svfLp(0, inL * gL, 450.0 + gL * 16500.0, 1.3);
outR = svfLp(1, inR * gR, 450.0 + gR * 16500.0, 1.3);
)WS"
        },
        {
            "Experimental & Sci-Fi",
            "Granular Scatter Cloud",
R"WS(// @name Granular Scatter Cloud
// @param p1 "Grain Size" 30 250 110 " ms"
// @param p2 "Scatter Span" 20 800 320 " ms"
// @param p3 "Pitch Shimmer" -12 12 0 " st"
// @param p4 "Feedback" 0 75 35 "%"

@block
winSec = p1 * 0.001;
winSamp = winSec * sr;
spanSamp = (p2 * 0.001) * sr;
drift = (1.0 - pow(2.0, p3 / 12.0)) / winSec;
fb = p4 * 0.01;

@sample
// 4 overlapping Hann-windowed Hermite delay grains with organic LFO position spray!
p0 = phasor(0, drift + 0.37);
p1g = fract(p0 + 0.25);
p2g = fract(p0 + 0.50);
p3g = fract(p0 + 0.75);

w0 = 0.5 - 0.5 * cos(p0 * twopi);
w1 = 0.5 - 0.5 * cos(p1g * twopi);
w2 = 0.5 - 0.5 * cos(p2g * twopi);
w3 = 0.5 - 0.5 * cos(p3g * twopi);

sprayA = (0.5 + 0.5 * lfoSin(1, 0.29)) * spanSamp;
sprayB = (0.5 + 0.5 * lfoSin(2, 0.43)) * spanSamp;

g0 = delayRead(0, 8.0 + sprayA + p0 * winSamp) * w0;
g1 = delayRead(1, 8.0 + sprayB + p1g * winSamp) * w1;
g2 = delayRead(0, 8.0 + sprayB * 0.7 + p2g * winSamp) * w2;
g3 = delayRead(1, 8.0 + sprayA * 0.7 + p3g * winSamp) * w3;

cloudL = g0 + g2;
cloudR = g1 + g3;

delayWrite(0, softclip(inL + cloudR * fb));
delayWrite(1, softclip(inR + cloudL * fb));

outL = cloudL;
outR = cloudR;
)WS"
        },
        {
            "Experimental & Sci-Fi",
            "FM Audio-Rate Cross Modulator",
R"WS(// @name FM Audio-Rate Cross Modulator
// @param p1 "FM Index" 0 100 42 "%"
// @param p2 "ModOsc Freq" 30 1500 220 " Hz"
// @param p3 "Self-FM Amt" 0 100 50 "%"
// @param p4 "Tone Tamer" 600 16000 6500 " Hz"

@block
idxSamp = (p1 * 0.01) * (0.0035 * sr);
selfAmt = p3 * 0.01;
center = idxSamp + 12.0;

@sample
delayWrite(0, inL);
delayWrite(1, inR);

modOsc = lfoSin(0, p2);
modSigL = mix(modOsc, inR, selfAmt);
modSigR = mix(modOsc, inL, selfAmt);

fmL = delayRead(0, center + modSigL * idxSamp);
fmR = delayRead(1, center + modSigR * idxSamp);

outL = svfLp(0, fmL, p4, 0.9);
outR = svfLp(1, fmR, p4, 0.9);
)WS"
        },
        {
            "Experimental & Sci-Fi",
            "Random Glitch Tape Stopper",
R"WS(// @name Random Glitch Tape Stopper
// @param p1 "Brake Trigger" 0 1 0 ""
// @param p2 "Auto Cycle Hz" 0 4.0 0.5 " Hz"
// @param p3 "Brake Inertia" 20 800 260 " ms"
// @param p4 "Spin-Up Speed" 20 600 120 " ms"

@init
readLag = 4.0;

@sample
autoBrake = (p2 > 0.02 && phasor(0, p2) > 0.78) ? 1.0 : 0.0;
stopping = (p1 >= 0.5 || autoBrake > 0.5) ? 1.0 : 0.0;

// Smoothly ramp tape speed down to 0 during brake, back to 1.0 on release!
tapeSpeed = 1.0 - envFollow(0, stopping, p3, p4);

delayWrite(0, inL);
delayWrite(1, inR);

if (stopping > 0.5 || tapeSpeed < 0.995) {
    readLag = clamp(readLag + (1.0 - tapeSpeed), 4.0, sr * 1.8);
} else {
    readLag = mix(readLag, 4.0, 0.02);
}

outL = delayRead(0, readLag) * tapeSpeed;
outR = delayRead(1, readLag) * tapeSpeed;
)WS"
        },
        {
            "Experimental & Sci-Fi",
            "Bitwise-Style Modulo Folder",
R"WS(// @name Bitwise-Style Modulo Folder
// @param p1 "Drive Gain" 1.0 16.0 4.5 "x"
// @param p2 "Wrap Span" 0.15 1.5 0.55 ""
// @param p3 "Resonant Cut" 250 14000 3800 " Hz"
// @param p4 "Resonance" 0.7 10.0 2.8 ""

@sample
xL = inL * p1;
xR = inR * p1;

// Modular arithmetic wrap + fractional sawtooth tear
mL = wrap(xL, -p2, p2) / p2;
mR = wrap(xR, -p2, p2) / p2;

gateEnv = clamp(envFollow(0, 0.5 * (abs(inL) + abs(inR)), 1.0, 60.0) * 8.0, 0.0, 1.0);

outL = svfLp(0, dcblock(0, mL * gateEnv), p3, p4) * 0.7;
outR = svfLp(1, dcblock(1, mR * gateEnv), p3, p4) * 0.7;
)WS"
        },
        {
            "Experimental & Sci-Fi",
            "Alien Bio-Sonar Cavern",
R"WS(// @name Alien Bio-Sonar Cavern
// @param p1 "Sonar Rate" 1.0 18.0 6.5 " Hz"
// @param p2 "Bio Freq" 300 5000 1350 " Hz"
// @param p3 "Cavern Echo" 80 750 310 " ms"
// @param p4 "Decay" 0 90 62 "%"

@init
lastPh = 1.0;
pingPitch = 1200.0;

@block
dSamp = (p3 * 0.001) * sr;
fb = p4 * 0.01;

@sample
ph = phasor(0, p1);
if (ph < lastPh) {
    pingPitch = clamp(p2 * pow(2.0, rand() * 1.4), 180.0, 9000.0);
}
lastPh = ph;

pingL = svfPeak(0, inL, pingPitch, 9.0) * 1.8;
pingR = svfPeak(1, inR, pingPitch * 1.12, 9.0) * 1.8;

eL = delayRead(0, dSamp);
eR = delayRead(1, dSamp * 1.19);

delayWrite(0, onepole(0, softclip(pingL + eR * fb), 5800.0));
delayWrite(1, onepole(1, softclip(pingR + eL * fb), 5800.0));

outL = pingL * 0.5 + eL * 0.85;
outR = pingR * 0.5 + eR * 0.85;
)WS"
        }
    };
    return presets;
}

juce::String WaveScriptCompiler::getLanguageQuickReference()
{
    return
        "HEADERS:  // @name Title   |   // @param p1 \"Drive\" 0 24 9 \" dB\"  (p1..p4)   |   100 Factory DSP Examples Included!\n"
        "SECTIONS: @init (once)  |  @block (once per buffer)  |  @sample (every stereo frame)\n"
        "BUILT-IN VARS: inL, inR (read), outL, outR (write), sr, time, sampleIndex, blockSize, p1..p4, wet, pi, twopi\n"
        "MATH: sin cos tan tanh atan atan2 abs sqrt pow exp log floor ceil round fract sign min max clamp(x,lo,hi) mix(a,b,t) wrap(x,lo,hi) db2gain gain2db mtof softclip rand()\n"
        "STATEFUL DSP: delayWrite/delayRead(0..7, samp)  |  allpassDelay(0..7, x, samp, g)  |  svfLp/svfHp/svfBp/svfNotch/svfAp/svfPeak(0..15, x, hz, q)  |  onepole/dcblock(0..15, ...)  |  phasor/lfoSin/lfoTri(0..15, hz)  |  envFollow(0..7, x, atkMs, relMs)";
}

} // namespace openwav
