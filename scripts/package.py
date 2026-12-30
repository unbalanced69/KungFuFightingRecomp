#!/usr/bin/env python3
"""Packs a RecompLauncher release: dist/kungfufighting-recomp-<version>-windows-x64.zip.

    python -I scripts/package.py --version 0.1.0

The zip holds the port's sources, the engine (ps2recomp), the scripts, recomplauncher.json, Setup.cmd, kff.cmd and
prepare.cmd, and SDL3 and Dear ImGui's sources in third_party/ (taken from a configured build's _deps, so the player's
build doesn't download them). The player's PC builds the game from their own disc (Setup.cmd, or RecompLauncher through
prepare.cmd): the zip holds no game data and no code made from the disc. Every file is checked as the pre-commit hook checks a commit; one that looks like game data stops it.
"""
import argparse
import fnmatch
import os
import subprocess
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOP_FILES = ["CMakeLists.txt", "README.md", "THIRD_PARTY.md", "recomplauncher.json", "Setup.cmd", "kff.cmd",
             "prepare.cmd", "kff.sh"]
TOP_DIRS = ["src", "port", "scripts"]
SKIP_DIRS = {"__pycache__", ".git", ".github", "build", "out"}
# Not needed to build the game: the engine's test recordings and documents, SDL3's and Dear ImGui's examples, tests and
# other platforms' projects (two thirds of the zip), and this script, which needs the repository.
LEFT_OUT = ("ps2recomp/reference/", "ps2recomp/docs/", "third_party/sdl3/examples/", "third_party/sdl3/test/",
            "third_party/sdl3/Xcode/", "third_party/sdl3/android-project/", "third_party/sdl3/docs/",
            "third_party/imgui/examples/", "third_party/imgui/docs/", "scripts/package.py")
# Game data, as .gitignore and scripts/hooks/pre-commit name it.
REFUSED = ["*.iso", "*.bin", "*.cue", "*.img", "*.mdf", "*.mds", "*.nrg", "*.chd", "*.cso", "*.zso", "SLUS_*", "SCUS_*",
           "SLES_*", "SCES_*", "SLPS_*", "SLPM_*", "SCPS_*", "*.elf", "*.irx", "*.rom", "*bios*", "*.mcd", "*.mc2",
           "*.ps2", "*.sav", "*.state", "*.raw", "*.wav"]
MAX_BYTES = 16 << 20


def die(msg):
    sys.stderr.write("package: " + msg + "\n")
    sys.exit(1)


def walk(base, arc):
    for d, dirs, files in os.walk(base):
        dirs[:] = sorted(x for x in dirs if x not in SKIP_DIRS)
        for f in sorted(files):
            p = os.path.join(d, f)
            yield p, arc + "/" + os.path.relpath(p, base).replace("\\", "/")


def engine_files():
    """The engine's tracked files and its new ones git does not ignore (its working tree, as the build uses it)."""
    eng = os.path.join(ROOT, "ps2recomp")
    out = subprocess.run(["git", "-C", eng, "ls-files", "-z", "--cached", "--others", "--exclude-standard"],
                         capture_output=True, check=True).stdout.decode("utf-8").split("\0")
    for rel in sorted(set(x for x in out if x)):
        p = os.path.join(eng, rel)
        if os.path.isfile(p):
            yield p, "ps2recomp/" + rel


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--version", required=True, help="the release's version, e.g. 0.1.0 (tag v0.1.0)")
    ap.add_argument("--deps", default=os.path.join(ROOT, "build", "_deps"),
                    help="a configured build's _deps folder with sdl3-src and imgui-src")
    a = ap.parse_args()
    version = a.version.lstrip("v")

    entries = []
    for f in TOP_FILES:
        p = os.path.join(ROOT, f)
        if not os.path.isfile(p):
            die(f"{f} is missing")
        entries.append((p, f))
    for d in TOP_DIRS:
        entries += list(walk(os.path.join(ROOT, d), d))
    entries += list(engine_files())
    for name, folder in (("sdl3-src", "sdl3"), ("imgui-src", "imgui")):
        src = os.path.join(a.deps, name)
        if not os.path.isdir(src):
            die(f"no {src}: configure a build first (scripts/setup.sh) so CMake fetches SDL3 and Dear ImGui")
        entries += list(walk(src, "third_party/" + folder))

    entries = [(p, arc) for p, arc in entries if not arc.startswith(LEFT_OUT)]
    for p, arc in entries:
        base = os.path.basename(arc)
        if any(fnmatch.fnmatch(base.lower(), pat.lower()) for pat in REFUSED) and not arc.startswith("third_party/"):
            die(f"{arc} looks like game data: not packed")
        if os.path.getsize(p) > MAX_BYTES:
            die(f"{arc} is over {MAX_BYTES >> 20} MB: not packed")

    os.makedirs(os.path.join(ROOT, "dist"), exist_ok=True)
    zip_path = os.path.join(ROOT, "dist", f"kungfufighting-recomp-{version}-windows-x64.zip")
    with zipfile.ZipFile(zip_path + ".part", "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for p, arc in entries:
            z.write(p, arc)
    os.replace(zip_path + ".part", zip_path)
    print(f"package: {zip_path} ({len(entries)} files, {os.path.getsize(zip_path) / 1e6:.1f} MB)")


if __name__ == "__main__":
    main()
