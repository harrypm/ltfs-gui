#!/usr/bin/env bash
# LTFS Manager as an AppImage: the app, the command line and this
# repository's LTFS core (usr/bin, usr/lib, usr/lib/ltfs, usr/etc/ltfs.conf),
# with every library they load. Only glibc and the C++ runtime (libstdc++,
# libgcc_s) are taken from the system, so the AppImage also starts on a
# minimal installation without X11 libraries, fontconfig or fonts:
#   usr/lib                   all libraries, also the ones linuxdeploy leaves
#                             to the system (X11, xcb, fontconfig, freetype,
#                             the GL dispatch libraries)
#   usr/lib/openssl           OpenSSL 3 for the update check, loaded only when
#                             the system has no libssl.so.3
#   usr/share/ltfs-gui/fonts  DejaVu fonts, used only when the system has none
#   usr/share/ltfs-gui/ca-certificates.crt
#                             CA certificates for the update check, used only
#                             when the system has none
# The app draws without OpenGL, so no graphics driver is needed. What cannot
# be inside: the kernel's FUSE and its setuid helper fusermount (to start the
# AppImage without unpacking it, and to mount a tape as a user).
#
# usage: packaging/linux/build-appimage.sh [build-dir]
# env:   QMAKE            qmake of the Qt to bundle (default: qmake6, qmake)
#        LTFS_GUI_DIST    where the AppImage goes (default: dist/)
#        DEJAVU_DIR       folder of DejaVuSans.ttf (default: Debian's)
#        JOBS             parallel build jobs
# needs: the core's build dependencies (packaging/unix/build-core.sh), cmake,
#        ninja, patchelf, file, a Qt 6.4 or newer, OpenSSL 3 (libssl.so.3),
#        the DejaVu fonts and CA certificates (/etc/ssl/certs/ca-certificates.crt).
#        linuxdeploy and its Qt plugin are downloaded into the build folder.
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
rm -f "$BUILD/$NAME" "$BUILD/bundled-extra.txt"

# What stays with the system: glibc and the C++ runtime.
is_system_lib() {
  case "$1" in
    ld-linux*|libc.so*|libm.so*|libdl.so*|libpthread.so*|librt.so*|libresolv.so*|libutil.so*|libanl.so*|libnsl.so*|libnss_*|libmvec.so*|libBrokenLocale.so*|libthread_db.so*|libgcc_s.so*|libstdc++.so*) return 0 ;;
  esac
  return 1
}
# every ELF file below a folder
elf_files() {
  find "$1" -type f | while read -r f; do
    if head -c 4 "$f" | grep -q ELF; then echo "$f"; fi
  done
}
# Copies every library a file in the AppDir loads from the system into
# usr/lib, until nothing but glibc and the C++ runtime is left outside.
bundle_everything() {
  local again=1 f dep base
  while [[ $again -eq 1 ]]; do
    again=0
    while read -r f; do
      while read -r dep; do
        base="$(basename "$dep")"
        if is_system_lib "$base" || [[ "$dep" == "$APPDIR"/* ]] || [[ -e "$APPDIR/usr/lib/$base" ]]; then
          continue
        fi
        cp -L "$dep" "$APPDIR/usr/lib/$base"
        chmod u+w "$APPDIR/usr/lib/$base"
        patchelf --set-rpath '$ORIGIN' "$APPDIR/usr/lib/$base"
        echo "$base" >> "$BUILD/bundled-extra.txt"
        again=1
      done < <(ldd "$f" 2>/dev/null | awk '/=> \//{print $3}')
    done < <(elf_files "$APPDIR/usr")
  done
}
# Lists what a folder's ELF files load from outside it, glibc and the C++
# runtime aside ("file: library"), and libraries that are not found at all.
outside_libraries() {
  local root="$1" f line base
  while read -r f; do
    while read -r line; do
      base="$(basename "${line%% *}")"
      if [[ "$line" == *"not found"* ]]; then
        echo "${f#"$root"/}: $line"
      elif [[ "$line" != "$root"/* ]] && ! is_system_lib "$base"; then
        echo "${f#"$root"/}: $line"
      fi
    done < <(ldd "$f" 2>/dev/null | awk '/not found/{print $1 " not found"} /=> \//{print $3}')
  done < <(elf_files "$root/usr")
}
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

  # The app draws its widgets without OpenGL: without the GL integration
  # plugins Qt never loads a graphics driver into the bundled libraries.
  rm -rf "$APPDIR/usr/plugins/xcbglintegrations"

  # OpenSSL 3 for the update check. Qt opens it by name when TLS is first
  # used. The system's copy is preferred (it gets security updates): the app
  # loads this one only when the system has none (useBundledTlsIfNeeded), so
  # it sits outside usr/lib, where it would always win.
  mkdir -p "$APPDIR/usr/lib/openssl"
  for lib in libcrypto.so.3 libssl.so.3; do
    src="$(find /usr/lib /usr/lib64 -name "$lib" -print -quit 2>/dev/null)"
    [[ -n "$src" ]] || { echo "$lib not found (Debian: libssl3)" >&2; exit 1; }
    cp -L "$src" "$APPDIR/usr/lib/openssl/$lib"
    chmod u+w "$APPDIR/usr/lib/openssl/$lib"
    patchelf --set-rpath '$ORIGIN' "$APPDIR/usr/lib/openssl/$lib"
  done

  # Fonts for a system without any (useBundledFontsIfNeeded in the app)
  FONTS="${DEJAVU_DIR:-/usr/share/fonts/truetype/dejavu}"
  mkdir -p "$APPDIR/usr/share/ltfs-gui/fonts"
  for font in DejaVuSans.ttf DejaVuSans-Bold.ttf DejaVuSansMono.ttf; do
    [[ -f "$FONTS/$font" ]] || { echo "$FONTS/$font not found (Debian: fonts-dejavu-core; or set DEJAVU_DIR)" >&2; exit 1; }
    cp "$FONTS/$font" "$APPDIR/usr/share/ltfs-gui/fonts/"
  done
  cp "$ROOT/packaging/linux/DejaVu-LICENSE.txt" "$APPDIR/usr/share/ltfs-gui/fonts/LICENSE.txt"

  # CA certificates for a system without any (useBundledTlsIfNeeded)
  CA_BUNDLE="${CA_BUNDLE:-/etc/ssl/certs/ca-certificates.crt}"
  [[ -s "$CA_BUNDLE" ]] || { echo "$CA_BUNDLE not found (Debian: ca-certificates; or set CA_BUNDLE)" >&2; exit 1; }
  cp -L "$CA_BUNDLE" "$APPDIR/usr/share/ltfs-gui/ca-certificates.crt"

  bundle_everything
  echo "copied besides linuxdeploy's set: $(sort -u "$BUILD/bundled-extra.txt" 2>/dev/null | tr '\n' ' ')"

  # the start script replaces the link to the app that the first run made
  rm -f "$APPDIR/AppRun"
  cp "$ROOT/packaging/linux/AppRun.sh" "$BUILD/AppRun"
  chmod 0755 "$BUILD/AppRun"
  PATH="$BUILD/tools:$PATH" "$BUILD/tools/linuxdeploy-${ARCH}.AppImage" --appdir "$APPDIR" \
    --custom-apprun "$BUILD/AppRun" \
    --output appimage >> "$BUILD/linuxdeploy.log" 2>&1 || { tail -n 40 "$BUILD/linuxdeploy.log"; exit 1; }
)

echo "== Check the AppImage"
CHECK="$BUILD/check"
rm -rf "$CHECK" && mkdir -p "$CHECK"
( cd "$CHECK" && "$BUILD/$NAME" --appimage-extract > /dev/null )
EXTRACTED="$CHECK/squashfs-root"
# nothing but glibc and the C++ runtime may come from the system
outside_libraries "$EXTRACTED" > "$BUILD/outside-libraries.txt"
if [[ -s "$BUILD/outside-libraries.txt" ]]; then
  head -n 40 "$BUILD/outside-libraries.txt"
  echo "the AppImage still needs libraries from the system" >&2
  exit 1
fi
echo "libraries: only glibc and the C++ runtime come from the system"
# the system's OpenSSL must stay preferred: no copy in usr/lib
if ls "$EXTRACTED"/usr/lib/libssl.so* "$EXTRACTED"/usr/lib/libcrypto.so* > /dev/null 2>&1; then
  echo "OpenSSL ended up in usr/lib, where it would always replace the system's" >&2
  exit 1
fi
[[ -x "$EXTRACTED/AppRun" && ! -L "$EXTRACTED/AppRun" ]] || { echo "AppRun is not the start script" >&2; exit 1; }
# the bundled core, run from the extracted image with a clean environment
TAPE="$(mktemp -d)"
env -i PATH=/usr/bin:/bin "$EXTRACTED/usr/bin/mkltfs" -e file -d "$TAPE" -s APP001 -n check -f > "$BUILD/mkltfs-check.txt" 2>&1 \
  || { cat "$BUILD/mkltfs-check.txt"; echo "the bundled mkltfs does not work" >&2; exit 1; }
rm -rf "$TAPE"
# the app finds the bundled core
"$EXTRACTED/AppRun" cli tools > "$BUILD/tools-check.txt" 2>&1 || true
cat "$BUILD/tools-check.txt" | head -n 6
grep -q "$EXTRACTED/usr/bin/ltfs" "$BUILD/tools-check.txt" \
  || { echo "ltfs-gui-cli does not find the bundled LTFS core" >&2; exit 1; }
"$EXTRACTED/AppRun" --self-test > "$BUILD/self-test.txt" 2>&1 || true
grep "^TLS: OpenSSL" "$BUILD/self-test.txt" || { cat "$BUILD/self-test.txt"; echo "no TLS library for the update check" >&2; exit 1; }
grep "^CA certificates:" "$BUILD/self-test.txt"
"$BUILD/$NAME" --appimage-version > /dev/null 2>&1 || true

mkdir -p "$DIST"
cp "$BUILD/$NAME" "$DIST/"
echo "== $DIST/$NAME"
