// The games' GLSL 1.20 as GLSL ES 3.x (gles.c). The three sources of it (Scaleform's, the Cg shim's and the Direct3D 9
// layer's) keep to a small part of the language, so this is a pass over the words, not a parser: the storage
// qualifiers, the outputs, the texture calls, and the draw state OpenGL ES has no fixed function for:
//   - the alpha test, a discard after main (only in the program a draw with the test on uses: a discard costs a phone's
//     GPU its early depth test)
//   - an attribute given in BGRA order (Direct3D's colours): its words read .bgra
//   - a texture's LOD bias: the texture calls' own
#include "gles.h"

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

static const struct { const char *from, *to;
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
    {"sampler1D", "sampler2D"},
    {"texture1D", "rs_texture1D"},
    {"gl_FragColor", "rs_FragColor"},
    // names GLSL ES keeps for itself and GLSL 1.20 leaves free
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
};

const char *rs_gles_es_name(const char *name) {
  for (size_t i = 14; i < sizeof k_words / sizeof *k_words; i++)
    if (!strcmp(k_words[i].from, name)) return k_words[i].to;
  return name;
}

static int in_list(const char *list, const char *w, size_t n) {  // LIST: "a b c "
  for (const char *p = list; p && *p;) {
    const char *e = strchr(p, ' ');
    size_t k = e ? (size_t)(e - p) : strlen(p);
    if (k == n && !memcmp(p, w, n)) return 1;
    p = e ? e + 1 : p + k;
  }
  return 0;
}

static int g_most;
void rs_gles_block_over(int most) { g_most = most; }
int rs_gles_block(const char *src, int most, char name[64]) {
  int total = 0, longest = 0;
  for (const char *q = src; most && (q = strstr(q, "uniform ")); q++) {
    char kind[32], n[64];
    int len = 1;
    if (sscanf(q, "uniform %31s %63[A-Za-z0-9_][%d]", kind, n, &len) < 2 || !strncmp(kind, "sampler", 7)) continue;
    total += (!strcmp(kind, "mat4") ? 4 : 1) * len;
    if (!strcmp(kind, "vec4") && len > longest) longest = len, memcpy(name, n, sizeof n);
  }
  return total > most ? longest : 0;
}

static const char *const k_func[8] = {"false", "a < r", "a == r", "a <= r", "a > r", "a != r", "a >= r", "true"};

__attribute__((visibility("default"))) char *rs_gles_convert(const char *src, int fragment, const rs_gles_variant *v) {
  sbuf b = {0};
  static int version;
  if (!version) {
    const char *e = getenv("RS_GL_ES_VERSION");  // 300, 310 (as asked) or 320
    version = e && atoi(e) >= 300 ? atoi(e) : 300;
  }
  addf(&b, "#version %d es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n"
           "precision highp samplerCube;\nprecision highp sampler3D;\n", version);
  // The same vertices through two programs (one of them made for the draw state, or a second pass) have to land on the
  // same depth, which OpenGL ES promises for this alone (RS_GL_ES_INVARIANT=0: to compare the pictures with desktop
  // OpenGL's, whose vertices then have the same last bits)
  const char *inv = getenv("RS_GL_ES_INVARIANT");
  if (!fragment && !(inv && *inv == '0')) addf(&b, "invariant gl_Position;\n");
  int alpha = v && fragment && v->alpha_func;
  if (fragment && strstr(src, "gl_Frag")) addf(&b, "layout(location = 0) out vec4 rs_FragColor;\n");
  if (alpha) addf(&b, "uniform highp float rs_alpha_ref;\n");
  if (strstr(src, "texture1D"))
    addf(&b, "vec4 rs_texture1D(sampler2D s, float x) { return texture(s, vec2(x, 0.5)); }\n");
  char block[64];
  int blocked = fragment ? 0 : rs_gles_block(src, g_most, block);
  if (blocked) addf(&b, "layout(std140) uniform rs_block { vec4 %s[%d]; };\n", block, blocked);
  const char *p = src;
  int line_start = 1, depth = 0, in_attribute = 0;
  int bias = v && fragment && v->bias, paren = 0, calls = 0;
  struct { char name[64]; int paren, args; } call[8];  // the texture calls the place read is in
  if (bias)  // a uniform for each sampler declared
    for (const char *q = src; (q = strstr(q, "uniform sampler")); q++) {
      char kind[32], name[64];
      if (sscanf(q, "uniform %31s %63[A-Za-z0-9_]", kind, name) == 2 && strcmp(kind, "sampler1D"))
        addf(&b, "uniform highp float rs_b_%s;\n", name);
    }
  while (*p) {
    // (nothing may stand before an #extension in OpenGL ES, and what 1.20 has extensions for is in 3.00)
    if (line_start && *p == '#' && (!strncmp(p, "#version", 8) || !strncmp(p, "#extension", 10))) {
      while (*p && *p != '\n') p++;
      continue;
    }
    if (p[0] == '/' && p[1] == '/') {  // (comments go)
      while (*p && *p != '\n') p++;
      continue;
    }
    if (p[0] == '/' && p[1] == '*') {
      const char *e = strstr(p + 2, "*/");
      p = e ? e + 2 : p + strlen(p);
      continue;
    }
    if (isalpha((unsigned char)*p) || *p == '_') {
      const char *e = p;
      while (isalnum((unsigned char)*e) || *e == '_') e++;
      size_t n = (size_t)(e - p);
      const char *to = NULL;
      line_start = 0;
      if (blocked && depth == 0 && n == 7 && !memcmp(p, "uniform", 7)) {  // (declared above)
        char kind[32], name[64];
        if (sscanf(p, "uniform %31s %63[A-Za-z0-9_]", kind, name) == 2 && !strcmp(name, block)) {
          while (*p && *p != ';') p++;
          if (*p) p++;  // (a ; alone outside a function is an error to some compilers)
          continue;
        }
      }
      if (depth == 0 && n == 9 && !memcmp(p, "attribute", 9)) to = "in", in_attribute = 1;
      else if (depth == 0 && n == 7 && !memcmp(p, "varying", 7)) to = fragment ? "in" : "out";
      else if (alpha && depth == 0 && n == 4 && !memcmp(p, "main", 4)) to = "rs_main";
      else if (n == 11 && !memcmp(p, "gl_FragData", 11)) {
        while (*e && *e != ']') e++;  // (one output: the games draw to one target)
        if (*e) e++;
        to = "rs_FragColor";
      }
      for (size_t i = 0; !to && i < sizeof k_words / sizeof *k_words; i++)
        if (strlen(k_words[i].from) == n && !memcmp(k_words[i].from, p, n) && !(n == 7 && *e == '('))
          to = k_words[i].to;
      if (to) add(&b, to, strlen(to));
      else add(&b, p, n);
      if (bias && calls < 8 && ((n == 9 && !memcmp(p, "texture2D", 9)) || (n == 11 && !memcmp(p, "textureCube", 11)) ||
                                (n == 13 && !memcmp(p, "texture2DProj", 13)))) {
        const char *q = e;
        while (isspace((unsigned char)*q)) q++;
        if (*q == '(' && sscanf(q, "( %63[A-Za-z0-9_]", call[calls].name) == 1)
          call[calls].paren = paren + 1, call[calls++].args = 1;
      }
      if (!fragment && v && v->bgra && !in_attribute && in_list(v->bgra, p, n)) add(&b, ".bgra", 5);
      p = e;
      continue;
    }
    if (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char)p[1]))) {  // (a number: 1e5 is no word)
      const char *e = p;
      while (isalnum((unsigned char)*e) || *e == '.' || ((*e == '+' || *e == '-') && (e[-1] == 'e' || e[-1] == 'E')))
        e++;
      add(&b, p, (size_t)(e - p));
      p = e;
      line_start = 0;
      continue;
    }
    if (*p == '(') paren++;
    if (*p == ',' && calls && call[calls - 1].paren == paren) call[calls - 1].args++;
    if (*p == ')') {
      if (calls && call[calls - 1].paren == paren)
        calls--, addf(&b, "%s rs_b_%s", call[calls].args > 2 ? " +" : ",", call[calls].name);
      paren--;
    }
    if (*p == '{') depth++;
    if (*p == '}') depth--;
    if (*p == ';') in_attribute = 0;
    if (*p == '\n') line_start = 1;
    else if (!isspace((unsigned char)*p)) line_start = 0;
    add(&b, p++, 1);
  }
  if (alpha)
    addf(&b, "\nvoid main() {\n  rs_main();\n  float a = rs_FragColor.a, r = rs_alpha_ref;\n  if (!(%s)) discard;\n}\n",
         k_func[(v->alpha_func - 0x200) & 7]);
  return b.p;
}
