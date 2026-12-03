#!/usr/bin/env python3
"""Build and run kernel_test.cpp with the exact flags the library build uses.

usage: build_kernel_test.py <ninja-build-dir> <work-dir> [test-source.cpp (default kernel_test.cpp)] [library-source-file (default TComRdCost.cpp)]

Takes the compile command ninja uses for TComRdCost.cpp (so defines, include paths and -m32/-arch flags match),
swaps in kernel_test.cpp, links against the built libTLibCommon.a and runs the result.
Exit status: 0 = all checks passed, non-zero = failure or build problem.
"""
import os
import shlex
import subprocess
import sys

build_dir, work = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
here = os.path.dirname(os.path.abspath(__file__))
test_src = os.path.join(here, sys.argv[3] if len(sys.argv) > 3 else "kernel_test.cpp")
lib_src = sys.argv[4] if len(sys.argv) > 4 else "TComRdCost.cpp"      # whose compile command supplies the flags
name = os.path.splitext(os.path.basename(test_src))[0]
obj, exe = os.path.join(work, name + ".o"), os.path.join(work, name)

cmds = subprocess.run(["ninja", "-C", build_dir, "-t", "commands", "TLibCommon"],
                      capture_output=True, text=True, check=True).stdout.splitlines()
cmd = next((c for c in cmds if "/" + lib_src in c and " -c " in c), None)
if cmd is None:
    sys.exit("no compile command for " + lib_src + " found in " + build_dir)

tok = shlex.split(cmd)
if tok[0] == "ccache":
    tok = tok[1:]
out, i = [], 0
while i < len(tok):
    t = tok[i]
    if t in ("-MT", "-MF", "-MQ"):
        i += 2
        continue
    if t in ("-MD", "-MMD", "-Werror"):
        i += 1
        continue
    if t == "-o":
        out += ["-o", obj]
        i += 2
        continue
    if t == "-c":
        out += ["-c", test_src]
        i += 2
        continue
    out.append(t)
    i += 1

# flags that must also reach the linker (word size / architecture / OpenMP)
link = []
for j, t in enumerate(out):
    if t in ("-m32", "-m64"):
        link.append(t)
    elif t == "-fopenmp" and out[j - 1] != "-Xclang":    # Apple clang spells it "-Xclang -fopenmp"
        link.append(t)
    elif t == "-arch":
        link += ["-arch", out[j + 1]]
    elif t == "-Xclang" and out[j + 1] == "-fopenmp":
        link += ["-Xclang", "-fopenmp"]

lib = subprocess.run(["find", os.path.dirname(build_dir), "-name", "libTLibCommon.a", "-not", "-path", "*/CMakeFiles/*"],
                     capture_output=True, text=True).stdout.split()
lib = sorted(lib, key=os.path.getmtime)[-1:]    # newest one
if not lib:
    sys.exit("libTLibCommon.a not found; build the TLibCommon target first")

os.makedirs(work, exist_ok=True)
subprocess.run(out, check=True)
subprocess.run([out[0]] + link + [obj, lib[0], "-o", exe], check=True)
sys.exit(subprocess.run([exe]).returncode)
