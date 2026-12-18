#!/usr/bin/env bash
# Starts Kung Fu Fighting (build/kff-recomp, in a window; --headless for none) with the disc prepared by
# scripts/setup.sh. Options: README, "Run".
root=$(cd "$(dirname "$0")" && pwd)
exe="$root/build/kff-recomp"
[ -x "$exe" ] || exe="$root/build/kff-recomp.exe"
[ -x "$exe" ] || { echo "kff.sh: not built yet: scripts/setup.sh <your disc image>" >&2; exit 1; }
export KFF_DISC_DIR=${KFF_DISC_DIR:-$root/disc}
exec "$exe" "$@"
