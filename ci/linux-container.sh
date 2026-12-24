#!/bin/sh
# What the Linux workflow runs inside debian:12 - the oldest current stable, so the glibc the module
# links against is older than the one a plain user install has. There is no machine here to open the
# editor on, so the checks below stand in for that: the bundle layout the SDK's own loader reads, the
# symbols a host asks for, the CLAP entry symbol, and the font the skin falls back to. That the module
# loads and behaves is settled by the build itself, which ends with Steinberg's validator (see the note
# above the archive).
set -e

export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
# The drawing libraries VSTGUI's Linux backend needs, plus the trio the standalone application library
# asks for: adding the VSTGUI subdirectory forces that library on (SMTG_VstGuiSupport.cmake:7 sets the
# variable, and a macro cannot be out-set through the cache), and its Linux branch requires gtkmm-3.0,
# atkmm-1.6 and sqlite3 while it is being included, before anything of this plug-in is compiled.
# Nothing links the result.
apt-get install -y -qq --no-install-recommends \
    ca-certificates cmake fontconfig g++ git make pkg-config zip \
    libatkmm-1.6-dev libcairo2-dev libfontconfig1-dev libfreetype6-dev libglib2.0-dev \
    libgtkmm-3.0-dev libpango1.0-dev libsqlite3-dev \
    libwayland-bin libwayland-dev wayland-protocols \
    libx11-dev libx11-xcb-dev libxcb1-dev libxcb-cursor-dev libxcb-keysyms1-dev \
    libxcb-util-dev libxcb-xkb-dev libxkbcommon-dev libxkbcommon-x11-dev

sh ./build.sh

so=$(find goldsrc_dsp.vst3/Contents -type f -name goldsrc_dsp.so -print -quit)
resources=${so%/Contents/*/*}/Contents/Resources

echo "== the layout the SDK loader resolves =="
# module_linux.cpp walks the bundle by name, and LinuxFactory::setupResPath goes three directories up
# from the module to reach Contents/Resources, so a wrong depth loses the skin and the pictures.
ls -l "$so"
for file in hldsp.uidesc 00.png 28.png LICENSE LICENSE-MIT \
            Fonts/Inconsolata-Regular.otf Fonts/Inconsolata-Bold.otf Fonts/OFL.txt; do
    if [ ! -f "$resources/$file" ]; then
        echo "MISSING: Contents/Resources/$file"
        exit 1
    fi
done

echo "== nothing left unresolved =="
ldd -r "$so" >/tmp/ldd.log
cat /tmp/ldd.log
if grep -q "undefined symbol" /tmp/ldd.log || grep -q "not found" /tmp/ldd.log; then
    echo "the module has symbols or libraries it cannot get"
    exit 1
fi
for symbol in ModuleEntry ModuleExit GetPluginFactory; do
    if ! nm -D --defined-only "$so" | grep -q " $symbol\$"; then
        echo "NOT EXPORTED: $symbol"
        exit 1
    fi
done
echo -n "highest glibc the module asks for: "
objdump -T "$so" | grep -o "GLIBC_[0-9.]*" | sort -V | tail -1

echo "== the CLAP module =="
# One file and one symbol: a CLAP host dlopens it and looks up clap_entry, nothing else. The editor is
# offered here too - cpp/clap/claploop.cpp is the run loop VSTGUI's Linux backend would otherwise ask the
# host for - so the skin folder staged beside the file is part of this layout and is checked below.
clap=goldsrc_dsp.clap
ls -l "$clap"
ldd -r "$clap" >/tmp/ldd-clap.log
cat /tmp/ldd-clap.log
if grep -q "undefined symbol" /tmp/ldd-clap.log || grep -q "not found" /tmp/ldd-clap.log; then
    echo "the CLAP module has symbols or libraries it cannot get"
    exit 1
fi
if ! nm -D --defined-only "$clap" | grep -q " clap_entry\$"; then
    echo "NOT EXPORTED: clap_entry"
    exit 1
fi
for file in hldsp.uidesc 00.png 28.png Fonts/Inconsolata-Regular.otf Fonts/Inconsolata-Bold.otf; do
    if [ ! -f "goldsrc_dsp.clap.resources/$file" ]; then
        echo "MISSING: goldsrc_dsp.clap.resources/$file"
        exit 1
    fi
done
echo -n "highest glibc the CLAP module asks for: "
objdump -T "$clap" | grep -o "GLIBC_[0-9.]*" | sort -V | tail -1

echo "== the alternative family the skin names =="
# hldsp.uidesc falls back to Inconsolata where Consolas is absent; VSTGUI asks fontconfig for the
# families it can see, so the bundled files have to answer to that exact name.
fc-scan --format "%{family}\n" "$resources"/Fonts/*.otf | sort -u | grep -qx Inconsolata || {
    echo "fontconfig does not read the family Inconsolata out of the bundled fonts"
    exit 1
}
echo -n "bold face from the bundle: "
fc-scan --format "%{family} %{weight}\n" "$resources/Fonts/Inconsolata-Bold.otf"

# Loading the bundle is not checked here: the SDK runs its own host over it as a post-build step of
# the compile above (SMTG_RUN_VST_VALIDATOR defaults to ON, SMTG_AddVST3Library.cmake:198). That is
# Steinberg's VST3 validator, and it opens the bundle by path, asks the factory for its classes,
# instantiates them and runs the whole conformance suite; a failing test stops the build.

echo "== the archive =="
rm -f goldsrc_dsp_linux.zip
zip -qr goldsrc_dsp_linux.zip goldsrc_dsp.vst3 goldsrc_dsp.clap goldsrc_dsp.clap.resources
ls -l goldsrc_dsp_linux.zip
