#!/bin/sh
# The Windows check, on Linux: what the windows-latest CI job did before
# GitHub Actions was switched off. Builds with the mingw cross-compiler, runs
# the tests and the window smoke test under wine, builds the release program,
# packages the zip with the DLLs it needs (SDL2.dll, the SDL3.dll it loads,
# libwinpthread-1.dll) and starts the program from the unpacked zip with
# nothing else to find DLLs in, as a player's machine would.
#
# Usage: tools/check_windows.sh [--content DIR] [--quick]
#   (or make check-windows, make check-windows CONTENT=../veredas-content)
#   --content DIR  build with the content pack, as the playtest kit is built:
#                  the zip gets engine-commit.txt, and the kit's launcher
#                  (DIR/playtest/launch/Play Veredas.bat) is started too
#   --quick        skip make test and make test-window: build, package, start
# The zip lands in build/windows/; the objects in build/windows-test and
# build/windows-release (-content with the pack), apart from Linux's. The tools are set up on first use by
# tools/windows_toolchain.sh in ~/.local/opt/veredas-windows (no root needed).
# Exits non-zero if any step failed; every step that can still run does.
# Gentle on a shared machine: nice 15, make -j4, waits while the load is over 10.
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT" || exit 1
CONTENT=
QUICK=0
while [ $# -gt 0 ]; do
    case $1 in
    --content) CONTENT=$(cd "$2" && pwd) || exit 2; shift 2 ;;
    --quick) QUICK=1; shift ;;
    *) echo "usage: tools/check_windows.sh [--content DIR] [--quick]" >&2; exit 2 ;;
    esac
done

TOOLS=${VEREDAS_WINDOWS_TOOLS:-$HOME/.local/opt/veredas-windows}
sh tools/windows_toolchain.sh "$TOOLS" || exit 1
. "$TOOLS/env.sh"

MAKE="nice -n 15 make -j4 PLATFORM=windows"
SUFFIX=
RELEASE=build/windows-release
if [ -n "$CONTENT" ]; then
    MAKE="$MAKE CONTENT=$CONTENT"
    SUFFIX=-content
    RELEASE=build/windows-release-content
fi
WORK=build/windows
mkdir -p "$WORK"
LOG=$WORK/check$SUFFIX.log
: >"$LOG"
RESULTS=
failed=0

wait_for_load() {
    while [ "$(cut -d' ' -f1 /proc/loadavg | cut -d. -f1)" -ge 10 ]; do
        echo "check_windows: load $(cut -d' ' -f1 /proc/loadavg), waiting" >&2
        sleep 30
    done
}

# step NAME COMMAND...: runs it with its output in the log, times it, notes
# the outcome. The last 30 lines are shown when it fails.
step() {
    name=$1; shift
    wait_for_load
    echo "== $name" | tee -a "$LOG"
    start=$(date +%s)
    if "$@" >>"$LOG" 2>&1; then outcome=passed; else outcome=FAILED; failed=1; fi
    secs=$(( $(date +%s) - start ))
    RESULTS="$RESULTS$(printf '%-34s %-7s %4d s' "$name" "$outcome" "$secs")
"
    echo "   $outcome in $secs s" | tee -a "$LOG"
    [ $outcome = passed ] || { tail -30 "$LOG"; return 1; }
}

# Wine's folder is made on first use, which prints its own lines; done here
# once so they do not land in a test's output.
step "wine ready" sh -c 'wine cmd /c exit 0 && wineserver -w'

if [ $QUICK = 0 ]; then
    step "make test" $MAKE test
    step "make test-window" $MAKE test-window
fi
step "make window MODE=release" $MAKE window MODE=release || release_failed=1

# The DLLs a program or DLL imports, by name, one per line.
imports() {
    x86_64-w64-mingw32-objdump -p "$1" | sed -n 's/^[[:space:]]*DLL Name: //p' | tr -d '\r'
}

# Finds DLL $1 in the toolchain's folders (any case), as ldd found them in
# /mingw64/bin. Prints its path, or nothing for a DLL Windows itself has.
find_dll() {
    echo "$VEREDAS_WINDOWS_DLLS" | tr ':' '\n' | while read -r dir; do
        found=$(find "$dir" -maxdepth 1 -iname "$1" | head -1)
        [ -n "$found" ] && { echo "$found"; break; }
    done
}

# Copies into the package every DLL $1 needs from the toolchain, and theirs.
copy_needs() {
    for dll in $(imports "$1"); do
        [ -e "$PKG/$dll" ] && continue
        path=$(find_dll "$dll")
        [ -n "$path" ] || continue
        cp "$path" "$PKG/$dll"
        copy_needs "$PKG/$dll"
    done
}

package() {
    rm -rf "$WORK/veredas-window" "$ZIP"
    PKG=$WORK/veredas-window
    mkdir -p "$PKG"
    cp "$RELEASE/veredas-window.exe" "$PKG/"
    copy_needs "$PKG/veredas-window.exe"
    # sdl2-compat's SDL2.dll loads SDL3.dll when the program starts, so no
    # import names it: copied by name, as the CI did.
    path=$(find_dll SDL3.dll)
    [ -n "$path" ] && cp "$path" "$PKG/SDL3.dll" && copy_needs "$PKG/SDL3.dll"
    test -f "$PKG/SDL2.dll" && test -f "$PKG/SDL3.dll" || { echo "SDL2.dll or SDL3.dll missing"; return 1; }
    if [ -n "$CONTENT" ]; then
        git rev-parse HEAD >"$PKG/engine-commit.txt"
        git diff --quiet HEAD || echo "note: the engine has uncommitted changes"
    fi
    # Every DLL anything in the zip imports is in the zip or is one of Windows'
    # own (wine's list of them): a DLL from the toolchain left out fails here,
    # whatever wine's search would have found.
    sysdir="$TOOLS/root/usr/lib/x86_64-linux-gnu/wine/x86_64-windows"
    missing=0
    for f in "$PKG"/*.exe "$PKG"/*.dll; do
        for dll in $(imports "$f"); do
            [ -n "$(find "$PKG" -maxdepth 1 -iname "$dll")" ] && continue
            [ -n "$(find "$sysdir" -maxdepth 1 -iname "$dll")" ] && [ -z "$(find_dll "$dll")" ] && continue
            echo "$(basename "$f") needs $dll, which is not in the zip"; missing=1
        done
    done
    ls -l "$PKG"
    [ $missing = 0 ] || return 1
    (cd "$WORK" && python3 -m zipfile -c "$(basename "$ZIP")" veredas-window)
    ls -l "$ZIP"
}

# The program from the unpacked zip, with wine's PATH holding only Windows'
# own folders: a DLL missing from the zip stops it here.
start_unpacked() {
    rm -rf "$WORK/unpacked"
    python3 -m zipfile -e "$ZIP" "$WORK/unpacked" || return 1
    cd "$WORK/unpacked/veredas-window" || return 1
    if [ -n "$CONTENT" ]; then
        env -u WINEPATH SDL_VIDEODRIVER=dummy wine ./veredas-window.exe \
            --seed 3 --size 64x32 --frames 50 --keys mw1 --playlog play.txt || { cd "$ROOT"; return 1; }
        cat play.txt
        grep -q '^verb weather 1 ' play.txt || { echo "no weather verb in the playlog"; cd "$ROOT"; return 1; }
    else
        env -u WINEPATH SDL_VIDEODRIVER=dummy wine ./veredas-window.exe \
            --seed 3 --size 64x32 --frames 50 --checksum | tee out.txt || { cd "$ROOT"; return 1; }
        grep -q '^checksum ' out.txt || { echo "no checksum printed"; cd "$ROOT"; return 1; }
    fi
    cd "$ROOT"
}

# The kit's launcher, through wine's cmd as a tester's double-click runs it:
# the playlog must land beside the program, named by the date (wine has no
# PowerShell, so the name falls back to the .bat's %RANDOM% stamp there).
start_launcher() {
    dir="$WORK/unpacked/veredas-window"
    cp "$CONTENT/playtest/launch/Play Veredas.bat" "$dir/"
    rm -f "$dir"/playlog-*.txt
    (cd "$dir" && env -u WINEPATH SDL_VIDEODRIVER=dummy wine cmd /c "Play Veredas.bat" \
        --seed 3 --size 64x32 --frames 50 --keys mw1)
    # start returns at once; the file appears when the program leaves.
    i=0
    while [ $i -lt 60 ] && ! ls "$dir"/playlog-*.txt >/dev/null 2>&1; do sleep 1; i=$((i + 1)); done
    wineserver -w
    log=$(ls "$dir"/playlog-*.txt 2>/dev/null | head -1)
    [ -n "$log" ] || { echo "no playlog after 60 s"; return 1; }
    echo "$log"
    grep -q '^verb weather 1 ' "$log" || { echo "the weather verb is missing"; return 1; }
    rm -f "$log" "$dir/Play Veredas.bat"
}

ZIP=$WORK/veredas-window-windows$SUFFIX.zip
if [ -z "${release_failed:-}" ]; then
    step "package the zip" package &&
        step "start it from the zip alone" start_unpacked &&
        if [ -n "$CONTENT" ] && [ -f "$CONTENT/playtest/launch/Play Veredas.bat" ]; then
            step "start it with the kit's launcher" start_launcher
        fi
fi

echo
echo "check_windows${CONTENT:+ (content: $CONTENT)}, engine $(git rev-parse --short HEAD):"
printf '%s' "$RESULTS"
[ $failed = 0 ] && echo "all passed; zip: $ZIP" || echo "FAILED; full log: $LOG"
exit $failed
