// The drawing in the highways' scenes (rs_render.h, version 2) between this library, which draws, and the app, which
// knows when the game draws a highway and by which camera (tools/ws7/recomp/overrides/mods/scene_draw.c). Not a mod's.
#ifndef RS_SCENE_H
#define RS_SCENE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct rs_scene_view {
    int player;
    // A place in the game's world (x, y, z, 1) to OpenGL's clip space: clip[k] = the sum of place[i] * to_clip[i * 4 + k],
    // which is as glUniformMatrix4fv takes it. With the depth the game gives its own drawing, and upside down where its
    // targets are
    float to_clip[16];
    float eye[3], right[3], up[3];
} rs_scene_view;

// The game is about to draw a highway (ends 0: the depth buffer is clear), or has just drawn it (ends 1), with the
// highway's target, viewport and scissor box set in OpenGL, and the context current on this thread
typedef void (*rs_scene_run_fn)(const rs_scene_view *view, int ends);

// The app's, found by name when the first mod asks: from now on `run` is called for each highway of each frame. 0, or
// -1 when this game's highways aren't known
int rs_scene_start(rs_scene_run_fn run);

// This library's own `run`, exported for the tests
void rs_scene_run(const rs_scene_view *view, int ends);

#ifdef __cplusplus
}
#endif

#endif
