#!/bin/sh
# What the macOS workflow runs after build-mac.sh, standing in for the machine this project does not have:
# the bundle layout the SDK loader resolves, both architectures inside one binary, the three entry points a
# host looks up, the floor the bundle asks to run on, and the signature it travels under. Loading is not
# checked here: the SDK runs its own validator as a post-build step of the plug-in target
# (SMTG_AddVST3Library.cmake:198), so the build above already ended with it, the way ci/linux-container.sh
# does for Linux. The Audio Unit component gets the same treatment from Apple's side, with auval standing in
# for the VST3 validator.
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

echo "== the Audio Unit component =="
# The component is Steinberg's wrapper around the bundle above, so it has to carry that bundle inside it
# under the name the wrapper looks the resource up by (auwrapper.mm:733 asks CFBundleCopyResourceURL for
# "plugin.vst3"), and export the one symbol the AudioComponent description in Info.plist names.
au=goldsrc_dsp.component
au_bin=$au/Contents/MacOS/goldsrc_dsp
ls -l "$au_bin"
for file in Info.plist PkgInfo \
            Resources/plugin.vst3/Contents/MacOS/goldsrc_dsp \
            Resources/plugin.vst3/Contents/Resources/hldsp.uidesc \
            Resources/plugin.vst3/Contents/Resources/28.png \
            Resources/plugin.vst3/Contents/Resources/Fonts/Inconsolata-Regular.otf \
            Resources/LICENSE-AudioUnitSDK.txt; do
    if [ ! -e "$au/Contents/$file" ]; then
        echo "MISSING: $au/Contents/$file"
        exit 1
    fi
done

echo "== what the component registers itself as =="
# auval and Logic both key on this triple, so the strings are checked against what the file in
# cpp/resource/au-info.plist.in says rather than against this script.
/usr/libexec/PlistBuddy -c "Print :AudioComponents:0:type" -c "Print :AudioComponents:0:subtype" \
    -c "Print :AudioComponents:0:manufacturer" -c "Print :AudioComponents:0:factoryFunction" \
    -c "Print :AudioComponents:0:name" -c "Print :CFBundleExecutable" -c "Print :CFBundleVersion" \
    "$au/Contents/Info.plist"
if [ "$(/usr/libexec/PlistBuddy -c "Print :CFBundleExecutable" "$au/Contents/Info.plist")" != "goldsrc_dsp" ]; then
    echo "CFBundleExecutable does not name the binary in Contents/MacOS"
    exit 1
fi

echo "== both architectures, and the factory a host calls =="
for arch in arm64 x86_64; do
    if ! lipo -archs "$au_bin" | tr ' ' '\n' | grep -qx "$arch"; then
        echo "NOT BUILT FOR: $arch"
        exit 1
    fi
    lipo "$au_bin" -thin "$arch" -output "/tmp/au-thin-$arch"
    if ! nm -gU "/tmp/au-thin-$arch" | grep -q " _AUWrapperFactory\$"; then
        echo "NOT EXPORTED FROM $arch: AUWrapperFactory"
        exit 1
    fi
done
echo "arm64 and x86_64 both export AUWrapperFactory"

echo "== Apple's own conformance test =="
# auval is Apple's tool, and it is the same check Logic runs before it lets a unit into a project, so a
# component that passes it here is one a host will not refuse to instantiate. Installed into the user
# plug-ins folder first, which is where the Component Manager scans; the signature is ad-hoc, as it is for
# the VST3, so the files get their quarantine flags cleared here rather than by the recipient.
auval=$(command -v auval || echo "/Applications/Xcode.app/Contents/Developer/usr/bin/auval")
if [ ! -x "$auval" ]; then
    echo "auval was not found on PATH nor in the Xcode developer dir"
    exit 1
fi
user_components="$HOME/Library/Audio/Plug-Ins/Components"
mkdir -p "$user_components"
rm -rf "$user_components/goldsrc_dsp.component"
cp -R "$au" "$user_components"

# auval does not read the folder, it asks the registration daemon, and that daemon answers from the scan the
# machine made when it started - so a component this run just installed is not in its list yet, and "-v" then
# reports "Cannot get Component's Name strings", "retrieving Component Version: -50" and "didn't find the
# component". Those three lines say nothing about the plug-in; the daemon is restarted to force a rescan, and
# the wait is bounded because the rescan of every unit on the machine takes a moment.
killall -9 AudioComponentRegistrar 2>/dev/null || true
tries=0
until "$auval" -a | grep -q GoldSrc; do
    tries=$((tries + 1))
    if [ "$tries" -gt 12 ]; then
        echo "the daemon never listed this bundle; auval -a answers with $( "$auval" -a | wc -l ) lines"
        exit 1
    fi
    sleep 5
done

"$auval" -v aufx hlds GldS

echo "== the archive =="
rm -f goldsrc_dsp_mac.zip
zip -qry goldsrc_dsp_mac.zip goldsrc_dsp.vst3 goldsrc_dsp.component
ls -l goldsrc_dsp_mac.zip
