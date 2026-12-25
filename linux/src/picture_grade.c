// A colour grade over the whole picture, for mods (Linux): the frame as shown, every pixel looked up in a colour cube
// a mod gives, after the game and the overlay have drawn it. It is what a Core Image colour cube filter on the
// window's layer does on the Mac (rearmed-mods' Sunlight), which the overlay API (rs_overlay.h) has no call for: its
// OpenGL code keeps to the calls the game itself makes, so that the Mac's Metal renderer covers it, and a 3D texture
// is not among them. This is the Linux shell's own, on Mesa, and touches nothing of the Mac's.
//
//   int rs_picture_grade(const float *cube, int size);
//
// cube: size x size x size RGBA floats, 0 to 1, red fastest, then green, then blue (CIColorCube's layout), in the
// values the game writes (sRGB, not linear light); NULL takes the grade away. size 2 to 64. Any thread; the cube is
// copied, and the frame after the call is the first with it. 0, or -1 for a size out of range.
//
// The shell calls rsl_picture_grade_run after the overlay, before a test's picture is saved and the frame is shown:
// the frame is copied to a texture (gl_pass.c) and drawn back through the cube, with the cube's corners at the
// colours' ends (the lookup at c * (n - 1) / n + 0.5 / n). The game's state it touches is read first and written
// back after, and frames without a grade touch none.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gl_pass.h"
#include "rsl.h"

// --- what a mod gives, from any thread ---
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static float *g_pending;    // a cube to upload (g_pending_size), or NULL
static int g_pending_size;  // 0 with g_pending NULL: take the grade away
static int g_pending_new;   // a change since the frame last looked
static int g_wanted;        // a grade is on (as the frame should be drawn)

int rs_picture_grade(const float *cube, int size) {
  if (cube && (size < 2 || size > 64)) return -1;
  float *copy = NULL;
  if (cube) {
    size_t n = (size_t)size * size * size * 4;
    copy = malloc(n * sizeof *copy);
    if (!copy) return -1;
    memcpy(copy, cube, n * sizeof *copy);
  }
  pthread_mutex_lock(&g_lock);
  free(g_pending);
  g_pending = copy, g_pending_size = cube ? size : 0, g_pending_new = 1, g_wanted = cube != NULL;
  pthread_mutex_unlock(&g_lock);
  return 0;
}

int rsl_picture_grade_take(float **cube, int *size) {
  pthread_mutex_lock(&g_lock);
  int changed = g_pending_new;
  *cube = g_pending, *size = g_pending_size;
  g_pending = NULL, g_pending_new = 0;
  pthread_mutex_unlock(&g_lock);
  return changed;
}

// --- on the frame's thread, with the context current ---
static int g_ready = -1;  // the program: -1 not made yet, 0 not to be had, 1 there
static GLuint g_program, g_cube_tex;
static GLint g_u_scale, g_u_offset;
static int g_cube_size;

static const char *k_fragment =
    "#version 120\n"
    "uniform sampler2D u_frame;\n"
    "uniform sampler3D u_cube;\n"
    "uniform float u_scale, u_offset;\n"
    "varying vec2 v_uv;\n"
    "void main() {\n"
    "  vec3 c = texture2D(u_frame, v_uv).rgb;\n"
    "  gl_FragColor = vec4(texture3D(u_cube, c * u_scale + u_offset).rgb, 1.0);\n"
    "}\n";

// The program and the cube's texture (with the game's state saved: this binds them)
static int set_up(void) {
  // (an HDR frame's colour above white, hdr.c: looked up at white, and as far above it as it was)
  if (!(g_program = rsl_gl_program_kept("picture grade", k_fragment, "texture3D(u_cube, c * u_scale + u_offset).rgb",
                                        "texture3D(u_cube, c / max(1.0, max(c.r, max(c.g, c.b))) * u_scale + u_offset)"
                                        ".rgb * max(1.0, max(c.r, max(c.g, c.b)))")))
    return 0;
  p_glUseProgram(g_program);
  p_glUniform1i(p_glGetUniformLocation(g_program, "u_frame"), RSL_UNIT_FRAME);
  p_glUniform1i(p_glGetUniformLocation(g_program, "u_cube"), RSL_UNIT_CUBE);
  g_u_scale = p_glGetUniformLocation(g_program, "u_scale");
  g_u_offset = p_glGetUniformLocation(g_program, "u_offset");
  p_glGenTextures(1, &g_cube_tex);
  return 1;
}

void rsl_picture_grade_run(int width, int height) {
  pthread_mutex_lock(&g_lock);
  int wanted = g_wanted, changed = g_pending_new;
  float *cube = g_pending;
  int size = g_pending_size;
  g_pending = NULL, g_pending_new = 0;
  pthread_mutex_unlock(&g_lock);
  if (!changed && (!wanted || !g_cube_size)) return;  // no grade: the frame is left alone
  if (g_ready < 0 && !rsl_gl_calls("picture grade")) g_ready = 0;
  if (!g_ready || width <= 0 || height <= 0) {
    free(cube);
    return;
  }
  rsl_gl_saved s;
  rsl_gl_save(&s);
  if (g_ready < 0) {
    g_ready = set_up();
    fprintf(stderr, "[rs-rearmed] picture grade: %s\n", g_ready ? "ready" : "not to be had: the frame is left alone");
    if (!g_ready) {
      rsl_gl_restore(&s);
      free(cube);
      return;
    }
  }
  if (changed) {
    if (cube) {
      p_glActiveTexture(GL_TEXTURE0 + RSL_UNIT_CUBE);
      p_glBindTexture(GL_TEXTURE_3D, g_cube_tex);
      p_glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      p_glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      p_glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      p_glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      p_glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
      p_glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA16F, size, size, size, 0, GL_RGBA, GL_FLOAT, cube);
      g_cube_size = size;
    } else {
      g_cube_size = 0;
    }
    free(cube);
  }
  if (g_cube_size) {
    rsl_gl_copy_frame(width, height, GL_NEAREST);
    p_glActiveTexture(GL_TEXTURE0 + RSL_UNIT_CUBE);
    p_glBindTexture(GL_TEXTURE_3D, g_cube_tex);
    p_glUseProgram(g_program);
    p_glUniform1f(g_u_scale, (float)(g_cube_size - 1) / (float)g_cube_size);
    p_glUniform1f(g_u_offset, 0.5f / (float)g_cube_size);
    rsl_gl_draw_over(width, height);
  }
  rsl_gl_restore(&s);
}
