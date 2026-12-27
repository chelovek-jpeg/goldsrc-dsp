#!/bin/sh
# What the macOS workflow runs after build-mac.sh, standing in for the machine this project does not have:
# the bundle layout the SDK loader resolves, both architectures inside one binary, the three entry points a
# host looks up, the floor the bundle asks to run on, and the signature it travels under. Loading is not
# checked here: the SDK runs its own validator as a post-build step of the plug-in target
# (SMTG_AddVST3Library.cmake:198), so the build above already ended with it, the way ci/linux-container.sh
# does for Linux.
set -e

bin=goldsrc_dsp.vst3/Contents/MacOS/goldsrc_dsp
resources=goldsrc_dsp.vst3/Contents/Resources

echo "== the layout the SDK loader resolves =="
# MacOS/ holds the binary and Contents/Resources sits beside it, which is the depth the loader walks; a
# wrong depth loses the skin and the pictures, exactly as on Linux.
ls -l "$bin"
for file in hldsp.uidesc 00.png 28.png LICENSE LICENSE-MIT \
            Fonts/Inconsolata-Regular.otf Fonts/Inconsolata-Bold.otf Fonts/OFL.txt; do
    if [ ! -f "$resources/$file" ]; then
        echo "MISSING: Contents/Resources/$file"
        exit 1
    fi
done

echo "== both architectures, one binary =="
lipo -info "$bin"
for arch in arm64 x86_64; do
    if ! lipo -archs "$bin" | tr ' ' '\n' | grep -qx "$arch"; then
        echo "NOT BUILT FOR: $arch"
        exit 1
    fi
done

echo "== the entry points a host looks up =="
# The macOS module entry names are bundleEntry and bundleExit (macmain.cpp:40), not the ModuleEntry and
# ModuleExit of the Windows and Linux ones; public.sdk/source/main/macexport.exp lists exactly the three
# symbols a host resolves out of the bundle. Checked per architecture: nm on a fat file reads one slice,
# and lipo -thin is how the other one is handed to it.
for arch in arm64 x86_64; do
    lipo "$bin" -thin "$arch" -output "/tmp/thin-$arch"
    nm -gU "/tmp/thin-$arch" > "/tmp/exports-$arch.log"
    for symbol in bundleEntry bundleExit GetPluginFactory; do
        if ! grep -q " _$symbol\$" "/tmp/exports-$arch.log"; then
            echo "NOT EXPORTED FROM $arch: $symbol"
            exit 1
        fi
    done
    echo "$arch exports bundleEntry, bundleExit, GetPluginFactory"
done

echo "== the floor the bundle asks to run on =="
# 13.3 is what build-mac.sh passes, because the floating-point std::to_chars that prints a saved state is
# in Apple's libc++ from that release on.
otool -l "$bin" | awk '/LC_BUILD_VERSION/{f=1} f && /minos/ {print; exit}'

echo "== the signature =="
codesign --verify --deep --verbose=2 goldsrc_dsp.vst3
codesign -dvv goldsrc_dsp.vst3 2>&1 | grep -E "^Identifier|^Signature"

echo "== the archive =="
rm -f goldsrc_dsp_mac.zip
zip -qry goldsrc_dsp_mac.zip goldsrc_dsp.vst3
ls -l goldsrc_dsp_mac.zip
