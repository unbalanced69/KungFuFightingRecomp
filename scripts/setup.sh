#!/usr/bin/env bash
# One command from your own disc image to a built launcher:
#
#   scripts/setup.sh "/path/to/Kung Fu Fighting (USA) (Proto) (2001-04-30).cue"
#
# 1. fetches BozoEngine (the ps2recomp submodule) if the clone skipped it; KFF_ENGINE_DIR=<tree> uses another one;
# 2. resolves the image (.cue/.bin/.iso) to its data track as disc/game.iso and extracts SLUS_200.00 and the IOP
#    modules into disc/, checking their SHA-1s against the known release (KFF_SKIP_VERIFY=1: another revision);
# 3. builds the recompiler, recompiles SLUS_200.00 into build/generated and builds the launcher build/kff-recomp,
#    with JOBS parallel jobs (default: one per 4 GB of RAM; the generated C++ is large);
# 4. records the image's path (disc/disc.txt); the launcher reads disc/game.iso at run time.
# Nothing it writes is tracked by git: disc/ and build/ are ignored, and scripts/hooks refuses game data.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
[ $# -eq 1 ] || { echo "usage: scripts/setup.sh <your disc image: .cue, .bin or .iso>" >&2; exit 2; }
image=$1

git config core.hooksPath scripts/hooks 2>/dev/null || true

engine=${KFF_ENGINE_DIR:-$root/ps2recomp}
if [ ! -f "$engine/CMakeLists.txt" ]; then
  [ -z "${KFF_ENGINE_DIR:-}" ] || { echo "setup: no BozoEngine at KFF_ENGINE_DIR=$engine" >&2; exit 1; }
  echo "setup: fetching BozoEngine (git submodule update --init)"
  git submodule update --init --recursive
fi

# The first Python 3 that runs (on Windows "python3" may be the Microsoft Store's stub, which does not).
python=
for p in ${KFF_PYTHON:-} python3 python py; do
  if command -v "$p" >/dev/null 2>&1 && "$p" -c 'import sys; sys.exit(sys.version_info < (3, 8))' >/dev/null 2>&1; then
    python=$p; break
  fi
done
[ -n "$python" ] || { echo "setup: Python 3.8+ is needed (or set KFF_PYTHON)" >&2; exit 1; }
"$python" -I scripts/disc.py "$image" disc

# shellcheck source=toolchain.sh
. scripts/toolchain.sh

if [ -z "${JOBS:-}" ]; then
  if [ -r /proc/meminfo ]; then
    kb=$(awk '/MemTotal/ {print $2}' /proc/meminfo)
  else
    kb=$(( $(powershell.exe -NoProfile -Command "(Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory" | tr -d '\r') / 1024 ))
  fi
  JOBS=$(( kb / 1024 / 1024 / 4 ))
  [ "$JOBS" -ge 1 ] || JOBS=1
fi
echo "setup: building with $KFF_CXX, $JOBS jobs"

# The window (KFF_APP=0: headless only). Its SDL3 is C: the C compiler beside the C++ one (clang++ -> clang, g++ -> gcc).
app=${KFF_APP:-1}
case "$KFF_CXX" in
  *clang++*) cc=${KFF_CXX%clang++*}clang${KFF_CXX##*clang++} ;;
  *g++*) cc=${KFF_CXX%g++*}gcc${KFF_CXX##*g++} ;;
  *) cc= ;;
esac
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="$KFF_CXX" ${cc:+-DCMAKE_C_COMPILER="$cc"} \
  -DKFF_APP="$([ "$app" = 0 ] && echo OFF || echo ON)" -DKFF_ENGINE_DIR="$engine" ${KFF_FFMPEG_ROOT:+-DKFF_FFMPEG_ROOT="$KFF_FFMPEG_ROOT"}
cmake --build build --target kff-recomp -j "$JOBS"
echo "setup: done. Run: ./kff.sh   (no window: ./kff.sh --headless --frames 600)"
