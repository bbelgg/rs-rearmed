// Vulkan core: the games' GLSL 1.20 as GLSL for Vulkan. Its three sources (Scaleform's, the Cg shim's and the Direct3D
// 9 layer's) keep to a small part of the language, so this is a pass over the words, not a parser. What it changes:
//
// - attribute, varying: an input or output with a place, an attribute's by the order in the source, a varying's by its
//   name.
// - a sampler: a binding of its own in set 1. Each element of an array of them has one as well (tex[int(1.0)] is
//   rs_s1_tex: the games index them by constants).
// - the other uniforms: one block a stage, with every one's place in it written down. So a program's uniforms are known
//   as it is linked, and the slow part, SPIR-V, can come later and from a file.
// - gl_FragColor, texture2D and the rest of 1.20's names, and its built-in attributes (gl_Vertex, gl_Color): inputs
//   like the others, each fed by the generic attribute NVIDIA's drivers have it at.
// - main gets a frame. In a vertex shader that is the whole numbers an attribute is given as (not every chip can fetch
//   Vulkan's formats for them, so they are read as fractions of their largest value and multiplied back, which gives
//   every one exactly but -32768), and OpenGL's depth range in Vulkan's. In a fragment shader it is the alpha test. The
//   whole numbers and the alpha test are switched by specialization constants, so a pipeline that needs neither has
//   neither, and keeps its early depth test.
//
// y needs nothing: row 0 of every image is OpenGL's bottom row, and Vulkan's y runs the same way over it.
#include "vk_spirv.h"

#include <OpenGL/gl.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *p;
    size_t n, cap;
} sbuf;

static void add(sbuf *b, const char *s, size_t n) {
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2;
        b->p = realloc(b->p, b->cap);
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
__attribute__((format(printf, 2, 3))) static void addf(sbuf *b, const char *f, ...) {
    char t[1024];
    va_list ap;
    va_start(ap, f);
    int n = vsnprintf(t, sizeof t, f, ap);
    va_end(ap);
    add(b, t, (size_t)n < sizeof t ? (size_t)n : sizeof t - 1);
}

static const struct {
    const char *from, *to;
} k_words[] = {
    {"texture2D", "texture"},
    {"textureCube", "texture"},
    {"texture3D", "texture"},
    {"texture2DProj", "textureProj"},
    {"texture3DProj", "textureProj"},
    {"texture2DLod", "textureLod"},
    {"textureCubeLod", "textureLod"},
    {"texture2DProjLod", "textureProjLod"},
    {"texture2DGradARB", "textureGrad"},
    {"texture2DGrad", "textureGrad"},
    {"textureCubeGradARB", "textureGrad"},
    {"texture1D", "rs_texture1D"},
    {"gl_FragColor", "rs_FragColor"},
    {"gl_InstanceID", "gl_InstanceIndex"},  // (from 0, as every draw's first instance is)
    {"gl_InstanceIDARB", "gl_InstanceIndex"},
    // names the later language keeps for itself and 1.20 leaves free
    {"sample", "rs_n_sample"},
    {"buffer", "rs_n_buffer"},
    {"shared", "rs_n_shared"},
    {"patch", "rs_n_patch"},
    {"smooth", "rs_n_smooth"},
    {"flat", "rs_n_flat"},
    {"precision", "rs_n_precision"},
    {"resource", "rs_n_resource"},
    {"coherent", "rs_n_coherent"},
    {"image2D", "rs_n_image2D"},
    {"texture", "rs_n_texture"},
    {"precise", "rs_n_precise"},
    {"layout", "rs_n_layout"},
    {"restrict", "rs_n_restrict"},
    {"subroutine", "rs_n_subroutine"},
};
static const char *renamed(const char *w) {
    for (size_t i = 0; i < sizeof k_words / sizeof *k_words; i++)
        if (w[0] == k_words[i].from[0] && !strcmp(k_words[i].from, w))
            return k_words[i].to;
    return w;
}

// GL's built-in attributes, by the generic one that feeds each (docs/mac/METAL.md "Built-in attributes")
static const struct {
    const char *name, *type;
    uint8_t index;
} k_builtins[] = {
    {"gl_Vertex", "vec4", 0},          {"gl_Normal", "vec3", 2},          {"gl_Color", "vec4", 3},
    {"gl_SecondaryColor", "vec4", 4},  {"gl_FogCoord", "float", 5},       {"gl_MultiTexCoord0", "vec4", 8},
    {"gl_MultiTexCoord1", "vec4", 9},  {"gl_MultiTexCoord2", "vec4", 10}, {"gl_MultiTexCoord3", "vec4", 11},
    {"gl_MultiTexCoord4", "vec4", 12}, {"gl_MultiTexCoord5", "vec4", 13}, {"gl_MultiTexCoord6", "vec4", 14},
    {"gl_MultiTexCoord7", "vec4", 15},
};
static int builtin(const char *name) {
    for (int i = 0; !strncmp(name, "gl_", 3) && i < (int)(sizeof k_builtins / sizeof *k_builtins); i++)
        if (!strcmp(k_builtins[i].name, name))
            return i;
    return -1;
}
int rsv_builtin_index(const char *name) {
    int i = builtin(name);
    return i < 0 ? -1 : k_builtins[i].index;
}

// --- Varyings ---------------------------------------------------------------------------
// The games' own: Learn & Play's (the Direct3D 9 layer's names), the Cg shim's and Scaleform's. No program has names of
// two of them, so the places overlap.
static const struct {
    const char *name;
    uint8_t place;
} k_varyings[] = {
    {"rs_texcoord0", 0}, {"rs_texcoord1", 1}, {"rs_texcoord2", 2}, {"rs_texcoord3", 3}, {"rs_texcoord4", 4},
    {"rs_texcoord5", 5}, {"rs_texcoord6", 6}, {"rs_texcoord7", 7}, {"rs_texcoord8", 8}, {"rs_color0", 9},
    {"rs_color1", 10},   {"rs_fog0", 11},     {"rs_uv", 12},       {"rs_v_tex0", 0},    {"rs_v_tex1", 1},
    {"rs_v_tex2", 2},    {"rs_v_tex3", 3},    {"rs_v_tex4", 4},    {"rs_v_tex5", 5},    {"rs_v_tex6", 6},
    {"rs_v_tex7", 7},    {"rs_v_col0", 8},    {"rs_v_col1", 9},    {"rs_v_fog", 10},    {"tc", 0},
    {"tc0", 1},          {"tc1", 2},          {"tc2", 3},          {"fucxmul", 4},      {"fucxadd", 5},
    {"factor", 6},       {"color", 7},        {"vcolor", 8},
};

static const char *skip_space(const char *p) {
    for (;;) {
        while (isspace((unsigned char)*p))
            p++;
        if (p[0] == '/' && p[1] == '/') {
            while (*p && *p != '\n')
                p++;
        } else if (p[0] == '/' && p[1] == '*') {
            const char *e = strstr(p + 2, "*/");
            p = e ? e + 2 : p + strlen(p);
        } else {
            return p;
        }
    }
}
static const char *word(const char *p, char *out, size_t n) {  // the word at P (after space), and past it
    p = skip_space(p);
    size_t k = 0;
    while (isalnum((unsigned char)*p) || *p == '_') {
        if (k < n - 1)
            out[k++] = *p;
        p++;
    }
    out[k] = 0;
    return p;
}

static const char *type_word(const char *p, char *type, size_t n) {  // past a precision
    p = word(p, type, n);
    return !strcmp(type, "highp") || !strcmp(type, "mediump") || !strcmp(type, "lowp") ? word(p, type, n) : p;
}

// A declaration after its qualifier: TYPE NAME[N], NAME...;  Calls ONE for each name; returns past the semicolon.
typedef void (*declared)(void *user, const char *type, const char *name, int array);
static const char *declaration(const char *p, declared one, void *user) {
    char type[64], name[64];
    p = type_word(p, type, sizeof type);
    for (;;) {
        p = skip_space(word(p, name, sizeof name));
        int array = 0;
        if (*p == '[') {
            array = atoi(p + 1);
            while (*p && *p != ']')
                p++;
            p = skip_space(*p ? p + 1 : p);
        }
        if (*name && one)
            one(user, type, name, array);
        if (*p != ',')
            break;
        p++;
    }
    while (*p && *p != ';')
        p++;
    return *p ? p + 1 : p;
}

typedef struct {
    char name[RSV_PLACES][64];
    int slots[RSV_PLACES], n;
    bool over;
} varying_list;
static void one_varying(void *user, const char *type, const char *name, int array) {
    varying_list *l = user;
    for (int i = 0; i < l->n; i++)
        if (!strcmp(l->name[i], name))
            return;
    if (l->n == RSV_PLACES) {
        l->over = true;
        return;
    }
    snprintf(l->name[l->n], sizeof l->name[0], "%s", name);
    int each = !strncmp(type, "mat", 3) ? type[3] - '0' : 1;
    l->slots[l->n++] = each * (array ? array : 1);
}
static void find_varyings(const char *src, varying_list *l) {
    char w[64];
    for (const char *p = src; *(p = skip_space(p));) {
        if (isalpha((unsigned char)*p) || *p == '_') {
            p = word(p, w, sizeof w);
            if (!strcmp(w, "varying"))
                p = declaration(p, one_varying, l);
        } else {
            p++;
        }
    }
}

bool rsv_varyings(const char *vs, const char *fs, rsv_places *out) {
    varying_list l = {.n = 0};
    find_varyings(vs, &l);
    find_varyings(fs, &l);
    out->n = l.n;
    unsigned taken = 0;
    bool known = true;
    for (int i = 0; i < l.n; i++) {
        memcpy(out->name[i], l.name[i], sizeof l.name[i]);
        int place = -1;
        for (size_t k = 0; l.slots[i] == 1 && place < 0 && k < sizeof k_varyings / sizeof *k_varyings; k++)
            if (!strcmp(k_varyings[k].name, l.name[i]))
                place = k_varyings[k].place;
        known &= place >= 0 && !(taken & 1u << place);
        if (known)
            taken |= 1u << (out->place[i] = (uint8_t)place);
    }
    if (known && !l.over)
        return true;
    int next = 0;  // (a program that isn't the games': the shell's filters, a test's)
    for (int i = 0; i < l.n; i++) {
        out->place[i] = (uint8_t)next;
        next += l.slots[i];
    }
    return !l.over && next <= RSV_PLACES;
}

// --- The pass -----------------------------------------------------------------------------
typedef struct {
    sbuf *b;
    const rsv_places *places;
    rsv_spirv *out;
    bool fragment;
    const char *parts[16];  // of each attribute, as many as its type has
    struct {
        const char *type;
        int array;  // 0: not one
    } uniforms[RSV_UNIFORMS];
    const char *wrong;
} decl;

static const char *attrib_word(char *out, size_t n, const char *name) {  // a built-in one's name is no longer free
    snprintf(out, n, "%s%s", builtin(name) < 0 ? "" : "rs_", renamed(name));
    return out;
}
static void one_attribute(void *user, const char *type, const char *name, int array) {
    decl *d = user;
    char w[80];
    if (d->out->n_attribs == 16 || array || !strncmp(type, "mat", 3)) {
        d->wrong = "an attribute that is an array or a matrix, or more than 16 of them";
        return;
    }
    int k = d->out->n_attribs++;
    d->out->attribs[k] = strdup(name);
    d->out->attrib_parts[k] = !strncmp(type, "vec", 3) ? (uint8_t)(type[3] - '0') : 1;
    d->parts[k] = !strcmp(type, "float") ? "x" : !strcmp(type, "vec2") ? "xy" : !strcmp(type, "vec3") ? "xyz" : "xyzw";
    addf(d->b, "layout(location = %d) in %s rs_a%d; %s %s;", k, type, k, type, attrib_word(w, sizeof w, name));
}

// The types a uniform can have: their size, and what they are placed at (std140's rules)
static const struct {
    const char *name;
    int gl, size, align;
} k_types[] = {
    {"float", GL_FLOAT, 4, 4},       {"vec2", GL_FLOAT_VEC2, 8, 8},   {"vec3", GL_FLOAT_VEC3, 12, 16},
    {"vec4", GL_FLOAT_VEC4, 16, 16}, {"int", GL_INT, 4, 4},           {"ivec2", GL_INT_VEC2, 8, 8},
    {"ivec3", GL_INT_VEC3, 12, 16},  {"ivec4", GL_INT_VEC4, 16, 16},  {"bool", GL_BOOL, 4, 4},
    {"bvec2", GL_BOOL_VEC2, 8, 8},   {"bvec3", GL_BOOL_VEC3, 12, 16}, {"bvec4", GL_BOOL_VEC4, 16, 16},
    {"mat2", GL_FLOAT_MAT2, 32, 16}, {"mat3", GL_FLOAT_MAT3, 48, 16}, {"mat4", GL_FLOAT_MAT4, 64, 16},
};
static void one_uniform(void *user, const char *type, const char *name, int array) {
    decl *d = user;
    rsv_spirv *o = d->out;
    size_t t = 0;
    for (; t < sizeof k_types / sizeof *k_types && strcmp(k_types[t].name, type); t++)
        ;
    for (int i = 0; i < o->n_uniforms; i++)
        if (!strcmp(o->uniforms[i].name, name))
            return;
    if (t == sizeof k_types / sizeof *k_types || o->n_uniforms == RSV_UNIFORMS) {
        d->wrong = o->n_uniforms == RSV_UNIFORMS ? "too many uniforms" : "a uniform of a type the games don't use";
        return;
    }
    if (!o->uniforms)
        o->uniforms = calloc(RSV_UNIFORMS, sizeof *o->uniforms);
    int align = array ? 16 : k_types[t].align, stride = (k_types[t].size + 15) & ~15;
    int at = (o->block_size + align - 1) & ~(align - 1);
    d->uniforms[o->n_uniforms].type = k_types[t].name;
    d->uniforms[o->n_uniforms].array = array;
    o->uniforms[o->n_uniforms++] = (rsv_uniform){strdup(name), k_types[t].gl, array ? array : 1, at, stride};
    o->block_size = at + (array ? array * stride : k_types[t].size);
}

// What has to stand before the first word that uses it: the uniforms' block and the built-in attributes.
static void put_ahead(decl *d, const char *src) {
    char w[64], type[64];
    int depth = 0;
    for (const char *p = src; *(p = skip_space(p));) {
        if (isalpha((unsigned char)*p) || *p == '_') {
            p = word(p, w, sizeof w);
            if (depth == 0 && !strcmp(w, "uniform") && (type_word(p, type, sizeof type), strncmp(type, "sampler", 7))) {
                p = declaration(p, one_uniform, d);
            } else if (!d->fragment && builtin(w) >= 0) {
                bool there = false;
                for (int i = 0; i < d->out->n_attribs; i++)
                    there |= !strcmp(d->out->attribs[i], w);
                if (!there)
                    one_attribute(d, k_builtins[builtin(w)].type, w, 0);
            }
        } else if (isdigit((unsigned char)*p)) {
            while (isalnum((unsigned char)*p) || *p == '.')
                p++;
        } else {
            depth += *p == '{' ? 1 : *p == '}' ? -1 : 0;
            p++;
        }
    }
    rsv_spirv *o = d->out;
    if (!o->n_uniforms || d->wrong)
        return;
    o->uniforms = realloc(o->uniforms, (size_t)o->n_uniforms * sizeof *o->uniforms);
    addf(d->b, "\nlayout(std140, set = %d, binding = %d) uniform rs_uniforms {\n", RSV_SET_BLOCKS, d->fragment ? 1 : 0);
    for (int i = 0; i < o->n_uniforms; i++) {
        const rsv_uniform *u = &o->uniforms[i];
        addf(d->b, "  layout(offset = %d) %s %s", u->offset, d->uniforms[i].type, renamed(u->name));
        if (d->uniforms[i].array)
            addf(d->b, "[%d]", u->array_size);
        addf(d->b, ";\n");
    }
    addf(d->b, "};\n");
    o->block_size = (o->block_size + 15) & ~15;
}
static void put_varying(void *user, const char *type, const char *name, int array) {
    decl *d = user;
    int place = 0;
    for (int i = 0; i < d->places->n; i++)
        if (!strcmp(d->places->name[i], name))
            place = d->places->place[i];
    addf(d->b, "layout(location = %d) %s %s %s", place, d->fragment ? "in" : "out", type, renamed(name));
    if (array)
        addf(d->b, "[%d]", array);
    addf(d->b, ";");
}
static void one_sampler(void *user, const char *type, const char *name, int array) {
    decl *d = user;
    int n = array ? array : 1;
    if (d->out->n_samplers + n > 16 || !d->fragment) {
        d->wrong = !d->fragment ? "a texture in a vertex shader" : "more than 16 textures";
        return;
    }
    if (strcmp(type, "sampler2D") && strcmp(type, "sampler1D") && strcmp(type, "samplerCube")) {
        d->wrong = "a sampler of a kind the games don't use";
        return;
    }
    for (int i = 0; i < n; i++) {
        int k = d->out->n_samplers++;
        d->out->samplers[k] = strdup(name);
        d->out->sampler_element[k] = i;
        d->out->sampler_type[k] = strcmp(type, "samplerCube") ? GL_SAMPLER_2D : GL_SAMPLER_CUBE;
        char element[16] = "";
        if (array)
            snprintf(element, sizeof element, "rs_s%d_", i);
        addf(d->b, "layout(set = %d, binding = %d) uniform %s %s%s;", RSV_SET_TEXTURES, k,
             strcmp(type, "sampler1D") ? type : "sampler2D", element, renamed(name));
    }
}
// "name[1]" or "name[int(1.0)]" at P, name an array of samplers: past it, with the element in *I. Else NULL.
static const char *sampler_element(const rsv_spirv *s, const char *name, const char *p, int *i) {
    int n = 0;
    for (int k = 0; k < s->n_samplers; k++)
        n += !strcmp(s->samplers[k], name);
    p = skip_space(p);
    if (!n || *p != '[')
        return NULL;
    while (*p && *p != ']' && !isdigit((unsigned char)*p))
        p++;
    *i = atoi(p);
    while (*p && *p != ']')
        p++;
    return *p && *i < n ? p + 1 : NULL;
}

bool rsv_cuts;

char *rsv_glsl(const char *src, bool fragment, const rsv_places *places, rsv_spirv *out, char **err) {
    sbuf b = {0};
    decl d = {.b = &b, .places = places, .out = out, .fragment = fragment};
    addf(&b, "#version 450\n");
    if (fragment) {
        addf(&b,
             "layout(constant_id = %d) const int rs_alpha = 7;\n"
             "layout(push_constant) uniform rs_push { float rs_alpha_ref; };\n"
             "layout(location = 0) out vec4 rs_FragColor;\n",
             RSV_SPEC_ALPHA);
        if (rsv_cuts)
            addf(&b, "layout(constant_id = %d) const int rs_cut = 0;\n", RSV_SPEC_CUT);
    } else {
        // The same vertices through two programs land on the same depth: surfaces are drawn again with less-or-equal
        addf(&b,
             "invariant gl_Position;\n"
             "layout(constant_id = %d) const uint rs_whole_lo = 0u;\n"
             "layout(constant_id = %d) const uint rs_whole_hi = 0u;\n"
             "layout(constant_id = %d) const uint rs_sizes = 0xffffffffu;\n"
             "vec4 rs_most(uint k, uint n) {\n"  // (what the attribute doesn't give, 0 and 1, stays as it is)
             "  float m = k == 1u ? 255.0 : k == 2u ? 127.0 : k == 3u ? 65535.0 : 32767.0;\n"
             "  return vec4(m, n > 0u ? m : 1.0, n > 1u ? m : 1.0, n > 2u ? m : 1.0);\n}\n",
             RSV_SPEC_WHOLE_LO, RSV_SPEC_WHOLE_HI, RSV_SPEC_SIZES);
    }
    if (strstr(src, "texture1D"))
        addf(&b, "vec4 rs_texture1D(sampler2D s, float x) { return texture(s, vec2(x, 0.5)); }\n");
    put_ahead(&d, src);
    const char *p = src;
    int line_start = 1, depth = 0;
    while (*p && !d.wrong) {
        if (line_start && *p == '#' && (!strncmp(p, "#version", 8) || !strncmp(p, "#extension", 10))) {
            while (*p && *p != '\n')
                p++;
            continue;
        }
        if (p[0] == '/' && (p[1] == '/' || p[1] == '*')) {  // (comments go)
            p = skip_space(p);
            add(&b, " ", 1);
            continue;
        }
        if (isalpha((unsigned char)*p) || *p == '_') {
            char w[64], next[80];
            const char *e = p;
            while (isalnum((unsigned char)*e) || *e == '_')
                e++;
            size_t n = (size_t)(e - p);
            word(p, w, sizeof w);
            const char *to = NULL;
            line_start = 0;
            out->discards |= !strcmp(w, "discard");
            if (depth == 0 && !strcmp(w, "attribute") && !fragment) {
                p = declaration(e, one_attribute, &d);
                continue;
            }
            if (depth == 0 && !strcmp(w, "varying")) {
                p = declaration(e, put_varying, &d);
                continue;
            }
            if (depth == 0 && !strcmp(w, "uniform")) {  // (all but the samplers are in the block already)
                type_word(e, next, sizeof next);
                p = declaration(e, strncmp(next, "sampler", 7) ? NULL : one_sampler, &d);
                continue;
            }
            if (depth == 0 && !strcmp(w, "main"))
                to = "rs_main";
            else if (!strcmp(w, "gl_FragData")) {
                while (*e && *e != ']')
                    e++;  // (one output: the games draw to one target)
                if (*e)
                    e++;
                to = "rs_FragColor";
            }
            int element;
            const char *after = sampler_element(out, w, e, &element);
            if (after) {
                addf(&b, "rs_s%d_%s", element, renamed(w));
                p = after;
                continue;
            }
            if (!to && !fragment && builtin(w) >= 0)
                to = attrib_word(next, sizeof next, w);
            if (!to && n < sizeof w && (to = renamed(w)) == w)
                to = NULL;
            if (to)
                add(&b, to, strlen(to));
            else
                add(&b, p, n);
            p = e;
            continue;
        }
        if (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char)p[1]))) {  // (a number: 1e5 is no word)
            const char *e = p;
            while (isalnum((unsigned char)*e) || *e == '.' ||
                   ((*e == '+' || *e == '-') && (e[-1] == 'e' || e[-1] == 'E')))
                e++;
            add(&b, p, (size_t)(e - p));
            p = e;
            line_start = 0;
            continue;
        }
        depth += *p == '{' ? 1 : *p == '}' ? -1 : 0;
        if (*p == '\n')
            line_start = 1;
        else if (!isspace((unsigned char)*p))
            line_start = 0;
        add(&b, p++, 1);
    }
    if (d.wrong) {
        *err = strdup(d.wrong);
        free(b.p);
        return NULL;
    }
    if (fragment) {
        addf(&b, "\nvoid main() {\n  rs_main();\n");
        // (the most a colour can be, 64, is far past any light of the games': it keeps an infinity from spreading)
        if (rsv_cuts)
            addf(&b, "  if (rs_cut != 0)\n"
                     "    rs_FragColor = vec4(min(max(rs_FragColor.rgb, 0.0), rs_cut == 1 ? 1.0 : 64.0),\n"
                     "                        clamp(rs_FragColor.a, 0.0, 1.0));\n");
        addf(&b, "  if (rs_alpha != 7) {\n"
                 "    float a = rs_FragColor.a, r = rs_alpha_ref;\n"
                 "    if (!(rs_alpha == 1 ? a < r : rs_alpha == 2 ? a == r : rs_alpha == 3 ? a <= r :\n"
                 "          rs_alpha == 4 ? a > r : rs_alpha == 5 ? a != r : rs_alpha == 6 && a >= r)) discard;\n"
                 "  }\n}\n");
    } else {
        addf(&b, "\nvoid main() {\n");
        for (int i = 0; i < out->n_attribs; i++) {
            const char *half = i < 8 ? "lo" : "hi";
            int at = i % 8 * 4;
            char w[80];
            addf(&b,
                 "  %s = (rs_whole_%s >> %d & 15u) == 0u ? rs_a%d\n"
                 "    : roundEven(rs_a%d * rs_most(rs_whole_%s >> %d & 15u, rs_sizes >> %d & 3u).%s);\n",
                 attrib_word(w, sizeof w, out->attribs[i]), half, at, i, i, half, at, 2 * i, d.parts[i]);
        }
        addf(&b, "  rs_main();\n  gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5;\n}\n");
    }
    return b.p;
}

void rsv_spirv_free(rsv_spirv *s) {
    if (!s)
        return;
    for (int i = 0; i < s->n_attribs; i++)
        free(s->attribs[i]);
    for (int i = 0; i < s->n_samplers; i++)
        free(s->samplers[i]);
    for (int i = 0; i < s->n_uniforms; i++)
        free(s->uniforms[i].name);
    free(s->uniforms);
    free(s->code);
    free(s);
}
