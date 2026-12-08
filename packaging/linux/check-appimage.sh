#!/bin/sh
# Runs an LTFS Manager AppImage on this system and fails when anything it
# needs is missing. Meant for a bare installation (a container image without
# X11, fonts, FUSE, OpenSSL or CA certificates): what works there works on
# every system with the same or a newer glibc.
#
# usage: packaging/linux/check-appimage.sh <file.AppImage> [--without-system-openssl]
#   --without-system-openssl   moves the system's libssl away for the test, to
#                              prove the bundled copy takes over. Changes the
#                              system: only for a throwaway container, as root.
# env:   LTFS_GUI_CHECK_OUT    folder for the reports and screenshots (default: a temporary one)
#
# With xvfb-run installed, the window is also opened on a real X server
# (the bundled X11 libraries are used either way).
# Uses only a POSIX shell, coreutils, grep, sed and ldd: some bare images
# have no find or awk.

set -eu
[ $# -ge 1 ] || { echo "usage: $0 <file.AppImage> [--without-system-openssl]" >&2; exit 2; }
APPIMAGE="$(readlink -f "$1")"
HIDE_OPENSSL="${2:-}"
OUT="${LTFS_GUI_CHECK_OUT:-$(mktemp -d)}"
mkdir -p "$OUT"
OUT="$(readlink -f "$OUT")"
WORK="$(mktemp -d)"
cd "$WORK"

. /etc/os-release 2>/dev/null || true
echo "== ${PRETTY_NAME:-this system} ($(uname -m))"

cp "$APPIMAGE" app.AppImage
chmod +x app.AppImage
# no FUSE needed for this: the AppImage unpacks itself
./app.AppImage --appimage-extract > /dev/null
R="$WORK/squashfs-root"

# every regular file below a folder (no find on some bare systems)
walk() {
  for entry in "$1"/*; do
    if [ -L "$entry" ]; then
      continue
    elif [ -d "$entry" ]; then
      walk "$entry"
    elif [ -f "$entry" ]; then
      echo "$entry"
    fi
  done
}

echo "== Libraries"
: > "$OUT/missing-libraries.txt"
: > "$OUT/checked-files.txt"
walk "$R/usr" | while read -r f; do
  if head -c 4 "$f" | grep -q ELF; then
    echo "${f#"$R"/}" >> "$OUT/checked-files.txt"
    ldd "$f" 2>/dev/null | grep "not found" | sed "s|^|${f#"$R"/}:|" >> "$OUT/missing-libraries.txt" || true
  fi
done
checked="$(grep -c . "$OUT/checked-files.txt" || true)"
[ "$checked" -gt 50 ] || { echo "FAIL: only $checked programs and libraries were looked at" >&2; exit 1; }
if [ -s "$OUT/missing-libraries.txt" ]; then
  cat "$OUT/missing-libraries.txt"
  echo "FAIL: libraries are missing on this system" >&2
  exit 1
fi
echo "$checked programs, libraries and plugins: every library they load was found"

echo "== Command line and LTFS core"
"$R/AppRun" cli tools > "$OUT/tools.txt" 2>&1 || true
head -n 6 "$OUT/tools.txt"
grep -q "$R/usr/bin/ltfs" "$OUT/tools.txt" || { echo "FAIL: the bundled LTFS core was not found" >&2; exit 1; }
TAPE="$(mktemp -d)"
"$R/usr/bin/mkltfs" -e file -d "$TAPE" -s CHK001 -n check -f > "$OUT/mkltfs.txt" 2>&1 \
  || { cat "$OUT/mkltfs.txt"; echo "FAIL: mkltfs" >&2; exit 1; }
rc=0
"$R/usr/bin/ltfsck" -e file "$TAPE" > "$OUT/ltfsck.txt" 2>&1 || rc=$?
[ "$rc" -le 1 ] || { cat "$OUT/ltfsck.txt"; echo "FAIL: ltfsck (exit $rc)" >&2; exit 1; }
rm -rf "$TAPE"
echo "mkltfs and ltfsck work on a file tape"

echo "== TLS (update check)"
HIDDEN="$WORK/hidden-openssl"
if [ "$HIDE_OPENSSL" = "--without-system-openssl" ]; then
  mkdir -p "$HIDDEN"
  n=0
  for d in /lib64 /usr/lib64 /lib /usr/lib /usr/local/lib /lib/*-linux-gnu* /usr/lib/*-linux-gnu*; do
    for f in "$d"/libssl.so*; do
      if [ -e "$f" ] || [ -L "$f" ]; then
        n=$((n + 1))
        mkdir -p "$HIDDEN/$n"
        mv "$f" "$HIDDEN/$n/"
        echo "$f" > "$HIDDEN/$n.from"
        echo "moved away: $f"
      fi
    done
  done
  [ "$n" -gt 0 ] || echo "this system has no OpenSSL to move away"
fi
"$R/AppRun" --self-test > "$OUT/self-test.txt" 2>&1 || true
"$R/AppRun" cli update check > "$OUT/update-check.txt" 2>&1 || true
if [ "$HIDE_OPENSSL" = "--without-system-openssl" ]; then
  for from in "$HIDDEN"/*.from; do
    [ -e "$from" ] || continue
    f="$(cat "$from")"
    mv "${from%.from}/$(basename "$f")" "$f"
  done
fi
grep -E "^(TLS|CA certificates):" "$OUT/self-test.txt" || true
grep -q "^TLS: OpenSSL" "$OUT/self-test.txt" || { cat "$OUT/self-test.txt"; echo "FAIL: no TLS library" >&2; exit 1; }
if grep -q "^CA certificates: none" "$OUT/self-test.txt"; then
  echo "FAIL: no CA certificates" >&2
  exit 1
fi
# The check itself needs the network and GitHub: only a TLS failure counts.
head -n 2 "$OUT/update-check.txt"
if grep -qiE "ssl|tls|certificate" "$OUT/update-check.txt"; then
  echo "FAIL: the update check could not make a TLS connection" >&2
  exit 1
fi

echo "== Window (offscreen)"
QT_QPA_PLATFORM=offscreen "$R/AppRun" --gui-test --out "$OUT/gui-test-offscreen.txt" > /dev/null 2> "$OUT/gui-test-offscreen.err" \
  || { cat "$OUT/gui-test-offscreen.txt" "$OUT/gui-test-offscreen.err" 2>/dev/null; echo "FAIL: the window test (offscreen)" >&2; exit 1; }
grep -i "text is drawn" "$OUT/gui-test-offscreen.txt" || true
tail -n 2 "$OUT/gui-test-offscreen.txt"
QT_QPA_PLATFORM=offscreen "$R/AppRun" --screenshots "$OUT/screenshots-offscreen" > /dev/null 2>&1 || true

if command -v xvfb-run > /dev/null 2>&1; then
  echo "== Window (X server: Xvfb)"
  xvfb-run -a "$R/AppRun" --gui-test --out "$OUT/gui-test-x11.txt" > /dev/null 2> "$OUT/gui-test-x11.err" \
    || { cat "$OUT/gui-test-x11.txt" "$OUT/gui-test-x11.err" 2>/dev/null; echo "FAIL: the window test (X server)" >&2; exit 1; }
  grep -i "text is drawn" "$OUT/gui-test-x11.txt" || true
  tail -n 2 "$OUT/gui-test-x11.txt"
  xvfb-run -a "$R/AppRun" --screenshots "$OUT/screenshots-x11" > /dev/null 2>&1 || true
fi

echo "== OK: reports in $OUT"
