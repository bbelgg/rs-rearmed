// RS Re-ARMed render API: game textures, and drawing on the highway, for mods (MIT).
//
// Exported by libRSOpenGL, in both apps (RS Re-ARMed, RS Re-ARMed Learn & Play). A mod says which of the game's
// textures it means, by what the game uploads, and gives pixels to draw instead of it, or hides what is drawn with it.
// The game's own texture is left as it is: the swap is made when a draw binds it, so the game can't tell.
//
// A texture is known by the hash of its level 0, the bytes the game gave the renderer, and the size. The hash of a
// texture comes from the texture log (RS_GL_TEX_LOG, docs/mac/METAL.md), or rs_render_hash on bytes the mod has. The same
// file in the game's data can give another hash in the other edition: an uncompressed texture, whose bytes are in another
// order there. A mod lists them per edition (rc_target()). To change a texture by its file's name instead, before the game
// has it, see rc_asset.h.
//
// Detecting the API:
//
//   int (*ver)(void) = (int (*)(void))dlsym(RTLD_DEFAULT, "rs_render_api_version");
//   if (ver && ver() >= 1) { ...dlsym the functions below... }
//
// The API is on the Metal renderer, and on the Linux edition's OpenGL (linux/gl/render_gl.c) and Vulkan
// (shims/opengl/src/vk/vk_render.c), which take the hashes of the Mac's apps. On a Mac's OpenGL (a Mac without Metal,
// or the fallback) rs_render_api_version returns 0, and rs_render_match NULL.
//
// Version 1: the textures, down to rs_render_hash. Version 2 (1.25.0): drawing on the highway too (rs_scene_).
#ifndef RS_RENDER_H
#define RS_RENDER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RS_RENDER_API_VERSION 2

typedef struct rs_tex_rule rs_tex_rule;

// The API version this library implements, 0 on a renderer without it.
int rs_render_api_version(void);

// A rule for the texture of this size and hash, 2D textures only. It applies to what the game uploads from now on, so make
// rules in a mod's constructor, before the game starts. It lasts for the run. The same size and hash give the same rule,
// so two mods share it, and the last to call rs_render_replace wins (the log names both: [render]). NULL when there is no room (64 rules) or the renderer
// has no API. w and h 0: any size, which hashes every upload (for diagnostics).
rs_tex_rule *rs_render_match(int w, int h, uint64_t hash);

// Draws w x h pixels in place of the texture, from the next frame on. rgba is RGBA, 8 bits per channel, R first in memory,
// rows top first with no padding, and is copied. It may be another size than the game's texture: a draw samples it with
// the game's sampler, without mip levels. NULL goes back to the game's texture. Any thread, at any time. 0, or -1 for a
// size out of range (1 to 4096).
int rs_render_replace(rs_tex_rule *rule, int w, int h, const void *rgba);

// 1: draws that bind the texture are skipped, whichever other textures they use. 0: they are drawn. Any thread, at any time.
int rs_render_hide(rs_tex_rule *rule, int on);

// The hash of bytes, as a rule takes it.
uint64_t rs_render_hash(const void *data, size_t bytes);

// --- drawing on the highway (version 2: ver() >= 2) ---
//
// A mod draws quads and lines at places of the game's world, in the picture of each player's highway, by that
// highway's camera: they move, shrink and go off the screen as the notes do.
//
//   static void draw(rs_scene_frame *f, void *user) {
//     const float at[4][3] = {{x0, y, z1}, {x1, y, z1}, {x1, y, z0}, {x0, y, z0}};
//     const uint32_t red[4] = {0xff000080, 0xff000080, 0xff000080, 0xff000080};
//     rs_scene_quad(f, NULL, at, NULL, red, RS_SCENE_DEPTH);
//   }
//   ...in the constructor: rs_scene_on_draw(draw, NULL);
//
// The places are the ones rc_highway.h has: the camera's, a note's, and rc_highway_spot's for a fret and a distance. Ask
// for those in a function of rc_highway.h, which is called where the game may be asked, and keep them for the drawing.
//
// What is in front of what. The game draws a highway from the back to the front, and of all that is on it only the notes'
// heads leave their depth behind. So there are three ways to draw, and no fourth:
//   0               over the whole highway.
//   RS_SCENE_DEPTH  hidden by the notes' heads that are nearer, and over everything else, near or far: the board, the
//                   strings, the frets, the lanes, the tails of long notes and the numbers.
//   RS_SCENE_UNDER  under the whole highway, over the room behind it.
// Quads don't hide each other: of two, the one drawn later is over the other. The menus and the score are over them all.

#define RS_SCENE_DEPTH 1u  // hidden by what is nearer of the notes' heads
#define RS_SCENE_UNDER 2u  // before the highway is drawn (RS_SCENE_DEPTH does nothing with it: there is nothing yet)
#define RS_SCENE_ADD 4u    // light: added to what is there, not laid over it

#define RS_SCENE_PLAYERS 4
#define RS_SCENE_MOST_FUNCTIONS 16   // that draw, of all the mods
#define RS_SCENE_MOST_QUADS 2048     // on one highway in one frame, lines too, of all the mods
#define RS_SCENE_MOST_IMAGES 256     // of all the mods

// One highway in one frame
typedef struct rs_scene_frame {
    uint32_t size;               // of this struct in the app: a later one has more at its end
    int32_t player;              // from 0
    uint32_t index;              // counts this player's frames
    float eye[3];                // the camera's place, and which way is right and up in the picture, each of length 1:
    float right[3], up[3];       // a quad made of those two faces the camera
} rs_scene_frame;

typedef struct rs_scene_image rs_scene_image;
typedef void (*rs_scene_fn)(rs_scene_frame *frame, void *user);

// From now on fn is called once a frame for each highway that is drawn, just before the game draws it. Ask in the mod's
// constructor. It is on the thread the game draws on, in the middle of its drawing: fn must not call the game (no
// rc_call, no rc_highway_spot), must not call OpenGL or Metal, and must not wait. Several are called in the order they
// asked. 0, or -1 with a log line (a game whose highways aren't known, or no room).
int rs_scene_on_draw(rs_scene_fn fn, void *user);

// The rest is for inside that function, with the frame it was given; anywhere else it does nothing, and returns -1 or NULL.

// A quad. corners: its four, one after another around it. uv: the place of each in the image, 0,0 its top left and 1,1
// its bottom right; NULL: the whole image, its top left at corners[0] and its top right at corners[1]. rgba: a colour for
// each corner, 0xRRGGBBAA, which the image is multiplied by; NULL: white. image NULL: the colours alone. Both its sides
// are seen. 0, or -1 (a number that isn't one, an unknown flag, or no room: the log says so once, with the mod's name).
int rs_scene_quad(rs_scene_frame *frame, rs_scene_image *image, const float corners[4][3], const float uv[4][2],
                  const uint32_t rgba[4], uint32_t flags);
// A line, as a thin quad that is turned to the camera. width is in the world's units, so it is thinner far away. 0 or -1.
int rs_scene_line(rs_scene_frame *frame, const float from[3], const float to[3], float width, uint32_t rgba, uint32_t flags);

// A w x h image, clear to begin with, 1 to 4096 each way. It lasts until it is destroyed.
rs_scene_image *rs_scene_image_create(rs_scene_frame *frame, int w, int h);
// All its pixels: RGBA, 8 bits each, R first in memory, the top row first, with the colours already multiplied by the
// alpha, as the overlay's (rs_overlay.h). stride: the bytes from a row to the next, 0 for w * 4. They are copied. What
// is drawn in a frame has the pixels the image ends that frame's function with. 0, or -1.
int rs_scene_image_update(rs_scene_frame *frame, rs_scene_image *image, const void *rgba, int stride);
void rs_scene_image_destroy(rs_scene_frame *frame, rs_scene_image *image);
void rs_scene_image_size(const rs_scene_image *image, int *w, int *h);  // (anywhere)

#ifdef __cplusplus
}
#endif

#endif
