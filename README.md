# OWMB - OpenWav Media Browser (Audio Plugin & Standalone App)

**OWMB** (OpenWav Media Browser) is an open-source audio plugin (VST3, AU, and Standalone) for browsing, editing, sampling, and playing sounds. Built with JUCE 8 and C++17, it brings together a fast sample library browser, a 3D sound cloud, a waveform & spectral audio editor, a multi-zone playable sampler with a VST auto-sampler, a 30-effect rack, and a post-production cue sheet in one app.

## Visual Tour & Workspaces

Explore the main views inside OWMB (or press `Cmd/Ctrl + K` anywhere to open the Quick Command Palette):

### 1. List Browser, Folders, Waveform Transport & Recall Pads
Browse your samples in a clean list or folder tree with instant search, multi-tag filtering (AND/OR), and format filters (`.WAV`, `.MP3`, `.FLAC`, `.OGG`, `.AIFF`). Preview sounds on the bottom waveform bar with auto-slicing and Loris resynthesis, drag files straight into your DAW, or stash samples and editor selections on the persistent 16-slot **Recall Pads** strip directly below the transport.

![OWMB List Browser View](docs/screenshots/01-list-browser.png)

### 2. 3D Cloud Visualizer
Explore thousands of samples in a 2D or 3D space grouped by how they sound. Spin and zoom the camera, hover to preview sounds, and launch additive resynthesis.

![OWMB 3D Cloud Constellation View](docs/screenshots/02-3d-cloud.png)

### 3. Online Cloud Soundbank Library
Browse, preview, and download soundbanks and sample packs from cloud storage directly into your local library.

![OWMB Online Soundbank Library View](docs/screenshots/03-online-library.png)

### 3b. OWMB Community Libraries (owmbaudio.com)
Discover, preview, download, and manage community-contributed sample packs and multi-sampled instruments directly inside OWMB, with one-click **Load to Rack** (or **Replace Current Sampler**), category/format filtering, tags, and a built-in detail inspector.

![OWMB Community Libraries View](docs/screenshots/11-community-libraries.png)

### 4. Multi-Lane Instrument Recorder, Projects & Chromatic Tuner
Capture multi-take instrument sessions across independent scrollable lanes—each with its own playback transport, waveform trim handles (`S`/`E`), **ARM/Play/Edit/Dup/M/X** controls, and inline **Root / Auto Pitch / Key Range / Velocity Range / RR** Sample Map assignment. Includes `.owmbrec` **New / Open / Save / Save As** project persistence, live stereo input meters, count-in metronome, and a built-in real-time **YIN Chromatic Tuner** with one-click **Use Root**.

![OWMB Audio Sample Recorder & EQ View](docs/screenshots/04-recorder-eq.png)

### 5. Sound Analysis
Inspect any sample's acoustic traits with a radar chart showing Zero Crossing Rate, Crest Factor, High-Frequency Energy, and Envelope Decay.

![OWMB Acoustic Fingerprint & Analysis View](docs/screenshots/05-acoustic-analysis.png)

### 6. Waveform & Spectral Audio Editor
Edit files explicitly sent to the Editor with an **independent Play / Stop / Loop transport**, multi-step **Undo/Redo** (`Cmd/Ctrl+Z`), Peak dBFS & RMS readouts, zoom/scroll, zero-crossing snapping, **Delete Selection** (ripple delete), **Drag Sel** (drag time selections straight to Recall Pads, Sample Map, or your DAW), **Loop Seam** auditioning, crop/reverse/normalize/trim, **Send to Recorder** round-trip editing, and **Save to Library** or **Send to Sample Map**. Switch to **Spectral View** to draw, move, or resize Box, Time, Frequency, Lasso, and Oval selections to heal, denoise, de-click, de-clip, de-plosive, de-ess, de-bleed, isolate, boost, or remove frequencies.

![OWMB Waveform Editor & Slicer View](docs/screenshots/06-waveform-editor.png)
![OWMB Spectral Audio Editor View](docs/screenshots/07-spectral-editor.png)

### 7. Sample Mapper & Instrument Builder
Turn samples into playable instruments (pianos, drum kits, synths, pads) with MIDI input, sustain pedal, and pitch bend support:
- **Key & Velocity Mapping**: Drag, resize, auto-pitch, auto-chromatic map, auto-velocity spread, and set Round Robin (RR) layers on an interactive keybed.
- **Note-Off (Release) Sounds**: Assign samples to trigger when a key is released (like piano key/damper sounds) and filter the grid by **All**, **Note-On Only**, **Release Only**, or **RR Group**.
- **One-Click Instrument Presets**: Quick setups for **Piano**, **Drum Kit**, **Synth Lead / Bass**, and **Lush Pad / Strings**.
- **URL & GitHub Instrument Download**: Download `.zip`, `.sfz`, `.owmap`, `.samplemap`, or `.xml` instruments from any web link, Dropbox, Google Drive, or GitHub repo (`owner/repo`).
- **VST3 / AU Auto-Sampler**: Automatically sample any external VST3/AU plugin across keys, velocities, and round robins—including optional **Note-Off (Release)** capture—and export ready-to-play `.sfz` and Sample Map instruments.

![OWMB Sample Map Editor View](docs/screenshots/08-sample-map.png)

### 8. 30-Effect Modular Rack & WaveScript Live DSP
Shape your sampler instruments in real time with a reorderable effects rack featuring **30 DSP modules**, **36 multi-unit rack chains**, and **100 WaveScript DSP examples**:
- **WaveScript Live DSP (User Code Module)**: Write real-time `@init`, `@block`, and `@sample` audio DSP algorithms in the built-in IDE (`Cmd/Ctrl + Enter` lock-free hot-swap) or browse **100 factory scripts** across 10 categories.
- **Lo-Fi & Creative**: **Live Granulator** (with Freeze mode, grain size, density, pitch, spray, and stereo spread), **Tape Wow & Flutter**, and **Vintage Bitcrusher**.
- **Spatial & Time**: **Shimmer Reverb**, **Studio Reverb**, **Stereo Delay**, **Tape & BBD Flanger**, and **Stereo Width & Imager**.
- **Dynamics & Tone**: **Transient Shaper**, **Global ADSR Envelope**, **VCA Compressor**, **3-Band Parametric EQ**, **Multi-Mode SVF Filter**, **Analog Saturation**, **Dynamic Auto-Wah**, and **Amp & Cabinet Simulator**.
- **Modulation & Pitch**: **Stereo Chorus**, **Analog Phaser**, **Pitch Harmonizer**, **Tremolo & Auto-Panner**, and **Metallic Ring Modulator**.
- **Synth & MIDI Modules**: **Wavetable Synth**, **DaisySP Synth**, **TinySoundFont (SF2)**, **Convolution Reverb**, **SFX Generator**, and MIDI **Chord Progression**, **MIDI LFO**, and **Arpeggiator**.

![OWMB Effects Rack View](docs/screenshots/09-effects-rack.png)

### 8b. Multi-Instrument Sampler Rack
Load and layer multiple instruments simultaneously across independent MIDI channels and stereo output buses, with per-slot Gain, Pan, Transpose, Attack/Release, Mute/Solo, and direct **Edit Map** access.

![OWMB Sampler Rack Multi-Instrument View](docs/screenshots/12-sampler-rack.png)
![OWMB Sampler Rack Single Instrument View](docs/screenshots/12-sampler-rack-single.png)

### 8c. Multi-Out & 8-Bus Stereo Mixer
Route rack instruments across 8 independent stereo output buses (`OUT 1-2` through `OUT 15-16`) with dedicated faders, pan knobs, Mute/Solo, **Sum Inactive** toggle, **Auto-Route**, and Master metering.

![OWMB Multi-Out & 8-Bus Mixer View](docs/screenshots/13-multi-out-mixer.png)

### 9. Cue Sheet (Used Samples Spreadsheet)
Keep track of every sample and trimmed region used in your project for post-production documentation. Automatically logs samples sent to the Sample Map, auto-sliced, or saved from the Editor; lets you edit **Scene / Track** and **Notes** inline, audition cues, and export a **CSV** spreadsheet.

![OWMB Cue Sheet & Used Samples View](docs/screenshots/10-cue-sheet.png)

---

## Key Features

- **Fast Sample Browser & Tagging**: Multi-threaded library scanner that skips unchanged files on rescan, instant search backed by an in-memory trigram index, tag cloud, and Boolean (AND/OR) tag filtering.
- **Quick Command Palette (`Cmd/Ctrl + K`)**: Jump to any view, run actions, or search and load samples from anywhere in the app.
- **3D & 2D Sound Cloud**: Explore your library visually by sound similarity with real-time additive resynthesis.
- **Waveform & Spectral Editor**: Non-destructive editing with multi-step Undo/Redo, Peak/RMS meters, Loop Seam preview, and spectral repair/denoise/gain tools.
- **Playable Multi-Zone Sampler & Auto-Sampler**: Supports Note-On & Note-Off (Release) triggers, Round Robins, velocity curves, sustain pedal, pitch bend, SFZ/ZIP import, URL/GitHub downloads, and offline VST3/AU auto-sampling.
- **30-Effect Performance Rack**: Real-time Live Granulator, Shimmer Reverb, Tape Wow & Flutter, Transient Shaper, EQ, Compression, Delays, Modulation, plus wavetable/DaisySP/SF2 synth and MIDI modules.
- **Post-Production Cue Sheet**: Spreadsheet log of all used samples and time regions with CSV export.
- **DAW Drag-and-Drop**: Drag samples or edited selections straight into Ableton Live, FL Studio, Logic Pro, Reaper, Cubase, or Bitwig (on macOS, hold `Control` while dragging if needed).
- **Cross-Platform**: Runs on Windows 11, macOS (Apple Silicon & Intel), and Linux.

## Keyboard Shortcuts

| Key | Action |
| :--- | :--- |
| `Cmd/Ctrl + K` | Open Quick Command Palette |
| `Space` | Play / Pause |
| `Shift + Space` | Play Selection (in Editor) |
| `Cmd/Ctrl + Z` | Undo Edit (in Editor) |
| `Cmd/Ctrl + Shift + Z` | Redo Edit (in Editor) |
| `Z` / `N` / `R` / `C` | Snap 0-X / Normalize / Reverse / Crop (in Editor) |
| `+` / `-` | Zoom In / Zoom Out |
| `Delete` / `Backspace` | Silence Selection (Editor) or Remove Selected Zone/Cue |
| `Escape` | Close Dialogs / Deselect |

---

## Download & Releases

Pre-built binaries and installers for **Windows 11**, **macOS** (Universal for Apple Silicon & Intel), and **Linux Distros** are available under [GitHub Releases](https://github.com/samplaman/owmb/releases).

- **Microsoft Store / Standalone (.exe)**: `OWMB-MicrosoftStore-Standalone.exe` (Unzipped Direct Executable)
- **Windows Installer (.exe)**: `OWMB-MicrosoftStore-Installer.exe` / `OWMB-Installer.exe` (Unzipped Setup Installer)
- **Windows 11 Bundle (.zip)**: `OWMB-Windows-11-x64.zip` (VST3 Plugin & Standalone `.exe`)
- **macOS Universal Installer (.pkg / .dmg)**: `OWMB-macOS-Universal-Installer.pkg` / `OWMB-macOS-Universal-Installer.dmg` / `OWMB-macOS-Universal.dmg` (VST3, AU & App for Apple Silicon & Intel)
- **Linux Distros (.tar.gz)**: `OWMB-Linux-Distros-x64.tar.gz` (VST3 Plugin & Standalone Executable)

> [!TIP]
> **macOS Installation & Gatekeeper**:
> - **Native Package Installer (`.pkg`)**: Run `OWMB-macOS-Universal-Installer.pkg` to install the standalone application (`/Applications`), VST3 (`/Library/Audio/Plug-Ins/VST3`), and AU Component (`/Library/Audio/Plug-Ins/Components`).
> - **Disk Image Installer (`.dmg`)**: You can also open `OWMB-macOS-Universal-Installer.dmg` and drag the app and plugins into the folder shortcuts.
> - If macOS Gatekeeper displays an "unidentified developer" prompt, Control-click (or right-click) the `.pkg` and select **Open**, or navigate to **System Settings > Privacy & Security** and click **Open Anyway**.

---

## WaveScript Live DSP Scripting Reference

OWMB includes **WaveScript DSP**, a zero-allocation, real-time audio scripting language and built-in IDE inside the Effects Rack (**+ Add Effect > WaveScript DSP**). Scripts compile directly into flat 64-bit register bytecode (`1,024` registers, zero heap allocations, and zero locks on the audio thread) and hot-swap live while audio is playing. Every WaveScript module exposes 4 custom hardware knobs (`p1`–`p4`) plus `Mix` that can be automated or bound to custom instrument controls in **Knob Edit View**, saved/loaded as `.owdsp` files, or chosen from **100 built-in factory DSP examples** across 10 categories.

### 1. Header Directives & Execution Sections

Declare your module name and up to 4 custom rotary knobs at the top of a script using `// @name` and `// @param`, then organize code into `@init`, `@block`, and `@sample` sections:

```c
// @name Ping-Pong Mod Delay
// @param p1 "Time" 30 950 320 " ms"
// @param p2 "Feedback" 0 92 48 "%"
// @param p3 "Mod Depth" 0 100 28 "%"
// @param p4 "Damping" 600 14000 4800 " Hz"

@init
// Runs once when compiled or reset (initialize state variables)
phase = 0;

@block
// Runs once per audio buffer (precompute dB/Hz/sample scalars outside the tight loop)
baseSamples = (p1 * 0.001) * sr;
fb = p2 * 0.01;
modSamples = (p3 * 0.01) * (0.0025 * sr);

@sample
// Runs every stereo sample frame (read inL/inR, write outL/outR)
modL = lfoSin(0, 0.65) * modSamples;
modR = lfoSin(1, 0.71) * modSamples;

tapL = delayRead(0, baseSamples + modL);
tapR = delayRead(1, baseSamples * 0.75 - modR);

delayWrite(0, softclip(onepole(0, inL + tapR * fb, p4)));
delayWrite(1, softclip(onepole(1, inR + tapL * fb, p4)));

outL = tapL;
outR = tapR;
```

### 2. Built-In Audio Variables

| Variable | Access | Description |
| :--- | :--- | :--- |
| `inL`, `inR` | Read-only | Current stereo input sample frame (`-1.0` to `+1.0` nominal) |
| `outL`, `outR` | Read / Write | Current stereo output sample frame (defaults to `inL`, `inR`) |
| `p1`, `p2`, `p3`, `p4` | Read-only | Current values of the 4 custom `@param` rack knobs |
| `wet` | Read-only | Module wet/dry mix (`0.0` to `1.0`) |
| `sr` (or `srate`) | Read-only | Host audio sample rate in Hz (e.g., `44100.0`, `48000.0`) |
| `blockSize` | Read-only | Number of samples in the current audio block |
| `sampleIndex` | Read-only | Monotonic 64-bit sample frame counter since reset |
| `time` | Read-only | Elapsed playback time in seconds (`sampleIndex / sr`) |
| `pi`, `twopi` | Read-only | Mathematical constants $\pi$ and $2\pi$ |

### 3. Language Syntax & Control Flow

- **Variables**: Any identifier assigned (`gain = 0.5;`) becomes a persistent 64-bit floating-point register across `@init`, `@block`, and `@sample`.
- **Operators**: `+`, `-`, `*`, `/`, `%`, compound assignments (`+=`, `-=`, `*=`, `/=`), comparisons (`==`, `!=`, `<`, `<=`, `>`, `>=`), and boolean logic (`&&`, `||`, `!`).
- **Branching**: `if (cond) { ... } else { ... }` and inline ternary expressions `cond ? a : b`.

### 4. Built-In Real-Time DSP & Math Functions

| Category | Functions & Signatures | Description |
| :--- | :--- | :--- |
| **SVF Filters** *(slots `0..15`)* | `svfLp(slot, x, hz, q)`<br>`svfHp(slot, x, hz, q)`<br>`svfBp(slot, x, hz, q)`<br>`svfPeak(slot, x, hz, q)`<br>`svfNotch(slot, x, hz, q)`<br>`svfAp(slot, x, hz, q)` | Zero-delay Cytomic trapezoidal State-Variable Filters (Lowpass, Highpass, Bandpass, unity-gain Bell/Formant Peak, Notch, and 2-pole Allpass; `q` `0.25..24.0`). |
| **Utility Filters** *(slots `0..15`)* | `onepole(slot, x, hz)`<br>`dcblock(slot, x)` | 6 dB/oct one-pole lowpass / parameter smoother, and 15 Hz DC offset blocker. |
| **Delays & Diffusers** *(slots `0..7`)* | `delayRead(slot, samples)`<br>`delayWrite(slot, x)`<br>`allpassDelay(slot, x, samples, g)` | Pre-allocated 2-second delay lines per slot with 4-point Hermite cubic interpolation and single-call Schroeder/Dattorro allpass diffusion (`g` `-0.95..0.95`). |
| **Oscillators** *(slots `0..15`)* | `lfoSin(slot, hz)`<br>`lfoTri(slot, hz)`<br>`phasor(slot, hz)` | Phase-continuous bipolar sine/triangle LFOs (`-1..+1`) and unipolar ramp phasors (`0..1`, supports negative frequencies). |
| **Dynamics** *(slots `0..7`)* | `envFollow(slot, x, atkMs, relMs)` | Smooth peak/envelope follower with independent attack and release times in ms. |
| **Audio Conversions** | `db2gain(db)`, `gain2db(lin)`, `mtof(note)` | Decibel/linear gain conversions and MIDI note-to-Hz (`60` -> `261.63 Hz`). |
| **Shaping & Mix** | `tanh(x)`, `softclip(x)`, `mix(a, b, t)`, `clamp(x, lo, hi)`, `wrap(x, lo, hi)`, `rand()` | Analog saturation, fast soft clipping, linear crossfade (`t` `0..1`), clamping, modular wrapping, and bipolar white noise. |
| **Standard Math** | `sin`, `cos`, `tan`, `atan`, `atan2(y,x)`, `abs`, `sqrt`, `pow(x,y)`, `exp`, `log`, `log10`, `floor`, `ceil`, `round`, `fract`, `sign`, `min`, `max` | Safe real-time math intrinsics (protected against NaN, Inf, and divide-by-zero). |

### 5. WaveScript IDE Keyboard Shortcuts

| Shortcut | Action |
| :--- | :--- |
| `Cmd/Ctrl + Enter` | Compile & hot-swap script onto the live audio thread |
| `Ctrl + Space` / `Alt + Space` | Open context-aware DSP function & variable autocomplete |
| `Cmd/Ctrl + /` | Toggle `//` line comments on current line or selection |
| `Cmd/Ctrl + D` | Duplicate current line or selection |
| `Alt + Up` / `Alt + Down` | Move current line up or down |
| `Shift + Alt + F` | Auto-format document indentation |
| `Cmd/Ctrl + F` | Toggle inline Find & Replace bar |
| `Cmd/Ctrl + =` / `-` / `0` | Zoom editor font size in, out, or reset to `13pt` |

---

## Building OWMB Locally

### Requirements
- **CMake** 3.22 or higher
- C++17 compatible compiler (Visual Studio 2022 / MSVC, Clang, or GCC)
- **Git** (for automatically fetching JUCE 8 via CMake `FetchContent`)

### Build Steps

#### macOS (Universal: Apple Silicon & Intel)
```bash
# Clone the repository
git clone https://github.com/samplaman/owmb.git
cd owmb

# Option A: Use the macOS build helper script
./build-macos.sh

# Option B: Manual CMake configuration
cmake -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="10.15"
cmake --build build --config Release -j 4
```

#### Windows & Linux
```bash
# Configure build directory with CMake
cmake -B build -DCMAKE_BUILD_TYPE=Release

# Compile VST3 & Standalone targets
cmake --build build --config Release -j 4
```

The compiled binaries will be output in:
- **VST3 Plugin**: `build/OpenWav_artefacts/Release/VST3/OWMB.vst3`
- **AU Plugin (macOS)**: `build/OpenWav_artefacts/Release/AU/OWMB.component`
- **Standalone App**: `build/OpenWav_artefacts/Release/Standalone/OWMB.app` (macOS) or `OWMB.exe` (Windows)

### Running the Tests

Unit tests cover the SFZ parser, the search index, tag/database helpers, the WaveScript compiler,
and the persisted waveform-peak cache. They run headless (no display needed) and are built as a
separate target:

```bash
cmake -B build -DOWMB_BUILD_TESTS=ON
cmake --build build --target owmb_tests -j 4
ctest --test-dir build          # or ./build/owmb_tests [suite-filter]
```

See [tests/README.md](tests/README.md) for the harness and how to add a case.

### macOS Code Signing & Notarization
See [docs/MACOS_CODESIGNING_GUIDE.md](docs/MACOS_CODESIGNING_GUIDE.md) for full instructions on signing and notarizing with your Apple Developer Account (Developer ID Application).

---

## Architecture & Project Structure

```
owmb/
├── CMakeLists.txt              # CMake build configuration (pinned JUCE 8 + deps via FetchContent)
├── CMakePresets.json
├── LICENSE                     # AGPL-3.0-or-later
├── THIRD_PARTY_LICENSES.md     # Per-dependency licenses and how they combine
├── .github/workflows/          # CI/CD: release builds & web deploy
│   ├── release.yml             # Windows 11 & Linux matrix release builder
│   └── deploy-web.yml
├── docs/                       # Project documentation & preview screenshots
│   ├── MACOS_CODESIGNING_GUIDE.md
│   └── screenshots/            # High-resolution screenshots of all workspaces
│       ├── 01-list-browser.png
│       ├── 02-3d-cloud.png
│       ├── 03-online-library.png
│       ├── 04-recorder-eq.png
│       ├── 05-acoustic-analysis.png
│       ├── 06-waveform-editor.png
│       ├── 07-spectral-editor.png
│       ├── 08-sample-map.png
│       ├── 09-effects-rack.png
│       ├── 10-cue-sheet.png
│       ├── 11-community-libraries.png
│       ├── 12-sampler-rack-single.png
│       ├── 12-sampler-rack.png
│       └── 13-multi-out-mixer.png
├── tests/                      # Headless unit tests (see "Running the Tests")
│   ├── TestFramework.h         # Assertion & test-registry macros
│   ├── README.md               # Harness conventions & what is covered
│   ├── main.cpp
│   ├── TestSfzParser.cpp
│   ├── TestSearchIndex.cpp
│   ├── TestTagDatabase.cpp
│   ├── TestWaveScript.cpp
│   └── TestWaveformPeakCache.cpp
├── ThirdParty/
│   └── loris/                  # GPL-2.0-or-later additive resynthesis library
└── Source/
    ├── AI/                     # Embedding-based similarity search & AI kit builder
    │   ├── AudioEmbeddingEngine.h / .cpp
    │   └── AiKitBuilder.h / .cpp
    ├── Audio/                  # Asynchronous sample transport engine & DSP
    │   ├── AudioEngine.h / .cpp                # Read-ahead transport, sampler rack, waveform cache
    │   ├── PerformanceRackDSP.h / .cpp         # 30-module effects rack
    │   ├── WaveScriptDSP.h / .cpp              # User-code DSP compiler & interpreter
    │   ├── WaveScriptPresets.cpp               # 100 factory scripts
    │   ├── AutoSamplerEngine.h / .cpp          # External VST3/AU auto-sampling
    │   ├── LorisResynthesizer.h / .cpp         # Additive resynthesis (Loris)
    │   └── WavetableConverter.h / .cpp
    ├── Database/               # Persistent JSON metadata library & tag manager
    │   ├── TagDatabaseManager.h / .cpp
    │   └── SearchIndex.h / .cpp                # Trigram inverted index for library search
    ├── Models/                 # MediaItem, plugin state & instrument-format parsers
    │   ├── MediaItem.h
    │   ├── PluginState.h
    │   ├── SfzParser.h / .cpp
    │   ├── SoundFont2Format.h / .cpp
    │   ├── Exs24Format.h / .cpp
    │   ├── HiseSampleMapFormat.h / .cpp
    │   ├── MpcXpmFormat.h / .cpp
    │   ├── AbletonAdvFormat.h / .cpp
    │   ├── BitwigMultisampleFormat.h / .cpp
    │   ├── DecentSamplerFormat.h / .cpp
    │   └── SoundboxFormat.h / .cpp
    ├── Network/                # LocalSend & mobile sync
    │   ├── LocalSendManager.h / .cpp
    │   └── MobileSyncManager.h / .cpp
    ├── Scanner/                # Multi-threaded fast RIFF/WAVE header reader scanner
    │   └── LibraryScanner.h / .cpp
    ├── UI/                     # JUCE LookAndFeel & GUI components (key views)
    │   ├── HeaderBarComponent.h / .cpp         # Top control bar, search, & view switcher
    │   ├── TagPanelComponent.h / .cpp          # Sidebar tag cloud & scanned folders manager
    │   ├── SampleTableComponent.h / .cpp       # Multi-column sample list table view
    │   ├── SampleCloudComponent.h / .cpp       # 3D interactive sample constellation visualizer
    │   ├── WaveformTransportComponent.h / .cpp # Audio waveform player & playhead transport
    │   ├── RecorderComponent.h / .cpp          # Multi-lane recorder & projects
    │   ├── AnalysisComponent.h / .cpp          # Timbral radar chart & spectral analysis
    │   ├── EditComponent.h / .cpp              # Waveform & spectrogram editor
    │   ├── SampleMapComponent.h / .cpp         # Multi-velocity sample mapper with keybed
    │   ├── SamplerRackComponent.h / .cpp       # Multi-instrument sampler rack
    │   ├── PerformanceComponent.h / .cpp       # Modular effects rack
    │   ├── MultiOutMixerComponent.h / .cpp     # Multi-out & 8-bus mixer
    │   ├── CueSheetComponent.h / .cpp          # Used-samples cue sheet
    │   ├── OpenWavLookAndFeel.h / .cpp         # Pro-audio dark LookAndFeel design system
    │   └── ShortcutManager.h / .cpp            # Keyboard shortcuts & command palette
    └── Utils/
        └── LocalizationManager.h / .cpp
```

---

## License

Copyright (c) 2026 OWMB Developer.

OWMB is licensed under the **GNU Affero General Public License v3.0 or later** — see
[`LICENSE`](LICENSE).

This is not MIT. [Loris](https://github.com/kellyfitz/loris) (`ThirdParty/loris`) is
GPL-2.0-or-later and is statically linked into the shipped binaries, and JUCE 8 modules are
dual-licensed AGPL-3.0 / commercial. AGPL-3.0 is the license JUCE grants for open-source use and is
compatible with Loris through its "or any later version" clause, so it is the license the combined
work is distributed under. If you distribute OWMB or a modified version, you must ship the
corresponding source under AGPL-3.0; if you run a modified version as a network service, section 13
requires offering that source to remote users. A [JUCE commercial licence](https://juce.com/legal/juce-8-licence/)
is the alternative to the AGPL path.

See [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md) for the full dependency list.
