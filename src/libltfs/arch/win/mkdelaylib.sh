#!/bin/sh
# Builds a delay-load import library for WinFsp's DLL, so LTFS programs start
# without WinFsp on PATH: win_util.c loads the DLL from WinFsp's install folder
# before the first FUSE call.
# usage: mkdelaylib.sh <winfsp-dir> <output-dir> <x64|a64|x86>
set -e
winfsp="$1"; out="$2"; arch="${3:-x64}"
dll="winfsp-${arch}.dll"
mkdir -p "$out"
objdump -p "$winfsp/bin/$dll" \
  | awk '/Ordinal\/Name Pointer\] Table/ {f=1; next} f && NF == 0 {exit} f {print $NF}' > "$out/winfsp.names"
test -s "$out/winfsp.names"
{ echo "LIBRARY $dll"; echo "EXPORTS"; cat "$out/winfsp.names"; } > "$out/winfsp-$arch.def"
dlltool -d "$out/winfsp-$arch.def" -D "$dll" -y "$out/libwinfsp-delay.a"
