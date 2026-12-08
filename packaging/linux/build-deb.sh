#!/usr/bin/env bash
# LTFS Manager as a .deb for the Debian or Ubuntu release it is built on:
#   /usr/bin/ltfs-gui, /usr/bin/ltfs-gui-cli      the app and command line
#   /usr/lib/ltfs-gui/{bin,lib,etc}               this repository's LTFS core
#   /usr/lib/udev/rules.d, /usr/lib/modules-load.d  tape group access, sg at boot
# Qt, ICU and libxml2 come from the distribution (dependencies found by
# dpkg-shlibdeps), so the package belongs to that release: build one per
# release in its own container.
#
# usage: packaging/linux/build-deb.sh [build-dir]
# env:   LTFS_GUI_DIST    where the .deb goes (default: dist/)
#        JOBS             parallel build jobs
# needs: packaging/linux/install-build-deps.sh --core, plus dpkg-dev,
#        patchelf and file.

set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
VERSION="$(head -n 1 "$ROOT/gui/VERSION" | tr -d '[:space:]')"
BUILD="${1:-$ROOT/build/deb}"
DIST="${LTFS_GUI_DIST:-$ROOT/dist}"
JOBS="${JOBS:-$(nproc)}"
OS_ID="$(. /etc/os-release && echo "$ID")"; OS_VERSION="$(. /etc/os-release && echo "$VERSION_ID")"; OS_NAME="$(. /etc/os-release && echo "$PRETTY_NAME")"
ARCH="$(dpkg --print-architecture)"
NAME="ltfs-gui-${VERSION}-${OS_ID}-${OS_VERSION}-${ARCH}.deb"
PKG="$BUILD/pkg"

echo "== Building LTFS Manager $VERSION for $OS_NAME ($ARCH)"
cmake -S "$ROOT/gui" -B "$BUILD/gui" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr -DLTFS_GUI_INSTALL_SYSTEM_FILES=ON >/dev/null
cmake --build "$BUILD/gui" -j"$JOBS"

echo "== Tests"
QT_QPA_PLATFORM=offscreen ctest --test-dir "$BUILD/gui" --output-on-failure > "$BUILD/ctest.log" \
  || { cat "$BUILD/ctest.log"; exit 1; }
tail -n 3 "$BUILD/ctest.log"

rm -rf "$PKG"
DESTDIR="$PKG" cmake --install "$BUILD/gui" >/dev/null

echo "== LTFS core"
JOBS="$JOBS" "$ROOT/packaging/unix/build-core.sh" "$BUILD/core" "$BUILD/core/stage"
mkdir -p "$PKG/usr/lib/ltfs-gui"
cp -a "$BUILD/core/stage/." "$PKG/usr/lib/ltfs-gui/"
strip --strip-unneeded "$PKG"/usr/bin/ltfs-gui* "$PKG"/usr/lib/ltfs-gui/bin/* \
  "$PKG"/usr/lib/ltfs-gui/lib/libltfs.so.*.* "$PKG"/usr/lib/ltfs-gui/lib/ltfs/*.so

echo "== Package"
mkdir -p "$PKG/usr/share/doc/ltfs-gui"
cp "$ROOT/LICENSE" "$PKG/usr/share/doc/ltfs-gui/copyright"
# dpkg-shlibdeps wants a source package around it
mkdir -p "$PKG/DEBIAN"   # dpkg-shlibdeps resolves $ORIGIN from it
SHLIB="$BUILD/shlibdeps"
rm -rf "$SHLIB" && mkdir -p "$SHLIB/debian"
printf 'Source: ltfs-gui\n\nPackage: ltfs-gui\nArchitecture: any\n' > "$SHLIB/debian/control"
mapfile -t elves < <(find "$PKG" -type f -exec sh -c 'file -b "$1" | grep -q "^ELF"' _ {} \; -print)
# libltfs and the plugins are this package's own: no shlibs information for them
( cd "$SHLIB" && dpkg-shlibdeps -O --ignore-missing-info -l"$PKG/usr/lib/ltfs-gui/lib" "${elves[@]}" ) > "$BUILD/shlibdeps.txt"
DEPENDS="$(sed -n 's/^shlibs:Depends=//p' "$BUILD/shlibdeps.txt")"
[[ -n "$DEPENDS" ]] || { echo "dpkg-shlibdeps found no dependencies" >&2; exit 1; }
SIZE="$(du -sk "$PKG" | cut -f1)"
cat > "$PKG/DEBIAN/control" <<EOF
Package: ltfs-gui
Version: ${VERSION}
Architecture: ${ARCH}
Maintainer: harrypm <https://github.com/harrypm/ltfs-gui>
Installed-Size: ${SIZE}
Depends: ${DEPENDS}, fuse3 | fuse
Recommends: ca-certificates
Section: admin
Priority: optional
Homepage: https://github.com/harrypm/ltfs-gui
Description: LTO tape drives and LTFS tapes: mount, copy, format, diagnose
 LTFS Manager mounts LTFS tapes as a folder, copies files on and off them
 with verification, formats and checks tapes, and talks to the drive for
 status, cartridge memory (MAM), encryption and diagnostics. It carries its
 own LTFS core (ltfs, mkltfs, ltfsck) in /usr/lib/ltfs-gui.
EOF
cat > "$PKG/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if [ "$1" = configure ]; then
  udevadm control --reload-rules 2>/dev/null || true
  modprobe sg 2>/dev/null || true
  udevadm trigger --subsystem-match=scsi_generic --subsystem-match=scsi_tape 2>/dev/null || true
fi
exit 0
EOF
chmod 0755 "$PKG/DEBIAN/postinst"
mkdir -p "$DIST"
dpkg-deb --root-owner-group --build "$PKG" "$DIST/$NAME" >/dev/null
dpkg-deb --info "$DIST/$NAME" | sed -n '/Package:/,/Recommends:/p'
echo "== $DIST/$NAME"
