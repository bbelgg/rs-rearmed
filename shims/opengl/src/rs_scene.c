// The render API's drawing in the highways' scenes (shims/include/rs_render.h, version 2).
//
// The app calls rs_scene_run as the game is about to draw a player's highway and when it has (rs_scene.h). The mods'
// functions run the first time. What they draw is kept, and drawn where its flags put it: under the highway at once, the
// rest when the highway is done, while the depth buffer still has the notes in it. After that the game clears it.
//
// It is all made of GL calls of this library's own table, as the overlay's is (shims/platform/src/rsp_overlay.c), so the
// Metal core and Linux's OpenGL draw it by the same code, into whatever target and with whatever multisampling the
// highway has. The game's state is read the first time something is drawn, and put back.
#include "gl_api.h"
#include "rs_scene.h"
#include "../../include/rs_mod_time.h"
#include "../../include/rs_render.h"

#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RS_EXPORT __attribute__((visibility("default")))

#define GL_ACTIVE_TEXTURE 0x84E0
#define GL_ALPHA_TEST 0x0BC0
#define GL_ARRAY_BUFFER 0x8892
#define GL_ARRAY_BUFFER_BINDING 0x8894
#define GL_BLEND 0x0BE2
#define GL_BLEND_DST_ALPHA 0x80CA
#define GL_BLEND_DST_RGB 0x80C8
#define GL_BLEND_EQUATION_RGB 0x8009
#define GL_BLEND_SRC_ALPHA 0x80CB
#define GL_BLEND_SRC_RGB 0x80C9
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_COLOR_WRITEMASK 0x0C23
#define GL_COMPILE_STATUS 0x8B81
#define GL_CULL_FACE 0x0B44
#define GL_CURRENT_PROGRAM 0x8B8D
#define GL_DEPTH_FUNC 0x0B74
#define GL_DEPTH_TEST 0x0B71
#define GL_DEPTH_WRITEMASK 0x0B72
#define GL_EXTENSIONS 0x1F03
#define GL_FALSE 0
#define GL_FILL 0x1B02
#define GL_FLOAT 0x1406
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_FRONT_AND_BACK 0x0408
#define GL_FUNC_ADD 0x8006
#define GL_LEQUAL 0x0203
#define GL_LINEAR 0x2601
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_LINK_STATUS 0x8B82
#define GL_ONE 1
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_PIXEL_UNPACK_BUFFER 0x88EC
#define GL_PIXEL_UNPACK_BUFFER_BINDING 0x88EF
#define GL_POLYGON_MODE 0x0B40
#define GL_RGBA 0x1908
#define GL_STENCIL_TEST 0x0B90
#define GL_STREAM_DRAW 0x88E0
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE_BINDING_2D 0x8069
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_TRIANGLES 0x0004
#define GL_TRUE 1
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_UNPACK_CLIENT_STORAGE_APPLE 0x85B2
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#define GL_UNPACK_SKIP_PIXELS 0x0CF4
#define GL_UNPACK_SKIP_ROWS 0x0CF3
#define GL_UNSIGNED_BYTE 0x1401
#define GL_VERTEX_ARRAY_BINDING 0x85B5
#define GL_VERTEX_SHADER 0x8B31
#define GL_ZERO 0

enum { FLAGS = RS_SCENE_DEPTH | RS_SCENE_UNDER | RS_SCENE_ADD, MOST_PIXELS = 4096 };

// --- who draws ------------------------------------------------------------------------------------------------------
typedef struct {
    rs_scene_fn fn;
    void *user;
    int said;  // the quads were too many once, and the log has it
} place;
static place g_place[RS_SCENE_MOST_FUNCTIONS];
static int g_places;  // read without the lock: one is whole before it is counted
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

// The file a mod's function is in
static const char *who(const void *fn) {
    Dl_info in = {0};
    if (!fn || !dladdr(fn, &in) || !in.dli_fname)
        return "a mod";
    const char *slash = strrchr(in.dli_fname, '/');
    return slash ? slash + 1 : in.dli_fname;
}
static const void *address(rs_scene_fn fn) {
    const void *at;
    memcpy(&at, &fn, sizeof at);
    return at;
}

RS_EXPORT int rs_scene_on_draw(rs_scene_fn fn, void *user) {
    static int state;  // 1: the app calls rs_scene_run from now on, -1: it can't
    int r = -1;
    if (!fn)
        return -1;
    pthread_mutex_lock(&g_lock);
    if (!state) {
        int (*start)(rs_scene_run_fn);
        *(void **)&start = dlsym(RTLD_DEFAULT, "rs_scene_start");
        state = start && !start(rs_scene_run) ? 1 : -1;
    }
    if (state < 0) {
        fprintf(stderr, "[render] scene: the highways of this game aren't known, and %s draws nothing in them\n", who(address(fn)));
    } else if (g_places == RS_SCENE_MOST_FUNCTIONS) {
        fprintf(stderr, "[render] scene: the %d places for drawing are taken, none left for %s\n", RS_SCENE_MOST_FUNCTIONS,
                who(address(fn)));
    } else {
        g_place[g_places] = (place){fn, user, 0};
        __atomic_store_n(&g_places, g_places + 1, __ATOMIC_RELEASE);
        r = 0;
    }
    pthread_mutex_unlock(&g_lock);
    return r;
}

// --- what is drawn --------------------------------------------------------------------------------------------------
struct rs_scene_image {
    GLuint tex;
    int w, h;
    int gone;  // the mod is done with it, and a quad of this highway may still want it
    rs_scene_image *next;
};
// A corner. The colour has its alpha in it already; `cover` is 0 for light that is added
typedef struct { float pos[3], uv[2], rgba[4], cover; } corner;
typedef struct { rs_scene_image *image; uint32_t flags; } quad;

static corner *g_corner;  // six a quad
static quad *g_quad;
static int g_quads;
static rs_scene_image *g_gone;
static int g_images;

static rs_scene_frame *g_frame;  // the one a mod's function has now
static place *g_now;             // and whose
static pthread_t g_thread;

static int in_callback(const rs_scene_frame *f) {
    return f && f == __atomic_load_n(&g_frame, __ATOMIC_ACQUIRE) && pthread_equal(g_thread, pthread_self());
}

RS_EXPORT int rs_scene_quad(rs_scene_frame *f, rs_scene_image *image, const float corners[4][3], const float uv[4][2],
                            const uint32_t rgba[4], uint32_t flags) {
    static const float whole[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    if (!in_callback(f) || !corners || (flags & ~(uint32_t)FLAGS) || (image && image->gone))
        return -1;
    for (int i = 0; i < 12; i++)
        if (!isfinite(corners[i / 3][i % 3]))
            return -1;
    if (g_quads == RS_SCENE_MOST_QUADS) {
        if (!g_now->said++)
            fprintf(stderr, "[render] scene: a highway has room for %d quads a frame, all of its mods' together: some of %s's "
                            "are left out\n", RS_SCENE_MOST_QUADS, who(address(g_now->fn)));
        return -1;
    }
    if (!g_corner && !(g_corner = malloc(sizeof *g_corner * 6 * RS_SCENE_MOST_QUADS)))
        return -1;
    if (!g_quad && !(g_quad = malloc(sizeof *g_quad * RS_SCENE_MOST_QUADS)))
        return -1;
    if (!uv)
        uv = whole;
    corner c[4];
    for (int i = 0; i < 4; i++) {
        const uint32_t v = rgba ? rgba[i] : 0xffffffff;
        const float a = (float)(v & 255) / 255.0f;
        c[i] = (corner){{corners[i][0], corners[i][1], corners[i][2]}, {uv[i][0], uv[i][1]},
                        {(float)(v >> 24) / 255.0f * a, (float)(v >> 16 & 255) / 255.0f * a, (float)(v >> 8 & 255) / 255.0f * a, a},
                        flags & RS_SCENE_ADD ? 0.0f : 1.0f};
    }
    for (int i = 0; i < 6; i++)
        g_corner[g_quads * 6 + i] = c[order[i]];
    g_quad[g_quads++] = (quad){image, flags};
    return 0;
}

RS_EXPORT int rs_scene_line(rs_scene_frame *f, const float from[3], const float to[3], float width, uint32_t rgba,
                            uint32_t flags) {
    if (!in_callback(f) || !from || !to || !(width > 0))
        return -1;
    // A quad along the line, turned to the camera: its sides are square to the line and to the way to the eye
    float along[3], sight[3], side[3], long2 = 0;
    for (int i = 0; i < 3; i++)
        along[i] = to[i] - from[i], sight[i] = f->eye[i] - (from[i] + to[i]) / 2;
    for (int i = 0; i < 3; i++)
        side[i] = along[(i + 1) % 3] * sight[(i + 2) % 3] - along[(i + 2) % 3] * sight[(i + 1) % 3], long2 += side[i] * side[i];
    if (!isfinite(long2))
        return -1;
    if (!(long2 > 0))
        return 0;  // it has no length, or points at the eye: nothing is seen of it
    float c[4][3];
    for (int i = 0; i < 3; i++) {
        const float s = side[i] / sqrtf(long2) * width / 2;
        c[0][i] = from[i] + s, c[1][i] = to[i] + s, c[2][i] = to[i] - s, c[3][i] = from[i] - s;
    }
    return rs_scene_quad(f, NULL, (const float (*)[3])c, NULL, (const uint32_t[4]){rgba, rgba, rgba, rgba}, flags);
}

// --- GL -------------------------------------------------------------------------------------------------------------
static struct {
    GLint program, vao, array_buf, active_tex, tex0, unpack_buf, polygon_mode[2];
    GLint src_rgb, dst_rgb, src_a, dst_a, blend_eq, depth_func;
    GLint align, row, skip_rows, skip_px, client;
    GLboolean blend, depth, cull, stencil, alpha_test, depth_mask, mask[4];
} g_was;
static int g_touched;  // that is the game's, and ours is set

static GLuint g_prog, g_vao, g_vbo, g_white;
static GLint g_u_clip;
static int g_failed;

// Apple's OpenGL 2.1 and the core profile's names for the same calls (rsp_overlay.c)
static void (*p_gen_vao)(GLsizei, GLuint *);
static void (*p_bind_vao)(GLuint);

static const char k_vs[] =
    "#version 120\n"
    "attribute vec3 a_pos;\n"
    "attribute vec2 a_uv;\n"
    "attribute vec4 a_color;\n"
    "attribute float a_cover;\n"
    "uniform mat4 u_clip;\n"
    "varying vec2 v_uv;\n"
    "varying vec4 v_color;\n"
    "varying float v_cover;\n"
    "void main() {\n"
    "  v_uv = a_uv;\n"
    "  v_color = a_color;\n"
    "  v_cover = a_cover;\n"
    "  gl_Position = u_clip * vec4(a_pos, 1.0);\n"
    "}\n";
static const char k_fs[] =
    "#version 120\n"
    "uniform sampler2D u_tex;\n"
    "varying vec2 v_uv;\n"
    "varying vec4 v_color;\n"
    "varying float v_cover;\n"
    "void main() {\n"
    "  vec4 c = texture2D(u_tex, v_uv) * v_color;\n"
    "  gl_FragColor = vec4(c.rgb, c.a * v_cover);\n"
    "}\n";

static GLuint compile(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    GLint ok = 0;
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (ok)
        return s;
    char log[512] = "";
    glGetShaderInfoLog(s, sizeof log, NULL, log);
    fprintf(stderr, "[render] scene: shader: %s\n", log);
    glDeleteShader(s);
    return 0;
}

static void tex_params(GLint min) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static int make_objects(void) {
    if (g_prog)
        return 1;
    GLuint vs = compile(GL_VERTEX_SHADER, k_vs), fs = compile(GL_FRAGMENT_SHADER, k_fs), p = 0;
    GLint ok = 0;
    if (vs && fs) {
        p = glCreateProgram();
        glAttachShader(p, vs);
        glAttachShader(p, fs);
        glBindAttribLocation(p, 0, "a_pos");
        glBindAttribLocation(p, 1, "a_uv");
        glBindAttribLocation(p, 2, "a_color");
        glBindAttribLocation(p, 3, "a_cover");
        glLinkProgram(p);
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[512] = "";
            glGetProgramInfoLog(p, sizeof log, NULL, log);
            fprintf(stderr, "[render] scene: link: %s\n", log);
            glDeleteProgram(p);
        }
    }
    if (vs)
        glDeleteShader(vs);
    if (fs)
        glDeleteShader(fs);
    if (!ok) {
        g_failed = 1;
        return 0;
    }
    g_prog = p;
    g_u_clip = glGetUniformLocation(p, "u_clip");
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "u_tex"), 0);
    glGenBuffers(1, &g_vbo);
    p_gen_vao(1, &g_vao);
    p_bind_vao(g_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    static const struct { GLint n; size_t at; } in[4] = {
        {3, offsetof(corner, pos)}, {2, offsetof(corner, uv)}, {4, offsetof(corner, rgba)}, {1, offsetof(corner, cover)}};
    for (GLuint i = 0; i < 4; i++) {
        glVertexAttribPointer(i, in[i].n, GL_FLOAT, GL_FALSE, sizeof(corner), (const void *)in[i].at);
        glEnableVertexAttribArray(i);
    }
    static const uint8_t white[4] = {255, 255, 255, 255};
    glGenTextures(1, &g_white);
    glBindTexture(GL_TEXTURE_2D, g_white);
    tex_params(GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
    return 1;
}

static void enable(GLenum cap, GLboolean on) {
    if (on)
        glEnable(cap);
    else
        glDisable(cap);
}

// The game's state is kept and ours set, once a run. The target, the viewport and the scissor box stay the highway's.
static int begin(void) {
    if (g_failed)
        return 0;
    if (g_touched)
        return 1;
    if (!p_bind_vao) {
        const char *ext = (const char *)glGetString(GL_EXTENSIONS);
        const int apple = ext && strstr(ext, "GL_APPLE_vertex_array_object");
        p_gen_vao = apple ? glGenVertexArraysAPPLE : glGenVertexArrays;
        p_bind_vao = apple ? glBindVertexArrayAPPLE : glBindVertexArray;
    }
    glGetIntegerv(GL_CURRENT_PROGRAM, &g_was.program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &g_was.vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &g_was.array_buf);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &g_was.active_tex);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &g_was.tex0);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &g_was.unpack_buf);
    glGetIntegerv(GL_POLYGON_MODE, g_was.polygon_mode);
    glGetIntegerv(GL_BLEND_SRC_RGB, &g_was.src_rgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &g_was.dst_rgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &g_was.src_a);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &g_was.dst_a);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &g_was.blend_eq);  // (the game sets one for both: glBlendEquation)
    glGetIntegerv(GL_DEPTH_FUNC, &g_was.depth_func);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &g_was.align);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &g_was.row);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS, &g_was.skip_rows);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &g_was.skip_px);
    glGetIntegerv(GL_UNPACK_CLIENT_STORAGE_APPLE, &g_was.client);
    glGetBooleanv(GL_BLEND, &g_was.blend);
    glGetBooleanv(GL_DEPTH_TEST, &g_was.depth);
    glGetBooleanv(GL_CULL_FACE, &g_was.cull);
    glGetBooleanv(GL_STENCIL_TEST, &g_was.stencil);
    glGetBooleanv(GL_ALPHA_TEST, &g_was.alpha_test);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &g_was.depth_mask);
    glGetBooleanv(GL_COLOR_WRITEMASK, g_was.mask);
    g_touched = 1;
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_CLIENT_STORAGE_APPLE, GL_FALSE);
    if (!make_objects())
        return 0;
    glUseProgram(g_prog);
    p_bind_vao(g_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glBlendEquation(GL_FUNC_ADD);
    // colours have their alpha in them; the target's own alpha stays as the game left it
    glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glEnable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_ALPHA_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    return 1;
}

static void end(void) {
    if (!g_touched)
        return;
    g_touched = 0;
    glUseProgram((GLuint)g_was.program);
    p_bind_vao((GLuint)g_was.vao);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)g_was.array_buf);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)g_was.tex0);
    glActiveTexture((GLenum)g_was.active_tex);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)g_was.unpack_buf);
    if (g_was.polygon_mode[0] == g_was.polygon_mode[1]) {
        glPolygonMode(GL_FRONT_AND_BACK, (GLenum)g_was.polygon_mode[0]);
    } else {
        glPolygonMode(0x0404 /* GL_FRONT */, (GLenum)g_was.polygon_mode[0]);
        glPolygonMode(0x0405 /* GL_BACK */, (GLenum)g_was.polygon_mode[1]);
    }
    glBlendFuncSeparate((GLenum)g_was.src_rgb, (GLenum)g_was.dst_rgb, (GLenum)g_was.src_a, (GLenum)g_was.dst_a);
    glBlendEquation((GLenum)g_was.blend_eq);
    glDepthFunc((GLenum)g_was.depth_func);
    glPixelStorei(GL_UNPACK_ALIGNMENT, g_was.align);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, g_was.row);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, g_was.skip_rows);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, g_was.skip_px);
    glPixelStorei(GL_UNPACK_CLIENT_STORAGE_APPLE, g_was.client);
    enable(GL_BLEND, g_was.blend);
    enable(GL_DEPTH_TEST, g_was.depth);
    enable(GL_CULL_FACE, g_was.cull);
    enable(GL_STENCIL_TEST, g_was.stencil);
    enable(GL_ALPHA_TEST, g_was.alpha_test);
    glDepthMask(g_was.depth_mask);
    glColorMask(g_was.mask[0], g_was.mask[1], g_was.mask[2], g_was.mask[3]);
}

// --- images ---------------------------------------------------------------------------------------------------------
// The bound image's pixels, with its smaller sizes for where it is far away
static void upload(const rs_scene_image *image, const void *rgba) {
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image->w, image->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glGenerateMipmap(GL_TEXTURE_2D);
}

RS_EXPORT rs_scene_image *rs_scene_image_create(rs_scene_frame *f, int w, int h) {
    if (!in_callback(f) || w < 1 || h < 1 || w > MOST_PIXELS || h > MOST_PIXELS)
        return NULL;
    if (g_images == RS_SCENE_MOST_IMAGES) {
        static int said;
        if (!said++)
            fprintf(stderr, "[render] scene: there are %d images already, no more for %s\n", RS_SCENE_MOST_IMAGES,
                    who(address(g_now->fn)));
        return NULL;
    }
    if (!begin())
        return NULL;
    rs_scene_image *image = calloc(1, sizeof *image);
    void *clear = calloc((size_t)w * (size_t)h, 4);
    if (image && clear) {
        image->w = w, image->h = h;
        glGenTextures(1, &image->tex);
        glBindTexture(GL_TEXTURE_2D, image->tex);
        tex_params(GL_LINEAR_MIPMAP_LINEAR);
        upload(image, clear);
        g_images++;
    } else {
        free(image);
        image = NULL;
    }
    free(clear);
    return image;
}

RS_EXPORT int rs_scene_image_update(rs_scene_frame *f, rs_scene_image *image, const void *rgba, int stride) {
    if (!in_callback(f) || !image || !rgba || image->gone)
        return -1;
    const size_t row = (size_t)image->w * 4;
    if (!stride)
        stride = (int)row;
    if (stride < (int)row)
        return -1;
    char *packed = NULL;
    if ((size_t)stride != row) {
        if (!(packed = malloc(row * (size_t)image->h)))
            return -1;
        for (int y = 0; y < image->h; y++)
            memcpy(packed + (size_t)y * row, (const char *)rgba + (size_t)y * (size_t)stride, row);
    }
    const int ok = begin();
    if (ok) {
        glBindTexture(GL_TEXTURE_2D, image->tex);
        upload(image, packed ? packed : rgba);
    }
    free(packed);
    return ok ? 0 : -1;
}

RS_EXPORT void rs_scene_image_destroy(rs_scene_frame *f, rs_scene_image *image) {
    if (!in_callback(f) || !image || image->gone)
        return;
    image->gone = 1;
    image->next = g_gone;
    g_gone = image;
}

RS_EXPORT void rs_scene_image_size(const rs_scene_image *image, int *w, int *h) {
    if (w)
        *w = image ? image->w : 0;
    if (h)
        *h = image ? image->h : 0;
}

// --- a highway ------------------------------------------------------------------------------------------------------
// The quads that go under the highway, or the others, in the order the mods drew them: as few draws as that allows
static void draw(const rs_scene_view *view, int under) {
    int n = 0, any = 0;
    for (int i = 0; i < g_quads; i++)
        any += !(g_quad[i].flags & RS_SCENE_UNDER) == !under;
    if (!any || !begin())
        return;
    glUniformMatrix4fv(g_u_clip, 1, GL_FALSE, view->to_clip);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(corner) * 6 * (size_t)g_quads), g_corner, GL_STREAM_DRAW);
    for (int i = 0; i < g_quads; i += n) {
        const quad *q = &g_quad[i];
        const uint32_t kind = q->flags & (RS_SCENE_UNDER | RS_SCENE_DEPTH);
        for (n = 1; i + n < g_quads && q[n].image == q->image && (q[n].flags & (RS_SCENE_UNDER | RS_SCENE_DEPTH)) == kind; n++)
            ;
        if (!(kind & RS_SCENE_UNDER) != !under)
            continue;
        glBindTexture(GL_TEXTURE_2D, q->image ? q->image->tex : g_white);
        enable(GL_DEPTH_TEST, kind == RS_SCENE_DEPTH);
        glDrawArrays(GL_TRIANGLES, i * 6, n * 6);
    }
}

RS_EXPORT void rs_scene_run(const rs_scene_view *view, int ends) {
    static uint32_t index[RS_SCENE_PLAYERS];
    static int player = -1;  // whose highway's quads there are
    const int places = __atomic_load_n(&g_places, __ATOMIC_ACQUIRE);
    if (!places || view->player < 0 || view->player >= RS_SCENE_PLAYERS)
        return;
    if (!ends) {
        rs_scene_frame f = {.size = sizeof f, .player = view->player, .index = index[view->player]++};
        memcpy(f.eye, view->eye, sizeof f.eye);
        memcpy(f.right, view->right, sizeof f.right);
        memcpy(f.up, view->up, sizeof f.up);
        g_quads = 0;
        player = view->player;
        g_thread = pthread_self();
        for (int i = 0; i < places; i++) {
            // (each gets the frame as it was: what a mod writes in it is its own)
            rs_scene_frame its = f;
            g_now = &g_place[i];
            __atomic_store_n(&g_frame, &its, __ATOMIC_RELEASE);
            RS_MOD_CALL(g_now->fn, g_now->fn(&its, g_now->user));
            __atomic_store_n(&g_frame, NULL, __ATOMIC_RELEASE);
        }
        draw(view, 1);
        end();
        return;
    }
    if (player != view->player)
        return;
    player = -1;
    draw(view, 0);
    end();
    g_quads = 0;
    for (rs_scene_image *image; (image = g_gone) != NULL; g_images--) {
        g_gone = image->next;
        glDeleteTextures(1, &image->tex);
        free(image);
    }
}
