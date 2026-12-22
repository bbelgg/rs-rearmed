#!/usr/bin/env python3
"""Tests of sigs.py, the thunks' prototypes from clang's AST: what Apple's clang prints, read as before, and what a
newer clang prints and arm64 Linux's types, read too. No game, no SDK.

  python3 -I tools/ws7/recomp/thunks/test_sigs.py

The AST lines below are as the two compilers print them. The cases that run clang (a header-free source, for
arm64 Linux and for the Mac's arm64) skip when there is no clang, or none that knows the target.
"""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sigs  # noqa: E402

# Apple's clang (the Mac's thunks): records end at `definition`, size_t is a typedef, va_list is a char *
APPLE = """\
|-TypedefDecl 0x1 <<invalid sloc>> <invalid sloc> implicit __builtin_va_list 'char *'
|-TypedefDecl 0x2 <sys/_types.h:1:1, col:23> col:23 __darwin_size_t 'unsigned long'
|-TypedefDecl 0x3 <sys/_types/_size_t.h:1:1, col:25> col:25 size_t '__darwin_size_t':'unsigned long'
|-FunctionDecl 0x4 <string.h:1:1, col:30> col:8 strlen 'size_t (const char *)'
| `-ParmVarDecl 0x5 <col:15, col:27> col:27 __s 'const char *'
|-FunctionDecl 0x6 <stdio.h:1:1, col:60> col:6 vsnprintf 'int (char *, size_t, const char *, va_list)'
| |-ParmVarDecl 0x7 <col:16> col:22 __str 'char *'
| |-ParmVarDecl 0x8 <col:28> col:34 __size 'size_t':'unsigned long'
| |-ParmVarDecl 0x9 <col:40> col:52 __format 'const char *'
| `-ParmVarDecl 0xa <col:60> col:60 'va_list':'char *'
|-RecordDecl 0xb <t.c:1:1, line:3:1> line:1:8 struct dw_float2 definition
| |-FieldDecl 0xc <line:2:3, col:9> col:9 x 'float'
| `-FieldDecl 0xd <col:3, col:12> col:12 y 'float'
|-FunctionDecl 0xe <line:4:1, col:31> col:18 sincos2 'struct dw_float2 (float)'
| `-ParmVarDecl 0xf <col:26> col:31 'float'
|-TypedefDecl 0x10 <line:5:1, col:15> col:15 referenced dw_v4f '__attribute__((__vector_size__(4 * sizeof(float)))) float'
| `-VectorType 0x11 '__attribute__((__vector_size__(4 * sizeof(float)))) float' 4
|-FunctionDecl 0x12 <line:6:1, col:19> col:8 vcos4 'dw_v4f (dw_v4f)'
| `-ParmVarDecl 0x13 <col:11, col:18> col:18 a 'dw_v4f':'__attribute__((__vector_size__(4 * sizeof(float)))) float'
|-FunctionDecl 0x14 <line:7:1, col:51> col:5 listen 'int (unsigned int, int (*)(unsigned int, void *), void *)'
| |-ParmVarDecl 0x15 <col:11> col:23 'unsigned int'
| |-ParmVarDecl 0x16 <col:25> col:30 'int (*)(unsigned int, void *)'
| `-ParmVarDecl 0x17 <col:45> col:51 'void *'
|-RecordDecl 0x18 <line:8:9, col:29> col:9 struct definition
| |-FieldDecl 0x19 <col:18, col:23> col:23 location 'long'
| `-FieldDecl 0x1a <col:18, col:26> col:26 length 'long'
|-TypedefDecl 0x1b <col:1, col:31> col:31 referenced range 'struct range':'range'
`-FunctionDecl 0x1c <line:9:1, col:20> col:6 take 'void (range)'
  `-ParmVarDecl 0x1d <col:11> col:17 r 'range':'range'
"""

# clang 23 for aarch64-linux-gnu: the implicit builtins' __size_t, records with their linkage, va_list a struct
NEWER = """\
|-TypedefDecl 0x1 <<invalid sloc>> <invalid sloc> implicit referenced __builtin_va_list 'struct __va_list'
| `-RecordType 0x2 'struct __va_list' canonical
|-FunctionDecl 0x3 <string.h:407:15> col:15 implicit strlen '__size_t (const char *)' extern external-linkage
| `-ParmVarDecl 0x4 <<invalid sloc>> <invalid sloc> 'const char *'
|-FunctionDecl 0x5 prev 0x3 <col:1, col:76> string.h:407:15 strlen '__size_t (const char *)' extern external-linkage
| `-ParmVarDecl 0x6 <col:23, col:35> col:35 __s 'const char *'
|-FunctionDecl 0x7 <line:382:12> col:12 implicit vsnprintf 'int (char *restrict, __size_t, const char *restrict, __builtin_va_list)' extern external-linkage
| |-ParmVarDecl 0x8 <<invalid sloc>> <invalid sloc> 'char *restrict'
| |-ParmVarDecl 0x9 <<invalid sloc>> <invalid sloc> '__size_t':'unsigned long'
| |-ParmVarDecl 0xa <<invalid sloc>> <invalid sloc> 'const char *restrict _Nonnull':'const char *restrict'
| `-ParmVarDecl 0xb <<invalid sloc>> <invalid sloc> '__builtin_va_list':'struct __va_list'
|-FunctionDecl 0xc <line:9:1, col:23> col:11 pdiff '__ptrdiff_t (__ptrdiff_t)' external-linkage
| `-ParmVarDecl 0xd <col:14> col:23 '__ptrdiff_t':'long'
|-RecordDecl 0xe <t.c:5:1, col:32> col:8 struct dw_float2 definition external-linkage
| |-FieldDecl 0xf <col:21, col:27> col:27 x 'float'
| `-FieldDecl 0x10 <col:21, col:30> col:30 y 'float'
|-FunctionDecl 0x11 <line:6:1, col:31> col:18 sincos2 'struct dw_float2 (float)' external-linkage
| `-ParmVarDecl 0x12 <col:26> col:31 'float'
|-TypedefDecl 0x13 <line:7:1, col:15> col:15 referenced dw_v4f '__attribute__((__vector_size__(4 * sizeof(float)))) float'
| `-VectorType 0x14 '__attribute__((__vector_size__(4 * sizeof(float)))) float' 4
|-FunctionDecl 0x15 <line:8:1, col:19> col:8 vcos4 'dw_v4f (dw_v4f)' external-linkage
| `-ParmVarDecl 0x16 <col:11, col:18> col:18 a 'dw_v4f':'__attribute__((__vector_size__(4 * sizeof(float)))) float'
|-FunctionDecl 0x17 <line:11:1, col:51> col:5 listen 'int (unsigned int, listener_proc, void *)' external-linkage
| |-ParmVarDecl 0x18 <col:11> col:23 'unsigned int'
| |-ParmVarDecl 0x19 <col:25> col:30 'listener_proc':'int (*)(unsigned int, void *)'
| `-ParmVarDecl 0x1a <col:45> col:51 'void *'
|-RecordDecl 0x1b <line:12:9, col:29> col:9 struct definition external-linkage
| |-FieldDecl 0x1c <col:18, col:23> col:23 location 'long'
| `-FieldDecl 0x1d <col:18, col:26> col:26 length 'long'
|-TypedefDecl 0x1e <col:1, col:31> col:31 referenced range 'struct range' external-linkage
| `-RecordType 0x1f 'struct range' owns_tag struct
|   `-Record 0x1b <col:9, col:29>
`-FunctionDecl 0x20 <line:13:1, col:20> col:6 take 'void (range)' external-linkage
  `-ParmVarDecl 0x21 <col:11> col:17 r 'range':'struct range'
"""

# The same declarations as C, for the runs of clang: no header, so no sysroot or SDK is needed
SOURCE = """\
typedef __SIZE_TYPE__ size_t;
size_t strlen(const char *);
int vsnprintf(char *, size_t, const char *, __builtin_va_list);
struct dw_float2 { float x, y; };
struct dw_float2 sincos2(float);
typedef float dw_v4f __attribute__((vector_size(16)));
dw_v4f vcos4(dw_v4f);
typedef int (*listener_proc)(unsigned, void *);
int listen(unsigned, listener_proc, void *);
typedef struct { long location, length; } range;
void take(range r);
"""

U64 = dict(kind="int", bits=64, signed=False)


def kinds(P, name):
    p = P.proto(name)
    return P.classify(p["ret"]), [P.classify(t) for t in p["params"]]


class Common:
    """What both compilers' output gives (P: the Protos read)."""
    linux = False

    def test_strlen(self):
        ret, params = kinds(self.P, "strlen")
        self.assertEqual(ret, U64)
        self.assertEqual([k["kind"] for k in params], ["ptr"])

    def test_vsnprintf(self):
        ret, params = kinds(self.P, "vsnprintf")
        self.assertEqual(ret, dict(kind="int", bits=32, signed=True))
        self.assertEqual([k["kind"] for k in params], ["ptr", "int", "ptr", "ptr"])
        self.assertEqual(params[1], U64)
        # (Darwin's va_list is a char *: gen_thunks.py knows it by its sugar, va_list)
        self.assertEqual(params[3].get("va"), self.linux)

    def test_va_list_as_an_older_clang_names_it(self):
        # (clang 14, Ubuntu 22.04's, which makes the AppImage's prototype file: AAPCS64's std::__va_list)
        self.assertEqual(self.P.classify("struct std::__va_list"), dict(kind="ptr", va=True))

    def test_record(self):
        ret, params = kinds(self.P, "sincos2")
        self.assertEqual(ret["kind"], "agg")
        self.assertEqual((ret["size"], ret["align"], ret["cls"]), (8, 4, (1, 1, 0)))
        self.assertEqual(params, [dict(kind="f32")])

    def test_vector(self):
        # the Darwin layer's dw_v4f (vcosf, vpowf): a vector in and out, not an aggregate
        ret, params = kinds(self.P, "vcos4")
        self.assertEqual(ret, dict(kind="vec128"))
        self.assertEqual(params, [dict(kind="vec128")])

    def test_callback(self):
        ret, params = kinds(self.P, "listen")
        self.assertEqual([k["kind"] for k in params], ["int", "fnptr", "ptr"])

    def test_unnamed_record(self):
        # typedef struct {...} Name (the Darwin layer's cf_range, CFStringGetBytes's): passed by value, a layout
        ret, params = kinds(self.P, "take")
        self.assertEqual(ret, dict(kind="void"))
        self.assertEqual(params[0]["kind"], "agg")
        self.assertEqual((params[0]["size"], params[0]["align"], params[0]["cls"]), (16, 8, (2, 0, 0)))


class AppleAST(Common, unittest.TestCase):
    def setUp(self):
        self.P = sigs.Protos()
        self.P.add_ast(APPLE.splitlines(), "sdk")

    def test_records(self):
        self.assertEqual(self.P.records["struct dw_float2"]["fields"], [("x", "float", False), ("y", "float", False)])


class NewerAST(Common, unittest.TestCase):
    linux = True

    def setUp(self):
        self.P = sigs.Protos()
        self.P.add_ast(NEWER.splitlines(), "sdk")

    def test_records(self):
        self.assertEqual(self.P.records["struct dw_float2"]["fields"], [("x", "float", False), ("y", "float", False)])

    def test_ptrdiff(self):
        ret, params = kinds(self.P, "pdiff")
        self.assertEqual(ret, dict(kind="int", bits=64, signed=True))
        self.assertEqual(params, [dict(kind="int", bits=64, signed=True)])


class Compiler(unittest.TestCase):
    def test_environment(self):
        env = dict(os.environ)
        try:
            os.environ["RC_SIGS_CLANG"] = "clang-23 -fsigned-char"
            os.environ["RC_SIGS_FLAGS"] = "--target=aarch64-linux-gnu '--sysroot=/a b'"
            P = sigs.Protos()
            self.assertEqual(P.clang, ["clang-23", "-fsigned-char"])
            self.assertEqual(P.flags, ["--target=aarch64-linux-gnu", "--sysroot=/a b"])
            P = sigs.Protos(clang=["cc"], flags=[])
            self.assertEqual((P.clang, P.flags), (["cc"], []))
            del os.environ["RC_SIGS_CLANG"], os.environ["RC_SIGS_FLAGS"]
            P = sigs.Protos()
            self.assertEqual((P.clang, P.flags), (["clang"], []))
        finally:
            os.environ.clear()
            os.environ.update(env)


def clang_for(target):
    """The Protos of SOURCE as clang reads it for TARGET, or a reason to skip."""
    clang = os.environ.get("RC_SIGS_CLANG") or "clang"
    if not shutil.which(clang.split()[0]):
        return None, "no " + clang
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "t.c")
        with open(src, "w") as f:
            f.write(SOURCE)
        P = sigs.Protos(flags=["--target=" + target])
        err = P.add_source(src, [], "t", lang="c")
        if "error" in err:
            return None, "clang for %s: %s" % (target, err.strip().splitlines()[0])
    return P, None


class ClangLinux(Common, unittest.TestCase):
    linux = True

    def setUp(self):
        self.P, why = clang_for("aarch64-linux-gnu")
        if not self.P:
            self.skipTest(why)


class ClangMac(Common, unittest.TestCase):
    def setUp(self):
        self.P, why = clang_for("arm64-apple-macos11")
        if not self.P:
            self.skipTest(why)


if __name__ == "__main__":
    unittest.main()
