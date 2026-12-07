#!/usr/bin/env bash
# Installs what is needed to build LTFS Manager on a Linux distribution, with
# the distribution's own packages (run as root, or with sudo).
#
#   packaging/linux/install-build-deps.sh          GUI, CLI and tests (Qt 6.4 or newer)
#   packaging/linux/install-build-deps.sh --core   also the LTFS core (autotools, FUSE 2, ICU, libxml2)
#   packaging/linux/install-build-deps.sh --run    also what a build needs at run time to mount
#                                                  (the FUSE 2 mount helper)
#
# Known families: Debian/Ubuntu, Fedora/RHEL, openSUSE, Arch. docs/PLATFORMS.md
# has the package names for doing it by hand on anything else.
set -euo pipefail

CORE=0
RUN=0
for arg in "$@"; do
  case "$arg" in
    --core) CORE=1 ;;
    --run) RUN=1 ;;
    -h|--help) sed -n '2,11p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "unknown option $arg (see --help)" >&2; exit 2 ;;
  esac
done

if [[ ! -r /etc/os-release ]]; then
  echo "/etc/os-release is missing: cannot tell which distribution this is." >&2
  exit 1
fi
# shellcheck disable=SC1091
. /etc/os-release
FAMILY=" ${ID:-} ${ID_LIKE:-} "

SUDO=""
if [[ $EUID -ne 0 ]]; then
  SUDO="sudo"
fi

case "$FAMILY" in
  *" debian "*|*" ubuntu "*)
    export DEBIAN_FRONTEND=noninteractive
    PKGS="build-essential cmake ninja-build qt6-base-dev qt6-base-dev-tools libgl-dev ca-certificates"
    # genrb and icu-config come with icu-devtools
    [[ $CORE = 1 ]] && PKGS+=" automake autoconf libtool pkg-config libfuse-dev libxml2-dev uuid-dev libicu-dev icu-devtools"
    # "fuse3" provides the fusermount helper next to fusermount3 on current
    # releases; older ones call the package "fuse"
    [[ $RUN = 1 ]] && PKGS+=" fuse3"
    $SUDO apt-get update -qq
    # shellcheck disable=SC2086
    $SUDO apt-get install -y -qq --no-install-recommends $PKGS
    ;;
  *" fedora "*|*" rhel "*|*" centos "*)
    PKGS="gcc-c++ cmake ninja-build qt6-qtbase-devel"
    # genrb is in "icu", not in libicu-devel; ICU's pkgdata compiles the message
    # bundles with the distribution's hardening flags, which need redhat-rpm-config
    [[ $CORE = 1 ]] && PKGS+=" make automake autoconf libtool pkgconf-pkg-config fuse-devel libxml2-devel libuuid-devel libicu-devel icu redhat-rpm-config"
    [[ $RUN = 1 ]] && PKGS+=" fuse"
    # shellcheck disable=SC2086
    $SUDO dnf -y -q install $PKGS
    ;;
  *" suse "*|*" opensuse "*)
    PKGS="gcc-c++ cmake ninja qt6-base-devel"
    [[ $CORE = 1 ]] && PKGS+=" make automake autoconf libtool pkg-config fuse-devel libxml2-devel libuuid-devel libicu-devel icu"
    [[ $RUN = 1 ]] && PKGS+=" fuse"
    # Minimal images (containers) can carry busybox-gawk, which conflicts with
    # the real gawk that Qt's development packages need; zypper then stops and
    # asks. Swap it first. Desktop installations have gawk already.
    if rpm -q busybox-gawk >/dev/null 2>&1; then
      $SUDO zypper -n -q install --force-resolution gawk
    fi
    # shellcheck disable=SC2086
    $SUDO zypper -n -q install $PKGS
    ;;
  *" arch "*)
    PKGS="base-devel cmake ninja qt6-base"
    [[ $CORE = 1 ]] && PKGS+=" fuse2 libxml2 icu util-linux-libs"
    [[ $RUN = 1 ]] && PKGS+=" fuse2"
    # shellcheck disable=SC2086
    $SUDO pacman -Syu --noconfirm --needed $PKGS
    ;;
  *)
    echo "No package list for '${PRETTY_NAME:-$ID}' here. docs/PLATFORMS.md names what is needed." >&2
    exit 1
    ;;
esac
echo "Build dependencies installed for ${PRETTY_NAME:-$ID}."
