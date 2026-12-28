# The Metal renderer

The game draws through `libRSOpenGL` (`shims/opengl`), RS Re-ARMed's own GL layer. By default it runs the game's
OpenGL on Metal. Apple's OpenGL stays a choice, and it is the automatic fallback. The Windows port's Direct3D 9
layer draws through the same library ([Windows design](../windows/DESIGN.md#direct3d-9)).

Why a Metal backend: Apple has deprecated OpenGL since macOS 10.14, and nothing else runs legacy GL 2.1 with ARB
programs on Metal. Metal also uses a little less CPU per frame, follows displays faster than 60 Hz and allows
Retina rendering.

The interfaces named on this page are fixed. Change one only together with everything that uses it. How a player
chooses the renderer: [INSTALL.md](details/INSTALL.md#renderer).

## What the game needs from GL

- One `NSOpenGLContext`: legacy 2.1 profile, 24-bit colour, 16-bit depth, 8-bit stencil, double buffered. The
  shell creates it (`shims/platform/src/rsp_shell.m`).
- 107 GL and CGL imports (`shims/opengl/game-gl-imports.txt`). Fixed-function leftovers: `glAlphaFunc` and
  `GL_ALPHA_TEST` every frame, and `glPolygonMode`.
- Two renderers:
  - The engine (Gamebryo) draws through Cg, with precompiled ARB vertex and fragment programs. On Metal the Cg shim
    (`shims/cg`) translates them to GLSL.
  - The UI (Scaleform GFx 4.2's GL HAL) builds GLSL 1.20 shaders at run time.
- DXT1/3/5 textures, BGRA, FBOs and renderbuffers, and instancing.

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

- **One entry-point table.** `libRSOpenGL` wraps two lists: the game's 107 imports (`game-gl-imports.txt`), and the
  extra functions that the Cg shim, the shell and the overlay call (`extra-gl-imports.txt`).
  - Every call goes through `rs_impl_<name>`. With `RS_GL_BACKEND=metal`, `rs_impl_<name>` is `rsmtl_<name>`.
  - The generator emits a weak `rsmtl_<name>` for every entry point. It logs `unimplemented <name>` once and
    returns 0. A strong definition in `src/metal/` replaces it.
  - The backend is chosen once, at load, and `rs_gfx_backend()` reports it. It is Metal unless `RS_GL_BACKEND` is
    `gl` (or `opengl`).
  - The spy (`libglspy`) always wraps the system framework.
- **The Cg shim** links `libRSOpenGL` instead of `OpenGL.framework`, so its calls take the same path. On Metal it
  always uses its `glsl` backend, so ARB programs never reach the Metal core. It asks `rs_gfx_backend()` which
  backend is in use, not the environment.
- **Every gl or CGL name a client calls must be in one of the two lists.** A missing one still links, through the
  re-exported system framework. On Metal it would then run Apple's GL with no context. The test
  `opengl.table.clients` (`shims/opengl/tools/check-gl-clients.py`) checks the imports of every built client.
- **Cost.** A wrapper costs a flag test and a tail call. Counting (`rs_gl_stats`) happens only with `RS_GL_LOG`,
  `RS_GL_CHECK`, `RS_GL_TRACE_DIR` or `RS_GL_STATS` set.
- **The current program.** `rs_gl_current_program()` returns the program `glUseProgram` last bound, without a GL
  query. The Cg shim uses it to take GL back after Scaleform's `glUseProgram(0)`.
- **Program pairs.** The Cg shim records the program pairs the game linked (`cg-pairs.txt` in
  `~/Library/Caches/rs-rearmed`, or `RS_CG_PAIR_CACHE`). On later runs it links them at load, so no link (and on
  Metal no shader compile) happens in the middle of a song.
- **`CGL*` and `NSOpenGLContext`** are used only on GL. The game imports `CGLLockContext` and `CGLUnlockContext`. On
  Metal the shell uses `rs_gfx_*`, and `CGLLockContext` takes the context's mutex.

## Defaults and fallback

The code is in `shims/platform/include/rsp_renderer.h`.

`libRSOpenGL` fixes its backend when it loads, before `main`. So the app's `main()` decides first thing, before the
image, the shims, the engine or a window (`rsp_renderer_startup`, `rsp_renderer_decide`). The decision is pure and
unit-tested in `platform.core`. When it differs from the backend `libRSOpenGL` loaded with, the app `execv`s its own
executable with the same arguments and `RS_GL_BACKEND` set. It uses the same path, so Metal's shader cache sees the
same app.

The inputs, strongest first:

1. `RS_GL_BACKEND=gl|metal` always wins. `metal` also wins over the crash count.
2. Metal can't start: there is no `MTLCreateSystemDefaultDevice()`, or `libRSOpenGL` lacks the `rs_gfx`
   presentation (`rsp_mtl_usable`; `RS_RENDERER_TEST_NO_METAL=1` simulates it). The result is OpenGL, for this
   start only.
3. The crash count: the last two Metal sessions ended without a clean exit. The result is OpenGL, and then:
   - the setting becomes `opengl`, so the next starts need no count;
   - the marker is removed;
   - `renderer-fallback.txt` explains it;
   - a notification says so (`RS_RENDERER_NOTIFY=0` turns it off).

   Writing `metal` into the setting tries Metal again with a fresh count. `install.sh` also resets the count, as it
   installs a new build.
4. `<home>/renderer`: `metal` or `opengl`. It is set by `install.sh`'s `RS_RENDERER` or the installer's Renderer
   popup. The launcher passes `opengl` on as `RS_GL_BACKEND=gl`, with no restart. It doesn't pass `metal` on, so the
   crash fallback still applies. It also passes `RS_NATIVE_HOME`.
5. The default: Metal.

**`<home>`** is `RS_NATIVE_HOME` if set. Otherwise it is the install, when the app is `<home>/game/<app>` and
`<home>/game-dir` exists. Otherwise it is `~/Library/Caches/rs-rearmed`, for builds run from elsewhere.

**The session marker.**

- A Metal game start writes `<home>/metal-session`. It holds N, the number of abnormal endings in a row before this
  start. `--warm-shaders`, `--init-only`, `--bind-only` and `--renderer-check` don't write it.
- A clean exit removes it: `rsp_exit`, `exit()`, and SIGTERM, SIGINT or SIGHUP. A stop by signal is not counted against
  Metal.
- A marker found at start means that session crashed, hung and was force-quit, or was killed. The count becomes
  N + 1. A force quit can't be told from a crash, hence the threshold of 2.
- A GL session neither writes nor clears the marker.

**A late failure.** `rs_gfx_create_layer` can fail in `rsp_mtl_attach`, once the window is up. The app then also
restarts with OpenGL (`rsp_renderer_restart_gl`), and this doesn't count as a crash. Only if that exec fails does
the shell abort with a message.

**`--renderer-check`** prints the decision and exits. It applies a pending crash fallback, as a start would.

**Tests.** GL-only tests set `RS_GL_BACKEND=gl`: `platform.overlay.<arch>` and `opengl.shim.window.*`. The Cg
directory sets it for every test not named `*.metal`. Tests of both backends set it either way.

## Context and presentation API (`shims/opengl/src/rs_gfx.h`)

`libRSOpenGL` exports this API and implements it for both backends. The shell, Learn & Play's window and the tests
use it. With offscreen contexts, every test runs the same GL calls on both backends and compares pixels. The header
lists the calls.

`rs_gfx_set_switch` changes four switches while the game runs, for every context: `RS_METAL_SHARPEN`,
`RS_METAL_MSAA`, `RS_METAL_ANISO` and `RS_METAL_COLORS`.

- They are the Mac edition's ADV DISPLAY SETTINGS. They arrive through the shell's `rsp_live_switch`.
- `rsp_live_switch` sets `RS_METAL_DRAWABLES` and `RS_METAL_HUD` on its own layer. The HUD changes at once only in a
  game started with it, on macOS 13 or later. In any other game the change waits for the next start: enabling the
  HUD for every start would cost CPU time each frame, even while hidden.
- Each switch is kept in an atomic that the render thread reads. From the next frame:
  - a pass takes the new MSAA count. A twin (the multisampled copy of a target, see MSAA below) made for another
    count is made again, and none is made for off;
  - each texture's sampler is made again for the new anisotropy;
  - the present sharpens by the new amount;
  - the next present sets the layer's colour space.
- Any other switch is read once, when the process starts.

## Metal core (`shims/opengl/src/metal/`)

Objective-C (`-fobjc-arc`). One context object per `rs_gfx_context`, current per thread.

- **Names**: one table per type maps a GLuint to its object (buffers, textures, renderbuffers, framebuffers, VAOs,
  shaders, programs). Gen, Delete, Is and Bind follow the GL rules for what the game does. Names created on bind
  work.
- **Buffers**: an `MTLBuffer` with shared storage. Each use in a command buffer records the frame serial.
  - A `glBufferSubData` or `glMapBuffer` on a buffer still in flight first renames it. It gets a new `MTLBuffer`
    with the old contents copied in. The old one is released when its command buffer completes.
  - `glBufferData` always reallocates.
- **Textures**: one `MTLTexture` per GL texture.
  - Level 0's size and format fix the descriptor. Mips are allocated on `glGenerateMipmap` or on an upload to a
    level above 0.
  - Formats: DXT1/3/5 become BC1/2/3. RGBA and BGRA are 8-bit. Luminance and alpha work through a swizzle.
    `GL_R11F_G11F_B10F` is `RG11B10Float`, with its pixel data converted on upload and read-back.
  - An upload into a texture still in flight goes through a staging blit.
  - Sampler state comes from the GL texture parameters and becomes a cached `MTLSamplerState`.
  - A Metal sampler has no LOD bias. So `GL_TEXTURE_LOD_BIAS` goes to the fragment shader in buffer 2, one float per
    sampler slot, and is added to its implicit-level samples. The game sets -0.26 on most textures.
  - Mipmapped textures with a linear filter get at least 16x anisotropy, because the note highway and the strings
    are seen at a shallow angle. `RS_METAL_ANISO=N` sets it, and 1 keeps the game's 1x to 4x.
- **Framebuffers**: the attachments become an `MTLRenderPassDescriptor`, rebuilt when they change. The default
  framebuffer is the context's own colour and depth/stencil textures, at the drawable's size. Depth+stencil formats
  become `Depth32Float_Stencil8`.
- **MSAA** (`RS_METAL_MSAA=N`, default 4; 1 is off).
  - The game draws its 3D picture into screen-sized textures with a depth buffer, and resolves nothing itself. It
    never asks GL for multisampling on this path.
  - A pass whose colour and depth targets are the default framebuffer's size draws into multisampled twins of them.
    The twins live in an `NSMapTable` keyed weakly by the target.
  - As the pass ends, it resolves into the targets (`StoreAndMultisampleResolve`; depth and stencil take sample 0).
    Whatever samples the targets later sees the resolved picture.
  - The twins keep their samples for the next pass that loads them. A twin is out of date when its target was drawn
    to without it. A pass that would load an out-of-date twin draws without MSAA.
  - Post effects, the smaller targets and render-to-texture are left alone.
- **A draw that samples its own target** samples a copy of it.
  - GL and Direct3D 9 leave the result undefined. But a game can rely on what its graphics cards did: read what was
    in the target before the draw. Both games' tuners do this. They blur the glow on the peg the player should turn,
    with two draws that read the half-size texture they draw into.
  - On an Apple GPU, a Metal pass keeps its pixels in tile memory until it ends. So the draw read the texture as the
    pass before had left it: the last frame's blur, never this frame's picture.
  - The result: the glow was missing. In Learn & Play, at some screen sizes (a 1102x717 and a 1104x718 back buffer),
    something got into the texture at its right edge. It spread with every frame until the whole picture was purple.
  - The fix: when a program's sampler holds the pass's colour target, the pass ends. This applies to a 2D texture of
    one level, drawn into whole. The target is copied to a texture kept for this, and the pass goes on with what it
    had. The draw samples the copy, through the texture's swizzle when it has one.
  - The cost: two half-size copies a frame in the tuner, none on the note highway. Learn & Play also draws this way
    about a hundred times as it starts.
  - The log says `a draw samples the WxH target it draws into` the first time.
- **Programs**: `glLinkProgram` hands the vertex and fragment GLSL to `rsmsl_translate` (`src/msl/msl_xlat.h`). It
  keeps the reflection (attributes, uniforms, samplers), so status, locations and `glUniform*` work at once.
  - The MSL compile (`newLibraryWithSource:`, 0.1–0.5 s cold) goes to a compile pool. The pool has CPUs − 2 worker
    threads, from 2 to 8 (`RS_MTL_COMPILE_THREADS`). Programs with the same MSL share one compile.
  - The first draw with the program waits for its library. If no worker has started it, the draw compiles it
    itself.
  - A worker runs at utility QoS when warming or throttled. A thread waiting on a condition variable doesn't lend
    its priority to the worker. So while a draw waits for a library or pipeline a worker is building, that worker's
    QoS is raised to the waiter's.
  - The link reports success when the translation succeeded and the MSL isn't already known to fail. The Cg shim
    and Scaleform query `GL_LINK_STATUS` right after every link. Waiting there would make the compiles serial again.
  - A compile that fails later unlinks the program at its first draw or status query. That is logged with the MSL,
    its draws are skipped, `LINK_STATUS` is false, and the info log has the compiler's message.
- **The shader cache** (`mtl_cache.m`): libraries and pipelines are cached in memory per device, and on disk.
  - On disk it is an `MTLBinaryArchive`, plus a manifest of the libraries and pipelines used. At the next start the
    compile pool warms them, behind the game's own links.
  - The disk cache's key is the cache format, a core-conventions constant, the OS build and the GPU. The build of
    libRSOpenGL isn't part of it: libraries are keyed by their MSL text.
  - A library the game hasn't linked for 8 runs leaves the manifest.
  - The archive is written every 32 new pipelines, 3 s after the last one, and at the end. `rsp_exit` ends in
    `_exit`, so it calls `rs_gfx_flush_cache` first. That takes at most 2 s. The context stays up, and the game's
    threads may still run.
  - A build that fails while warming is left for the game's own use to build again.
  - More than 8 archive files are compacted into one while warming, and the old ones go. If the new one is found to
    lack most of the pipelines put in it, it is deleted instead. The old ones then stay, and the next start compacts
    again. A new one that lacks a few replaces them all the same, and the next run builds those again.
- **Uniforms** live in CPU shadow blocks per stage. Each draw uploads them with `setVertexBytes` and
  `setFragmentBytes`, or through a ring buffer when they are over 4 KB.
- **Pipelines**: the key is the program, the vertex layout (formats, strides, step functions), the colour and depth
  formats, the sample count, the blend (enable, factors, equation), the colour mask and the alpha-test function. It
  maps to a cached `MTLRenderPipelineState`.
  - A draw keeps the last draw's key while nothing it is made of has changed. `RS_METAL_PKEY_CHECK=1` builds the key
    anyway and reports a stale one. The game sets vertex state or the program before every draw, so in play this
    saves nothing yet.
  - Depth and stencil state become a cached `MTLDepthStencilState`.
  - Dynamic state is set on the encoder: viewport, scissor, cull, winding, fill mode, stencil ref, blend colour and
    depth bias.
- **Encoders**: a render encoder opens at the first draw after a framebuffer bind.
  - A `glClear` before the first draw becomes load actions. A later one, or a scissored one, draws a quad.
  - Reads (`glReadPixels`, `glGetTexImage`) end the pass, commit and wait.
  - Present ends the pass and draws the default colour texture into the drawable, flipped in y. Then it commits,
    and a semaphore limits the frames in flight to 2.
- **Upscaling and colour** (`rs_gfx_set_output_size`): the presenter (the Mac shell, or Learn & Play's window)
  gives the screen's size in backing pixels. The game renders in points. The drawable takes the backing size.
  - Present runs MetalFX's spatial scaler (`MTLFXSpatialScaler`) from the default colour texture into a texture of
    the drawable's size. It uses perceptual mode, for 8-bit sRGB. MetalFX needs macOS 13 or later, and the framework
    is weakly linked. Present then draws that texture, flipped.
  - Without MetalFX, or with `RS_METAL_UPSCALE=0`, the frame is drawn bilinearly into the larger drawable.
  - `RS_METAL_RETINA=1` makes the framebuffer itself the backing size, and nothing is scaled.
  - `RS_METAL_SCALE=N` makes the framebuffer N% of the size it would have. It is scaled up to the backing size the
    same way.
  - Above the backing size (supersampling, up to 200%), the frame is scaled down instead. `rsm_downscale_fs` draws
    it into a texture of the drawable's size. Each pixel is the mean of its footprint in linear light, from four
    bilinear samples; at 2:1 that is exactly its four pixels. The present draws that texture. Any sharpening comes after
    the scale, as for an upscaled frame.
  - Layer contexts are tagged sRGB (`CAMetalLayer.colorspace`), so macOS matches the game's sRGB colours to the
    display. `RS_METAL_COLORS=vivid` leaves the layer untagged.
- **Sharpening** (`RS_METAL_SHARPEN=N`, 0-100; 0 or unset is none): the present draws the frame with `rsm_sharpen_fs`
  instead of a plain copy. It works at the drawable's own pixels, so after any upscaling.
  - Each pixel is pushed away from the mean of its four neighbours, more for a higher N. It is kept within their
    range. AMD's RCAS uses the same limit. This code is our own, not taken from RCAS.
  - An edge gets steeper and never rings. A flat area stays as it is.
- **Conventions**: the translator applies them, so the core passes GL state through unchanged.
  - Row 0 of every texture and render target is GL's bottom row. The vertex shader's epilogue negates `y`. So
    viewport and scissor rectangles map 1:1, and uploads and reads need no flip. Only present flips.
  - The y flip reverses the winding, so the core inverts `glFrontFace`.
  - Clip-space depth: the epilogue sets `z = (z + w) * 0.5`.
  - Alpha test: function constant 0 holds the function (`uint`: the GL compare function minus `GL_NEVER`; 8 is off).
    Fragment buffer 1 holds the reference (`float`).
  - Texture LOD bias: fragment buffer 2 (`float[16]`, by sampler slot), added in `sample(..., bias(...))`.
  - Vertex attributes: `[[attribute(i)]]` from `[[stage_in]]`. Each enabled attribute has its own vertex buffer, at
    buffer index 14 + the attribute index (14..29; Metal stops at 30).
  - Uniforms are at buffer 0 in each stage. Textures and samplers are at the sampler's texture unit.
- **Errors and queries**: tracked state answers `glGet*`. `glGetError` returns the first recorded error.
  `RS_GL_CHECK` works the same on both backends.
- **Diagnostics** are off unless set ([the switches](TESTING.md#diagnostics)).
  - The texture log (`mtl_texlog.m`, `RS_GL_TEX_LOG`) hashes level 0 at upload, and records what each draw binds.
    In Learn & Play the hash is taken at a `glTexSubImage2D` of the whole level, as its D3D9 layer first defines the
    level empty. The log is how to find a texture a mod should act on.
  - `RS_GL_TEX_MARK` makes a [render API](#render-api-shimsincluders_renderh) rule that draws one texture in
    magenta.
  - The frame log (`RS_GL_FRAMETIMES`) gets what only Metal knows: when a drawable went on the screen, and each
    command buffer's time on the GPU.
  - `RS_METAL_PASS_TIMES` logs the GPU's time per render pass.
- **Built-in attributes**: GLSL `gl_Vertex`, `gl_Normal`, `gl_Color` and `gl_MultiTexCoordN` use NVIDIA's aliasing
  (0, 2, 3, 8+N), so `glVertexAttribPointer` indices drive them.

## Safe load

With a community "fast-load" `cache.psarc`, the game's loading can stall for good when the CPU is busy. That is a
race in the game, and it happens on GL too. A cold Metal start keeps every core compiling during loading, so on Metal
the CPU is busy just then.

So the shell holds back the game's loading until shaders are prepared:

- It applies when `<game>/cache.psarc` isn't the original (checked by size, then MD5). `RS_METAL_SAFE_LOAD=1|0`
  forces it on or off.
- The shell runs the second half of `MainController awakeFromNib` only after `rs_gfx_prepare(ctx, 600)` has
  returned on a background thread.
- The window stays black. From 0.5 s on, it shows a line such as "Preparing shaders… 120 of 3880".
- Afterwards the pool is throttled to 2 jobs (`RS_MTL_COMPILE_THREADS`) at utility QoS, so compiles can't starve the
  loading threads.
- With the original `cache.psarc`, nothing waits. On GL, `rs_gfx_prepare` does nothing.

**Corpus warm** (the first run): `rs_gfx_prepare` also compiles the MSL of every program in the offline corpus. It
does this when the manifest lists fewer than 32 libraries, or when the cache directory has no `corpus-warmed` record
for this corpus.

- The libraries aren't kept. The system's Metal cache has them, so the game's own compile later is a hit.
- Pipelines aren't warmed from the corpus. They need draw state, and they cost far less.
- A new corpus, translator or cache directory (an OS update, another GPU) warms again.
- At the timeout the rest is skipped and no record is written. The game compiles what it lacks.
- `RS_METAL_CORPUS_WARM=0|1` turns it off or forces it.

**Install-time warm-up** (`--warm-shaders`; `rsp_mtl_warm_only` in `rsp_present_metal.m`;
`tools/play-native/warm-shaders.sh`). The loop is `rs_gfx_warm_only` in libRSOpenGL, which Learn & Play runs too.

- The installed app's executable makes an offscreen context before it loads anything of the game. It runs
  `rs_gfx_prepare` with the same corpus rule, and prints `progress F Preparing shaders… N of M`.
- `RS_METAL_WARM_MAX_SECONDS` sets the limit (default 3600).
- Exit codes: 0 ready, 1 timed out, 2 no Metal.
- The Mac game's 3880 libraries take 4.5 to 6.5 minutes the first time on an M2. When they are compiled already,
  it takes a second or so.

It has to be the installed app, at its resolved path. Metal's system shader cache is keyed by the bundle identifier
and, as measured on macOS 26, the length of the bundle's path. So:

- a separate tool can't do the warm-up;
- the warm-up survives reinstalls to the same place;
- moving the install warms again.

Our own disk cache is per user: `~/Library/Caches/rs-rearmed/metal`. Learn & Play has its own,
`~/Library/Caches/rs-rearmed/learn-play/metal` (`RS_METAL_CACHE_DIR`). So neither edition ages the other's shaders
out of the manifest.

## Shader translation

The sources are in `shims/opengl/src/msl/` and `tools/metal/`. `rsmsl_translate` (see `msl_xlat.h`) first looks in
the offline corpus. That is MSL made at build time from every shader the game can compile, keyed by a hash of both
sources. A shader not in the corpus is translated at run time and logged (`RS_MSL_LOG`). The binding conventions are
the core's ([Metal core](#metal-core-shimsopenglsrcmetal)).

The corpus of a user's build is made from the game files alone, in a few seconds (`tools/metal/make-corpus.sh`, run
by `build-m4.sh`):

- **Scaleform**: its GL HAL keeps the full source of each shader in the image, one set per GLSL version.
  `extract_scaleform.py` takes the `#version 120` set: 66 vertex and 147 fragment shaders. It sizes the batch
  uniform arrays (`vfuniforms`, `vfmuniforms`) for 12 batches instead of the strings' 24. The HAL does the same at
  run time, with the GL limits both backends report.
- **Cg**: the shaders come from `static.psarc` (`shims/cg/tools/extract_corpus.py`, then
  `cg_corpus_load --dump-glsl`).
- **Pairing and translation**: `pair_shaders.py`, then `build-msl-corpus.sh --translate-only` (that is,
  `msl_verify --translate-only`: no MSL compile, no GL). They give 6250 programs, 4081 entries and 3880 distinct MSL
  texts. `RS_MSL_VERIFY=1` also checks them against GL, in about 5 minutes.

Not covered:

- A shader the game would build at run time from other sources. None has been seen in game runs.
- A game version whose image doesn't hold the expected set. `extract_scaleform.py` then fails, and the build goes on
  without a corpus.

Learn & Play's corpus is made the same way, from Direct3D bytecode ([its design](../windows/DESIGN.md#shader-corpus)).

## Overlay API (`shims/include/rs_overlay.h`)

The executable exports it. A mod registers a callback that runs after the game's frame and before present. Inside
it, only `rs_overlay_*` calls are allowed: draw an RGBA image or text into a rectangle.

The GL implementation uses only VBOs, GLSL 1.20 and texture calls, and saves and restores what it touches. So it
runs unchanged on the Metal core, and in Learn & Play on its back buffer
([Windows design](../windows/DESIGN.md#built-in-fixes-and-mods)). The rules are X-Plane's: no `glGet`, no game
resources, state restored.

## Render API (`shims/include/rs_render.h`)

libRSOpenGL exports it, for both editions, on Metal. On the Mac's OpenGL, `rs_render_api_version` is 0. The Linux
edition has it on OpenGL, with the same hashes ([its renderer](../linux/DESIGN.md#renderer)).

- A mod makes a rule for a game texture by its size and the hash of what the game uploads to level 0
  (`rs_render_match`).
- The rule gives pixels to draw in its place (`rs_render_replace`), or hides what is drawn with it
  (`rs_render_hide`).
- The core (`mtl_render.m`) keeps the rule on the texture object at upload. It asks the rule when a draw binds the
  texture. The game's own texture and its GL state stay as they were.
- Cost: replacing a texture costs its draws a lock. A texture with no rule costs a draw one test. An upload costs
  one test until a rule is made. Only uploads of a rule's size are hashed.
- New pixels wait for the next draw, which makes the Metal texture. So a mod can give them from any thread.
- A rule ends with another upload, or with a sub-image of part of level 0. An upload with the same content finds it
  again.

Why at the bind, and not a callback per draw as RSMods has on Direct3D:

- No mod code runs in the draw loop.
- A texture means the same in both editions. Vertex counts and states would need working out in each.
- It needs no hook point, so no new translation of the game.
- The game colours notes and the highway through small palette textures, so this is enough for those.

What it can't do: tell apart two objects that share a texture.

Version 2 also draws in each player's highway (`rs_scene_on_draw`, `src/rs_scene.c`):

- The app says when a highway begins and ends, and gives its camera (`tools/ws7/recomp/overrides/mods/scene_draw.c`).
  Both are hook points around the game's render click for that highway. There is nothing to find per song.
- The mods' functions run as it begins. Quads marked `RS_SCENE_UNDER` are drawn then, the rest as it ends.
- `RS_SCENE_DEPTH` tests against the depth the game left, which is the note heads' alone. The board, the strings, the
  frets, the lanes, the tails and the numbers write none, so a quad is over those wherever it is.
- It is made of the library's own GL calls, so Metal, multisampling and Linux's OpenGL draw it by one code.
- Test: `opengl.scene.*` (`test/scene_test.c`).

## Status

Metal is the default in the Mac edition, and the only renderer Learn & Play has. GL and Metal match in frame diffs.
The fallback was checked with two forced kills in a row. CPU and frame times:
[PERFORMANCE.md](PERFORMANCE.md#renderer).

Not checked: Macs and GPUs other than the M2 and M1 MacBook Air, sleep and wake, unplugging a display, and the Retina
mouse in songs.

## Open points

What a player can meet is in the plan's [open issues](PLAN.md#open-issues):

- The first play of a song after an install has a few 0.3-0.8 s stalls in its first half-minute. Pipelines are
  compiled on first use, as the corpus warms libraries only ([Corpus warm](#safe-load)).
- Mods that draw with OpenGL themselves show nothing on Metal.

The Metal core's own limits:

- `RS_GL_CHECK` keeps one pending error per thread, not per context.
- `GL_TEXTURE_BASE_LEVEL` is ignored.
- Shared CGL contexts aren't supported. The game uses one context.
- Cube maps always filter across faces. Legacy GL does that only with `GL_TEXTURE_CUBE_MAP_SEAMLESS`.
- Only the first Metal device gets a disk cache.
- A shader the corpus doesn't know is translated when first used ([Shader translation](#shader-translation)).
