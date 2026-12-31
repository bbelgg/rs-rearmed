// Vulkan core: HDR inside the game's frame (RS_HDR=auto and glow; docs/linux/DESIGN.md, "HDR"): what linux/gl/hdr_gl.c
// and picture_gl.c do on OpenGL, and say why, with their rules word for word.
//
// The draw that puts the finished stage into the back buffer is found (rsm_hdr_draw), and what it drew is lifted there
// (rsp_hdr.h's lift); the highway, the text and the menus come over it as they are, at ordinary white.
//
//   Auto HDR (rsm_hdr_level 1): framebuffer 0, and Learn & Play's back buffer, have half floats.
//   Real glow (2): the textures the stage is drawn into have them too, from when they are first attached.
//
// A target of 8 bits cuts what a shader writes off at 0 and 1, and the games count on that. Vulkan has no switch for it
// (OpenGL's glClampColor), so each fragment shader has the cut at its end, and the pipeline says which (rsm_pkey::cut).
//
// The passes here are draws of the core's own in the frame's list: nothing of GL's state is changed by them. The lift
// itself is drawn as the game's stage would have been, first of its pass and over all of it, so that MSAA is what it is
// without HDR (vk_pass.c: a pass whose samples come with such a draw).
#include "vk_present.h"

#include <stdlib.h>
#include <string.h>

#include "rsp_hdr.h"

int rsm_hdr_level;

enum { RSM_HDR_NEW, RSM_HDR_PLAIN, RSM_HDR_FLOAT };  // RSMTexture::hdr: not looked at; as the game has it; half floats

typedef struct {
    RSMProgram *p;  // the name table's
    GLint step, first, top, noise, size;
    int slot[2];    // which of its pictures each of its samplers' bindings takes
} rsm_hdr_program;

typedef struct rsm_hdr {
    float top;    // this frame's lift, 1 none
    float share;  // of the lift there is: none with a video, then more with each frame
    bool over;    // the stage is finished
    bool video;   // and had a video on it
    int videos;   // textures that hold one
    unsigned long frames, lifts;  // the frames with a lift to be had, and those that got it
    GLuint back;  // Learn & Play's back buffer; 0: the game draws into framebuffer 0
    RSMImage *stage, *mean[3], *cut;
    rsm_hdr_program copy, means, lift;
    rsm_sampler nearest, linear;
    int cut_unit;  // the unit whose scene is a copy cut off at white, till the draw is done; -1
    bool ends, alone, lifted;  // the draw ends the stage: into a picture of its own; and is lifted
} rsm_hdr;

// --- Made and gone ---------------------------------------------------------------------------------------
static bool rsm_hdr_program_make(RSMContext *ctx, rsm_hdr_program *hp, const char *fragment) {
    static const char vertex[] =
        "#version 120\nvarying vec2 v_uv;\nvoid main() {\n"
        "  vec2 p = vec2(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0);\n"
        "  v_uv = p * 0.5 + 0.5;\n  gl_Position = vec4(p, 0.0, 1.0);\n}\n";
    const char *text[2] = {vertex, fragment};
    GLuint name = rsmtl_glCreateProgram();
    for (int i = 0; i < 2; i++) {
        GLuint s = rsmtl_glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
        rsmtl_glShaderSource(s, 1, &text[i], NULL);
        rsmtl_glCompileShader(s);
        rsmtl_glAttachShader(name, s);
        rsmtl_glDeleteShader(s);
    }
    rsmtl_glLinkProgram(name);
    RSMProgram *p = rsm_get(&ctx->objects, name);
    if (!p || !p->linked) {
        rsm_log("HDR: a shader is not to be had: %s", p && p->log ? p->log : "?");
        return false;
    }
    hp->p = p;
    hp->step = rsmtl_glGetUniformLocation(name, "u_step");
    hp->first = rsmtl_glGetUniformLocation(name, "u_first");
    hp->top = rsmtl_glGetUniformLocation(name, "u_top");
    hp->noise = rsmtl_glGetUniformLocation(name, "u_noise");
    hp->size = rsmtl_glGetUniformLocation(name, "u_mean_size");
    GLint mean = rsmtl_glGetUniformLocation(name, "u_mean");
    for (int i = 0; i < p->n_tex && i < 2; i++)
        hp->slot[i] = mean >= 0 && p->tex_loc[i] == mean;
    return p->n_tex <= 2;
}

bool rsm_hdr_open(RSMContext *ctx) {
    if (!rsm_hdr_level)
        return true;
    rsm_hdr *h = ctx->hdr = calloc(1, sizeof *h);
    if (!h)
        return false;
    h->top = h->share = 1;
    h->cut_unit = -1;
    RSMTexture t = {.p = {GL_NEAREST, GL_NEAREST, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE, GL_NONE,
                          GL_LEQUAL, 1, -1000, 1000, 0, 0, 0}};
    rsm_texture_sampler(ctx, &t);
    h->nearest = t.sampler;
    t.p.min_filter = t.p.mag_filter = GL_LINEAR;
    rsm_texture_sampler(ctx, &t);
    h->linear = t.sampler;
    RSMContext *was = rsm_tls;
    rsm_tls = ctx;
    bool ok = rsm_hdr_program_make(ctx, &h->copy, "#version 120\nuniform sampler2D u_frame;\nvarying vec2 v_uv;\n"
                                                  "void main() { gl_FragColor = texture2D(u_frame, v_uv); }\n") &&
              rsm_hdr_program_make(ctx, &h->means, RSP_HDR_MEAN_FS) &&
              rsm_hdr_program_make(ctx, &h->lift, RSP_HDR_LIFT_FS);
    rsm_tls = was;
    return ok;
}

void rsm_hdr_close(RSMContext *ctx) {
    rsm_hdr *h = ctx->hdr;
    if (!h)
        return;
    rsm_image_release(ctx, h->stage);
    for (int k = 0; k < 3; k++)
        rsm_image_release(ctx, h->mean[k]);
    rsm_image_release(ctx, h->cut);
    free(h);  // (the programs went with the names)
    ctx->hdr = NULL;
}

// --- Draws of ours -----------------------------------------------------------------------------------------
static bool rsm_hdr_image(RSMContext *ctx, RSMImage **im, int w, int h, VkFormat fmt) {
    if (*im && (*im)->w == w && (*im)->h == h && (*im)->fmt == fmt)
        return true;
    rsm_image_release(ctx, *im);
    return (*im = rsm_image_new(ctx, fmt, w, h, 1, false)) != NULL;
}

static void rsm_hdr_uniform(RSMContext *ctx, const rsm_hdr_program *hp, GLint loc, int n, float x, float y) {
    RSMProgram *was = ctx->prog;
    ctx->prog = hp->p;
    if (n == 1)
        rsmtl_glUniform1f(loc, x);
    else
        rsmtl_glUniform2f(loc, x, y);
    ctx->prog = was;
}

// One triangle over all of the open pass, with one picture or two
static void rsm_hdr_over(RSMContext *ctx, const rsm_hdr_program *hp, const rsm_view *v[2], const rsm_sampler *s[2]) {
    RSMProgram *p = hp->p;
    rsm_pkey k;
    memset(&k, 0, sizeof k);
    k.vs = p->vs->uid, k.fs = p->fs->uid;
    k.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    k.n_tex = (uint8_t)p->n_tex;
    k.color_fmt = ctx->pass_color_fmt, k.depth_fmt = ctx->pass_depth_fmt;
    k.color_mask = 15, k.alpha_func = 7;
    k.samples = (uint8_t)ctx->pass_samples;
    k.ds = rsv.eds ? 0 : VK_COMPARE_OP_ALWAYS;
    VkPipeline pipe = rsm_pipeline(ctx, p, &k);
    if (!pipe)  // (the stage would stay black)
        rsm_stop("a pass of HDR's over the game's picture couldn't be made");
    uint32_t key[4];
    VkDescriptorImageInfo info[2];
    for (int i = 0; i < p->n_tex; i++) {
        int from = hp->slot[i];
        key[2 * i] = v[from]->uid, key[2 * i + 1] = s[from]->uid;
        info[i] = (VkDescriptorImageInfo){s[from]->smp, v[from]->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    }
    rsm_list *l = &ctx->list;
    *rsm_push(&l->dyns) = (rsm_dyn){.viewport = {0, 0, (float)ctx->pass_w, (float)ctx->pass_h, 0, 1},
                                    .scissor = {0, 0, ctx->pass_w, ctx->pass_h},
                                    .ds = VK_COMPARE_OP_ALWAYS};
    rsm_blocks(ctx, p);
    rsm_entry *e = rsm_push(&l->entries);
    memset(e, 0, sizeof *e);
    e->kind = RSM_E_DRAW;
    e->n_tex = k.n_tex;
    e->d.pipe = pipe;
    e->d.blocks = p->block_chunk->blocks;
    memcpy(e->d.block_off, p->block_off, sizeof e->d.block_off);
    e->d.textures = rsm_texture_set(ctx, key, info, p->n_tex);
    e->d.binds = l->binds.n;
    e->d.count = 3;
    e->d.instances = 1;
    e->d.dyn = l->dyns.n - 1;
    l->passes.v[l->passes.n - 1].count++;
    ctx->dyn_valid = false;
}

// All of FROM into TO, a picture of ours or one that is about to be a texture's
static void rsm_hdr_into(RSMContext *ctx, RSMImage *to, const rsm_hdr_program *hp, RSMImage *from, int swz,
                         const rsm_sampler *s) {
    rsm_target_only(ctx, to);
    if (!rsm_begin_pass(ctx))
        return;
    const rsm_view *v = rsm_image_sampled(ctx, from, swz);
    rsm_use_sampled(ctx, from);
    rsm_hdr_over(ctx, hp, (const rsm_view *[2]){v, v}, (const rsm_sampler *[2]){s, s});
    rsm_end_pass(ctx);
    ctx->fb_dirty = true;  // (the game's targets again)
}

// --- The game's textures ---------------------------------------------------------------------------------------
// A texture of 8 bits given again with half floats, and what is in it kept
static bool rsm_hdr_float(RSMContext *ctx, RSMTexture *t) {
    RSMImage *im = rsm_image_new(ctx, VK_FORMAT_R16G16B16A16_SFLOAT, t->w, t->h, 1, false), *was = t->img;
    if (!im)
        return false;
    rsm_end_pass(ctx);  // (a clear still to come on it is something it has)
    if (was->filled)
        rsm_hdr_into(ctx, im, &ctx->hdr->copy, was, RSM_SWZ_NONE, &ctx->hdr->nearest);
    t->img = im;
    t->fmt = im->fmt;
    t->hdr = RSM_HDR_FLOAT;
    rsm_image_release(ctx, was);
    rsm_fb_changed(ctx);
    return true;
}

static bool rsm_hdr_eight(const RSMTexture *t) {  // the games' own colour targets
    return t->img && t->target == GL_TEXTURE_2D && t->levels == 1 && t->swz == RSM_SWZ_NONE &&
           (t->fmt == VK_FORMAT_R8G8B8A8_UNORM || t->fmt == VK_FORMAT_B8G8R8A8_UNORM);
}

// Learn & Play's back buffer: a lifted stage has to fit in it
void rsmtl_gfx_back_texture(rs_gfx_context *c, unsigned tex, int w, int h) {
    RSMContext *ctx = (RSMContext *)c;
    if (!ctx || !ctx->hdr)
        return;
    (void)w, (void)h;
    ctx->hdr->back = tex;
    RSMContext *was = rsm_tls;
    rsm_tls = ctx;
    RSMTexture *t = rsm_get(&ctx->textures, tex);
    if (t && rsm_hdr_eight(t) && !rsm_hdr_float(ctx, t))
        rsm_log("HDR: no memory for the back buffer's half floats: nothing in it is above white");
    rsm_tls = was;
}

// Real glow: a colour texture drawn into for the first time, of the frame's shape and at least an eighth of its size, is
// one the stage and its lights are added up in. (picture_gl.c's float_target says why not the others.)
void rsm_hdr_target(RSMContext *ctx, RSMTexture *t) {
    if (rsm_hdr_level < 2 || t->hdr || !t->img)
        return;
    t->hdr = RSM_HDR_PLAIN;
    const long w = t->w, h = t->h, fw = ctx->w, fh = ctx->h;
    const long off = w * fh - h * fw, most = fw > fh ? fw : fh;  // (a side rounded to a whole pixel)
    if (!rsm_hdr_eight(t) || w * 8 < fw || off > most || off < -most || labs(w * 2 - fw) <= 1)
        return;
    static int told;
    if (rsm_hdr_float(ctx, t) && told++ < 12)
        rsm_log("HDR: a %ldx%ld target keeps what is above white", w, h);
}

// The textures that hold a video's picture (render_gl.c has the rule)
static void rsm_hdr_video(RSMContext *ctx, RSMTexture *t, bool video) {
    if (t->video == video)
        return;
    t->video = video;
    ctx->hdr->videos += video ? 1 : -1;
}
static bool rsm_hdr_video_size(int w, int h) { return w >= 512 && h & (h - 1); }
void rsm_hdr_given(RSMContext *ctx, RSMTexture *t, GLenum format, GLenum type, int w, int h, bool data) {
    rsm_hdr_video(ctx, t, data && type == GL_UNSIGNED_BYTE && rsm_hdr_video_size(w, h) &&
                              (format == GL_RED || format == GL_LUMINANCE || format == GL_ALPHA));
}
void rsm_hdr_filled(RSMContext *ctx, RSMTexture *t) {
    if (rsm_hdr_video_size(t->w, t->h))
        rsm_hdr_video(ctx, t, true);
}
void rsm_hdr_no_video(RSMContext *ctx, RSMTexture *t) {
    if (ctx && ctx->hdr)
        rsm_hdr_video(ctx, t, false);
}

// --- The frame ---------------------------------------------------------------------------------------------------
void rsm_hdr_frame(RSMContext *ctx, float top) {
    rsm_hdr *h = ctx->hdr;
    h->share = h->video ? 0 : h->share < 1 - 1.0f / 32 ? h->share + 1.0f / 32 : 1;
    h->top = 1 + (top - 1) * h->share;
    h->over = h->video = false;
    ctx->fb_dirty = true;
    if (h->top > 1.001f && ++h->frames == 3600 && !h->lifts)  // (the log's word on why nothing is brighter)
        rsm_log("HDR: no stage found to lift in %lu frames", h->frames);
}

static bool rsm_hdr_held(const RSMContext *ctx) { return ctx->show && ctx->show->game_color; }

// The colours the draw framebuffer has, where they are a texture's
static RSMTexture *rsm_hdr_bound(const RSMContext *ctx) {
    const RSMFramebuffer *fb = ctx->draw_fb ? rsm_get(&ctx->framebuffers, ctx->draw_fb) : NULL;
    const rsm_attachment *a = fb ? &fb->att[RSM_ATT_COLOR0] : NULL;
    return a && a->type == GL_TEXTURE ? a->obj : NULL;
}

// Whether the back buffer is what the game draws into: Learn & Play's texture, or the Mac game's framebuffer 0
static bool rsm_hdr_back(const RSMContext *ctx) {
    GLuint back = ctx->hdr->back;
    return back ? ctx->draw_fb && rsm_hdr_bound(ctx) == rsm_get(&ctx->textures, back) : !ctx->draw_fb;
}

// Auto HDR: all of the game's own drawing is cut off at white, and a target of 8 bits does that itself. Real glow: what is
// drawn over the finished stage is, each light of the highway for itself, and what they add up to is not.
uint8_t rsm_hdr_cut(const RSMContext *ctx) {
    if (ctx->pass_color_fmt != VK_FORMAT_R16G16B16A16_SFLOAT || rsm_hdr_held(ctx))
        return RSV_CUT_NONE;
    if (rsm_hdr_level < 2)
        return rsm_hdr_back(ctx) ? RSV_CUT_WHITE : RSV_CUT_NONE;
    return ctx->hdr->over && rsm_hdr_back(ctx) ? RSV_CUT_WHITE : RSV_CUT_LIGHT;
}

// The units the draw samples a 2D texture of, a bit each
static unsigned rsm_hdr_units(const RSMContext *ctx) {
    const RSMProgram *p = ctx->prog;
    unsigned m = 0;
    for (int i = 0; i < p->n_tex; i++) {
        int unit = p->int_values[p->tex_loc[i]];
        if (!p->tex_cube[i] && unit >= 0 && unit < RSM_MAX_UNITS)
            m |= 1u << unit;
    }
    return m;
}

// Before a draw while there is a video. One that samples more than one texture of it makes its planes into one picture,
// which what it draws into holds from now on. One that samples its picture puts it on the stage, which isn't lifted then.
static void rsm_hdr_video_drawn(RSMContext *ctx, unsigned units) {
    rsm_hdr *h = ctx->hdr;
    int n = 0;
    for (; units; units &= units - 1) {
        const RSMTexture *t = rsm_get(&ctx->textures, ctx->tex2d[__builtin_ctz(units)]);
        n += t && t->video;
    }
    RSMTexture *into = n > 1 ? rsm_hdr_bound(ctx) : NULL;
    if (into)
        rsm_hdr_video(ctx, into, true);
    else if (n && !h->over)
        h->video = true, h->top = 1;
}

// Two of the game's draws are looked for, both of the few vertices of a rectangle over all of their target, and opaque;
// without depth of field one draw is both:
//   - the one that puts the finished stage into the back buffer, the first there that samples a texture of the frame's
//     size: it is lifted after it;
//   - Real glow's: the menus' colour correction, which samples the scene and curves of N x 1. It gets the scene as 8 bits
//     hold it, cut off at white, as the original's does (picture_gl.c says why).
bool rsm_hdr_draw(RSMContext *ctx, GLsizei count) {
    rsm_hdr *h = ctx->hdr;
    if (!ctx->prog || !ctx->prog->linked || count <= 0 || rsm_hdr_held(ctx))
        return false;
    if (h->videos)
        rsm_hdr_video_drawn(ctx, rsm_hdr_units(ctx));
    if (count > 6 || ctx->blend)
        return false;
    const bool back = rsm_hdr_back(ctx);
    const RSMTexture *into = rsm_hdr_bound(ctx);
    if (back ? h->over : rsm_hdr_level < 2 || !into)
        return false;
    const int fw = ctx->w, fh = ctx->h;
    if (!back && (into->w != fw || into->h != fh))
        return false;
    int scene = -1;
    bool curve = false, own = false;
    for (unsigned m = rsm_hdr_units(ctx); m; m &= m - 1) {
        const int u = __builtin_ctz(m);
        const RSMTexture *t = rsm_get(&ctx->textures, ctx->tex2d[u]);
        if (!t || !t->img)
            continue;
        if (t->w == fw && t->h == fh && scene < 0)
            scene = u;
        curve |= t->h == 1 && t->w >= 64;
        own |= t == into;
    }
    if (scene < 0)
        return false;
    const GLint *v = ctx->viewport;
    if (back && (v[0] || v[1] || v[2] != fw || v[3] != fh))  // (a part of it: not the stage of the whole frame)
        return false;
    RSMTexture *of = rsm_get(&ctx->textures, ctx->tex2d[scene]);
    const bool correction = rsm_hdr_level > 1 && curve && of->hdr == RSM_HDR_FLOAT;
    if (!back && !correction)
        return false;
    if (correction && of != into && rsm_hdr_image(ctx, &h->cut, fw, fh, VK_FORMAT_R8G8B8A8_UNORM)) {
        rsm_hdr_into(ctx, h->cut, &h->copy, of->img, of->swz, &h->nearest);
        h->cut_unit = scene;
    }
    h->ends = back;
    h->lifted = back && h->top > 1.001f;
    h->alone = h->lifted && !ctx->scissor_test && !ctx->depth_test && !ctx->stencil_test && !own;
    if (!back)
        return true;
    if (!h->lifted) {
        if (h->video && rsm_hdr_level > 1) {  // (nor does a video's picture go above white in Real glow)
            if (ctx->fb_dirty)
                rsm_pass_targets(ctx);
            ctx->pass_cut = RSV_CUT_WHITE;
        }
        return true;
    }
    // (Auto HDR's ends at white, so 10 bits hold it, for half the memory's work; a copy needs the back buffer's own format)
    VkFormat fmt = h->alone && rsm_hdr_level < 2 ? VK_FORMAT_A2B10G10R10_UNORM_PACK32 : VK_FORMAT_R16G16B16A16_SFLOAT;
    if (!rsm_hdr_image(ctx, &h->stage, fw, fh, fmt)) {
        h->lifted = h->alone = false;
    } else if (h->alone) {
        rsm_target_only(ctx, h->stage);
        ctx->pass_cut = fmt == VK_FORMAT_R16G16B16A16_SFLOAT ? RSV_CUT_LIGHT : RSV_CUT_NONE;
    }
    return true;
}

RSMImage *rsm_hdr_instead(const RSMContext *ctx, int unit, rsm_sampler *s) {
    const rsm_hdr *h = ctx->hdr;
    if (unit < 0 || unit != h->cut_unit)
        return NULL;
    *s = h->linear;
    return h->cut;
}

void rsm_hdr_drawn(RSMContext *ctx) {
    rsm_hdr *h = ctx->hdr;
    h->cut_unit = -1;
    if (!h->ends)
        return;
    h->ends = false;
    h->over = true;
    if (!h->lifted) {
        ctx->pass_cut = rsm_hdr_cut(ctx);
        return;
    }
    const int w = ctx->w, wh = ctx->h;
    if (!h->alone) {
        RSMImage *back = ctx->pass_color;
        rsm_end_pass(ctx);
        rsm_copy c = {.kind = RSM_C_IMAGE, .src = back, .dst = h->stage, .aspect = VK_IMAGE_ASPECT_COLOR_BIT, .w = w,
                      .h = wh};
        rsm_add_copy(ctx, &c);
    }
    // The wide mean, in three draws, so that each takes in every pixel of the one before (hdr_gl.c)
    const int size[3][2] = {{(w + 7) / 8, (wh + 7) / 8}, {(w + 63) / 64, (wh + 63) / 64}, {(w * 6 + wh / 2) / wh, 6}};
    RSMImage *from = h->stage;
    for (int k = 0; k < 3; k++) {
        if (!rsm_hdr_image(ctx, &h->mean[k], size[k][0], size[k][1], VK_FORMAT_R16_SFLOAT))
            rsm_stop("the graphics card has no memory left for HDR");
        rsm_hdr_uniform(ctx, &h->means, h->means.first, 1, k == 0, 0);
        rsm_hdr_uniform(ctx, &h->means, h->means.step, 2, 0.25f / (float)size[k][0], 0.25f / (float)size[k][1]);
        rsm_hdr_into(ctx, h->mean[k], &h->means, from, RSM_SWZ_NONE, &h->linear);
        from = h->mean[k];
    }
    rsm_hdr_uniform(ctx, &h->lift, h->lift.top, 1, h->top, 0);
    rsm_hdr_uniform(ctx, &h->lift, h->lift.noise, 1, rsm_hdr_level < 2 ? 1.0f / 255 : 0, 0);
    rsm_hdr_uniform(ctx, &h->lift, h->lift.size, 2, (float)size[2][0], (float)size[2][1]);
    // Into the back buffer, whose pass goes on with what the game draws over it
    ctx->fb_dirty = true;
    if (!rsm_begin_pass(ctx))
        return;
    rsm_pass *p = &ctx->list.passes.v[ctx->list.passes.n - 1];
    p->covered = !(p->clear & GL_COLOR_BUFFER_BIT);
    if (p->covered && p->late)
        rsm_take_twins(ctx, p);
    const rsm_view *v[2] = {rsm_image_sampled(ctx, h->stage, RSM_SWZ_NONE), rsm_image_sampled(ctx, from, RSM_SWZ_NONE)};
    rsm_use_sampled(ctx, h->stage);
    rsm_use_sampled(ctx, from);
    rsm_hdr_over(ctx, &h->lift, v, (const rsm_sampler *[2]){&h->linear, &h->linear});
    if (!h->lifts++)
        rsm_log("HDR: the stage found (%dx%d) and lifted, up to %.2f times its light", w, wh, h->top);
}
