#!/usr/bin/env python3
"""The Mac game's Android app, from the owner's own copy of it to an APK and the files that go with it, in one command, on
x86-64 Linux:

    build_mac.py [--home DIR] [--build DIR] [--ndk DIR] [--sdk DIR] [--jdk DIR] [--sdl DIR] [--key DIR] [--jobs N] [--test]
    build_mac.py --parts DIR --ndk DIR [...]    and    build_mac.py --make-parts DIR [...]

Learn & Play's build (build_lp.py, which says what each step and each switch is) with this game in it: its code image
translated, compiled for arm64 and linked by the Linux edition's own build (linux/install/mac_build_linux.py) with the NDK as
its compiler, its video library (RAD's Bink) with it. The two apps are side by side on a device, each with its own files.

--home   the Mac game as the Linux edition's setup installed it (default ~/.local/share/rs-rearmed): it is only read, except
         that the signing key is made in its android/ the first time (--key: another folder, such as Learn & Play's: one key
         will do for both apps)
--build  the build folder (default $RS_BUILD_DIR/android/mac, else build/android/mac). In its out/: mac.apk and files/
--py     a Python with capstone (default: one made in the build folder, with the package downloaded once)
"""
import os
import shlex
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_lp as b  # noqa: E402
import mac_build_linux as mbl  # noqa: E402  (linux/install's, which build_lp.py puts on the path)
import rs_lp  # noqa: E402


class Mac(b.Edition):
    id, name = "mac", "Mac game"
    label = "RS Re-ARMed Mac"
    target = "android-mac"
    host = "mac-game"
    host_files = mbl.HOST_FILES + (mbl.PROTOS,)
    link_with = ("libRSOpenGL.so", "libSDL3.so", "libc++_shared.so")
    libs = ("libRSBink.so", "libCg.so", "libsteam_api.so", "libc++_shared.so")
    # (the game's own code was never given a pointer with a tag in its top byte, which Android's malloc makes on arm64)
    manifest = 's/<application /&android:allowNativeHeapPointerTagging="false" /'

    def check(self, a):
        for f in (mbl_image(a), os.path.join(a.home, "game")):
            if not os.path.exists(f):
                b.fail("%s: not there. The build takes the Mac game from an install of it: the Linux edition's setup makes it "
                       "(docs/linux/INSTALL.md); --home names its folder" % f)

    def game(self, a, host):
        work = os.path.join(a.build, "game")
        mac_host = os.path.join(host, self.host)
        image = mbl_image(a)
        bink = os.path.join(a.home, "image", "libBink2Macx64.dylib")  # (without it: no videos)
        bink = bink if os.path.isfile(bink) else None
        program = os.path.join(work, "out", mbl.EXE)
        files = {"image/" + os.path.basename(f): f for f in (image, bink) if f}
        tools = b.ndk_bin(a.ndk)
        cc = "%s/clang --target=aarch64-linux-android%d -fsigned-char" % (shlex.quote(tools), b.API)
        root = b.ROOT
        if a.parts:  # (the AppImage is at another path at each start, and the build's own keys and commands name the tools' paths)
            root = os.path.join(a.build, "kit")
            b.lbl.copy_kit(root, b.ROOT, kit=mbl.KIT)
        kit = sorted(p for g in mbl.KIT for p in b.glob.glob(os.path.join(root, g)))
        step = b.Step(a.build, "game", b.digest([os.path.join(mac_host, f) for f in self.host_files] +
                                                [image, bink or "", os.path.join(host, "libRSOpenGL.so"), mbl.__file__] + kit, cc), [program])
        if step.done():
            b.say("The game: up to date")
            return program, files
        step.start()
        py = a.py or rs_lp.python_env(a.build, b.PROGRESS, wheels=[w for w in rs_lp.WHEELS if w[0] == "capstone"])
        b.say("The game, translated for arm64")
        try:
            mbl.Build(image, mac_host, work, py, jobs=a.jobs or mbl.default_jobs(mbl.lp_build_at(root), "clang"), say=b.say, bink=bink, root=root, progress=b.PROGRESS,
                      env=dict(os.environ, CC=cc, AR=os.path.join(tools, "llvm-ar"))).build()
        except (mbl.BuildError, rs_lp.rsi().Failure) as e:
            b.fail(str(e))
        mbl.clean(work)
        step.end()
        return program, files


def mbl_image(a):
    return os.path.join(a.home, "image", "Rocksmith2014_x64_decrypted")


if __name__ == "__main__":
    sys.exit(b.main(ed=Mac(), doc=__doc__))
