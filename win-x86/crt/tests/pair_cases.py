#!/usr/bin/env python3
"""pair_cases.cpp as a DLL for 32-bit Windows, made with clang and lld-link.

  pair_cases.py OUT.dll

It imports from msvcr100 and msvcp100 what is in their export lists (win-x86/crt/wine/*.names), and from kernel32. So it
has nothing the game doesn't ask for, and runs with Microsoft's pair as with Wine's. Exit 3, and a line that says so, when
this system has no lld-link, or a clang that can't build for Windows.
"""
import os
import re
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "../wine"))
import exports  # noqa: E402

TARGET = ["--target=i686-pc-windows-msvc19.20", "-fms-compatibility-version=16.00", "-fms-extensions"]
KERNEL32 = {"GetStdHandle", "WriteFile", "RaiseException"}


def run(*cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        sys.exit("pair_cases.py: %s\n%s" % (" ".join(cmd), r.stdout + r.stderr))
    return r.stdout


def as_visual_cxx(text):
    """clang's assembly with the frames' handlers named as Visual C++ names them, on the stack: the recompiler knows the
    frames, and where a catch or an __except block goes on, by these pushes (xlat/x86_32.py: cxx_scopes, seh_scopes)."""
    handlers = len(re.findall(r"\$\"?___ehhandler\$", text))
    text, a = re.subn(r"\tmovl\t(\$\"?___ehhandler\$\S+), (\S*\(%e\w\w\))", r"\tpushl\t\1\n\tpopl\t\2", text)
    text, b = re.subn(r"\tmovl\t(\$\S*L__ehtable\$\S+), (%e[abcd]x)\n(?=\tmovl\t___security_cookie)",
                      r"\tpushl\t$-2\n\tpushl\t\1\n\tpushl\t$__except_handler4\n\tleal\t4(%esp), %esp\n\tpopl\t\2\n"
                      r"\tleal\t4(%esp), %esp\n", text)
    if not a or a != handlers or b != text.count("$__except_handler4, "):
        sys.exit("pair_cases.py: this clang names a frame's handler in another way")
    return text


def undefined(obj):
    """The symbols that a COFF object asks for."""
    with open(obj, "rb") as f:
        d = f.read()
    table, n = struct.unpack_from("<II", d, 8)
    strings, k = table + 18 * n, 0
    while k < n:
        at = table + 18 * k
        section, kind, more = struct.unpack_from("<h2xBB", d, at + 12)
        if section == 0 and kind == 2:       # an external one with no section
            long_name = d[at:at + 4] == bytes(4)
            start = strings + struct.unpack_from("<I", d, at + 4)[0] if long_name else at
            yield d[start:d.index(b"\0", start) if long_name else at + 8].rstrip(b"\0").decode()
        k += 1 + more


def imports(obj):
    """What the object asks for, by the DLL that has it: {dll: [name in its export table]}."""
    lists = {d + ".dll": set(exports.names(os.path.join(HERE, "../wine", d + ".names"))) for d in ("msvcr100", "msvcp100")}
    lists["kernel32.dll"] = KERNEL32
    out = {d: [] for d in lists}
    for s in sorted({s[6:] if s.startswith("__imp_") else s for s in undefined(obj)}):
        name = s if s.startswith("?") else s[1:]      # (a C name has an underscore before it)
        dll = next((d for d in lists if name in lists[d]), None)
        if dll is None:
            sys.exit("pair_cases.py: %s is in no export list" % name)
        out[dll].append(name)
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = os.path.abspath(sys.argv[1])
    try:
        for tool in (["clang++", *TARGET, "-c", "-x", "assembler", os.devnull, "-o", os.devnull], ["lld-link", "--version"]):
            subprocess.run(tool, check=True, capture_output=True)
    except (OSError, subprocess.CalledProcessError):
        print("no lld-link, or no clang that builds for 32-bit Windows")
        sys.exit(3)
    with tempfile.TemporaryDirectory() as d:
        ll, asm, obj = (os.path.join(d, "cases" + e) for e in (".ll", ".s", ".obj"))
        run("clang++", *TARGET, "-std=c++14", "-O1", "-frtti", "-fexceptions", "-fcxx-exceptions", "-fno-threadsafe-statics",
            "-fno-builtin", "-nostdinc", "-w", "-S", "-emit-llvm", os.path.join(HERE, "pair_cases.cpp"), "-o", ll)
        # A __try's handler is _except_handler4, as in the game: clang declares and names the older one, and builds the
        # other's frames when the name is that
        with open(ll) as f:
            text = re.sub(r"(?m)^declare .*@_except_handler3\(.*\n", "", f.read())
        with open(ll, "w") as f:
            f.write(text.replace("_except_handler3", "_except_handler4"))
        run("clang++", *TARGET, "-O1", "-w", "-mllvm", "-trap-unreachable", "-S", ll, "-o", asm)
        with open(asm) as f:
            text = as_visual_cxx(f.read())
        with open(asm, "w") as f:
            f.write(text)
        run("clang++", *TARGET, "-c", asm, "-o", obj)
        libs = []
        for dll, names in imports(obj).items():
            lib = os.path.join(d, dll[:-4])
            with open(lib + ".def", "w") as f:
                f.write("LIBRARY %s\nEXPORTS\n%s" % (dll, "".join('  "%s"\n' % n for n in names)))
            run("lld-link", "/lib", "/machine:x86", "/def:" + lib + ".def", "/out:" + lib + ".lib")
            libs.append(lib + ".lib")
        run("lld-link", "/dll", "/machine:x86", "/entry:start@12", "/base:0x70000000", "/safeseh:no", "/timestamp:0",
            "/out:" + out, obj, *libs)
        for extra in (".lib", ".exp"):
            if os.path.exists(out[:-4] + extra):
                os.remove(out[:-4] + extra)


if __name__ == "__main__":
    main()
