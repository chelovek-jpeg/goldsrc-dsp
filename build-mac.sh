#!/bin/sh
# The macOS counterpart of build.sh: configure, build Release, sign the VST3 bundle and the Audio Unit
# component for this machine and install them into ~/Library/Audio/Plug-Ins/VST3 and .../Components, which
# needs no administrator rights.
# No CLAP - see the note above the CLAP target in cpp/CMakeLists.txt.
set -e
cd "$(dirname "$0")"

# The SDK stops with "XCode 9 or newer is required" when only the Command Line Tools are active.
if ! xcodebuild -version >/dev/null 2>&1; then
    echo "Full Xcode is needed, not only the Command Line Tools. Install it, open it once, then run:"
    echo "  sudo xcode-select -s /Applications/Xcode.app/Contents/Developer"
    exit 1
fi
if [ ! -f vst3sdk/CMakeLists.txt ]; then
    echo "vst3sdk/ is missing. Run:"
    echo "  git clone --recursive --depth 1 --branch v3.8.1_build_84 https://github.com/steinbergmedia/vst3sdk.git vst3sdk"
    exit 1
fi
# Apple's base classes, which the AU half of cpp/CMakeLists.txt compiles into the component (Apache-2.0).
if [ ! -f AudioUnitSDK/include/AudioUnitSDK/AUBase.h ]; then
    echo "AudioUnitSDK/ is missing. Run:"
    echo "  git clone --depth 1 https://github.com/apple/AudioUnitSDK.git AudioUnitSDK"
    exit 1
fi

# This Mac's own architecture by default. For a bundle that runs on both kinds of Mac:
#   ARCHS="arm64;x86_64" ./build-mac.sh
archs=${ARCHS:-$(uname -m)}

# 13.3 is the floor: preset_state.cpp prints numbers with the floating-point std::to_chars, and Apple's
# libc++ has it from macOS 13.3 on.
echo "Configuring ($archs)..."
cmake -S cpp -B cpp/build-mac -G "Unix Makefiles" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES="$archs" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=13.3 \
    -DSMTG_CREATE_PLUGIN_LINK=OFF

echo "Building (Release)..."
cmake --build cpp/build-mac --target goldsrc_dsp -j"$(sysctl -n hw.ncpu)"

bundle=cpp/build-mac/VST3/Release/goldsrc_dsp.vst3
if [ ! -f "$bundle/Contents/MacOS/goldsrc_dsp" ]; then
    echo "BUILD FAILED - no $bundle"
    exit 1
fi

rm -rf goldsrc_dsp.vst3
cp -R "$bundle" goldsrc_dsp.vst3
cp -f LICENSE LICENSE-MIT goldsrc_dsp.vst3/Contents/Resources/

# Last, because every file added above would break an earlier signature. "-" is an ad-hoc signature: enough
# for the Mac that built it, not for handing the bundle to other people.
xattr -cr goldsrc_dsp.vst3
codesign --force --deep --sign - goldsrc_dsp.vst3
codesign --verify --deep goldsrc_dsp.vst3

target="$HOME/Library/Audio/Plug-Ins/VST3"
echo "Installing into $target..."
mkdir -p "$target"
rm -rf "$target/goldsrc_dsp.vst3"
cp -R goldsrc_dsp.vst3 "$target"

# The Audio Unit component. The build already copied the bundle above into its Contents/Resources as
# plugin.vst3, which is the name the wrapper resolves, so what is left here is the license texts and the
# signature - and, as above, the signature goes last.
cmake --build cpp/build-mac --target goldsrc_dsp_au -j"$(sysctl -n hw.ncpu)"

component=$(find cpp/build-mac -type d -name goldsrc_dsp.component -print -quit)
if [ ! -f "$component/Contents/MacOS/goldsrc_dsp" ]; then
    echo "BUILD FAILED - no $component"
    exit 1
fi

rm -rf goldsrc_dsp.component
cp -R "$component" goldsrc_dsp.component
cp -f LICENSE LICENSE-MIT goldsrc_dsp.component/Contents/Resources/
cp -f AudioUnitSDK/LICENSE.txt goldsrc_dsp.component/Contents/Resources/LICENSE-AudioUnitSDK.txt

xattr -cr goldsrc_dsp.component
codesign --force --deep --sign - goldsrc_dsp.component
codesign --verify --deep goldsrc_dsp.component

components="$HOME/Library/Audio/Plug-Ins/Components"
echo "Installing into $components..."
mkdir -p "$components"
rm -rf "$components/goldsrc_dsp.component"
cp -R goldsrc_dsp.component "$components"

echo
echo "OK: installed as $target/goldsrc_dsp.vst3 and $components/goldsrc_dsp.component"
echo "    - rescan plug-ins in your DAW"
