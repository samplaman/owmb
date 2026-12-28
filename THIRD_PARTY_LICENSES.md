# Third-Party Licenses

OWMB is licensed under the **GNU Affero General Public License v3.0 or later** (see `LICENSE`).
The following libraries are fetched or vendored by the build and are linked into the OWMB binary.

| Dependency | Version used | License | How it is used |
| --- | --- | --- | --- |
| [JUCE](https://github.com/juce-framework/JUCE) | 8.0.6 (`51a8a6d`) | **AGPL-3.0** / JUCE commercial licence (dual) | Application framework (UI, audio, plugin formats) |
| [Loris](https://github.com/kellyfitz/loris) | vendored in `ThirdParty/loris` | **GPL-2.0-or-later** | Reassigned bandwidth-enhanced additive resynthesis |
| [DaisySP](https://github.com/electro-smith/DaisySP) | `2c72eaf` | MIT | Physical modelling / analog DSP modules |
| [TinySoundFont](https://github.com/schellingb/TinySoundFont) | `a3621a1` | MIT | SF2 playback |
| [signalsmith-dsp](https://github.com/Signalsmith-Audio/dsp) | `ca390d2` | MIT | Header-only DSP helpers |
| [signalsmith-linear](https://github.com/Signalsmith-Audio/signalsmith-linear) | `7bb1c8f` | MIT | Dependency of signalsmith-dsp |
| [signalsmith-stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) | `88061fd` | MIT | Time stretching |
| [sfizz](https://github.com/sfztools/sfizz) | 1.2.3 (`4e70dc0`) | BSD-2-Clause | SFZ 1.0/2.0/ARIA engine |
| [VST3 SDK](https://github.com/steinbergmedia/vst3sdk) | via `juce_audio_processors` | Steinberg VST3 licence, or GPL-3 at the project's choice | VST3 format support |

## Why OWMB is AGPL, not MIT

Two of the dependencies above are copyleft, and both are statically linked into the shipped
binaries:

- **Loris is GPL-2.0-or-later.** Static linking makes the combined work a derivative work, so the
  whole application must be distributed under a GPL-compatible license. Its source files carry the
  "either version 2 of the License, or (at your option) any later version" clause, so upgrading to
  GPL-3.0-or-later is permitted.
- **JUCE 8 modules are dual-licensed AGPL-3.0 and the JUCE commercial licence.** AGPL-3.0 is
  compatible with GPL-2.0-or-later through its "or any later version" clause and section 13, so a
  GPL-only statement is not enough for a JUCE-linked build. AGPL-3.0 is the license JUCE grants for
  open-source use, so it is the license OWMB uses.

An MIT statement would be incorrect for any build that links Loris and JUCE.

## What this means in practice

- **Building and running** OWMB is unrestricted.
- **Distributing** OWMB, or a modified version, requires shipping the corresponding source under
  AGPL-3.0 (sections 5 and 6), keeping the copyright and license notices intact, and displaying
  appropriate legal notices in interactive interfaces (section 5 d).
- **Section 13** applies if you run a modified OWMB as a network service: users interacting with it
  remotely must be offered the corresponding source.
- If you want to distribute binaries built against JUCE under a non-AGPL license, you need a
  [JUCE commercial licence](https://juce.com/legal/juce-8-licence/) instead of the AGPL path, and
  the Loris part still needs GPL compliance.

## Build-time patches applied to fetched sources

`CMakeLists.txt` patches two upstream files at configure time. These are build workarounds, not
license changes, and the licenses above still apply:

- `sfizz` `cmake/SfizzConfig.cmake`: removes `-mfpu=neon` / `-mfloat-abi=hard`, which are
  32-bit-ARM-only flags that break Apple Silicon and aarch64 builds.
- `DaisySP` `Source/Filters/ladder.cpp` (MSVC only): drops an `__attribute__((optimize(...)))` that
  MSVC cannot parse.
- `sfizz` is built with `-Wno-missing-template-arg-list-after-template-kw` for Clang 19+ instead of
  rewriting its bundled `atomic_queue.h`.

Fetched dependencies are pinned to specific commits (see the table) so rebuilds are reproducible.
