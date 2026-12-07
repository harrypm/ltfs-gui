#!/usr/bin/env bash
# Build the Windows packages of LTFS Manager in an MSYS2 UCRT64 shell:
#   dist/ltfs-gui-<version>-windows-x64-portable.zip   (unzip and run)
#   dist/ltfs-gui-<version>-windows-x64-setup.exe      (NSIS installer)
#   dist/SHA256SUMS-windows-x64.txt                    (their checksums, for the release)
# Both hold the same self-contained folder: the app, Qt (windeployqt6) and
# every UCRT64 DLL it loads (found with ldd), so nothing from MSYS2 is
# needed at run time.
#
# The LTFS core (ltfs.exe, mkltfs.exe, ltfsck.exe, plugins, messages) is
# built from this repository by build-core.sh and goes to ltfs\bin; the
# WinFsp installer goes to redist\ (the setup runs it when WinFsp is
# missing), and the licence texts of every bundled library to licenses\.
#
# usage: packaging/windows/build-windows.sh [build-dir]
# env:   LTFS_WINDOWS_CORE=<dir>  use an already staged core instead of building it
#        WINFSP_MSI=<file>        local copy of the WinFsp installer (else downloaded)
#        WINFSP_DIR=<dir>         WinFsp install folder (for its licence text)
#        LTFS_GUI_DIST=<dir>      where the packages go (default: dist/ in the repository)

set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
VERSION="$(head -n 1 "$ROOT/gui/VERSION" | tr -d '[:space:]')"
BUILD="${1:-$ROOT/build/windows}"
NAME="ltfs-gui-${VERSION}-windows-x64"
DIST="${LTFS_GUI_DIST:-$ROOT/dist}"
STAGE="$DIST/$NAME"

# WinFsp release bundled with the installer (github.com/winfsp/winfsp)
WINFSP_VERSION="2.2.26323"
WINFSP_URL="https://github.com/winfsp/winfsp/releases/download/v2.2/winfsp-${WINFSP_VERSION}.msi"
WINFSP_SHA256="36ce01f9eedbbe6842b7fb4bedc79d7d4f71983e8aceb6877b46a07b331c7e19"
WINFSP_DIR="${WINFSP_DIR:-/c/Program Files (x86)/WinFsp}"

if [[ "${MSYSTEM:-}" != "UCRT64" ]]; then
  echo "Run this from an MSYS2 UCRT64 shell (MSYSTEM=$MSYSTEM)" >&2
  exit 1
fi

echo "== Building LTFS Manager $VERSION"
cmake -S "$ROOT/gui" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$BUILD" -j4

echo "== Tests (core units, CLI, GUI functions)"
QT_QPA_PLATFORM=offscreen ctest --test-dir "$BUILD" --output-on-failure > "$BUILD/ctest.log" \
  || { cat "$BUILD/ctest.log"; exit 1; }
tail -n 3 "$BUILD/ctest.log"

echo "== Staging $STAGE"
rm -rf "$STAGE"
mkdir -p "$STAGE"
cp "$BUILD/ltfs-gui.exe" "$BUILD/ltfs-gui-cli.exe" "$BUILD/ltfs-gui-agent.exe" "$STAGE/"
windeployqt6 --release --no-translations --no-system-d3d-compiler --no-opengl-sw \
  --no-compiler-runtime --dir "$STAGE" "$STAGE/ltfs-gui.exe" >/dev/null

# Every non-system DLL the app and the Qt plugins load, from /ucrt64/bin.
copy_deps() {
  ldd "$1" | awk '/\/ucrt64\/bin\//{print $3}' | while read -r dll; do
    [[ -f "$STAGE/$(basename "$dll")" ]] || cp "$dll" "$STAGE/"
  done
}
for pass in 1 2 3; do
  while IFS= read -r -d '' f; do copy_deps "$f"; done < <(find "$STAGE" -name '*.exe' -print0 -o -name '*.dll' -print0)
done

if [[ -z "${LTFS_WINDOWS_CORE:-}" ]]; then
  echo "== Building the Windows LTFS core"
  CORE_BUILD="$(dirname "$BUILD")/windows-core"
  "$ROOT/packaging/windows/build-core.sh" "$CORE_BUILD" "$CORE_BUILD/stage"
  LTFS_WINDOWS_CORE="$CORE_BUILD/stage"
fi
echo "== Bundling the Windows LTFS core from $LTFS_WINDOWS_CORE"
mkdir -p "$STAGE/ltfs/bin"
cp -a "$LTFS_WINDOWS_CORE/." "$STAGE/ltfs/bin/"

echo "== WinFsp $WINFSP_VERSION installer"
if [[ -z "${WINFSP_MSI:-}" ]]; then
  WINFSP_MSI="$BUILD/winfsp-${WINFSP_VERSION}.msi"
  [[ -f "$WINFSP_MSI" ]] || curl -fsSL --retry 3 -o "$WINFSP_MSI" "$WINFSP_URL"
fi
echo "$WINFSP_SHA256  $WINFSP_MSI" | sha256sum -c --quiet - \
  || { echo "WinFsp installer does not match the pinned SHA-256" >&2; exit 1; }
mkdir -p "$STAGE/redist"
cp "$WINFSP_MSI" "$STAGE/redist/winfsp-${WINFSP_VERSION}.msi"

cp "$ROOT/LICENSE" "$STAGE/LICENSE.txt"
cp "$ROOT/NOTICES" "$STAGE/NOTICES.txt"
# the documents under their repository names and folders, so their links to each other work
cp "$ROOT/README_LTFS_GUI.md" "$ROOT/QUICKSTART.md" "$STAGE/"
mkdir -p "$STAGE/docs"
cp "$ROOT/docs/INSTALL.md" "$ROOT/docs/PLATFORMS.md" "$STAGE/docs/"

echo "== Licences of the bundled libraries"
# Each DLL's MSYS2 package (Qt plugins sit in subfolders, as under
# /ucrt64/share/qt6/plugins), then every licence file that package installs.
( cd "$STAGE" && find . -name '*.dll' ! -path './ltfs/bin/plugins/*' ! -name 'libltfs-0.dll' ) | while read -r rel; do
  rel="${rel#./}"
  base="$(basename "$rel")"
  for candidate in "/ucrt64/bin/$base" "/ucrt64/share/qt6/plugins/$rel"; do
    if [[ -f "$candidate" ]]; then
      pacman -Qqo "$candidate" 2>/dev/null && break
    fi
  done
done | sort -u > "$BUILD/bundled-packages.txt"
while read -r pkg; do
  short="${pkg#mingw-w64-ucrt-x86_64-}"
  files="$(pacman -Ql "$pkg" | awk '{print $2}' | grep -v '/$' \
           | grep -iE '/share/licenses/.+|/(licen[cs]e|copying|notice|copyright)[^/]*$' || true)"
  if [[ -z "$files" ]]; then
    echo "  no licence file in $pkg" >&2
    continue
  fi
  mkdir -p "$STAGE/licenses/$short"
  while read -r f; do
    cp "$f" "$STAGE/licenses/$short/"
  done <<< "$files"
done < "$BUILD/bundled-packages.txt"
mkdir -p "$STAGE/licenses/winfsp"
cp "$WINFSP_DIR/License.txt" "$STAGE/licenses/winfsp/License.txt"
echo "licences for $(wc -l < "$BUILD/bundled-packages.txt") packages + WinFsp"

echo "== Self-test with a clean PATH"
# The console CLI runs the same report; a missing DLL would make Windows
# show a modal error, so it gets a time limit (absolute paths: with this
# PATH, plain "timeout" would be Windows' timeout.exe).
CLEAN_PATH="/c/Windows/System32:/c/Windows"
/usr/bin/timeout 120 /usr/bin/env PATH="$CLEAN_PATH" "$STAGE/ltfs-gui-cli.exe" self-test > "$BUILD/package-self-test.txt" \
  || { echo "CLI self-test failed or hung (missing DLL?)" >&2; exit 1; }
/usr/bin/timeout 120 /usr/bin/env PATH="$CLEAN_PATH" "$STAGE/ltfs-gui.exe" --self-test --out "$BUILD/package-gui-self-test.txt" >/dev/null \
  || { echo "GUI self-test failed or hung (missing DLL?)" >&2; exit 1; }
cat "$BUILD/package-self-test.txt"

echo "== Portable zip"
rm -f "$DIST/$NAME-portable.zip"
( cd "$DIST" && zip -qr "$NAME-portable.zip" "$NAME" )

echo "== Installer"
makensis -V2 -DVERSION="$VERSION" -DSTAGE="$(cygpath -w "$STAGE")" \
  -DWINFSP_MSI="winfsp-${WINFSP_VERSION}.msi" \
  -DICON="$(cygpath -w "$ROOT/gui/resources/ltfs-gui.ico")" \
  -DOUTFILE="$(cygpath -w "$DIST/$NAME-setup.exe")" "$(cygpath -w "$ROOT/packaging/windows/installer.nsi")"

# LTFS Manager's updater verifies a download against GitHub's own digest of
# the file; this list is for people, and for mirrors that have no digests.
( cd "$DIST" && sha256sum "$NAME-portable.zip" "$NAME-setup.exe" > SHA256SUMS-windows-x64.txt )
cat "$DIST/SHA256SUMS-windows-x64.txt"
ls -la "$DIST/$NAME-portable.zip" "$DIST/$NAME-setup.exe"
