#!/bin/sh
# The Linux counterpart of build.bat: configure, build Release, copy the VST3 bundle and the CLAP file
# next to this file, then install them where a Linux host looks for plug-ins. ~/.vst3 and ~/.clap need no
# elevated rights, so there is no administrator step here.
set -e
cd "$(dirname "$0")"

echo "Configuring..."
cmake -S cpp -B cpp/build-linux -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release

echo "Building (Release)..."
cmake --build cpp/build-linux -j"$(nproc)"

# Where the bundle lands is the SDK's business: find it by the module inside it instead of hardcoding
# the output directory, and take the bundle folder from that path.
so=$(find cpp/build-linux -type f -name goldsrc_dsp.so -print -quit)
if [ -z "$so" ]; then
    echo "BUILD FAILED - no goldsrc_dsp.so under cpp/build-linux"
    exit 1
fi
bundle=${so%/Contents/*/*}

rm -rf goldsrc_dsp.vst3
cp -R "$bundle" goldsrc_dsp.vst3

# The licenses travel with the binary: MIT asks for its notice in every copy of the code it covers,
# and the bundle is what a recipient of the built plugin is licensed under.
cp -f LICENSE LICENSE-MIT goldsrc_dsp.vst3/Contents/Resources/

# The CLAP build is one file with the skin folder beside it, the same way build.bat stages it: the editor
# reads the uidesc and the pictures from there, and ~/.clap is where a Linux host is required to look.
clap=$(find cpp/build-linux -type f -name goldsrc_dsp.clap -print -quit)
if [ -z "$clap" ]; then
    echo "BUILD FAILED - no goldsrc_dsp.clap under cpp/build-linux"
    exit 1
fi
cp -f "$clap" goldsrc_dsp.clap

skin="$(dirname "$clap")/goldsrc_dsp.clap.resources"
if [ ! -d "$skin" ]; then
    echo "BUILD FAILED - no $skin next to the built .clap"
    exit 1
fi
rm -rf goldsrc_dsp.clap.resources
cp -R "$skin" goldsrc_dsp.clap.resources

target="$HOME/.vst3"
echo "Installing into $target..."
mkdir -p "$target"
rm -rf "$target/goldsrc_dsp.vst3"
cp -R goldsrc_dsp.vst3 "$target"

claptarget="$HOME/.clap"
echo "Installing CLAP into $claptarget..."
mkdir -p "$claptarget"
rm -f "$claptarget/goldsrc_dsp.clap"
rm -rf "$claptarget/goldsrc_dsp.clap.resources"
cp -f goldsrc_dsp.clap "$claptarget"
cp -R goldsrc_dsp.clap.resources "$claptarget"

echo
echo "OK: installed as $target/goldsrc_dsp.vst3 and $claptarget/goldsrc_dsp.clap"
