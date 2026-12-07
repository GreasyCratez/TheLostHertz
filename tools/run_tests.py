#!/usr/bin/env python3
"""The Lost Hertz: build and run the DSP tests (tests/engine_test.cpp) with the SDK's zig. Exit code = the test's.

    python tools/run_tests.py

The engine links the Opus codec, so this uses tools/build_all.py's helpers, which compile Opus into build/ once and
keep it there. The engine test covers latency, every setting set at 44.1 / 48 / 96 kHz with varying block sizes, and
the BENT page: BEND down bit-identical to the stock engine, full bends finite and bounded, each bend audible.

tools/build_all.py runs the same test first, then the program sweep of the real plugin library
(tests/program_sweep.cpp), which needs the native build and so lives in build_all.py only.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_all  # noqa: E402


def main():
    if not os.path.isfile(os.path.join(build_all.SDK, "framework", "mpc_plugin.h")):
        sys.exit("No MPC Plugin SDK at %s: put this folder in <sdk>/plugins/ or set MPC_SDK." % build_all.SDK)
    os.makedirs(build_all.BUILD, exist_ok=True)
    build_all.run_engine_tests(build_all.find_zig())


if __name__ == "__main__":
    main()
