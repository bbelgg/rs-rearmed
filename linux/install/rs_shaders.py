#!/usr/bin/env python3
"""The games' shaders for the Vulkan renderer (being built, not released), from the player's own game files.

The renderer makes a pipeline from a pair of shaders before the game draws with it, so that no frame waits for one
(shims/opengl/src/vk/vk_ready.c). It knows which pairs and states the games use, and needs the shaders themselves. A
start with Vulkan chosen takes them out of the game once, in three seconds or less, into one file in the renderer's
cache folder; later starts find it there. It is made again when the game's files or this version change. Without it the
game runs as well, and stutters more the first time a screen comes up.

The steps are the Mac's (tools/metal/make-corpus.sh, docs/mac/METAL.md "Shader translation"):
  the Mac game      Scaleform's shaders are in the game's image (extract_scaleform.py). The Cg programs of static.psarc
                    (extract_corpus.py) become GLSL by our Cg library (cg_corpus_load)
  Learn & Play      Direct3D bytecode in the image and in static.psarc, made GLSL by our Direct3D layer (lp_shaders)

  rs_shaders.py mac|learn-play --image FILE --game DIR --host DIR --out FILE     by hand
"""
import argparse
import glob
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HEAD = b"RSVKGLSL1\n"
FILE = "shaders.glsl"        # what vk_ready.c reads
STAMP = "shaders.made-from"  # beside it
VULKAN = "libRSVulkan.so"
# What the steps are made of, by their paths in the repository, which an AppImage's share/rs-rearmed keeps
PARTS = {
    "mac": ("tools/metal/extract_scaleform.py", "shims/cg/tools/extract_corpus.py", "tools/psarc_extract.py"),
    "learn-play": ("win-x86/shaders/programs.tsv", "tools/psarc_extract.py"),
}
PROGRAMS = {"mac": "cg_corpus_load", "learn-play": "lp_shaders"}  # beside the game's program


def root():
    """The folder PARTS are in: a package's share/rs-rearmed, else the repository."""
    return HERE if os.path.isdir(os.path.join(HERE, "tools")) else os.path.join(HERE, "..", "..")


def chosen(env, home):
    """Vulkan is what a start of HOME draws with, as the program decides it (linux/src/renderer.c)."""
    v = env.get("RS_GL_BACKEND", "").strip().lower()
    if v in ("vulkan", "gl", "opengl"):
        return v == "vulkan"
    try:
        with open(os.path.join(home, "renderer"), encoding="utf-8", errors="replace") as f:
            return f.readline().strip().lower() == "vulkan"
    except OSError:
        return False


def cache_dir(env, home):
    """The renderer's (vk_cache.c), or None when it keeps nothing."""
    if env.get("RS_METAL_CACHE") == "0":
        return None
    return env.get("RS_METAL_CACHE_DIR") or os.path.join(home, "cache", "vulkan")


def stamp(edition, image, game, host):
    """What the file is made from: the tools, by their contents, and the game's two files, by size and time."""
    h = hashlib.sha256()
    for path in [os.path.join(root(), p) for p in PARTS[edition]] + [os.path.abspath(__file__),
                                                                   os.path.join(host, PROGRAMS[edition])]:
        with open(path, "rb") as f:
            h.update(hashlib.sha256(f.read()).digest())
    for path in (image, os.path.join(game, "static.psarc")):
        s = os.stat(path)
        h.update(b"%d %d" % (s.st_size, int(s.st_mtime)))
    return h.hexdigest()


def tool(*argv, fails=False, **env):
    r = subprocess.run([str(a) for a in argv], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                       env=dict(os.environ, **env), timeout=300)
    if r.returncode and not fails:
        raise OSError("%s ended with %d: %s" % (os.path.basename(str(argv[0] if len(argv) < 3 else argv[2])), r.returncode,
                                                r.stdout.decode(errors="replace").strip()[-300:]))


def sources(edition, image, game, host, work):
    """(b"v" or b"f", the shader's file) for each, in WORK."""
    here, program = root(), os.path.join(host, PROGRAMS[edition])
    if edition == "mac":
        flat, cg, glsl = (os.path.join(work, d) for d in ("scaleform", "cg", "glsl"))
        tool(sys.executable, "-I", os.path.join(here, "tools/metal/extract_scaleform.py"), image, flat)
        tool(sys.executable, "-I", os.path.join(here, "shims/cg/tools/extract_corpus.py"), "--game", game, "--out", cg)
        # (a program that NVIDIA's own runtime refuses is refused here too, and the tool's status says so)
        tool(program, "--dump-glsl", glsl, *sorted(glob.glob(os.path.join(cg, "corpus", "*.?po"))), fails=True,
             RS_GL_BACKEND="gl", SDL_VIDEODRIVER="offscreen")
        return ([(b"v", p) for p in sorted(glob.glob(os.path.join(flat, "*_vs.glsl")))] +
                [(b"f", p) for p in sorted(glob.glob(os.path.join(flat, "*_fs.glsl")))] +
                [(b"v", p) for p in sorted(glob.glob(os.path.join(glsl, "*.vert")))] +
                [(b"f", p) for p in sorted(glob.glob(os.path.join(glsl, "*.frag")))])
    static, glsl = os.path.join(work, "static"), os.path.join(work, "glsl")
    tool(sys.executable, "-I", os.path.join(here, "tools/psarc_extract.py"), os.path.join(game, "static.psarc"), static,
         "--match", "shaders/")
    tool(program, os.path.join(here, "win-x86/shaders/programs.tsv"), glsl, image,
         *sorted(glob.glob(os.path.join(static, "shaders/dx9/*")) + glob.glob(os.path.join(static, "shaders/generated/*"))))
    return ([(b"v", p) for p in sorted(glob.glob(os.path.join(glsl, "*.vert")))] +
            [(b"f", p) for p in sorted(glob.glob(os.path.join(glsl, "*.frag")))])


def make(edition, image, game, host, out):
    """OUT, whole or not at all; how many shaders are in it."""
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    work = tempfile.mkdtemp(prefix="rs-shaders-")
    try:
        found = sources(edition, image, game, host, work)
        if len(found) < 50:
            raise OSError("only %d shaders were found in the game's files" % len(found))
        with open(out + ".new", "wb") as f:
            f.write(HEAD)
            for kind, path in found:
                with open(path, "rb") as g:
                    text = g.read().rstrip(b"\0")
                f.write(b"%s %d\n%s\n" % (kind, len(text), text))
        os.replace(out + ".new", out)
        return len(found)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def before_start(env, home, edition, image, game, host, say=None):
    """What a start does: the shaders, when Vulkan is chosen and they aren't there as this version and these files give
    them. HOME: where the edition's renderer file is (Learn & Play's: learn-play/). HOST: the folder of this build's programs.
    SAY is called when it will take a moment. A note, or None. Never fails a start."""
    try:
        cache = cache_dir(env, home)
        if not cache or not host or not chosen(env, home) or not os.path.isfile(os.path.join(host, VULKAN)):
            return None
        want, path = stamp(edition, image, game, host), os.path.join(cache, FILE)
        try:
            with open(os.path.join(cache, STAMP), encoding="utf-8", errors="replace") as f:
                if f.read().strip() == want and os.path.isfile(path):
                    return None
        except OSError:
            pass
        if say:
            say()
        n = make(edition, image, game, host, path)
        with open(os.path.join(cache, STAMP), "w") as f:
            f.write(want + "\n")
        return "[rs-gl] %d shaders taken from the game's files for the Vulkan renderer" % n
    except (OSError, subprocess.SubprocessError) as e:
        return "[rs-gl] the game's shaders were not taken from its files, so new screens stutter more with Vulkan: %s" % e


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("edition", choices=sorted(PARTS))
    for a in ("--image", "--game", "--host", "--out"):
        ap.add_argument(a, required=True)
    a = ap.parse_args()
    print("%d shaders" % make(a.edition, a.image, a.game, a.host, a.out))


if __name__ == "__main__":
    main()
