// Vulkan core of libRSOpenGL, in libRSVulkan.so (docs/linux/DESIGN.md "The Vulkan renderer"): shared types.
//
// The Metal core's counterpart (metal/mtl_internal.h), written after it: the same functions under the same names
// wherever the logic is the same, so that a diff shows where the two drifted, and three of its files compiled here as
// they are. Every rsmtl_<name> here is this library's own and hidden in it.
//
// What is different is the frame. A GL call records no Vulkan command: it adds to a list (vk_pass.c), and the list
// becomes commands when the frame is shown, flushed or read back. A graphics chip that draws in tiles wants to know as
// a pass begins what becomes of its picture after it, and only the whole list says that.
#pragma once
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gl_api.h"
#include "rs_gfx.h"
#include "rsmtl_gfx.h"
#include "vk_host.h"
#include "vk_mem.h"
#include "vk_spirv.h"

// (mtl_state.m, mtl_extras.m and mtl_texlog.m as C: Objective-C's words for who owns an object say nothing here)
#define __unsafe_unretained
#define __strong
#define __bridge

enum {
    RSM_MAX_ATTRIBS = 16,
    RSM_MAX_UNITS = 16,
    RSM_FRAMES_IN_FLIGHT = 2,
    RSM_SLOTS = RSM_FRAMES_IN_FLIGHT + 1,  // lists: one being recorded and those the GPU has
};

// --- Objects -------------------------------------------------------------------
// Counted by hand: a name table, a binding, an attachment and a program each hold what they name (GL keeps a deleted
// object alive while something still uses it).
enum { RSM_BUFFER = 1, RSM_TEXTURE, RSM_RENDERBUFFER, RSM_FRAMEBUFFER, RSM_VERTEX_ARRAY, RSM_SHADER, RSM_PROGRAM };
typedef struct {
    int refs, kind;
} rsm_obj;
void *rsm_new(size_t size, int kind);  // one reference, the caller's
void *rsm_retain(void *obj);
void rsm_release(void *obj);
#define rsm_assign(slot, obj)                                                                                          \
    rsm_assign_((void **)(slot), (obj))  // the slot holds obj from now on, and no more what it held
static inline void rsm_assign_(void **slot, void *obj) {
    void *old = *slot;
    if (old == obj)
        return;
    *slot = rsm_retain(obj);
    rsm_release(old);
}

// --- Name tables ----------------------------------------------------------------
// GLuint -> object. Names come from Gen*; binding an ungenerated name creates the object, as GL 2.1 allows.
typedef struct {
    void **objs;
    uint32_t cap;
    uint32_t next;  // lowest name that may be free
} rsm_names;
static inline void *rsm_get_(const rsm_names *t, GLuint n) { return n && n < t->cap ? t->objs[n] : NULL; }
#define rsm_get(t, n) rsm_get_((t), (n))
GLuint rsm_names_alloc(rsm_names *t);
#define RSM_NAMES_MAX (1u << 22)                        // names from here up are not kept (rsm_names_set)
void rsm_names_set(rsm_names *t, GLuint n, void *obj);  // NULL frees the name
void rsm_names_clear(rsm_names *t);

// --- Byte-keyed hash map: fixed-size keys -> 64-bit values (0: none) ---------------------
typedef struct {
    uint32_t key_size, cap, count;
    uint8_t *keys;
    uint64_t *hashes;  // 0 = empty
    uint64_t *vals;
} rsm_map;
void rsm_map_init(rsm_map *m, uint32_t key_size);
uint64_t rsm_map_get(rsm_map *m, const void *key);
void rsm_map_put(rsm_map *m, const void *key, uint64_t val);
void rsm_map_free(rsm_map *m);
uint64_t rsm_hash(const void *p, size_t n);

// --- Images -----------------------------------------------------------------------
// A VkImage with its memory, its views and where it stands: what a texture, a renderbuffer or the default framebuffer
// draws on. Always in the driver's own layout. Row 0 is GL's bottom row.
typedef struct {
    uint32_t key, uid;  // what the view shows (rsm_image_view); uid: no other view ever had it
    VkImageView view;
} rsm_view;
typedef struct RSMImage {
    VkImage img;
    void *mem;
    VkFormat fmt;
    VkImageAspectFlags aspect;
    int w, h, levels, slices;  // slices: 6 for a cube map
    int samples;
    bool drawn_only;           // not made to be sampled or copied (rsm_image_depth, and the twins)
    rsm_view *views;
    int n_views;
    rsm_view sampled;          // the one of them that was sampled last
    // As the commands recorded so far leave it: the lists' thread's alone (vk_record.c)
    struct {
        VkImageLayout layout;
        VkPipelineStageFlags2 stage;
        VkAccessFlags2 access;
        uint8_t has;       // RSM_CONTENT, RSM_STENCIL: something was drawn or written into it, and is still there
        uint8_t gone;      // the same: it was there and has been dropped, as nobody was to need it (vk_rules.c)
        bool read;         // sampled or copied from, some time
        bool keep;         // somebody did need what had been dropped: never again
        uint32_t over[2];  // the lists in a row, up to the last, whose first use of it (of its stencil) replaced all of it
        // How it is used next, while vk_rules.c goes through a list from its end
        uint64_t seen;
        uint8_t next[2];   // RSM_NEXT_*
        uint32_t by[2];    // RSM_NEXT_LOAD: the pass that does
    } now;
    // As the lists have it that the game's thread makes
    uint64_t filled;       // serial of the first list that puts something into it; 0: none so far
    uint64_t used;         // serial of the last list whose draws, passes or copies in order use it
    uint64_t up_serial;    // serial of the last list with an upload into it in front, that upload's batch, and where
    uint32_t up_batch, up_where;
    int up_x0, up_y0, up_x1, up_y1;
    uint32_t in_pass;      // the last pass that samples it (rsm_pass::id)
    struct RSMImage *twin; // with MSAA: the samples its passes draw (vk_pass.c)
    uint64_t twin_of;      // the frame, from 1, in which they were what was drawn into it last; 0: they aren't
    bool twin_kept;        // a frame went on with an earlier one's: they are kept from one to the next
    bool scene;            // it has been cleared whole, with its depth, some time: MSAA is for it
} RSMImage;
enum { RSM_CONTENT = 1, RSM_STENCIL = 2 };  // of an image: its colours or its depth; its stencil
enum { RSM_NEXT_NONE, RSM_NEXT_READ, RSM_NEXT_LOAD, RSM_NEXT_OVER };

// --- GL objects -----------------------------------------------------------------------
enum { RSM_RING_KEEP = 4, RSM_RANGES = 64 };
typedef struct RSMBuffer {
    rsm_obj o;
    uint8_t *data;       // the CPU's copy, always: the GPU's memory is never read back (it may not be cached for that)
    bool theirs;         // no copy: the caller's own memory (rs_gfx_buffer_memory), read here and never written
    size_t size, alloc;
    GLenum usage;
    bool mapped;
    GLenum map_access;
    bool bound;
    uint32_t gen;        // changes with every write
    uint32_t rewrites;   // writes after it had been drawn from
    bool drawn;          // drawn from since the last write
    uint64_t written;    // the frame of the last write
    // Its copy in the GPU's own memory, for a buffer that is written once
    VkBuffer gpu;
    void *gpu_mem;
    uint32_t gpu_gen;    // the gen the copy has (0: there is none)
    // Parts of it already in the ring, in this list
    struct {
        uint64_t serial;
        uint32_t gen;
        size_t lo, hi;
        VkBuffer buf;
        VkDeviceSize off;
    } ring[RSM_RING_KEEP];
    int ring_next;
    // Of an index buffer: the lowest and highest index of the parts drawn with
    struct rsm_range {
        uint32_t gen, off, count, type, lo, hi;
    } *ranges;
} RSMBuffer;

typedef struct {
    GLenum min_filter, mag_filter, wrap_s, wrap_t, wrap_r;
    GLenum compare_mode, compare_func;
    float max_aniso, min_lod, max_lod;
    float lod_bias;
    GLint base_level, max_level;
} rsm_texparams;

typedef struct {
    VkSampler smp;
    uint32_t uid;
} rsm_sampler;

typedef struct RSMTexture {
    rsm_obj o;
    GLenum target;     // 0 until first bound
    RSMImage *img;     // storage: uploads, render target, reads
    VkFormat fmt;
    GLenum internal;   // as given to glTexImage2D / glCompressedTexImage2D
    int w, h;          // level 0
    int levels;        // allocated
    uint32_t defined;  // levels with data or storage (bit per level)
    int swz;           // RSM_SWZ_*
    rsm_texparams p;
    rsm_sampler sampler;  // smp 0: rebuild from p
    unsigned sampler_gen;  // rsm_aniso_gen() when it was made
    bool bound;
    uint64_t log_id;        // the texture log's hash of level 0 (mtl_texlog.m); 0 without the log
    struct rsm_rule *rule;  // the render API's rule of level 0 (vk_render.c), or NULL
    uint8_t hdr;            // RSM_HDR_* (vk_hdr.c)
    bool video;             // the same: it holds a picture of a video's
} RSMTexture;

typedef struct RSMRenderbuffer {
    rsm_obj o;
    GLenum internal;
    int w, h;
    RSMImage *img;
    bool bound;
} RSMRenderbuffer;

enum { RSM_ATT_COLOR0, RSM_ATT_DEPTH, RSM_ATT_STENCIL, RSM_ATT_COUNT };
typedef struct {
    GLenum type;  // 0, GL_TEXTURE, GL_RENDERBUFFER
    GLuint name;
    GLint level;
    GLint face;  // cube face / slice
    void *obj;   // held: RSMTexture / RSMRenderbuffer
} rsm_attachment;

typedef struct RSMFramebuffer {
    rsm_obj o;
    rsm_attachment att[RSM_ATT_COUNT];
    bool bound;
} RSMFramebuffer;

typedef struct {
    bool enabled;
    GLint size;  // 1..4 or GL_BGRA
    GLenum type;
    bool normalized;
    GLsizei stride;   // as given (0 = packed)
    const void *ptr;  // offset into buffer, or client pointer when buffer == 0
    GLuint buffer;
    RSMBuffer *bo;    // held
    GLuint divisor;
} rsm_attrib;

typedef struct RSMVertexArray {
    rsm_obj o;
    rsm_attrib a[RSM_MAX_ATTRIBS];
    GLuint element_buffer;
    RSMBuffer *element_obj;  // held
    bool bound;
} RSMVertexArray;

typedef struct RSMShader {
    rsm_obj o;
    GLenum type;
    char *source;
    uint64_t text;  // unique for each text it was given
    bool compiled, deleted;
    GLuint name;
    int attached;  // programs it is attached to: a deleted shader keeps its name until 0
} RSMShader;

// A uniform as the program presents it: location range [loc, loc + array_size).
typedef struct {
    char *name;
    int type;  // GL_FLOAT, GL_FLOAT_VEC2, ... GL_SAMPLER_CUBE
    int array_size, loc;
    int vs_offset, fs_offset;  // in each stage's block, -1: not in it
    int stride;                // between an array's elements
} rsm_uniform;

// One stage's shader, shared by every program with the same source. What a program has to know of it is there as it is
// linked; the module itself comes from a helper thread (vk_cache.c).
enum { RSM_M_QUEUED, RSM_M_BUILDING, RSM_M_DONE, RSM_M_FAILED };
typedef struct rsm_module {
    struct RSMContext *ctx;
    uint32_t uid;
    bool fragment;
    rsv_spirv *refl;     // (without the SPIR-V)
    _Atomic int state;
    VkShaderModule mod;  // once it is done
    uint64_t src, key;   // the hashes of the GLSL it was made of first (rsm_source_hash), and of that as GLSL for Vulkan
                         // (rsm_module_key)
    // until then
    char *text;          // GLSL for Vulkan
    struct rsm_module *next;
} rsm_module;
typedef struct {
    int kept, damaged, made;  // from the disk; no good there; made by glslang (the damaged ones too)
    double ms;                // of the helpers
    int waits;                // draws that had to wait for one
    double waited_ms, waited_most;
    int links;                // on the game's thread
    double links_ms;
} rsm_shader_counts;

typedef struct {
    GLuint index;
    char *name;
} rsm_bound_attrib;

// What a vertex shader's position comes from (vk_cover.c): some of its constants, by their bytes in the block, and some of
// its inputs, by their place
enum { RSM_ORIGINS = 8, RSM_ANSWERS = 8 };
typedef struct {
    int at, bytes;
} rsm_const;
typedef struct {
    int n;  // -1: any of the constants
    uint16_t in;
    rsm_const at[RSM_ORIGINS];
} rsm_origin;

typedef struct RSMProgram {
    rsm_obj o;
    RSMShader *shaders[8];  // held
    int n_shaders;
    rsm_bound_attrib *bound_attribs;  // glBindAttribLocation calls, used at link
    int n_bound;
    bool linked, deleted;
    GLuint name;  // a deleted program keeps its name while current
    char *log;
    uint64_t uid;  // unique per link: "program changed"
    uint64_t text;  // RSMShader::text of the vertex shader it was linked from; 0: there were several
    // Of that text, as vk_cover.c has read it: where main()'s block begins (0: not looked for yet, -1: it can't tell), and
    // what the position comes from; and which draws with it write every pixel, as far as it was asked last
    int main;
    rsm_origin origin;
    struct rsm_covered {
        uint64_t key;
        bool known, yes;
    } covers[RSM_ANSWERS];
    unsigned cover_next;
    rsm_module *vs, *fs;
    // The vertex shader's inputs by the place they have in it: which generic attribute feeds each
    int n_attribs;
    uint8_t attrib_index[RSM_MAX_ATTRIBS];
    rsm_uniform *uniforms;
    int n_uniforms;
    int n_locations;
    int *loc_uniform;  // location -> index in uniforms
    int *int_values;   // location -> int value (sampler units)
    // The fragment shader's samplers by binding: the location whose value is the unit, and the kind
    int n_tex;
    int tex_loc[RSM_MAX_UNITS];
    bool tex_cube[RSM_MAX_UNITS];
    uint8_t *vs_block, *fs_block;
    int vs_size, fs_size;
    bool vs_dirty, fs_dirty;
    // Where the two blocks are in the ring, in the list of that serial
    uint64_t block_serial;
    struct rsm_chunk *block_chunk;
    uint32_t block_off[2];
} RSMProgram;

// --- Pipeline key --------------------------------------------------------------
typedef struct {
    uint32_t vs, fs;                   // rsm_module::uid
    uint16_t stride[RSM_MAX_ATTRIBS];  // by the vertex shader's places; 0 for a constant
    uint8_t fmt[RSM_MAX_ATTRIBS];      // rsm_vfmt (vk_pipe.c), 0 = unused by the program
    uint16_t instanced;                // bit per place
    uint8_t topology, n_tex;
    uint32_t color_fmt, depth_fmt;     // VkFormat
    uint8_t blend, color_mask, alpha_func;
    uint8_t src_rgb, dst_rgb, src_a, dst_a, eq_rgb, eq_a;
    uint8_t samples;                   // 1, or the pass' with MSAA
    uint8_t raster;                    // without extended dynamic state: the draw's rsm_dyn::raster, else 0
    uint8_t lines;                     // triangles as their edges
    uint8_t cut;                       // RSV_CUT_*
    uint64_t ds;                       // the same of rsm_dyn::ds
} rsm_pkey;

// --- The list of a frame (vk_pass.c) -------------------------------------------
// What a draw sets besides its pipeline. The order of the bits: vk_draw.c.
typedef struct {
    float viewport[6];  // x, y, w, h, near, far
    int scissor[4];     // x, y, w, h
    float blend_color[4];
    uint8_t stencil_ref[2];  // front, back
    uint8_t raster;          // culling and front face
    uint64_t ds;             // depth and stencil state
} rsm_dyn;

typedef struct {
    VkBuffer buf;
    VkDeviceSize off;
} rsm_bind;

enum { RSM_E_DRAW, RSM_E_CLEAR, RSM_E_CLEAR_QUAD };
typedef struct {
    uint8_t kind, n_binds, n_tex;
    bool indexed;
    union {
        struct {
            VkPipeline pipe;
            VkDescriptorSet blocks, textures;
            uint32_t block_off[2];
            float alpha_ref;
            uint32_t binds;  // first of n_binds in the list's
            VkBuffer index;
            VkDeviceSize index_off;
            VkIndexType index_type;
            uint32_t count, instances;
            int32_t vertex;  // added to every index, or the first of a draw without
            uint32_t dyn;    // the state, in the list's
        } d;
        struct {  // vkCmdClearAttachments, or with a colour mask a triangle over it all
            VkPipeline pipe;
            unsigned what;  // GL_*_BUFFER_BIT
            float color[4], depth;
            uint32_t stencil;
            uint64_t ds;    // of the triangle
            int rect[4];
        } c;
    };
} rsm_entry;

typedef struct {
    uint32_t id;
    RSMImage *color, *depth;  // depth: with or without stencil
    VkImageView color_view, depth_view;
    RSMImage *color_ms, *depth_ms;  // with MSAA what is drawn into, resolved into the two above as the pass ends
    VkImageView color_ms_view, depth_ms_view;
    bool color_whole, depth_whole;  // the pass is as large as the image (the level) it draws into
    bool keep_ms;                   // the samples are kept for the next frame
    bool late;                      // it has no samples, but only for the colours': a draw over all of it brings them
    bool missed;                    // the colours' were an earlier frame's, and gone
    int w, h;
    unsigned clear;  // GL_*_BUFFER_BIT: cleared as it begins, else loaded
    float clear_color[4], clear_depth;
    uint32_t clear_stencil;
    bool covered;                    // its first draw writes every pixel: what was there doesn't show (vk_draw.c)
    uint32_t first, count;           // its entries
    uint32_t sampled, n_sampled;     // the images its draws sample, in the list's
    // What becomes of its targets (vk_rules.c): of the colours, the depth, the stencil
    VkAttachmentLoadOp load[3];
    VkAttachmentStoreOp store[3];
    bool resolve[2];                 // with MSAA: into the colours; into the depth and stencil
    uint8_t drop;                    // bit K: what is there after it isn't needed; 3 + K: nor in the one resolved into
    bool gone;                       // there is nothing left to do in it
    bool joined;                     // it goes on in the pass before it
} rsm_pass;
enum { RSM_COLORS, RSM_DEPTHS, RSM_STENCILS };

enum { RSM_C_UPLOAD, RSM_C_BUFFER, RSM_C_IMAGE, RSM_C_READ, RSM_C_MIPS };
typedef struct {
    uint8_t kind;
    uint32_t batch;      // in front of the list: copies of one batch need no order among them
    VkBuffer buf;        // UPLOAD, BUFFER: from; READ: to
    VkDeviceSize off, size;
    VkBuffer to;         // BUFFER
    RSMImage *src, *dst;
    VkImageAspectFlags aspect;
    // MIPS: LEVEL levels of dst's slice, each from the one before, W x H the first; x: its format can't be filtered
    int level, slice, x, y, w, h;
} rsm_copy;

typedef struct {
    bool pass;
    uint32_t at;  // in the list's passes or copies
} rsm_step;

// clang-format off
#define RSM_ARRAY(T) struct { T *v; uint32_t n, cap; }
// clang-format on
typedef struct {
    RSM_ARRAY(rsm_copy) front;  // before everything else: uploads into what the list hadn't used yet
    uint32_t batch;
    RSM_ARRAY(rsm_step) steps;
    RSM_ARRAY(rsm_pass) passes;
    RSM_ARRAY(rsm_copy) copies;
    RSM_ARRAY(rsm_entry) entries;
    RSM_ARRAY(rsm_dyn) dyns;
    RSM_ARRAY(rsm_bind) binds;
    RSM_ARRAY(RSMImage *) sampled;
    bool begins, whole;  // a frame begins, and one ends with it: then no rest of a frame needs what it leaves behind
} rsm_list;
void rsm_grow_(void **v, uint32_t *cap, size_t size);
// A new last element of one of the list's arrays (valid until the next one of that array)
#define rsm_push(a)                                                                                                    \
    ((a)->n == (a)->cap ? rsm_grow_((void **)&(a)->v, &(a)->cap, sizeof *(a)->v) : (void)0, &(a)->v[(a)->n++])

// --- The ring (vk_ring.c) ----------------------------------------------------------
// Memory the CPU writes in order and the GPU reads once: vertices, indices, uniform blocks, uploads.
typedef struct rsm_chunk {
    VkBuffer buf;
    void *mem;
    uint8_t *map;
    size_t size, off;
    VkDescriptorSet blocks;  // the two uniform blocks in it, with moving offsets
} rsm_chunk;

// A list, and all that goes with it until the GPU is done with it
typedef struct {
    uint64_t serial;  // the list handed over with it last
    rsm_list list;    // that list
    VkCommandPool pool;
    VkCommandBuffer cb;
    rsm_chunk **chunks;
    int n_chunks, cap_chunks, cur;
} rsm_slot;

// --- Context -----------------------------------------------------------------
enum {
    RSM_DIRTY_PIPELINE = 1u << 0,  // program, blend, colour mask, alpha test
    RSM_DIRTY_DEPTH = 1u << 1,
    RSM_DIRTY_VIEWPORT = 1u << 2,
    RSM_DIRTY_SCISSOR = 1u << 3,
    RSM_DIRTY_RASTER = 1u << 4,  // cull, winding, fill mode
    RSM_DIRTY_STENCIL_REF = 1u << 5,
    RSM_DIRTY_BLEND_COLOR = 1u << 6,
    RSM_DIRTY_VERTEX = 1u << 7,  // the VAO, an attribute's layout or buffer, a buffer's storage
    RSM_DIRTY_ALPHA_REF = 1u << 10,
    RSM_DIRTY_ALL = 0xFFFFu,
    // what a draw's rsm_dyn is made of
    RSM_DIRTY_DYN = RSM_DIRTY_DEPTH | RSM_DIRTY_VIEWPORT | RSM_DIRTY_SCISSOR | RSM_DIRTY_RASTER |
        RSM_DIRTY_STENCIL_REF | RSM_DIRTY_BLEND_COLOR,
};

typedef struct {
    GLenum func;
    GLint ref;
    GLuint mask;
    GLenum fail, zfail, zpass;
    GLuint writemask;
} rsm_stencil_face;

typedef struct RSMContext {
    uint64_t serial;     // of the list being recorded
    uint64_t completed;  // highest serial known to be done
    uint64_t frame;      // presents so far
    VkSemaphore timeline;
    pthread_mutex_t lock;  // CGLLockContext

    // Default framebuffer.
    int w, h;
    RSMImage *def_color, *def_ds;

    rsm_names buffers, textures, renderbuffers, framebuffers, vaos, objects /*shaders+programs*/;
    RSMVertexArray *vao0;
    RSMVertexArray *vao;  // current (vao0 when 0 is bound)
    GLuint vao_name;

    // Bindings.
    GLuint array_buffer, pixel_pack_buffer, pixel_unpack_buffer;
    GLint unpack_client_storage;
    GLuint draw_fb, read_fb, renderbuffer;
    GLuint tex2d[RSM_MAX_UNITS], texcube[RSM_MAX_UNITS];
    int active_unit, client_unit;
    RSMProgram *prog;  // held
    GLuint prog_name;

    // Fixed state.
    bool blend, depth_test, stencil_test, scissor_test, cull, alpha_test, dither, poly_offset_fill;
    GLenum blend_src_rgb, blend_dst_rgb, blend_src_a, blend_dst_a, blend_eq_rgb, blend_eq_a;
    float blend_color[4];
    bool color_mask[4];
    bool depth_mask;
    GLenum depth_func;
    rsm_stencil_face stencil[2];  // front, back
    GLint viewport[4], scissor[4];
    float depth_range[2];
    GLenum cull_mode, front_face, polygon_mode[2];
    GLenum alpha_func;
    float alpha_ref;
    float clear_color[4];
    double clear_depth;
    GLint clear_stencil;
    float vattr[RSM_MAX_ATTRIBS][4];  // current generic attribute values
    GLint unpack_alignment, unpack_row_length, unpack_skip_rows, unpack_skip_pixels;
    GLint pack_alignment, pack_row_length, pack_skip_rows, pack_skip_pixels;
    GLenum error;

    // Render pass.
    bool fb_dirty;           // draw framebuffer changed: next draw opens a new pass
    unsigned pending_clear;  // GL_*_BUFFER_BIT to do as the pass begins
    float pending_color[4];
    double pending_depth;
    GLint pending_stencil;
    VkFormat pass_color_fmt, pass_depth_fmt;
    bool pass_has_stencil;
    int pass_w, pass_h;  // render target size of the open/next pass
    RSMImage *pass_color, *pass_depth;
    int pass_color_level, pass_color_slice;
    bool pass_msaa_shape;  // the targets are of the kind MSAA is for
    int pass_samples;      // of the open pass
    uint8_t pass_cut;      // RSV_CUT_*, of the draws into it
    bool in_pass;        // the list's last step is a pass that takes more draws
    uint32_t pass_ids;
    // A draw that samples its own target (vk_draw.c) samples a copy of it instead
    RSMImage *own_copy;
    RSMImage *own_for;   // the target own_copy holds, while the draw it was made for is drawn; else NULL
    bool reads_depth;    // depth buffers have been read: they are all made for that from now on (rsm_image_depth)

    // The list being recorded and what goes with it, and the thread that makes commands of the finished ones
    rsm_list list;
    rsm_slot slots[RSM_SLOTS];
    int slot;
    struct rsm_hand *hand;
    struct rsm_times *times;  // RS_METAL_PASS_TIMES (vk_time.c): that thread's
    bool times_asked;
    struct rsm_hdr *hdr;    // what HDR does in the frame (vk_hdr.c); NULL: nothing
    struct rsm_show *show;  // the window, and the passes over the finished picture (vk_present.h); NULL: neither
    struct rsm_retired *retired;
    int n_retired, cap_retired;

    // Draw state cache.
    unsigned dirty;
    VkPipeline cur_pipeline;
    rsm_pkey cur_pkey;
    bool cur_pkey_valid;
    uint64_t cur_prog_uid;
    uint32_t cur_dyn;
    bool dyn_valid;
    bool skip_raster;        // an empty scissor
    uint32_t set_key[2 * RSM_MAX_UNITS];  // the textures of the last draw
    int set_n;
    VkDescriptorSet cur_set;

    // Caches.
    rsm_map pipelines;  // rsm_pkey -> VkPipeline
    rsm_map samplers;   // uint64 -> index + 1 in smps
    RSM_ARRAY(rsm_sampler) smps;
    VkPipelineCache pcache;
    VkDescriptorSetLayout block_layout, tex_layout[RSM_MAX_UNITS + 1];
    VkPipelineLayout layout[RSM_MAX_UNITS + 1];  // by the number of textures
    RSM_ARRAY(VkDescriptorPool) pools;
    int pool_left;
    struct rsm_texset *sets[1024];                 // by the hash of their key
    RSM_ARRAY(VkDescriptorSet) free_sets[RSM_MAX_UNITS + 1];
    RSM_ARRAY(VkDescriptorSet) free_blocks;
    rsm_map modules;    // hash of a stage's converted source -> rsm_module *
    rsm_module *clear_vs, *clear_fs;
    RSMImage *dummy_tex, *dummy_cube;
    rsm_sampler dummy_smp;
    uint64_t next_uid;
    uint32_t next_view, next_module;
    // What was made, for the log (RS_METAL_CACHE_STATS=1)
    int n_pipelines, n_in_play;  // at a draw; those of them that weren't made ready before (vk_ready.c)
    double pipeline_ms, pipeline_most, in_play_ms;
    rsm_shader_counts shaders;
} RSMContext;

RSMContext *rsm_context_new(int w, int h);  // with no window; NULL: the log says why
int rsm_contexts(void);                    // how many there are
void rsm_context_told(void);               // the renderer's line in the log, once
// (keep whatever else is __thread in this library small: past some hundred bytes in all, glibc gives it another place, and
// each GL call takes a slower way to this)
extern __thread RSMContext *rsm_tls;
#define RSM_CTX(...)                  \
    RSMContext *ctx = rsm_tls;        \
    if (__builtin_expect(!ctx, 0))    \
        return __VA_ARGS__;

void rsm_error(RSMContext *ctx, GLenum e);
bool rsm_contexts_rest(double most);  // waits until no lists' thread is at work, or so many seconds: false then
// GL_INVALID_ENUM for a value the core doesn't handle; logged (first 32) with RS_GL_VERBOSE=1.
void rsm_bad_enum(RSMContext *ctx, const char *fn, GLenum v);
void rsm_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
double rsm_now_ms(void);
// The end of the run (vk_stop.c): WHY is the beginning of a sentence, "the graphics card was lost". Any thread
void rsm_stop(const char *why, ...) __attribute__((noreturn, format(printf, 1, 2)));
void rsm_no_room(const char *what, ...) __attribute__((format(printf, 1, 2)));  // the run goes on without

// The list as the game's thread makes it (vk_pass.c).
bool rsm_begin_pass(RSMContext *ctx);
void rsm_take_twins(RSMContext *ctx, rsm_pass *p);  // MSAA for the open pass, before its first draw
void rsm_end_pass(RSMContext *ctx);           // clears with no draw after them still happen
void rsm_pass_targets(RSMContext *ctx);       // the draw framebuffer's attachments into ctx->pass_*
void rsm_fb_changed(RSMContext *ctx);         // bound draw fb's attachments changed
void rsm_commit(RSMContext *ctx, bool wait);  // the list goes to the lists' thread; wait: until the GPU has drawn it
void rsm_use_sampled(RSMContext *ctx, RSMImage *im);
void rsm_target_only(RSMContext *ctx, RSMImage *im);  // the next pass draws into IM alone, all of it (vk_pass.c)
void rsm_blocks(RSMContext *ctx, RSMProgram *p);      // P's uniforms, in the ring (vk_draw.c)
int rsm_samples(bool shape);  // of a pass whose targets are of the kind MSAA is for, or aren't
void rsm_add_copy(RSMContext *ctx, const rsm_copy *c);     // in order, after everything so far
void rsm_upload(RSMContext *ctx, RSMImage *im, int level, int slice, int x, int y, int w, int h, VkBuffer buf,
                VkDeviceSize off, size_t size);            // in front of the list where it may be

// The lists' thread (vk_record.c), one a context: finished lists become commands there, in the order they were handed
// over, and go to the GPU. What else has to come in that order (a window's image, the present) is a job for it.
typedef void (*rsm_job)(RSMContext *ctx, void *arg);
bool rsm_hand_open(RSMContext *ctx);
void rsm_hand_close(RSMContext *ctx);                       // once it has done all it was given
void rsm_hand_list(RSMContext *ctx, rsm_slot *slot);
void rsm_hand_job(RSMContext *ctx, rsm_job fn, void *arg);  // done after every list handed over so far
// Until it has done all it was given, or so many seconds (false then); 0: however long it takes
bool rsm_hand_wait(RSMContext *ctx, double most);
void rsm_hand_submitted(RSMContext *ctx, uint64_t serial);  // until that list is with the GPU
uint64_t rsm_hand_last(RSMContext *ctx);                    // the last list that is
// For its jobs: from where the lists left an image to what comes next; and the queue
void rsm_image_to(VkCommandBuffer cb, RSMImage *im, VkImageLayout layout, VkPipelineStageFlags2 stage,
                  VkAccessFlags2 access);
void rsm_submit(const VkSubmitInfo2 *si);

// What a finished list's passes load, store and clear (vk_rules.c); and RS_VK_POISON, which paints what is dropped.
void rsm_rules(rsm_list *l);
bool rsm_covers(RSMContext *ctx, RSMProgram *p, GLenum mode, const uint32_t *index, int n);  // vk_cover.c
bool rsm_poison(void);
size_t rsm_target_bytes(const RSMImage *im, int w, int h, int k);  // one load or store of it, K one of RSM_COLORS...

// What the passes cost (vk_time.c): NULL ctx->times, and all of these do nothing
void rsm_times_list(RSMContext *ctx, int slot, VkCommandBuffer cb, const rsm_list *l);
void rsm_times_begin(RSMContext *ctx, VkCommandBuffer cb, const rsm_pass *p, const VkRenderingAttachmentInfo *c,
                     const VkRenderingAttachmentInfo *d, const VkRenderingAttachmentInfo *st);
void rsm_times_end(RSMContext *ctx, VkCommandBuffer cb);
void rsm_times_close(RSMContext *ctx);

// Memory of a frame, and what goes when the GPU is done with it (vk_ring.c).
enum { RSM_CHUNK = 4 << 20 };  // that much a list always has
void *rsm_transient(RSMContext *ctx, size_t size, size_t align, VkBuffer *buf, VkDeviceSize *off);
void *rsm_transient_if(RSMContext *ctx, size_t size, size_t align, VkBuffer *buf, VkDeviceSize *off);  // NULL: no memory
void *rsm_transient_block(RSMContext *ctx, size_t size, rsm_chunk **chunk, uint32_t *off);  // a uniform block's
uint32_t rsm_block_range(void);  // the largest uniform block
// Memory ran out: what can be had back is given back, once every list so far is done. Not within a draw
void rsm_room(RSMContext *ctx);
bool rsm_ring_open(RSMContext *ctx);
void rsm_ring_next(RSMContext *ctx);  // after a submit: the next slot, once the GPU is done with it
void rsm_ring_close(RSMContext *ctx);
void rsm_ring_flush(const rsm_slot *slot);  // what was written goes out to the GPU
bool rsm_done(RSMContext *ctx, uint64_t serial);
void rsm_wait(RSMContext *ctx, uint64_t serial);
enum { RSM_GONE_BUFFER, RSM_GONE_IMAGE, RSM_GONE_SET };
void rsm_retire(RSMContext *ctx, int kind, uint64_t handle, void *mem, int n);
void rsm_retired_sweep(RSMContext *ctx, bool all);

// HDR in the game's frame (vk_hdr.c), each of these but the first two only with ctx->hdr.
bool rsm_hdr_open(RSMContext *ctx);  // before the context's framebuffer; with rsm_hdr_level 0 nothing
void rsm_hdr_close(RSMContext *ctx);
extern int rsm_hdr_level;  // 0; 1: Auto HDR; 2: Real glow. Set before a context is made (vk_present.c)
void rsm_hdr_frame(RSMContext *ctx, float top);  // a frame of the game's begins, its stage lifted up to TOP times its light
uint8_t rsm_hdr_cut(const RSMContext *ctx);      // of the draws into ctx->pass_color
bool rsm_hdr_draw(RSMContext *ctx, GLsizei count);  // before a draw; true: rsm_hdr_drawn has to come after it
void rsm_hdr_drawn(RSMContext *ctx);
void rsm_hdr_target(RSMContext *ctx, RSMTexture *t);  // T is a framebuffer's colours
void rsm_hdr_given(RSMContext *ctx, RSMTexture *t, GLenum format, GLenum type, int w, int h, bool data);  // by glTexImage2D
void rsm_hdr_filled(RSMContext *ctx, RSMTexture *t);  // all of its level 0 by a glTexSubImage2D
void rsm_hdr_no_video(RSMContext *ctx, RSMTexture *t);
// What UNIT's texture is sampled as in this draw, in place of it; NULL: itself
RSMImage *rsm_hdr_instead(const RSMContext *ctx, int unit, rsm_sampler *s);
void rsmtl_gfx_back_texture(rs_gfx_context *c, unsigned tex, int w, int h);

// Buffers (vk_buffer.c).
RSMBuffer *rsm_buffer(RSMContext *ctx, GLuint name);
void rsm_buffer_free(RSMBuffer *b);
void rsm_vertex_array_free(RSMVertexArray *v);
const void *rsm_unpack_ptr(RSMContext *ctx, const void *p, size_t bytes);
void *rsm_pack_ptr(RSMContext *ctx, void *p, size_t bytes);
// [lo, hi) of b for the GPU: its place there, for lo. hi may lie past the end, and reads zeros there.
bool rsm_buffer_part(RSMContext *ctx, RSMBuffer *b, size_t lo, size_t hi, VkBuffer *buf, VkDeviceSize *off);
void rsm_buffer_range(RSMBuffer *b, const void *src, size_t off, uint32_t count, GLenum type, uint32_t *lo,
                      uint32_t *hi);

// Images (vk_image.c).
RSMImage *rsm_image_new(RSMContext *ctx, VkFormat fmt, int w, int h, int levels, bool cube);
RSMImage *rsm_image_twin(RSMContext *ctx, const RSMImage *of, int samples);  // only ever drawn into
RSMImage *rsm_image_depth(RSMContext *ctx, VkFormat fmt, int w, int h);      // the same, until it is read
RSMImage *rsm_image_spare(const RSMImage *of);                               // of the same kind, with a view; any thread
void rsm_image_release(RSMContext *ctx, RSMImage *im);  // goes when the GPU is done with it
void rsm_image_destroy(RSMImage *im);                   // now
const rsm_view *rsm_image_sampled_(RSMContext *ctx, RSMImage *im, int swz);
static inline const rsm_view *rsm_image_sampled(RSMContext *ctx, RSMImage *im, int swz) {
    return im->sampled.view && im->sampled.key == (uint32_t)swz ? &im->sampled : rsm_image_sampled_(ctx, im, swz);
}
const rsm_view *rsm_image_attached(RSMContext *ctx, RSMImage *im, int level, int slice);
// A region of an image as tightly packed rows (row 0 = GL bottom), malloc'd; waits for the GPU.
void *rsm_read_image(RSMContext *ctx, RSMImage *im, VkImageAspectFlags aspect, int level, int slice, int x, int y,
                     int w, int h, size_t *bpp);
void rsm_texture_free(RSMTexture *t);
void rsm_renderbuffer_free(RSMRenderbuffer *r);
void rsm_framebuffer_free(RSMFramebuffer *fb);
void rsm_detach(RSMContext *ctx, void *obj);  // a deleted texture or renderbuffer, from the bound framebuffers
bool rsm_attachment_image(const rsm_attachment *a, RSMImage **im, int *level, int *slice);
void rsm_texture_sampler(RSMContext *ctx, RSMTexture *t);
unsigned rsm_aniso_gen(void);
// Switches that change while the game runs (rs_gfx_set_switch; "": the default). Any thread
void rsm_set_aniso(const char *v);
void rsm_set_msaa(const char *v);

// Formats and pixels (vk_format.c).
typedef struct {
    VkFormat fmt;
    int swz;
    bool compressed, depth, stencil;
} rsm_texfmt;
bool rsm_is_dxt(GLenum internal);
bool rsm_choose_format(GLenum internal, GLenum format, rsm_texfmt *f);
size_t rsm_fmt_bytes(VkFormat f);  // of a texel, or of a BC block
bool rsm_fmt_compressed(VkFormat f);
bool rsm_fmt_depth_stencil(VkFormat f);
size_t rsm_pixel_size(GLenum format, GLenum type);  // of the caller's pixels; 0: no such combination
size_t rsm_image_bytes(GLenum format, GLenum type, int w, int h, int row_length, int alignment, int skip_rows,
                       int skip_pixels);
const void *rsm_unpack(RSMContext *ctx, const void *data, int w, int h, GLenum format, GLenum type, VkFormat fmt,
                       int swz, size_t *pitch, void **owned);
void rsm_pack_pixels(RSMContext *ctx, const void *src, VkFormat sfmt, int swz, int w, int h, GLenum format, GLenum type,
                     void *dst);
void rsm_bc_as_rgba(rsm_texfmt *f);
uint8_t *rsm_bc_expand(const uint8_t *src, VkFormat bc, int w, int h, size_t pitch);

// Shaders on their way to the GPU (vk_cache.c)
rsm_module *rsm_module_new(RSMContext *ctx, uint64_t src, uint64_t key, char *text, bool fragment, rsv_spirv *refl);
rsm_module *rsm_module_own(RSMContext *ctx, const char *text, bool fragment);  // one of the core's, in GLSL for Vulkan
int rsm_module_state(const rsm_module *m);
bool rsm_module_wait(rsm_module *m);  // false: it can't be made (the log has why)
void rsm_module_free(rsm_module *m);
uint64_t rsm_module_key(const char *text, bool fragment);
uint64_t rsm_source_hash(const char *src);  // of a shader as the game's side gives it
// The SPIR-V of KEY into R: from the disk (KEPT 1), or made of TEXT and put there (0: it wasn't there; -1: it was no good).
// TEXT NULL: from the disk or not at all
bool rsm_spirv(uint64_t key, const char *text, bool fragment, rsv_spirv *r, int *kept, char **err);
const char *rsm_cache_dir(void);  // "" when nothing is kept
const char *rsm_spirv_dir(void);
bool rsm_write_all(int fd, const void *p, size_t n);
void rsm_helpers_wake(int n);  // there is something to do for so many
bool rsm_stats(void);          // RS_METAL_CACHE_STATS=1

// Pipelines made before they are drawn with (vk_ready.c), for the first context there is
void rsm_ready_open(RSMContext *ctx);
void rsm_ready_close(RSMContext *ctx);
// A draw wants one the context hasn't made yet: was it made ready? It is noted for the next start if it wasn't known
bool rsm_ready_ask(RSMContext *ctx, const rsm_module *vs, const rsm_module *fs, const rsm_pkey *k);
bool rsm_ready_step(int *more);  // a helper's: one piece of the work; false: there is none. MORE: so many helpers would find some
bool rsm_ready_save(void);       // the same: what is new goes to the disk; false: nothing is

bool rsm_start_thread(pthread_t *t, void *(*fn)(void *), void *arg, bool detached);
void rsm_end_after_me(void);  // a thread of ours has worked: it has to be at rest before exit() takes the libraries down

// Programs (vk_program.c) and pipelines (vk_pipe.c).
void rsm_shader_free(RSMShader *s);
void rsm_program_free(RSMProgram *p);
bool rsm_pipes_open(RSMContext *ctx);
void rsm_pipes_close(RSMContext *ctx);
VkPipeline rsm_pipeline(RSMContext *ctx, RSMProgram *p, const rsm_pkey *k);
VkPipeline rsm_make(RSMContext *ctx, const rsm_pkey *k, VkShaderModule vs, VkShaderModule fs);  // any thread
enum { RSM_VF_LAST = 41 };  // the last of the vertex formats (vk_pipe.c)
VkPipeline rsm_clear_pipeline(RSMContext *ctx, unsigned mask, uint64_t ds);
VkDescriptorSet rsm_new_set(RSMContext *ctx, VkDescriptorSetLayout l);
VkDescriptorSet rsm_texture_set(RSMContext *ctx, const uint32_t *key, const VkDescriptorImageInfo *info, int n);
void rsm_views_gone(RSMContext *ctx, const RSMImage *im);  // the sets with its views go with them
// The vertex format of an attribute: 0 for one the core has none for. pad: what an absent 4th byte of a copy is
uint8_t rsm_vfmt(GLint size, GLenum type, bool normalized, size_t *bytes, size_t *packed, uint32_t *pad);
VkStencilOpState rsm_stencil_state(uint64_t ds, int face);

// The texture log (mtl_texlog.m), a diagnostic: off unless a switch is set
#define RSM_TEXLOG_UNITS 4
extern bool rsm_texlog_on;
// The render API's rules (vk_render.c). An upload of the whole of level 0 of a texture calls RSM_TEX_UPLOADED
extern _Atomic int rsm_render_rules;  // how many there are
void rsm_tex_uploaded(RSMTexture *t, GLenum internal, GLenum format, GLenum type, int w, int h, const void *data,
                      size_t bytes);
#define RSM_TEX_UPLOADED(t, internal, format, type, w, h, data, bytes)              \
    do {                                                                           \
        if (rsm_texlog_on || atomic_load_explicit(&rsm_render_rules, memory_order_relaxed)) \
            rsm_tex_uploaded(t, internal, format, type, w, h, data, bytes);        \
    } while (0)
// What a draw samples in place of a texture with a rule (NULL: the texture); HIDE is set when it isn't to be drawn
RSMImage *rsm_rule_image(RSMContext *ctx, struct rsm_rule *r, bool *hide);
void rsm_render_close(RSMContext *ctx);
void rsm_texlog_upload(RSMTexture *t, GLenum internal, GLenum format, GLenum type, int w, int h, const void *data,
                       size_t bytes);
void rsm_texlog_update(RSMTexture *t);
void rsm_texlog_draw(uint64_t prog, GLenum mode, int count, int stride, int instances, const uint64_t *ids);
void rsm_texlog_frame(void);

enum { RSM_SWZ_NONE, RSM_SWZ_RGB1, RSM_SWZ_LUM, RSM_SWZ_ALPHA, RSM_SWZ_LUM_ALPHA, RSM_SWZ_INTENSITY, RSM_SWZ_RED,
       RSM_SWZ_RG };
