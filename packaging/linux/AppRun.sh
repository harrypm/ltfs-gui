#!/bin/sh
# Start script of the LTFS Manager AppImage (it becomes the AppImage's AppRun).
#   ltfs-gui-<version>-linux-<arch>.AppImage [options]         the app
#   ltfs-gui-<version>-linux-<arch>.AppImage cli <command>...  the command line (ltfs-gui-cli)
#   a link named ltfs-gui-cli that points at the AppImage      the command line, too
# It changes nothing in the environment: what the app starts (the file
# manager, the LTFS programs) sees the system as it is.
HERE="$(dirname "$(readlink -f "$0")")"
case "$(basename "${ARGV0:-$0}")" in
  ltfs-gui-cli*) exec "$HERE/usr/bin/ltfs-gui-cli" "$@" ;;
esac
if [ "${1:-}" = "cli" ]; then
  shift
  exec "$HERE/usr/bin/ltfs-gui-cli" "$@"
fi
exec "$HERE/usr/bin/ltfs-gui" "$@"
