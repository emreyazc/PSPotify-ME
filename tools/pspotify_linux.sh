#!/usr/bin/env bash
# Native PSPDEV build and explicit, single-component deployment.
set -euo pipefail
cd "$(dirname "$0")/.."
PY="${PSPOTIFY_PYTHON:-$HOME/.venvs/pspotify/bin/python}"
STATE=dist-linux
fail() { echo "ERROR: $*" >&2; exit 1; }
usage() {
    echo "Usage: bash tools/pspotify_linux.sh build [all|eboot|game|user]"
    echo "       bash tools/pspotify_linux.sh install {eboot|game|user} PSP_MOUNT"
}
artifact() {
    case "$1" in
        eboot) echo dist/PSP/GAME/PSPOTIFY/EBOOT.PBP ;;
        game) echo background/pspotify_bg.prx ;;
        user) echo background/native_worker/pspotify_bg_net.prx ;;
        *) fail "Unknown component: $1" ;;
    esac
}
commit() {
    git diff --quiet HEAD -- || fail "Tracked files modified; commit or restore before building/installing"
    git rev-parse HEAD
}
build_one() {
    local part="$1" bin log rev
    bin="$(artifact "$part")"
    rev="$(commit)"
    mkdir -p "$STATE"
    rm -f "$STATE/$part.sha256" "$STATE/$part.commit"
    log="$STATE/$part.log"
    case "$part" in
        eboot)
            "$PY" scripts/build.py 2>&1 | tee "$log"
            grep -Fxq 'BUILD VERIFIED' "$log" || fail "EBOOT checks did not pass"
            ;;
        game)
            { make -C background clean && make -C background -j1; } 2>&1 | tee "$log"
            ;;
        user)
            {
                "$PY" -c 'from scripts.build import fetch_sources; fetch_sources()' &&
                cmake -S background/native_worker/deps -B background/native_worker/deps/build &&
                cmake --build background/native_worker/deps/build --parallel 4 &&
                make -C background/native_worker clean &&
                make -C background/native_worker -j1 &&
                "$PY" scripts/verify_bg19_imports.py background/native_worker/pspotify_bg_net.elf &&
                psp-size background/native_worker/pspotify_bg_net.elf
            } 2>&1 | tee "$log"
            ;;
    esac
    if grep -Eiq 'stubs out of order|could not fixup imports' "$log"; then
        fail "Unsafe PSP import diagnostics: $log"
    fi
    test -s "$bin" || fail "Missing binary: $bin"
    [[ "$(commit)" == "$rev" ]] || fail "Source changed during build"
    sha256sum "$bin" > "$STATE/$part.sha256"
    printf '%s\n' "$rev" > "$STATE/$part.commit"
    echo "BUILD OK: $bin (hardware test still required)"
}
install_one() {
    local part="$1" psp="$2" bin dst backup tmp rev
    bin="$(artifact "$part")"
    rev="$(commit)"
    [[ -f "$STATE/$part.commit" && -f "$STATE/$part.sha256" ]] || fail "Build $part first"
    [[ "$(cat "$STATE/$part.commit")" == "$rev" ]] || fail "Build belongs to another commit"
    sha256sum -c "$STATE/$part.sha256"
    mountpoint -q "$psp" || fail "PSP not mounted: $psp"
    [[ -d "$psp/PSP/GAME" && -d "$psp/SEPLUGINS/pspotify_bg" ]] || fail "Unexpected PSP layout"
    case "$part" in
        eboot) dst="$psp/PSP/GAME/CAT_Araclar/PSPOTIFY/EBOOT.PBP" ;;
        game) dst="$psp/SEPLUGINS/pspotify_bg/pspotify_bg.prx" ;;
        user) dst="$psp/SEPLUGINS/pspotify_bg/pspotify_bg_net.prx" ;;
    esac
    [[ -f "$dst" ]] || fail "Installed binary not found: $dst"
    if cmp -s "$bin" "$dst"; then
        echo "Already identical: $dst"
        return
    fi
    mkdir -p "$HOME/Backups/PSPotify"
    backup="$(mktemp -d "$HOME/Backups/PSPotify/$(date +%Y%m%d_%H%M%S)-$part-XXXXXX")"
    cp -- "$dst" "$backup/"
    cmp "$dst" "$backup/$(basename "$dst")"
    echo "Backup: $backup"
    tmp="$(mktemp "$(dirname "$dst")/.pspotify-install-XXXXXX")"
    if ! cp -- "$bin" "$tmp" || ! cmp "$bin" "$tmp" || ! sync; then
        rm -f -- "$tmp"
        fail "Staging failed; original not replaced"
    fi
    if ! mv -f -- "$tmp" "$dst" || ! sync || ! cmp "$bin" "$dst"; then
        fail "Install verification failed. Check USB and restore original from $backup before running PSP."
    fi
    echo "INSTALL OK: $dst"
    echo "Credentials, settings, flags and other binaries unchanged. Eject safely."
}
case "${1:-}" in
    build)
        [[ $# -le 2 ]] || fail "Too many arguments"
        : "${PSPDEV:?Set PSPDEV to the native SDK directory}"
        [[ -x "$PY" ]] || fail "Python environment unavailable: $PY"
        command -v psp-gcc >/dev/null || fail "psp-gcc not in PATH"
        case "${2:-all}" in
            all) build_one eboot; build_one game; build_one user ;;
            eboot|game|user) build_one "$2" ;;
            *) usage; exit 2 ;;
        esac
        ;;
    install)
        [[ $# -eq 3 ]] || fail "Specify component and mount path"
        install_one "$2" "$3"
        ;;
    *) usage; exit 2 ;;
esac
