#!/usr/bin/env bash
# Build PS2MOD inside WSL/Linux. Expects the ps2dev toolchain in $PS2DEV (default ~/ps2dev).
set -e
export PS2DEV="${PS2DEV:-$HOME/ps2dev}"
export PS2SDK="$PS2DEV/ps2sdk"
export GSKIT="$PS2DEV/gsKit"
export PATH="$PATH:$PS2DEV/bin:$PS2DEV/ee/bin:$PS2DEV/iop/bin:$PS2DEV/dvp/bin:$PS2SDK/bin"
cd "$(dirname "$0")"
make "$@"
