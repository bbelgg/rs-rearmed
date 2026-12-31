// Vulkan core: does a draw write every pixel of its target? Then what was there needn't be loaded (vk_rules.c).
//
// OpenGL can't be asked. The draws that do it are all alike: two triangles, or one large one, through a vertex shader that
// takes the position from a few constants. So the shader's text is worked through here, on the processor, for each of
// the at most six vertices: its assignments one after the other, with the numbers, swizzles and the handful of
// functions such a position is made of. Whatever isn't among those makes its result unknown, and a position that
// depends on something unknown is one nobody relies on. The answer is remembered by everything it came from: the first
// time through the text notes which constants and which inputs those are, as others may change with every frame.
#include "vk_internal.h"

#include <ctype.h>
#include <locale.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { RSM_COVER_MOST = 6, RSM_NAMES = 48, RSM_READS = 64 };

// --- The shader's text, for one vertex ------------------------------------------------------------------------
typedef struct {
    float v[4];
    int n;           // how many of them: 1 to 4
    unsigned known;  // a bit for each
    uint64_t from;   // the constants it comes from: bits of rsm_eval::reads
    uint16_t in;     // the inputs
} rsm_val;
typedef struct {
    const RSMProgram *p;
    const float (*attr)[4];  // by the place in the program
    const char *at;
    bool wrong;  // something this knows nothing of: the text can't be followed any further
    bool any;    // which constants are read depends on others: it may be any of them
    int n_reads;
    rsm_const reads[RSM_READS];
    int n;
    struct {
        const char *name;
        size_t len;
        int index;
        rsm_val v;
    } names[RSM_NAMES];
} rsm_eval;

static rsm_val rsm_nothing(int n) { return (rsm_val){.n = n}; }
static void rsm_space(rsm_eval *e) {
    while (isspace((unsigned char)*e->at) || (e->at[0] == '/' && e->at[1] == '/')) {
        if (*e->at == '/')
            while (*e->at && *e->at != '\n')
                e->at++;
        else
            e->at++;
    }
}
static bool rsm_is(rsm_eval *e, char c) {
    rsm_space(e);
    if (*e->at != c)
        return false;
    e->at++;
    return true;
}
static size_t rsm_word(rsm_eval *e, const char **w) {
    rsm_space(e);
    *w = e->at;
    if (!isalpha((unsigned char)*e->at) && *e->at != '_')
        return 0;
    while (isalnum((unsigned char)*e->at) || *e->at == '_')
        e->at++;
    return (size_t)(e->at - *w);
}
static bool rsm_named(const char *w, size_t n, const char *name) { return strlen(name) == n && !memcmp(w, name, n); }
static int rsm_width(const char *w, size_t n) {  // of a type; 0: none this knows
    static const char *const t[] = {"float", "vec2", "vec3", "vec4"};
    for (int i = 0; i < 4; i++)
        if (rsm_named(w, n, t[i]))
            return i + 1;
    return 0;
}
static int rsm_swizzle_of(char c) {
    const char *set = "xyzwrgbastpq", *s = c ? strchr(set, c) : NULL;
    return s ? (int)((s - set) & 3) : -1;
}

static rsm_val rsm_expr(rsm_eval *e);

static rsm_val rsm_named_value(rsm_eval *e, const char *w, size_t n, int index) {
    for (int i = 0; i < e->n; i++)
        if (e->names[i].len == n && e->names[i].index == index && !memcmp(e->names[i].name, w, n))
            return e->names[i].v;
    const RSMProgram *p = e->p;
    const rsv_spirv *r = p->vs->refl;
    for (int i = 0; i < r->n_attribs; i++)
        if (rsm_named(w, n, r->attribs[i])) {
            rsm_val v = {.n = r->attrib_parts[i], .known = 15, .in = (uint16_t)(1u << i)};
            memcpy(v.v, e->attr[i], sizeof v.v);
            return v;
        }
    for (int i = 0; i < r->n_uniforms; i++)
        if (rsm_named(w, n, r->uniforms[i].name)) {
            const rsv_uniform *u = &r->uniforms[i];
            int c = u->type == GL_FLOAT        ? 1
                    : u->type == GL_FLOAT_VEC2 ? 2
                    : u->type == GL_FLOAT_VEC3 ? 3
                    : u->type == GL_FLOAT_VEC4 ? 4
                                               : 0;
            int at = u->offset + (index > 0 ? index : 0) * u->stride;
            if (!c || index >= u->array_size || at + 4 * c > p->vs_size)
                return rsm_nothing(4);
            int k = 0;
            while (k < e->n_reads && (e->reads[k].at != at || e->reads[k].bytes != 4 * c))
                k++;
            if (k == RSM_READS)
                e->any = true, k = 0;
            else if (k == e->n_reads)
                e->reads[e->n_reads++] = (rsm_const){at, 4 * c};
            rsm_val v = {.n = c, .known = 15, .from = 1ull << k};
            memcpy(v.v, p->vs_block + at, (size_t)c * 4);
            return v;
        }
    return rsm_nothing(4);
}

static rsm_val rsm_combine(rsm_val a, rsm_val b, char op) {
    rsm_val r = {.n = a.n > b.n ? a.n : b.n, .from = a.from | b.from, .in = a.in | b.in};
    for (int i = 0; i < r.n; i++) {
        int x = a.n == 1 ? 0 : i, y = b.n == 1 ? 0 : i;
        r.known |= (a.known >> x & b.known >> y & 1u) << i;
        r.v[i] = op == '+'   ? a.v[x] + b.v[y]
                 : op == '-' ? a.v[x] - b.v[y]
                 : op == '*' ? a.v[x] * b.v[y]
                             : a.v[x] / b.v[y];
    }
    return r;
}

static rsm_val rsm_call(rsm_eval *e, const char *w, size_t n) {  // past the opening bracket
    rsm_val a[4];
    int k = 0;
    if (!rsm_is(e, ')')) {
        do {
            rsm_val v = rsm_expr(e);
            if (k < 4)
                a[k] = v;
            k++;
        } while (!e->wrong && rsm_is(e, ','));
        if (!rsm_is(e, ')'))
            e->wrong = true;
    }
    if (e->wrong || !k || k > 4)
        return rsm_nothing(4);
    int to = rsm_width(w, n);
    if (to) {
        rsm_val r = {.n = to};
        for (int i = 0; i < k; i++)
            r.from |= a[i].from, r.in |= a[i].in;
        int o = 0;
        if (k == 1 && a[0].n == 1) {
            for (; o < to; o++)
                r.v[o] = a[0].v[0], r.known |= (a[0].known & 1u) << o;
            return r;
        }
        for (int i = 0; i < k; i++)
            for (int j = 0; j < a[i].n && o < to; j++, o++)
                r.v[o] = a[i].v[j], r.known |= (a[i].known >> j & 1u) << o;
        return r;
    }
    if (rsm_named(w, n, "int") && k == 1)
        return a[0].v[0] = truncf(a[0].v[0]), a[0];
    if (rsm_named(w, n, "dot") && k == 2) {
        rsm_val r = {.n = 1, .known = 1, .from = a[0].from | a[1].from, .in = a[0].in | a[1].in};
        for (int i = 0; i < a[0].n; i++) {
            r.v[0] += a[0].v[i] * a[1].v[i];
            r.known &= a[0].known >> i & a[1].known >> i;
        }
        return r;
    }
    if (rsm_named(w, n, "mix") && k == 3) {
        const rsm_val one = {{1}, 1, 1};
        return rsm_combine(rsm_combine(a[0], rsm_combine(one, a[2], '-'), '*'), rsm_combine(a[1], a[2], '*'), '+');
    }
    return rsm_nothing(4);
}

static rsm_val rsm_primary(rsm_eval *e) {
    rsm_space(e);
    rsm_val v;
    const char *w;
    size_t n;
    if (isdigit((unsigned char)*e->at) || (*e->at == '.' && isdigit((unsigned char)e->at[1]))) {
        static locale_t plain;  // (the point is a point, whatever language the program speaks)
        char *end;
        if (!plain && !(plain = newlocale(LC_ALL_MASK, "C", (locale_t)0)))
            abort();
        v = (rsm_val){.v = {strtof_l(e->at, &end, plain)}, .n = 1, .known = 1};
        e->at = end;
    } else if (rsm_is(e, '(')) {
        v = rsm_expr(e);
        e->wrong |= !rsm_is(e, ')');
    } else if (!(n = rsm_word(e, &w))) {
        e->wrong = true;
        return rsm_nothing(4);
    } else if (rsm_is(e, '(')) {
        v = rsm_call(e, w, n);
    } else {
        int index = -1;
        bool there = true;
        if (rsm_is(e, '[')) {
            rsm_val i = rsm_expr(e);
            e->wrong |= !rsm_is(e, ']');
            e->any |= i.from || i.in;
            there = i.known & 1 && i.v[0] >= 0 && i.v[0] < 4096;
            index = there ? (int)i.v[0] : 0;
        }
        v = there ? rsm_named_value(e, w, n, index) : rsm_nothing(4);
    }
    while (!e->wrong && rsm_is(e, '.')) {
        rsm_val s = {.n = 0, .from = v.from, .in = v.in};
        for (; s.n < 4 && rsm_swizzle_of(*e->at) >= 0; e->at++, s.n++) {
            int c = rsm_swizzle_of(*e->at);
            s.v[s.n] = v.v[c];
            s.known |= (v.known >> c & 1u) << s.n;
        }
        e->wrong |= !s.n || isalnum((unsigned char)*e->at);
        v = s;
    }
    return v;
}
static rsm_val rsm_unary(rsm_eval *e) {
    if (!rsm_is(e, '-'))
        return rsm_primary(e);
    rsm_val v = rsm_unary(e);
    for (int i = 0; i < 4; i++)
        v.v[i] = -v.v[i];
    return v;
}
static rsm_val rsm_expr(rsm_eval *e) {
    rsm_val sum = {.n = 0};
    for (char add = 0; !e->wrong;) {
        rsm_val v = rsm_unary(e);
        for (;;) {
            char op = rsm_is(e, '*') ? '*' : rsm_is(e, '/') ? '/' : 0;
            if (!op || e->wrong)
                break;
            v = rsm_combine(v, rsm_unary(e), op);
        }
        sum = add ? rsm_combine(sum, v, add) : v;
        add = rsm_is(e, '+') ? '+' : rsm_is(e, '-') ? '-' : 0;
        if (!add)
            return sum;
    }
    return rsm_nothing(4);
}

// gl_Position of one vertex, as OpenGL has it. false: it can't be told. FROM: also what it comes from
static bool rsm_position(const RSMProgram *p, const char *main, const float (*attr)[4], float out[4],
                         rsm_origin *from) {
    rsm_eval e = {.p = p, .attr = attr, .at = main};
    int pos = -1;
    while (!rsm_is(&e, '}')) {
        const char *w;
        size_t n = rsm_word(&e, &w);
        if (rsm_named(w, n, "const"))
            n = rsm_word(&e, &w);
        int width = rsm_width(w, n);
        if (width)
            n = rsm_word(&e, &w);
        if (!n || !*e.at)
            return false;  // (a block, a branch, the text's end)
        int index = -1, mask[4] = {0, 1, 2, 3}, k = 0;
        if (rsm_is(&e, '[')) {
            rsm_val i = rsm_expr(&e);
            if (e.wrong || !(i.known & 1) || !rsm_is(&e, ']'))
                return false;
            e.any |= i.from || i.in;
            index = (int)i.v[0];
        }
        if (width && rsm_is(&e, ';'))
            continue;
        if (rsm_is(&e, '.'))
            for (; k < 4 && rsm_swizzle_of(*e.at) >= 0; e.at++)
                mask[k++] = rsm_swizzle_of(*e.at);
        if (!rsm_is(&e, '='))
            return false;
        rsm_val v = rsm_expr(&e);
        if (e.wrong || !rsm_is(&e, ';'))
            return false;
        int i = 0;
        while (i < e.n && (e.names[i].len != n || e.names[i].index != index || memcmp(e.names[i].name, w, n)))
            i++;
        if (i == e.n) {
            if (e.n == RSM_NAMES)
                return false;
            e.names[e.n].name = w, e.names[e.n].len = n, e.names[e.n].index = index;
            e.names[e.n++].v = rsm_nothing(4);
        }
        rsm_val *to = &e.names[i].v;
        to->from = (k ? to->from : 0) | v.from;
        to->in = (k ? to->in : 0) | v.in;
        if (width)
            to->n = width;
        if (rsm_named(w, n, "gl_Position"))
            pos = i;
        for (int c = 0, m = k ? k : to->n; c < m; c++) {
            int from = v.n == 1 ? 0 : c;
            to->v[mask[c]] = v.v[from];
            to->known = (to->known & ~(1u << mask[c])) | (from < v.n ? v.known >> from & 1u : 0) << mask[c];
        }
    }
    if (pos < 0 || e.names[pos].v.known != 15)
        return false;
    memcpy(out, e.names[pos].v.v, 16);
    if (from) {
        from->n = e.any ? -1 : 0;
        from->in = e.any ? 0xFFFF : e.names[pos].v.in;
        for (int i = 0; i < e.n_reads && from->n >= 0; i++)
            if (e.names[pos].v.from >> i & 1) {
                if (from->n == RSM_ORIGINS)
                    from->n = -1;
                else
                    from->at[from->n++] = e.reads[i];
            }
    }
    return true;
}

// --- The triangles ---------------------------------------------------------------------------------------
// Three corners of a rectangle: which one is missing. POS: x and y over w; BOX: the least and the largest x and y
static int rsm_corner_missing(const float (*pos)[2], const uint8_t t[3], const float box[4]) {
    unsigned met = 0;
    for (int i = 0; i < 3; i++) {
        const float *c = pos[t[i]];
        int x = c[0] == box[0] ? 0 : c[0] == box[1] ? 1 : -1, y = c[1] == box[2] ? 0 : c[1] == box[3] ? 1 : -1;
        if (x < 0 || y < 0)
            return -1;
        met |= 1u << (x | y << 1);
    }
    for (int c = 0; c < 4; c++)
        if (met == (15u & ~(1u << c)))
            return c;
    return -1;
}

typedef struct {
    uint64_t prog;
    int w, h, n, n_tri;
    uint8_t tri[2][3];
    uint8_t cull;  // 0: none; else bit 0: the front, bit 1: the back, and bit 2: counter-clockwise is the front
    float attr[RSM_COVER_MOST][RSM_MAX_ATTRIBS][4];
} rsm_cover_q;

static bool rsm_covers_all(const RSMProgram *p, const char *main, const rsm_cover_q *q) {
    float pos[RSM_COVER_MOST][2], box[4] = {INFINITY, -INFINITY, INFINITY, -INFINITY};
    for (int i = 0; i < q->n; i++) {
        float c[4];
        if (!rsm_position(p, main, q->attr[i], c, NULL) || !(c[3] > 0) || !(c[2] >= -c[3]) || !(c[2] <= c[3]) ||
            !isfinite(c[3]))
            return false;
        pos[i][0] = c[0] / c[3], pos[i][1] = c[1] / c[3];
        if (!isfinite(pos[i][0]) || !isfinite(pos[i][1]))
            return false;
        for (int a = 0; a < 2; a++) {
            box[2 * a] = fminf(box[2 * a], pos[i][a]);
            box[2 * a + 1] = fmaxf(box[2 * a + 1], pos[i][a]);
        }
    }
    // (to a 64th of a pixel: with MSAA the samples lie close to the edge)
    const float x = 1 - 2.0f / 64 / (float)q->w, y = 1 - 2.0f / 64 / (float)q->h;
    float turn[2];
    for (int t = 0; t < q->n_tri; t++) {
        const float *a = pos[q->tri[t][0]], *b = pos[q->tri[t][1]], *c = pos[q->tri[t][2]];
        turn[t] = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
        const bool front = (turn[t] > 0) == (q->cull >> 2 & 1);
        if (!turn[t] || q->cull & (front ? 1 : 2))
            return false;
    }
    if (q->n_tri == 1) {  // one large enough to have all four corners in it
        for (int i = 0; i < 4; i++) {
            const float px = i & 1 ? x : -x, py = i & 2 ? y : -y;
            for (int s = 0; s < 3; s++) {
                const float *a = pos[q->tri[0][s]], *b = pos[q->tri[0][(s + 1) % 3]];
                if (((b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0])) * turn[0] < 0)
                    return false;
            }
        }
        return true;
    }
    int m0 = rsm_corner_missing(pos, q->tri[0], box), m1 = rsm_corner_missing(pos, q->tri[1], box);
    return box[0] <= -x && box[1] >= x && box[2] <= -y && box[3] >= y && m0 >= 0 && m1 >= 0 && (m0 ^ m1) == 3;
}

// The first draw of a pass, as rsm_draw has it. INDEX: the vertices, N of them. The state that lets pixels through
// (blending, the masks, the tests, scissor and viewport) is the caller's to look at.
bool rsm_covers(RSMContext *ctx, RSMProgram *p, GLenum mode, const uint32_t *index, int n) {
    static const uint8_t strip[2][3] = {{0, 1, 2}, {2, 1, 3}}, fan[2][3] = {{0, 1, 2}, {0, 2, 3}},
                         list[2][3] = {{0, 1, 2}, {3, 4, 5}};
    const char *src = NULL, *main;
    for (int i = 0; i < p->n_shaders; i++)
        if (p->shaders[i]->type == GL_VERTEX_SHADER && p->shaders[i]->text == p->text)  // (as it was linked)
            src = p->shaders[i]->source;
    if (!src || p->main < 0)
        return false;
    if (!p->main) {  // (once a link. The text has no branches here, so what it can't tell now it never can)
        static const float zero[RSM_MAX_ATTRIBS][4];
        float at[4];
        main = strstr(src, "#define") ? NULL : strstr(src, "void main()");
        main = main ? strchr(main, '{') : NULL;
        p->main = main && rsm_position(p, main + 1, zero, at, &p->origin) ? (int)(main - src) : -1;
        if (p->main < 0)
            return false;
    }
    main = src + p->main;
    rsm_cover_q q;
    memset(&q, 0, offsetof(rsm_cover_q, attr));
    q.n = n;
    switch (mode) {
    case GL_TRIANGLE_STRIP:
    case GL_QUAD_STRIP:
        memcpy(q.tri, strip, sizeof strip);
        q.n_tri = n - 2;
        break;
    case GL_TRIANGLE_FAN:
    case GL_POLYGON:
    case GL_QUADS:
        memcpy(q.tri, fan, sizeof fan);
        q.n_tri = n - 2;
        break;
    case GL_TRIANGLES:
        memcpy(q.tri, list, sizeof list);
        q.n_tri = n / 3;
        break;
    }
    if (n > RSM_COVER_MOST || q.n_tri < 1 || q.n_tri > 2 || (mode == GL_TRIANGLES && n % 3))
        return false;
    q.prog = p->uid;
    q.w = ctx->pass_w;
    q.h = ctx->pass_h;
    q.cull = ctx->cull ? (uint8_t)((ctx->cull_mode == GL_FRONT ? 1 : 2) | (ctx->front_face == GL_CCW) << 2) : 0;
    for (int a = 0; a < p->n_attribs; a++) {
        if (!(p->origin.in >> a & 1)) {
            for (int i = 0; i < n; i++)
                memset(q.attr[i][a], 0, sizeof q.attr[i][a]);
            continue;
        }
        const rsm_attrib *at = &ctx->vao->a[p->attrib_index[a]];
        const uint8_t *data = at->bo ? at->bo->data : NULL;
        for (int i = 0; i < n; i++) {
            float *v = q.attr[i][a];
            v[0] = v[1] = v[2] = 0, v[3] = 1;
            if (!at->enabled) {
                memcpy(v, ctx->vattr[p->attrib_index[a]], 16);
                continue;
            }
            size_t bytes = (size_t)(at->size < 5 ? at->size : 4) * 4;
            size_t o = (size_t)at->ptr + (size_t)index[i] * (at->stride ? (size_t)at->stride : bytes);
            if (at->type != GL_FLOAT || at->size > 4 || at->divisor ||
                (at->bo && (!data || o + bytes > at->bo->size)) || (!at->bo && !at->ptr))
                v[0] = v[1] = v[2] = v[3] = NAN;  // (a position with one of those is no number either)
            else
                memcpy(v, at->bo ? data + o : (const uint8_t *)o, bytes);
        }
    }
    uint64_t key = rsm_hash(&q, offsetof(rsm_cover_q, attr));
    if (p->origin.n < 0)
        key = key * 31 + rsm_hash(p->vs_block, (size_t)p->vs_size);
    for (int i = 0; i < p->origin.n; i++)
        key = key * 31 + rsm_hash(p->vs_block + p->origin.at[i].at, (size_t)p->origin.at[i].bytes);
    for (int i = 0; i < n && p->n_attribs; i++)
        key = key * 31 + rsm_hash(q.attr[i], (size_t)p->n_attribs * sizeof q.attr[i][0]);
    // (the last few answers, by program: a frame asks each the same again)
    for (int i = 0; i < RSM_ANSWERS; i++)
        if (p->covers[i].known && p->covers[i].key == key)
            return p->covers[i].yes;
    struct rsm_covered *known = &p->covers[p->cover_next++ % RSM_ANSWERS];
    *known = (struct rsm_covered){key, true, rsm_covers_all(p, main + 1, &q)};
    return known->yes;
}
