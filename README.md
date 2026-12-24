# GoldSrc DSP

A VST3 effect that puts audio through the room DSP and the resampler of the GoldSrc engine -
the `room_type (env_sound)` reverb from Half-Life.
The rows are the engine's preset indices, and the reverb and delay values
come from the engine's own tables rather than from a generic reverb model.

![The editor on the "26: Weirdo: 1" room](scr1.png)

## Installing

Two archives, one per system: the plug-in binary is compiled for its own operating system, so take the
one your DAW runs on and leave the other.

### Windows

1. Download [`goldsrc_dsp.zip`](https://github.com/chelovek-jpeg/goldsrc-dsp/releases/latest/download/goldsrc_dsp.zip) (right-click it, then extract all).
2. Move the `goldsrc_dsp.vst3` folder into `C:\Program Files\Common Files\VST3` (Windows asks for admin rights to put it there).
3. Open your DAW and rescan plugins.

### Linux

1. Download [`goldsrc_dsp_linux.zip`](https://github.com/chelovek-jpeg/goldsrc-dsp/releases/latest/download/goldsrc_dsp_linux.zip) and extract it.
2. Move the `goldsrc_dsp.vst3` folder into `~/.vst3`, creating the folder first if it is not there:

   ```
   mkdir -p ~/.vst3
   ```

3. Open your DAW and rescan plugins.

The Linux build is x86_64. Where the editor's font is absent it draws with the Inconsolata that travels
inside the bundle in `Contents/Resources/Fonts`, so nothing has to be installed for it either.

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
   `goldsrc_dsp.vst3` bundle into the project root and installs it into
   `C:\Program Files\Common Files\VST3`. That last step needs administrator rights; without them the
   script says so and leaves the bundle in the project root.

### Linux

x86_64, with the same `vst3sdk/` checkout as above. `build.sh` does what `build.bat` does: it
configures `cpp/` into `cpp/build-linux`, builds
Release, copies the bundle into the project root and installs it into `~/.vst3`. Besides CMake >= 3.25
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
checks the result: the bundle layout the SDK loader resolves, that the module has no unresolved
symbols, and that fontconfig reads the bundled font. Loading the plug-in and asking it to work is the
part no script of ours has to imitate: the SDK builds Steinberg's own VST3 validator and runs it over
the bundle as a post-build step, which opens the package by path, reads both classes from the factory,
instantiates them and runs the conformance suite, and a failed test stops the build. The run uploads
`goldsrc_dsp_linux.zip`; the same workflow started by hand with a release tag attaches that archive to
the release.

## Layout

- `cpp/dsp/` - the room engine: reverb, delay, amplitude modulation, resampler, stages of the Alpha path
- `cpp/plugin/` - the VST3 processor and the VSTGUI editor
- `cpp/resource/` - the editor skin (`hldsp.uidesc`), `info.rc`, and the font the Linux editor falls back to
- `cpp/params.h`, `cpp/params.cpp`, `cpp/preset_state.*`, `cpp/factory_tables.h` - parameters, saved state, tables
- `assets/` - the 29 preset pictures, copied into the bundle's `Contents/Resources`

## License

GPL-3.0-or-later, see `LICENSE`. The Rust [hl-dsp-vst](https://gitlab.com/elektrovolk232/hl-dsp-vst)
this fork derives from is copyright (c) 2026 Максим Никифоров under the MIT license, whose
text is kept verbatim here in `LICENSE-MIT`. MIT is compatible with GPL-3, so this derivative is
distributed under GPL-3 on the one condition MIT attaches - that the copyright notice and permission
text travel with copies and substantial portions of that code.

The Steinberg VST3 SDK is not part of either: it is a separate checkout in `vst3sdk/`, MIT-licensed
by Steinberg Media Technologies GmbH, which is likewise compatible with GPL-3. Nothing of it is
redistributed here, and `vst3sdk/VST3_Usage_Guidelines.pdf` governs the use of the VST name.

The editor is drawn in Consolas, which belongs to Microsoft and may not be redistributed, and a Linux
machine has no copy of it to fall back on. So the Linux bundle carries Inconsolata
(https://github.com/cyrealtype/Inconsolata), copyright 2006 The Inconsolata Project Authors, under the
SIL Open Font License 1.1, whose text is kept verbatim in `cpp/resource/Fonts/OFL.txt` and travels in
the bundle. The skin asks for Consolas first and names Inconsolata only as the alternative, so Windows
- and a Linux that really has Consolas - is drawn exactly as before. Inconsolata measures 0.50 em per
cell against Consolas' 0.55, so a label that fit before cannot overflow the rect it was fitted to.
