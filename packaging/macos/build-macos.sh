#!/usr/bin/env bash
# LTFS Manager as a macOS app in a disk image (.dmg), for the architecture
# of the Mac it is built on (arm64 or x86_64):
#   LTFS Manager.app/Contents/MacOS/ltfs-gui, ltfs-gui-cli
#   LTFS Manager.app/Contents/Frameworks, PlugIns     Qt (macdeployqt)
#   LTFS Manager.app/Contents/Resources/ltfs/{bin,lib,etc}  this repository's LTFS core
#   LTFS Manager.app/Contents/Resources/ltfs/lib/fuse       macFUSE's libfuse and the framework it loads, as a fallback
#   LTFS Manager.app/Contents/Resources/macfuse             the macFUSE installer and its licence
# Every Homebrew library is copied into the app. Nothing has to be on the Mac
# to start the app and its LTFS programs (format, check). Mounting a tape
# needs macFUSE, a system extension that only its own installer can set up:
# that installer comes inside the app (Install macFUSE on the Mount tab).
# The core programs use the libfuse of an installed macFUSE (it matches the
# installed extension) and the copy in the app when there is none.
# The app is signed ad hoc, not with a Developer ID.
#
# macFUSE does not have to be installed on the Mac that builds: the headers,
# the library and the fallback copies are taken out of its installer package.
#
# usage: packaging/macos/build-macos.sh [build-dir]
# env:   LTFS_GUI_DIST    where the .dmg goes (default: dist/)
#        MACFUSE_DMG      a local copy of macFUSE's disk image (default: the
#                         release named in the script, downloaded and checked
#                         by its checksum)
#        MACFUSE_VERSION, MACFUSE_SHA256   another macFUSE release
#        JOBS             parallel build jobs
# needs: Homebrew: qtbase ninja cmake autoconf automake libtool pkg-config
#        icu4c libxml2 ossp-uuid.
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
# The offscreen platform as well, as in the other packages: --gui-test and
# --screenshots then work without a display (an SSH session), and this script
# uses them to check the finished app. Its Qt references are set right with
# the rest of the app further down.
OFFSCREEN="$QT/share/qt/plugins/platforms/libqoffscreen.dylib"
[ -f "$OFFSCREEN" ] || { echo "$OFFSCREEN not found" >&2; exit 1; }
cp "$OFFSCREEN" "$APP/Contents/PlugIns/platforms/"
chmod u+w "$APP/Contents/PlugIns/platforms/libqoffscreen.dylib"

echo "== macFUSE (installer, headers, library)"
# macFUSE's licence allows passing it on with free software (see
# packaging/macos/macfuse-LICENSE.txt, which goes along).
# One known release, checked by its checksum, so every build carries the same
# installer whatever Homebrew on the build machine has. MACFUSE_DMG names a
# local copy of that file to use and skips the download.
MACFUSE_VERSION="${MACFUSE_VERSION:-5.5.0}"
MACFUSE_SHA256="${MACFUSE_SHA256:-92c21ef2db4199bcf5bddc8e6efb57b23ecb9715f74ab38cba2c77ab226d3830}"
MACFUSE_URL="https://github.com/macfuse/macfuse/releases/download/macfuse-$MACFUSE_VERSION/macfuse-$MACFUSE_VERSION.dmg"
if [ -z "${MACFUSE_DMG:-}" ]; then
  MACFUSE_DMG="$BUILD/macfuse-$MACFUSE_VERSION.dmg"
  if [ ! -f "$MACFUSE_DMG" ] || [ "$(shasum -a 256 "$MACFUSE_DMG" | cut -d' ' -f1)" != "$MACFUSE_SHA256" ]; then
    mkdir -p "$BUILD"
    curl -fL --retry 3 -o "$MACFUSE_DMG" "$MACFUSE_URL"
  fi
fi
[ -f "$MACFUSE_DMG" ] || { echo "macFUSE's disk image was not found: $MACFUSE_DMG" >&2; exit 1; }
MACFUSE_GOT="$(shasum -a 256 "$MACFUSE_DMG" | cut -d' ' -f1)"
if [ "$MACFUSE_GOT" != "$MACFUSE_SHA256" ]; then
  echo "macFUSE's disk image has checksum $MACFUSE_GOT, expected $MACFUSE_SHA256 (macFUSE $MACFUSE_VERSION)" >&2
  exit 1
fi
MNT="$BUILD/macfuse-image"
hdiutil detach "$MNT" > /dev/null 2>&1 || true
rm -rf "$MNT" && mkdir -p "$MNT"
echo Y | hdiutil attach "$MACFUSE_DMG" -nobrowse -readonly -mountpoint "$MNT" > /dev/null
INSTALLER="$(find "$MNT" -maxdepth 2 -name '*.pkg' | sed -n 1p)"
if [ -z "$INSTALLER" ]; then
  ls -la "$MNT"
  hdiutil detach "$MNT" > /dev/null || true
  echo "no installer package in $MACFUSE_DMG" >&2
  exit 1
fi
rm -rf "$APP/Contents/Resources/macfuse" && mkdir -p "$APP/Contents/Resources/macfuse"
MACFUSE_PKG="$APP/Contents/Resources/macfuse/Install macFUSE.pkg"
cp -R "$INSTALLER" "$MACFUSE_PKG"
hdiutil detach "$MNT" > /dev/null || true
cp "$ROOT/packaging/macos/macfuse-LICENSE.txt" "$APP/Contents/Resources/macfuse/LICENSE.txt"
# it must be the developer's signed package, as downloaded
pkgutil --check-signature "$MACFUSE_PKG" > "$BUILD/macfuse-signature.txt" \
  || { cat "$BUILD/macfuse-signature.txt"; echo "the macFUSE installer is not signed" >&2; exit 1; }
sed -n 2,3p "$BUILD/macfuse-signature.txt"
echo "installer from $(basename "$MACFUSE_DMG"): $(du -sh "$MACFUSE_PKG" | cut -f1)"
# What the installer would put on the Mac, unpacked: usr/local (headers,
# libfuse) and Library/Filesystems/macfuse.fs (the framework libfuse loads).
rm -rf "$BUILD/macfuse-unpacked"
pkgutil --expand-full "$MACFUSE_PKG" "$BUILD/macfuse-unpacked" > /dev/null
MACFUSE_ROOT="$(find "$BUILD/macfuse-unpacked" -type d -path '*/Payload/usr/local/lib' | sed -n 1p)"
MACFUSE_ROOT="${MACFUSE_ROOT%/usr/local/lib}"
[ -n "$MACFUSE_ROOT" ] && [ -f "$MACFUSE_ROOT/usr/local/lib/pkgconfig/fuse.pc" ] \
  || { echo "the macFUSE installer holds no libfuse (usr/local/lib/pkgconfig/fuse.pc)" >&2; exit 1; }
# fuse.pc for building against the unpacked copy
mkdir -p "$BUILD/macfuse-pkgconfig"
sed "s#^prefix=.*#prefix=$MACFUSE_ROOT/usr/local#" "$MACFUSE_ROOT/usr/local/lib/pkgconfig/fuse.pc" > "$BUILD/macfuse-pkgconfig/fuse.pc"

echo "== LTFS core"
export PKG_CONFIG_PATH="$BUILD/macfuse-pkgconfig:$(brew --prefix icu4c)/lib/pkgconfig:$(brew --prefix libxml2)/lib/pkgconfig:$(brew --prefix ossp-uuid)/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
export PATH="$(brew --prefix icu4c)/bin:$(brew --prefix icu4c)/sbin:$(brew --prefix libtool)/libexec/gnubin:$PATH"
# The staged programs name libfuse by its place on a Mac with macFUSE and do
# not start on a Mac without it yet: they are checked further down, in the app.
LTFS_CORE_SKIP_CHECK=1 JOBS="$JOBS" "$ROOT/packaging/unix/build-core.sh" "$BUILD/core" "$BUILD/core/stage"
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

echo "== FUSE library"
# The core links macFUSE's libfuse by its place on a Mac with macFUSE
# (/usr/local/lib). It becomes an @rpath reference that is looked up there
# first and in the app's own copy second. libfuse in turn loads a framework
# from macFUSE's folder in /Library/Filesystems: the copy gets its own copy
# of that framework beside it. (The copies are for the programs that do not
# mount: mounting needs the installed macFUSE in any case.)
FUSE_FALLBACK="$CORE/lib/fuse"
SYSTEM_FUSE=""
mkdir -p "$FUSE_FALLBACK"
for f in "$CORE"/bin/* "$CORE"/lib/ltfs/*.so "$CORE"/lib/*.dylib; do
  [ -L "$f" ] && continue
  for dep in $(otool -L "$f" | tail -n +2 | awk '{print $1}'); do
    is_fuse "$dep" || continue
    case "$dep" in @rpath/*) continue ;; esac
    base="$(basename "$dep")"
    if [ ! -e "$FUSE_FALLBACK/$base" ]; then
      cp -L "$MACFUSE_ROOT$dep" "$FUSE_FALLBACK/$base"
      chmod u+w "$FUSE_FALLBACK/$base"
      install_name_tool -id "@rpath/$base" "$FUSE_FALLBACK/$base"
      SYSTEM_FUSE="$dep"
      echo "fallback copy of $dep ($(lipo -archs "$FUSE_FALLBACK/$base"))"
    fi
    install_name_tool -change "$dep" "@rpath/$base" "$f"
  done
done
[ -n "$SYSTEM_FUSE" ] || { echo "no core program links libfuse" >&2; exit 1; }
# what the copies load from macFUSE's own folder comes along, unchanged
for f in "$FUSE_FALLBACK"/*.dylib; do
  for dep in $(otool -L "$f" | tail -n +2 | awk '{print $1}'); do
    case "$dep" in
      /Library/Filesystems/*.fs/Contents/Frameworks/*.framework/*)
        framework="${dep%.framework/*}.framework"
        inside="${dep#"$framework"/}"
        name="$(basename "$framework")"
        [ -d "$MACFUSE_ROOT$framework" ] || { echo "$framework is not in the macFUSE installer" >&2; exit 1; }
        [ -e "$FUSE_FALLBACK/$name" ] || cp -R "$MACFUSE_ROOT$framework" "$FUSE_FALLBACK/$name"
        install_name_tool -change "$dep" "@loader_path/$name/$inside" "$f"
        echo "with $name"
        ;;
    esac
  done
done
# the copies themselves may only need macOS and each other
other="$(find "$FUSE_FALLBACK" -type f | while read -r f; do
  if macho "$f"; then otool -L "$f" | tail -n +2 | awk '{print $1}'; fi
done | grep -vE '^(/usr/lib/|/System/|@rpath/|@loader_path/|/Library/Filesystems/[a-z]*fuse\.fs/)' || true)"
[ -z "$other" ] || { echo "macFUSE's libfuse needs more than macOS: $other" >&2; exit 1; }
add_rpath() {
  otool -l "$2" | grep -A2 LC_RPATH | grep -q "path $1 " || install_name_tool -add_rpath "$1" "$2"
}
for f in "$CORE"/bin/*; do
  add_rpath "$(dirname "$SYSTEM_FUSE")" "$f"
  add_rpath "@executable_path/../lib/fuse" "$f"
done
cp "$ROOT/packaging/macos/macfuse-LICENSE.txt" "$FUSE_FALLBACK/LICENSE.txt"

echo "== Signing (ad hoc)"
# Finder attributes that came along from macFUSE's disk image would stop
# codesign ("resource fork, Finder information, or similar detritus")
xattr -cr "$APP"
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
"$APP/Contents/MacOS/ltfs-gui" --self-test > "$BUILD/self-test.txt" 2>&1 || true
grep "^TLS:" "$BUILD/self-test.txt" || { cat "$BUILD/self-test.txt"; echo "no TLS library for the update check" >&2; exit 1; }

# Which libfuse a core program loads, and everything any program of the app
# loads: only macOS, the app itself and (when installed) macFUSE's libfuse.
# (dyld prints "dyld[pid]: <uuid> path"; the app's path has a space in it)
loaded_libraries() {
  { DYLD_PRINT_LIBRARIES=1 "$@" 2>&1 >/dev/null || true; } | sed -n 's/^dyld\[[0-9]*\]: <[^>]*> //p'
}
fuse_in_use() { loaded_libraries "$CORE/bin/mkltfs" --version | grep -iE "/lib(fuse|osxfuse|macfuse)[^/]*$" | sed -n 1p; }
check_loaded() {
  local what="$1" bad
  shift
  bad="$(loaded_libraries "$@" | grep -vE "^(/usr/lib/|/System/|/Library/Apple/|/Library/Filesystems/[a-z]*fuse\.fs/)" | grep -vF "$APP/" \
    | grep -viE "/lib(fuse|osxfuse|macfuse)[^/]*$" || true)"
  if [ -n "$bad" ]; then
    echo "$bad" | head -n 20
    echo "$what loads libraries from outside the app" >&2
    return 1
  fi
}
[ -n "$(loaded_libraries "$CORE/bin/mkltfs" --version)" ] || { echo "dyld did not list the loaded libraries" >&2; exit 1; }
check_loaded "ltfs-gui-cli" "$APP/Contents/MacOS/ltfs-gui-cli" tools
check_loaded "ltfs-gui" "$APP/Contents/MacOS/ltfs-gui" --self-test
check_loaded "mkltfs" "$CORE/bin/mkltfs" --version
check_loaded "ltfs" "$CORE/bin/ltfs" --version
echo "programs load only macOS, the app and macFUSE"

# The core on a file tape, from a clean environment
check_core() { # label
  local tape rc=0
  tape="$(mktemp -d)"
  env -i PATH=/usr/bin:/bin "$CORE/bin/mkltfs" -e file -d "$tape" -s MAC002 -n check -f > "$BUILD/mkltfs-$1.txt" 2>&1 \
    || { cat "$BUILD/mkltfs-$1.txt"; echo "mkltfs does not work ($1)" >&2; return 1; }
  env -i PATH=/usr/bin:/bin "$CORE/bin/ltfsck" -e file "$tape" > "$BUILD/ltfsck-$1.txt" 2>&1 || rc=$?
  [ "$rc" -le 1 ] || { cat "$BUILD/ltfsck-$1.txt"; echo "ltfsck does not work ($1, exit $rc)" >&2; return 1; }
  rm -rf "$tape"
  "$CORE/bin/ltfs" --version > "$BUILD/ltfs-version-$1.txt" 2>&1 || true
  grep -qi " version " "$BUILD/ltfs-version-$1.txt" || { cat "$BUILD/ltfs-version-$1.txt"; echo "ltfs does not start ($1)" >&2; return 1; }
  echo "mkltfs and ltfsck work on a file tape, ltfs starts ($1)"
}
# What a Mac without macFUSE must show: the copy of libfuse in use, the core
# working, and the app pointing at its macFUSE installer.
check_without_macfuse() {
  echo "libfuse in use: $(fuse_in_use)"
  case "$(fuse_in_use)" in
    "$FUSE_FALLBACK"/*) ;;
    *) echo "without macFUSE, the copy in the app must be the one in use" >&2; return 1 ;;
  esac
  check_core without-macfuse || return 1
  "$APP/Contents/MacOS/ltfs-gui-cli" tools > "$BUILD/tools-without-macfuse.txt" 2>&1 || true
  grep -q "^Version: LTFS" "$BUILD/tools-without-macfuse.txt" \
    || { cat "$BUILD/tools-without-macfuse.txt"; echo "the app cannot start the bundled ltfs without macFUSE" >&2; return 1; }
  "$APP/Contents/MacOS/ltfs-gui" --self-test > "$BUILD/self-test-without-macfuse.txt" 2>&1 || true
  grep -A2 "^Mount prerequisites" "$BUILD/self-test-without-macfuse.txt" || true
  grep -q "Resources/macfuse/Install macFUSE.pkg" "$BUILD/self-test-without-macfuse.txt" \
    || { echo "the app does not point at its macFUSE installer" >&2; return 1; }
  # every tab, the Mount tab with the Install macFUSE button among them, for a look
  QT_QPA_PLATFORM=offscreen "$APP/Contents/MacOS/ltfs-gui" --screenshots "$BUILD/screenshots-without-macfuse" > /dev/null 2>&1 || true
  QT_QPA_PLATFORM=offscreen "$APP/Contents/MacOS/ltfs-gui" --gui-test --out "$BUILD/gui-test-without-macfuse.txt" > /dev/null 2>&1 \
    || { cat "$BUILD/gui-test-without-macfuse.txt"; echo "the window test fails without macFUSE" >&2; return 1; }
  tail -n 1 "$BUILD/gui-test-without-macfuse.txt"
}

if [ -e "$SYSTEM_FUSE" ]; then
  echo "== Check with macFUSE (installed on this Mac)"
  echo "libfuse in use: $(fuse_in_use)"
  case "$(fuse_in_use)" in
    "") echo "no libfuse was loaded" >&2; exit 1 ;;
    "$APP"/*) echo "with macFUSE installed, its own libfuse must be the one in use" >&2; exit 1 ;;
  esac
  check_core with-macfuse
  # The same without macFUSE, where this build may put it aside for a moment
  # (a build machine: CI=true and sudo without a password).
  if [ "${CI:-}" = "true" ] && sudo -n true 2>/dev/null; then
    echo "== Check without macFUSE (put aside)"
    FS=""
    for d in /Library/Filesystems/macfuse.fs /Library/Filesystems/osxfuse.fs; do
      if [ -e "$d" ]; then FS="$FS $d"; fi
    done
    restore_macfuse() {
      sudo mv "$SYSTEM_FUSE.put-aside" "$SYSTEM_FUSE" 2>/dev/null || true
      for d in $FS; do sudo mv "$d.put-aside" "$d" 2>/dev/null || true; done
    }
    trap restore_macfuse EXIT
    sudo mv "$SYSTEM_FUSE" "$SYSTEM_FUSE.put-aside"
    for d in $FS; do sudo mv "$d" "$d.put-aside"; done
    check_without_macfuse
    restore_macfuse
    trap - EXIT
  fi
else
  echo "== Check without macFUSE (not installed on this Mac)"
  check_without_macfuse
fi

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
