#!/usr/bin/env bash
# Builds ScreenTimeDesktop.exe (and the installer with --installer) using mingw-w64.
set -euo pipefail
cd "$(dirname "$0")"
CC=${CC:-x86_64-w64-mingw32-gcc}
WINDRES=${WINDRES:-x86_64-w64-mingw32-windres}
mkdir -p build dist

$WINDRES -i res/app.rc -o build/res.o -O coff -I res
$CC -std=c11 -Os -s -municode -mwindows -DNDEBUG \
    -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-cast-function-type \
    -ffunction-sections -fdata-sections -fno-asynchronous-unwind-tables -fno-ident \
    -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 \
    src/main.c src/update.c src/category.c src/store.c src/tracker.c src/fmt.c src/history.c src/gfx.c src/ui.c src/mainwin.c build/res.o \
    -o build/ScreenTimeDesktop.exe \
    -Wl,--gc-sections -Wl,--nxcompat -Wl,--dynamicbase -Wl,--high-entropy-va -static-libgcc \
    -luser32 -lgdi32 -lshell32 -ladvapi32 -ldwmapi -lwtsapi32 -lpowrprof
ls -la build/ScreenTimeDesktop.exe

if [[ "${1:-}" == "--installer" ]]; then
    NSIS_ROOT=${NSIS_ROOT:-$PWD/tools/nsis}
    if [[ ! -x "$NSIS_ROOT/usr/bin/makensis" ]]; then
        echo "Fetching NSIS (local, no root needed)..."
        tmp=$(mktemp -d); (cd "$tmp" && apt-get download nsis nsis-common >/dev/null)
        mkdir -p "$NSIS_ROOT"; for f in "$tmp"/*.deb; do dpkg -x "$f" "$NSIS_ROOT"; done; rm -rf "$tmp"
    fi
    VERSION=$(sed -n 's/^#define STD_VERSION *"\(.*\)"/\1/p' src/common.h)
    NSISDIR="$NSIS_ROOT/usr/share/nsis" "$NSIS_ROOT/usr/bin/makensis" -V2 -DVERSION="$VERSION" installer/setup.nsi
    ls -la dist/
fi
