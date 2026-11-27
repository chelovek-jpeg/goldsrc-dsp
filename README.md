# GoldSrc DSP

A VST3 effect that puts audio through the room DSP of the GoldSrc engine - the `room_type (env_sound)` reverb
Half-Life applied to a sound playing inside a room. The rows here are the engine's preset indices,
and the reverb and delay values come from the engine's own tables rather than from a generic reverb model.

Both tables are compiled in: the one Half-Life ships with and the older one from Half-Life Alpha,
selected by the "HL Alpha 0.52" switch, which also switches the resampler (if a non-native sample rate is selected).
The 29 rows are the rooms in engine index order, from "00: Off" to "28: Weirdo: 3".

## Installing

1. Unzip `goldsrc_dsp.zip` (right-click it, then extract all).
2. Move the `goldsrc_dsp.vst3` folder into `C:\Program Files\Common Files\VST3` (Windows asks for admin rights to put it there).
3. Open your DAW and rescan plugins.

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

## Building

Windows x64, Visual Studio 2026 with the "Desktop development with C++" workload; the CMake that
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

## Layout

- `cpp/dsp/` - the room engine: reverb, delay, amplitude modulation, resampler, stages of the Alpha path
- `cpp/plugin/` - the VST3 processor and the VSTGUI editor
- `cpp/resource/` - the editor skin (`hldsp.uidesc`) and `info.rc`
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
