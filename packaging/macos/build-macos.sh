#!/usr/bin/env bash
# LTFS Manager as a macOS app in a disk image (.dmg), for the architecture
# of the Mac it is built on (arm64 or x86_64):
#   LTFS Manager.app/Contents/MacOS/ltfs-gui, ltfs-gui-cli
#   LTFS Manager.app/Contents/Frameworks, PlugIns     Qt (macdeployqt)
#   LTFS Manager.app/Contents/Resources/ltfs/{bin,lib,etc}  this repository's LTFS core
# Every Homebrew library is copied into the app; macFUSE is not (it must be
# installed on the Mac to mount a tape: its library belongs to its kernel
# extension). The app is signed ad hoc, not with a Developer ID.
#
# usage: packaging/macos/build-macos.sh [build-dir]
# env:   LTFS_GUI_DIST    where the .dmg goes (default: dist/)
#        JOBS             parallel build jobs
# needs: Homebrew: qtbase ninja cmake autoconf automake libtool pkg-config
#        icu4c libxml2 ossp-uuid, and macFUSE (brew install --cask macfuse)
#        for the FUSE headers.
#
# Written for the bash 3.2 that macOS ships.

set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
VERSION="$(head -n 1 "$ROOT/gui/VERSION" | tr -d '[:space:]')"
BUILD="${1:-$ROOT/build/macos}"
DIST="${LTFS_GUI_DIST:-$ROOT/dist}"
ARCH="$(uname -m)"           # arm64 or x86_64
JOBS="${JOBS:-$(sysctl -n hw.ncpu)}"
BREW="$(brew --prefix)"
QT="$(brew --prefix qtbase)"
NAME="ltfs-gui-${VERSION}-macos-${ARCH}.dmg"
APP="$BUILD/LTFS Manager.app"

echo "== Building LTFS Manager $VERSION ($ARCH)"
cmake -S "$ROOT/gui" -B "$BUILD/gui" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT" >/dev/null
cmake --build "$BUILD/gui" -j"$JOBS"

echo "== Tests"
QT_QPA_PLATFORM=offscreen ctest --test-dir "$BUILD/gui" --output-on-failure > "$BUILD/ctest.log" \
  || { cat "$BUILD/ctest.log"; exit 1; }
tail -n 3 "$BUILD/ctest.log"

rm -rf "$APP"
cp -R "$BUILD/gui/ltfs-gui.app" "$APP"
cp "$BUILD/gui/ltfs-gui-cli" "$APP/Contents/MacOS/"

echo "== Qt (macdeployqt)"
"$QT/bin/macdeployqt" "$APP" -executable="$APP/Contents/MacOS/ltfs-gui-cli" > "$BUILD/macdeployqt.log" 2>&1 \
  || { cat "$BUILD/macdeployqt.log"; exit 1; }

echo "== LTFS core"
export PKG_CONFIG_PATH="$(brew --prefix icu4c)/lib/pkgconfig:$(brew --prefix libxml2)/lib/pkgconfig:$(brew --prefix ossp-uuid)/lib/pkgconfig:/usr/local/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
export PATH="$(brew --prefix icu4c)/bin:$(brew --prefix icu4c)/sbin:$PATH"
JOBS="$JOBS" "$ROOT/packaging/unix/build-core.sh" "$BUILD/core" "$BUILD/core/stage"
CORE="$APP/Contents/Resources/ltfs"
rm -rf "$CORE" && mkdir -p "$CORE"
cp -R "$BUILD/core/stage/." "$CORE/"

echo "== Homebrew libraries of the core"
# Each Mach-O file of the core, and each library copied for it, gets its
# Homebrew dependencies copied to Resources/ltfs/lib and referred to as
# @executable_path/../lib (every one of them is loaded by a program in bin/).
QUEUE="$BUILD/bundle-queue.txt"
: > "$QUEUE"
for f in "$CORE"/bin/* "$CORE"/lib/ltfs/*.so; do echo "$f|" >> "$QUEUE"; done
for f in "$CORE"/lib/libltfs*.dylib; do [ -L "$f" ] || echo "$f|" >> "$QUEUE"; done

from_brew() {
  case "$1" in
    "$BREW"/*|/usr/local/opt/*|/usr/local/Cellar/*|/opt/homebrew/*) return 0 ;;
  esac
  return 1
}
find_rpath_lib() {
  for d in "$BREW/lib" "$BREW"/opt/*/lib; do
    if [ -f "$d/$1" ]; then echo "$d/$1"; return 0; fi
  done
  echo ""
}

i=0
while :; do
  i=$((i + 1))
  line="$(sed -n "${i}p" "$QUEUE")"
  [ -n "$line" ] || break
  file="${line%%|*}"
  origdir="${line#*|}"
  self="$(otool -D "$file" 2>/dev/null | sed -n 2p)"
  for dep in $(otool -L "$file" | tail -n +2 | awk '{print $1}'); do
    [ "$dep" != "$self" ] || continue
    base="$(basename "$dep")"
    case "$base" in libfuse*|libosxfuse*|libmacfuse*) continue ;; esac
    case "$dep" in
      @loader_path/*) orig="$origdir/${dep#@loader_path/}" ;;
      @rpath/*) orig="$(find_rpath_lib "${dep#@rpath/}")" ;;
      *) orig="$dep" ;;
    esac
    [ -n "$orig" ] && from_brew "$orig" || continue
    if [ ! -f "$CORE/lib/$base" ]; then
      cp -L "$orig" "$CORE/lib/$base"
      chmod u+w "$CORE/lib/$base"
      install_name_tool -id "@executable_path/../lib/$base" "$CORE/lib/$base"
      real="$(cd "$(dirname "$orig")" && pwd -P)"
      echo "$CORE/lib/$base|$real" >> "$QUEUE"
    fi
    install_name_tool -change "$dep" "@executable_path/../lib/$base" "$file"
  done
done
echo "$(grep -c '|.' "$QUEUE" || true) Homebrew libraries copied"

echo "== Signing (ad hoc)"
find "$CORE" -type f | while read -r f; do
  if file -b "$f" | grep -q "Mach-O"; then codesign --force -s - "$f" 2>/dev/null; fi
done
codesign --force --deep -s - "$APP"
codesign --verify --deep "$APP"

echo "== Check the app"
left="$(find "$APP" -type f | while read -r f; do
  if file -b "$f" | grep -q "Mach-O"; then
    otool -L "$f" | tail -n +2 | awk -v f="$f" '{print f ": " $1}'
  fi
done | grep -E "$BREW/|/usr/local/opt/|/usr/local/Cellar/|/opt/homebrew/" || true)"
if [ -n "$left" ]; then
  echo "$left" | head -n 20
  echo "the app still refers to Homebrew libraries" >&2
  exit 1
fi
TAPE="$(mktemp -d)"
env -i PATH=/usr/bin:/bin "$CORE/bin/mkltfs" -e file -d "$TAPE" -s MAC001 -n check -f > "$BUILD/mkltfs-check.txt" 2>&1 \
  || { cat "$BUILD/mkltfs-check.txt"; echo "the bundled mkltfs does not work" >&2; exit 1; }
rm -rf "$TAPE"
"$APP/Contents/MacOS/ltfs-gui-cli" tools > "$BUILD/tools-check.txt" 2>&1 || true
head -n 6 "$BUILD/tools-check.txt"
grep -q "Resources/ltfs/bin/mkltfs" "$BUILD/tools-check.txt" \
  || { echo "ltfs-gui-cli does not find the bundled LTFS core" >&2; exit 1; }
echo "minimum macOS: $(otool -l "$APP/Contents/MacOS/ltfs-gui" | awk '/minos/{print $2; exit}')"

echo "== Disk image"
IMG="$BUILD/dmg"
rm -rf "$IMG" && mkdir -p "$IMG"
cp -R "$APP" "$IMG/"
ln -s /Applications "$IMG/Applications"
mkdir -p "$DIST"
rm -f "$DIST/$NAME"
hdiutil create -volname "LTFS Manager $VERSION" -srcfolder "$IMG" -fs HFS+ -format UDZO -ov "$DIST/$NAME" >/dev/null
echo "== $DIST/$NAME"
