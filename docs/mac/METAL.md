# The Metal renderer

The game draws through `libRSOpenGL` (`shims/opengl`), RS Re-ARMed's own GL layer. It runs the game's
OpenGL on Metal by default, or on Apple's OpenGL, which stays a choice and the automatic fallback. The
Windows port's Direct3D 9 layer draws through the same library
([Windows design](../windows/DESIGN.md#direct3d-9)).

Why: Apple's OpenGL has been deprecated since macOS 10.14 and nothing else implements legacy GL 2.1 with ARB
programs on Metal, so the port carries its own backend. Metal also uses a little less CPU per frame, follows
displays faster than 60 Hz and allows Retina rendering. Interfaces named here are fixed; change them only
together with every user. How to choose the renderer as a user: [INSTALL.md](INSTALL.md#renderer).

## What the game needs from GL

- One `NSOpenGLContext`, legacy 2.1 profile, 24-bit colour, 16-bit depth, 8-bit stencil, double buffered,
  created by the shell (`shims/platform/src/rsp_shell.m`).
- 107 GL/CGL imports (`shims/opengl/game-gl-imports.txt`). Fixed-function leftovers: `glAlphaFunc` /
  `GL_ALPHA_TEST` every frame, `glPolygonMode`.
- Two renderers: the engine (Gamebryo) through Cg, with precompiled ARB vertex and fragment programs that
  the Cg shim (`shims/cg`) translates to GLSL on Metal; the UI (Scaleform GFx 4.2's GL HAL) with GLSL 1.20
  shaders built at run time.
- DXT1/3/5 textures, BGRA, FBOs and renderbuffers, instancing.

## Layers

```
 game (recompiled, Scaleform GL HAL, Gamebryo)   Cg shim (glsl backend)   shell (rsp_shell.m)   mods
          \__________________ gl* / CGL* ________________/                    |            |
                                   |                                    rs_gfx_* API   rs_overlay_* (executable)
                            libRSOpenGL.dylib  ── rsgl.c wrappers: rs_impl_<name> per entry point
                              /                         \
             RS_GL_BACKEND=gl                    RS_GL_BACKEND=metal (default)
             system OpenGL.framework             src/metal/: rsmtl_<name> implementations
                                                 src/msl/:   GLSL 1.20 -> MSL (offline corpus + runtime fallback)
```

- **One entry-point table.** `libRSOpenGL` wraps the union of the game's 107 imports
  (`game-gl-imports.txt`) and the extra functions the Cg shim, the shell and the overlay call
  (`extra-gl-imports.txt`). Everything goes through `rs_impl_<name>`. With `RS_GL_BACKEND=metal`
  `rs_impl_<name> = rsmtl_<name>`. The generator emits a weak `rsmtl_<name>` for every entry point that
  logs `unimplemented <name>` once and returns 0; a strong definition in `src/metal/` replaces it. The
  backend is chosen once, at load, and `rs_gfx_backend()` reports it: Metal unless `RS_GL_BACKEND` is
  `gl` (or `opengl`). The spy (`libglspy`) always wraps the system framework.
- The Cg shim links `libRSOpenGL` instead of `OpenGL.framework`, so its calls take the same path. On Metal
  (asked from `rs_gfx_backend()`, not from the environment) the Cg shim always uses its `glsl` backend:
  ARB programs never reach the Metal core.
- Every gl/CGL name any client of `libRSOpenGL` calls must be in one of the two lists: a missing one still
  links through the re-exported system framework and on Metal would run Apple's GL with no context. The
  test `opengl.table.clients` (`shims/opengl/tools/check-gl-clients.py`) checks the imports of every built client.
- Wrappers cost a flag test and a tail call; counting (`rs_gl_stats`) only with `RS_GL_LOG`,
  `RS_GL_CHECK`, `RS_GL_TRACE_DIR` or `RS_GL_STATS` set. `rs_gl_current_program()` answers the program
  `glUseProgram` last bound without a GL query; the Cg shim uses it to re-take GL after Scaleform's
  `glUseProgram(0)`. The Cg shim also records the program pairs the game linked (`cg-pairs.txt` in
  `~/Library/Caches/rs-rearmed`, `RS_CG_PAIR_CACHE`) and links them at load on later runs, so no link (and on
  Metal no compile) lands in the middle of a song.
- `CGL*` (game imports `CGLLockContext`/`CGLUnlockContext`) and `NSOpenGLContext` are only used on GL. On
  Metal the shell uses `rs_gfx_*` and `CGLLockContext` takes the context's mutex.

## Defaults and fallback

In `shims/platform/include/rsp_renderer.h`. Since `libRSOpenGL` fixes its backend when it loads (before
`main`), the app's `main()` decides first thing, before the image, the shims, the engine or a window
(`rsp_renderer_startup`, `rsp_renderer_decide`: pure, unit-tested in `platform.core`), and when the decision
differs from what `libRSOpenGL` loaded with it `execv`s its own executable with the same arguments and
`RS_GL_BACKEND` set (the same path, so the same app to Metal's shader cache). Inputs, strongest first:

1. `RS_GL_BACKEND=gl|metal`: always wins; `metal` also over the crash count.
2. Metal cannot start: no `MTLCreateSystemDefaultDevice()`, or a `libRSOpenGL` without the `rs_gfx`
   presentation (`rsp_mtl_usable`; `RS_RENDERER_TEST_NO_METAL=1` simulates it) -> OpenGL, this start only.
3. Crash count: the last two Metal sessions ended without a clean exit -> OpenGL; the setting becomes
   `opengl` (so the next starts need no count), the marker goes, `renderer-fallback.txt` explains it and
   a notification says so (`RS_RENDERER_NOTIFY=0` turns it off). Writing `metal` into the setting tries Metal
   again with a fresh count; `install.sh` also resets the count (a new build).
4. `<home>/renderer`: `metal` or `opengl` (`install.sh`'s `RS_RENDERER`, the installer's Renderer
   popup). The launcher passes `opengl` on as `RS_GL_BACKEND=gl` (no restart) and `metal` not at all (so
   the crash fallback still applies), plus `RS_NATIVE_HOME`.
5. Default: Metal.

`<home>`: `RS_NATIVE_HOME`, else the install when the app is `<home>/game/<app>` and `<home>/game-dir`
exists, else `~/Library/Caches/rs-rearmed` (builds run from elsewhere). **Session marker**: a Metal game
start (not `--warm-shaders`, `--init-only`, `--bind-only`, `--renderer-check`) writes
`<home>/metal-session` holding N, the abnormal endings in a row before it; a clean exit removes it
(`rsp_exit`, `exit()`, and SIGTERM/SIGINT/SIGHUP: a polite stop is not Metal's fault). A marker found at start
means that session crashed, hung and was force-quit, or was killed: count N + 1. A force quit can't be told
from a crash, hence the threshold of 2. A GL session neither writes nor clears it.

Late failure: `rs_gfx_create_layer` failing in `rsp_mtl_attach` (window already up) also restarts with
OpenGL (`rsp_renderer_restart_gl`: not counted as a crash); only if that exec fails does the shell abort
with a message. `--renderer-check` prints the decision and exits (a pending crash fallback is applied as by a
start).

Tests: GL-only tests set `RS_GL_BACKEND=gl` (the Cg directory adds it to every test not named
`*.metal`; `platform.overlay.<arch>`, `opengl.shim.window.*`), tests of both backends set it either way.

## Context and presentation API (`shims/opengl/src/rs_gfx.h`)

Exported by `libRSOpenGL`, implemented for both backends, used by the shell, Learn & Play's window and tests:
offscreen contexts let every test run the same GL calls on both backends and compare pixels. See the
header for the calls.

`rs_gfx_set_switch` changes four switches while the game runs, for every context: `RS_METAL_SHARPEN`, `RS_METAL_MSAA`,
`RS_METAL_ANISO` and `RS_METAL_COLORS` (the Mac edition's ADV DISPLAY SETTINGS, through the shell's `rsp_live_switch`,
which sets `RS_METAL_DRAWABLES` and `RS_METAL_HUD` on its own layer; the HUD only in a game started with it, since
enabling it costs CPU time each frame even hidden). Each is kept in an atomic the render thread
reads, so from the next frame a pass takes the new MSAA count (a twin of another count is made again, and none for
off), each texture's sampler is made again for the new anisotropy, the present sharpens by the new amount, and the
next present sets the layer's colour space. Any other switch is read once, as the process starts.

## Metal core (`shims/opengl/src/metal/`)

Objective-C (`-fobjc-arc`), one context object per `rs_gfx_context`, current per thread.

- **Names**: per-type tables GLuint → object (buffers, textures, renderbuffers, framebuffers, VAOs, shaders,
  programs). Gen/Delete/Is/Bind follow GL rules for what the game does (names created on bind are fine).
- **Buffers**: `MTLBuffer` (shared storage). Every use in a command buffer records the frame serial. A
  `glBufferSubData` / `glMapBuffer` on a buffer still in flight first renames it (new `MTLBuffer`, old
  contents copied, old one released when its command buffer completes). `glBufferData` always reallocates.
- **Textures**: `MTLTexture` per GL texture; level 0 size/format fixes the descriptor, mips allocated on
  `glGenerateMipmap` or on a non-zero level upload. DXT1/3/5 → BC1/2/3, RGBA/BGRA 8-bit, luminance/alpha via
  swizzle; `GL_R11F_G11F_B10F` is `RG11B10Float`, its pixel data converted on upload and read-back. Uploads
  into a texture still in flight go through a staging blit. Sampler state from the GL
  texture parameters → cached `MTLSamplerState`. A Metal sampler has no LOD bias: `GL_TEXTURE_LOD_BIAS`
  (the game sets -0.26 on most textures) goes to the fragment shader in buffer 2, one float per sampler
  slot, added to its implicit-level samples. Mipmapped textures with a linear filter get at least 16x
  anisotropy (`RS_METAL_ANISO=N`, 1 keeps the game's 1x to 4x): the note highway and the strings are seen at a
  shallow angle.
- **Framebuffers**: attachments → `MTLRenderPassDescriptor`, rebuilt on change. Default framebuffer = the
  context's own colour + depth/stencil textures (drawable-sized). Depth+stencil formats →
  `Depth32Float_Stencil8`.
- **MSAA** (`RS_METAL_MSAA=N`, default 4; 1 off): the game draws its 3D picture into screen-sized textures with a
  depth buffer and resolves nothing itself (it never asks GL for multisampling on this path). A pass whose colour
  and depth targets are the default framebuffer's size draws into multisampled twins of them (an `NSMapTable`
  keyed weakly by the target) and resolves into the targets as it ends (`StoreAndMultisampleResolve`; depth and
  stencil sample 0), so whatever samples them later sees the resolved picture. The twins keep their samples for
  the next pass that loads them; a pass that would load a twin that is out of date (its target was drawn to
  without it) draws without MSAA. Post effects, the smaller targets and render-to-texture are left alone.
- **A draw that samples its own target** samples a copy of it. GL and Direct3D 9 leave the result undefined, and a
  game can still count on what its graphics cards did, which is to read what was drawn to the target before the
  draw: the tuner of both games blurs the glow of the peg to turn with two draws that read the half-size texture
  they draw into. A Metal pass on an Apple GPU keeps its pixels in tile memory until it ends, so there the draw
  read the texture as the pass before left it: the last frame's blur and never this frame's picture. The glow was
  missing, and in Learn & Play at some sizes of the screen (a 1102x717 and a 1104x718 back buffer) something got
  into the texture at its right edge and spread with every frame, until the whole picture was purple. So when a
  program's sampler holds the colour target of the pass (a 2D texture of one level, drawn into whole), the pass
  ends, the target is copied to a texture kept for this, and the pass goes on with what it had, the draw sampling
  the copy (through the texture's swizzle when it has one). That is two half-size copies a frame in the tuner and
  none on the note highway; Learn & Play also draws this way about a hundred times as it starts. The log says
  `a draw samples the WxH target it draws into` the first time.
- **Programs**: `glLinkProgram` hands vertex + fragment GLSL to `rsmsl_translate` (`src/msl/msl_xlat.h`)
  and keeps the reflection (attributes, uniforms, samplers), so status, locations and `glUniform*` work at
  once; the MSL compile (`newLibraryWithSource:`, 0.1–0.5 s cold) goes to a compile pool (CPUs − 2 worker
  threads, 2 to 8, `RS_MTL_COMPILE_THREADS`; programs with the same MSL share one compile). The first draw with
  the program waits for its library, or compiles it itself if no worker has started it; while a draw waits for
  a library or pipeline a pool worker is building, that worker's QoS is raised to the waiter's, as a worker
  runs at utility when warming or throttled and a condition variable hands no priority on. The link reports
  success when the translation succeeded and the MSL is not already known to fail: the Cg shim (and
  Scaleform) query `GL_LINK_STATUS` right after every link, so waiting there would serialise the compiles
  again. A compile that fails later unlinks the program at its first draw or status query (logged with
  the MSL, draws skipped, `LINK_STATUS` false and the compiler's message in the info log).
- **The shader cache** (`mtl_cache.m`): libraries and pipelines are cached in memory per device and on disk, an
  `MTLBinaryArchive` plus a manifest of the libraries and pipelines used, warmed on the compile pool at
  the next start behind the game's own links. The disk cache's key is the cache format, a
  core-conventions constant, the OS build and the GPU, not the build of libRSOpenGL: libraries are keyed
  by their MSL text, and ones the game has not linked for 8 runs leave the manifest. The archive is
  written every 32 new pipelines, 3 s after the last one, and at the end: `rsp_exit` ends in `_exit`, so
  it calls `rs_gfx_flush_cache` first (at most 2 s; the context stays up, the game's threads may still
  run). A build that fails while warming is left for the game's own use to build again. More than 8 archive
  files are compacted into one while warming, and the old ones go unless the new one is found to lack most of the
  pipelines put in it: then the new one is deleted, the old ones stay, and the next start compacts again (one that
  lacks a few replaces them all the same, and the next run builds those again).
- **Uniforms** live in CPU shadow blocks per stage, uploaded per draw with `setVertexBytes`/`setFragmentBytes`
  (or a ring buffer when over 4 KB).
- **Pipelines**: key = program, vertex layout (formats, strides, step functions), colour/depth formats,
  sample count, blend (enable, factors, equation), colour mask, alpha-test function → cached
  `MTLRenderPipelineState`. A draw keeps the last draw's key while nothing it is made of changed
  (`RS_METAL_PKEY_CHECK=1` builds it anyway and reports a stale one); the game sets vertex state or the program
  before every draw, so in play this saves nothing yet. Depth/stencil state → cached `MTLDepthStencilState`.
  Dynamic state (viewport, scissor, cull, winding, fill mode, stencil ref, blend colour, depth bias) is set on
  the encoder.
- **Encoders**: a render encoder is opened lazily at the first draw after a framebuffer bind; a `glClear`
  before the first draw becomes load actions, a later one (or a scissored one) draws a quad. Reads
  (`glReadPixels`, `glGetTexImage`) end the pass, commit and wait. Present ends the pass, draws the default
  colour texture into the drawable (y flip), commits, and limits frames in flight to 2 (semaphore).
- **Upscaling and colour** (`rs_gfx_set_output_size`): the presenter (the Mac shell, Learn & Play's window) gives the
  screen's backing-pixel size while the game renders in points; the drawable takes that size, and present runs
  MetalFX's spatial scaler (`MTLFXSpatialScaler`, perceptual mode for 8-bit sRGB, macOS 13+, the framework weakly
  linked) from the default colour texture into a texture of the drawable's size, which it then draws flipped. Without
  MetalFX, or with `RS_METAL_UPSCALE=0`, the frame is drawn bilinearly into the larger drawable. `RS_METAL_RETINA=1`
  makes the framebuffer itself the backing size, and nothing is scaled. `RS_METAL_SCALE=N` makes the framebuffer N% of
  the size it would have, and it is scaled up to the backing size the same way. Above the backing size (supersampling,
  up to 200%) the frame is scaled down instead: `rsm_downscale_fs` draws it into a texture of the drawable's size, each
  pixel the mean of its footprint in linear light from four bilinear samples (at 2:1 exactly its four pixels), and the
  present draws that, sharpened after the scale as an upscaled frame is. Layer contexts are tagged sRGB
  (`CAMetalLayer.colorspace`), so macOS colour-matches the game's sRGB colours to the display;
  `RS_METAL_COLORS=vivid` leaves the layer untagged.
- **Sharpening** (`RS_METAL_SHARPEN=N`, 0-100; 0 or unset: none): the present draws the frame with `rsm_sharpen_fs` in
  place of a plain copy, at the drawable's own pixels, so after any upscaling. Each pixel is pushed away from its four
  neighbours' mean, the more the higher N, and kept within their range (the limit of AMD's RCAS, written here, not
  taken from its code): an edge gets steeper and never rings, and a flat area stays as it is.
- **Conventions** (applied by the translator, so the core passes GL state through unchanged):
  - row 0 of every texture and render target is GL's bottom row; the vertex shader epilogue negates
    `y`, so viewport and scissor rectangles map 1:1 and uploads/reads need no flip; only present flips;
  - winding is reversed by the y flip: the core inverts `glFrontFace`;
  - clip-space depth: epilogue `z = (z + w) * 0.5`;
  - alpha test: function constant 0 (`uint`, the GL compare function minus `GL_NEVER`, 8 = off) and the
    reference in fragment buffer 1 (`float`);
  - texture LOD bias: fragment buffer 2 (`float[16]`, by sampler slot), added in `sample(..., bias(...))`;
  - vertex attributes `[[attribute(i)]]` from `[[stage_in]]`, one vertex buffer per enabled attribute at buffer
    index 14 + attribute index (14..29: Metal stops at 30); uniforms at buffer 0 in each stage; textures and
    samplers at the sampler's texture unit.
- **Errors and queries**: `glGet*` answered from tracked state; `glGetError` returns the first recorded
  error. `RS_GL_CHECK` works the same on both backends.
- **Diagnostics** (off unless set, [the switches](TESTING.md#diagnostics)). The texture log (`mtl_texlog.m`,
  `RS_GL_TEX_LOG`) hashes level 0 at upload (in Learn & Play a `glTexSubImage2D` of the whole level, as its D3D9
  layer defines the level empty first) and records what each draw binds: it is how to find a texture a mod
  should act on, and `RS_GL_TEX_MARK` makes a [render API](#render-api-shimsincluders_renderh) rule that draws
  one in magenta. The frame log (`RS_GL_FRAMETIMES`) gets what only Metal knows, when a drawable went on the
  screen and each command buffer's time on the GPU, and `RS_METAL_PASS_TIMES` the GPU's time by render pass.
- **Built-in attributes**: GLSL `gl_Vertex`, `gl_Normal`, `gl_Color`, `gl_MultiTexCoordN` use NVIDIA's
  aliasing (0, 2, 3, 8+N), so `glVertexAttribPointer` indices drive them.

## Safe load

`rs_gfx_prepare`: with a community "fast-load" `cache.psarc` the game's loading can stall for good when the CPU
is busy (a race in the game, on GL too), and a cold Metal start keeps every core compiling during loading. So
when `<game>/cache.psarc` isn't the original (size, then MD5; `RS_METAL_SAFE_LOAD=1|0` forces it), the shell runs
the second half of `MainController awakeFromNib` only after `rs_gfx_prepare(ctx, 600)` has returned on a
background thread. The window stays black, with a "Preparing shaders… 120 of 3880" line from 0.5 s on.
Afterwards the pool is throttled to 2 jobs (`RS_MTL_COMPILE_THREADS`) at utility QoS, so compiles can't starve
the loading threads. With the original `cache.psarc` nothing waits. On GL `rs_gfx_prepare` is a no-op.

**Corpus warm** (first run): when the manifest lists fewer than 32 libraries, or the cache directory has no
`corpus-warmed` record for this corpus, it also compiles the MSL of every program of the offline corpus. The
libraries aren't kept: the system's Metal cache has them, and the game's own compile later is a hit. Pipelines
aren't warmed from the corpus: they need draw state and cost far less. A new corpus, translator or cache
directory (OS update, GPU) warms again. At the timeout the rest is skipped with no record written, and the game
compiles what it lacks. `RS_METAL_CORPUS_WARM=0|1` turns it off or forces it.

**Install-time warm-up** (`--warm-shaders`, `rsp_mtl_warm_only` in `rsp_present_metal.m`,
`tools/play-native/warm-shaders.sh`; the loop is `rs_gfx_warm_only` in libRSOpenGL, which Learn & Play runs
too): the installed app's executable, before it loads anything of the game, makes an offscreen context and runs
`rs_gfx_prepare` with the same corpus rule, printing `progress F Preparing shaders… N of M`
(`RS_METAL_WARM_MAX_SECONDS`, default 3600); exit 0 ready, 1 timed out, 2 no Metal. The Mac game's 3880
libraries take 4.5 to 6.5 minutes the first time on an M2, and a second or so when they are compiled already.

It has to be the installed app at its resolved path: Metal's system shader cache is keyed by the bundle
identifier and, as measured on macOS 26, the length of the bundle's path. So a separate tool can't do it, the
warm-up survives reinstalls to the same place, and moving the install warms again. Our own disk cache is per
user (`~/Library/Caches/rs-rearmed/metal`); Learn & Play has `~/Library/Caches/rs-rearmed/learn-play/metal`
(`RS_METAL_CACHE_DIR`), so neither edition ages the other's shaders out of the manifest.

## Shader translation

Sources: `shims/opengl/src/msl/`, `tools/metal/`. `rsmsl_translate` (see `msl_xlat.h`) first looks in the
offline corpus (MSL generated at build time from every shader the game can compile; keyed by a hash of both
sources), then translates at run time and logs it (`RS_MSL_LOG`). The binding conventions are the core's
([Metal core](#metal-core-shimsopenglsrcmetal)).

The corpus of a user's build is made from the game files alone (`tools/metal/make-corpus.sh`, run by
`build-m4.sh`, a few seconds):

- Scaleform's GL HAL keeps the full source of each shader in the image, one set per GLSL version;
  `extract_scaleform.py` takes the `#version 120` set (66 vertex, 147 fragment shaders) and sizes the batch
  uniform arrays (`vfuniforms`, `vfmuniforms`) for 12 batches instead of the strings' 24, as the HAL does at run
  time with the GL limits both backends report.
- The Cg side comes from `static.psarc` (`shims/cg/tools/extract_corpus.py`, then `cg_corpus_load --dump-glsl`).
- Pairing (`pair_shaders.py`) and translation (`build-msl-corpus.sh --translate-only`, i.e. `msl_verify
  --translate-only`: no MSL compile, no GL) give 6250 programs, 4081 entries, 3880 distinct MSL texts.
  `RS_MSL_VERIFY=1` also checks them against GL (about 5 minutes).

Not covered: a shader the game would build at run time from other sources (none seen in game runs), and a game
version whose image does not hold the expected set (`extract_scaleform.py` then fails and the build goes on
without a corpus). Learn & Play's corpus goes the same way from Direct3D bytecode
([its design](../windows/DESIGN.md#shader-corpus)).

## Overlay API (`shims/include/rs_overlay.h`)

Exported by the executable. A mod registers a callback that runs after the game's frame and before
present; inside it only `rs_overlay_*` calls are allowed (draw an RGBA image / text into a rect). The GL
implementation uses only VBO + GLSL 1.20 + texture calls and saves/restores what it touches, so it runs
unchanged on the Metal core, and in Learn & Play on its back buffer
([Windows design](../windows/DESIGN.md#built-in-fixes-and-mods)). Rules as X-Plane's: no `glGet`, no game
resources, state restored.

## Render API (`shims/include/rs_render.h`)

Exported by libRSOpenGL, for both editions, on Metal; on the Mac's OpenGL `rs_render_api_version` is 0 (the Linux
edition has it on OpenGL, with the same hashes: [its renderer](../linux/DESIGN.md#renderer)). A mod makes
a rule for a game texture, by the size and the hash of what the game uploads to level 0 (`rs_render_match`), and
gives pixels to draw in its place (`rs_render_replace`) or hides what is drawn with it (`rs_render_hide`). The
core (`mtl_render.m`) keeps the rule on the texture object at upload and asks it when a draw binds the texture,
so the game's own texture and its GL state stay as they were. Replacing a texture costs its draws a lock; a
texture with no rule costs a draw one test, and an upload one test until a rule is made. Only uploads of the
rule's size are hashed. New pixels wait for the next draw, which makes the Metal texture: a mod can give them
from any thread. A rule ends with another upload or a sub-image of part of level 0, and an upload with the same
content finds it again.

Why at the bind, and not a callback per draw as RSMods has on Direct3D: no mod code runs in the draw loop, and a
texture means the same in both editions, where vertex counts and states would need working out in each. It also
needs no hook point, so no new translation of the game. The game colors notes and the highway through small
palette textures, so this is enough for those. What it can't do: tell two objects that share a texture apart.

## Status

The default in the Mac edition, and the only renderer Learn & Play has. GL and Metal match in frame diffs; the
fallback was checked with two forced kills in a row. CPU and frame times:
[PERFORMANCE.md](PERFORMANCE.md#renderer).

Not checked: a second Mac or GPU, sleep and wake, unplugging a display, the Retina mouse in songs.

## Open points

What a player can meet is in the plan's [open issues](PLAN.md#open-issues): the first play of a song after an
install has a few 0.3-0.8 s stalls in its first half-minute, as pipelines are compiled on first use (the corpus
warms libraries, not pipelines, which need draw state), and mods that draw with OpenGL themselves show nothing
on Metal. The Metal core's own limits:

- `RS_GL_CHECK` keeps one pending error per thread, not per context.
- `GL_TEXTURE_BASE_LEVEL` is ignored.
- Shared CGL contexts are not supported (the game uses one context).
- Cube maps always filter across faces; legacy GL does not unless `GL_TEXTURE_CUBE_MAP_SEAMLESS`.
- Only the first Metal device gets a disk cache.
- A shader the corpus does not know is translated when first used ([Shader translation](#shader-translation)).
