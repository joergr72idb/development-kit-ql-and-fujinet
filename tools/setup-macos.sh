#!/bin/sh
# Builds the toolchain into opt/ (sources in src/). macOS with Homebrew, Apple Silicon tested (Linux: setup-linux.sh).
#   tools/setup-macos.sh               build everything that is missing
#   tools/setup-macos.sh sqlux ...     (re)build only the named parts: xtc68 c68 sqlux qltools fujinet
# GNU as + objcopy for the 68000 come from Homebrew (m68k-elf-binutils): the Makefile uses
# m68k-elf-as / m68k-elf-objcopy on macOS.
set -e
# not as root (or with sudo): everything made here would belong to root, and every later run as
# your own user fails with "Permission denied". RETRO_ALLOW_ROOT=1: a container with only root.
if [ "$(id -u)" = 0 ] && [ "${RETRO_ALLOW_ROOT:-}" != 1 ]; then
    echo "Please run this as your normal user, not as root or with sudo: files made as root block" >&2
    echo "every later run. Only the sudo lines this script prints (packages) need sudo." >&2
    echo "(A container that only has root: RETRO_ALLOW_ROOT=1.)" >&2
    exit 1
fi

K="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$K/src"; OPT="$K/opt"; LOG="$K/build/logs"
JOBS="$(sysctl -n hw.ncpu)"

# pinned versions: the same as setup-linux.sh
XTC68_REV=2066992                 # codeberg.org/stronnag/xtc68 (C68 cross compiler: qcc, c68, as68, qld)
C68_URL=https://sinclairql.net/djw/c/424frun1.zip   # C68 4.24f runtime disk 1: headers + libraries
QLTOOLS_REV=59fa556               # qltools (QL floppy images for make disk): "copyrighted, but freely distributable"
SQLUX_REV=be8ec9a                 # github.com/SinclairQL/sQLux master (2.0.0-rc4) - tools/patches must apply
FNQL_REV=${FNQL_REV:-5aa3fe5}      # fujinet-ql (GPL-3): the network of programs with rp_net.h, with its own FujiNet-PC

mkdir -p "$SRC" "$OPT" "$LOG"

step() { echo "==> $1 (log: build/logs/$2.log)"; }

# part <name> <function> <folders>: builds one part. opt/.<name>-unfinished is there until it is done: when a run was
# stopped or failed halfway, the next one removes the part's folders and begins again (half a download or a half
# installed compiler would stop every later run, or pass for a finished one)
part() {
    name=$1; build=$2; shift 2
    if [ -e "$OPT/.$name-unfinished" ]; then
        echo "==> $name was not finished last time: once more from the beginning"
        rm -rf "$@"
    fi
    : > "$OPT/.$name-unfinished"
    $build
    rm -f "$OPT/.$name-unfinished"
}
part_xtc68()   { part xtc68 build_xtc68 "$SRC/xtc68"; }
part_c68()     { part c68 get_c68 "$SRC/c68-runtime"; }
part_qltools() { part qltools build_qltools "$SRC/qltools"; }
part_fujinet() { part fujinet get_fujinet "$OPT/fujinet-ql"; }
part_sqlux()   { part sqlux build_sqlux "$SRC/sQLux" "$K/build/sqlux"; }
ready() { [ -f "$2" ] && [ ! -e "$OPT/.$1-unfinished" ]; }   # ready <name> <file>

clone() {  # clone <url> <dir> <ref>
    [ -d "$SRC/$2" ] || git clone -q "$1" "$SRC/$2"
    git -C "$SRC/$2" fetch -q --tags --force   # upstream moves tags (sQLux: latest)
    git -C "$SRC/$2" checkout -q -f "$3"
}

prereqs() {
    brew install cmake ninja meson pkgconf sdl2 m68k-elf-binutils mbedtls@3 openssl@3
}

build_xtc68() {
    step xtc68 xtc68
    clone https://codeberg.org/stronnag/xtc68.git xtc68 "$XTC68_REV"
    # kit patch: qcc passes on the exit code of a failed pass, qld fails on undefined symbols
    git -C "$SRC/xtc68" apply "$K/tools/patches/xtc68-exit-codes.patch"
    # kit patch: / and % by a char in memory read a word there (wrong result; address error on a real QL)
    git -C "$SRC/xtc68" apply "$K/tools/patches/xtc68-char-division.patch"
    ( cd "$SRC/xtc68" && rm -rf build && meson setup build --prefix="$OPT/xtc68" --strip \
        && ninja -C build install ) >"$LOG/xtc68.log" 2>&1
    ls "$OPT/xtc68/bin/qcc"
}

# C68 runtime (freeware, Dilwyn Jones' C68 page): INCLUDE_* / LIB_* files -> opt/xtc68/share/qdos
get_c68() {
    step "C68 runtime" c68
    rm -rf "$SRC/c68-runtime" && mkdir -p "$SRC/c68-runtime"
    ( cd "$SRC/c68-runtime" && curl -fsSLO "$C68_URL" && unzip -oq "$(basename "$C68_URL")" \
        && bash "$SRC/xtc68/sdk-install.sh" "$OPT/xtc68" ) >"$LOG/c68.log" 2>&1
    ls "$OPT/xtc68/share/qdos/lib/libc.a"
}

build_qltools() {
    step qltools qltools
    clone https://github.com/NormanDunbar/qltools.git qltools "$QLTOOLS_REV"
    # not `make unix`: on a case-insensitive disk (macOS default) the folder Unix/ is that target
    ( cd "$SRC/qltools" && make -C Unix ) >"$LOG/qltools.log" 2>&1
    mkdir -p "$OPT/qltools" && cp "$SRC/qltools/Unix/qltools" "$OPT/qltools/"
    ls "$OPT/qltools/qltools"
}

# sQLux + tools/qlshot.c (headless make shot). SDL2 from Homebrew's own CMake config (the pkg-config shim
# in tools/cmake leaves out -L/opt/homebrew/lib, Linux needs it for a hardened /usr only)
build_sqlux() {
    step sQLux sqlux
    clone https://github.com/SinclairQL/sQLux.git sQLux "$SQLUX_REV"
    ( cd "$SRC/sQLux" && git submodule -q update --init --recursive \
        && git apply "$K/tools/patches/sqlux-qlshot.patch" && cp "$K/tools/qlshot.c" "$K/tools/qlmcp.c" src/ \
        && cmake -S . -B "$K/build/sqlux" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        && cmake --build "$K/build/sqlux" ) >"$LOG/sqlux.log" 2>&1
    rm -rf "$OPT/sqlux" && mkdir -p "$OPT/sqlux"
    cp "$K/build/sqlux/sqlux" "$OPT/sqlux/"
    cp -R "$SRC/sQLux/roms" "$OPT/sqlux/"           # Minerva 1.98 (GPL), Toolkit II
    ls "$OPT/sqlux/sqlux"
}

# the network for programs: fujinet-ql's driver for the QL, and FujiNet-PC on its serial port. The sources of FujiNet-PC
# (400 MB) go when it is built; the Amiga kit's FujiNet-PC next to this kit is the same and saves the build
get_fujinet() {
    step "fujinet-ql and FujiNet-PC (about 15 minutes)" fujinet
    ( [ -d "$OPT/fujinet-ql/.git" ] || git clone -q https://github.com/joergr72idb/fujinet-ql.git "$OPT/fujinet-ql"
      git -C "$OPT/fujinet-ql" fetch -q && git -C "$OPT/fujinet-ql" checkout -q "$FNQL_REV" \
        && FUJINET_PC_FROM="$K/.." "$OPT/fujinet-ql/tools/fujinet-pc.sh" build ) >"$LOG/fujinet.log" 2>&1
    rm -rf "$OPT/fujinet-ql/build/src"
    ls "$OPT/fujinet-ql/build/fujinet-pc/fujinet"
    echo "GPL-3: a program with the network is GPL-3 too when you pass it on"
}
fujinet_ready() {
    ready fujinet "$OPT/fujinet-ql/build/fujinet-pc/fujinet" || return 1
    case "$(git -C "$OPT/fujinet-ql" rev-parse HEAD)" in "$FNQL_REV"*) ;; *) return 1 ;; esac
}

if [ $# -eq 0 ]; then
    prereqs
    ready xtc68   "$OPT/xtc68/bin/qcc"                 || part_xtc68
    ready c68     "$OPT/xtc68/share/qdos/lib/libc.a"   || part_c68
    ready qltools "$OPT/qltools/qltools"               || part_qltools
    ready sqlux   "$OPT/sqlux/sqlux"                   || part_sqlux
    fujinet_ready                                      || part_fujinet
else
    for part in "$@"; do
        case "$part" in
            xtc68) part_xtc68 ;; c68) part_c68 ;; sqlux) part_sqlux ;; fujinet) part_fujinet ;; qltools) part_qltools ;;
            *) echo "unknown part: $part"; exit 1 ;;
        esac
    done
fi
echo "Toolchain ready in opt/"
