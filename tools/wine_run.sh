#!/usr/bin/env bash
# Starts a cross-built Windows program under wine the way the tests expect it
# to behave in MSYS2's shell on Windows, where the CI ran them:
#
# - Text the program writes ends its lines in \r\n on Windows. MSYS2's grep and
#   $(...) look past the \r; Linux's do not. So \r is taken out of what it
#   prints and of the text files it writes (--playlog, --frame-log). Saves and
#   pictures are written as bytes ("wb") and are left alone.
# - Wine sets APPDATA to its own folder whatever the caller says. The tests set
#   APPDATA to a folder of their own to find the saves there, so wine's
#   AppData\Roaming is made a link to that folder for the run (or to a folder of
#   the prefix's own when APPDATA is not set). One run at a time.
#
# Usage: tools/wine_run.sh program.exe [args...]   (after . <tools>/env.sh)
# Exits with the program's own exit code.
set -o pipefail

if [ -n "${WINEPREFIX:-}" ]; then
    roaming="$WINEPREFIX/drive_c/users/$(id -un)/AppData/Roaming"
    own="$WINEPREFIX/veredas-roaming"
    if [ -d "$roaming" ] && [ ! -L "$roaming" ]; then
        [ -e "$own" ] || mv "$roaming" "$own"
        rm -rf "$roaming"
    fi
    mkdir -p "$own"
    target=${APPDATA:-$own}
    mkdir -p "$target" "$(dirname "$roaming")"
    ln -sfn "$(cd "$target" && pwd)" "$roaming"
fi

wine "$@" | tr -d '\r'
status=$?

prev=
for arg in "$@"; do
    case $prev in
    --playlog | --frame-log) [ -f "$arg" ] && sed -i 's/\r$//' "$arg" ;;
    esac
    prev=$arg
done
exit $status
