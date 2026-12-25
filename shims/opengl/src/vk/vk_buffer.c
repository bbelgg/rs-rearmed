// Vulkan core: buffers and vertex arrays (the first part of metal/mtl_objects.m's counterpart).
//
// Every buffer is ordinary memory, the CPU's. A graphics card's own memory is slow or forbidden to read back, and the
// Pi has no kind of memory that is quick both ways, so nothing here reads what the GPU uses. A draw gets its data one
// of two ways (rsm_buffer_part):
//   - a buffer that is written once and drawn from has a copy in the GPU's own memory
//   - of one that changes, the part the draw reads goes into the frame's ring (vk_ring.c), once a list however many
//     draws read it
//
// A caller that keeps a buffer's contents itself says where (rs_gfx_buffer_memory: Learn & Play's Direct3D layer, which has
// all of them for the game to write into). Then there is no copy here: a draw takes what it reads from there.
#include "vk_internal.h"

#include <stdlib.h>
#include <string.h>

// (frames without a write after which a buffer that used to change counts as one that is written once)
enum { RSM_SETTLED = 8 };

RSMBuffer *rsm_buffer(RSMContext *ctx, GLuint name) {
    RSMBuffer *b = rsm_get(&ctx->buffers, name);
    if (!b && name) {
        b = rsm_new(sizeof *b, RSM_BUFFER);
        rsm_names_set(&ctx->buffers, name, b);
        rsm_release(b);  // (the table's now)
        b = rsm_get(&ctx->buffers, name);
    }
    return b;
}

void rsm_buffer_free(RSMBuffer *b) {
    if (b->gpu)
        rsm_retire(rsm_tls, RSM_GONE_BUFFER, (uint64_t)b->gpu, b->gpu_mem, 0);
    if (!b->theirs && b->data) {
        rsv_mem_count(RSV_M_COPIES, -(ptrdiff_t)b->alloc);
        free(b->data);
    }
    free(b->ranges);
}

// New storage of SIZE bytes, zeros. false: there is none, and the buffer keeps what it has.
static bool rsm_buffer_store(RSMBuffer *b, size_t size) {
    size_t alloc = size ? (size + 15) & ~(size_t)15 : 16;
    if (!b->data || b->theirs || b->alloc != alloc) {
        uint8_t *n = calloc(1, alloc);
        if (!n)
            return false;
        if (!b->theirs && b->data) {
            rsv_mem_count(RSV_M_COPIES, -(ptrdiff_t)b->alloc);
            free(b->data);
        }
        rsv_mem_count(RSV_M_COPIES, (ptrdiff_t)alloc);
        b->data = n;
        b->alloc = alloc;
        b->theirs = false;
    }
    b->size = size;
    return true;
}

// The buffer has its contents to itself again: something is about to write into it here.
static bool rsm_buffer_own(RSMBuffer *b) {
    const uint8_t *was = b->data;
    if (!b->theirs)
        return true;
    if (!rsm_buffer_store(b, b->size))
        return false;
    memcpy(b->data, was, b->size);
    return true;
}

static bool rsm_pbo_range_ok(RSMContext *ctx, RSMBuffer *b, size_t off, size_t bytes) {
    if (!b || !b->data || b->mapped || off > b->size || bytes > b->size - off) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return false;
    }
    return true;
}

static void rsm_buffer_modified(RSMContext *ctx, RSMBuffer *b) {
    b->gen++;
    b->rewrites += b->drawn;
    b->drawn = false;
    b->written = ctx->frame;
}

const void *rsm_unpack_ptr(RSMContext *ctx, const void *p, size_t bytes) {
    if (!ctx->pixel_unpack_buffer)
        return p;
    RSMBuffer *b = rsm_get(&ctx->buffers, ctx->pixel_unpack_buffer);
    return rsm_pbo_range_ok(ctx, b, (size_t)p, bytes) ? b->data + (size_t)p : NULL;
}

void *rsm_pack_ptr(RSMContext *ctx, void *p, size_t bytes) {
    if (!ctx->pixel_pack_buffer)
        return p;
    RSMBuffer *b = rsm_get(&ctx->buffers, ctx->pixel_pack_buffer);
    if (!rsm_pbo_range_ok(ctx, b, (size_t)p, bytes) || !rsm_buffer_own(b))
        return NULL;
    rsm_buffer_modified(ctx, b);
    return b->data + (size_t)p;
}

// --- What a draw reads ------------------------------------------------------------------
// The buffer's copy in the GPU's memory, made if it is one that has settled. false: it still changes.
static bool rsm_buffer_settle(RSMContext *ctx, RSMBuffer *b) {
    if (b->gpu && b->gpu_gen == b->gen)
        return true;
    if (b->rewrites && ctx->frame - b->written < RSM_SETTLED)
        return false;
    void *mem, *map;
    VkBuffer n = rsv_buffer_new(b->alloc, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                                              VK_BUFFER_USAGE_TRANSFER_DST_BIT, RSV_GPU, &mem, &map);
    if (!n) {  // (no memory: like one that changes, for the next frames)
        b->rewrites++;
        b->written = ctx->frame;
        return false;
    }
    rsm_copy c = {.kind = RSM_C_BUFFER, .batch = ctx->list.batch, .to = n, .size = b->alloc};
    // (graphics in the processor, and cards that let the CPU at all of theirs: written where it stays)
    uint8_t *d = map ? map : rsm_transient(ctx, b->alloc, 16, &c.buf, &c.off);
    memcpy(d, b->data, b->size);
    memset(d + b->size, 0, b->alloc - b->size);
    if (map)
        rsv_buffer_written(mem, 0, b->alloc);
    else
        *rsm_push(&ctx->list.front) = c;
    if (b->gpu)
        rsm_retire(ctx, RSM_GONE_BUFFER, (uint64_t)b->gpu, b->gpu_mem, 0);
    b->gpu = n;
    b->gpu_mem = mem;
    b->gpu_gen = b->gen;
    return true;
}

bool rsm_buffer_part(RSMContext *ctx, RSMBuffer *b, size_t lo, size_t hi, VkBuffer *buf, VkDeviceSize *off) {
    b->drawn = true;
    if (hi <= b->size && rsm_buffer_settle(ctx, b)) {
        *buf = b->gpu;
        *off = lo;
        return true;
    }
    for (int i = 0; i < RSM_RING_KEEP; i++)
        if (b->ring[i].serial == ctx->serial && b->ring[i].gen == b->gen && b->ring[i].lo <= lo &&
            hi <= b->ring[i].hi) {
            *buf = b->ring[i].buf;
            *off = b->ring[i].off + (lo - b->ring[i].lo);
            return true;
        }
    size_t from = lo & ~(size_t)15;  // (an attribute keeps the alignment it has in the buffer)
    uint8_t *d = rsm_transient(ctx, hi - from, 16, buf, off);
    size_t have = b->size > from ? b->size - from : 0, want = hi - from;
    memcpy(d, b->data + from, have < want ? have : want);
    if (have < want)
        memset(d + have, 0, want - have);
    int k = b->ring_next++ % RSM_RING_KEEP;
    b->ring[k].serial = ctx->serial;
    b->ring[k].gen = b->gen;
    b->ring[k].lo = from;
    b->ring[k].hi = hi;
    b->ring[k].buf = *buf;
    b->ring[k].off = *off;
    *off += lo - from;
    return true;
}

#if defined __GNUC__ && !defined __clang__
__attribute__((optimize("O3")))  // (gcc looks at several at a time from there on, clang always)
#endif
static void rsm_index_range(const void *src, GLenum type, uint32_t count, uint32_t *lo, uint32_t *hi) {
    uint32_t mn = UINT32_MAX, mx = 0;
#define SCAN(T)                               \
    for (uint32_t i = 0; i < count; i++) {    \
        uint32_t v = ((const T *)src)[i];     \
        mn = v < mn ? v : mn;                 \
        mx = v > mx ? v : mx;                 \
    }
    if (type == GL_UNSIGNED_SHORT) {
        SCAN(uint16_t)
    } else if (type == GL_UNSIGNED_BYTE) {
        SCAN(uint8_t)
    } else {
        SCAN(uint32_t)
    }
#undef SCAN
    *lo = mn;
    *hi = mx;
}

// Of COUNT indices at SRC. b: the buffer they are in at OFF, which remembers it; NULL: the caller's memory.
void rsm_buffer_range(RSMBuffer *b, const void *src, size_t off, uint32_t count, GLenum type, uint32_t *lo,
                      uint32_t *hi) {
    if (!b) {
        rsm_index_range(src, type, count, lo, hi);
        return;
    }
    if (!b->ranges && !(b->ranges = calloc(RSM_RANGES, sizeof *b->ranges)))
        abort();
    struct rsm_range *r = &b->ranges[((off >> 1) ^ (off >> 7) ^ count) & (RSM_RANGES - 1)];
    if (r->gen != b->gen || r->off != off || r->count != count || r->type != type) {
        rsm_index_range(src, type, count, &r->lo, &r->hi);
        r->gen = b->gen;
        r->off = (uint32_t)off;
        r->count = count;
        r->type = type;
    }
    *lo = r->lo;
    *hi = r->hi;
}

// --- The calls ---------------------------------------------------------------------------
void rsmtl_glGenBuffers(GLsizei n, GLuint *buffers) {
    RSM_CTX()
    if (n < 0) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    for (GLsizei i = 0; i < n; i++) {
        buffers[i] = rsm_names_alloc(&ctx->buffers);
        rsm_buffer(ctx, buffers[i]);
    }
}

void rsmtl_glDeleteBuffers(GLsizei n, const GLuint *buffers) {
    RSM_CTX()
    for (GLsizei i = 0; i < n; i++) {
        GLuint b = buffers[i];
        RSMBuffer *o = rsm_get(&ctx->buffers, b);
        if (!b || !o)
            continue;
        if (o->theirs) {  // the caller's memory may go now, whoever still holds the buffer
            o->data = NULL;
            o->size = 0;
            o->theirs = false;
            rsm_buffer_modified(ctx, o);
        }
        if (ctx->array_buffer == b)
            ctx->array_buffer = 0;
        if (ctx->pixel_pack_buffer == b)
            ctx->pixel_pack_buffer = 0;
        if (ctx->pixel_unpack_buffer == b)
            ctx->pixel_unpack_buffer = 0;
        if (ctx->vao->element_buffer == b) {
            ctx->vao->element_buffer = 0;
            rsm_assign(&ctx->vao->element_obj, NULL);
        }
        for (int a = 0; a < RSM_MAX_ATTRIBS; a++)
            if (ctx->vao->a[a].buffer == b) {
                ctx->vao->a[a].buffer = 0;
                rsm_assign(&ctx->vao->a[a].bo, NULL);
            }
        rsm_names_set(&ctx->buffers, b, NULL);
    }
    ctx->dirty |= RSM_DIRTY_VERTEX;
}

GLboolean rsmtl_glIsBuffer(GLuint name) {
    RSM_CTX(GL_FALSE)
    RSMBuffer *b = rsm_get(&ctx->buffers, name);
    return b && b->bound;
}

static GLuint *rsm_buffer_binding(RSMContext *ctx, GLenum target) {
    switch (target) {
    case GL_ARRAY_BUFFER: return &ctx->array_buffer;
    case GL_ELEMENT_ARRAY_BUFFER: return &ctx->vao->element_buffer;
    case GL_PIXEL_PACK_BUFFER: return &ctx->pixel_pack_buffer;
    case GL_PIXEL_UNPACK_BUFFER: return &ctx->pixel_unpack_buffer;
    }
    rsm_error(ctx, GL_INVALID_ENUM);
    return NULL;
}

void rsmtl_glBindBuffer(GLenum target, GLuint buffer) {
    RSM_CTX()
    GLuint *slot = rsm_buffer_binding(ctx, target);
    if (!slot)
        return;
    if (buffer == *slot && target != GL_ELEMENT_ARRAY_BUFFER)  // (a deleted buffer leaves the bindings of the context)
        return;
    RSMBuffer *b = NULL;
    if (buffer) {
        b = rsm_get(&ctx->buffers, buffer);
        if (!b && !(b = rsm_buffer(ctx, buffer)))
            return;
        b->bound = true;
    }
    *slot = buffer;
    if (target == GL_ELEMENT_ARRAY_BUFFER)
        rsm_assign(&ctx->vao->element_obj, b);
}

static RSMBuffer *rsm_bound_buffer(RSMContext *ctx, GLenum target) {
    GLuint *slot = rsm_buffer_binding(ctx, target);
    if (!slot)
        return NULL;
    // The VAO's element buffer is the object it bound (its name may have been deleted and reused since).
    RSMBuffer *b = target == GL_ELEMENT_ARRAY_BUFFER ? ctx->vao->element_obj : rsm_get(&ctx->buffers, *slot);
    if (!b)
        rsm_error(ctx, GL_INVALID_OPERATION);
    return b;
}

void rsmtl_glBufferData(GLenum target, GLsizeiptr size, const GLvoid *data, GLenum usage) {
    RSM_CTX()
    if (size < 0) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    RSMBuffer *b = rsm_bound_buffer(ctx, target);
    if (!b)
        return;
    if (!b->data)
        ctx->dirty |= RSM_DIRTY_VERTEX;  // (an attribute from it was a constant)
    // (the caller's own memory stays the buffer's, when nothing is said that isn't so)
    if (!(b->theirs && !data && (size_t)size == b->size) && !rsm_buffer_store(b, (size_t)size)) {
        rsm_error(ctx, GL_OUT_OF_MEMORY);  // the buffer keeps its old storage
        return;
    }
    b->usage = usage;
    b->mapped = false;
    if (data && size)
        memcpy(b->data, data, (size_t)size);
    rsm_buffer_modified(ctx, b);
}

void rsmtl_glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const GLvoid *data) {
    RSM_CTX()
    RSMBuffer *b = rsm_bound_buffer(ctx, target);
    if (!b)
        return;
    if (offset < 0 || size < 0 || (size_t)(offset + size) > b->size) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    if (b->mapped) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    if (!size || !data)
        return;
    if (!b->theirs || data != b->data + offset) {
        if (!rsm_buffer_own(b)) {
            rsm_error(ctx, GL_OUT_OF_MEMORY);
            return;
        }
        memcpy(b->data + offset, data, (size_t)size);
    }
    rsm_buffer_modified(ctx, b);
}

int rsmtl_gfx_buffer_memory(unsigned buffer, const void *mem, size_t size) {
    RSM_CTX(0)
    RSMBuffer *b = rsm_get(&ctx->buffers, buffer);
    if (!b || !mem || !size || b->mapped || size != b->size)
        return 0;
    if (!b->theirs && b->data) {
        rsv_mem_count(RSV_M_COPIES, -(ptrdiff_t)b->alloc);
        free(b->data);
    }
    b->data = (uint8_t *)mem;  // (never written through: theirs)
    b->theirs = true;
    rsm_buffer_modified(ctx, b);
    return 1;
}

GLvoid *rsmtl_glMapBuffer(GLenum target, GLenum access) {
    RSM_CTX(NULL)
    RSMBuffer *b = rsm_bound_buffer(ctx, target);
    if (!b)
        return NULL;
    if (access != GL_READ_ONLY && access != GL_WRITE_ONLY && access != GL_READ_WRITE) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return NULL;
    }
    if (b->mapped || !b->data || !rsm_buffer_own(b)) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return NULL;
    }
    b->mapped = true;
    b->map_access = access;
    return b->data;
}

GLboolean rsmtl_glUnmapBuffer(GLenum target) {
    RSM_CTX(GL_FALSE)
    RSMBuffer *b = rsm_bound_buffer(ctx, target);
    if (!b)
        return GL_FALSE;
    if (!b->mapped) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return GL_FALSE;
    }
    b->mapped = false;
    if (b->map_access != GL_READ_ONLY)
        rsm_buffer_modified(ctx, b);
    return GL_TRUE;
}

void rsmtl_glGetBufferParameteriv(GLenum target, GLenum pname, GLint *params) {
    RSM_CTX()
    RSMBuffer *b = rsm_bound_buffer(ctx, target);
    if (!b)
        return;
    switch (pname) {
    case GL_BUFFER_SIZE: *params = (GLint)b->size; break;
    case GL_BUFFER_USAGE: *params = (GLint)b->usage; break;
    case GL_BUFFER_MAPPED: *params = b->mapped; break;
    case GL_BUFFER_ACCESS: *params = (GLint)(b->mapped ? b->map_access : GL_READ_WRITE); break;
    default: rsm_error(ctx, GL_INVALID_ENUM);
    }
}

// --- Vertex arrays -------------------------------------------------------------------
void rsmtl_glGenVertexArrays(GLsizei n, GLuint *arrays) {
    RSM_CTX()
    for (GLsizei i = 0; i < n; i++) {
        arrays[i] = rsm_names_alloc(&ctx->vaos);
        void *v = rsm_new(sizeof(RSMVertexArray), RSM_VERTEX_ARRAY);
        rsm_names_set(&ctx->vaos, arrays[i], v);
        rsm_release(v);
    }
}

void rsm_vertex_array_free(RSMVertexArray *v) {
    rsm_release(v->element_obj);
    for (int i = 0; i < RSM_MAX_ATTRIBS; i++)
        rsm_release(v->a[i].bo);
}

void rsmtl_glDeleteVertexArrays(GLsizei n, const GLuint *arrays) {
    RSM_CTX()
    for (GLsizei i = 0; i < n; i++) {
        if (!arrays[i] || !rsm_get(&ctx->vaos, arrays[i]))
            continue;
        if (ctx->vao_name == arrays[i]) {
            ctx->vao_name = 0;
            ctx->vao = ctx->vao0;
            ctx->dirty |= RSM_DIRTY_VERTEX;
        }
        rsm_names_set(&ctx->vaos, arrays[i], NULL);
    }
}

void rsmtl_glBindVertexArray(GLuint array) {
    RSM_CTX()
    RSMVertexArray *v = ctx->vao0;
    if (array) {
        v = rsm_get(&ctx->vaos, array);
        if (!v) {
            rsm_error(ctx, GL_INVALID_OPERATION);
            return;
        }
        v->bound = true;
    }
    if (v != ctx->vao) {
        ctx->vao = v;
        ctx->vao_name = array;
        ctx->dirty |= RSM_DIRTY_VERTEX;
    }
}

GLboolean rsmtl_glIsVertexArray(GLuint array) {
    RSM_CTX(GL_FALSE)
    RSMVertexArray *v = rsm_get(&ctx->vaos, array);
    return v && v->bound;
}

static void rsm_attrib_pointer(RSMContext *ctx, GLuint index, GLint size, GLenum type,
                               bool normalized, GLsizei stride, const GLvoid *ptr) {
    if (index >= RSM_MAX_ATTRIBS || stride < 0 || ((size < 1 || size > 4) && size != GL_BGRA)) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    RSMVertexArray *v = ctx->vao;
    rsm_attrib *a = &v->a[index];
    RSMBuffer *b = rsm_get(&ctx->buffers, ctx->array_buffer);
    normalized |= size == GL_BGRA;
    // (what a pipeline is made for, rsm_input_of: not where the data lies, which changes with every draw)
    if (a->size != size || a->type != type || a->normalized != normalized || a->stride != stride ||
        ((uintptr_t)a->ptr & 3) != ((uintptr_t)ptr & 3) || !a->bo != !b || (b && !b->data) || (a->bo && !a->bo->data) ||
        !b)
        ctx->dirty |= RSM_DIRTY_VERTEX;
    a->size = size;
    a->type = type;
    a->normalized = normalized;
    a->stride = stride;
    a->ptr = ptr;
    a->buffer = ctx->array_buffer;
    rsm_assign(&a->bo, b);
}

void rsmtl_glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized,
                                 GLsizei stride, const GLvoid *pointer) {
    RSM_CTX()
    rsm_attrib_pointer(ctx, index, size, type, normalized != 0, stride, pointer);
}

static void rsm_attrib_enable(RSMContext *ctx, GLuint index, bool on) {
    if (index >= RSM_MAX_ATTRIBS) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    RSMVertexArray *v = ctx->vao;
    if (v->a[index].enabled != on) {
        v->a[index].enabled = on;
        ctx->dirty |= RSM_DIRTY_VERTEX;
    }
}

void rsmtl_glEnableVertexAttribArray(GLuint index) {
    RSM_CTX()
    rsm_attrib_enable(ctx, index, true);
}

void rsmtl_glDisableVertexAttribArray(GLuint index) {
    RSM_CTX()
    rsm_attrib_enable(ctx, index, false);
}

void rsmtl_glVertexAttribDivisorARB(GLuint index, GLuint divisor) {
    RSM_CTX()
    if (index >= RSM_MAX_ATTRIBS) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    if (ctx->vao->a[index].divisor != divisor) {
        ctx->vao->a[index].divisor = divisor;
        ctx->dirty |= RSM_DIRTY_VERTEX;
    }
}

void rsmtl_glVertexAttribDivisor(GLuint index, GLuint divisor) { rsmtl_glVertexAttribDivisorARB(index, divisor); }

void rsmtl_glVertexAttrib4f(GLuint index, GLfloat x, GLfloat y, GLfloat z, GLfloat w) {
    RSM_CTX()
    if (index >= RSM_MAX_ATTRIBS) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    float v[4] = {x, y, z, w};
    memcpy(ctx->vattr[index], v, sizeof v);
}

void rsmtl_glVertexAttrib4fv(GLuint index, const GLfloat *v) { rsmtl_glVertexAttrib4f(index, v[0], v[1], v[2], v[3]); }
void rsmtl_glVertexAttrib1f(GLuint index, GLfloat x) { rsmtl_glVertexAttrib4f(index, x, 0, 0, 1); }
void rsmtl_glVertexAttrib2f(GLuint index, GLfloat x, GLfloat y) { rsmtl_glVertexAttrib4f(index, x, y, 0, 1); }
void rsmtl_glVertexAttrib3f(GLuint index, GLfloat x, GLfloat y, GLfloat z) {
    rsmtl_glVertexAttrib4f(index, x, y, z, 1);
}

// Conventional arrays, with NVIDIA's aliasing onto generic attributes
// (docs/mac/METAL.md "Built-in attributes"): what the Cg shim uses.
void rsmtl_glVertexPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *pointer) {
    RSM_CTX()
    rsm_attrib_pointer(ctx, 0, size, type, false, stride, pointer);
}

void rsmtl_glNormalPointer(GLenum type, GLsizei stride, const GLvoid *pointer) {
    RSM_CTX()
    rsm_attrib_pointer(ctx, 2, 3, type, type != GL_FLOAT && type != GL_DOUBLE, stride, pointer);
}

void rsmtl_glColorPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *pointer) {
    RSM_CTX()
    rsm_attrib_pointer(ctx, 3, size, type, type != GL_FLOAT && type != GL_DOUBLE, stride, pointer);
}

void rsmtl_glSecondaryColorPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *pointer) {
    RSM_CTX()
    rsm_attrib_pointer(ctx, 4, size, type, type != GL_FLOAT && type != GL_DOUBLE, stride, pointer);
}

void rsmtl_glFogCoordPointer(GLenum type, GLsizei stride, const GLvoid *pointer) {
    RSM_CTX()
    rsm_attrib_pointer(ctx, 5, 1, type, false, stride, pointer);
}

void rsmtl_glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *pointer) {
    RSM_CTX()
    rsm_attrib_pointer(ctx, 8 + (GLuint)ctx->client_unit, size, type, false, stride, pointer);
}

void rsmtl_glClientActiveTexture(GLenum texture) {
    RSM_CTX()
    if (texture < GL_TEXTURE0 || texture >= GL_TEXTURE0 + 8) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return;
    }
    ctx->client_unit = (int)(texture - GL_TEXTURE0);
}

static int rsm_client_array(RSMContext *ctx, GLenum array) {
    switch (array) {
    case GL_VERTEX_ARRAY: return 0;
    case GL_NORMAL_ARRAY: return 2;
    case GL_COLOR_ARRAY: return 3;
    case GL_SECONDARY_COLOR_ARRAY: return 4;
    case GL_FOG_COORD_ARRAY: return 5;
    case GL_TEXTURE_COORD_ARRAY: return 8 + ctx->client_unit;
    }
    return -1;
}

void rsmtl_glEnableClientState(GLenum array) {
    RSM_CTX()
    int i = rsm_client_array(ctx, array);
    if (i < 0)
        rsm_error(ctx, GL_INVALID_ENUM);
    else
        rsm_attrib_enable(ctx, (GLuint)i, true);
}

void rsmtl_glDisableClientState(GLenum array) {
    RSM_CTX()
    int i = rsm_client_array(ctx, array);
    if (i < 0)
        rsm_error(ctx, GL_INVALID_ENUM);
    else
        rsm_attrib_enable(ctx, (GLuint)i, false);
}

void rsmtl_glGetVertexAttribiv(GLuint index, GLenum pname, GLint *params) {
    RSM_CTX()
    if (index >= RSM_MAX_ATTRIBS) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    rsm_attrib *a = &ctx->vao->a[index];
    switch (pname) {
    case GL_VERTEX_ATTRIB_ARRAY_ENABLED: *params = a->enabled; break;
    case GL_VERTEX_ATTRIB_ARRAY_SIZE: *params = a->size ? a->size : 4; break;
    case GL_VERTEX_ATTRIB_ARRAY_STRIDE: *params = a->stride; break;
    case GL_VERTEX_ATTRIB_ARRAY_TYPE: *params = (GLint)(a->type ? a->type : GL_FLOAT); break;
    case GL_VERTEX_ATTRIB_ARRAY_NORMALIZED: *params = a->normalized; break;
    case GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING: *params = (GLint)a->buffer; break;
    case GL_VERTEX_ATTRIB_ARRAY_DIVISOR_ARB: *params = (GLint)a->divisor; break;
    case GL_CURRENT_VERTEX_ATTRIB:
        for (int i = 0; i < 4; i++)
            params[i] = (GLint)ctx->vattr[index][i];
        break;
    default: rsm_error(ctx, GL_INVALID_ENUM);
    }
}
