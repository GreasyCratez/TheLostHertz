#!/usr/bin/env python3
"""The Lost Hertz: test, build and check everything with Akai's MPC Plugin SDK.

    python tools/build_all.py           engine tests, native build, program sweep, skin + previews, arm32 + arm64,
                                        validate, host_sim, zip
    python tools/build_all.py test      engine tests only (the same as python tools/run_tests.py)
    python tools/build_all.py bench     build and run the CPU benchmark (tools/bench.cpp) on this computer
    python tools/build_all.py --clean   delete build/ first (the Opus objects are cached there)

The plugin links the Opus codec (C, in third_party/opus), so this script compiles it itself, with the compiler
(Zig), targets and flags that the SDK documents in docs/building.md, and then uses the SDK's own tools:

    host_sim      parameter dump (build/params.json) and the MPC host's load / audio / state tests
    validate.py   checks the finished folder the way the MPC reads it
    package.py    the shareable zip in dist/

Needs Python 3 with Pillow (for the skin previews). Zig is taken from $ZIG, PATH, or <sdk>/.sdk-tools/zigenv
(the SDK's tools/build.py installs it there on first use). The project lives in <sdk>/plugins/The Lost Hertz; set
MPC_SDK=/path/to/mpc-plugin-builder-sdk to build it from anywhere else. Works on Windows, macOS and Linux.
"""
import concurrent.futures
import hashlib
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
OPUS = os.path.join(PROJ, "third_party", "opus")
BUILD = os.path.join(PROJ, "build")
SOURCE = os.path.join(PROJ, "src", "TheLostHertz.cpp")
NAME = "The Lost Hertz"
SLUG = "the-lost-hertz"
OPUS_VERSION = "1.5.2"

IS_WINDOWS = os.name == "nt"
IS_MAC = sys.platform == "darwin"

# name: (zig target, zig cpu, plugin.json key), exactly as in the SDK's docs/building.md
ARM_TARGETS = {
    "arm32": ("arm-linux-gnueabihf.2.31", "cortex_a17", "file32"),
    "arm64": ("aarch64-linux-gnu.2.31", "cortex_a55", "file64"),
}

# The SDK's flags, with two changes: -O3 instead of -O2 (the FFT loops vectorise) and -fno-math-errno
# (sqrt compiles to one instruction on Linux).
CXX_FLAGS = ["-std=c++17", "-O3", "-fPIC", "-shared", "-DNDEBUG",
             "-fvisibility=hidden", "-fvisibility-inlines-hidden",
             "-ffunction-sections", "-fdata-sections", "-fno-math-errno", "-Wall", "-Wextra"]

# Opus: floating point, portable C (no intrinsics, no assembly), no deep-learning extensions.
OPUS_FLAGS = ["-std=gnu99", "-O3", "-DNDEBUG", "-fPIC", "-fvisibility=hidden", "-ffunction-sections", "-fdata-sections",
              "-fno-math-errno", "-w",
              "-DOPUS_BUILD", "-DVAR_ARRAYS", "-DDISABLE_DEBUG_FLOAT", "-DHAVE_LRINT", "-DHAVE_LRINTF",
              '-DPACKAGE_VERSION="%s"' % OPUS_VERSION]
OPUS_INCLUDES = ["include", "celt", "silk", os.path.join("silk", "float"), "."]


def log(msg=""):
    print(msg, flush=True)


def run(argv, check=True, show=False):
    p = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    out = p.stdout.decode("utf-8", "replace")
    if p.returncode != 0 and check:
        log(out.rstrip())
        sys.exit("FAILED (exit %d): %s ..." % (p.returncode, " ".join(argv[:8])))
    if show and out.strip():
        log(out.rstrip())
    return p.returncode, out


def find_zig():
    candidates = []
    if os.environ.get("ZIG"):
        z = os.environ["ZIG"]
        candidates.append([z, "-m", "ziglang"] if os.path.basename(z).lower().startswith("python") else [z])
    if shutil.which("zig"):
        candidates.append([shutil.which("zig")])
    venv = os.path.join(SDK, ".sdk-tools", "zigenv")
    for py in (os.path.join(venv, "Scripts", "python.exe"), os.path.join(venv, "bin", "python")):
        if os.path.isfile(py):
            candidates.append([py, "-m", "ziglang"])
    for argv in candidates:
        code, out = run(argv + ["version"], check=False)
        if code == 0:
            log("  zig %s" % out.strip())
            return argv
    sys.exit("zig not found. Run the SDK's  python tools/build.py  once (it installs zig into .sdk-tools/zigenv), "
             "or set ZIG=/path/to/zig.")


def native_target():
    """zig flags for this computer. On Windows, the GNU ABI (as the SDK's build.py uses)."""
    if IS_WINDOWS:
        return ["-target", "x86_64-windows-gnu"]
    return []


def target_flags(target):
    if target == "native":
        return native_target()
    zig_target, zig_cpu, _ = ARM_TARGETS[target]
    return ["-target", zig_target, "-mcpu=" + zig_cpu]


def build_opus(zig, target):
    """Static libopus for one target, from the sources listed in third_party/opus/SOURCES.txt. Cached in build/."""
    out_dir = os.path.join(BUILD, "opus-" + target)
    lib = os.path.join(out_dir, "libopus.a")
    with open(os.path.join(OPUS, "SOURCES.txt"), encoding="utf-8") as fh:
        sources = [line.strip() for line in fh if line.strip()]
    flags = OPUS_FLAGS + ["-I" + os.path.join(OPUS, d) for d in OPUS_INCLUDES] + target_flags(target)
    stamp = hashlib.sha1(json.dumps([flags, zig]).encode()).hexdigest()
    stamp_file = os.path.join(out_dir, "flags.sha1")
    newest = max(os.path.getmtime(os.path.join(OPUS, s)) for s in sources)
    if (os.path.isfile(lib) and os.path.getmtime(lib) >= newest and os.path.isfile(stamp_file)
            and open(stamp_file).read() == stamp):
        log("  opus %s (%s): up to date" % (OPUS_VERSION, target))
        return lib
    os.makedirs(out_dir, exist_ok=True)
    log("  opus %s (%s): compiling %d files ..." % (OPUS_VERSION, target, len(sources)))

    def compile_one(src):
        obj = os.path.join(out_dir, src.replace("/", "_")[:-2] + ".o")
        argv = zig + ["cc"] + flags + ["-c", os.path.join(OPUS, src), "-o", obj]
        p = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return src, obj, p.returncode, p.stdout.decode("utf-8", "replace")

    objs = []
    jobs = int(os.environ.get("BUILD_JOBS") or 0) or os.cpu_count() or 4   # BUILD_JOBS=2 when memory is short
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        for src, obj, code, out in pool.map(compile_one, sources):
            if code != 0:
                log(out.rstrip())
                sys.exit("FAILED: opus %s for %s" % (src, target))
            objs.append(obj)
    if os.path.isfile(lib):
        os.remove(lib)
    run(zig + ["ar", "rcs", lib] + objs)
    with open(stamp_file, "w") as fh:
        fh.write(stamp)
    return lib


def includes():
    return ["-I" + os.path.join(SDK, "framework"), "-I" + os.path.join(PROJ, "src"), "-I" + os.path.join(OPUS, "include")]


def exe_name(base):
    return base + (".exe" if IS_WINDOWS else "")


def run_engine_tests(zig):
    log("== engine tests (tests/engine_test.cpp)")
    lib = build_opus(zig, "native")
    exe = os.path.join(BUILD, "tests", exe_name("engine_test"))
    os.makedirs(os.path.dirname(exe), exist_ok=True)
    run(zig + ["c++", "-std=c++17", "-O2", "-fno-math-errno", "-Wall", "-Wextra"] + includes() + native_target()
        + ["-o", exe, os.path.join(PROJ, "tests", "engine_test.cpp"), lib], show=True)
    code, out = run([exe], check=False)
    log(out.rstrip())
    if code != 0:
        sys.exit("FAILED: engine tests")


def run_program_sweep(zig, native_lib):
    """tests/program_sweep.cpp: loads the native plugin library and renders every factory program."""
    log("== program sweep (tests/program_sweep.cpp, the real plugin library)")
    exe = os.path.join(BUILD, "tests", exe_name("program_sweep"))
    os.makedirs(os.path.dirname(exe), exist_ok=True)
    run(zig + ["c++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-I" + os.path.join(SDK, "framework")] + native_target()
        + ["-o", exe, os.path.join(PROJ, "tests", "program_sweep.cpp")]
        + ([] if IS_WINDOWS else ["-ldl"]), show=True)
    code, out = run([exe, native_lib], check=False)
    log(out.rstrip())
    if code != 0:
        sys.exit("FAILED: program sweep")


def run_bench(zig):
    lib = build_opus(zig, "native")
    exe = os.path.join(BUILD, "tests", exe_name("bench"))
    os.makedirs(os.path.dirname(exe), exist_ok=True)
    run(zig + ["c++", "-std=c++17", "-O3", "-DNDEBUG", "-fno-math-errno"] + includes() + native_target()
        + ["-o", exe, os.path.join(HERE, "bench.cpp"), lib], show=True)
    subprocess.call([exe] + sys.argv[2:])


def pad_version(v):
    parts = (v.split(".") + ["0", "0", "0", "0"])[:4]
    return ".".join(parts)


def main():
    if not os.path.isfile(os.path.join(SDK, "framework", "mpc_plugin.h")):
        sys.exit("No MPC Plugin SDK at %s: put this folder in <sdk>/plugins/ or set MPC_SDK." % SDK)
    args = sys.argv[1:]
    if "--clean" in args:
        shutil.rmtree(BUILD, ignore_errors=True)
        args.remove("--clean")
    os.makedirs(BUILD, exist_ok=True)
    zig = find_zig()

    if args[:1] == ["bench"]:
        run_bench(zig)
        return
    run_engine_tests(zig)
    if args[:1] == ["test"]:
        return

    with open(os.path.join(PROJ, "plugin.json"), encoding="utf-8") as fh:
        manifest = json.load(fh)
    folder = "%s - VST - %s" % (manifest["manufacturer"], manifest["name"])
    out_dir = os.path.join(BUILD, folder)
    params_json = os.path.join(BUILD, "params.json")
    host = os.path.join(SDK, ".sdk-tools", exe_name("host_sim"))
    if not os.path.isfile(host):
        sys.exit("host_sim not found at %s: run the SDK's  python tools/build.py <any project> --target native  once."
                 % host)

    # ---- native build + parameter dump ---------------------------------------------------------------
    log("== native build (parameter list for the skin, host_sim)")
    ext = ".dll" if IS_WINDOWS else (".dylib" if IS_MAC else ".so")
    native_lib = os.path.join(BUILD, "native", SLUG + ext)
    os.makedirs(os.path.dirname(native_lib), exist_ok=True)
    opus_native = build_opus(zig, "native")
    run(zig + ["c++"] + CXX_FLAGS + includes() + native_target() + ["-o", native_lib, SOURCE, opus_native], show=True)
    log("  %s" % os.path.relpath(native_lib, PROJ))
    code, out = run([host, native_lib, "dump"], check=False)
    start = out.find("{")
    try:
        params = json.loads(out[start:]) if start >= 0 else None
    except ValueError:
        params = None
    if code != 0 or params is None:
        log(out)
        sys.exit("FAILED: host_sim dump")
    with open(params_json, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(params, fh, indent=1)
        fh.write("\n")
    for key, want in (("name", manifest["name"]), ("vendor", manifest["manufacturer"]), ("uid", manifest["uid"])):
        if params.get(key) not in (None, want):
            sys.exit("FAILED: plugin.json %s %r differs from the plugin's %r" % (key, want, params.get(key)))
    log("  %d parameters, %d programs -> build/params.json" % (len(params["params"]), params.get("numPrograms", 0)))
    run_program_sweep(zig, native_lib)

    # ---- skin --------------------------------------------------------------------------------------
    log("== skin: PEDAL, HIDDEN, CODEC, DIPS, BENT (+ previews, catalog screenshot)")
    skins = os.path.join(PROJ, "skins")
    run([sys.executable, os.path.join(HERE, "make_skin.py"), params_json, skins,
         "--preview", os.path.join(PROJ, "docs", "skin-preview"),
         "--screenshot", os.path.join(PROJ, "docs", "screenshots", SLUG + ".png")], show=True)

    # ---- ARM builds --------------------------------------------------------------------------------
    log("== arm32 + arm64")
    exports = os.path.join(SDK, "tools", "exports.map")
    if os.path.isdir(out_dir):
        shutil.rmtree(out_dir)
    for target, (_, _, key) in ARM_TARGETS.items():
        lib = build_opus(zig, target)
        output = os.path.join(out_dir, manifest[key].replace("/", os.sep))
        os.makedirs(os.path.dirname(output), exist_ok=True)
        run(zig + ["c++"] + CXX_FLAGS + includes()
            + ["-Wl,--gc-sections", "-Wl,-s", "-Wl,--version-script=" + exports] + target_flags(target)
            + ["-o", output, SOURCE, lib], show=True)
        log("  %s  (%d KB)" % (manifest[key], os.path.getsize(output) // 1024))

    # ---- assemble the plugin folder ------------------------------------------------------------------
    log("== assemble \"%s\"" % folder)
    shutil.copyfile(os.path.join(PROJ, "plugin.json"), os.path.join(out_dir, "plugin.json"))
    shutil.copytree(skins, os.path.join(out_dir, "Plugin Skins"))
    shutil.copytree(os.path.join(PROJ, "Content"), os.path.join(out_dir, "Content"))
    with open(os.path.join(out_dir, "version.xml"), "w", encoding="utf-8", newline="\n") as fh:
        fh.write('<?xml version="1.0" encoding="utf-8"?>\n<plugincontent version="1.0">\n'
                 '    <version>%s</version>\n    <uiversion>0.1.0.0</uiversion>\n</plugincontent>\n'
                 % pad_version(manifest["version"]))

    # ---- validate, host_sim, zip -------------------------------------------------------------------
    log("== validate")
    code, out = run([sys.executable, os.path.join(SDK, "tools", "validate.py"), out_dir, "--params", params_json],
                    check=False)
    log(out.rstrip())
    if code != 0:
        sys.exit("FAILED: validate.py")
    log("== host_sim (the MPC host's load sequence and quirks)")
    code = subprocess.call([host, native_lib, "test", "--wav", os.path.join(BUILD, "test.wav")])
    if code != 0:
        sys.exit("FAILED: host_sim test")
    shutil.rmtree(os.path.join(PROJ, "dist"), ignore_errors=True)
    log("== package (dist/)")
    code = subprocess.call([sys.executable, os.path.join(SDK, "tools", "package.py"), PROJ,
                            "--out", os.path.join(PROJ, "dist")])
    if code != 0:
        sys.exit("FAILED: package.py")
    log("\nOutput: " + out_dir)


if __name__ == "__main__":
    main()
