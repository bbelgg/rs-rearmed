// Host test of the Direct3D 9 layer (win-x86/shims/d3d9): no game and no translated code. Every
// call goes the way a guest COM call does: arguments pushed on a guest stack in the 4 GB
// window, `this` last, a return address, then the vtable slot's address called, one time as
// translated code calls it (RC32_ICALL, which for the methods called in every frame is one of
// their own), the next through its cell (w32_hostfn_call); each call checks the callee removed
// exactly its stdcall arguments.
//
//   d3d9_test                 device, textured quad, readback (exact pixels), Present flip,
//                             vs_3_0 / ps_3_0 constants, DrawIndexedPrimitive with a base
//                             vertex, a render-target texture, viewport, each texture format the
//                             layer maps (DXT, half and single floats, luminance and alpha),
//                             fixed-function draws (pre-transformed, transformed and textured, lit,
//                             fogged, and mixed with shaders), no OpenGL error left; on Linux a
//                             second thread's textures and draws while the first presents and waits
//                             (the context passed between them), a thread that ends holding the
//                             device, and which way each upload of a dynamic buffer at a draw goes;
//                             the vertices of indexed draws from a dynamic buffer, with the indices
//                             changed between draws; buffers filled in one call, between locks of
//                             every kind; prints "N passed, 0 failed"
//   d3d9_test --corpus DIR    also create every shader blob in DIR (vs_*.bin / ps_*.bin, e.g. the
//                             ones embedded in the game image) and link each in a draw
#include <dirent.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "d3d9_internal.h"
#include "d3d9_minmax.h"
#include "rs_gfx.h"
#ifdef __linux__
#include <sched.h>
#include <semaphore.h>
#include <unistd.h>

#include "win32_shims.h"

#ifdef __ANDROID__
// the app's per-screen log asks for each target's size (android/app/rs_android_hud.c); the driver test has no such log
void rs_android_hud_target(int w, int h);
void rs_android_hud_target(int w, int h) { (void)w; (void)h; }
#endif
#endif

void shim_Direct3DCreate9(rc_ctx *c);
extern int d3d9_program_failures;
int w32_log;  // win32_guestobj.c's log level (win32_ksync.c has it in the game)
// win32_frame.c's LP_THREAD_CPU memory line (win32_kernel32.c, win32_ksync.c and win32_heap.c have them in the game)
unsigned long w32_valloc_calls, w32_valloc_bytes, w32_vfree_calls, w32_threads_made;
unsigned w32_handles_open(void) { return 0; }
uint64_t w32_heap_taken(void) { return 0; }

static atomic_int passed, failed;  // (two threads check, on Linux)
static void check(int ok, const char *fmt, ...) {
    if (ok) { passed++; return; }
    failed++;
    va_list ap;
    va_start(ap, fmt);
    printf("FAIL ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}

// A Mac that keeps time: GitHub's are virtual (RS_VIRTUAL_MAC=1, docs/mac/TESTING.md), and a wait there may end long
// after its time, so the checks that Present waits no longer than it should are left out; those that it waits at
// least as long as it should still count.
static int keeps_time(void) {
    static int known, keeps;
    if (!known) {
        const char *v = getenv("RS_VIRTUAL_MAC");
        keeps = !(v && !strcmp(v, "1"));
        known = 1;
        if (!keeps)
            printf("SKIP the checks that Present waits no longer than it should: RS_VIRTUAL_MAC, a virtual Mac\n");
    }
    return keeps;
}

// --- guest calls -------------------------------------------------------------------------------
static rc_ctx ctx;
static _Thread_local rc_ctx *c = &ctx;  // each thread's own guest stack (a second one on Linux)

static void push(uint32_t v) {
    c->r[4] = (uint32_t)(c->r[4] - 4);
    d3d9_wr32((uint32_t)c->r[4], v);
}

// obj->vtbl[slot](obj, args...)
static uint32_t com(uint32_t obj, int slot, int n, ...) {
    uint32_t a[16];
    va_list ap;
    va_start(ap, n);
    for (int k = 0; k < n; k++) a[k] = va_arg(ap, uint32_t);
    va_end(ap);
    uint32_t esp0 = (uint32_t)c->r[4];
    for (int k = n - 1; k >= 0; k--) push(a[k]);
    push(obj);
    push(0x0badc0deu);  // return address
    uint32_t fn = d3d9_rd32(d3d9_rd32(obj) + 4 * (uint32_t)slot);
    static atomic_uint turn;
    if (atomic_fetch_add(&turn, 1) & 1) {
        RC32_ICALL(c, fn);
    } else {
        int took = w32_hostfn_call(c, fn);
        check(took, "slot %d of 0x%x is a thunk", slot, obj);
    }
    check((uint32_t)c->r[4] == esp0, "slot %d removed its %d arguments (esp off by %d)", slot, n + 1,
          (int)((uint32_t)c->r[4] - esp0));
    check(c->ret_to == 0x0badc0deu, "slot %d return address", slot);
    c->r[4] = esp0;
    return (uint32_t)c->r[0];
}

static uint32_t galloc(uint32_t n) { return rc32_alloc(n); }
static uint32_t gptr(uint32_t g) { return d3d9_rd32(g); }
static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

// --- interface slots used -----------------------------------------------------------------------
enum {
    D3D_Release = 2, D3D_GetAdapterCount = 4, D3D_GetAdapterIdentifier = 5, D3D_CheckDeviceFormat = 10,
    D3D_GetDeviceCaps = 14, D3D_CreateDevice = 16,
};
enum {
    DEV_Release = 2, DEV_Reset = 16, DEV_Present = 17, DEV_GetBackBuffer = 18, DEV_CreateTexture = 23, DEV_CreateVertexBuffer = 26,
    DEV_CreateIndexBuffer = 27, DEV_CreateDepthStencilSurface = 29, DEV_GetRenderTargetData = 32, DEV_CreateOffscreenPlainSurface = 36,
    DEV_SetRenderTarget = 37, DEV_BeginScene = 41, DEV_EndScene = 42, DEV_Clear = 43, DEV_SetTransform = 44,
    DEV_GetTransform = 45, DEV_MultiplyTransform = 46, DEV_SetViewport = 47, DEV_SetMaterial = 49, DEV_SetLight = 51,
    DEV_GetLight = 52, DEV_LightEnable = 53, DEV_SetRenderState = 57, DEV_GetRenderState = 58,
    DEV_CreateStateBlock = 59, DEV_SetTexture = 65, DEV_SetTextureStageState = 67, DEV_SetSamplerState = 69,
    DEV_DrawPrimitive = 81, DEV_DrawIndexedPrimitive = 82, DEV_DrawPrimitiveUP = 83,
    DEV_CreateVertexDeclaration = 86, DEV_SetVertexDeclaration = 87, DEV_SetFVF = 89, DEV_CreateVertexShader = 91,
    DEV_SetVertexShader = 92, DEV_SetVertexShaderConstantF = 94, DEV_SetStreamSource = 100, DEV_SetIndices = 104,
    DEV_CreatePixelShader = 106, DEV_SetPixelShader = 107, DEV_SetPixelShaderConstantF = 109, DEV_CreateQuery = 118,
};
enum { RES_Release = 2, TEX_GetSurfaceLevel = 18, TEX_LockRect = 19, TEX_UnlockRect = 20 };
enum { SURF_GetDesc = 12, SURF_LockRect = 13, SURF_UnlockRect = 14 };
enum { BUF_Lock = 11, BUF_Unlock = 12 };
enum { SB_Capture = 4, SB_Apply = 5 };
enum { Q_Issue = 6, Q_GetData = 7 };

// --- shader assembly ----------------------------------------------------------------------------
#define REG(t, n) ((((uint32_t)(t) & 7) << 28) | (((uint32_t)(t) & 0x18) << 8) | (uint32_t)(n))
#define DST(t, n, m) (0x80000000u | REG(t, n) | ((uint32_t)(m) << 16))
#define SRC(t, n) (0x80000000u | REG(t, n) | (0xE4u << 16))
#define INS(op, len) ((uint32_t)(op) | ((uint32_t)(len) << 24))
#define DCL(usage, idx) (0x80000000u | (uint32_t)(usage) | ((uint32_t)(idx) << 16))
#define DCL_2D (0x80000000u | (2u << 27))
enum { T_TEMP = 0, T_INPUT = 1, T_CONST = 2, T_TEX = 3, T_RASTOUT = 4, T_OUT = 6, T_COLOROUT = 8, T_SAMPLER = 10 };

static const uint32_t vs20[] = {
    0xFFFE0200,
    INS(31, 2), DCL(0, 0), DST(T_INPUT, 0, 15),  // dcl_position v0
    INS(31, 2), DCL(5, 0), DST(T_INPUT, 1, 15),  // dcl_texcoord v1
    INS(1, 2), DST(T_RASTOUT, 0, 15), SRC(T_INPUT, 0),  // mov oPos, v0
    INS(1, 2), DST(T_OUT, 0, 15), SRC(T_INPUT, 1),      // mov oT0, v1
    0x0000FFFF,
};
static const uint32_t ps20[] = {
    0xFFFF0200,
    INS(31, 2), 0x80000000u, DST(T_TEX, 0, 15),  // dcl t0
    INS(31, 2), DCL_2D, DST(T_SAMPLER, 0, 15),   // dcl_2d s0
    INS(66, 3), DST(T_TEMP, 0, 15), SRC(T_TEX, 0), SRC(T_SAMPLER, 0),  // texld r0, t0, s0
    INS(1, 2), DST(T_COLOROUT, 0, 15), SRC(T_TEMP, 0),                 // mov oC0, r0
    0x0000FFFF,
};
static const uint32_t vs30[] = {
    0xFFFE0300,
    INS(31, 2), DCL(0, 0), DST(T_INPUT, 0, 15),  // dcl_position v0
    INS(31, 2), DCL(0, 0), DST(T_OUT, 0, 15),    // dcl_position o0
    INS(9, 3), DST(T_OUT, 0, 1), SRC(T_INPUT, 0), SRC(T_CONST, 0),  // dp4 o0.x, v0, c0
    INS(9, 3), DST(T_OUT, 0, 2), SRC(T_INPUT, 0), SRC(T_CONST, 1),  // dp4 o0.y, v0, c1
    INS(9, 3), DST(T_OUT, 0, 4), SRC(T_INPUT, 0), SRC(T_CONST, 2),  // dp4 o0.z, v0, c2
    INS(9, 3), DST(T_OUT, 0, 8), SRC(T_INPUT, 0), SRC(T_CONST, 3),  // dp4 o0.w, v0, c3
    0x0000FFFF,
};
static const uint32_t ps30[] = {
    0xFFFF0300,
    INS(81, 5), DST(T_CONST, 5, 15), 0x3f800000, 0x3f800000, 0x3f800000, 0x3f800000,  // def c5, 1, 1, 1, 1
    INS(5, 3), DST(T_TEMP, 0, 15), SRC(T_CONST, 0), SRC(T_CONST, 5),  // mul r0, c0, c5
    INS(1, 2), DST(T_COLOROUT, 0, 15), SRC(T_TEMP, 0),                // mov oC0, r0
    0x0000FFFF,
};

static uint32_t gcopy(const void *p, uint32_t n) {
    uint32_t g = galloc(n);
    memcpy(RC32_H(g), p, n);
    return g;
}

enum { W = 16, H = 8 };

static uint32_t texel(int x, int y) { return 0xFF000000u | (uint32_t)(0x40 + y * 20) << 16 | (uint32_t)(x * 15) << 8 | (uint32_t)(255 - x * 7 - y); }

static int near(uint32_t a, uint32_t b, int tol) {
    for (int k = 0; k < 32; k += 8) {
        int d = (int)((a >> k) & 255) - (int)((b >> k) & 255);
        if (d < -tol || d > tol) return 0;
    }
    return 1;
}

// Read a render target into memory: an A8R8G8B8 system-memory surface, GetRenderTargetData, LockRect.
static void read_target(uint32_t dev, uint32_t rt, int w, int h, uint32_t *out) {
    uint32_t pp = galloc(4), lr = galloc(8);
    check(com(dev, DEV_CreateOffscreenPlainSurface, 6, w, h, FMT_A8R8G8B8, POOL_SYSTEMMEM, pp, 0) == D3D_OK, "CreateOffscreenPlainSurface");
    uint32_t sys = gptr(pp);
    check(com(dev, DEV_GetRenderTargetData, 2, rt, sys) == D3D_OK, "GetRenderTargetData");
    check(com(sys, SURF_LockRect, 3, lr, 0, LOCK_READONLY) == D3D_OK, "LockRect system surface");
    uint32_t pitch = gptr(lr), bits = gptr(lr + 4);
    for (int y = 0; y < h; y++) memcpy(out + y * w, RC32_H(bits + (uint32_t)y * pitch), 4 * (size_t)w);
    com(sys, SURF_UnlockRect, 0);
    check(com(sys, RES_Release, 0) == 0, "system surface released");
}

static void corpus(uint32_t dev, const char *dir);
#ifdef __linux__
static void two_threads(uint32_t dev, uint32_t bb, uint32_t rts, uint32_t vb, uint32_t decl, uint32_t vs, uint32_t ps);
static void lock_passed(uint32_t dev);
#endif
static void minmax(void);
static void index_ranges(uint32_t dev, uint32_t bb, uint32_t rts, uint32_t decl, uint32_t vs, uint32_t ps);
static void fills(uint32_t dev, uint32_t bb, uint32_t rts, uint32_t decl, uint32_t vs, uint32_t ps);
static void formats(uint32_t dev, uint32_t bb, uint32_t rt, uint32_t vb, uint32_t decl, uint32_t vs, uint32_t ps);
static void fixed_function(uint32_t dev, uint32_t bb, uint32_t tex, uint32_t vb, uint32_t vs, uint32_t ps);
#ifdef __linux__
static void antialiasing(uint32_t dev, uint32_t bb, uint32_t rts, uint32_t decl, uint32_t vs, uint32_t ps);
static void antialiasing_live(uint32_t dev, uint32_t bb, uint32_t rts, int w, int h, uint32_t decl, uint32_t vs,
                              uint32_t ps);
#endif

// the seam's display size (win32_user32.c in the game): a fixed 1920x1080 desktop here
void w32_display_size(int32_t *w, int32_t *h) {
    *w = 1920;
    *h = 1080;
}

// what the layer tells the game's display settings of each device made or reset (win32_overrides.c in the game)
static int game_devices, game_w, game_h, game_windowed;
void d3d9_game_device(int w, int h, int windowed) {
    game_devices++;
    game_w = w, game_h = h, game_windowed = windowed;
}

int main(int argc, char **argv) {
    const char *corpus_dir = 0;
    for (int k = 1; k < argc; k++)
        if (!strcmp(argv[k], "--corpus") && k + 1 < argc) corpus_dir = argv[++k];
    static const char *const backends[] = {"gl", "metal", "vulkan"};
    printf("backend %s\n", backends[rs_gfx_backend()]);
    if (rc32_mem_init()) return 1;
    uint32_t stack = rc32_alloc(1 << 20);
    c->r[4] = stack + (1 << 20) - 64;

    // Direct3DCreate9: an import-style thunk, arguments at esp with no return address
    uint32_t esp0 = (uint32_t)c->r[4];
    push(32);
    shim_Direct3DCreate9(c);
    check((uint32_t)c->r[4] == esp0, "Direct3DCreate9 removed its argument");
    uint32_t d3d = (uint32_t)c->r[0];
    check(d3d != 0, "Direct3DCreate9");
    check(com(d3d, D3D_GetAdapterCount, 0) == 1, "one adapter");
    uint32_t caps = galloc(304), id = galloc(1100);
    check(com(d3d, D3D_GetDeviceCaps, 3, 0, 1, caps) == D3D_OK, "GetDeviceCaps");
    check(gptr(caps + 196) == 0xFFFE0300 && gptr(caps + 204) == 0xFFFF0300, "shader model 3 caps");
    check(com(d3d, D3D_GetAdapterIdentifier, 3, 0, 0, id) == D3D_OK && gptr(id + 1064) == 0x10DE, "adapter identifier");
    check(com(d3d, D3D_CheckDeviceFormat, 6, 0, 1, FMT_X8R8G8B8, 0, RTYPE_TEXTURE, FMT_DXT5) == D3D_OK, "DXT5 textures");
    check(com(d3d, D3D_CheckDeviceFormat, 6, 0, 1, FMT_X8R8G8B8, USAGE_DEPTHSTENCIL, RTYPE_SURFACE, FMT_D24S8) == D3D_OK, "D24S8");
    check(com(d3d, D3D_CheckDeviceFormat, 6, 0, 1, FMT_X8R8G8B8, 0, RTYPE_VOLUMETEXTURE, FMT_A8R8G8B8) != D3D_OK, "no volumes");

    // the device: 16x8 so a swapped axis shows
    uint32_t pp = galloc(56), ppdev = galloc(4);
    uint32_t ppv[14] = {W, H, FMT_X8R8G8B8, 1, 0, 0, 1 /* DISCARD */, 0x10001, 1, 1, FMT_D24S8, 0, 0, 0};
    memcpy(RC32_H(pp), ppv, sizeof ppv);
    check(com(d3d, D3D_CreateDevice, 6, 0, 1, 0x10001, 0x40 /* HW VP */, pp, ppdev) == D3D_OK, "CreateDevice");
    uint32_t dev = gptr(ppdev);
    check(dev != 0, "device");
    if (!dev) goto done;
    check(game_devices == 1 && game_w == W && game_h == H && game_windowed,
          "the game's settings told of a windowed %dx%d device (%d told, %dx%d, windowed %d)", W, H, game_devices, game_w,
          game_h, game_windowed);

    // 1. a textured quad covering the target, texels 1:1 with D3D's half-pixel convention
    uint32_t out = galloc(4);
    check(com(dev, DEV_CreateTexture, 8, W, H, 1, 0, FMT_A8R8G8B8, POOL_MANAGED, out, 0) == D3D_OK, "CreateTexture");
    uint32_t tex = gptr(out), lr = galloc(8);
    check(com(tex, TEX_LockRect, 4, 0, lr, 0, 0) == D3D_OK, "texture LockRect");
    uint32_t pitch = gptr(lr), bits = gptr(lr + 4);
    check(pitch >= 4 * W && bits != 0, "locked rect");
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) d3d9_wr32(bits + (uint32_t)y * pitch + 4 * (uint32_t)x, texel(x, y));
    check(com(tex, TEX_UnlockRect, 1, 0) == D3D_OK, "texture UnlockRect");

    // positions in clip space shifted by half a pixel up-left, as D3D9 code does for 1:1 texels
    float hx = 1.0f / W, hy = 1.0f / H;
    float quad[4][6] = {
        {-1 - hx, 1 + hy, 0.5f, 1, 0, 0}, {1 - hx, 1 + hy, 0.5f, 1, 1, 0},
        {-1 - hx, -1 + hy, 0.5f, 1, 0, 1}, {1 - hx, -1 + hy, 0.5f, 1, 1, 1},
    };
    check(com(dev, DEV_CreateVertexBuffer, 6, sizeof quad, USAGE_WRITEONLY, 0, POOL_DEFAULT, out, 0) == D3D_OK, "CreateVertexBuffer");
    uint32_t vb = gptr(out);
    check(com(vb, BUF_Lock, 4, 0, 0, out, 0) == D3D_OK, "VB Lock");
    memcpy(RC32_H(gptr(out)), quad, sizeof quad);
    check(com(vb, BUF_Unlock, 0) == D3D_OK, "VB Unlock");
    uint8_t de[3][8] = {{0, 0, 0, 0, DT_FLOAT4, 0, DU_POSITION, 0}, {0, 0, 16, 0, DT_FLOAT2, 0, DU_TEXCOORD, 0},
                        {0xFF, 0, 0, 0, DT_UNUSED, 0, 0, 0}};
    check(com(dev, DEV_CreateVertexDeclaration, 2, gcopy(de, sizeof de), out) == D3D_OK, "CreateVertexDeclaration");
    uint32_t decl = gptr(out);
    check(com(dev, DEV_CreateVertexShader, 2, gcopy(vs20, sizeof vs20), out) == D3D_OK, "CreateVertexShader vs_2_0");
    uint32_t vs = gptr(out);
    check(com(dev, DEV_CreatePixelShader, 2, gcopy(ps20, sizeof ps20), out) == D3D_OK, "CreatePixelShader ps_2_0");
    uint32_t ps = gptr(out);

    check(com(dev, DEV_Clear, 6, 0, 0, CLEAR_TARGET | CLEAR_ZBUFFER, 0xFFFF0000u, fbits(1.0f), 0) == D3D_OK, "Clear");
    check(com(dev, DEV_BeginScene, 0) == D3D_OK, "BeginScene");
    com(dev, DEV_SetRenderState, 2, RS_ZENABLE, 0);
    com(dev, DEV_SetRenderState, 2, RS_CULLMODE, 1);
    com(dev, DEV_SetVertexDeclaration, 1, decl);
    com(dev, DEV_SetStreamSource, 4, 0, vb, 0, 24);
    com(dev, DEV_SetVertexShader, 1, vs);
    com(dev, DEV_SetPixelShader, 1, ps);
    com(dev, DEV_SetTexture, 2, 0, tex);
    com(dev, DEV_SetSamplerState, 3, 0, SS_MINFILTER, 1);
    com(dev, DEV_SetSamplerState, 3, 0, SS_MAGFILTER, 1);
    check(com(dev, DEV_DrawPrimitive, 3, PT_TRIANGLESTRIP, 0, 2) == D3D_OK, "DrawPrimitive");
    check(com(dev, DEV_EndScene, 0) == D3D_OK, "EndScene");

    check(com(dev, DEV_GetBackBuffer, 4, 0, 0, 0, out) == D3D_OK, "GetBackBuffer");
    uint32_t bb = gptr(out);
    uint32_t px[W * H];
    read_target(dev, bb, W, H, px);
    int bad = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (px[y * W + x] != texel(x, y)) {
                if (bad++ < 4) printf("  pixel (%d,%d) = %08x, want %08x\n", x, y, px[y * W + x], texel(x, y));
            }
    check(bad == 0, "textured quad: every pixel is its texel (%d wrong)", bad);

    // 2. Present: framebuffer 0 shows the back buffer upright (GL row 0 = bottom = D3D row H-1)
    check(com(dev, DEV_Present, 4, 0, 0, 0, 0) == D3D_OK, "Present");
    {
        uint8_t fb[W * H * 4];
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, fb);
        int fbad = 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                const uint8_t *p = fb + 4 * (y * W + x);
                uint32_t v = 0xFF000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
                if (v != texel(x, H - 1 - y)) fbad++;
            }
        check(fbad == 0, "Present: window framebuffer is the back buffer, upright (%d wrong)", fbad);
    }

    // 2b. A hidden window: Present keeps the period itself, and stops as soon as the window shows
    {
        uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        d3d9_set_hidden_period(20000000);
        for (int i = 0; i < 4; i++) com(dev, DEV_Present, 4, 0, 0, 0, 0);
        uint64_t t1 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        d3d9_set_hidden_period(0);
        for (int i = 0; i < 4; i++) com(dev, DEV_Present, 4, 0, 0, 0, 0);
        uint64_t t2 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        check(t1 - t0 >= 60000000, "Present: hidden, 4 frames take 3 periods (%llu ms)", (unsigned long long)((t1 - t0) / 1000000));
        check(!keeps_time() || t2 - t1 < 60000000, "Present: shown again, no wait (%llu ms)",
              (unsigned long long)((t2 - t1) / 1000000));
    }

    // 2c. RS_FPS: Present keeps the fixed period, shown or hidden, and no period again without it
    {
        uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        d3d9_set_fixed_period(10000000);
        for (int i = 0; i < 5; i++) com(dev, DEV_Present, 4, 0, 0, 0, 0);
        uint64_t t1 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        d3d9_set_hidden_period(50000000);
        for (int i = 0; i < 5; i++) com(dev, DEV_Present, 4, 0, 0, 0, 0);
        uint64_t t2 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        d3d9_set_fixed_period(0);
        d3d9_set_hidden_period(0);
        for (int i = 0; i < 5; i++) com(dev, DEV_Present, 4, 0, 0, 0, 0);
        uint64_t t3 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        check(t1 - t0 >= 50000000 && (!keeps_time() || t1 - t0 < 120000000),
              "Present: a fixed rate, 5 frames take 5 periods (%llu ms)", (unsigned long long)((t1 - t0) / 1000000));
        // (from the end of a wait, so the first of these periods is short by the time it took to wake up; under
        // 180 ms, as the hidden period would take 200 and more)
        check(t2 - t1 >= 40000000 && (!keeps_time() || t2 - t1 < 180000000),
              "Present: a fixed rate while hidden is still that rate (%llu ms)",
              (unsigned long long)((t2 - t1) / 1000000));
        check(!keeps_time() || t3 - t2 < 40000000, "Present: no fixed rate, no wait (%llu ms)",
              (unsigned long long)((t3 - t2) / 1000000));
    }

    // 3. vs_3_0 / ps_3_0 with constants, DrawIndexedPrimitive with a base vertex, into a
    // render-target texture, half of it through the viewport
    check(com(dev, DEV_CreateTexture, 8, W, H, 1, USAGE_RENDERTARGET, FMT_A8R8G8B8, POOL_DEFAULT, out, 0) == D3D_OK, "render target texture");
    uint32_t rtt = gptr(out);
    check(com(rtt, TEX_GetSurfaceLevel, 2, 0, out) == D3D_OK, "GetSurfaceLevel");
    uint32_t rts = gptr(out);
    check(com(dev, DEV_SetRenderTarget, 2, 0, rts) == D3D_OK, "SetRenderTarget");
    check(com(dev, DEV_Clear, 6, 0, 0, CLEAR_TARGET, 0xFF102030u, fbits(1.0f), 0) == D3D_OK, "Clear render target");
    uint32_t vp = galloc(24);
    uint32_t vpv[6] = {0, 0, W / 2, H, fbits(0.0f), fbits(1.0f)};
    memcpy(RC32_H(vp), vpv, 24);
    com(dev, DEV_SetViewport, 1, vp);
    float verts[8][4] = {{9, 9, 9, 1}, {9, 9, 9, 1}, {9, 9, 9, 1}, {9, 9, 9, 1},
                         {-1, 1, 0.5f, 1}, {1, 1, 0.5f, 1}, {-1, -1, 0.5f, 1}, {1, -1, 0.5f, 1}};
    check(com(dev, DEV_CreateVertexBuffer, 6, sizeof verts, USAGE_DYNAMIC, 0, POOL_DEFAULT, out, 0) == D3D_OK, "VB 2");
    uint32_t vb2 = gptr(out);
    com(vb2, BUF_Lock, 4, 0, 0, out, LOCK_DISCARD);
    memcpy(RC32_H(gptr(out)), verts, sizeof verts);
    com(vb2, BUF_Unlock, 0);
    uint16_t idx[6] = {0, 1, 2, 2, 1, 3};
    check(com(dev, DEV_CreateIndexBuffer, 6, sizeof idx, 0, FMT_INDEX16, POOL_DEFAULT, out, 0) == D3D_OK, "CreateIndexBuffer");
    uint32_t ib = gptr(out);
    com(ib, BUF_Lock, 4, 0, 0, out, 0);
    memcpy(RC32_H(gptr(out)), idx, sizeof idx);
    com(ib, BUF_Unlock, 0);
    uint8_t de2[2][8] = {{0, 0, 0, 0, DT_FLOAT4, 0, DU_POSITION, 0}, {0xFF, 0, 0, 0, DT_UNUSED, 0, 0, 0}};
    com(dev, DEV_CreateVertexDeclaration, 2, gcopy(de2, sizeof de2), out);
    uint32_t decl2 = gptr(out);
    check(com(dev, DEV_CreateVertexShader, 2, gcopy(vs30, sizeof vs30), out) == D3D_OK, "CreateVertexShader vs_3_0");
    uint32_t vs3 = gptr(out);
    check(com(dev, DEV_CreatePixelShader, 2, gcopy(ps30, sizeof ps30), out) == D3D_OK, "CreatePixelShader ps_3_0");
    uint32_t ps3 = gptr(out);
    float ident[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float color[4] = {0.25f, 0.5f, 0.75f, 1.0f};
    com(dev, DEV_SetVertexShaderConstantF, 3, 0, gcopy(ident, sizeof ident), 4);
    com(dev, DEV_SetPixelShaderConstantF, 3, 0, gcopy(color, sizeof color), 1);
    com(dev, DEV_SetVertexDeclaration, 1, decl2);
    com(dev, DEV_SetStreamSource, 4, 0, vb2, 0, 16);
    com(dev, DEV_SetIndices, 1, ib);
    com(dev, DEV_SetVertexShader, 1, vs3);
    com(dev, DEV_SetPixelShader, 1, ps3);
    com(dev, DEV_BeginScene, 0);
    check(com(dev, DEV_DrawIndexedPrimitive, 6, PT_TRIANGLELIST, 4, 0, 4, 0, 2) == D3D_OK, "DrawIndexedPrimitive");
    com(dev, DEV_EndScene, 0);
    read_target(dev, rts, W, H, px);
    int lbad = 0, rbad = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint32_t v = px[y * W + x];
            if (x < W / 2 && !near(v, 0xFF4080BFu, 1)) { if (lbad++ < 2) printf("  left (%d,%d) = %08x\n", x, y, v); }
            if (x >= W / 2 && v != 0xFF102030u) { if (rbad++ < 2) printf("  right (%d,%d) = %08x\n", x, y, v); }
        }
    check(lbad == 0, "vs_3_0/ps_3_0 constants fill the viewport (%d wrong)", lbad);
    check(rbad == 0, "outside the viewport keeps the clear colour (%d wrong)", rbad);

    // 4. sample the render target from the first quad: render-to-texture rows stay top first
    check(com(dev, DEV_SetRenderTarget, 2, 0, bb) == D3D_OK, "SetRenderTarget back buffer");
    com(dev, DEV_SetVertexDeclaration, 1, decl);
    com(dev, DEV_SetStreamSource, 4, 0, vb, 0, 24);
    com(dev, DEV_SetVertexShader, 1, vs);
    com(dev, DEV_SetPixelShader, 1, ps);
    com(dev, DEV_SetTexture, 2, 0, rtt);
    com(dev, DEV_BeginScene, 0);
    com(dev, DEV_DrawPrimitive, 3, PT_TRIANGLESTRIP, 0, 2);
    com(dev, DEV_EndScene, 0);
    uint32_t px2[W * H];
    read_target(dev, bb, W, H, px2);
    int sbad = 0;
    for (int k = 0; k < W * H; k++) if (px2[k] != px[k]) sbad++;
    check(sbad == 0, "render target sampled back unchanged (%d wrong)", sbad);

    // 5. state block, render state round trip, queries, DrawPrimitiveUP
    com(dev, DEV_SetRenderState, 2, RS_ALPHABLENDENABLE, 1);
    check(com(dev, DEV_CreateStateBlock, 2, SBT_ALL, out) == D3D_OK, "CreateStateBlock");
    uint32_t sb = gptr(out);
    com(dev, DEV_SetRenderState, 2, RS_ALPHABLENDENABLE, 0);
    com(sb, SB_Apply, 0);
    com(dev, DEV_GetRenderState, 2, RS_ALPHABLENDENABLE, out);
    check(gptr(out) == 1, "state block restores a render state");
    com(dev, DEV_SetRenderState, 2, RS_ALPHABLENDENABLE, 0);
    check(com(dev, DEV_CreateQuery, 2, QT_EVENT, out) == D3D_OK, "CreateQuery event");
    uint32_t q = gptr(out);
    // an event is reached at once, or (on Linux, where dynamic buffers upload unsynchronized) once the GPU has done
    // the commands before it: S_FALSE till then, for a NULL pData too
#ifdef __linux__
    uint64_t events_was = d3d9_events[0];
    int fenced = d3d9_buffer_unsync() && !(getenv("LP_D3D9_EAGER") && *getenv("LP_D3D9_EAGER") == '1');
#endif
    for (int pass = 0; pass < 2; pass++) {
        com(q, Q_Issue, 1, ISSUE_END);
        uint32_t hr;
        int polls = 0;
        while ((hr = pass ? com(q, Q_GetData, 3, 0, 0, 1) : com(q, Q_GetData, 3, out, 4, 1)) == S_FALSE_ &&
               polls++ < 50000)
            nanosleep(&(struct timespec){0, 100000}, 0);
        check(hr == D3D_OK, "event query %d reached (%d polls)", pass, polls);
        check(com(q, Q_GetData, 3, out, 4, 1) == D3D_OK && gptr(out) == 1, "event query %d signalled", pass);
    }
#ifdef __linux__
    check(d3d9_events[0] - events_was == (uint64_t)(fenced ? 2 : 0), "event queries %s the GPU",
          fenced ? "wait for" : "don't wait for");
#endif
    check(com(dev, DEV_DrawPrimitiveUP, 4, PT_TRIANGLESTRIP, 2, gcopy(quad, sizeof quad), 24) == D3D_OK, "DrawPrimitiveUP");
    read_target(dev, bb, W, H, px);
    bad = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (px[y * W + x] != px2[y * W + x]) bad++;
    check(bad == 0, "DrawPrimitiveUP draws like the vertex buffer (%d wrong)", bad);

    // 6. a dynamic vertex buffer as the game streams into it: every lock of the whole buffer
    // (offset 0, size 0), DISCARD then NOOVERWRITE appends, each drawn before the next lock (indexed
    // with a base vertex, and not indexed), then a plain lock overwriting the first quad. Uploads
    // happen at the draws (d3d9_buffer_sync): each quarter of the target must show its quad. On
    // Linux, then the last quad again: a NOOVERWRITE lock over the second quad's vertices (which D3D9
    // allows after the plain lock), a DISCARD, a NOOVERWRITE; and each draw's upload goes the way its
    // locks allow (unsynchronized, or glBufferSubData from a plain lock until a DISCARD), with
    // glBufferSubData always where the layer says so (LP_D3D9_UNSYNC=0, Mesa's own thread), and none
    // at the draws with LP_D3D9_EAGER=1, nor on Vulkan, which reads the guest copy itself (d3d9_resource.c).
    {
#ifdef __linux__
        const char *unsync_env = getenv("LP_D3D9_UNSYNC"), *eager_env = getenv("LP_D3D9_EAGER");
        int unsync = d3d9_buffer_unsync(), lazy = !(eager_env && *eager_env == '1') && rs_gfx_backend() == RS_GFX_GL;
        if (unsync_env && *unsync_env == '0') check(!unsync, "LP_D3D9_UNSYNC=0: uploads with glBufferSubData");
        if (unsync_env && *unsync_env == '1') check(unsync, "LP_D3D9_UNSYNC=1: uploads unsynchronized");
        printf("dynamic buffers' uploads at draws: %s\n", unsync ? "unsynchronized" : "with glBufferSubData");
#endif
        check(com(dev, DEV_SetRenderTarget, 2, 0, rts) == D3D_OK, "SetRenderTarget (streaming)");
        uint32_t vpf[6] = {0, 0, W, H, fbits(0.0f), fbits(1.0f)};
        memcpy(RC32_H(vp), vpf, 24);
        com(dev, DEV_SetViewport, 1, vp);
        com(dev, DEV_Clear, 6, 0, 0, CLEAR_TARGET, 0xFF102030u, fbits(1.0f), 0);
        check(com(dev, DEV_CreateVertexBuffer, 6, 4096, USAGE_DYNAMIC | USAGE_WRITEONLY, 0, POOL_DEFAULT, out, 0) == D3D_OK,
              "VB 3 (dynamic)");
        uint32_t vb3 = gptr(out);
        com(dev, DEV_SetVertexDeclaration, 1, decl2);
        com(dev, DEV_SetStreamSource, 4, 0, vb3, 0, 16);
        com(dev, DEV_SetIndices, 1, ib);
        com(dev, DEV_SetVertexShader, 1, vs3);
        com(dev, DEV_SetPixelShader, 1, ps3);
        com(dev, DEV_BeginScene, 0);
        // quarter q of the target, as vertices first..first+3 (a strip and the {0,1,2,2,1,3} list)
#ifdef __linux__
        const int steps = 7;
#else
        const int steps = 4;
#endif
        for (int step = 0; step < steps; step++) {
            static const uint32_t flags[7] = {LOCK_DISCARD, LOCK_NOOVERWRITE, LOCK_NOOVERWRITE, 0,
                                              LOCK_NOOVERWRITE, LOCK_DISCARD, LOCK_NOOVERWRITE};
            static const int first[7] = {0, 4, 8, 0, 4, 0, 4}, quarter[7] = {0, 1, 2, 3, 3, 3, 3};
#ifdef __linux__
            static const int waits[7] = {0, 0, 0, 1, 1, 0, 0};  // its upload with glBufferSubData
            uint64_t was[2] = {d3d9_buffer_uploads[0][0], d3d9_buffer_uploads[1][0]};
#endif
            check(com(vb3, BUF_Lock, 4, 0, 0, out, flags[step]) == D3D_OK, "VB 3 lock %d", step);
            float *v = (float *)RC32_H(gptr(out)) + first[step] * 4;
            float x0 = -1 + 0.5f * (float)quarter[step], x1 = x0 + 0.5f;
            float q[4][4] = {{x0, 1, 0.5f, 1}, {x1, 1, 0.5f, 1}, {x0, -1, 0.5f, 1}, {x1, -1, 0.5f, 1}};
            memcpy(v, q, sizeof q);
            com(vb3, BUF_Unlock, 0);
            if (step == 2) check(com(dev, DEV_DrawPrimitive, 3, PT_TRIANGLESTRIP, first[step], 2) == D3D_OK, "VB 3 draw %d", step);
            else check(com(dev, DEV_DrawIndexedPrimitive, 6, PT_TRIANGLELIST, first[step], 0, 4, 0, 2) == D3D_OK, "VB 3 draw %d", step);
#ifdef __linux__
            int k = d3d9_buffer_mapped() ? 0
                    : unsync             ? waits[step]
                                         : 1;  // (mapped: other storage, never glBufferSubData)
            uint64_t got[2] = {d3d9_buffer_uploads[0][0] - was[0], d3d9_buffer_uploads[1][0] - was[1]};
            check(got[k] == (uint64_t)lazy && got[!k] == 0,
                  "VB 3 draw %d: %d upload %s (%llu unsynchronized, %llu with glBufferSubData)", step, lazy,
                  k ? "with glBufferSubData" : "unsynchronized", (unsigned long long)got[0],
                  (unsigned long long)got[1]);
#endif
        }
        com(dev, DEV_EndScene, 0);
        read_target(dev, rts, W, H, px);
        int qbad[4] = {0, 0, 0, 0};
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                int qx = x * 4 / W;
                if (!near(px[y * W + x], 0xFF4080BFu, 1) && qbad[qx]++ < 1) printf("  quarter %d (%d,%d) = %08x\n", qx, x, y, px[y * W + x]);
            }
        for (int k = 0; k < 4; k++) check(qbad[k] == 0, "streamed quad %d drawn from its lock (%d wrong)", k, qbad[k]);
        com(vb3, RES_Release, 0);
        check(com(dev, DEV_SetRenderTarget, 2, 0, bb) == D3D_OK, "SetRenderTarget back buffer again");
    }

    minmax();
    index_ranges(dev, bb, rts, decl2, vs3, ps3);
    fills(dev, bb, rts, decl2, vs3, ps3);
#ifdef __linux__
    antialiasing(dev, bb, rts, decl2, vs3, ps3);
    antialiasing_live(dev, bb, rts, W, H, decl2, vs3, ps3);
#endif
    formats(dev, bb, rts, vb, decl, vs, ps);
    fixed_function(dev, bb, tex, vb, vs, ps);
    if (corpus_dir) corpus(dev, corpus_dir);
#ifdef __linux__
    two_threads(dev, bb, rts, vb, decl, vs, ps);
    lock_passed(dev);
#endif
    // nothing above left an OpenGL error (with RS_GL_CHECK=1: no call made one)
    GLenum gl_error = glGetError();
    check(gl_error == 0, "no OpenGL error left (0x%04x)", gl_error);

    // a Reset to a full-screen back buffer of another size: the game's settings are told of it (a full-screen device
    // they follow, win32_overrides.c)
    ppv[0] = 2 * W, ppv[1] = 2 * H, ppv[8] = 0;
    memcpy(RC32_H(pp), ppv, sizeof ppv);
    check(com(dev, DEV_Reset, 1, pp) == D3D_OK, "Reset to a full-screen %dx%d", 2 * W, 2 * H);
    check(game_devices == 2 && game_w == 2 * W && game_h == 2 * H && !game_windowed,
          "the game's settings told of the Reset's full-screen %dx%d (%d told, %dx%d, windowed %d)", 2 * W, 2 * H,
          game_devices, game_w, game_h, game_windowed);
#ifdef __linux__
    check(com(dev, DEV_GetBackBuffer, 4, 0, 0, 0, out) == D3D_OK, "GetBackBuffer after the Reset");
    uint32_t bb2 = gptr(out);
    antialiasing_live(dev, bb2, rts, 2 * W, 2 * H, decl2, vs3, ps3);
    com(bb2, RES_Release, 0);
#endif

    // release everything; the device goes last
    uint32_t objs[] = {sb, q, ib, vb2, decl2, vs3, ps3, rtt, vb, decl, vs, ps, tex, bb};
    com(rts, RES_Release, 0);
    for (size_t k = 0; k < sizeof objs / sizeof objs[0]; k++) com(objs[k], RES_Release, 0);
    com(dev, DEV_Release, 0);
    com(d3d, D3D_Release, 0);
done:
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}

// --- the vertex ranges of indexed draws --------------------------------------------------------------
// The vector form of the smallest and largest index against the plain one: every length and alignment, with the
// values an ordering by a sign would get wrong
static void minmax(void) {
    static uint16_t v[256];
    uint32_t r = 1;
    int bad = 0;
    for (int round = 0; round < 400; round++) {
        for (int k = 0; k < 256; k++) {
            static const uint16_t edge[6] = {0, 1, 0x7fff, 0x8000, 0x8001, 0xffff};
            r = r * 1664525u + 1013904223u;
            v[k] = round & 1 ? edge[(r >> 16) % 6] : round & 2 ? (uint16_t)(0x7f80 + (r >> 24)) : (uint16_t)(r >> 16);
        }
        for (uint32_t n = 1; n <= 200; n++) {
            uint32_t mn, mx, pmn, pmx, at = (r >> 8) % 8;
            d3d9_minmax16(v + at, n, &mn, &mx);
            d3d9_minmax16_plain(v + at, n, &pmn, &pmx);
            bad += mn != pmn || mx != pmx;
        }
    }
    check(bad == 0, "smallest and largest index, eight at a time and one by one (%d differ)", bad);
}

// Quads from a dynamic vertex buffer, whose vertices go to the GPU at the draw that reads them (d3d9_buffer_sync), by an
// index buffer drawn in parts. A quarter of the target each: all its pixels only when the draw found the range of its
// own indices, asked for the first time or again, after the index buffer was written anew (the same part, other
// vertices) and after a draw made while it was locked.
static void index_ranges(uint32_t dev, uint32_t bb, uint32_t rts, uint32_t decl, uint32_t vs, uint32_t ps) {
    uint32_t out = galloc(4), px[W * H];
    check(com(dev, DEV_SetRenderTarget, 2, 0, rts) == D3D_OK, "SetRenderTarget (index ranges)");
    check(com(dev, DEV_CreateVertexBuffer, 6, 64 * 16, USAGE_DYNAMIC | USAGE_WRITEONLY, 0, POOL_DEFAULT, out, 0) == D3D_OK, "VB 4");
    uint32_t vb = gptr(out);
    enum { NIDX = 3 * 40 };
    check(com(dev, DEV_CreateIndexBuffer, 6, 2 * NIDX * 2, USAGE_WRITEONLY, FMT_INDEX16, POOL_DEFAULT, out, 0) == D3D_OK, "IB 2");
    uint32_t ib = gptr(out);
    com(dev, DEV_SetVertexDeclaration, 1, decl);
    com(dev, DEV_SetStreamSource, 4, 0, vb, 0, 16);
    com(dev, DEV_SetIndices, 1, ib);
    com(dev, DEV_SetVertexShader, 1, vs);
    com(dev, DEV_SetPixelShader, 1, ps);
    com(dev, DEV_BeginScene, 0);
    static const uint16_t quad[6] = {0, 1, 2, 2, 1, 3};
    for (int step = 0; step < 6; step++) {
        // the vertices of quads 0..7, all new, those that this step doesn't draw outside the target
        int part = step & 1, first = step < 2 ? 4 * step : step < 4 ? 16 + 4 * step : 4 * (step - 3), q = step & 3;
        if (step != 4) {  // step 4: the indices are written, a draw comes before the Unlock, then step 5's after it
            com(dev, DEV_Clear, 6, 0, 0, CLEAR_TARGET, 0xFF102030u, fbits(1.0f), 0);
            check(com(vb, BUF_Lock, 4, 0, 0, out, step ? LOCK_NOOVERWRITE : LOCK_DISCARD) == D3D_OK, "VB 4 lock %d", step);
            float *v = RC32_H(gptr(out));
            for (int k = 0; k < 64; k++) memcpy(v + 4 * k, (float[4]){9, 9, 9, 1}, 16);
            float x0 = -1 + 0.5f * (float)q, x1 = x0 + 0.5f;
            float w[4][4] = {{x0, 1, 0.5f, 1}, {x1, 1, 0.5f, 1}, {x0, -1, 0.5f, 1}, {x1, -1, 0.5f, 1}};
            memcpy(v + 4 * first, w, sizeof w);
            com(vb, BUF_Unlock, 0);
        }
        if (step == 0 || step == 2 || step == 4) {  // both parts: this step's quad and the next one's, NIDX indices each
            int next = step < 2 ? 4 * (step + 1) : step < 4 ? 16 + 4 * (step + 1) : 4 * (step + 1 - 3);
            check(com(ib, BUF_Lock, 4, 0, 0, out, 0) == D3D_OK, "IB 2 lock %d", step);
            uint16_t *i = RC32_H(gptr(out));
            for (int k = 0; k < NIDX; k++) i[k] = (uint16_t)(first + quad[k % 6]), i[NIDX + k] = (uint16_t)(next + quad[k % 6]);
            if (step == 4) {  // (a draw D3D9 has no answer for; what it leaves behind is what counts)
                com(dev, DEV_DrawIndexedPrimitive, 6, PT_TRIANGLELIST, 0, 0, 64, NIDX, NIDX / 3);
                com(ib, BUF_Unlock, 0);
                continue;
            }
            com(ib, BUF_Unlock, 0);
        }
        for (int again = 0; again < 2; again++)
            check(com(dev, DEV_DrawIndexedPrimitive, 6, PT_TRIANGLELIST, 0, 0, 64, part ? NIDX : 0, NIDX / 3) == D3D_OK, "indexed draw %d", step);
        read_target(dev, rts, W, H, px);
        int bad = 0;
        for (int k = 0; k < W * H; k++) bad += (k % W) * 4 / W == q ? !near(px[k], 0xFF4080BFu, 1) : px[k] != 0xFF102030u;
        check(bad == 0, "an indexed draw's vertices, step %d (%d wrong)", step, bad);
    }
    com(dev, DEV_EndScene, 0);
    com(dev, DEV_SetIndices, 1, 0);
    com(ib, RES_Release, 0);
    com(vb, RES_Release, 0);
    check(com(dev, DEV_SetRenderTarget, 2, 0, bb) == D3D_OK, "SetRenderTarget back buffer (index ranges)");
}

// --- buffers filled at once --------------------------------------------------------------------------
// d3d9_buffer_fill, the native drawing's (win32_draw.c), against what the same Lock, writes and Unlock leave: quads
// filled into a dynamic and a static vertex buffer and drawn, and after a fill, which on Linux goes past the guest's
// copy, locks of every kind: what they read, and what is drawn of the bytes they didn't write.
static void quad_at(float *v, int q) {
    float x0 = -1 + 0.5f * (float)q, x1 = x0 + 0.5f;
    float w[4][4] = {{x0, 1, 0.5f, 1}, {x1, 1, 0.5f, 1}, {x0, -1, 0.5f, 1}, {x1, -1, 0.5f, 1}};
    memcpy(v, w, sizeof w);
}
// the quads of MASK drawn from vertices 4 * k on, and the target looked at: the quarters of SHOWN and no others
static void draw_quads(uint32_t dev, uint32_t rts, int mask, int shown, const char *what) {
    uint32_t px[W * H];
    com(dev, DEV_Clear, 6, 0, 0, CLEAR_TARGET, 0xFF102030u, fbits(1.0f), 0);
    com(dev, DEV_BeginScene, 0);
    for (int k = 0; k < 4; k++)
        if (mask >> k & 1) com(dev, DEV_DrawPrimitive, 3, PT_TRIANGLESTRIP, 4 * k, 2);
    com(dev, DEV_EndScene, 0);
    read_target(dev, rts, W, H, px);
    int bad = 0;
    for (int k = 0; k < W * H; k++) bad += shown >> ((k % W) * 4 / W) & 1 ? !near(px[k], 0xFF4080BFu, 1) : px[k] != 0xFF102030u;
    check(bad == 0, "filled buffers: %s (%d wrong)", what, bad);
}
static void owed(uint32_t dev, uint32_t rts);
static void fills(uint32_t dev, uint32_t bb, uint32_t rts, uint32_t decl, uint32_t vs, uint32_t ps) {
    uint32_t out = galloc(4);
    check(com(dev, DEV_SetRenderTarget, 2, 0, rts) == D3D_OK, "SetRenderTarget (fills)");
    com(dev, DEV_SetVertexDeclaration, 1, decl);
    com(dev, DEV_SetVertexShader, 1, vs);
    com(dev, DEV_SetPixelShader, 1, ps);
    for (int dynamic = 0; dynamic < 2; dynamic++) {
        const char *kind = dynamic ? "dynamic" : "static";
        enum { SIZE = 16 * 16 };
        check(com(dev, DEV_CreateVertexBuffer, 6, SIZE, (dynamic ? USAGE_DYNAMIC : 0) | USAGE_WRITEONLY, 0, POOL_DEFAULT, out, 0) == D3D_OK,
              "VB 5 (%s)", kind);
        uint32_t vb = gptr(out);
        d3d9_buffer *b = (d3d9_buffer *)d3d9_obj_get(vb, D3D9K_VB);
        com(dev, DEV_SetStreamSource, 4, 0, vb, 0, 16);
        float q[16];
        char what[80];
#define FILL(k, flags) (quad_at(q, k), d3d9_dev_lock(b->dev), d3d9_buffer_fill(b, 64 * (k), q, 64, flags, 0, 64))
#define DRAWN(mask, ...) (snprintf(what, sizeof what, __VA_ARGS__), draw_quads(dev, rts, mask, mask, what))
        int did = FILL(0, dynamic ? LOCK_DISCARD : 0);
        d3d9_dev_unlock(b->dev);
        check(did, "%s: filled", kind);
        DRAWN(1, "%s, a fill", kind);
        did = FILL(1, dynamic ? LOCK_NOOVERWRITE : 0);
        d3d9_dev_unlock(b->dev);
        DRAWN(3, "%s, a fill after another", kind);
        // a lock that writes the third quad alone, then one that writes the fourth: the first two are the fills'
        for (int k = 2; k < 4; k++) {
            check(com(vb, BUF_Lock, 4, 0, 0, out, dynamic && k == 2 ? LOCK_NOOVERWRITE : 0) == D3D_OK, "%s: a lock after fills", kind);
            quad_at(q, k);
            memcpy(RC32_H(gptr(out) + 64 * (uint32_t)k), q, 64);
            check(!d3d9_buffer_fill(b, 0, q, 64, 0, 0, 64), "%s: a locked buffer isn't filled", kind);
            com(vb, BUF_Unlock, 0);
            DRAWN((2 << k) - 1, "%s, lock %d after fills", kind, k - 1);
        }
        // fills again, over what the locks wrote; then what a reader sees
        did = FILL(2, dynamic ? LOCK_NOOVERWRITE : 0);
        did &= FILL(0, dynamic ? LOCK_NOOVERWRITE : 0);
        d3d9_dev_unlock(b->dev);
        d3d9_dev_unlock(b->dev);
        check(did, "%s: filled again", kind);
        DRAWN(15, "%s, fills after locks", kind);
        check(com(vb, BUF_Lock, 4, 0, 0, out, LOCK_READONLY) == D3D_OK, "%s: a read lock after fills", kind);
        int bad = 0;
        for (int k = 0; k < 4; k++) quad_at(q, k), bad += memcmp(RC32_H(gptr(out) + 64 * (uint32_t)k), q, 64) != 0;
        com(vb, BUF_Unlock, 0);
        check(bad == 0, "%s: a read lock after fills sees them (%d quads don't)", kind, bad);
        DRAWN(15, "%s, after a read lock", kind);
        check(!d3d9_buffer_fill(b, SIZE - 32, q, 64, 0, 0, 64) && !d3d9_buffer_fill(b, SIZE + 1, q, 0, 0, 0, 0),
              "%s: no fill past the end", kind);
        // fills of which the draws read a part: the second quad alone, then the third and fourth, each with the others'
        // vertices somewhere else
        for (int r = 0; r < 2; r++) {
            float four[64], *at = r ? four + 32 : four + 16;
            for (int k = 0; k < 4; k++) quad_at(four + 16 * k, 3 - k);
            d3d9_dev_lock(b->dev);
            d3d9_buffer_fill(b, 0, four, 256, dynamic ? LOCK_DISCARD : 0, 0, 256);
            quad_at(at, r ? 2 : 1);
            if (r) quad_at(at + 16, 3);
            did = d3d9_buffer_fill(b, 0, four, 256, 0, r ? 128 : 64, r ? 256 : 128);
            d3d9_dev_unlock(b->dev);
            check(did, "%s: a part filled", kind);
            DRAWN(r ? 12 : 2, "%s, a fill of what is read, %d", kind, r);
        }
        d3d9_dev_lock(b->dev);
        did = d3d9_buffer_fill(b, 0, q, 64, dynamic ? LOCK_DISCARD : 0, 64, 64) && d3d9_buffer_fill(b, 0, q, 64, 0, 90, 70);
        d3d9_dev_unlock(b->dev);
        check(did, "%s: a fill of nothing", kind);
        if (dynamic) {
            did = FILL(3, LOCK_DISCARD);
            d3d9_dev_unlock(b->dev);
            DRAWN(8, "dynamic, a fill with new storage");
            check(com(vb, BUF_Lock, 4, 0, 0, out, LOCK_DISCARD) == D3D_OK, "dynamic: a discarding lock after a fill");
            for (int k = 0; k < 2; k++) quad_at(q, k), memcpy(RC32_H(gptr(out) + 64 * (uint32_t)k), q, 64);
            com(vb, BUF_Unlock, 0);
            DRAWN(3, "dynamic, a discarding lock after a fill");
            did = FILL(2, LOCK_NOOVERWRITE);  // (the lock's bytes were not all uploaded: none was drawn of the third)
            d3d9_dev_unlock(b->dev);
            DRAWN(7, "dynamic, a fill after a discarding lock");
        }
        com(dev, DEV_SetStreamSource, 4, 0, 0, 0, 0);
        com(vb, RES_Release, 0);
    }
    // what nobody has written of a buffer is zeros on the GPU's side as on the guest's, where a driver would hand out
    // storage with another buffer's bytes in it
    enum { ROOM = 65536 };
    int stale = 0;
    for (int r = 0; r < 16; r++) {
        GLuint junk[4];
        uint32_t quad[16] = {1};
        void *bytes = malloc(ROOM);
        memset(bytes, 0xa5, ROOM);
        glGenBuffers(4, junk);
        for (int k = 0; k < 4; k++) glBindBuffer(GL_ARRAY_BUFFER, junk[k]), glBufferData(GL_ARRAY_BUFFER, ROOM, bytes, GL_STATIC_DRAW);
        glFinish();
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glDeleteBuffers(4, junk);
        free(bytes);
        com(dev, DEV_CreateVertexBuffer, 6, ROOM, USAGE_WRITEONLY, 0, POOL_DEFAULT, out, 0);
        uint32_t vb = gptr(out);
        d3d9_buffer *b = (d3d9_buffer *)d3d9_obj_get(vb, D3D9K_VB);
        d3d9_dev_lock(b->dev);
        d3d9_buffer_fill(b, 64, quad, 64, 0, 0, 64);
#ifdef __linux__
        if (!b->shared)  // (Vulkan reads the guest's copy: nothing is ever aside)
            b->aside_lo = 0, b->aside_hi = ROOM;  // (so that a lock brings all of it back)
#endif
        d3d9_dev_unlock(b->dev);
        check(com(vb, BUF_Lock, 4, 0, 0, out, LOCK_READONLY) == D3D_OK, "a filled buffer locked to be read");
        const uint8_t *p = RC32_H(gptr(out));
        for (int k = 0; k < ROOM; k++) stale += p[k] != (k == 64);
        com(vb, BUF_Unlock, 0);
        com(vb, RES_Release, 0);
    }
    check(stale == 0, "a new buffer's bytes that nobody wrote are zeros (%d aren't)", stale);
    owed(dev, rts);
    check(com(dev, DEV_SetRenderTarget, 2, 0, bb) == D3D_OK, "SetRenderTarget back buffer (fills)");
}
#undef FILL
#undef DRAWN

// A static buffer written again and again (d3d9_buffer_from): on Linux each draw copies what it reads that isn't copied
// yet, from where the game has it. In SRC every PLACE has four quads, turned round with each new writing, so that a draw
// that meets the last one's bytes shows other quarters.
enum { OWED = 65536, PLACES = 16, APART = OWED / PLACES };
static float *owed_src;
static int owed_turn;
static void owed_new(void) {
    owed_turn++;
    for (int p = 0; p < PLACES; p++)
        for (int k = 0; k < 4; k++) quad_at(owed_src + (p * APART + 64 * k) / 4, (k + owed_turn + p) & 3);
}
static int owed_shown(int p, int mask) {
    int shown = 0;
    for (int k = 0; k < 4; k++)
        if (mask >> k & 1) shown |= 1 << ((k + owed_turn + p) & 3);
    return shown;
}
static void owed(uint32_t dev, uint32_t rts) {
    uint32_t out = galloc(4);
    check(com(dev, DEV_CreateVertexBuffer, 6, OWED, USAGE_WRITEONLY, 0, POOL_MANAGED, out, 0) == D3D_OK, "VB 6 (owed)");
    uint32_t vb = gptr(out);
    d3d9_buffer *b = (d3d9_buffer *)d3d9_obj_get(vb, D3D9K_VB);
    owed_src = calloc(1, OWED);
    char what[80];
    int took = 0;
#define SENT() (owed_new(), d3d9_dev_lock(b->dev), took = d3d9_buffer_from(b, owed_src, OWED), \
                took || d3d9_buffer_fill(b, 0, owed_src, OWED, 0, 0, OWED), d3d9_dev_unlock(b->dev))
#define AT(p, mask, ...) (com(dev, DEV_SetStreamSource, 4, 0, vb, (p) * APART, 16), snprintf(what, sizeof what, __VA_ARGS__), \
                          draw_quads(dev, rts, mask, owed_shown(p, mask), what))
    SENT();
    check(!took, "written for the first time: all of it goes");
    AT(0, 15, "owed: the first");
    SENT();
#ifdef __linux__
    const char *f = getenv("LP_D3D9_FILL"), *e = getenv("LP_D3D9_EAGER");
    int owing = !(f && (*f == '0' || *f == 'a')) && !(e && *e == '1') && !b->shared;  // (Vulkan reads the guest's copy)
    check(took == owing, "written again: %s", owing ? "what draws read goes" : "all of it goes");
    uint64_t bytes = d3d9_buffer_uploads[0][1] + d3d9_buffer_uploads[1][1];
#endif
    AT(0, 1, "owed: a quad");
    AT(0, 1, "owed: the same again");
    AT(0, 6, "owed: more of it");
    AT(3, 8, "owed: far off");
    AT(0, 15, "owed: all of the first place");
#ifdef __linux__
    bytes = d3d9_buffer_uploads[0][1] + d3d9_buffer_uploads[1][1] - bytes;
    check(!owing || (bytes >= 256 && bytes < 2048), "owed: %u bytes copied of %u", (uint32_t)bytes, OWED);
#endif
    for (int r = 0; r < 4; r++) {  // (one place alone, another the next time, and the first again)
        SENT();
        AT(r & 1 ? 9 : 5, 15, "owed: one place or the other, %d", r);
    }
    for (int r = 0; r < 3; r++) {  // (what was read the last time goes first, and is not what is read now)
        SENT();
        AT(r, 15, "owed: place %d", r);
        AT(0, 9, "owed: place 0 after %d", r);
        for (int k = 0; k < 2 * PLACES; k++) AT((k * 7 + r) % PLACES, 1 + (k & 7), "owed: many places, %d of %d", k, r);
    }
    SENT();
    AT(2, 3, "owed: before a read lock");
    check(com(vb, BUF_Lock, 4, 0, 0, out, LOCK_READONLY) == D3D_OK, "owed: a read lock");
    check(!memcmp(RC32_H(gptr(out)), owed_src, OWED), "owed: a read lock sees all of it");
    com(vb, BUF_Unlock, 0);
    float *kept = malloc(OWED);  // (from here on the game may do with its own as it likes)
    memcpy(kept, owed_src, OWED);
    memset(owed_src, 0, OWED);
    AT(2, 15, "owed: after a read lock");
    AT(5, 15, "owed: another place after a read lock");
    memcpy(owed_src, kept, OWED);
    SENT();
    AT(1, 1, "owed: before a lock that writes");
    check(com(vb, BUF_Lock, 4, APART, 64, out, 0) == D3D_OK, "owed: a lock that writes");
    quad_at((float *)RC32_H(gptr(out)), (owed_turn + 1 + 3) & 3);  // (the first quad of place 1, where its fourth is)
    com(vb, BUF_Unlock, 0);
#ifdef __linux__
    uint64_t past = d3d9_buffer_uploads[0][0], after = d3d9_buffer_uploads[1][0];
#endif
    memset(owed_src, 0, OWED);
    com(dev, DEV_SetStreamSource, 4, 0, vb, APART, 16);
    draw_quads(dev, rts, 1, owed_shown(1, 8), "owed: what the lock wrote");
    draw_quads(dev, rts, 14, owed_shown(1, 14), "owed: beside what the lock wrote");
    AT(9, 15, "owed: another place after a lock that wrote");
#ifdef __linux__  // (a draw before the lock may still read what it wrote over)
    check(d3d9_buffer_uploads[0][0] == past, "owed: what is copied after a lock that wrote waits its turn");
    check(!owing || d3d9_buffer_uploads[1][0] > after, "owed: and something was still to copy");
#endif
    SENT();
    AT(4, 1, "owed: before a fill of a part");
    float q[16];
    quad_at(q, (owed_turn + 4 + 1) & 3);
    d3d9_dev_lock(b->dev);
    check(d3d9_buffer_fill(b, 4 * APART, q, 64, 0, 0, 64), "owed: a fill of a part");
    d3d9_dev_unlock(b->dev);
    memset(owed_src, 0, OWED);
    com(dev, DEV_SetStreamSource, 4, 0, vb, 4 * APART, 16);
    draw_quads(dev, rts, 1, owed_shown(4, 2), "owed: what the fill wrote");
    AT(4, 14, "owed: beside what the fill wrote");
    AT(11, 15, "owed: another place after a fill");
    check(com(vb, BUF_Lock, 4, 0, 0, out, LOCK_READONLY) == D3D_OK, "owed: a read lock after a fill");
    check(!memcmp(RC32_H(gptr(out) + 4 * APART), q, 64), "owed: a read lock sees the fill");
    quad_at(q, (owed_turn + 11) & 3);
    check(!memcmp(RC32_H(gptr(out) + 11 * APART), q, 64), "owed: and what was there before it");
    com(vb, BUF_Unlock, 0);
    SENT();
    d3d9_dev_lock(b->dev);
    owed_new();
    check(d3d9_buffer_fill(b, 0, owed_src, OWED, 0, 0, OWED), "owed: a fill of all of it");
    d3d9_dev_unlock(b->dev);
    AT(6, 15, "owed: after a fill of all of it");
#ifdef __linux__
    if (f && *f == 'c') {  // the check itself: it has seen nothing wrong so far, and does see it
        check(d3d9_buffer_checks[0] > 100 && !d3d9_buffer_checks[1] && !d3d9_buffer_checks[2],
              "fills checked: %u reads, %u, %u", (uint32_t)d3d9_buffer_checks[0], (uint32_t)d3d9_buffer_checks[1],
              (uint32_t)d3d9_buffer_checks[2]);
        d3d9_dev_lock(b->dev);
        d3d9_buffer_fill(b, 0, owed_src, OWED, 0, 16, OWED);
        d3d9_dev_unlock(b->dev);
        com(dev, DEV_SetStreamSource, 4, 0, vb, 0, 16);
        com(dev, DEV_DrawPrimitive, 3, PT_TRIANGLESTRIP, 1, 2);
        check(!d3d9_buffer_checks[1], "a draw beside what a fill left out");
        com(dev, DEV_DrawPrimitive, 3, PT_TRIANGLESTRIP, 0, 2);
        check(d3d9_buffer_checks[1] == 1, "a draw of what a fill left out is noticed");
        SENT();
        owed_src[13 * APART / 4] += 1;
        com(dev, DEV_SetStreamSource, 4, 0, vb, 13 * APART, 16);
        com(dev, DEV_DrawPrimitive, 3, PT_TRIANGLESTRIP, 0, 2);
        check(d3d9_buffer_checks[2] == 1, "a byte that changed before it was copied is noticed");
    }
#endif
    SENT();  // (and gone while most of it is owed)
    com(dev, DEV_SetStreamSource, 4, 0, 0, 0, 0);
    com(vb, RES_Release, 0);
    free(owed_src), free(kept);
#undef SENT
#undef AT
}

// --- texture formats -----------------------------------------------------------------------------
// Each format the layer maps for textures (d3d9_tex_format), filled through LockRect and drawn 1:1 by the ps_2_0
// quad into the A8R8G8B8 render target. The values are ones every decoder gives exactly: DXT colours of whole or
// no channels and alphas at a block's first value; float channels to within 1 of 255 times them.
static const uint16_t blk565[8] = {0xF800, 0x07E0, 0x001F, 0xFFFF, 0x0000, 0xFFE0, 0xF81F, 0x07FF};
static const uint8_t blk_a4[8] = {15, 0, 8, 4, 12, 1, 15, 7}, blk_a8[8] = {255, 0, 128, 64, 200, 17, 255, 99};
static uint32_t rgb565(uint16_t c) {
    return (c & 0xF800 ? 0xFF0000u : 0) | (c & 0x07E0 ? 0xFF00u : 0) | (c & 0x001F ? 0xFFu : 0);
}
// 0, 0.25, 0.5, 0.75, 1 as halves, and the 8-bit channel each draws as
static const uint16_t half_q[5] = {0x0000, 0x3400, 0x3800, 0x3A00, 0x3C00};
static const uint8_t half_q8[5] = {0, 64, 128, 191, 255};

static uint32_t format_want(uint32_t fmt, int x, int y) {
    int b = (y / 4) * (W / 4) + x / 4;  // the 4x4 block
    uint32_t l = (uint32_t)(x * 16 + y), a = (uint32_t)(255 - x * 8 - y);
    switch (fmt) {
    case FMT_DXT1: return 0xFF000000u | rgb565(blk565[b]);
    case FMT_DXT3: return (uint32_t)blk_a4[b] * 17 << 24 | rgb565(blk565[b]);
    case FMT_DXT5: return (uint32_t)blk_a8[b] << 24 | rgb565(blk565[b]);
    case FMT_A16B16G16R16F:
        return (uint32_t)half_q8[y < 4 ? 4 : 2] << 24 | (uint32_t)half_q8[x & 3] << 16 | (uint32_t)half_q8[(y & 1) * 4] << 8 |
               half_q8[x / 4];
    case FMT_R32F: return (uint32_t)(17 * x) << 16;
    case FMT_L8: return 0xFF000000u | l << 16 | l << 8 | l;
    case FMT_A8L8: return a << 24 | l << 16 | l << 8 | l;
    case FMT_A8: return a << 24;
    case FMT_X8R8G8B8: return texel(x, y);
    }
    return 0;
}

static void format_fill(uint32_t fmt, uint8_t *bits, uint32_t pitch) {
    if (fmt == FMT_DXT1 || fmt == FMT_DXT3 || fmt == FMT_DXT5) {
        for (int by = 0; by < H / 4; by++)
            for (int bx = 0; bx < W / 4; bx++) {
                int b = by * (W / 4) + bx;
                uint8_t *p = bits + (uint32_t)by * pitch + (uint32_t)bx * (fmt == FMT_DXT1 ? 8 : 16);
                if (fmt == FMT_DXT3) memset(p, blk_a4[b] * 17, 8), p += 8;  // 4 bits a texel, the same for all
                if (fmt == FMT_DXT5) memset(p, 0, 8), p[0] = blk_a8[b], p += 8;  // every texel index 0: alpha0
                // colour0 = colour1, every texel index 0
                p[0] = p[2] = (uint8_t)blk565[b], p[1] = p[3] = (uint8_t)(blk565[b] >> 8);
                memset(p + 4, 0, 4);
            }
        return;
    }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t *row = bits + (uint32_t)y * pitch;
            uint32_t l = (uint32_t)(x * 16 + y), a = (uint32_t)(255 - x * 8 - y);
            switch (fmt) {
            case FMT_A16B16G16R16F: {  // R, G, B, A in memory
                uint16_t h[4] = {half_q[x & 3], half_q[(y & 1) * 4], half_q[x / 4], half_q[y < 4 ? 4 : 2]};
                memcpy(row + 8 * x, h, 8);
                break;
            }
            case FMT_R32F: { float r = (float)x / 15; memcpy(row + 4 * x, &r, 4); break; }
            case FMT_L8: row[x] = (uint8_t)l; break;
            case FMT_A8L8: row[2 * x] = (uint8_t)l, row[2 * x + 1] = (uint8_t)a; break;
            case FMT_A8: row[x] = (uint8_t)a; break;
            case FMT_X8R8G8B8: { uint32_t v = texel(x, y) & 0x00FFFFFFu; memcpy(row + 4 * x, &v, 4); break; }  // (Bink's 0 alpha)
            }
        }
}

static void formats(uint32_t dev, uint32_t bb, uint32_t rt, uint32_t vb, uint32_t decl, uint32_t vs, uint32_t ps) {
    static const struct { uint32_t fmt; const char *name; uint32_t mask; int tol; } fm[] = {
        {FMT_DXT1, "DXT1", ~0u, 0}, {FMT_DXT3, "DXT3", ~0u, 0}, {FMT_DXT5, "DXT5", ~0u, 0},
        {FMT_A16B16G16R16F, "A16B16G16R16F", ~0u, 1},
        {FMT_R32F, "R32F (red)", 0x00FF0000u, 1},  // (its red alone: D3D and GL 2.1 fill the others differently)
        {FMT_L8, "L8", ~0u, 0}, {FMT_A8L8, "A8L8", ~0u, 0}, {FMT_A8, "A8", ~0u, 0},
        {FMT_X8R8G8B8, "X8R8G8B8 (alpha 1)", ~0u, 0},
    };
    uint32_t out = galloc(4), lr = galloc(8), px[W * H];
    check(com(dev, DEV_SetRenderTarget, 2, 0, rt) == D3D_OK, "SetRenderTarget (formats)");
    com(dev, DEV_SetVertexDeclaration, 1, decl);
    com(dev, DEV_SetStreamSource, 4, 0, vb, 0, 24);
    com(dev, DEV_SetVertexShader, 1, vs);
    com(dev, DEV_SetPixelShader, 1, ps);
    for (size_t k = 0; k < sizeof fm / sizeof fm[0]; k++) {
        if (com(dev, DEV_CreateTexture, 8, W, H, 1, 0, fm[k].fmt, POOL_MANAGED, out, 0) != D3D_OK) {
            check(0, "CreateTexture %s", fm[k].name);
            continue;
        }
        uint32_t t = gptr(out);
        check(com(t, TEX_LockRect, 4, 0, lr, 0, 0) == D3D_OK, "%s LockRect", fm[k].name);
        format_fill(fm[k].fmt, RC32_H(gptr(lr + 4)), gptr(lr));
        check(com(t, TEX_UnlockRect, 1, 0) == D3D_OK, "%s UnlockRect", fm[k].name);
        com(dev, DEV_Clear, 6, 0, 0, CLEAR_TARGET, 0xFF102030u, fbits(1.0f), 0);
        com(dev, DEV_SetTexture, 2, 0, t);
        com(dev, DEV_BeginScene, 0);
        check(com(dev, DEV_DrawPrimitive, 3, PT_TRIANGLESTRIP, 0, 2) == D3D_OK, "%s draw", fm[k].name);
        com(dev, DEV_EndScene, 0);
        read_target(dev, rt, W, H, px);
        int bad = 0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                uint32_t v = px[y * W + x] & fm[k].mask, w = format_want(fm[k].fmt, x, y) & fm[k].mask;
                if (!near(v, w, fm[k].tol) && bad++ < 2) printf("  %s (%d,%d) = %08x, want %08x\n", fm[k].name, x, y, v, w);
            }
        check(bad == 0, "texture format %s sampled as D3D does (%d wrong)", fm[k].name, bad);
        com(dev, DEV_SetTexture, 2, 0, 0);
        com(t, RES_Release, 0);
    }
    check(com(dev, DEV_SetRenderTarget, 2, 0, bb) == D3D_OK, "SetRenderTarget back buffer after the formats");
}

// --- fixed function ------------------------------------------------------------------------------
static uint32_t scale8(uint32_t c, uint32_t f) {  // per channel c * f / 255
    uint32_t o = 0;
    for (int k = 0; k < 32; k += 8) o |= (((c >> k) & 255) * ((f >> k) & 255) + 127) / 255 << k;
    return o;
}

static uint32_t gmat(const float *m) { return gcopy(m, 64); }

// Every pixel of the back buffer against want(x, y); returns the number wrong.
static int check_target(uint32_t dev, uint32_t bb, uint32_t (*want)(int, int, void *), void *arg, int tol, const char *what) {
    uint32_t px[W * H];
    read_target(dev, bb, W, H, px);
    int bad = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint32_t w = want(x, y, arg);
            if (!near(px[y * W + x], w, tol) && bad++ < 3) printf("  %s (%d,%d) = %08x, want %08x\n", what, x, y, px[y * W + x], w);
        }
    return bad;
}

static uint32_t want_rhw(int x, int y, void *arg) { (void)y; (void)arg; return x < W / 2 ? 0xFF20C040u : 0xFF0000FFu; }
static uint32_t want_tfactor(int x, int y, void *arg) { return scale8(texel(x, y), *(uint32_t *)arg); }
static uint32_t want_texel(int x, int y, void *arg) { (void)arg; return texel(x, y); }
static uint32_t want_solid(int x, int y, void *arg) { (void)x; (void)y; return *(uint32_t *)arg; }

static void ff_reset_stage0(uint32_t dev) {
    com(dev, DEV_SetTextureStageState, 3, 0, TSS_COLOROP, TOP_MODULATE);
    com(dev, DEV_SetTextureStageState, 3, 0, TSS_COLORARG1, TA_TEXTURE);
    com(dev, DEV_SetTextureStageState, 3, 0, TSS_COLORARG2, TA_CURRENT);
    com(dev, DEV_SetTextureStageState, 3, 0, TSS_ALPHAOP, TOP_SELECTARG1);
    com(dev, DEV_SetTextureStageState, 3, 0, TSS_ALPHAARG1, TA_TEXTURE);
}

static void fixed_function(uint32_t dev, uint32_t bb, uint32_t tex, uint32_t vb, uint32_t vs, uint32_t ps) {
    static const float ident[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    uint32_t out = galloc(128);
    int f0 = d3d9_program_failures;
    com(dev, DEV_SetVertexShader, 1, 0);
    com(dev, DEV_SetPixelShader, 1, 0);
    com(dev, DEV_SetTexture, 2, 0, 0);
    com(dev, DEV_SetRenderState, 2, RS_ZENABLE, 0);
    com(dev, DEV_SetRenderState, 2, RS_CULLMODE, 1);
    com(dev, DEV_SetRenderState, 2, RS_ALPHABLENDENABLE, 0);
    ff_reset_stage0(dev);

    // a. pre-transformed XYZRHW | DIFFUSE over the left half (pixel centres on integers: the
    // quad's edges at -0.5 cover whole pixels), no texture bound: the stage reads white
    float rhw[4][5];
    float qx[4] = {-0.5f, W / 2 - 0.5f, -0.5f, W / 2 - 0.5f}, qy[4] = {-0.5f, -0.5f, H - 0.5f, H - 0.5f};
    for (int k = 0; k < 4; k++) {
        uint32_t col = 0xFF20C040u;
        float v[5] = {qx[k], qy[k], 0.5f, 1.0f, 0};
        memcpy(&v[4], &col, 4);
        memcpy(rhw[k], v, sizeof v);
    }
    com(dev, DEV_Clear, 6, 0, 0, CLEAR_TARGET, 0xFF0000FFu, fbits(1.0f), 0);
    com(dev, DEV_SetFVF, 1, FVF_XYZRHW | FVF_DIFFUSE);
    com(dev, DEV_BeginScene, 0);
    check(com(dev, DEV_DrawPrimitiveUP, 4, PT_TRIANGLESTRIP, 2, gcopy(rhw, sizeof rhw), 20) == D3D_OK, "FF: XYZRHW draw");
    com(dev, DEV_EndScene, 0);
    int bad = check_target(dev, bb, want_rhw, 0, 0, "rhw");
    check(bad == 0, "FF: pre-transformed diffuse quad fills exactly the left half (%d wrong)", bad);

    // b. XYZ | TEX1 through world, view and projection, MODULATE(TEXTURE, TFACTOR); world is
    // scale then translate by MultiplyTransform, with D3D's half-pixel shift
    float hx = 1.0f / W, hy = 1.0f / H;
    float tq[4][5] = {{0, 1, 0, 0, 0}, {1, 1, 0, 1, 0}, {0, 0, 0, 0, 1}, {1, 0, 0, 1, 1}};
    float tr[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -1 - hx, -1 + hy, 0, 1};
    float sc[16] = {2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float view[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 5, 1};
    float proj[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0.1f, 0, 0, 0, -0.4f, 1};
    com(dev, DEV_SetTransform, 2, TS_WORLD, gmat(tr));
    com(dev, DEV_MultiplyTransform, 2, TS_WORLD, gmat(sc));
    com(dev, DEV_SetTransform, 2, TS_VIEW, gmat(view));
    com(dev, DEV_SetTransform, 2, TS_PROJECTION, gmat(proj));
    com(dev, DEV_GetTransform, 2, TS_WORLD, out);
    float wm[16];
    memcpy(wm, RC32_H(out), 64);
    check(wm[0] == 2 && wm[5] == 2 && wm[12] == -1 - hx && wm[13] == -1 + hy,
          "FF: MultiplyTransform is the given matrix times the current one");
    uint32_t tf = 0xFF80C0FFu;
    com(dev, DEV_SetRenderState, 2, RS_LIGHTING, 0);
    com(dev, DEV_SetRenderState, 2, RS_TEXTUREFACTOR, tf);
    com(dev, DEV_SetTextureStageState, 3, 0, TSS_COLORARG2, TA_TFACTOR);
    com(dev, DEV_SetTexture, 2, 0, tex);
    com(dev, DEV_SetSamplerState, 3, 0, SS_MINFILTER, 1);
    com(dev, DEV_SetSamplerState, 3, 0, SS_MAGFILTER, 1);
    com(dev, DEV_SetFVF, 1, FVF_XYZ | (1u << FVF_TEXCOUNT_SHIFT));
    com(dev, DEV_BeginScene, 0);
    check(com(dev, DEV_DrawPrimitiveUP, 4, PT_TRIANGLESTRIP, 2, gcopy(tq, sizeof tq), 20) == D3D_OK, "FF: XYZ|TEX1 draw");
    com(dev, DEV_EndScene, 0);
    bad = check_target(dev, bb, want_tfactor, &tf, 1, "tex1");
    check(bad == 0, "FF: transformed textured quad is texel * TFACTOR everywhere (%d wrong)", bad);

    // c. a pixel shader with the fixed-function vertex stage: the same quad, texels exactly
    com(dev, DEV_SetPixelShader, 1, ps);
    com(dev, DEV_BeginScene, 0);
    com(dev, DEV_DrawPrimitiveUP, 4, PT_TRIANGLESTRIP, 2, gcopy(tq, sizeof tq), 20);
    com(dev, DEV_EndScene, 0);
    bad = check_target(dev, bb, want_texel, 0, 0, "ffvs+ps");
    check(bad == 0, "FF: fixed-function vertex stage + ps_2_0 gives every texel (%d wrong)", bad);
    com(dev, DEV_SetPixelShader, 1, 0);

    // d. a vertex shader with the fixed-function pixel stage: vs_2_0 writes oT0 only, so diffuse
    // is white and MODULATE(TEXTURE, CURRENT) is the texel
    ff_reset_stage0(dev);
    com(dev, DEV_SetVertexShader, 1, vs);
    com(dev, DEV_SetFVF, 1, FVF_XYZW | (1u << FVF_TEXCOUNT_SHIFT));
    com(dev, DEV_SetStreamSource, 4, 0, vb, 0, 24);
    com(dev, DEV_Clear, 6, 0, 0, CLEAR_TARGET, 0xFF0000FFu, fbits(1.0f), 0);
    com(dev, DEV_BeginScene, 0);
    com(dev, DEV_DrawPrimitive, 3, PT_TRIANGLESTRIP, 0, 2);
    com(dev, DEV_EndScene, 0);
    bad = check_target(dev, bb, want_texel, 0, 0, "vs+ffps");
    check(bad == 0, "FF: vs_2_0 + fixed-function pixel stage gives every texel (%d wrong)", bad);
    com(dev, DEV_SetVertexShader, 1, 0);
    com(dev, DEV_SetTexture, 2, 0, 0);

    // e. lighting: XYZ | NORMAL facing the camera, one directional light along +z, material
    // diffuse 0.8 and ambient 1, RS_AMBIENT 0x20 grey, light ambient 0.1. (Over whole pixels too: with the edges in the
    // middle of a row and a column of them, anti-aliasing mixes those with what was there.)
    float l = -1 - hx, r = 1 - hx, t = 1 + hy, b = -1 + hy;
    float lq[4][6] = {{l, t, 0.5f, 0, 0, -1}, {r, t, 0.5f, 0, 0, -1}, {l, b, 0.5f, 0, 0, -1}, {r, b, 0.5f, 0, 0, -1}};
    com(dev, DEV_SetTransform, 2, TS_WORLD, gmat(ident));
    com(dev, DEV_SetTransform, 2, TS_VIEW, gmat(ident));
    com(dev, DEV_SetTransform, 2, TS_PROJECTION, gmat(ident));
    float mat[17] = {0.8f, 0.8f, 0.8f, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    com(dev, DEV_SetMaterial, 1, gcopy(mat, sizeof mat));
    float light[26] = {0, 1, 0.5f, 0.25f, 1, 0, 0, 0, 0, 0.1f, 0.1f, 0.1f, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0};
    uint32_t ltype = LIGHT_DIRECTIONAL;
    memcpy(&light[0], &ltype, 4);
    check(com(dev, DEV_SetLight, 2, 3, gcopy(light, sizeof light)) == D3D_OK, "FF: SetLight");
    check(com(dev, DEV_LightEnable, 2, 3, 1) == D3D_OK, "FF: LightEnable");
    check(com(dev, DEV_GetLight, 2, 3, out) == D3D_OK && !memcmp(RC32_H(out), light, 104), "FF: GetLight round trip");
    com(dev, DEV_SetRenderState, 2, RS_LIGHTING, 1);
    com(dev, DEV_SetRenderState, 2, RS_AMBIENT, 0xFF202020u);
    com(dev, DEV_SetTextureStageState, 3, 0, TSS_COLOROP, TOP_SELECTARG1);
    com(dev, DEV_SetTextureStageState, 3, 0, TSS_COLORARG1, TA_DIFFUSE);
    com(dev, DEV_SetTextureStageState, 3, 0, TSS_ALPHAARG1, TA_DIFFUSE);
    com(dev, DEV_SetFVF, 1, FVF_XYZ | FVF_NORMAL);
    com(dev, DEV_BeginScene, 0);
    check(com(dev, DEV_DrawPrimitiveUP, 4, PT_TRIANGLESTRIP, 2, gcopy(lq, sizeof lq), 24) == D3D_OK, "FF: lit draw");
    com(dev, DEV_EndScene, 0);
    // ambient 1 * (0.1255 + 0.1) + diffuse 0.8 * (1, 0.5, 0.25): (1, 0.6255, 0.4255)
    uint32_t lit = 0xFFFFA06Cu;
    bad = check_target(dev, bb, want_solid, &lit, 2, "lit");
    check(bad == 0, "FF: directional light, material and ambient (%d wrong)", bad);
    com(dev, DEV_LightEnable, 2, 3, 0);
    com(dev, DEV_BeginScene, 0);
    com(dev, DEV_DrawPrimitiveUP, 4, PT_TRIANGLESTRIP, 2, gcopy(lq, sizeof lq), 24);
    com(dev, DEV_EndScene, 0);
    uint32_t amb = 0xFF202020u;  // 0.1255: the light's ambient goes with it
    bad = check_target(dev, bb, want_solid, &amb, 2, "unlit");
    check(bad == 0, "FF: with the light disabled only the global ambient is left (%d wrong)", bad);

    // f. linear vertex fog at eye depth 0.5 between 0 and 1: half way to the (black) fog colour
    com(dev, DEV_LightEnable, 2, 3, 1);
    com(dev, DEV_SetRenderState, 2, RS_FOGENABLE, 1);
    com(dev, DEV_SetRenderState, 2, RS_FOGVERTEXMODE, 3);
    com(dev, DEV_SetRenderState, 2, RS_FOGSTART, fbits(0.0f));
    com(dev, DEV_SetRenderState, 2, RS_FOGEND, fbits(1.0f));
    com(dev, DEV_SetRenderState, 2, RS_FOGCOLOR, 0xFF000000u);
    com(dev, DEV_BeginScene, 0);
    com(dev, DEV_DrawPrimitiveUP, 4, PT_TRIANGLESTRIP, 2, gcopy(lq, sizeof lq), 24);
    com(dev, DEV_EndScene, 0);
    uint32_t fogged = 0xFF805036u;
    bad = check_target(dev, bb, want_solid, &fogged, 2, "fog");
    check(bad == 0, "FF: linear vertex fog (%d wrong)", bad);
    com(dev, DEV_SetRenderState, 2, RS_FOGENABLE, 0);

    // g. the generator's other paths compile and link on this backend: every implemented stage
    // operation over two stages, point and spot lights with specular, table fog modes, generated
    // and transformed (projected) coordinates, a cube texture stage
    float tl[4][11];
    for (int k = 0; k < 4; k++) {
        float v[11] = {lq[k][0], lq[k][1], lq[k][2], 0, 0, -1, 0, 0.5f, 0.5f, 1, 0};
        uint32_t col = 0xFF808080u;
        memcpy(&v[6], &col, 4);
        memcpy(tl[k], v, sizeof v);
    }
    com(dev, DEV_SetFVF, 1, FVF_XYZ | FVF_NORMAL | FVF_DIFFUSE | (1u << FVF_TEXCOUNT_SHIFT) | (1u << 16));  // TEX1 of 3
    com(dev, DEV_SetTexture, 2, 0, tex);
    com(dev, DEV_SetTexture, 2, 1, tex);
    com(dev, DEV_SetTextureStageState, 3, 1, TSS_COLORARG1, TA_TEXTURE | TA_COMPLEMENT);
    com(dev, DEV_SetTextureStageState, 3, 1, TSS_COLORARG2, TA_CURRENT | TA_ALPHAREPLICATE);
    com(dev, DEV_SetTextureStageState, 3, 1, TSS_COLORARG0, TA_SPECULAR);
    com(dev, DEV_SetTextureStageState, 3, 1, TSS_ALPHAARG0, TA_TFACTOR);
    com(dev, DEV_SetTextureStageState, 3, 1, TSS_RESULTARG, TA_TEMP);
    static const int ops[] = {TOP_SELECTARG2, TOP_MODULATE2X, TOP_MODULATE4X, TOP_ADD, TOP_ADDSIGNED, TOP_ADDSIGNED2X,
                              TOP_SUBTRACT, TOP_ADDSMOOTH, TOP_BLENDDIFFUSEALPHA, TOP_BLENDTEXTUREALPHA,
                              TOP_BLENDFACTORALPHA, TOP_BLENDTEXTUREALPHAPM, TOP_BLENDCURRENTALPHA,
                              TOP_MODULATEALPHA_ADDCOLOR, TOP_MODULATECOLOR_ADDALPHA, TOP_MODULATEINVALPHA_ADDCOLOR,
                              TOP_MODULATEINVCOLOR_ADDALPHA, TOP_DOTPRODUCT3, TOP_MULTIPLYADD, TOP_LERP};
    for (size_t k = 0; k < sizeof ops / sizeof ops[0]; k++) {
        com(dev, DEV_SetTextureStageState, 3, 1, TSS_COLOROP, ops[k]);
        com(dev, DEV_SetTextureStageState, 3, 1, TSS_ALPHAOP, ops[k]);
        com(dev, DEV_DrawPrimitiveUP, 4, PT_TRIANGLESTRIP, 2, gcopy(tl, sizeof tl), 44);
    }
    float pl[26] = {0, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, -1, 0, 0, 1, 10, 1, 1, 0.1f, 0.01f, 0.5f, 1.0f};
    uint32_t lt = LIGHT_POINT;
    memcpy(&pl[0], &lt, 4);
    com(dev, DEV_SetLight, 2, 0, gcopy(pl, sizeof pl));
    lt = LIGHT_SPOT;
    memcpy(&pl[0], &lt, 4);
    com(dev, DEV_SetLight, 2, 1, gcopy(pl, sizeof pl));
    com(dev, DEV_LightEnable, 2, 0, 1);
    com(dev, DEV_LightEnable, 2, 1, 1);
    com(dev, DEV_SetRenderState, 2, RS_SPECULARENABLE, 1);
    com(dev, DEV_SetRenderState, 2, RS_NORMALIZENORMALS, 1);
    com(dev, DEV_SetRenderState, 2, RS_DIFFUSEMATERIALSOURCE, 1);
    com(dev, DEV_SetRenderState, 2, RS_FOGENABLE, 1);
    com(dev, DEV_SetRenderState, 2, RS_RANGEFOGENABLE, 1);
    for (uint32_t fm = 1; fm <= 3; fm++) {
        com(dev, DEV_SetRenderState, 2, RS_FOGTABLEMODE, fm);
        com(dev, DEV_SetTextureStageState, 3, 0, TSS_TEXCOORDINDEX, fm << 16);  // camera-space normal, position, reflection
        com(dev, DEV_SetTextureStageState, 3, 0, TSS_TEXTURETRANSFORMFLAGS, (fm + 1) | (fm == 2 ? 256u : 0));
        com(dev, DEV_DrawPrimitiveUP, 4, PT_TRIANGLESTRIP, 2, gcopy(tl, sizeof tl), 44);
    }
    com(dev, DEV_SetRenderState, 2, RS_FOGTABLEMODE, 0);
    for (uint32_t fm = 1; fm <= 2; fm++) {
        com(dev, DEV_SetRenderState, 2, RS_FOGVERTEXMODE, fm);
        com(dev, DEV_DrawPrimitiveUP, 4, PT_TRIANGLESTRIP, 2, gcopy(tl, sizeof tl), 44);
    }
    uint32_t cube = 0;
    if (com(dev, 25 /* CreateCubeTexture */, 7, 4, 1, 0, FMT_A8R8G8B8, POOL_MANAGED, out, 0) == D3D_OK) {
        cube = gptr(out);
        com(dev, DEV_SetTexture, 2, 0, cube);
        com(dev, DEV_DrawPrimitiveUP, 4, PT_TRIANGLESTRIP, 2, gcopy(tl, sizeof tl), 44);
        com(dev, DEV_SetTexture, 2, 0, 0);
        com(cube, RES_Release, 0);
    }
    check(cube != 0, "FF: CreateCubeTexture");
    com(dev, DEV_SetTextureStageState, 3, 0, TSS_TEXCOORDINDEX, 0);
    com(dev, DEV_SetTextureStageState, 3, 0, TSS_TEXTURETRANSFORMFLAGS, 0);
    com(dev, DEV_SetTextureStageState, 3, 1, TSS_COLOROP, TOP_DISABLE);
    com(dev, DEV_SetTextureStageState, 3, 1, TSS_ALPHAOP, TOP_DISABLE);
    com(dev, DEV_SetTextureStageState, 3, 1, TSS_RESULTARG, TA_CURRENT);
    com(dev, DEV_SetTexture, 2, 1, 0);
    com(dev, DEV_SetRenderState, 2, RS_FOGENABLE, 0);
    com(dev, DEV_SetRenderState, 2, RS_SPECULARENABLE, 0);
    com(dev, DEV_LightEnable, 2, 0, 0);
    com(dev, DEV_LightEnable, 2, 1, 0);
    com(dev, DEV_LightEnable, 2, 3, 0);
    com(dev, DEV_SetTexture, 2, 0, 0);
    ff_reset_stage0(dev);
    com(dev, DEV_SetFVF, 1, 0);
    check(d3d9_program_failures == f0, "FF: every generated program links (%d failed)", d3d9_program_failures - f0);
}

// --- the shader corpus ---------------------------------------------------------------------------
typedef struct {
    char name[64];
    uint32_t obj;
    const d3d9_sm_info *info;
    d3d9_sm *sm;
} blob;

static void corpus(uint32_t dev, const char *dir) {
    DIR *dd = opendir(dir);
    if (!dd) { check(0, "corpus directory %s", dir); return; }
    static blob vs[1024], ps[1024];
    int nvs = 0, nps = 0, bad = 0;
    struct dirent *e;
    uint32_t out = galloc(4);
    while ((e = readdir(dd))) {
        int is_vs = !strncmp(e->d_name, "vs_", 3), is_ps = !strncmp(e->d_name, "ps_", 3);
        if ((!is_vs && !is_ps) || !strstr(e->d_name, ".bin")) continue;
        char p[1024];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        FILE *f = fopen(p, "rb");
        if (!f) continue;
        static uint8_t buf[1 << 18];
        size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        uint32_t g = gcopy(buf, (uint32_t)n);
        blob *b = is_vs ? &vs[nvs] : &ps[nps];
        if ((is_vs ? nvs : nps) >= 1024) continue;
        snprintf(b->name, sizeof b->name, "%s", e->d_name);
        if (com(dev, is_vs ? DEV_CreateVertexShader : DEV_CreatePixelShader, 2, g, out) != D3D_OK) {
            check(0, "create %s", e->d_name);
            continue;
        }
        b->obj = gptr(out);
        d3d9_shader *s = (d3d9_shader *)d3d9_obj_get(b->obj, -1);
        if (s->failed) bad++;
        b->sm = s->sm;
        b->info = d3d9_sm_get_info(s->sm);
        if (is_vs) nvs++;
        else nps++;
    }
    closedir(dd);
    check(bad == 0, "corpus: every shader translates (%d failed)", bad);
    // a declaration with one float4 element per usage/index the vertex shaders read, one stream
    uint8_t de[17][8];
    int n = 0;
    for (int u = 0; u < 14 && n < 16; u++)
        for (int i = 0; i < 4 && n < 16; i++) {
            int used = 0;
            for (int k = 0; k < nvs && !used; k++)
                for (int r = 0; r < 16; r++)
                    if (vs[k].info->input[r].used && vs[k].info->input[r].usage == u && vs[k].info->input[r].index == i) used = 1;
            if (!used) continue;
            uint8_t el[8] = {0, 0, (uint8_t)(16 * n), 0, DT_FLOAT4, 0, (uint8_t)u, (uint8_t)i};
            memcpy(de[n++], el, 8);
        }
    uint8_t end[8] = {0xFF, 0, 0, 0, DT_UNUSED, 0, 0, 0};
    memcpy(de[n], end, 8);
    com(dev, DEV_CreateVertexDeclaration, 2, gcopy(de, (uint32_t)(n + 1) * 8), out);
    uint32_t decl = gptr(out);
    com(dev, DEV_CreateVertexBuffer, 6, (uint32_t)(3 * 16 * n), 0, 0, POOL_DEFAULT, out, 0);
    uint32_t vb = gptr(out);
    com(dev, DEV_SetVertexDeclaration, 1, decl);
    com(dev, DEV_SetStreamSource, 4, 0, vb, 0, (uint32_t)(16 * n));
    int f0 = d3d9_program_failures, links = 0;
    // every pixel shader with a vertex shader of its model that writes what it reads (else any
    // of its model), then every vertex shader not used yet with the first pixel shader of its model
    static int vs_used[1024];
    for (int k = 0; k < nps; k++) {
        int best = -1;
        for (int j = 0; j < nvs && best < 0; j++) {
            if (vs[j].info->major != ps[k].info->major) continue;
            best = j;
        }
        if (best < 0) continue;
        vs_used[best] = 1;
        com(dev, DEV_SetVertexShader, 1, vs[best].obj);
        com(dev, DEV_SetPixelShader, 1, ps[k].obj);
        com(dev, DEV_DrawPrimitive, 3, PT_TRIANGLELIST, 0, 1);
        links++;
    }
    for (int j = 0; j < nvs; j++) {
        if (vs_used[j]) continue;
        for (int k = 0; k < nps; k++)
            if (ps[k].info->major == vs[j].info->major) {
                com(dev, DEV_SetVertexShader, 1, vs[j].obj);
                com(dev, DEV_SetPixelShader, 1, ps[k].obj);
                com(dev, DEV_DrawPrimitive, 3, PT_TRIANGLELIST, 0, 1);
                links++;
                break;
            }
    }
    printf("corpus: %d vertex + %d pixel shaders, %d programs linked\n", nvs, nps, links);
    check(d3d9_program_failures == f0, "corpus: every program links (%d failed)", d3d9_program_failures - f0);
    com(dev, DEV_SetVertexShader, 1, 0);
    com(dev, DEV_SetPixelShader, 1, 0);
    com(dev, DEV_SetVertexDeclaration, 1, 0);
    com(dev, DEV_SetStreamSource, 4, 0, 0, 0, 0);
    for (int k = 0; k < nvs; k++) com(vs[k].obj, RES_Release, 0);
    for (int k = 0; k < nps; k++) com(ps[k].obj, RES_Release, 0);
    com(decl, RES_Release, 0);
    com(vb, RES_Release, 0);
}

#ifdef __linux__
// --- two threads (Linux) -------------------------------------------------------------------------
// EGL has the context current on one thread at a time, and the layer passes it between the threads that call the device
// (linux/lp/d3d9_ctx_egl.c). The main thread presents (the device's owner, which keeps the context); a second thread
// makes a texture and draws it into the render target while the first is blocked in a wait the second ends (the first
// lets the context go before it blocks, as the Win32 waits do: w32_ctx_park), then calls the device while the first
// presents in a loop (the presenter lets it go at the end of a Present when the other wants it). The pixels are right
// on both threads and nothing deadlocks: the test ends at a timeout otherwise.
static struct {
    uint32_t dev, bb, rts, vb, decl, vs, ps, stack;
    sem_t drawn;       // the second thread's draw is done: the first's wait ends
    atomic_int done;   // its calls are done
    atomic_int calls;  // the calls it made in the second part
} tt;

static void *second_thread(void *arg) {
    (void)arg;
    static rc_ctx ctx_b;
    c = &ctx_b;
    c->r[4] = tt.stack + (1 << 20) - 64;
    uint32_t dev = tt.dev, out = galloc(4), lr = galloc(8);
    check(com(dev, DEV_CreateTexture, 8, W, H, 1, 0, FMT_A8R8G8B8, POOL_MANAGED, out, 0) == D3D_OK, "thread 2: CreateTexture");
    uint32_t tex = gptr(out);
    check(com(tex, TEX_LockRect, 4, 0, lr, 0, 0) == D3D_OK, "thread 2: LockRect");
    uint32_t pitch = gptr(lr), bits = gptr(lr + 4);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) d3d9_wr32(bits + (uint32_t)y * pitch + 4 * (uint32_t)x, texel(x, y));
    check(com(tex, TEX_UnlockRect, 1, 0) == D3D_OK, "thread 2: UnlockRect");
    check(com(dev, DEV_SetRenderTarget, 2, 0, tt.rts) == D3D_OK, "thread 2: SetRenderTarget");
    com(dev, DEV_Clear, 6, 0, 0, CLEAR_TARGET, 0xFF00FF00u, fbits(1.0f), 0);
    com(dev, DEV_BeginScene, 0);
    com(dev, DEV_SetRenderState, 2, RS_ZENABLE, 0);
    com(dev, DEV_SetRenderState, 2, RS_CULLMODE, 1);
    com(dev, DEV_SetVertexDeclaration, 1, tt.decl);
    com(dev, DEV_SetStreamSource, 4, 0, tt.vb, 0, 24);
    com(dev, DEV_SetVertexShader, 1, tt.vs);
    com(dev, DEV_SetPixelShader, 1, tt.ps);
    com(dev, DEV_SetTexture, 2, 0, tex);
    com(dev, DEV_SetSamplerState, 3, 0, SS_MINFILTER, 1);
    com(dev, DEV_SetSamplerState, 3, 0, SS_MAGFILTER, 1);
    check(com(dev, DEV_DrawPrimitive, 3, PT_TRIANGLESTRIP, 0, 2) == D3D_OK, "thread 2: DrawPrimitive");
    com(dev, DEV_EndScene, 0);
    uint32_t px[W * H];
    read_target(dev, tt.rts, W, H, px);
    int bad = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) bad += px[y * W + x] != texel(x, y);
    check(bad == 0, "thread 2: its texture drawn into the render target, every pixel its texel (%d wrong)", bad);
    com(dev, DEV_SetTexture, 2, 0, 0);
    check(com(dev, DEV_SetRenderTarget, 2, 0, tt.bb) == D3D_OK, "thread 2: SetRenderTarget back buffer");
    com(tex, RES_Release, 0);
    sem_post(&tt.drawn);
    // the second part: calls while the first thread presents
    for (int k = 0; k < 20; k++) {
        read_target(dev, tt.rts, W, H, px);
        atomic_fetch_add(&tt.calls, 1);
    }
    check(px[0] == texel(0, 0) && px[W * H - 1] == texel(W - 1, H - 1), "thread 2: the render target read back while thread 1 presents");
    atomic_store(&tt.done, 1);
    return NULL;
}

static void two_threads(uint32_t dev, uint32_t bb, uint32_t rts, uint32_t vb, uint32_t decl, uint32_t vs, uint32_t ps) {
    alarm(60);  // a deadlock ends the test (SIGALRM)
    tt.dev = dev, tt.bb = bb, tt.rts = rts, tt.vb = vb, tt.decl = decl, tt.vs = vs, tt.ps = ps;
    tt.stack = rc32_alloc(1 << 20);
    sem_init(&tt.drawn, 0, 0);
    check(com(dev, DEV_Present, 4, 0, 0, 0, 0) == D3D_OK, "thread 1: Present before the second thread");
    pthread_t t;
    pthread_create(&t, NULL, second_thread, NULL);
    // a wait the second thread ends: the context goes first, as a Win32 wait lets it go once it blocks
    w32_ctx_park(W32_PARK_BLOCK);
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += 20;
    check(sem_timedwait(&tt.drawn, &ts) == 0, "thread 1: the wait the second thread ends, ended");
    int presents = 0;
    while (!atomic_load(&tt.done) && presents < 100000) {
        com(dev, DEV_Present, 4, 0, 0, 0, 0);
        presents++;
    }
    pthread_join(t, NULL);
    printf("two threads: the second's 20 calls while the first presented %d times\n", presents);
    check(atomic_load(&tt.calls) == 20, "thread 2: its calls made while thread 1 presented %d times", presents);
    // the presenting thread's picture as before: the back buffer, upright, in framebuffer 0
    check(com(dev, DEV_Present, 4, 0, 0, 0, 0) == D3D_OK, "thread 1: Present after the second thread");
    uint8_t fb[W * H * 4];
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, fb);
    uint32_t want[W * H];
    read_target(dev, bb, W, H, want);
    int fbad = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const uint8_t *p = fb + 4 * (y * W + x);
            uint32_t v = 0xFF000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
            fbad += v != (want[(H - 1 - y) * W + x] | 0xFF000000u);
        }
    check(fbad == 0, "thread 1: Present shows the back buffer after the second thread's calls (%d wrong)", fbad);
    sem_destroy(&tt.drawn);
    alarm(0);
}
// The device as one thread's at a time, with no lock beside the context (linux/lp/d3d9_ctx_egl.c): sums that only come
// out when no two threads are in it at once, one of them the presenter, which keeps it from call to call; and a thread
// that presents, and so keeps it, and ends.
static int lp_sum;  // (under the device's lock alone)
static void *lock_thread(void *arg) {
    d3d9_device *D = arg;
    for (int k = 0; k < 3000; k++) {
        d3d9_dev_lock(D);
        int v = lp_sum;
        if (k % 64 == 0) sched_yield();
        d3d9_dev_lock(D);  // (a call inside a call)
        lp_sum = v + 1;
        d3d9_dev_unlock(D);
        d3d9_dev_unlock(D);
        if (k % 256 == 0) nanosleep(&(struct timespec){0, 100000}, NULL);
    }
    return NULL;
}
static uint32_t dying_dev, dying_stack;
static void *dying_thread(void *arg) {
    (void)arg;
    static rc_ctx ctx_d;
    c = &ctx_d;
    c->r[4] = dying_stack + (1 << 20) - 64;
    check(com(dying_dev, DEV_Present, 4, 0, 0, 0, 0) == D3D_OK, "a Present from a thread that then ends");
    return NULL;
}
static void lock_passed(uint32_t dev) {
    alarm(60);
    d3d9_device *D = (d3d9_device *)d3d9_obj_get(dev, D3D9K_DEVICE);
    pthread_t t[3];
    lp_sum = 0;
    d3d9_ctx_owner(D);
    for (int k = 0; k < 3; k++) pthread_create(&t[k], NULL, lock_thread, D);
    lock_thread(D);
    // the presenter's wait for the others: the device goes first, as in a Win32 wait
    w32_ctx_park(W32_PARK_BLOCK);
    for (int k = 0; k < 3; k++) pthread_join(t[k], NULL);
    check(lp_sum == 4 * 3000, "four threads in the device one at a time: %d of %d", lp_sum, 4 * 3000);
    dying_dev = dev;
    dying_stack = rc32_alloc(1 << 20);
    w32_ctx_park(W32_PARK_BLOCK);
    pthread_create(&t[0], NULL, dying_thread, NULL);
    pthread_join(t[0], NULL);
    uint32_t out = galloc(4);
    com(dev, DEV_SetRenderState, 2, RS_ALPHAREF, 77);
    com(dev, DEV_GetRenderState, 2, RS_ALPHAREF, out);
    check(gptr(out) == 77, "the device used after the thread that kept it ended");
    check(com(dev, DEV_Present, 4, 0, 0, 0, 0) == D3D_OK, "a Present after the thread that kept the device ended");
    alarm(0);
}
#endif

#ifdef __linux__
// Anti-aliasing (RS_METAL_MSAA, linux/gl/picture_gl.c), or none: the edge of a triangle over a cleared back buffer has
// colours between the two only with it. The pass goes on in its samples after another target's (whose depth is the same
// surface), after a Present and after the release of a depth surface it does not use; what is behind the triangle stays behind it by its depth, whichever way each pass is
// drawn; and a target of another shape has none.
static int between(uint32_t dev, uint32_t rt, uint32_t *px) {
    read_target(dev, rt, W, H, px);
    int n = 0;
    for (int k = 0; k < W * H; k++) {
        uint32_t r = px[k] >> 16 & 255;
        n += r > 8 && r < 247;
    }
    return n;
}

static void triangle(uint32_t dev, float z, float r, float g, float b, const float (*v)[2]) {
    float t[3][4], color[4] = {r, g, b, 1};
    for (int k = 0; k < 3; k++) t[k][0] = v[k][0], t[k][1] = v[k][1], t[k][2] = z, t[k][3] = 1;
    com(dev, DEV_SetPixelShaderConstantF, 3, 0, gcopy(color, sizeof color), 1);
    check(com(dev, DEV_DrawPrimitiveUP, 4, PT_TRIANGLELIST, 1, gcopy(t, sizeof t), 16) == D3D_OK, "a triangle");
}

static const float corner[3][2] = {{-1, 1}, {1, 1}, {-1, -1}}, all[3][2] = {{-1, 1}, {3, 1}, {-1, -3}};

static void triangles(uint32_t dev, uint32_t decl, uint32_t vs, uint32_t ps) {
    float ident[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    com(dev, DEV_SetVertexShaderConstantF, 3, 0, gcopy(ident, sizeof ident), 4);
    com(dev, DEV_SetVertexDeclaration, 1, decl);
    com(dev, DEV_SetVertexShader, 1, vs);
    com(dev, DEV_SetPixelShader, 1, ps);
    com(dev, DEV_SetRenderState, 2, RS_CULLMODE, 1);
    com(dev, DEV_SetRenderState, 2, RS_ZENABLE, 1);
    com(dev, DEV_SetRenderState, 2, RS_ZWRITEENABLE, 1);
    com(dev, DEV_SetRenderState, 2, RS_ZFUNC, 4 /* LESSEQUAL */);
}

static void antialiasing(uint32_t dev, uint32_t bb, uint32_t rts, uint32_t decl, uint32_t vs, uint32_t ps) {
    const char *e = getenv("RS_METAL_MSAA");
    int on = e && atoi(e) > 1;
    uint32_t px[W * H], again[W * H];
    triangles(dev, decl, vs, ps);
    com(dev, DEV_SetRenderTarget, 2, 0, bb);
    com(dev, DEV_Clear, 6, 0, 0, CLEAR_TARGET | CLEAR_ZBUFFER | CLEAR_STENCIL, 0xFF000000u, fbits(1.0f), 0);
    triangle(dev, 0.25f, 1, 0, 0, corner);
    int n = between(dev, bb, px);
    check(on ? n >= H / 2 : n == 0, "anti-aliasing %s: %d pixels of the edge between the two colours", on ? "on" : "off", n);
    check(px[W + 2] == 0xFFFF0000u && (px[W * H - 1] & 0xFFFFFF) == 0, "the triangle, and what is not in it (%08x, %08x)",
          px[W + 2], px[W * H - 1]);
    // away to another target and back: the samples are kept, and so is the depth
    com(dev, DEV_SetRenderTarget, 2, 0, rts);
    triangle(dev, 0.5f, 0, 0, 1, all);  // (no clear of the target: drawn on the depth as it is, behind the triangle)
    com(dev, DEV_SetRenderTarget, 2, 0, bb);
    int kept = between(dev, bb, again);
    check(kept == n && !memcmp(px, again, sizeof px), "another target between: the edge as it was (%d pixels)", kept);
    read_target(dev, rts, W, H, again);
    check(again[W * H - 1] == 0xFF0000FFu, "drawn where the depth lets it (%08x)", again[W * H - 1]);
    check(again[W + 2] != 0xFF0000FFu, "and not behind the triangle, in a target that shares its depth (%08x)", again[W + 2]);
    com(dev, DEV_SetRenderTarget, 2, 0, bb);
    com(dev, DEV_Present, 4, 0, 0, 0, 0);
    triangle(dev, 0.5f, 0, 1, 0, all);
    between(dev, bb, again);
    check(again[W + 2] == 0xFFFF0000u && again[W * H - 1] == 0xFF00FF00u,
          "after a Present, the same picture goes on: behind the triangle, and beside it (%08x, %08x)", again[W + 2],
          again[W * H - 1]);
    // a depth surface no pass uses, released in the middle of one: what is drawn after it stays when the pass goes on
    com(dev, DEV_SetRenderTarget, 2, 0, bb);
    com(dev, DEV_Clear, 6, 0, 0, CLEAR_TARGET | CLEAR_ZBUFFER | CLEAR_STENCIL, 0xFF000000u, fbits(1.0f), 0);
    triangle(dev, 0.5f, 1, 0, 0, all);
    uint32_t out = galloc(4);
    check(com(dev, DEV_CreateDepthStencilSurface, 8, W, H, FMT_D24S8, 0, 0, 0, out, 0) == D3D_OK, "another depth surface");
    check(com(gptr(out), RES_Release, 0) == 0, "released");
    triangle(dev, 0.4f, 0, 1, 0, all);
    com(dev, DEV_SetRenderTarget, 2, 0, bb);
    triangle(dev, 0.3f, 0, 0, 1, corner);
    read_target(dev, bb, W, H, again);
    check(again[W + 2] == 0xFF0000FFu && again[W * H - 1] == 0xFF00FF00u,
          "a depth surface released in a pass: what was drawn next is there (%08x, %08x)", again[W + 2], again[W * H - 1]);
    com(dev, DEV_SetRenderState, 2, RS_ZENABLE, 0);
}

// Anti-aliasing changed as the game runs (Adv Display Settings), and a back buffer made anew by a Reset. The game
// clears its back buffer whole only as it starts: here, as from then on, the depth alone is cleared, and a triangle
// covers the colour. The edge is smooth from the next frame on or no longer, and what the back buffer held before the
// change stays, its depth too.
static void live_frame(uint32_t dev, uint32_t bb, int w, int h, const char *count) {
    uint32_t *px = malloc(sizeof *px * (size_t)(w * h));
    int on = count && atoi(count) > 1, n = 0;
    com(dev, DEV_Clear, 6, 0, 0, CLEAR_ZBUFFER | CLEAR_STENCIL, 0, fbits(1.0f), 0);
    triangle(dev, 0.5f, 0, 1, 0, all);
    triangle(dev, 0.25f, 1, 0, 0, corner);
    read_target(dev, bb, w, h, px);
    for (int k = 0; k < w * h; k++) n += (px[k] >> 16 & 255) > 8 && (px[k] >> 16 & 255) < 247;
    check(on ? n >= h / 2 : n == 0, "%dx%d, anti-aliasing %s in play: %d pixels of the edge between the two colours",
          w, h, on ? count : "off", n);
    check(px[w + 2] == 0xFFFF0000u && px[w * h - 1] == 0xFF00FF00u, "the triangle, and what is behind it (%08x, %08x)",
          px[w + 2], px[w * h - 1]);
    free(px);
}

static void antialiasing_live(uint32_t dev, uint32_t bb, uint32_t rts, int w, int h, uint32_t decl, uint32_t vs,
                              uint32_t ps) {
    static const char *const counts[] = {"4", "1", "2", "8", "1", "4"};
    const char *was = getenv("RS_METAL_MSAA");
    if (rs_gfx_backend() != RS_GFX_GL) return;  // (the switch is libRSSystemGL's)
    // OpenGL ES has no copy into samples (picture_gl.c, fill_twin); and a recording is drawn again on it
    const char *es = getenv("RS_GL_ES");
    if ((es && atoi(es)) || getenv("RS_GL_RECORD")) return;
    void *gl = dlopen("libRSSystemGL.so", RTLD_NOW | RTLD_NOLOAD);
    int (*set)(const char *, const char *) = 0;
    if (gl) *(void **)&set = dlsym(gl, "rs_system_gl_set_switch");
    check(set != 0, "libRSSystemGL's switches");
    if (!set) return;
    uint32_t *px = malloc(sizeof *px * (size_t)(w * h));
    triangles(dev, decl, vs, ps);
    com(dev, DEV_SetRenderTarget, 2, 0, bb);
    live_frame(dev, bb, w, h, was);  // (after the Reset: a back buffer never cleared whole)
    for (size_t k = 0; k < sizeof counts / sizeof *counts; k++) {
        check(set("RS_METAL_MSAA", counts[k]) == 1, "RS_METAL_MSAA=%s in play", counts[k]);
        com(dev, DEV_Present, 4, 0, 0, 0, 0);
        com(dev, DEV_SetRenderTarget, 2, 0, rts);  // (the stage's before it, with the scissor on over its W x H)
        com(dev, DEV_SetRenderState, 2, RS_SCISSORTESTENABLE, 1);
        triangle(dev, 0.9f, 1, 1, 1, all);  // (behind all there is)
        com(dev, DEV_SetRenderState, 2, RS_SCISSORTESTENABLE, 0);
        com(dev, DEV_SetRenderTarget, 2, 0, bb);
        triangle(dev, 0.4f, 0, 0, 1, all);  // (behind the red one of the frame before, over the green one)
        read_target(dev, bb, w, h, px);
        check(px[w + 2] == 0xFFFF0000u && px[w + w / 2] == 0xFFFF0000u && px[w * h - 1] == 0xFF0000FFu,
              "what the back buffer held before the change is there, and its depth (%08x, %08x, %08x)", px[w + 2],
              px[w + w / 2], px[w * h - 1]);
        live_frame(dev, bb, w, h, counts[k]);
        com(dev, DEV_Present, 4, 0, 0, 0, 0);
        live_frame(dev, bb, w, h, counts[k]);
    }
    set("RS_METAL_MSAA", was ? was : "");
    com(dev, DEV_Present, 4, 0, 0, 0, 0);
    com(dev, DEV_SetRenderState, 2, RS_ZENABLE, 0);
    dlclose(gl);
    free(px);
}
#endif
