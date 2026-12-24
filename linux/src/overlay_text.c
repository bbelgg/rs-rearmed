// The overlay's text on Linux (shims/platform/src/rsp_overlay_text.c), where Core Text draws it on the Mac: a string as an
// RGBA bitmap in its colour over a soft dark shadow, with the same padding, premultiplied, rows from the top. From
// rearmed-mods' linux/overlay.c.
//
// The font is the system's answer for "Helvetica Bold" (fontconfig: Nimbus Sans or Liberation Sans on most systems), and
// for a character it lacks a bold font that has it; a scalable font only, as a bitmap font has its own few sizes and
// glyphs one bit deep, which this does not draw. FreeType draws the glyphs from their outlines.
//
// Both libraries are found when the first string is drawn, so the program doesn't link with them: on a system without
// them the game and the mods run, and their text doesn't show, with one line in the log.
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *rsp_text_bitmap(const char *text, int px, uint32_t rgba, int *w, int *h);

#ifndef RSL_HAVE_TEXT  // built where FreeType's and fontconfig's headers are not

void *rsp_text_bitmap(const char *text, int px, uint32_t rgba, int *w, int *h) {
  (void)text, (void)px, (void)rgba, (void)w, (void)h;
  static int said;
  if (!said++) fprintf(stderr, "[overlay] this build draws no text (made without FreeType and fontconfig)\n");
  return NULL;
}

#else

#include <fontconfig/fontconfig.h>
#include <ft2build.h>
#include FT_FREETYPE_H

// The functions of the two libraries, by name
static struct {
  FT_Error (*Init_FreeType)(FT_Library *);
  FT_Error (*New_Face)(FT_Library, const char *, FT_Long, FT_Face *);
  FT_Error (*Done_Face)(FT_Face);
  FT_Error (*Set_Pixel_Sizes)(FT_Face, FT_UInt, FT_UInt);
  FT_UInt (*Get_Char_Index)(FT_Face, FT_ULong);
  FT_Error (*Load_Glyph)(FT_Face, FT_UInt, FT_Int32);
  FT_Error (*Get_Kerning)(FT_Face, FT_UInt, FT_UInt, FT_UInt, FT_Vector *);
} ft;
static struct {
  FcPattern *(*PatternCreate)(void);
  FcBool (*PatternAddString)(FcPattern *, const char *, const FcChar8 *);
  FcBool (*PatternAddInteger)(FcPattern *, const char *, int);
  FcBool (*PatternAddBool)(FcPattern *, const char *, FcBool);
  FcBool (*PatternAddCharSet)(FcPattern *, const char *, const FcCharSet *);
  FcBool (*ConfigSubstitute)(FcConfig *, FcPattern *, FcMatchKind);
  void (*DefaultSubstitute)(FcPattern *);
  FcPattern *(*FontMatch)(FcConfig *, FcPattern *, FcResult *);
  FcResult (*PatternGetString)(const FcPattern *, const char *, int, FcChar8 **);
  FcResult (*PatternGetInteger)(const FcPattern *, const char *, int, int *);
  void (*PatternDestroy)(FcPattern *);
  FcCharSet *(*CharSetCreate)(void);
  FcBool (*CharSetAddChar)(FcCharSet *, FcChar32);
  void (*CharSetDestroy)(FcCharSet *);
} fc;
static FT_Library g_library;
static int g_state;  // 0 not tried, 1 there, -1 not

static int find(void *lib, const char *prefix, const char *name, void *to) {
  char full[64];
  snprintf(full, sizeof full, "%s%s", prefix, name);
  return (*(void **)to = dlsym(lib, full)) != NULL;
}

static int libraries(void) {
  if (g_state) return g_state > 0;
  g_state = -1;
  void *f = dlopen("libfreetype.so.6", RTLD_NOW | RTLD_LOCAL), *c = dlopen("libfontconfig.so.1", RTLD_NOW | RTLD_LOCAL);
  int ok = f != NULL;
#define FT(name) ok = ok && find(f, "FT_", #name, &ft.name)
  FT(Init_FreeType), FT(New_Face), FT(Done_Face), FT(Set_Pixel_Sizes), FT(Get_Char_Index), FT(Load_Glyph), FT(Get_Kerning);
#undef FT
  if (c) {
    int all = 1;
#define FC(name) all = all && find(c, "Fc", #name, &fc.name)
    FC(PatternCreate), FC(PatternAddString), FC(PatternAddInteger), FC(PatternAddBool), FC(PatternAddCharSet);
    FC(ConfigSubstitute), FC(DefaultSubstitute), FC(FontMatch), FC(PatternGetString), FC(PatternGetInteger);
    FC(PatternDestroy), FC(CharSetCreate), FC(CharSetAddChar), FC(CharSetDestroy);
#undef FC
    if (!all) memset(&fc, 0, sizeof fc);
  }
  if (!ok || ft.Init_FreeType(&g_library)) {
    fprintf(stderr, "[overlay] no FreeType on this system (libfreetype.so.6): the mods' text doesn't show\n");
    return 0;
  }
  g_state = 1;
  return 1;
}

// The face in FILE at INDEX, or NULL where there is none or it is not scalable (a bitmap font: FT_Set_Pixel_Sizes
// refuses every size but its own few, and at those its glyphs are one bit deep, which are not drawn)
static FT_Face scalable_face(const char *file, int index) {
  FT_Face face;
  if (ft.New_Face(g_library, file, index, &face)) return NULL;
  if (FT_IS_SCALABLE(face)) return face;
  fprintf(stderr, "[overlay] %s is a bitmap font, not used\n", file);
  ft.Done_Face(face);
  return NULL;
}

// A bold face for Helvetica, or one that has the character WITH: the system's choice, or without fontconfig (or where
// its choice is a bitmap font) the first of a few usual files.
static FT_Face open_face(uint32_t with) {
  FT_Face face = NULL;
  if (fc.PatternCreate) {
    FcPattern *want = fc.PatternCreate();
    FcCharSet *set = with ? fc.CharSetCreate() : NULL;
    fc.PatternAddString(want, FC_FAMILY, (const FcChar8 *)"Helvetica");
    fc.PatternAddInteger(want, FC_WEIGHT, FC_WEIGHT_BOLD);
    fc.PatternAddBool(want, FC_SCALABLE, FcTrue);  // (it counts for more than the family in fontconfig's match)
    if (set) {
      fc.CharSetAddChar(set, with);
      fc.PatternAddCharSet(want, FC_CHARSET, set);
    }
    fc.ConfigSubstitute(NULL, want, FcMatchPattern);
    fc.DefaultSubstitute(want);
    FcResult result;
    FcPattern *got = fc.FontMatch(NULL, want, &result);
    FcChar8 *file = NULL;
    int index = 0;
    if (got && fc.PatternGetString(got, FC_FILE, 0, &file) == FcResultMatch) {
      fc.PatternGetInteger(got, FC_INDEX, 0, &index);
      if ((face = scalable_face((const char *)file, index)))
        fprintf(stderr, "[overlay] %s for %s\n", (const char *)file, with ? "a character the first font lacks" : "the text");
    }
    if (got) fc.PatternDestroy(got);
    if (set) fc.CharSetDestroy(set);
    fc.PatternDestroy(want);
  }
  static const char *const usual[] = {"/usr/share/fonts/liberation-sans/LiberationSans-Bold.ttf",
                                      "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Bold.ttf",
                                      "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
                                      "/usr/share/fonts/liberation/LiberationSans-Bold.ttf",
                                      "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans-Bold.ttf",
                                      "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
                                      "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf"};
  for (size_t i = 0; !face && i < sizeof usual / sizeof *usual; i++) face = scalable_face(usual[i], 0);
  return face;
}

// The faces in use: the text's, and up to three more that had a character it lacks; and the last characters no font
// had, which are not looked for again
#define MAX_FACES 4
#define MAX_MISSING 16
static FT_Face g_face[MAX_FACES];
static int g_nfaces, g_no_face;
static uint32_t g_missing[MAX_MISSING];
static unsigned g_nmissing;

static FT_Face face_for(uint32_t ch, FT_UInt *glyph) {
  if (!g_nfaces && !g_no_face) {
    if ((g_face[0] = open_face(0))) g_nfaces = 1;
    else g_no_face = 1, fprintf(stderr, "[overlay] no font found for the mods' text: it does not show\n");
  }
  if (!g_nfaces) return NULL;
  for (int i = 0; i < g_nfaces; i++)
    if ((*glyph = ft.Get_Char_Index(g_face[i], ch))) return g_face[i];
  int missing = 0;
  for (unsigned i = 0; i < g_nmissing && i < MAX_MISSING; i++) missing |= g_missing[i] == ch;
  if (!missing && g_nfaces < MAX_FACES && fc.PatternCreate) {
    FT_Face more = open_face(ch);  // (fontconfig's best match, which may lack it too)
    if (more && (*glyph = ft.Get_Char_Index(more, ch))) return g_face[g_nfaces++] = more;
    if (more) ft.Done_Face(more);
    g_missing[g_nmissing++ % MAX_MISSING] = ch;
    fprintf(stderr, "[overlay] no font here has U+%04X\n", (unsigned)ch);
  }
  *glyph = 0;  // the first face's sign for a character it has not
  return g_face[0];
}

// The next character of UTF-8 text (a byte that is none of it reads as U+FFFD)
static uint32_t next_char(const unsigned char **p) {
  const unsigned char *s = *p;
  uint32_t c = *s++;
  int more = c < 0x80 ? 0 : (c & 0xe0) == 0xc0 ? 1 : (c & 0xf0) == 0xe0 ? 2 : (c & 0xf8) == 0xf0 ? 3 : -1;
  if (more < 0) c = 0xfffd, more = 0;
  else if (more) c &= 0x3f >> more;
  for (; more > 0; more--) {
    if ((*s & 0xc0) != 0x80) {
      c = 0xfffd;
      break;
    }
    c = c << 6 | (*s++ & 0x3f);
  }
  *p = s;
  return c;
}

// A Gaussian blur of the W x H values in A, in place (TMP: as much room again)
static void blur(float *a, float *tmp, int w, int h, float sigma) {
  int r = (int)ceilf(3 * sigma);
  if (r < 1) return;
  float k[2 * 64 + 1], sum = 0;
  if (r > 64) r = 64;
  for (int i = -r; i <= r; i++) sum += k[i + r] = expf(-(float)(i * i) / (2 * sigma * sigma));
  for (int i = 0; i <= 2 * r; i++) k[i] /= sum;
  for (int pass = 0; pass < 2; pass++) {  // along the rows into tmp, then down the columns back into a
    const float *from = pass ? tmp : a;
    float *to = pass ? a : tmp;
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) {
        float v = 0;
        for (int i = -r; i <= r; i++) {
          int xx = pass ? x : x + i, yy = pass ? y + i : y;
          if (xx >= 0 && xx < w && yy >= 0 && yy < h) v += from[yy * w + xx] * k[i + r];
        }
        to[y * w + x] = v;
      }
  }
}

void *rsp_text_bitmap(const char *text, int px, uint32_t rgba, int *out_w, int *out_h) {
  if (!libraries() || px < 1) return NULL;
  // Where each glyph goes, first: the line's width, and its height from the text's face
  enum { MAX_GLYPHS = 128 };
  struct {
    FT_Face face;
    FT_UInt glyph;
    float x;
  } g[MAX_GLYPHS];
  int n = 0;
  float pen = 0;
  FT_Face before = NULL;
  FT_UInt before_glyph = 0;
  for (const unsigned char *p = (const unsigned char *)text; *p && n < MAX_GLYPHS;) {
    uint32_t ch = next_char(&p);
    FT_UInt glyph;
    FT_Face face = face_for(ch, &glyph);
    if (!face) return NULL;
    if (ft.Set_Pixel_Sizes(face, 0, (FT_UInt)px) || ft.Load_Glyph(face, glyph, FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING)) continue;
    FT_Vector kern = {0, 0};
    if (before == face && before_glyph && glyph && FT_HAS_KERNING(face)) ft.Get_Kerning(face, before_glyph, glyph, FT_KERNING_UNFITTED, &kern);
    pen += (float)kern.x / 64.f;
    g[n].face = face, g[n].glyph = glyph, g[n].x = pen, n++;
    pen += (float)face->glyph->advance.x / 64.f;
    before = face, before_glyph = glyph;
  }
  if (!n) return NULL;
  ft.Set_Pixel_Sizes(g_face[0], 0, (FT_UInt)px);
  float ascent = (float)g_face[0]->size->metrics.ascender / 64.f, descent = -(float)g_face[0]->size->metrics.descender / 64.f;
  int pad = px / 6 + 2;  // as the Mac's
  int w = (int)ceilf(pen) + 2 * pad, h = (int)ceilf(ascent + descent) + 2 * pad;
  float *cover = calloc((size_t)w * h, 3 * sizeof *cover);  // the text's coverage, its shadow's, and room for the blur
  uint8_t *out = calloc((size_t)w * h, 4);
  if (!cover || !out) {
    free(cover), free(out);
    return NULL;
  }
  float *shadow = cover + (size_t)w * h, *tmp = shadow + (size_t)w * h;
  float baseline = (float)pad + ascent;
  for (int i = 0; i < n; i++) {
    FT_Face face = g[i].face;
    if (ft.Set_Pixel_Sizes(face, 0, (FT_UInt)px) || ft.Load_Glyph(face, g[i].glyph, FT_LOAD_RENDER | FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING)) continue;
    const FT_Bitmap *b = &face->glyph->bitmap;
    if (b->pixel_mode != FT_PIXEL_MODE_GRAY) continue;
    int x0 = (int)lroundf((float)pad + g[i].x) + face->glyph->bitmap_left, y0 = (int)lroundf(baseline) - face->glyph->bitmap_top;
    for (int y = 0; y < (int)b->rows; y++)
      for (int x = 0; x < (int)b->width; x++) {
        int xx = x0 + x, yy = y0 + y;
        if (xx < 0 || xx >= w || yy < 0 || yy >= h) continue;
        float v = (float)b->buffer[y * b->pitch + x] / 255.f, *c = &cover[yy * w + xx];
        *c = *c + v - *c * v;  // glyphs that touch
      }
  }
  memcpy(shadow, cover, (size_t)w * h * sizeof *cover);
  blur(shadow, tmp, w, h, (float)pad * 0.8f / 2);  // Core Graphics' blur radius is about two standard deviations
  float col[4] = {(float)(rgba >> 24 & 0xff) / 255.f, (float)(rgba >> 16 & 0xff) / 255.f, (float)(rgba >> 8 & 0xff) / 255.f,
                  (float)(rgba & 0xff) / 255.f};
  for (int i = 0; i < w * h; i++) {
    float d[4] = {0, 0, 0, 0};
    for (int pass = 0; pass < 2; pass++) {  // twice, as the Mac draws the line: a darker shadow
      float sa = 0.9f * col[3] * shadow[i], ta = col[3] * cover[i];
      for (int c = 0; c < 4; c++) d[c] *= 1 - sa;  // the shadow over what is there: black
      d[3] += sa;
      for (int c = 0; c < 3; c++) d[c] = col[c] * ta + d[c] * (1 - ta);  // the text over that
      d[3] = ta + d[3] * (1 - ta);
    }
    for (int c = 0; c < 4; c++) out[4 * i + c] = (uint8_t)lroundf(fminf(1, fmaxf(0, d[c])) * 255);
  }
  free(cover);
  *out_w = w, *out_h = h;
  return out;
}

#endif
