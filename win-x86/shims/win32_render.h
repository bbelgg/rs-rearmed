// What win32_draw.c calls of win32_render.c without the game's way of calling: a step of a mesh's drawing, with the
// device held. 0: this one is for the engine's own function, which does all of it, whatever has been done.
#ifndef WIN32_RENDER_H
#define WIN32_RENDER_H
#include <stdint.h>

int w32_mesh_textures(uint32_t shader, uint32_t call);
int w32_mesh_textures_plain(uint32_t shader, uint32_t call);

#endif
