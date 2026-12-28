# GoldSrc DSP

A VST3, CLAP and Audio Unit effect that puts audio through the room DSP and the resampler of the GoldSrc
engine - the `room_type (env_sound)` reverb from Half-Life.
The rows are the engine's preset indices, and the reverb and delay values
come from the engine's own tables rather than from a generic reverb model.

![The editor on the "26: Weirdo: 1" room](scr1.png)

## Installing

Three archives, one per system: the plug-in binary is compiled for its own operating system, so take the
one your DAW runs on and leave the others. The Windows and Linux archives hold the plug-in in both formats:
`goldsrc_dsp.vst3` and `goldsrc_dsp.clap` - same DSP, same editor, same saved state, so a project can be
moved between the two without losing the room. A host that reads CLAP (Reaper 7 onward) does it with fewer
resources per instance. The macOS archive holds the VST3 and the Audio Unit (`goldsrc_dsp.component`, which is
what Logic Pro and GarageBand load); no CLAP, because the CLAP editor knows how to embed into a Win32
or an X11 window and into nothing else.

### Windows

1. Download [`goldsrc_dsp.zip`](https://github.com/chelovek-jpeg/goldsrc-dsp/releases/latest/download/goldsrc_dsp.zip) (right-click it, then extract all).
2. Move the `goldsrc_dsp.vst3` folder into `C:\Program Files\Common Files\VST3` (Windows asks for admin rights to put it there).
3. For the CLAP, move `goldsrc_dsp.clap` and the folder `goldsrc_dsp.clap.resources` beside it into
   `%LOCALAPPDATA%\Programs\Common\CLAP` - no admin rights needed, and it is a folder every CLAP host
   searches.
4. Open your DAW and rescan plugins.

### Linux

1. Download [`goldsrc_dsp_linux.zip`](https://github.com/chelovek-jpeg/goldsrc_dsp/releases/latest/download/goldsrc_dsp_linux.zip) and extract it.
2. Move the `goldsrc_dsp.vst3` folder into `~/.vst3`, creating the folder first if it is not there:

   ```
   mkdir -p ~/.vst3
   ```

3. Move `goldsrc_dsp.clap` and the folder `goldsrc_dsp.clap.resources` beside it into `~/.clap`, created the
   same way. The CLAP build has the editor on Linux as it has on Windows: a CLAP host hands the plug-in a
   window to embed in and no event loop, and the plug-in brings its own.
4. Open your DAW and rescan plugins.

The Linux build is x86_64. Where the editor's font is absent it draws with the Inconsolata that travels with
the plug-in - in `Contents/Resources/Fonts` inside the bundle and in `Fonts` inside
`goldsrc_dsp.clap.resources` - so nothing has to be installed for it either.

### macOS

1. Download [`goldsrc_dsp_mac.zip`](https://github.com/chelovek-jpeg/goldsrc-dsp/releases/latest/download/goldsrc_dsp_mac.zip) and extract it.
2. It holds two formats. Move the one your DAW reads, creating the folder first if it is not there:

   | DAW | folder | what goes in it |
   | :-- | :----- | :-------------- |
   | anything that reads VST3 | `~/Library/Audio/Plug-Ins/VST3` | `goldsrc_dsp.vst3` |
   | Logic Pro, GarageBand | `~/Library/Audio/Plug-Ins/Components` | `goldsrc_dsp.component` |

   ```
   mkdir -p ~/Library/Audio/Plug-Ins/VST3 ~/Library/Audio/Plug-Ins/Components
   ```

3. Open your DAW and rescan plugins.

The archive is one bundle for both kinds of Mac - built for arm64 and x86_64 at once - and it carries the
Inconsolata the skin falls back to in `Contents/Resources/Fonts`, so nothing has to be installed for the
editor either. Its signature is an ad-hoc one, which is what `build-mac.sh` makes, and a downloaded bundle
that is neither Developer ID signed nor notarized is one macOS looks at askance. If a rescan leaves the
plug-in out, take the quarantine flag off the folder the download brought:

```
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/goldsrc_dsp.vst3
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/goldsrc_dsp.component
```

A bundle built on that same Mac needs none of this, because it was never downloaded.

The Audio Unit is Steinberg's own wrapper from the VST3 SDK: the `.component` carries `goldsrc_dsp.vst3`
inside it as `Contents/Resources/plugin.vst3` and drives that same module, so the room, the parameters, the
presets and the editor window are one piece of code in both formats, not two implementations. It is a
stereo effect with a mono variant, registered as `aufx` `hlds` `GldS`, and it is checked with Apple's `auval`
in the macOS workflow - the same conformance test Logic runs before it lets a unit into a project. Nobody has
run it in Logic, because there is no Mac here; a report of what the window looks like there is welcome.

![The editor on the "21: Big: 2" room](scr2.png)

## Fork of hl-dsp-vst

This project is a fork of [hl-dsp-vst](https://gitlab.com/elektrovolk232/hl-dsp-vst), the Rust VST3
plug-in of the same engine by TheEVolk, which is MIT-licensed. In this fork:

- the plug-in is written in C++ against the Steinberg VST3 SDK instead of Rust and nih-plug.
- the editor UI is changed - the room picture behind the whole window,
  the left column of engine settings and the pager row over the 29 presets;
- the resampler of the original retail Half-Life and of Half-Life Alpha engines is added to the
  source path, so a rate chosen in the interface is reached the way the engine reaches it.

The retail path reproduces the behaviour described by Xash3D FWGS (GPL-3.0-or-later,
https://github.com/fwgs/xash3d-fwgs); no code of theirs is in the source path, and the values come from retail
`hw.dll`. The Alpha path is translated stage by stage from the re-ALPHA decompilation
(https://github.com/BlackShadow/re-ALPHA), a tree that declares no license of its own and whose files carry Valve's
proprietary header - a description of `enginegl.exe`, not licensed engine source.

![The editor on the "19: Concrete: Large" room](scr3.png)

## Building

### Windows

x64, Visual Studio 2026 with the "Desktop development with C++" workload; the CMake that
comes with it (>= 3.25) is the one `build.bat` calls.

1. Put the Steinberg VST3 SDK in `vst3sdk/`, next to this file. It is deliberately not committed
   here: it is 246 MB of code under Steinberg's own license. Built against 3.8.1:

   ```
   git clone --recursive https://github.com/steinbergmedia/vst3sdk vst3sdk
   ```

2. Run `build.bat`. It configures `cpp/` into `cpp/build`, builds Release x64, copies the finished
   `goldsrc_dsp.vst3` bundle and the `goldsrc_dsp.clap` file with its `goldsrc_dsp.clap.resources` folder
   into the project root, and installs them into `C:\Program Files\Common Files\VST3` and
   `%LOCALAPPDATA%\Programs\Common\CLAP`. The first of those needs administrator rights; without them the
   script says so and leaves both in the project root.

### Linux

x86_64, with the same `vst3sdk/` checkout as above. `build.sh` does what `build.bat` does: it
configures `cpp/` into `cpp/build-linux`, builds
Release, copies the bundle, the CLAP file and its skin folder into the project root and installs them into
`~/.vst3` and `~/.clap`. Besides CMake >= 3.25
and a C++17 compiler it needs the libraries VSTGUI draws the editor with, and the gtkmm and sqlite3
development packages the SDK asks for while it is pulling in that VSTGUI subdirectory - nothing of this
plug-in links against them:

```
sudo apt install cmake g++ pkg-config libx11-dev libx11-xcb-dev libxcb1-dev \
  libxcb-util-dev libxcb-cursor-dev libxcb-keysyms1-dev libxcb-xkb-dev \
  libxkbcommon-dev libxkbcommon-x11-dev libfontconfig1-dev libcairo2-dev \
  libfreetype6-dev libpango1.0-dev libglib2.0-dev libgtkmm-3.0-dev \
  libatkmm-1.6-dev libsqlite3-dev libwayland-dev libwayland-bin \
  wayland-protocols
```

`.github/workflows/linux.yml` runs this on every push to `main`, inside Debian 12 - an old enough
stable that the glibc the module links against stays below what current distributions ship - and then
checks the result: the bundle layout the SDK loader resolves, that both modules have no unresolved
symbols, that the CLAP file exports `clap_entry`, and that fontconfig reads the bundled font. Loading the
plug-in and asking it to work is the
part no script of ours has to imitate: the SDK builds Steinberg's own VST3 validator and runs it over
the bundle as a post-build step, which opens the package by path, reads both classes from the factory,
instantiates them and runs the conformance suite, and a failed test stops the build. The run uploads
`goldsrc_dsp_linux.zip`; the same workflow started by hand with a release tag attaches that archive to
the release.

### macOS

macOS 13.3 or newer, with the same `vst3sdk/` checkout as above, CMake >= 3.25 and a full Xcode - the
Command Line Tools alone are not enough for the SDK. The Audio Unit target also needs Apple's AudioUnitSDK,
the Apache-2.0 base classes the wrapper derives from, in `AudioUnitSDK/` next to `vst3sdk/`:

```
git clone --depth 1 https://github.com/apple/AudioUnitSDK.git AudioUnitSDK
```

That tree is built as C++23 - version 1.4.0 of it asks for `std::expected` - so compiling it wants the libc++
of Xcode 15 or newer. The deployment floor above is untouched by that: the standard is a compile-time demand,
and the component still runs on macOS 13.3.

`build-mac.sh` configures `cpp/` into `cpp/build-mac`, builds Release, copies `goldsrc_dsp.vst3` and
`goldsrc_dsp.component` into the project root, signs them and installs them into
`~/Library/Audio/Plug-Ins/VST3` and `~/Library/Audio/Plug-Ins/Components`, which needs no administrator
rights.

It builds for the architecture of the Mac it runs on. For one bundle that runs on both Apple silicon and
Intel:

```
ARCHS="arm64;x86_64" ./build-mac.sh
```

The signature is an ad-hoc one, meant for the Mac that built the bundle and not for handing it to other
people; the published archive is signed no differently, which is why the Installing section tells a recipient
to clear the quarantine flag. That archive comes from `.github/workflows/macos.yml`, which runs this script
with `ARCHS="arm64;x86_64"` over fresh checkouts of both SDKs and packs what the script staged, so the download
is built from a commit of this repository rather than from somebody's machine. `ci/mac-checks.sh` then walks
the two bundles the way the Linux run walks them - both architectures in each binary, the entry points a host
resolves, the resources the skin reads - and runs Apple's `auval` over the component. There is no CLAP build on
macOS: the editor embedding and the skin lookup in `cpp/clap/` know only Windows and X11.

## Layout

- `cpp/dsp/` - the room engine: reverb, delay, amplitude modulation, resampler, stages of the Alpha path
- `cpp/plugin/` - the VST3 processor and the VSTGUI editor
- `cpp/clap/` - the CLAP side of the same plug-in: the entry and factory, the thin layer that lets the
  VST3 processor, controller and editor be driven through CLAP calls instead of VST3 ones, and the event loop
  the Linux editor runs on because a CLAP host does not hand one over. Nothing in `cpp/plugin/` or
  `cpp/dsp/` knows which format loaded it
- `cpp/resource/` - the editor skin (`hldsp.uidesc`), `info.rc`, `au-info.plist.in` (the registration the
  Audio Unit component is built from) and the font the Linux and macOS editors fall back to
- `cpp/params.h`, `cpp/params.cpp`, `cpp/preset_state.*`, `cpp/factory_tables.h` - parameters, saved state, tables
- `clap/` - the CLAP headers, vendored
- `assets/` - the 29 preset pictures, copied into the bundle's `Contents/Resources` and into
  `goldsrc_dsp.clap.resources` for the CLAP editor

## License

GPL-3.0-or-later, see `LICENSE`. The Rust [hl-dsp-vst](https://gitlab.com/elektrovolk232/hl-dsp-vst)
this fork derives from is copyright (c) 2026 Максим Никифоров under the MIT license, whose
text is kept verbatim here in `LICENSE-MIT`. MIT is compatible with GPL-3, so this derivative is
distributed under GPL-3 on the one condition MIT attaches - that the copyright notice and permission
text travel with copies and substantial portions of that code.

The Steinberg VST3 SDK is not part of either: it is a separate checkout in `vst3sdk/`, MIT-licensed
by Steinberg Media Technologies GmbH, which is likewise compatible with GPL-3. Nothing of it is
redistributed here, and `vst3sdk/VST3_Usage_Guidelines.pdf` governs the use of the VST name.

The Audio Unit build is a second exception of the same kind: it compiles Apple's AudioUnitSDK base classes
(https://github.com/apple/AudioUnitSDK) into `goldsrc_dsp.component`, and those are Apache-2.0, which is
compatible with GPL-3 in this direction. That license is not committed here either - `build-mac.sh` clones it
into `AudioUnitSDK/` - so the text is copied out of that checkout into
`goldsrc_dsp.component/Contents/Resources/LICENSE-AudioUnitSDK.txt` at build time and travels inside the
component, which is where the code it covers lives.

The CLAP headers are the exception: they are committed here, in `clap/`, because a plug-in is written
against them and nothing has to be downloaded to build. They are CLAP 1.2.11, copyright (c) 2021
Alexandre BIQUE under the MIT license, whose text is kept verbatim in `clap/LICENSE` and travels with
every copy of them. Only headers of that tree are used, and the format name and the `.clap` extension
belong to the CLAP project itself (https://github.com/free-audio/clap).

The editor is drawn in Consolas, which belongs to Microsoft and may not be redistributed, and a Linux or
macOS machine cannot be expected to have a copy of it. So the Linux and macOS bundles carry Inconsolata
(https://github.com/cyrealtype/Inconsolata), copyright 2006 The Inconsolata Project Authors, under the
SIL Open Font License 1.1, whose text is kept verbatim in `cpp/resource/Fonts/OFL.txt` and travels in
the bundle. The skin asks for Consolas first and names Inconsolata only as the alternative, so Windows
- and a Linux or macOS machine that really has Consolas - is drawn exactly as before. Inconsolata measures 0.50 em per
cell against Consolas' 0.55, so a label that fit before cannot overflow the rect it was fitted to.
