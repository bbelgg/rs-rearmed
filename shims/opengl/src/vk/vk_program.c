// Vulkan core: shaders, programs, uniforms in the CPU's copies of the two blocks (metal/mtl_program.m's counterpart).
//
// A link needs a pass over the words of both stages alone (vk_glsl.c), which gives the places of the attributes, the
// textures and the uniforms. The modules come from helper threads or from the disk (vk_cache.c), and the first draw waits
// for them. So a shader that is no GLSL is found out after its link has said yes, as in the Metal core: the log has it,
// the program's draws are left out, and GL_LINK_STATUS says no from then on.
#include "vk_internal.h"

#include <stdlib.h>
#include <string.h>

// --- Modules ------------------------------------------------------------------------
static rsm_module *rsm_module_for(RSMContext *ctx, const char *src, bool fragment, const rsv_places *places,
                                  char **err) {
    rsv_spirv *r = calloc(1, sizeof *r);
    char *text = r ? rsv_glsl(src, fragment, places, r, err) : NULL;
    if (!text) {
        rsv_spirv_free(r);
        return NULL;
    }
    uint64_t key = rsm_module_key(text, fragment);
    rsm_module *m = (rsm_module *)rsm_map_get(&ctx->modules, &key);
    if (m) {
        rsv_spirv_free(r);
        free(text);
        return m;
    }
    if (r->block_size > (int)rsm_block_range()) {
        *err = strdup("more uniforms than a block of this graphics card holds");
        rsv_spirv_free(r);
        free(text);
        return NULL;
    }
    m = rsm_module_new(ctx, rsm_source_hash(src), key, text, fragment, r);
    rsm_map_put(&ctx->modules, &key, (uint64_t)m);
    return m;
}

// --- Shaders ------------------------------------------------------------------------
GLuint rsmtl_glCreateShader(GLenum type) {
    RSM_CTX(0)
    if (type != GL_VERTEX_SHADER && type != GL_FRAGMENT_SHADER) {
        rsm_error(ctx, GL_INVALID_ENUM);
        return 0;
    }
    RSMShader *s = rsm_new(sizeof *s, RSM_SHADER);
    s->type = type;
    s->name = rsm_names_alloc(&ctx->objects);
    rsm_names_set(&ctx->objects, s->name, s);
    GLuint n = s->name;
    rsm_release(s);  // (the table's now)
    return n;
}

void rsm_shader_free(RSMShader *s) { free(s->source); }

// GL keeps a deleted object's name until nothing uses it: a shader while attached to a
// program, a program while current. Freeing the name earlier lets a new object take it
// while the game still refers to the old one (Scaleform deletes its shaders after
// attaching them and attaches them again later).
static void rsm_shader_reap(RSMContext *ctx, RSMShader *s) {
    if (s->deleted && s->attached == 0 && s->name && rsm_get(&ctx->objects, s->name) == s) {
        GLuint n = s->name;
        s->name = 0;
        rsm_names_set(&ctx->objects, n, NULL);
    }
}

static void rsm_program_drop_shader(RSMContext *ctx, RSMProgram *p, int i) {
    RSMShader *s = p->shaders[i];
    p->shaders[i] = p->shaders[--p->n_shaders];
    s->attached--;
    rsm_shader_reap(ctx, s);
    rsm_release(s);
}

static void rsm_program_reap(RSMContext *ctx, RSMProgram *p) {
    if (!p || !p->deleted || ctx->prog == p || !p->name)
        return;
    while (p->n_shaders)
        rsm_program_drop_shader(ctx, p, p->n_shaders - 1);
    GLuint n = p->name;
    p->name = 0;
    if (rsm_get(&ctx->objects, n) == p)
        rsm_names_set(&ctx->objects, n, NULL);
}

static RSMShader *rsm_shader(RSMContext *ctx, GLuint name) {
    rsm_obj *o = rsm_get(&ctx->objects, name);
    if (!o || o->kind != RSM_SHADER) {
        rsm_error(ctx, o ? GL_INVALID_OPERATION : GL_INVALID_VALUE);
        return NULL;
    }
    return (RSMShader *)o;
}

static RSMProgram *rsm_program(RSMContext *ctx, GLuint name) {
    rsm_obj *o = rsm_get(&ctx->objects, name);
    if (!o || o->kind != RSM_PROGRAM) {
        rsm_error(ctx, o ? GL_INVALID_OPERATION : GL_INVALID_VALUE);
        return NULL;
    }
    return (RSMProgram *)o;
}

void rsmtl_glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length) {
    RSM_CTX()
    RSMShader *s = rsm_shader(ctx, shader);
    if (!s)
        return;
    if (count < 0) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    size_t n = 0;
    for (GLsizei i = 0; i < count; i++)
        n += string[i] ? (length && length[i] >= 0 ? (size_t)length[i] : strlen(string[i])) : 0;
    char *src = malloc(n + 1);
    if (!src)
        return;
    n = 0;
    for (GLsizei i = 0; i < count; i++) {
        size_t k =
            string[i] ? (length && length[i] >= 0 ? strnlen(string[i], (size_t)length[i]) : strlen(string[i])) : 0;
        memcpy(src + n, string[i], k);
        n += k;
    }
    src[n] = 0;
    free(s->source);
    s->source = src;
    s->text = ++ctx->next_uid;
    s->compiled = false;
}

void rsmtl_glCompileShader(GLuint shader) {
    RSM_CTX()
    // GLSL is checked when the program links (the places of its varyings come from both stages).
    RSMShader *s = rsm_shader(ctx, shader);
    if (s)
        s->compiled = true;
}

void rsmtl_glDeleteShader(GLuint shader) {
    RSM_CTX()
    if (!shader)
        return;
    RSMShader *s = rsm_shader(ctx, shader);
    if (!s)
        return;
    s->deleted = true;
    rsm_shader_reap(ctx, s);
}

GLboolean rsmtl_glIsShader(GLuint shader) {
    RSM_CTX(GL_FALSE)
    rsm_obj *o = rsm_get(&ctx->objects, shader);
    return o && o->kind == RSM_SHADER;
}

void rsmtl_glGetShaderiv(GLuint shader, GLenum pname, GLint *params) {
    RSM_CTX()
    RSMShader *s = rsm_shader(ctx, shader);
    if (!s)
        return;
    switch (pname) {
    case GL_SHADER_TYPE: *params = (GLint)s->type; break;
    case GL_COMPILE_STATUS: *params = s->compiled; break;
    case GL_DELETE_STATUS: *params = s->deleted; break;
    case GL_INFO_LOG_LENGTH: *params = 0; break;
    case GL_SHADER_SOURCE_LENGTH: *params = (GLint)(s->source ? strlen(s->source) : 0) + 1; break;
    default: rsm_error(ctx, GL_INVALID_ENUM);
    }
}

static void rsm_copy_log(const char *log, GLsizei bufSize, GLsizei *length, GLchar *out) {
    size_t n = log ? strlen(log) : 0;
    if (bufSize <= 0) {
        if (length)
            *length = 0;
        return;
    }
    if (n > (size_t)bufSize - 1)
        n = (size_t)bufSize - 1;
    if (n)
        memcpy(out, log, n);
    out[n] = 0;
    if (length)
        *length = (GLsizei)n;
}

void rsmtl_glGetShaderInfoLog(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *infoLog) {
    RSM_CTX()
    if (rsm_shader(ctx, shader))
        rsm_copy_log("", bufSize, length, infoLog);
}

// --- Programs -----------------------------------------------------------------------
static void rsm_program_unlink(RSMProgram *p) {  // drops the executable
    for (int i = 0; i < p->n_uniforms; i++)
        free(p->uniforms[i].name);
    free(p->uniforms), free(p->loc_uniform), free(p->int_values), free(p->vs_block), free(p->fs_block), free(p->log);
    p->uniforms = NULL;
    p->loc_uniform = p->int_values = NULL;
    p->vs_block = p->fs_block = NULL;
    p->log = NULL;
    p->n_uniforms = p->n_locations = p->n_tex = p->n_attribs = p->vs_size = p->fs_size = 0;
    p->vs = p->fs = NULL;
    p->linked = false;
}

void rsm_program_free(RSMProgram *p) {
    rsm_program_unlink(p);
    for (int i = 0; i < p->n_shaders; i++)
        rsm_release(p->shaders[i]);
    for (int i = 0; i < p->n_bound; i++)
        free(p->bound_attribs[i].name);
    free(p->bound_attribs);
}

GLuint rsmtl_glCreateProgram(void) {
    RSM_CTX(0)
    RSMProgram *p = rsm_new(sizeof *p, RSM_PROGRAM);
    GLuint n = p->name = rsm_names_alloc(&ctx->objects);
    rsm_names_set(&ctx->objects, n, p);
    rsm_release(p);  // (the table's now)
    return n;
}

void rsmtl_glDeleteProgram(GLuint program) {
    RSM_CTX()
    if (!program)
        return;
    RSMProgram *p = rsm_program(ctx, program);
    if (!p)
        return;
    p->deleted = true;
    rsm_program_reap(ctx, p);
}

GLboolean rsmtl_glIsProgram(GLuint program) {
    RSM_CTX(GL_FALSE)
    rsm_obj *o = rsm_get(&ctx->objects, program);
    return o && o->kind == RSM_PROGRAM;
}

void rsmtl_glAttachShader(GLuint program, GLuint shader) {
    RSM_CTX()
    RSMProgram *p = rsm_program(ctx, program);
    RSMShader *s = p ? rsm_shader(ctx, shader) : NULL;
    if (!s)
        return;
    bool there = p->n_shaders == 8;
    for (int i = 0; i < p->n_shaders; i++)
        there |= p->shaders[i] == s;
    if (there) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    p->shaders[p->n_shaders++] = rsm_retain(s);
    s->attached++;
}

void rsmtl_glBindAttribLocation(GLuint program, GLuint index, const GLchar *name) {
    RSM_CTX()
    RSMProgram *p = rsm_program(ctx, program);
    if (!p)
        return;
    if (index >= RSM_MAX_ATTRIBS) {
        rsm_error(ctx, GL_INVALID_VALUE);
        return;
    }
    if (!strncmp(name, "gl_", 3)) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    int i = 0;
    while (i < p->n_bound && strcmp(p->bound_attribs[i].name, name))
        i++;
    if (i == p->n_bound) {
        p->bound_attribs = realloc(p->bound_attribs, (size_t)++p->n_bound * sizeof *p->bound_attribs);
        p->bound_attribs[i].name = strdup(name);
    }
    p->bound_attribs[i].index = index;
}

void rsmtl_glBindFragDataLocation(GLuint program, GLuint color, const GLchar *name) {
    RSM_CTX()
    (void)color;
    (void)name;
    rsm_program(ctx, program);  // only colour 0 is drawn to
}

void rsmtl_glProgramParameteri(GLuint program, GLenum pname, GLint value) {
    RSM_CTX()
    (void)value;
    if (!rsm_program(ctx, program))
        return;
    if (pname != GL_PROGRAM_BINARY_RETRIEVABLE_HINT)
        rsm_error(ctx, GL_INVALID_ENUM);
}

static int rsm_uniform_components(int type) {
    switch (type) {
    case GL_FLOAT_VEC2: case GL_INT_VEC2: case GL_BOOL_VEC2: return 2;
    case GL_FLOAT_VEC3: case GL_INT_VEC3: case GL_BOOL_VEC3: return 3;
    case GL_FLOAT_VEC4: case GL_INT_VEC4: case GL_BOOL_VEC4: case GL_FLOAT_MAT2: return 4;
    case GL_FLOAT_MAT3: return 9;
    case GL_FLOAT_MAT4: return 16;
    }
    return 1;
}

static int rsm_uniform_dim(int type) {
    return type == GL_FLOAT_MAT2 ? 2 : type == GL_FLOAT_MAT3 ? 3 : type == GL_FLOAT_MAT4 ? 4 : 0;
}
static bool rsm_uniform_is_sampler(int type) { return type == GL_SAMPLER_2D || type == GL_SAMPLER_CUBE; }
static bool rsm_uniform_is_bool(int type) { return type >= GL_BOOL && type <= GL_BOOL_VEC4; }
static bool rsm_uniform_is_int(int type) {
    return type == GL_INT || (type >= GL_INT_VEC2 && type <= GL_INT_VEC4) || rsm_uniform_is_bool(type) ||
           rsm_uniform_is_sampler(type);
}

// "name", "name[0]" -> base location; "name[i]" -> base + i. -1 if none.
static int rsm_find_uniform(RSMProgram *p, const char *name) {
    size_t n = strlen(name);
    int idx = 0;
    const char *br = strchr(name, '[');
    if (br && name[n - 1] == ']') {
        char *end;
        long v = strtol(br + 1, &end, 10);
        if (end != name + n - 1 || v < 0)
            return -1;
        idx = (int)v;
        n = (size_t)(br - name);
    }
    for (int i = 0; i < p->n_uniforms; i++) {
        const rsm_uniform *u = &p->uniforms[i];
        if (strlen(u->name) == n && !strncmp(u->name, name, n)) {
            if (idx >= u->array_size)
                return -1;
            return u->loc + idx;
        }
    }
    return -1;
}

// A stage's shaders, one after the other. One alone is as it was given: vk_ready.c has its SPIR-V made of the same text.
static char *rsm_program_source(const RSMProgram *p, GLenum type) {
    size_t n = 0;
    for (int i = 0; i < p->n_shaders; i++)
        n += p->shaders[i]->type == type && p->shaders[i]->source ? strlen(p->shaders[i]->source) + 1 : 0;
    char *s = calloc(1, n + 1);
    for (int i = 0; s && i < p->n_shaders; i++)
        if (p->shaders[i]->type == type && p->shaders[i]->source)
            strcat(strcat(s, *s ? "\n" : ""), p->shaders[i]->source);
    return s;
}

// The uniform NAME of one stage's block, the other stage's having maybe been there before
static rsm_uniform *rsm_program_uniform(RSMProgram *p, const char *name, int type, int array_size, int stride) {
    for (int i = 0; i < p->n_uniforms; i++)
        if (!strcmp(p->uniforms[i].name, name))
            return &p->uniforms[i];
    rsm_uniform *u = &p->uniforms[p->n_uniforms++];
    *u = (rsm_uniform){strdup(name), type, array_size, p->n_locations, -1, -1, stride};
    p->n_locations += array_size;
    return u;
}

static void rsm_link(RSMContext *ctx, RSMProgram *p, const char *vs, const char *fs, char **err) {
    rsv_places places;
    if (!*vs || !*fs) {
        *err = strdup("a vertex and a fragment shader are needed");
        return;
    }
    if (!rsv_varyings(vs, fs, &places)) {
        *err = strdup("more varyings than there are places for");
        return;
    }
    p->vs = rsm_module_for(ctx, vs, false, &places, err);
    p->fs = p->vs ? rsm_module_for(ctx, fs, true, &places, err) : NULL;
    if (!p->fs)
        return;
    // Attributes: which generic one feeds each place. Those glBindAttribLocation names first, then the lowest free.
    const rsv_spirv *v = p->vs->refl, *f = p->fs->refl;
    uint32_t taken = 0;
    p->n_attribs = v->n_attribs;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < v->n_attribs; i++) {
            int index = -1;
            for (int k = 0; k < p->n_bound; k++)
                if (!strcmp(p->bound_attribs[k].name, v->attribs[i]))
                    index = (int)p->bound_attribs[k].index;
            if ((index >= 0) != !pass)
                continue;
            if (index < 0)
                index = rsv_builtin_index(v->attribs[i]);  // (gl_Color and the like)
            if (index < 0)
                index = __builtin_ctz(~taken);
            p->attrib_index[i] = (uint8_t)index;
            taken |= 1u << index;
        }
    // Uniforms: each takes array_size consecutive locations.
    p->uniforms = calloc((size_t)(v->n_uniforms + f->n_uniforms + f->n_samplers) + 1, sizeof *p->uniforms);
    for (int i = 0; i < v->n_uniforms; i++)
        rsm_program_uniform(p, v->uniforms[i].name, v->uniforms[i].type, v->uniforms[i].array_size,
                            v->uniforms[i].stride)
            ->vs_offset = v->uniforms[i].offset;
    for (int i = 0; i < f->n_uniforms; i++)
        rsm_program_uniform(p, f->uniforms[i].name, f->uniforms[i].type, f->uniforms[i].array_size,
                            f->uniforms[i].stride)
            ->fs_offset = f->uniforms[i].offset;
    p->n_tex = f->n_samplers;
    for (int i = 0; i < f->n_samplers; i++) {
        int n = 1;
        while (i + n < f->n_samplers && !strcmp(f->samplers[i + n], f->samplers[i]))
            n++;
        rsm_uniform *u = rsm_program_uniform(p, f->samplers[i], f->sampler_type[i], n, 0);
        p->tex_loc[i] = u->loc + f->sampler_element[i];
        p->tex_cube[i] = f->sampler_type[i] == GL_SAMPLER_CUBE;
    }
    p->loc_uniform = calloc((size_t)p->n_locations + 1, sizeof(int));
    p->int_values = calloc((size_t)p->n_locations + 1, sizeof(int));
    for (int i = 0; i < p->n_uniforms; i++)
        for (int j = 0; j < p->uniforms[i].array_size; j++)
            p->loc_uniform[p->uniforms[i].loc + j] = i;
    p->vs_size = v->block_size;
    p->fs_size = f->block_size;
    p->vs_block = calloc((size_t)p->vs_size + 16, 1);
    p->fs_block = calloc((size_t)p->fs_size + 16, 1);
    p->vs_dirty = p->fs_dirty = true;
    p->uid = ++ctx->next_uid;
    p->text = 0;
    p->main = 0;
    for (int i = 0, met = 0; i < p->n_shaders; i++)
        if (p->shaders[i]->type == GL_VERTEX_SHADER)
            p->text = met++ ? 0 : p->shaders[i]->text;
    p->linked = true;
}

// Is p's executable good, as far as anyone can tell yet?
static bool rsm_program_good(const RSMProgram *p) {
    return p->linked && rsm_module_state(p->vs) != RSM_M_FAILED && rsm_module_state(p->fs) != RSM_M_FAILED;
}

void rsmtl_glLinkProgram(GLuint program) {
    RSM_CTX()
    RSMProgram *p = rsm_program(ctx, program);
    if (!p)
        return;
    double t = rsm_now_ms();
    rsm_program_unlink(p);
    char *vs = rsm_program_source(p, GL_VERTEX_SHADER), *fs = rsm_program_source(p, GL_FRAGMENT_SHADER), *err = NULL;
    if (vs && fs)
        rsm_link(ctx, p, vs, fs, &err);
    if (!p->linked) {
        rsm_log("link: %s", err ? err : "out of memory");
        p->log = err;
    }
    free(vs);
    free(fs);
    if (ctx->prog == p)
        ctx->dirty |= RSM_DIRTY_PIPELINE | RSM_DIRTY_VERTEX;
    ctx->shaders.links++;
    ctx->shaders.links_ms += rsm_now_ms() - t;
}

void rsmtl_glUseProgram(GLuint program) {
    RSM_CTX()
    RSMProgram *p = NULL;
    if (program) {
        p = rsm_program(ctx, program);
        if (!p)
            return;
        if (!p->linked) {
            rsm_error(ctx, GL_INVALID_OPERATION);
            return;
        }
    }
    ctx->prog_name = program;
    if (ctx->prog != p) {
        RSMProgram *old = rsm_retain(ctx->prog);
        rsm_assign(&ctx->prog, p);
        rsm_program_reap(ctx, old);
        rsm_release(old);
        ctx->dirty |= RSM_DIRTY_PIPELINE | RSM_DIRTY_VERTEX;
    }
}

void rsmtl_glGetProgramiv(GLuint program, GLenum pname, GLint *params) {
    RSM_CTX()
    RSMProgram *p = rsm_program(ctx, program);
    if (!p)
        return;
    switch (pname) {
    case GL_LINK_STATUS: *params = rsm_program_good(p); break;
    case GL_VALIDATE_STATUS: *params = rsm_program_good(p); break;
    case GL_DELETE_STATUS: *params = p->deleted; break;
    case GL_INFO_LOG_LENGTH: *params = p->log ? (GLint)strlen(p->log) + 1 : 0; break;
    case GL_ATTACHED_SHADERS: *params = p->n_shaders; break;
    case GL_ACTIVE_ATTRIBUTES: *params = p->n_attribs; break;
    case GL_ACTIVE_UNIFORMS: *params = p->n_uniforms; break;
    case GL_ACTIVE_UNIFORM_MAX_LENGTH: {
        GLint m = 0;
        for (int i = 0; i < p->n_uniforms; i++) {
            GLint l = (GLint)strlen(p->uniforms[i].name) + 1 + (p->uniforms[i].array_size > 1 ? 3 : 0);
            m = l > m ? l : m;
        }
        *params = m;
        break;
    }
    case GL_ACTIVE_ATTRIBUTE_MAX_LENGTH: {
        GLint m = 0;
        for (int i = 0; i < p->n_attribs; i++) {
            GLint l = (GLint)strlen(p->vs->refl->attribs[i]) + 1;
            m = l > m ? l : m;
        }
        *params = m;
        break;
    }
    case GL_PROGRAM_BINARY_LENGTH: *params = 0; break;
    case GL_PROGRAM_BINARY_RETRIEVABLE_HINT: *params = 0; break;
    default: rsm_error(ctx, GL_INVALID_ENUM);
    }
}

void rsmtl_glGetProgramInfoLog(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog) {
    RSM_CTX()
    RSMProgram *p = rsm_program(ctx, program);
    if (p)
        rsm_copy_log(p->log, bufSize, length, infoLog);
}

// No program binary formats (GL_NUM_PROGRAM_BINARY_FORMATS = 0): the game then
// compiles from source, as it does on Apple's GL.
void rsmtl_glGetProgramBinary(GLuint program, GLsizei bufSize, GLsizei *length, GLenum *binaryFormat,
                              GLvoid *binary) {
    RSM_CTX()
    (void)bufSize;
    (void)binaryFormat;
    (void)binary;
    if (length)
        *length = 0;
    if (rsm_program(ctx, program))
        rsm_error(ctx, GL_INVALID_OPERATION);
}

void rsmtl_glProgramBinary(GLuint program, GLenum binaryFormat, const GLvoid *binary, GLint length) {
    RSM_CTX()
    (void)binaryFormat;
    (void)binary;
    (void)length;
    RSMProgram *p = rsm_program(ctx, program);
    if (!p)
        return;
    p->linked = false;
    rsm_error(ctx, GL_INVALID_ENUM);
}

GLint rsmtl_glGetUniformLocation(GLuint program, const GLchar *name) {
    RSM_CTX(-1)
    RSMProgram *p = rsm_program(ctx, program);
    if (!p)
        return -1;
    if (!p->linked) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return -1;
    }
    return rsm_find_uniform(p, name);
}

// --- Uniforms -----------------------------------------------------------------------
enum { U_FLOAT, U_INT, U_MAT };

// Write `count` elements of `comps` components starting at location `loc`.
static void rsm_set_uniform(GLint loc, GLsizei count, int kind, int comps, const void *data, bool transpose) {
    RSM_CTX()
    RSMProgram *p = ctx->prog;
    if (!p) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    if (loc == -1)
        return;
    if (loc < 0 || loc >= p->n_locations || count < 0) {
        rsm_error(ctx, loc < 0 || loc >= p->n_locations ? GL_INVALID_OPERATION : GL_INVALID_VALUE);
        return;
    }
    rsm_uniform *u = &p->uniforms[p->loc_uniform[loc]];
    int type = u->type, dim = rsm_uniform_dim(type);
    bool is_int = rsm_uniform_is_int(type), is_sampler = rsm_uniform_is_sampler(type);
    // GL: the call's type must match (bool accepts both).
    bool ok = comps == rsm_uniform_components(type) && (kind == U_MAT) == (dim != 0) &&
              (rsm_uniform_is_bool(type) || (kind == U_INT) == is_int || dim);
    int elem = loc - u->loc;
    if (!ok || (count > 1 && u->array_size == 1)) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    int n = count < u->array_size - elem ? count : u->array_size - elem;
    if (is_sampler || is_int) {
        const GLint *iv = data;
        for (int i = 0; i < n && comps == 1; i++)
            p->int_values[loc + i] = kind == U_INT ? iv[i] : (int)((const GLfloat *)data)[i];
        if (is_sampler)
            return;
    }
    for (int st = 0; st < 2; st++) {
        int off = st ? u->fs_offset : u->vs_offset;
        if (off < 0)
            continue;
        uint8_t *block = st ? p->fs_block : p->vs_block;
        int size = st ? p->fs_size : p->vs_size;
        int whole = 0;  // elements that lie there as they are given: vec4s, which nearly all the games' uniforms are
        if (!dim && comps * 4 == u->stride && !rsm_uniform_is_bool(type) && off + (elem + n) * u->stride <= size)
            memcpy(block + off + elem * u->stride, data, (size_t)(whole = n) * (size_t)u->stride);
        for (int i = whole; i < n; i++) {
            int o = off + (elem + i) * u->stride;
            if (dim) {
                const GLfloat *m = (const GLfloat *)data + (size_t)i * (size_t)(dim * dim);
                if (o + dim * 16 > size)
                    break;
                for (int c = 0; c < dim; c++) {
                    float v[4] = {0};
                    for (int r = 0; r < dim; r++)
                        v[r] = transpose ? m[r * dim + c] : m[c * dim + r];
                    memcpy(block + o + c * 16, v, (size_t)dim * 4);
                }
            } else {
                if (o + comps * 4 > size)
                    break;
                const uint8_t *src = (const uint8_t *)data + (size_t)i * (size_t)comps * 4;
                if (rsm_uniform_is_bool(type)) {
                    int32_t iv[4];
                    for (int c = 0; c < comps; c++)
                        iv[c] = kind == U_INT ? ((const GLint *)src)[c] != 0 : ((const GLfloat *)src)[c] != 0;
                    memcpy(block + o, iv, (size_t)comps * 4);
                } else {
                    memcpy(block + o, src, (size_t)comps * 4);
                }
            }
        }
        if (st)
            p->fs_dirty = true;
        else
            p->vs_dirty = true;
    }
}

void rsmtl_glUniform1f(GLint location, GLfloat v0) { rsm_set_uniform(location, 1, U_FLOAT, 1, &v0, false); }
void rsmtl_glUniform2f(GLint location, GLfloat v0, GLfloat v1) {
    GLfloat v[2] = {v0, v1};
    rsm_set_uniform(location, 1, U_FLOAT, 2, v, false);
}
void rsmtl_glUniform3f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2) {
    GLfloat v[3] = {v0, v1, v2};
    rsm_set_uniform(location, 1, U_FLOAT, 3, v, false);
}
void rsmtl_glUniform4f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3) {
    GLfloat v[4] = {v0, v1, v2, v3};
    rsm_set_uniform(location, 1, U_FLOAT, 4, v, false);
}
void rsmtl_glUniform1fv(GLint l, GLsizei c, const GLfloat *v) { rsm_set_uniform(l, c, U_FLOAT, 1, v, false); }
void rsmtl_glUniform2fv(GLint l, GLsizei c, const GLfloat *v) { rsm_set_uniform(l, c, U_FLOAT, 2, v, false); }
void rsmtl_glUniform3fv(GLint l, GLsizei c, const GLfloat *v) { rsm_set_uniform(l, c, U_FLOAT, 3, v, false); }
void rsmtl_glUniform4fv(GLint l, GLsizei c, const GLfloat *v) { rsm_set_uniform(l, c, U_FLOAT, 4, v, false); }
void rsmtl_glUniform1i(GLint location, GLint v0) { rsm_set_uniform(location, 1, U_INT, 1, &v0, false); }
void rsmtl_glUniform1iv(GLint l, GLsizei c, const GLint *v) { rsm_set_uniform(l, c, U_INT, 1, v, false); }
void rsmtl_glUniform2iv(GLint l, GLsizei c, const GLint *v) { rsm_set_uniform(l, c, U_INT, 2, v, false); }
void rsmtl_glUniform3iv(GLint l, GLsizei c, const GLint *v) { rsm_set_uniform(l, c, U_INT, 3, v, false); }
void rsmtl_glUniform4iv(GLint l, GLsizei c, const GLint *v) { rsm_set_uniform(l, c, U_INT, 4, v, false); }
void rsmtl_glUniformMatrix2fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) {
    rsm_set_uniform(l, c, U_MAT, 4, v, t);
}
void rsmtl_glUniformMatrix3fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) {
    rsm_set_uniform(l, c, U_MAT, 9, v, t);
}
void rsmtl_glUniformMatrix4fv(GLint l, GLsizei c, GLboolean t, const GLfloat *v) {
    rsm_set_uniform(l, c, U_MAT, 16, v, t);
}

void rsmtl_glGetUniformfv(GLuint program, GLint location, GLfloat *params) {
    RSM_CTX()
    RSMProgram *p = rsm_program(ctx, program);
    if (!p)
        return;
    if (!p->linked || location < 0 || location >= p->n_locations) {
        rsm_error(ctx, GL_INVALID_OPERATION);
        return;
    }
    rsm_uniform *u = &p->uniforms[p->loc_uniform[location]];
    int elem = location - u->loc, type = u->type, dim = rsm_uniform_dim(type);
    if (rsm_uniform_is_sampler(type)) {
        params[0] = (GLfloat)p->int_values[location];
        return;
    }
    bool vs = u->vs_offset >= 0;
    const uint8_t *src = (vs ? p->vs_block + u->vs_offset : p->fs_block + u->fs_offset) + elem * u->stride;
    if (dim) {
        for (int c = 0; c < dim; c++)
            memcpy(params + c * dim, src + c * 16, (size_t)dim * 4);
        return;
    }
    for (int i = 0; i < rsm_uniform_components(type); i++)
        params[i] = rsm_uniform_is_int(type) ? (GLfloat)((const int32_t *)src)[i] : ((const float *)src)[i];
}
