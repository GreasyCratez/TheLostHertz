#!/usr/bin/env python3
"""The Lost Hertz: the desktop VST2 (Ableton, Reaper, ...) with its MPC skin editor.

    python tools/build_desktop.py

The plugin links the Opus codec, so this script builds libopus for this computer (cached in build/opus-native,
shared with build_all.py) and then runs the SDK's normal desktop build with it:

    python <sdk>/tools/build.py "plugins/The Lost Hertz" --target desktop

which handles the skin editor, Plugin Skins, Content/ and (macOS) signing. tools/desktop_all.py in the SDK calls
this file instead of build.py for this project. Output: build/desktop/The Lost Hertz/ (Windows) or
build/desktop/The Lost Hertz.vst (macOS, this CPU only, because libopus is built for this CPU).
"""
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_all  # noqa: E402  (OPUS, PROJ, SDK, find_zig, build_opus)


def main():
    os.makedirs(build_all.BUILD, exist_ok=True)
    zig = build_all.find_zig()
    lib = build_all.build_opus(zig, "native")
    env = dict(os.environ)
    env["MPC_DESKTOP_CXXFLAGS"] = "-I" + os.path.join(build_all.OPUS, "include")
    env["MPC_DESKTOP_LIBS"] = lib
    if "ZIG" not in env and len(zig) == 1:
        env["ZIG"] = zig[0]
    argv = [sys.executable, os.path.join(build_all.SDK, "tools", "build.py"), build_all.PROJ, "--target", "desktop"]
    argv += sys.argv[1:]
    return subprocess.call(argv, env=env)


if __name__ == "__main__":
    sys.exit(main())
