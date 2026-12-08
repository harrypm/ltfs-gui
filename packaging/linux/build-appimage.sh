#!/usr/bin/env bash
# LTFS Manager as an AppImage: the app, the command line and this
# repository's LTFS core (usr/bin, usr/lib, usr/lib/ltfs, usr/etc/ltfs.conf),
# with every library they need except the ones an AppImage leaves to the
# system (glibc, FUSE's fusermount, the graphics stack).
#
# usage: packaging/linux/build-appimage.sh [build-dir]
# env:   QMAKE            qmake of the Qt to bundle (default: qmake6, qmake)
#        LTFS_GUI_DIST    where the AppImage goes (default: dist/)
#        JOBS             parallel build jobs
# needs: the core's build dependencies (packaging/unix/build-core.sh), cmake,
#        ninja, patchelf, file, and a Qt 6.4 or newer. linuxdeploy and its Qt
#        plugin are downloaded into the build folder.
#
# Build on the oldest distribution the AppImage should run on: it needs a
# glibc at least as new as the build system's.

set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
VERSION="$(head -n 1 "$ROOT/gui/VERSION" | tr -d '[:space:]')"
BUILD="${1:-$ROOT/build/appimage}"
DIST="${LTFS_GUI_DIST:-$ROOT/dist}"
ARCH="$(uname -m)"           # x86_64 or aarch64
APPDIR="$BUILD/AppDir"
NAME="ltfs-gui-${VERSION}-linux-${ARCH}.AppImage"
JOBS="${JOBS:-$(nproc)}"
QMAKE="${QMAKE:-$(command -v qmake6 || command -v qmake)}"
LINUXDEPLOY_URL="https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-${ARCH}.AppImage"
QT_PLUGIN_URL="https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-${ARCH}.AppImage"

echo "== Building LTFS Manager $VERSION ($ARCH, Qt from $QMAKE)"
QT_PREFIX="$("$QMAKE" -query QT_INSTALL_PREFIX)"
cmake -S "$ROOT/gui" -B "$BUILD/gui" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_PREFIX_PATH="$QT_PREFIX" >/dev/null
cmake --build "$BUILD/gui" -j"$JOBS"

echo "== Tests"
QT_QPA_PLATFORM=offscreen ctest --test-dir "$BUILD/gui" --output-on-failure > "$BUILD/ctest.log" \
  || { cat "$BUILD/ctest.log"; exit 1; }
tail -n 3 "$BUILD/ctest.log"

rm -rf "$APPDIR"
DESTDIR="$APPDIR" cmake --install "$BUILD/gui" >/dev/null

echo "== LTFS core"
JOBS="$JOBS" "$ROOT/packaging/unix/build-core.sh" "$BUILD/core" "$BUILD/core/stage"
cp -a "$BUILD/core/stage/." "$APPDIR/usr/"

echo "== linuxdeploy"
mkdir -p "$BUILD/tools"
for url in "$LINUXDEPLOY_URL" "$QT_PLUGIN_URL"; do
  f="$BUILD/tools/$(basename "$url")"
  [[ -f "$f" ]] || curl -fsSL -o "$f" "$url"
  chmod +x "$f"
done
export APPIMAGE_EXTRACT_AND_RUN=1 QMAKE
export LDAI_OUTPUT="$BUILD/$NAME" OUTPUT="$BUILD/$NAME"
export EXTRA_PLATFORM_PLUGINS="libqoffscreen.so"
rm -f "$BUILD/$NAME"
# The core's programs and plugins are deployed too: their libraries (ICU,
# libxml2, ...) go to usr/lib, which their run paths already point at.
(
  cd "$BUILD"
  PATH="$BUILD/tools:$PATH" "$BUILD/tools/linuxdeploy-${ARCH}.AppImage" --appdir "$APPDIR" \
    --plugin qt \
    -e "$APPDIR/usr/bin/ltfs-gui" -e "$APPDIR/usr/bin/ltfs-gui-cli" \
    -e "$APPDIR/usr/bin/ltfs" -e "$APPDIR/usr/bin/mkltfs" -e "$APPDIR/usr/bin/ltfsck" -e "$APPDIR/usr/bin/ltfsindextool" \
    -d "$APPDIR/usr/share/applications/ltfs-gui.desktop" \
    -i "$APPDIR/usr/share/icons/hicolor/512x512/apps/ltfs-gui.png" \
    > "$BUILD/linuxdeploy.log" 2>&1 || { tail -n 40 "$BUILD/linuxdeploy.log"; exit 1; }
  # plugin dependencies that the programs do not have themselves
  for so in "$APPDIR"/usr/lib/ltfs/*.so; do
    ldd "$so" | awk '/=> \//{print $3}' | while read -r dep; do
      case "$(basename "$dep")" in
        libc.so*|libm.so*|libpthread.so*|libdl.so*|librt.so*|ld-linux*|libgcc_s.so*|libstdc++.so*) ;;
        *) [[ -e "$APPDIR/usr/lib/$(basename "$dep")" ]] || cp -L "$dep" "$APPDIR/usr/lib/" ;;
      esac
    done
    patchelf --set-rpath '$ORIGIN/..' "$so"
  done
  PATH="$BUILD/tools:$PATH" "$BUILD/tools/linuxdeploy-${ARCH}.AppImage" --appdir "$APPDIR" \
    --output appimage >> "$BUILD/linuxdeploy.log" 2>&1 || { tail -n 40 "$BUILD/linuxdeploy.log"; exit 1; }
)

echo "== Check the AppImage"
CHECK="$BUILD/check"
rm -rf "$CHECK" && mkdir -p "$CHECK"
( cd "$CHECK" && "$BUILD/$NAME" --appimage-extract > /dev/null )
EXTRACTED="$CHECK/squashfs-root"
# the bundled core, run from the extracted image with a clean environment
TAPE="$(mktemp -d)"
env -i PATH=/usr/bin:/bin "$EXTRACTED/usr/bin/mkltfs" -e file -d "$TAPE" -s APP001 -n check -f > "$BUILD/mkltfs-check.txt" 2>&1 \
  || { cat "$BUILD/mkltfs-check.txt"; echo "the bundled mkltfs does not work" >&2; exit 1; }
rm -rf "$TAPE"
# the app finds the bundled core
APPDIR="$EXTRACTED" QT_QPA_PLATFORM=offscreen "$EXTRACTED/usr/bin/ltfs-gui-cli" tools > "$BUILD/tools-check.txt" 2>&1 || true
cat "$BUILD/tools-check.txt" | head -n 6
grep -q "$EXTRACTED/usr/bin/ltfs" "$BUILD/tools-check.txt" \
  || { echo "ltfs-gui-cli does not find the bundled LTFS core" >&2; exit 1; }
"$BUILD/$NAME" --appimage-version > /dev/null 2>&1 || true

mkdir -p "$DIST"
cp "$BUILD/$NAME" "$DIST/"
echo "== $DIST/$NAME"
