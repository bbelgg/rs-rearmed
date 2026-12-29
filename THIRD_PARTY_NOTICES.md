# Third-party notices

RS Re-ARMed's own code is under the MIT licence ([LICENSE](LICENSE)). The components below are bundled
in this repo or downloaded and built by it, and keep their own licences. No game code or assets are
included.

| Component | Version | Origin | Licence | In this repo |
|---|---|---|---|---|
| Lua + LNUM patch | Lua 5.1.4, LNUM `lua514-lnum-20090417` | https://www.lua.org/ftp/lua-5.1.4.tar.gz, http://lua-users.org/wiki/LnumPatch | MIT | `shims/game/third_party/lua-5.1.4-lnum` |
| libpng | 1.5.13 (altered) | https://github.com/pnggroup/libpng, tag v1.5.13 | libpng licence | `shims/game/third_party/libpng-1.5.13` |
| libjpeg | IJG 8d (15-Jan-2012) | https://www.ijg.org/files/jpegsrc.v8d.tar.gz | IJG licence | `shims/game/third_party/jpeg-8d` |
| LZMA SDK (the Linux build only) | 26.06 | https://github.com/ip7z/7zip, release 26.06, `lzma2606.7z` | public domain | `shims/game/third_party/lzma-26.06`: the LZMA and LZMA2 decoders' files, unchanged, and one made from them |
| FFmpeg + Bink 2 decoder patch | FFmpeg 7.1.2 | https://ffmpeg.org/releases/ffmpeg-7.1.2.tar.xz (downloaded at build time) | LGPL-2.1-or-later | `shims/bink/build-ffmpeg.sh`, `shims/bink/third_party/ffmpeg-bink2.patch`, `shims/bink/third_party/ffmpeg-bink2-exact.patch` |
| Wine, its C runtime alone (in no package: for a developer's build that compares with it; not released) | 11.0 | https://dl.winehq.org/wine/source/11.0/wine-11.0.tar.xz (downloaded at build time) | LGPL-2.1-or-later; its mathematics is musl's (MIT), and a few helpers are GCC's (GPL-3.0 with the GCC Runtime Library Exception) | `win-x86/crt/wine`, with our patch, `wine-11.0-lp.patch` |
| SDL 3 (the Linux package only) | 3.4.20 in the AppImage's build container, the build system's elsewhere | https://libsdl.org | zlib licence | not in this repo: `linux/install/Containerfile` builds it from its release source (checked against its SHA-256), and `make -C linux appdir` copies `libSDL3.so.0` into the packaged Linux build, unchanged |
| AppImage runtime (the Linux AppImage only) | type2-runtime release `20251108` | https://github.com/AppImage/type2-runtime | MIT; it contains musl libc (MIT), libfuse 3.15.0 (LGPL-2.1), squashfuse 0.5.2 (BSD-2-Clause), zstd 1.5.6 (BSD-3-Clause), zlib 1.3.1 (zlib licence) and mimalloc (MIT), each under its own licence | not in this repo: `linux/install/appimage.sh` downloads it (checked against its SHA-256) and puts it in front of the AppImage, unchanged |
| Tremor, the low-memory branch (altered) | commit `89a7534` (2019-08-09) | https://gitlab.xiph.org/xiph/tremor | BSD-3-Clause | `shims/game/src/ak_vorbis.c`, made from its `codebook.c`, `floor1.c`, `res012.c`, `mapping0.c`, `mdct.c` and `dsp.c`; in the Linux builds only |
| Kiss FFT (the Linux builds only) | 131.2.0 | https://github.com/mborgerding/kissfft, tag 131.2.0 | BSD-3-Clause | `shims/game/third_party/kissfft-131.2.0`: the library's own files, unchanged |
| PFFFT (the Linux build only) | commit `67a4a6a` (2026-10-16) | https://bitbucket.org/jpommier/pffft | FFTPACK licence (BSD-style) | `linux/third_party/pffft`, unchanged |
| libpng (the Linux build only) | 1.6.59 | https://www.libpng.org, `libpng-1.6.59.tar.gz` (downloaded at build time) | PNG Reference Library License version 2 | not in this repo: `linux/pictures/build-pictures.sh` downloads it (checked against the SHA-256 its project publishes) and builds it unchanged into the Linux programs |
| libjpeg-turbo (the Linux build only) | 3.2.2 | https://github.com/libjpeg-turbo/libjpeg-turbo, release 3.2.2 (downloaded at build time) | IJG licence | not in this repo: the same script, against the SHA-256 of the file its project signed, unchanged |
| zlib-ng (the Linux build only) | 2.3.3 | https://github.com/zlib-ng/zlib-ng, tag 2.3.3 (downloaded at build time) | zlib licence | not in this repo: `linux/zlib/build-zlib-ng.sh` downloads it (checked against its SHA-256) and builds it unchanged into the Linux program |
| rs-mac-fixes (behaviour only) | commit `2a05c31` | https://github.com/glebb/rs-mac-fixes | MIT; no upstream code is included | `tools/ws7/recomp/overrides/mods/mods.c`, `mods_shared.c` beside it, `win-x86/shims/win32_overrides.c` |
| RSMods (behaviour only: the Direct Connect, Enumerate and Exit Game menu entries) | — | https://github.com/Lovrom8/RSMods | upstream has no licence file; no upstream code or resources are included | `tools/play-native/cache_overlay.py`, `shims/steam/src/enumerate.h` |
| RSBypass (behaviour only) | — | https://github.com/aik002/RSBypass | upstream has no licence file; no upstream code is included | `tools/ws7/recomp/overrides/mods/mods.c`, `win-x86/shims/win32_overrides.c` |

## Lua 5.1.4 + LNUM

Copyright (C) 1994-2008 Lua.org, PUC-Rio. MIT licence; full text in
`shims/game/third_party/lua-5.1.4-lnum/COPYRIGHT`. The LNUM patch (integer number mode, by Asko
Kauppi) is included as `lua514-lnum-20090417.patch` and applied to the sources. It is distributed
under the same MIT terms as Lua. Only the library sources are included (no `lua.c`/`luac.c`/`print.c`).

Our changes are marked `RS:` in the source (`luaconf.h`, `luaconf_internal.h`, `llex.c`, `lstrlib.c`,
`ltable.c`). They are the game's buffer and identifier sizes, x86 conversion semantics for out-of-range doubles,
and a bounds fix for large negative 64-bit table keys.

## libpng 1.5.13

Copyright (c) 1998-2012 Glenn Randers-Pehrson, (c) 1996-1997 Andreas Dilger, (c) 1995-1996 Guy Eric
Schalnat, Group 42, Inc. libpng licence; full text in `shims/game/third_party/libpng-1.5.13/LICENSE`
and `png.h`.

**This is an altered version**, not the original libpng distribution. It contains only the library
sources, uses `scripts/pnglibconf.h.prebuilt` as `pnglibconf.h`, and is built with `-include math.h`
for macOS.

## libjpeg 8d

This software is based in part on the work of the Independent JPEG Group.

Copyright (C) 1991-2012, Thomas G. Lane, Guido Vollbeding. IJG licence: see "LEGAL ISSUES" in
`shims/game/third_party/jpeg-8d/README`. Only the library sources are included, with `jmemnobs.c`
and `jconfig.txt` as `jconfig.h`.

## LZMA SDK 26.06 (the Linux build)

"LZMA SDK is written and placed in the public domain by Igor Pavlov." Only the files of its LZMA and LZMA2 decoders are
included (`C`, `Asm`), unchanged, from the release's `lzma2606.7z` (SHA-256
`1d9da340870b12712e9068be178a4436fbad785486b62aed6e2aa88ea1e3bb65`, as GitHub gives it). They unpack the games' 7-Zip
archives in the Linux build. The Mac, iPhone and iPad builds do not use them.

`LzmaDecOpt-x86_64.S` beside them is not the SDK's: it is its `Asm/x86/LzmaDecOpt.asm` in GNU syntax, made by
`x86_64.py` with the assembler JWasm (https://github.com/Baron-von-Riedesel/JWasm), which is no part of it.

## SDL 3 (the Linux package)

Copyright (C) Sam Lantinga. zlib licence (https://www.libsdl.org/license.php). SDL is not stored in this repo,
and its source is not altered. The Linux build links the build system's SDL 3 dynamically, for the window, the
keyboard and the mouse (`linux/src/shell.c`). The packaged build (`make -C linux appdir`, the AppImage) carries a
copy of that library beside the program, for systems that have none. The Mac and Learn & Play builds do not use
it.

An AppImage with the Android app's parts (`ANDROID_PARTS`) also carries SDL 3's Android build, unchanged, in the app.

## The NDK's C++ library (the Android app)

`libc++_shared.so` in the Android app is the NDK's (LLVM, https://libcxx.llvm.org): Apache License 2.0 with LLVM
exceptions. It is not in this repo. The app's parts in an AppImage (`ANDROID_PARTS`) have a copy, unchanged. The NDK
itself is in no package: the installer downloads it from Google for the player, who accepts Google's licence first.

## glslang and the Vulkan Memory Allocator (the Linux AppImage's Vulkan renderer)

`libRSVulkan.so` has both compiled in. Neither is stored in this repo: `linux/install/Containerfile` takes a fixed
release of each, checked against its SHA-256, and a package with the renderer has their licences in its `licenses`
folder. glslang 16.7.0 (https://github.com/KhronosGroup/glslang): 3-clause and 2-clause BSD, MIT, Apache 2.0, and a
generated parser under the GPL with Bison's exception. The Vulkan Memory Allocator 3.5.0
(https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator): MIT, Copyright (c) 2017-2026 Advanced Micro
Devices, Inc. Vulkan's own headers are used to build it, and none of them is in the result.

## AppImage runtime (the Linux AppImage)

Copyright (c) 2004-23 probonopd. MIT licence (https://github.com/AppImage/type2-runtime/blob/main/LICENSE; that
project lists the libraries its build includes). It is not stored in this repo, and is not altered.
`linux/install/appimage.sh` downloads a fixed release, checked against its SHA-256. appimagetool puts it in front of
the AppImage, as the part that mounts the image and starts the program. appimagetool itself is used only to make the
AppImage, and is not part of it.

The runtime is one static program, with code from these in it, each under its own licence:

| Part | Version | Licence |
|---|---|---|
| musl libc | Alpine Linux's, as the runtime's build has it | MIT (https://git.musl-libc.org/cgit/musl/tree/COPYRIGHT) |
| libfuse | 3.15.0, with the runtime's patch to its `mount.c` | LGPL-2.1 (https://github.com/libfuse/libfuse/blob/master/LGPL2.txt) |
| squashfuse | 0.5.2 | BSD-2-Clause (https://github.com/vasi/squashfuse/blob/master/LICENSE) |
| zstd | 1.5.6 | BSD-3-Clause (https://github.com/facebook/zstd/blob/dev/LICENSE) |
| zlib | 1.3.1 | zlib licence (https://zlib.net/zlib_license.html) |
| mimalloc | Alpine Linux's, as the runtime's build has it | MIT (https://github.com/microsoft/mimalloc/blob/main/LICENSE) |

The runtime's release tag (https://github.com/AppImage/type2-runtime/tree/20251108) has its source and the build that
makes it. Its `scripts/common/install-dependencies.sh` downloads libfuse and squashfuse, each checked against its
SHA-256, and applies `patches/libfuse/mount.c.diff`. The rest are Alpine Linux's packages.
`RS_Re-ARMed-<version>-x86_64.AppImage --appimage-help` prints the runtime's own list of them, which leaves out
mimalloc.

## PFFFT (the Linux build)

Copyright (c) 2013 Julien Pommier, based on FFTPACKv4 by Paul Swarztrauber (NCAR, 1985). `pffft.c` and `pffft.h` are in
`linux/third_party/pffft`, unchanged. The Linux build compiles them into both its programs: the Mac game's, where the
Darwin layer does vDSP's FFT with them (`linux/darwin/dw_accelerate.c`), and Learn & Play's, for its note detection
(`win-x86/shims/win32_spectrum.c`). The AppImage carries this file. The builds for the Mac, iPhone and iPad do not use
it. Its licence, as the source gives it:

```
Copyright (c) 2004 the University Corporation for Atmospheric
Research ("UCAR"). All rights reserved. Developed by NCAR's
Computational and Information Systems Laboratory, UCAR,
www.cisl.ucar.edu.

Redistribution and use of the Software in source and binary forms,
with or without modification, is permitted provided that the
following conditions are met:

- Neither the names of NCAR's Computational and Information Systems
Laboratory, the University Corporation for Atmospheric Research,
nor the names of its sponsors or contributors may be used to
endorse or promote products derived from this Software without
specific prior written permission.

- Redistributions of source code must retain the above copyright
notices, this list of conditions, and the disclaimer below.

- Redistributions in binary form must reproduce the above copyright
notice, this list of conditions, and the disclaimer below in the
documentation and/or other materials provided with the
distribution.

THIS SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING, BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE CONTRIBUTORS OR COPYRIGHT
HOLDERS BE LIABLE FOR ANY CLAIM, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES OR OTHER LIABILITY, WHETHER IN AN
ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS WITH THE
SOFTWARE.
```

## libpng 1.6.59 and libjpeg-turbo 3.2.2 (the Linux build)

Neither is stored in this repo, and neither is altered. `linux/pictures/build-pictures.sh` downloads their releases,
checks them, and builds them into one static library, which both games' Linux programs link in the place of the games'
own copies. The AppImage carries this file. The builds for the Mac, iPhone and iPad use the older ones above.

libpng, under the PNG Reference Library License version 2:

```
 * Copyright (c) 1995-2026 The PNG Reference Library Authors.
 * Copyright (c) 2018-2026 Cosmin Truta.
 * Copyright (c) 2000-2002, 2004, 2006-2018 Glenn Randers-Pehrson.
 * Copyright (c) 1996-1997 Andreas Dilger.
 * Copyright (c) 1995-1996 Guy Eric Schalnat, Group 42, Inc.

The software is supplied "as is", without warranty of any kind,
express or implied, including, without limitation, the warranties
of merchantability, fitness for a particular purpose, title, and
non-infringement.  In no event shall the Copyright owners, or
anyone distributing the software, be liable for any damages or
other liability, whether in contract, tort or otherwise, arising
from, out of, or in connection with the software, or the use or
other dealings in the software, even if advised of the possibility
of such damage.

Permission is hereby granted to use, copy, modify, and distribute
this software, or portions hereof, for any purpose, without fee,
subject to the following restrictions:

 1. The origin of this software must not be misrepresented; you
    must not claim that you wrote the original software.  If you
    use this software in a product, an acknowledgment in the product
    documentation would be appreciated, but is not required.

 2. Altered source versions must be plainly marked as such, and must
    not be misrepresented as being the original software.

 3. This Copyright notice may not be removed or altered from any
    source or altered source distribution.
```

libjpeg-turbo: this software is based in part on the work of the Independent JPEG Group. Its library with libjpeg's
interface is under the IJG licence ("LEGAL ISSUES" in its `README.ijg`): copyright (C) 1991-2020, Thomas G. Lane, Guido
Vollbeding, with the changes of the libjpeg-turbo project, copyright (C) 2009-2026 D. R. Commander and others. Its
TurboJPEG interface, its programs and its vector code are not built.

## Tremor

`shims/game/src/ak_vorbis.c`, the Vorbis decoder of both games on Linux, is made from Tremor, the Xiph.Org Foundation's
integer Ogg Vorbis decoder (its low-memory branch). **It is altered**: floating point, Wwise's packing, and checks for
damaged files. The format of Wwise's codebooks is as ww2ogg documents it; no code of ww2ogg is included. Tremor's
licence:

```
Copyright (c) 2002, Xiph.org Foundation

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

- Redistributions of source code must retain the above copyright
notice, this list of conditions and the following disclaimer.

- Redistributions in binary form must reproduce the above copyright
notice, this list of conditions and the following disclaimer in the
documentation and/or other materials provided with the distribution.

- Neither the name of the Xiph.org Foundation nor the names of its
contributors may be used to endorse or promote products derived from
this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE FOUNDATION
OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## Kiss FFT 131.2.0

Copyright (c) 2003-2010 Mark Borgerding. All rights reserved. BSD 3-clause licence; full text in
`shims/game/third_party/kissfft-131.2.0/LICENSES/BSD-3-Clause`. Unchanged: the complex and the real transform
(`kiss_fft.c`, `kiss_fftr.c` and their headers), without its other files. It is the sound engine's FFT in both games on
Linux.

## zlib-ng (the Linux build)

zlib-ng 2.3.3, (C) 1995-2024 Jean-loup Gailly and Mark Adler, and the zlib-ng contributors. zlib licence. It is not
stored in this repo, and is not altered. `linux/zlib/build-zlib-ng.sh` downloads its release, checked against its
SHA-256, and builds it as a static library that the Linux program links. The library has zlib's interface, with its
names prefixed `rs_z_` by zlib-ng's own configure option. It answers the zlib functions of the Mac game and of Learn &
Play. The builds for the Mac, iPhone and iPad do not use it. Its licence:

```
(C) 1995-2024 Jean-loup Gailly and Mark Adler

This software is provided 'as-is', without any express or implied
warranty. In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.

2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.

3. This notice may not be removed or altered from any source distribution.
```

## FFmpeg 7.1.2 + Bink 2 decoder

FFmpeg is not stored in this repo. `shims/bink/build-ffmpeg.sh` downloads the 7.1.2 release tarball
(SHA-256 pinned in the script) and applies two patches from `shims/bink/third_party`. It then builds a
minimal static FFmpeg: the Bink demuxer and the Bink and Bink 2 decoders only, with no GPL or non-free parts enabled.

- `ffmpeg-bink2.patch` is the unmerged ffmpeg-devel Bink 2 decoder (Copyright (c) 2014 Konstantin Shishkov,
  (c) 2019 Paul B Mahol), in the revision pinned by https://github.com/procrastinine/maclauncher for FFmpeg 7.1.2. Its
  code tables are also in `shims/bink/test/make_bk2.py`, which makes videos for the tests and is in no package.
- `ffmpeg-bink2-exact.patch` is this project's, under FFmpeg's licence too.

Licence: GNU Lesser General Public License, version 2.1 or later,
https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html. The AppImage carries its text, FFmpeg's own `COPYING.LGPLv2.1`,
in `usr/share/rs-rearmed/`.

FFmpeg is linked only into the Bink shim, a separate dynamic library: `libBink2Macx64.dylib` in the Mac edition, and
`libRSBink.so` in the Linux AppImage, which plays both games' videos with it. Nothing else links FFmpeg.

**You can replace it.** Edit `build-ffmpeg.sh` or a patch, or point the script at an FFmpeg of your own.

- On the Mac, rebuild the `bink2` target, and replace the dylib.
- On Linux, `make -C linux bink` makes `build/linux/libRSBink.so`. Unpack the AppImage with `--appimage-extract`,
  replace `squashfs-root/usr/lib/rs-rearmed/libRSBink.so`, and start `squashfs-root/AppRun`. A game built on the PC has
  a copy beside its program: Learn & Play in `~/.local/share/rs-rearmed/learn-play/image/`, the Mac game on arm64 in
  `~/.local/share/rs-rearmed/image/`. A start from that AppImage puts the new one there.

**Its source** is offered where the AppImage is. A release has FFmpeg's `ffmpeg-7.1.2.tar.xz` and the two patches beside
the AppImages (`tools/release/linux.sh`); the script and the shim's own source are this repository's. A Mac app is built
from source on the player's Mac, which downloads FFmpeg's itself.

Learn & Play on the Mac doesn't use FFmpeg: that build translates the game's own `bink2w32.dll`, RAD Game Tools'
library. On Linux each game's own library plays the videos only when a developer asks for it (`RS_NATIVE_BINK=0`,
`LP_NATIVE_BINK=0`), from the player's copy of the game. Neither the AppImage nor this repository has RAD's libraries in
it.

## Wine 11.0's C runtime

(not released) No package of this project has it: Learn & Play's C runtime on Linux is this project's own
(`win-x86/shims/win32_crtown.c`). To compare that with another, `win-x86/crt/wine/make.sh` makes `msvcr100.dll` and
`msvcp100.dll` from Wine's source, as this project's patch changes it, and translates them to C. A developer's build
with `LP_CRT` has that, compiled, with the two DLLs in it: `usr/lib/rs-rearmed/learn-play/lp-crt.o` of its AppImage.
Wine is not stored in this repo, but for the lines of it that the patch shows and changes. None of it was copied into
this project's own code. What follows is for who makes such a build and hands it out.

Copyright (c) 1993-2026 the Wine project authors. Licence: GNU Lesser General Public License, version 2.1 or later,
https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html. `wine-11.0-lp.patch` is this project's, under the same licence. Each
file it changes says so, with the date. The mathematics is musl's, Copyright (c) 2005-2020 Rich Felker, et al., under the
MIT licence.

Such an AppImage has these licences' texts in `usr/share/rs-rearmed/wine-c-runtime/`, and so has `lp-crt.tar.xz`, the
file that the maker makes.

**Its source** has to be offered where such an AppImage is: Wine's `wine-11.0.tar.xz`, which the maker leaves in
`build/crt`, `wine-11.0-lp.patch` and `lp-crt.tar.xz`, and the scripts, which are this repository's. A release's script
(`tools/release/linux.sh`) refuses an AppImage that has it.

**It can be replaced**, as the program is linked on the player's PC ([how](win-x86/crt/wine/README.md#put-your-own-in)).

## rs-mac-fixes

https://github.com/glebb/rs-mac-fixes (MIT, commit `2a05c31`). Its fixes are reimplemented as native
overrides in `tools/ws7/recomp/overrides/mods/mods.c`, and for Learn & Play in `win-x86/shims/win32_overrides.c`.
What both share is in `mods_shared.c`, beside the first. No upstream code is included. Credit for the original goes to
its authors.

## RSBypass

The RSBypass parts of `tools/ws7/recomp/overrides/mods/mods.c` and `win-x86/shims/win32_overrides.c` are an
independent reimplementation of the behaviour of RSBypass by aik002 (https://github.com/aik002/RSBypass), which
lets custom songs load. Credit for the original goes to aik002. Upstream has no licence file, and no upstream code is
included. It is on by default (`RS_MODS_BYPASS=0` turns it off).

## Not bundled

Installed from PyPI into the build's own virtualenv, and not part of what is built:

- Capstone (the recompiler);
- CMake and Ninja (the Mac build);
- Pillow, numpy and etcpak (`tools/loadscreen`);
- Unicorn and pefile (Learn & Play's offline unpacker).

Read from the user's own files at build time, and never stored here: Microsoft's DLLs and the game's `bink2w32.dll`
(Learn & Play on the Mac).

The system's own, which the Linux edition uses and does not carry:

- Python 3, with PyGObject and GTK 3 for the installer's window;
- EGL and OpenGL (`libEGL`, `libGL`, from Mesa or NVIDIA's driver);
- PipeWire's, PulseAudio's, JACK's and ALSA's libraries, and D-Bus's;
- the C++ library (libstdc++) and glibc's vector maths (libmvec);
- the `openssl` program;
- FUSE, with which the AppImage mounts itself;
- where they are installed, MangoHud and `zenity` (or `kdialog`).

## Trademarks

Not affiliated with or endorsed by Ubisoft. Rocksmith is a trademark of Ubisoft. Other names are
trademarks of their respective owners and are used only to describe compatibility.
