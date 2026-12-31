// Every program of a shader corpus list (tools/metal/pair_shaders.py's and win-x86/shaders/lp_shaders.c's pairs.tsv)
// compiled and linked through libRSSystemGL.so (RS_GL_ES=1: as GLSL ES, gles_shader.c), plain and for the draw state
// (the alpha test; attributes in BGRA order).
//
//   glescorpus LIBRSSYSTEMGL PAIRS.tsv [ROOT] [--write DIR]   DIR: the converted sources, <n>.vert and .frag, and <n>b
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>
#include "../gles.h"

static void *lib;
static void *(*find)(const char *);
#define F(n) __typeof__(n) *p_##n = (__typeof__(p_##n))find(#n)

static char *slurp(const char *root, const char *name) {
  char path[4096];
  snprintf(path, sizeof path, "%s/%s", root, name);
  FILE *f = fopen(*name == '/' ? name : path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  rewind(f);
  char *s = calloc(1, (size_t)n + 1);
  if (fread(s, 1, (size_t)n, f) != (size_t)n) s[0] = 0;
  fclose(f);
  return s;
}
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

int main(int argc, char **argv) {
  lib = dlopen(argv[1], RTLD_NOW);
  if (!lib) return fprintf(stderr, "%s\n", dlerror()), 2;
  find = (void *(*)(const char *))dlsym(lib, "rs_system_gl_find");
  char *(*convert)(const char *, int, const rs_gles_variant *) =
      (char *(*)(const char *, int, const rs_gles_variant *))dlsym(lib, "rs_gles_convert");
  int (*choose)(const int *, void **, int *) = (int (*)(const int *, void **, int *))dlsym(lib, "CGLChoosePixelFormat");
  int (*create)(void *, void *, void **) = (int (*)(void *, void *, void **))dlsym(lib, "CGLCreateContext");
  int (*current)(void *) = (int (*)(void *))dlsym(lib, "CGLSetCurrentContext");
  const char *root = argc > 3 && argv[3][0] != '-' ? argv[3] : ".", *dir = NULL;
  for (int i = 2; i < argc - 1; i++)
    if (!strcmp(argv[i], "--write")) dir = argv[i + 1];
  void *pf, *ctx;
  int n, none = 0;
  if (choose(&none, &pf, &n) || create(pf, NULL, &ctx) || current(ctx)) return fprintf(stderr, "no context\n"), 2;
  F(glCreateShader); F(glShaderSource); F(glCompileShader); F(glGetShaderiv); F(glGetShaderInfoLog); F(glCreateProgram);
  F(glAttachShader); F(glLinkProgram); F(glGetProgramiv); F(glGetProgramInfoLog); F(glDeleteShader); F(glDeleteProgram);
  F(glBindAttribLocation); F(glGetError); F(glUseProgram); F(glEnable); F(glAlphaFunc); F(glDrawArrays);
  FILE *f = fopen(argv[2], "r");
  char line[8192];
  int total = 0, bad = 0, bad_alpha = 0, written = 0, shown = 0;
  double t0 = now();
  (void)p_glGetShaderInfoLog;
  while (f && fgets(line, sizeof line, f)) {
    char *v = strtok(line, "\t\n"), *fr = strtok(NULL, "\t\n"), *bind = strtok(NULL, "\t\n");
    if (!v || !fr) continue;
    char *src[2] = {slurp(root, v), slurp(root, fr)};
    if (!src[0] || !src[1]) return fprintf(stderr, "no %s\n", v), 2;
    total++;
    GLuint p = p_glCreateProgram(), s[2];
    for (int k = 0; k < 2; k++) {
      s[k] = p_glCreateShader(k ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
      const GLchar *one = src[k];
      p_glShaderSource(s[k], 1, &one, NULL);
      p_glCompileShader(s[k]);
      GLint ok = 0;
      p_glGetShaderiv(s[k], GL_COMPILE_STATUS, &ok);
      if (!ok && shown++ < 20) {
        char log[500] = "";
        p_glGetShaderInfoLog(s[k], sizeof log, NULL, log);
        printf("%s: %s\n", k ? fr : v, log);
      }
      p_glAttachShader(p, s[k]);
    }
    for (char *b = bind ? strtok(bind, ",\n") : NULL; b; b = strtok(NULL, ",\n")) {
      char *eq = strchr(b, '=');
      if (eq) *eq = 0, p_glBindAttribLocation(p, (GLuint)atoi(eq + 1), b);
    }
    p_glLinkProgram(p);
    GLint ok = 0;
    p_glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
      bad++;
      char log[500] = "";
      p_glGetProgramInfoLog(p, sizeof log, NULL, log);
      if (shown++ < 20) printf("%s + %s: %s\n", v, fr, log);
    } else if (convert && getenv("RS_GL_ES")) {  // the alpha test's program: made at a draw
      p_glUseProgram(p);
      p_glEnable(GL_ALPHA_TEST);
      p_glAlphaFunc(GL_GEQUAL, 0.5f);
      p_glDrawArrays(GL_TRIANGLES, 0, 0);
      p_glUseProgram(0);
    }
    if (dir &&
        convert) {  // as they are, and (b) for a draw with the alpha test, a LOD bias and every attribute in BGRA order
      char names[2048] = "";
      for (const char *q = src[0]; (q = strstr(q, "attribute ")); q++) {
        char name[64];
        if (sscanf(q, "attribute vec4 %63[A-Za-z0-9_]", name) == 1 && strlen(names) + 66 < sizeof names)
          strcat(strcat(names, name), " ");
      }
      const rs_gles_variant how = {GL_GREATER, 1, names};
      for (int k = 0; k < 4; k++) {
        char path[4096], *es = convert(src[k & 1], k & 1, k > 1 ? &how : NULL);
        snprintf(path, sizeof path, "%s/%05d%s.%s", dir, written, k > 1 ? "b" : "", k & 1 ? "frag" : "vert");
        FILE *o = fopen(path, "w");
        if (o) fputs(es, o), fclose(o);
        free(es);
      }
      written++;
    }
    p_glDeleteShader(s[0]), p_glDeleteShader(s[1]);
    p_glDeleteProgram(p);
    free(src[0]), free(src[1]);
  }
  GLenum e = p_glGetError();
  printf("%d programs, %d do not link, %d without the alpha test's; error 0x%x; %.1f s\n", total, bad, bad_alpha, e,
         now() - t0);
  return bad != 0;
}
