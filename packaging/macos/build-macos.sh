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
export PATH="$(brew --prefix icu4c)/bin:$(brew --prefix icu4c)/sbin:$(brew --prefix libtool)/libexec/gnubin:$PATH"
JOBS="$JOBS" "$ROOT/packaging/unix/build-core.sh" "$BUILD/core" "$BUILD/core/stage"
CORE="$APP/Contents/Resources/ltfs"
rm -rf "$CORE" && mkdir -p "$CORE"
cp -R "$BUILD/core/stage/." "$CORE/"

echo "== Homebrew libraries"
# Each Mach-O file gets its Homebrew dependencies copied next to the others
# and referred to through @executable_path:
#   the LTFS core (Resources/ltfs)  -> Resources/ltfs/lib, @executable_path/../lib
#     (every core file is loaded by a program in Resources/ltfs/bin)
#   the app (MacOS, Frameworks, PlugIns) -> Frameworks, @executable_path/../Frameworks
#     (whatever macdeployqt left pointing at Homebrew)
# macFUSE's libfuse stays a system library: it belongs to macFUSE's extension.
from_brew() {
  case "$1" in
    "$BREW"/*|/usr/local/opt/*|/usr/local/Cellar/*|/opt/homebrew/*) return 0 ;;
  esac
  return 1
}
is_fuse() {
  case "$(basename "$1")" in libfuse*|libosxfuse*|libmacfuse*) return 0 ;; esac
  return 1
}
find_rpath_lib() {
  for d in "$BREW/lib" "$BREW"/opt/*/lib; do
    if [ -e "$d/$1" ]; then echo "$d/$1"; return 0; fi
  done
  echo ""
}
macho() { file -b "$1" | grep -q "Mach-O"; }

# bundle_deps QUEUE-FILE DEST-DIR REF-PREFIX
bundle_deps() {
  local queue="$1" dest="$2" ref="$3" i=0 line file origdir self dep base orig real fw
  while :; do
    i=$((i + 1))
    line="$(sed -n "${i}p" "$queue")"
    [ -n "$line" ] || break
    file="${line%%|*}"
    origdir="${line#*|}"
    self="$(otool -D "$file" 2>/dev/null | sed -n 2p)"
    if [ -n "$self" ] && from_brew "$self"; then
      case "$self" in
        *.framework/*) install_name_tool -id "$ref/${self#*/lib/}" "$file" ;;
        *) install_name_tool -id "$ref/$(basename "$self")" "$file" ;;
      esac
    fi
    for dep in $(otool -L "$file" | tail -n +2 | awk '{print $1}'); do
      [ "$dep" != "$self" ] || continue
      is_fuse "$dep" && continue
      case "$dep" in
        @loader_path/*) orig="$origdir/${dep#@loader_path/}" ;;
        @rpath/*) orig="$(find_rpath_lib "${dep#@rpath/}")" ;;
        *) orig="$dep" ;;
      esac
      [ -n "$orig" ] && from_brew "$orig" || continue
      case "$orig" in
        *.framework/*)
          # a Qt framework macdeployqt copied but did not re-point
          fw="${orig#*/lib/}"
          [ -e "$dest/$fw" ] || { echo "missing framework $fw (needed by $file)" >&2; return 1; }
          install_name_tool -change "$dep" "$ref/$fw" "$file"
          continue ;;
      esac
      base="$(basename "$dep")"
      if [ ! -e "$dest/$base" ]; then
        cp -L "$orig" "$dest/$base"
        chmod u+w "$dest/$base"
        install_name_tool -id "$ref/$base" "$dest/$base"
        real="$(cd "$(dirname "$orig")" && pwd -P)"
        echo "$dest/$base|$real" >> "$queue"
      fi
      install_name_tool -change "$dep" "$ref/$base" "$file"
    done
  done
}

QUEUE="$BUILD/bundle-core.txt"
: > "$QUEUE"
for f in "$CORE"/bin/* "$CORE"/lib/ltfs/*.so "$CORE"/lib/*.dylib; do
  [ -L "$f" ] || echo "$f|" >> "$QUEUE"
done
bundle_deps "$QUEUE" "$CORE/lib" "@executable_path/../lib"
echo "core: $(grep -c '|.' "$QUEUE" || true) Homebrew libraries copied"

QUEUE="$BUILD/bundle-app.txt"
: > "$QUEUE"
find "$APP/Contents/MacOS" "$APP/Contents/Frameworks" "$APP/Contents/PlugIns" -type f | while read -r f; do
  macho "$f" && echo "$f|" >> "$QUEUE"
done
bundle_deps "$QUEUE" "$APP/Contents/Frameworks" "@executable_path/../Frameworks"
echo "app: $(grep -c '|.' "$QUEUE" || true) Homebrew libraries copied"

echo "== Signing (ad hoc)"
find "$CORE" -type f | while read -r f; do
  if macho "$f"; then codesign --force -s - "$f"; fi
done
codesign --force --deep -s - "$APP"
codesign --verify --deep "$APP"

echo "== Check the app"
left="$(find "$APP" -type f | while read -r f; do
  if macho "$f"; then
    self="$(otool -D "$f" 2>/dev/null | sed -n 2p)"
    otool -L "$f" | tail -n +2 | awk -v f="$f" -v s="$self" '$1 != s {print f ": " $1}'
  fi
done | grep -E "$BREW/|/usr/local/opt/|/usr/local/Cellar/|/opt/homebrew/" | grep -vE "/lib(fuse|osxfuse|macfuse)[^/]*$" || true)"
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
# hdiutil fails now and then with "Resource busy" on build machines: retry
for attempt in 1 2 3 4 5; do
  if hdiutil create -volname "LTFS Manager $VERSION" -srcfolder "$IMG" -fs HFS+ -format UDZO -ov "$DIST/$NAME" >/dev/null; then
    break
  fi
  [ "$attempt" -lt 5 ] || { echo "hdiutil failed $attempt times" >&2; exit 1; }
  echo "hdiutil failed (attempt $attempt), trying again"
  sleep $((attempt * 5))
done
echo "== $DIST/$NAME"
