// The mathematics of an HDR picture (RS_HDR; not in the original), for every edition: how a game's picture, made for
// an ordinary screen, or kept above white where its lights add up, is spread into the room an HDR screen has over
// white, and how it is encoded for the screen. Linux uses it so far (linux/src/hdr.c, linux/gl/picture_gl.c).
//
// The formulas are written once (RSP_HDR_FORMULAS), and are C here and GLSL in a shader (RSP_HDR_GLSL): a test holds
// the C to known values, and the shader's to the C (shims/platform/test/rsp_hdr_test.c, linux/test/hdr_gl_test.c).
//
// The picture's values are the game's own, as it writes them for an ordinary screen (0 to 1, and above 1 where they
// are kept): their light is value^2.2, 1 is ordinary white, and a colour's three channels are always scaled together,
// by its largest one, so that its hue stays. Two steps:
//
//   the lift, on the game's stage alone, before its highway, text and menus are drawn over it: what is near white or
//   above it gets up to `top` times its light. A picture for an ordinary screen has its lamps and its white walls at
//   the same value, so a wide mean of the picture around a pixel holds the lift back where all of it is bright.
//
//   the end, on the finished frame: up to ordinary white nothing changes; above it the light nears the screen's peak
//   and never passes it.
//
// The curves are this project's. The rest is published: PQ, the transfer function of HDR10, is SMPTE ST 2084; the
// matrix from an ordinary screen's colours to BT.2020's is ITU-R BT.2087's; 203 nits (cd/m²), what PQ's signal has for
// white, is ITU-R BT.2408's; the dither's pattern is Jimenez's interleaved gradient noise (SIGGRAPH 2014).
#ifndef RSP_HDR_H
#define RSP_HDR_H

// clang-format off
#define RSP_HDR_FORMULAS                                                                                              \
  /* light in nits as PQ's signal, 0 to 1 for 0 to 10,000, and back */                                                \
  RSP_FN float rsp_pq_encode(float nits) {                                                                            \
    float y = rsp_pow(rsp_clamp(nits / 10000.0, 0.0, 1.0), 0.1593017578125);                                          \
    return rsp_pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), 78.84375);                                     \
  }                                                                                                                   \
  RSP_FN float rsp_pq_decode(float e) {                                                                               \
    float p = rsp_pow(rsp_clamp(e, 0.0, 1.0), 1.0 / 78.84375);                                                        \
    return 10000.0 * rsp_pow(rsp_max(p - 0.8359375, 0.0) / (18.8515625 - 18.6875 * p), 1.0 / 0.1593017578125);        \
  }                                                                                                                   \
  /* 0 at FROM and below, 1 at TO and above, level at both ends */                                                    \
  RSP_FN float rsp_hdr_step(float from, float to, float v) {                                                          \
    float t = rsp_clamp((v - from) / (to - from), 0.0, 1.0);                                                          \
    return t * t * (3.0 - 2.0 * t);                                                                                   \
  }                                                                                                                   \
  /* the most the lift gives, for a screen with ROOM times white: at most 2.5. More than there is where the room is */ \
  /* small: the end takes it down to three quarters of it, and a lamp still tells from white on a dim projector */    \
  RSP_FN float rsp_hdr_top(float room) { return rsp_clamp(1.0 + 1.4 * (room - 1.0), 1.0, 2.5); }                      \
  /* the lift: how many times the light of a pixel whose largest channel is V, in a part of the picture with MEAN */  \
  RSP_FN float rsp_hdr_lift(float v, float mean, float top) {                                                         \
    return 1.0 + (top - 1.0) * rsp_hdr_step(0.6, 1.0, v) * (1.0 - rsp_hdr_step(0.35, 0.7, mean));                     \
  }                                                                                                                   \
  /* the end: the light M (1: ordinary white) on a screen with ROOM times white */                                    \
  RSP_FN float rsp_hdr_end(float m, float room) {                                                                     \
    float r = rsp_max(room - 1.0, 0.0001);                                                                            \
    return m > 1.0 ? 1.0 + r * (1.0 - rsp_exp(-(m - 1.0) / r)) : m;                                                   \
  }                                                                                                                   \
  /* the dither at a pixel, -0.5 to 0.5, 0 in the mean */                                                             \
  RSP_FN float rsp_hdr_noise(float x, float y) {                                                                      \
    return rsp_fract(52.9829189 * rsp_fract(0.06711056 * x + 0.00583715 * y)) - 0.5;                                  \
  }
// clang-format on

#define RSP_HDR_STRING_(...) #__VA_ARGS__
#define RSP_HDR_STRING(...) RSP_HDR_STRING_(__VA_ARGS__)

// The formulas for a shader, after its #version line
#define RSP_HDR_GLSL                                                                                              \
  "#define RSP_FN\n#define rsp_pow pow\n#define rsp_exp exp\n#define rsp_max max\n#define rsp_clamp clamp\n"       \
  "#define rsp_fract fract\n" RSP_HDR_STRING(RSP_HDR_FORMULAS) "\n"                                                 \
  "float rsp_most(vec3 c) { return max(c.r, max(c.g, c.b)); }\n"

// --- the shaders (GLSL 1.20; v_uv is 0 to 1 over the frame) ---

// The wide mean, in a few draws down to six rows of pixels: each pixel the mean of the part of u_frame it covers
// (u_step: a quarter of that part, in u_frame's coordinates; with 16 bilinear samples, 8 x 8 pixels of it exactly). The
// first takes each pixel's largest channel, at most white (u_first 1), the others the mean of that.
#define RSP_HDR_MEAN_FS                                                                                            \
  "#version 120\n" RSP_HDR_GLSL                                                                                    \
  "uniform sampler2D u_frame;\n"                                                                                   \
  "uniform vec2 u_step;\n"                                                                                         \
  "uniform float u_first;\n"                                                                                       \
  "varying vec2 v_uv;\n"                                                                                           \
  "void main() {\n"                                                                                                \
  "  float sum = 0.0;\n"                                                                                           \
  "  for (int y = 0; y < 4; y++)\n"                                                                                \
  "    for (int x = 0; x < 4; x++) {\n"                                                                            \
  "      vec3 c = texture2D(u_frame, v_uv + u_step * (vec2(float(x), float(y)) - 1.5)).rgb;\n"                    \
  "      sum += u_first > 0.5 ? clamp(rsp_most(c), 0.0, 1.0) : c.r;\n"                                             \
  "    }\n"                                                                                                        \
  "  gl_FragColor = vec4(vec3(sum / 16.0), 1.0);\n"                                                                \
  "}\n"

// The lift: u_frame the stage as the game finished it, u_mean the wide mean (u_mean_size its size in pixels, sampled
// with a B-spline's weights in four bilinear samples, so that no edge of its pixels shows), u_top rsp_hdr_top's,
// u_noise the stage's step between two values (1/255 where it was drawn in 8 bits, whose steps the lift makes larger; 0
// where it was not).
#define RSP_HDR_LIFT_FS                                                                                            \
  "#version 120\n" RSP_HDR_GLSL                                                                                    \
  "uniform sampler2D u_frame, u_mean;\n"                                                                           \
  "uniform vec2 u_mean_size;\n"                                                                                    \
  "uniform float u_top, u_noise;\n"                                                                                \
  "varying vec2 v_uv;\n"                                                                                           \
  "float wide_mean() {\n"                                                                                          \
  "  vec2 p = v_uv * u_mean_size - 0.5, i = floor(p), f = p - i;\n"                                                \
  "  vec2 w0 = (1.0 - f) * (1.0 - f) * (1.0 - f) / 6.0, w3 = f * f * f / 6.0;\n"                                   \
  "  vec2 w1 = (4.0 - 6.0 * f * f + 3.0 * f * f * f) / 6.0, w2 = 1.0 - w0 - w1 - w3;\n"                            \
  "  vec2 a = w0 + w1, b = w2 + w3;\n"                                                                             \
  "  vec2 ta = (i - 0.5 + w1 / a) / u_mean_size, tb = (i + 1.5 + w3 / b) / u_mean_size;\n"                         \
  "  return a.y * (a.x * texture2D(u_mean, ta).r + b.x * texture2D(u_mean, vec2(tb.x, ta.y)).r)\n"                 \
  "       + b.y * (a.x * texture2D(u_mean, vec2(ta.x, tb.y)).r + b.x * texture2D(u_mean, tb).r);\n"                \
  "}\n"                                                                                                            \
  "void main() {\n"                                                                                                \
  "  vec4 s = texture2D(u_frame, v_uv);\n"                                                                         \
  "  vec3 c = max(s.rgb, 0.0);\n"                                                                                  \
  "  float v = rsp_most(c);\n"                                                                                     \
  "  c = max(c + rsp_hdr_noise(gl_FragCoord.x, gl_FragCoord.y) * u_noise * rsp_hdr_step(0.6, 0.65, v), 0.0);\n"     \
  "  float gain = rsp_hdr_lift(rsp_most(c), wide_mean(), u_top);\n"                                                \
  "  gl_FragColor = vec4(c * pow(gain, 1.0 / 2.2), clamp(s.a, 0.0, 1.0));\n"                                       \
  "}\n"

// The end: u_frame the finished frame; u_room rsp_hdr_plan's; u_kind how the window's values are read (RSP_HDR_...);
// u_scale: with PQ, ordinary white in the signal's nits; with a gamma, ordinary white over the most the window can say;
// u_step the step between two of the window's values (1/255, 1/1023, 0 for a float one's).
enum { RSP_HDR_ORDINARY, RSP_HDR_PQ, RSP_HDR_GAMMA };
#define RSP_HDR_END_FS                                                                                             \
  "#version 120\n" RSP_HDR_GLSL                                                                                    \
  "uniform sampler2D u_frame;\n"                                                                                   \
  "uniform float u_room, u_scale, u_step, u_kind;\n"                                                               \
  "varying vec2 v_uv;\n"                                                                                           \
  "void main() {\n"                                                                                                \
  "  vec3 c = max(texture2D(u_frame, v_uv).rgb, 0.0);\n"                                                           \
  "  if (u_kind < 0.5) c = min(c, 1.0);\n"                                                                         \
  "  else {\n"                                                                                                     \
  "    vec3 l = pow(c, vec3(2.2));\n"                                                                              \
  "    float m = rsp_most(l);\n"                                                                                   \
  "    if (m > 1.0) l *= rsp_hdr_end(m, u_room) / m;\n"                                                            \
  "    if (u_kind < 1.5) {\n"                                                                                      \
  "      l = vec3(dot(l, vec3(0.627404, 0.329283, 0.043313)), dot(l, vec3(0.069097, 0.919540, 0.011362)),\n"       \
  "               dot(l, vec3(0.016391, 0.088013, 0.895595))) * u_scale;\n"                                        \
  "      c = vec3(rsp_pq_encode(l.r), rsp_pq_encode(l.g), rsp_pq_encode(l.b));\n"                                  \
  "    } else {\n"                                                                                                 \
  "      c = pow(min(l * u_scale, 1.0), vec3(1.0 / 2.2));\n"                                                       \
  "    }\n"                                                                                                        \
  "  }\n"                                                                                                          \
  "  c += rsp_hdr_noise(gl_FragCoord.x, gl_FragCoord.y) * u_step;\n"                                               \
  "  gl_FragColor = vec4(clamp(c, 0.0, 1.0), 1.0);\n"                                                              \
  "}\n"

// --- C ---
#include <math.h>

#define RSP_FN static inline __attribute__((unused))
#define rsp_pow(a, b) powf((float)(a), (float)(b))
#define rsp_exp(a) expf((float)(a))
static inline float rsp_max(float a, float b) { return a > b ? a : b; }
static inline float rsp_clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float rsp_fract(float v) { return v - floorf(v); }
RSP_HDR_FORMULAS
#undef RSP_FN
#undef rsp_pow
#undef rsp_exp

// White in PQ's signal (nits): a desktop shows it as its own ordinary white
#define RSP_HDR_PQ_WHITE 203.0f

// A screen, as the desktop tells of it (nits, 0 where it doesn't), and what the player set (0: nothing)
typedef struct {
  float white;  // ordinary white, as the desktop shows an ordinary window's
  float peak;   // the most the screen shows
  int hdr;      // the desktop's alone: it drives the screen as an HDR one
} rsp_hdr_screen;

// Where the picture goes on it
typedef struct {
  int hdr;      // the screen shows more than white: else the ordinary picture is drawn, as the desktop has it
  float white;  // ordinary white, nits on the screen
  float peak;   // the brightest, nits on the screen
  float room;   // peak / white, 1 and up
  float top;    // the lift's
  float pq_white, pq_peak;  // both in PQ's signal, whose 203 nits the desktop shows as its own white
} rsp_hdr_plan;

// Whether a desktop's word on the screen's peak can be taken: some say PQ's whole range (10,000 nits), or nothing
static inline int rsp_hdr_peak_known(const rsp_hdr_screen *desk) {
  return desk->peak > 0 && desk->peak < 5000 && desk->white > 0;
}

// Without a word on the peak: what most HDR pictures are made for
#define RSP_HDR_PEAK_UNKNOWN 1000.0f

// A desktop can have HDR on and its own white as bright as the screen gets: KWin's is 200 nits and up, where a
// projector may show less at its brightest. There a white that the player set lower makes the room. On a screen that is
// not in HDR it doesn't: a white saved for the projector would darken the picture there.
static inline rsp_hdr_plan rsp_hdr_plan_for(const rsp_hdr_screen *desk, const rsp_hdr_screen *set) {
  rsp_hdr_plan p;
  float r = desk->white > 0 ? desk->white : RSP_HDR_PQ_WHITE;
  float least = desk->hdr && set->white > 0 && set->white < r ? set->white : r;
  int known = rsp_hdr_peak_known(desk);
  p.hdr = known ? desk->peak >= 1.1f * least : desk->peak > 0;
  p.white = p.hdr && set->white > 0 ? set->white : r;
  p.peak = p.hdr && set->peak > 0 ? set->peak : known ? desk->peak : RSP_HDR_PEAK_UNKNOWN;
  if (known && p.peak > desk->peak) p.peak = desk->peak;  // (the desktop would cut off, or darken all of it)
  if (known && p.white > desk->peak) p.white = desk->peak;
  if (p.peak < p.white) p.peak = p.white;
  p.room = p.peak / p.white;
  p.top = rsp_hdr_top(p.room);
  p.pq_white = p.white * RSP_HDR_PQ_WHITE / r;
  p.pq_peak = p.peak * RSP_HDR_PQ_WHITE / r;
  return p;
}

// The end's shader in C, for a pixel: its values V (the game's) as light on the screen in nits
static inline void rsp_hdr_nits(const float v[3], const rsp_hdr_plan *p, float nits[3]) {
  float m = 0;
  for (int k = 0; k < 3; k++) nits[k] = powf(rsp_max(v[k], 0), 2.2f), m = rsp_max(m, nits[k]);
  float s = m > 1 ? rsp_hdr_end(m, p->room) / m : 1;
  for (int k = 0; k < 3; k++) nits[k] *= s * p->white;
}

#endif
