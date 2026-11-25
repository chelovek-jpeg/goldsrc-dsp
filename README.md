# GoldSrc DSP

A VST3 effect that puts audio through the room DSP of the GoldSrc engine - the 'room_type (env_sound)' reverb
Half-Life applied to a sound playing inside a room. The rows here are the engine's preset indices,
and the reverb and delay values come from the engine's own tables rather than from a generic reverb
model.

Both tables are compiled in: the one Half-Life ships with and the older one from Half-Life Alpha,
selected by the 'HL Alpha' switch, which also switches the resampler (if a non-native sample rate is selected).
The 29 rows are the rooms in engine index order, from '00: Off' to '28: Weirdo: 3'.

## Fork of hl-dsp-vst

This project is a fork of [hl-dsp-vst](https://gitlab.com/elektrovolk232/hl-dsp-vst), the Rust VST3
plug-in of the same engine by TheEVolk, which is MIT-licensed. In this fork:

- the resampler of the original retail Half-Life and of Half-Life Alpha engines is added to the
  source path, so a rate chosen in the interface is reached the way the engine reaches it.
- the editor UI is changed - the room picture behind the whole window,
  the left column of engine settings and the pager row over the 29 presets;
- the plug-in is written in C++ against the Steinberg VST3 SDK instead of Rust and nih-plug.

## Engine sources

Nothing here is invented, and two engine trees are behind it:

- the retail path follows Xash3D FWGS `engine/client/sound/s_dsp.c` - the room table `rgsxpre` and the
  `SX_*`, `RVB_*` and `DLY_*` stages of that file. The Rust original was built the same way and is even
  named "HL Room (Xash DSP)", but it never said so; this fork keeps that lineage on the record.
- the Half-Life Alpha path is ported from the re-ALPHA decompilation of `enginegl.exe`: `SX_Init`,
  `SXDLY_Init`, `SXDLY_CheckNewDelayVal`, `SXRVB_CheckNewReverbVal`, `SX_RoomFX`, `SXRVB_DoReverb`,
  `SXDLY_DoDelay` and `SXDLY_DoStereoDelay` in `src/enginegl/engine/snd_mix.c:418-1372`, plus the loader
  resampler of `snd_mem.c:198-251`. Alpha's room table is byte-identical to the one Xash3D carries as
  `rgsxpre_hlalpha052` (`snd_mix.c:1282-1314`); it differs from the retail table in 16 of the 29 rows,
  and only in `mod`, `delay`, `feedback`, `dlylp` or `left`.

The constants are addressed line by line in the source comments. The retail table has not yet been
cross-checked against the hw.dll decompilation, whose listing carries no data table to read it from.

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
