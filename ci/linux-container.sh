#!/bin/sh
# What the Linux workflow runs inside debian:12 - the oldest current stable, so the glibc the module
# links against is older than the one a plain user install has. There is no machine here to open the
# editor on, so the checks below stand in for that: the bundle layout the SDK's own loader reads, the
# symbols a host asks for, the font the skin falls back to, and the module actually loading.
set -e

export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
# The drawing libraries VSTGUI's Linux backend needs, plus the trio the standalone application library
# asks for: adding the VSTGUI subdirectory forces that library on (SMTG_VstGuiSupport.cmake:7 sets the
# variable, and a macro cannot be out-set through the cache), and its Linux branch requires gtkmm-3.0,
# atkmm-1.6 and sqlite3 while it is being included, before anything of this plug-in is compiled.
# Nothing links the result.
apt-get install -y -qq --no-install-recommends \
    ca-certificates cmake fontconfig g++ git make pkg-config python3 zip \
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

echo "== the alternative family the skin names =="
# hldsp.uidesc falls back to Inconsolata where Consolas is absent; VSTGUI asks fontconfig for the
# families it can see, so the bundled files have to answer to that exact name.
fc-scan --format "%{family}\n" "$resources"/Fonts/*.otf | sort -u | grep -qx Inconsolata || {
    echo "fontconfig does not read the family Inconsolata out of the bundled fonts"
    exit 1
}
echo -n "bold face from the bundle: "
fc-scan --format "%{family} %{weight}\n" "$resources/Fonts/Inconsolata-Bold.otf"

echo "== the module loads and the factory answers =="
python3 - "$so" <<'PY'
import ctypes, sys
module = ctypes.CDLL(sys.argv[1])
module.ModuleEntry.argtypes = [ctypes.c_void_p]
module.ModuleEntry.restype = ctypes.c_bool
module.ModuleExit.restype = ctypes.c_bool
module.GetPluginFactory.restype = ctypes.c_void_p
assert module.ModuleEntry(module._handle) is True, "ModuleEntry refused the handle"
factory = module.GetPluginFactory()
assert factory, "GetPluginFactory returned null"
# IPluginFactory extends FUnknown, so vtable slots 0..2 are queryInterface/addRef/release and 3 is
# countClasses. entry.cpp declares two classes: the processor and the controller.
slot = ctypes.sizeof(ctypes.c_void_p)
vtable = ctypes.c_void_p.from_address(factory).value
count_classes = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_void_p)(
    ctypes.c_void_p.from_address(vtable + 3 * slot).value)
reported = count_classes(factory)
assert reported == 2, "the factory reports %d classes, expected 2" % reported
assert module.ModuleExit() is True, "ModuleExit failed"
print("module loads, factory reports", reported, "classes")
PY

echo "== the archive =="
rm -f goldsrc_dsp_linux.zip
zip -qr goldsrc_dsp_linux.zip goldsrc_dsp.vst3
ls -l goldsrc_dsp_linux.zip
