#!/usr/bin/env bash
# Build this repository's LTFS core on Linux or macOS and stage it as one
# relocatable folder, the layout LTFS Manager's packages carry:
#   <out>/bin/ltfs mkltfs ltfsck ltfsindextool
#   <out>/lib/libltfs.*           the LTFS library
#   <out>/lib/ltfs/*.so           tape, I/O scheduler and key manager plugins
#   <out>/etc/ltfs.conf           plugin paths relative to etc/
#   <out>/etc/ltfs.conf.local
# The programs find etc/ltfs.conf from their own location (../etc/ltfs.conf,
# src/libltfs/config_file.c) and the library through a relative run path
# ($ORIGIN on Linux, @executable_path on macOS), so the folder works wherever
# it is put: inside an AppImage, a macOS app bundle or /usr/lib/ltfs-gui.
#
# Libraries from the system (ICU, libxml2, FUSE) are not copied here: the
# package tool does that (linuxdeploy for the AppImage, dpkg dependencies for
# the .deb, dylibbundler for the macOS app).
#
# usage: packaging/unix/build-core.sh [build-dir] [out-dir]
# env:   CONFIGURE_FLAGS  extra ./configure arguments
#        JOBS             parallel make jobs (default: number of CPUs)
#        LTFS_CORE_SKIP_CHECK=1  stage only, do not run the staged programs
#                         (macOS package: they start once libfuse is in the app)
# needs: autoconf, automake, libtool, pkg-config, ICU (with genrb), libxml2,
#        uuid (Linux), FUSE 2 headers (Linux libfuse-dev, macOS macFUSE),
#        patchelf (Linux).

set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD="${1:-$ROOT/build/unix-core}"
OUT="${2:-$BUILD/stage}"
SRC="$BUILD/src"
PREFIX="$BUILD/install"
OS="$(uname -s)"
if [[ "$OS" == Darwin ]]; then
  JOBS="${JOBS:-$(sysctl -n hw.ncpu)}"
else
  JOBS="${JOBS:-$(nproc)}"
fi

echo "== Copying the core sources to $SRC"
mkdir -p "$SRC"
( cd "$ROOT" && tar --exclude=./.git --exclude=./gui --exclude=./dist --exclude=./build \
    --exclude=./shelves --exclude=./docs/legacy-tkinter --exclude=./logs -cf - . ) \
  | ( cd "$SRC" && tar xf - )

cd "$SRC"
if [[ ! -f Makefile ]]; then
  echo "== Configuring"
  # shellcheck disable=SC2086
  { ./autogen.sh && ./configure --prefix="$PREFIX" --disable-snmp ${CONFIGURE_FLAGS:-}; } > "$BUILD/configure.log" 2>&1 \
    || { tail -n 40 "$BUILD/configure.log"; exit 1; }
fi

echo "== Building"
make -j"$JOBS" > "$BUILD/make.log" 2>&1 || { grep -E "error|Error" "$BUILD/make.log" | head -n 40; exit 1; }
make install > "$BUILD/install.log" 2>&1 || { tail -n 30 "$BUILD/install.log"; exit 1; }

echo "== Staging $OUT"
rm -rf "$OUT"
mkdir -p "$OUT/bin" "$OUT/lib/ltfs" "$OUT/etc"
for exe in ltfs mkltfs ltfsck ltfsindextool; do
  cp "$PREFIX/bin/$exe" "$OUT/bin/"
done
if [[ "$OS" == Darwin ]]; then
  cp -P "$PREFIX"/lib/libltfs*.dylib "$OUT/lib/"
  cp "$PREFIX"/lib/ltfs/*.so "$OUT/lib/ltfs/"
else
  cp -P "$PREFIX"/lib/libltfs.so* "$OUT/lib/"
  cp "$PREFIX"/lib/ltfs/*.so "$OUT/lib/ltfs/"
fi

# ltfs.conf with paths relative to etc/
sed -e "s#$PREFIX/lib/ltfs/#../lib/ltfs/#" \
    -e "s#^include .*/ltfs.conf.local#include ltfs.conf.local#" \
    "$PREFIX/etc/ltfs.conf" > "$OUT/etc/ltfs.conf"
cp "$PREFIX/etc/ltfs.conf.local" "$OUT/etc/"
if grep -n "$PREFIX" "$OUT/etc/ltfs.conf"; then
  echo "ltfs.conf still names the build folder" >&2
  exit 1
fi

echo "== Relative library paths"
if [[ "$OS" == Darwin ]]; then
  lib="$(cd "$OUT/lib" && ls libltfs.*.dylib | head -n 1)"
  install_name_tool -id "@rpath/$lib" "$OUT/lib/$lib"
  for f in "$OUT"/bin/* "$OUT"/lib/ltfs/*.so; do
    old="$(otool -L "$f" | awk -v l="$lib" '$1 ~ l {print $1; exit}')"
    [[ -n "$old" ]] && install_name_tool -change "$old" "@executable_path/../lib/$lib" "$f"
  done
else
  for f in "$OUT"/bin/*; do patchelf --set-rpath '$ORIGIN/../lib' "$f"; done
  for f in "$OUT"/lib/libltfs.so.*.*; do patchelf --set-rpath '$ORIGIN' "$f"; done
  for f in "$OUT"/lib/ltfs/*.so; do patchelf --set-rpath '$ORIGIN/..' "$f"; done
fi

if [[ "${LTFS_CORE_SKIP_CHECK:-0}" == 1 ]]; then
  # the caller checks the programs itself, after its own changes to them
  echo "staged $(find "$OUT" -type f | wc -l | tr -d ' ') files in $OUT (not run here)"
  exit 0
fi

echo "== Check from the staged folder"
TAPE="$(mktemp -d)"
LTFS_CONFIG_FILE= "$OUT/bin/mkltfs" -e file -d "$TAPE" -s CHK001 -n check -f > "$BUILD/mkltfs.txt" 2>&1 \
  || { cat "$BUILD/mkltfs.txt"; echo "mkltfs does not work from the staged folder" >&2; exit 1; }
# ltfsck: 0 = consistent, 1 = errors corrected; anything else is a failure
rc=0; "$OUT/bin/ltfsck" -e file "$TAPE" > "$BUILD/ltfsck.txt" 2>&1 || rc=$?
if (( rc > 1 )); then cat "$BUILD/ltfsck.txt"; echo "ltfsck does not work from the staged folder (exit $rc)" >&2; exit 1; fi
rm -rf "$TAPE"
"$OUT/bin/ltfs" --version 2>&1 | grep -i " version " | head -n 1 || true
echo "staged $(find "$OUT" -type f | wc -l | tr -d ' ') files in $OUT"
