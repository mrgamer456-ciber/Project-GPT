#!/usr/bin/env bash
# Builds the PS2 sandbox: the ELF, DATA.PAK (from the PSP project's converted data) and a bootable ISO.
#
#   bash build.sh            everything
#   bash build.sh elf        just compile
#   bash build.sh clean
#
# Environment: PS2DEV (default ~/ps2dev), DATA_DIR (default: the PSP project's psp/data),
# MAPS (optional comma-separated list to put on the disc), AUTOLOAD (optional test autoload file).
set -e
export PS2DEV="${PS2DEV:-$HOME/ps2dev}"
export PS2SDK="$PS2DEV/ps2sdk"
export GSKIT="$PS2DEV/gsKit"
export PATH="$PATH:$PS2DEV/bin:$PS2DEV/ee/bin:$PS2DEV/iop/bin:$PS2DEV/dvp/bin:$PS2SDK/bin"
cd "$(dirname "$0")"

DATA_DIR="${DATA_DIR:-/mnt/c/Users/goodb/Desktop/gpsp mod/psp/data}"

case "${1:-all}" in
  clean) make clean; rm -f build/DATA*.PAK build/ps2mod.iso; exit 0 ;;
  elf) make -j4; exit 0 ;;
esac

make -j4
# .low files stay on the disc: map.c falls back to them when a big map doesn't fit in 32MB
PAK_ARGS=(--alias gm_construct:gm_construct_13) # the haunted night-time construct (see game.c)
[ -n "$MAPS" ] && PAK_ARGS+=(--maps "$MAPS")
[ -n "$AUTOLOAD" ] && PAK_ARGS+=(--autoload "$AUTOLOAD")
python3 tools/mkpak.py "$DATA_DIR" build/DATA.PAK "${PAK_ARGS[@]}"
python3 tools/mkiso.py build/ps2mod.iso build/ps2mod.elf build/DATA.PAK $(ls build/DATA[0-9]*.PAK 2>/dev/null | sort -V)
