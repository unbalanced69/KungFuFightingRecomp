#!/usr/bin/env python3
"""RecompLauncher's setup step (recomplauncher.json "prepare", started by prepare.cmd): builds Kung Fu Fighting on this PC
from the player's own disc, the way scripts/setup.sh does, without Bash and with RecompLauncher's progress lines.

    prepare.py --game=<disc image .cue/.bin/.iso> --ffmpeg=<FFmpeg dev folder> --data=<folder>

1. Reads the disc (scripts/disc.py) into <data>/disc: game.iso, SLUS_200.00 and the IOP modules, checked against the
   known prototype. Without --game it reuses <data>/disc (a rebuild after an update needs no disc).
2. Finds a C++ toolchain: KFF_CXX, or g++ with CMake and Ninja on PATH, or Visual Studio 2022 (Build Tools are enough)
   with its "C++ Clang tools for Windows" component, CMake and Ninja.
3. Recompiles the game and builds <data>/build/kff-recomp.exe with one job per 4 GB of RAM (KFF_JOBS to change).
   SDL3 and Dear ImGui come from third_party/ when the release ships them, so the build downloads nothing.
Already built from the same sources and disc: "progress 1 Already built". Nothing it writes leaves <data>.
Output follows RecompLauncher's setup-step lines: "progress <0-1> <text>", "wrong-input <id> <reason>", the reason last.
"""
import argparse
import ctypes
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Sources whose change means a rebuild (the release's own files; the disc is hashed separately).
SOURCE_PARTS = ["CMakeLists.txt", "src", "port", "scripts", "ps2recomp", "third_party"]
SKIP_DIRS = {"__pycache__", ".git", "build", "out"}


def say(line):
    print(line, flush=True)


def progress(fraction, text):
    say(f"progress {max(0.0, min(1.0, fraction)):.2f} {text}")


def fail(reason, code=1):
    say(reason)
    sys.exit(code)


def ram_bytes():
    if os.name == "nt":
        class Status(ctypes.Structure):
            _fields_ = [("dwLength", ctypes.c_ulong), ("dwMemoryLoad", ctypes.c_ulong),
                        ("ullTotalPhys", ctypes.c_ulonglong), ("ullAvailPhys", ctypes.c_ulonglong),
                        ("ullTotalPageFile", ctypes.c_ulonglong), ("ullAvailPageFile", ctypes.c_ulonglong),
                        ("ullTotalVirtual", ctypes.c_ulonglong), ("ullAvailVirtual", ctypes.c_ulonglong),
                        ("ullAvailExtendedVirtual", ctypes.c_ulonglong)]
        s = Status()
        s.dwLength = ctypes.sizeof(Status)
        if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(s)):
            return s.ullTotalPhys
        return 8 << 30
    try:
        with open("/proc/meminfo") as f:
            return int(re.search(r"MemTotal:\s+(\d+)", f.read()).group(1)) * 1024
    except (OSError, AttributeError):
        return 8 << 30


def sources_hash(disc_dir):
    h = hashlib.sha1()
    for part in SOURCE_PARTS:
        base = os.path.join(ROOT, part)
        if os.path.isfile(base):
            paths = [base]
        else:
            paths = []
            for d, dirs, files in os.walk(base):
                dirs[:] = sorted(x for x in dirs if x not in SKIP_DIRS)
                paths += [os.path.join(d, f) for f in sorted(files)]
        for p in paths:
            h.update(os.path.relpath(p, ROOT).replace("\\", "/").encode())
            with open(p, "rb") as f:
                h.update(hashlib.sha1(f.read()).digest())
    with open(os.path.join(disc_dir, "disc.txt"), "rb") as f:
        h.update(b"".join(l for l in f.read().splitlines(True) if l.startswith(b"sha1 ")))
    return h.hexdigest()


def toolchain():
    """The environment and compilers to build with: (env, cxx, cc), or exits with what is missing."""
    env = dict(os.environ)
    if env.get("KFF_CXX"):
        return env, env["KFF_CXX"], None
    if shutil.which("g++") and shutil.which("cmake") and shutil.which("ninja"):
        return env, "g++", "gcc"
    if os.name != "nt":
        fail("Missing: a C++20 compiler (GCC 13+ or Clang 17+), CMake 3.20+ and Ninja.")
    vswhere = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
                           "Microsoft Visual Studio", "Installer", "vswhere.exe")
    vs = ""
    if os.path.isfile(vswhere):
        vs = subprocess.run([vswhere, "-latest", "-products", "*", "-requires",
                             "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
                            capture_output=True, text=True).stdout.strip()
    if not vs:
        fail("Missing: Visual Studio 2022 Build Tools with \"Desktop development with C++\" and "
             "\"C++ Clang tools for Windows\" (visualstudio.microsoft.com/downloads).")
    llvm = os.path.join(vs, "VC", "Tools", "Llvm", "x64", "bin")
    if not os.path.isfile(os.path.join(llvm, "clang++.exe")):
        fail("Missing: Visual Studio's \"C++ Clang tools for Windows\" component (add it in the Visual Studio Installer).")
    vcvars = os.path.join(vs, "VC", "Auxiliary", "Build", "vcvars64.bat")
    fd, bat = tempfile.mkstemp(prefix="kff-vcvars-", suffix=".bat")  # its own name: two setups may run at once
    with os.fdopen(fd, "w") as f:
        f.write(f'@call "{vcvars}" >nul\n@set\n')
    out = subprocess.run(["cmd", "/d", "/c", bat], capture_output=True, text=True).stdout
    os.remove(bat)
    for line in out.splitlines():
        k, sep, v = line.partition("=")
        if sep and k.upper() in ("INCLUDE", "LIB", "LIBPATH", "PATH", "WINDOWSSDKDIR", "WINDOWSSDKVERSION",
                                 "VCTOOLSINSTALLDIR", "UCRTVERSION", "UNIVERSALCRTSDKDIR", "VSINSTALLDIR",
                                 "VCINSTALLDIR"):
            env[k.upper()] = v
    cmake_bin = os.path.join(vs, "Common7", "IDE", "CommonExtensions", "Microsoft", "CMake")
    env["PATH"] = os.pathsep.join([llvm, os.path.join(cmake_bin, "CMake", "bin"), os.path.join(cmake_bin, "Ninja"),
                                   env.get("PATH", "")])
    if not shutil.which("cmake", path=env["PATH"]) or not shutil.which("ninja", path=env["PATH"]):
        fail("Missing: CMake and Ninja (Visual Studio's \"C++ CMake tools for Windows\" component).")
    return env, "clang++", "clang"


def run_build(cmd, env, start, end, text):
    """Runs a CMake step, turning Ninja's [n/m] lines into progress; on failure prints its last lines and stops."""
    tail = []
    cmd = [shutil.which(cmd[0], path=env.get("PATH")) or cmd[0]] + cmd[1:]  # Windows looks a program up on our PATH
    p = subprocess.Popen(cmd, cwd=ROOT, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         text=True, encoding="utf-8", errors="replace")
    for line in p.stdout:
        line = line.rstrip()
        tail = (tail + [line])[-30:]
        m = re.match(r"\[(\d+)/(\d+)\]", line)
        if m and int(m.group(2)):
            progress(start + (end - start) * int(m.group(1)) / int(m.group(2)), f"{text} ({m.group(1)}/{m.group(2)})")
    if p.wait() != 0:
        for line in tail:
            say(line)
        fail(f"The build stopped ({text}, code {p.returncode}): the lines above say why.")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", default="", help="your disc image (.cue, .bin or .iso)")
    ap.add_argument("--ffmpeg", default="", help="an FFmpeg shared development folder (include, lib, bin)")
    ap.add_argument("--data", default=os.environ.get("RECOMPLAUNCHER_DATA") or os.path.join(ROOT, "recompdata"))
    a = ap.parse_args()
    data = os.path.abspath(a.data)
    disc_dir, build_dir = os.path.join(data, "disc"), os.path.join(data, "build")
    record_path = os.path.join(data, "prepare.json")
    # A run the launcher cancelled is ended with its whole process tree, so nothing of it was cleaned up: its
    # half-written disc image goes first (the build itself picks up where it stopped).
    leftover = os.path.join(disc_dir, "game.iso.part")
    if os.path.exists(leftover):
        os.remove(leftover)
    record = {}
    if os.path.isfile(record_path):
        with open(record_path, encoding="utf-8") as f:
            record = json.load(f)

    # 1. The disc.
    if a.game:
        progress(0.01, "Reading your disc")
        p = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "scripts", "disc.py"), a.game, disc_dir],
                           capture_output=True, text=True)
        if p.returncode != 0:
            last = (p.stderr.strip().splitlines() or [""])[-1]
            if last.startswith("disc.py: "):  # disc.py's own reason; anything else is a file it could not read
                reason = last[len("disc.py: "):].replace(" Set KFF_SKIP_VERIFY=1 to continue with another revision.", "")
            else:
                reason = "not a readable PS2 disc image (.cue, .bin or .iso)"
            say(f"wrong-input game {reason}")
            fail("This is not the Kung Fu Fighting prototype disc (USA, 2001-04-30): " + reason)
    elif not os.path.isfile(os.path.join(disc_dir, "disc.txt")):
        fail("No disc yet: pick your Kung Fu Fighting disc image (--game).")
    progress(0.08, "Disc checked")

    # FFmpeg: the folder given, else the one used last time, else one the release ships in third_party/ffmpeg.
    ffmpeg = a.ffmpeg or record.get("ffmpeg") or os.path.join(ROOT, "third_party", "ffmpeg")
    if not os.path.isfile(os.path.join(ffmpeg, "include", "libavcodec", "avcodec.h")):
        if a.ffmpeg:
            say("wrong-input ffmpeg no include\\libavcodec\\avcodec.h in this folder: pick an FFmpeg shared dev build")
        fail("Missing: an FFmpeg shared development build (include, lib and bin folders) for the game's movies.")
    ffmpeg = os.path.abspath(ffmpeg)

    stamp = sources_hash(disc_dir)
    exe = os.path.join(build_dir, "kff-recomp.exe" if os.name == "nt" else "kff-recomp")
    if os.path.isfile(exe) and record.get("built") == stamp and record.get("ffmpeg") == ffmpeg:
        progress(1, "Already built")
        return

    # 2. The toolchain.
    progress(0.09, "Finding the compiler")
    env, cxx, cc = toolchain()
    jobs = int(os.environ.get("KFF_JOBS") or max(1, ram_bytes() // (4 << 30)))

    # 3. Configure and build (the generated C++ is large: jobs capped by RAM).
    defs = [f"-DCMAKE_CXX_COMPILER={cxx}", "-DCMAKE_BUILD_TYPE=Release", "-DKFF_APP=ON",
            f"-DKFF_DISC_DIR={disc_dir}", f"-DKFF_FFMPEG_ROOT={ffmpeg}",
            f"-DKFF_ENGINE_DIR={os.path.join(ROOT, 'ps2recomp')}"]
    if cc:
        defs.append(f"-DCMAKE_C_COMPILER={cc}")
    for name, folder in (("SDL3", "sdl3"), ("IMGUI", "imgui")):
        vendored = os.path.join(ROOT, "third_party", folder)
        if os.path.isdir(vendored):
            defs.append(f"-DFETCHCONTENT_SOURCE_DIR_{name}={vendored}")
    os.makedirs(build_dir, exist_ok=True)
    progress(0.10, "Preparing the build")
    run_build(["cmake", "-S", ROOT, "-B", build_dir, "-G", "Ninja"] + defs, env, 0.10, 0.12, "Preparing the build")
    run_build(["cmake", "--build", build_dir, "--target", "kff-recomp", "-j", str(jobs)], env, 0.12, 0.99,
              f"Building ({jobs} jobs)")
    if not os.path.isfile(exe):
        fail("The build finished without making kff-recomp.exe.")
    record.update(built=stamp, ffmpeg=ffmpeg)
    with open(record_path, "w", encoding="utf-8") as f:
        json.dump(record, f, indent=2)
    progress(1, "Built")


if __name__ == "__main__":
    main()
