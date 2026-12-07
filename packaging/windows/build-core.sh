#!/usr/bin/env bash
# Build this repository's LTFS core for Windows in an MSYS2 UCRT64 shell and
# stage it as one relocatable folder (what the GUI looks for in ltfs\bin):
#   <out>/ltfs.exe mkltfs.exe ltfsck.exe ltfsindextool.exe libltfs-0.dll
#   <out>/ltfs.conf             plugin paths relative to this folder
#   <out>/plugins/*.dll         tape, I/O scheduler and key manager plugins
#   <out>/messages/*.dat        ICU message bundles
#   <out>/*.dll                 every UCRT64 DLL the programs load (ICU, libxml2, ...)
#
# usage: packaging/windows/build-core.sh [build-dir] [out-dir]
# needs: WinFsp installed with its developer files (ltfs.exe mounts through
#        its FUSE layer; winfsp-x64.dll itself is loaded from WinFsp's folder
#        at run time, never copied), and the UCRT64 packages gcc, autotools,
#        libtool, pkgconf, icu, libxml2.
#
# autotools builds in the source tree, so the core sources are copied into
# <build-dir>/src first; the repository stays clean. Later runs only rebuild
# what changed.

set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD="${1:-$ROOT/build/windows-core}"
OUT="${2:-$BUILD/stage}"
SRC="$BUILD/src"
PREFIX="$BUILD/install"

if [[ "${MSYSTEM:-}" != "UCRT64" ]]; then
  echo "Run this from an MSYS2 UCRT64 shell (MSYSTEM=${MSYSTEM:-})" >&2
  exit 1
fi

echo "== Copying the core sources to $SRC"
mkdir -p "$SRC"
# Everything but the GUI, docs, packages and build output. Plain tar keeps
# file times, so make only rebuilds files that changed.
( cd "$ROOT" && tar --exclude=./.git --exclude=./gui --exclude=./dist --exclude=./build \
    --exclude=./shelves --exclude=./docs/legacy-tkinter --exclude=./logs -cf - . ) \
  | ( cd "$SRC" && tar xf - )

cd "$SRC"
if [[ ! -f Makefile ]]; then
  echo "== Configuring"
  ./autogen.sh > "$BUILD/autogen.log" 2>&1 || { tail -n 20 "$BUILD/autogen.log"; exit 1; }
  ./configure --prefix="$PREFIX" --disable-snmp > "$BUILD/configure.log" 2>&1 \
    || { tail -n 30 "$BUILD/configure.log"; exit 1; }
fi

echo "== Building"
make -j4 > "$BUILD/make.log" 2>&1 || { grep -E "error|Error" "$BUILD/make.log" | head -n 30; exit 1; }
make install > "$BUILD/install.log" 2>&1 || { tail -n 30 "$BUILD/install.log"; exit 1; }

echo "== Staging $OUT"
rm -rf "$OUT"
mkdir -p "$OUT/plugins" "$OUT/messages"
for exe in ltfs mkltfs ltfsck ltfsindextool; do
  cp "$PREFIX/bin/$exe.exe" "$OUT/"
done
cp "$PREFIX/bin/libltfs-0.dll" "$OUT/"
cp "$PREFIX"/lib/ltfs/*.dll "$OUT/plugins/"
cp "$SRC"/messages/*.dat "$OUT/messages/"
cp "$ROOT/packaging/windows/ltfs.conf" "$OUT/ltfs.conf"

# Every non-system DLL the programs and plugins load, from /ucrt64/bin.
# (WinFsp's DLL is delay-loaded from its own install folder: not listed.)
for pass in 1 2 3; do
  for f in "$OUT"/*.exe "$OUT"/*.dll "$OUT"/plugins/*.dll; do
    ldd "$f" | awk '/\/ucrt64\/bin\//{print $3}' | while read -r dll; do
      [[ -f "$OUT/$(basename "$dll")" ]] || cp "$dll" "$OUT/"
    done
  done
done

echo "== Check from a clean PATH"
CLEAN_PATH="/c/Windows/System32:/c/Windows"
for exe in ltfs mkltfs ltfsck; do
  /usr/bin/timeout 60 /usr/bin/env PATH="$CLEAN_PATH" "$OUT/$exe.exe" --version > "$BUILD/$exe-version.txt" 2>&1 \
    || { cat "$BUILD/$exe-version.txt"; echo "$exe.exe does not start from the staged folder" >&2; exit 1; }
  grep -h " version " "$BUILD/$exe-version.txt" | head -n 1 || true
done
echo "staged $(find "$OUT" -type f | wc -l) files in $OUT"
