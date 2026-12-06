#!/usr/bin/env bash
# Build the Windows packages of LTFS Manager in an MSYS2 UCRT64 shell:
#   dist/ltfs-gui-<version>-windows-x64-portable.zip   (unzip and run)
#   dist/ltfs-gui-<version>-windows-x64-setup.exe      (NSIS installer)
# Both hold the same self-contained folder: the app, Qt (windeployqt6) and
# every UCRT64 DLL it loads (found with ldd), so nothing from MSYS2 is
# needed at run time.
#
# usage: packaging/windows/build-windows.sh [build-dir]
# env:   LTFS_WINDOWS_CORE=<dir with ltfs.exe, mkltfs.exe, ltfsck.exe + DLLs>
#        (the Windows LTFS core, once it exists; copied to ltfs\bin)

set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
VERSION="$(head -n 1 "$ROOT/gui/VERSION" | tr -d '[:space:]')"
BUILD="${1:-$ROOT/build/windows}"
NAME="ltfs-gui-${VERSION}-windows-x64"
DIST="$ROOT/dist"
STAGE="$DIST/$NAME"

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
cp "$BUILD/ltfs-gui.exe" "$BUILD/ltfs-gui-cli.exe" "$STAGE/"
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

if [[ -n "${LTFS_WINDOWS_CORE:-}" ]]; then
  echo "== Bundling the Windows LTFS core from $LTFS_WINDOWS_CORE"
  mkdir -p "$STAGE/ltfs/bin"
  cp -a "$LTFS_WINDOWS_CORE/." "$STAGE/ltfs/bin/"
else
  echo "== No LTFS_WINDOWS_CORE: drive tools only (mount/format need the Windows core)"
fi

cp "$ROOT/LICENSE" "$STAGE/LICENSE.txt"
cp "$ROOT/NOTICES" "$STAGE/NOTICES.txt"
cp "$ROOT/README_LTFS_GUI.md" "$STAGE/README.md"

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
  -DOUTFILE="$(cygpath -w "$DIST/$NAME-setup.exe")" "$(cygpath -w "$ROOT/packaging/windows/installer.nsi")"

ls -la "$DIST/$NAME-portable.zip" "$DIST/$NAME-setup.exe"
