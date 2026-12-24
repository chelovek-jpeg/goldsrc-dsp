#!/bin/sh
# The Linux counterpart of build.bat: configure, build Release, copy the bundle next to this file,
# then install it where a Linux host looks for VST3 plug-ins. ~/.vst3 needs no elevated rights, so
# there is no administrator step here.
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

target="$HOME/.vst3"
echo "Installing into $target..."
mkdir -p "$target"
rm -rf "$target/goldsrc_dsp.vst3"
cp -R goldsrc_dsp.vst3 "$target"

echo
echo "OK: installed as $target/goldsrc_dsp.vst3"
