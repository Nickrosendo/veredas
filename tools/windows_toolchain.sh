#!/bin/sh
# Sets up, without root, the tools to build and run the Windows program on a
# Debian or Ubuntu machine: Debian's mingw-w64 cross-compiler (gcc 12, posix
# threads) and wine64, unpacked from their .deb files rather than installed, and
# SDL's own Windows files from libsdl.org's GitHub releases: SDL2's mingw
# development files to compile and link against, and sdl2-compat's SDL2.dll with
# the SDL3.dll it loads, the pair MSYS2 ships since 2026-12 and so the pair the
# Windows zip has carried since e56d514.
#
# Usage: tools/windows_toolchain.sh [folder]   (default ~/.local/opt/veredas-windows)
# Then:  . <folder>/env.sh   puts the tools on the PATH for make PLATFORM=windows.
# Runs again safely: what is already there is kept. Delete the folder to start over.
set -eu

DIR=${1:-${VEREDAS_WINDOWS_TOOLS:-$HOME/.local/opt/veredas-windows}}
ROOT=$DIR/root
SDL2_VERSION=2.32.10
COMPAT_VERSION=2.32.76
SDL2=$DIR/sdl/SDL2-$SDL2_VERSION/x86_64-w64-mingw32
COMPAT=$DIR/sdl/sdl2-compat-$COMPAT_VERSION

mkdir -p "$DIR/debs" "$DIR/dl" "$DIR/bin" "$DIR/sdl"

# 1. The compiler and wine, from Debian's own archive: apt-get download needs no
# root, and dpkg -x unpacks a package into any folder.
if [ ! -x "$ROOT/usr/lib/wine/wine64" ] || [ ! -x "$ROOT/usr/bin/x86_64-w64-mingw32-gcc-posix" ]; then
    command -v apt-get >/dev/null || { echo "windows_toolchain: needs apt-get (Debian or Ubuntu)" >&2; exit 1; }
    (cd "$DIR/debs" && apt-get download \
        gcc-mingw-w64-x86-64-posix gcc-mingw-w64-x86-64-posix-runtime gcc-mingw-w64-base \
        binutils-mingw-w64-x86-64 mingw-w64-x86-64-dev mingw-w64-common \
        wine64 libwine wine libz-mingw-w64)
    for deb in "$DIR"/debs/*.deb; do dpkg -x "$deb" "$ROOT"; done
    # Debian's wineserver is a script that looks only in /usr/lib/wine.
    if [ ! -L "$ROOT/usr/lib/wine/wineserver" ]; then
        mv "$ROOT/usr/lib/wine/wineserver" "$ROOT/usr/lib/wine/wineserver.debian-script"
        ln -s wineserver64 "$ROOT/usr/lib/wine/wineserver"
    fi
fi

# 2. SDL's Windows files. gh is used when present (it is how the rest of the
# project reaches GitHub); curl otherwise.
fetch() { # repo tag file
    [ -f "$DIR/dl/$3" ] && return 0
    if command -v gh >/dev/null 2>&1; then
        gh release download "$2" -R "$1" -p "$3" -D "$DIR/dl"
    else
        curl -fL -o "$DIR/dl/$3" "https://github.com/$1/releases/download/$2/$3"
    fi
}
if [ ! -f "$SDL2/lib/libSDL2.dll.a" ]; then
    fetch libsdl-org/SDL "release-$SDL2_VERSION" "SDL2-devel-$SDL2_VERSION-mingw.tar.gz"
    tar xzf "$DIR/dl/SDL2-devel-$SDL2_VERSION-mingw.tar.gz" -C "$DIR/sdl"
fi
if [ ! -f "$COMPAT/SDL3.dll" ]; then
    fetch libsdl-org/sdl2-compat "release-$COMPAT_VERSION" "sdl2-compat-$COMPAT_VERSION-win32-x64.zip"
    mkdir -p "$COMPAT"
    unzip -oq "$DIR/dl/sdl2-compat-$COMPAT_VERSION-win32-x64.zip" -d "$COMPAT"
fi

# 3. The commands, under the names the Makefile uses.
ln -sf "$ROOT/usr/bin/x86_64-w64-mingw32-gcc-posix" "$DIR/bin/x86_64-w64-mingw32-gcc"
ln -sf "$ROOT/usr/bin/x86_64-w64-mingw32-objdump" "$DIR/bin/x86_64-w64-mingw32-objdump"
cat >"$DIR/bin/wine" <<EOF
#!/bin/sh
# Debian's wine64, unpacked under $ROOT rather than installed.
export WINELOADER="$ROOT/usr/lib/wine/wine64" WINESERVER="$ROOT/usr/lib/wine/wineserver64"
exec "$ROOT/usr/lib/wine/wine64" "\$@"
EOF
ln -sf "$ROOT/usr/lib/wine/wineserver64" "$DIR/bin/wineserver"
cat >"$DIR/bin/x86_64-w64-mingw32-sdl2-config" <<EOF
#!/bin/sh
# SDL2's own sdl2-config, pointed at where it was unpacked.
exec sh "$SDL2/bin/sdl2-config" --prefix="$SDL2" "\$@"
EOF
chmod +x "$DIR/bin/wine" "$DIR/bin/x86_64-w64-mingw32-sdl2-config"

# 4. env.sh: the PATH, wine's own folder (its "prefix", kept here and not in
# ~/.wine) and WINEPATH, wine's PATH, where the test programs find
# libwinpthread-1.dll and SDL's DLLs as MSYS2's shell finds them in /mingw64/bin.
# (Windows paths: Z: is wine's drive for /.) VEREDAS_WINDOWS_DLLS lists the
# same folders for packaging.
cat >"$DIR/env.sh" <<EOF
# Written by tools/windows_toolchain.sh. Source it: . $DIR/env.sh
export PATH="$DIR/bin:\$PATH"
export WINEPREFIX="$DIR/wineprefix"
export WINEDEBUG=-all
export WINEDLLOVERRIDES="mscoree,mshtml="
export VEREDAS_WINDOWS_DLLS="$COMPAT:$ROOT/usr/x86_64-w64-mingw32/lib:$ROOT/usr/lib/gcc/x86_64-w64-mingw32/12-posix"
export WINEPATH="Z:$COMPAT;Z:$ROOT/usr/x86_64-w64-mingw32/lib;Z:$ROOT/usr/lib/gcc/x86_64-w64-mingw32/12-posix"
EOF
# 5. Wine's folder, made once. Debian builds wine's own user32.dll against
# zlib1.dll, which its wine finds in /usr/x86_64-w64-mingw32/lib. A copy in
# wine's system32, where Windows' own DLLs are, lets it start without adding
# that folder to wine's search, which would also let the packaged program find
# libwinpthread-1.dll there and hide it missing from the zip.
if [ ! -f "$DIR/wineprefix/drive_c/windows/system32/zlib1.dll" ]; then
    # Made with WINEPATH set, the one time wine needs it to find zlib1.dll.
    . "$DIR/env.sh"
    wine cmd /c exit 0 >/dev/null 2>&1 || true
    wineserver -w
    cp "$ROOT/usr/x86_64-w64-mingw32/lib/zlib1.dll" "$DIR/wineprefix/drive_c/windows/system32/"
fi
echo "windows_toolchain: ready in $DIR (. $DIR/env.sh)"
