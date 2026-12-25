// The choice of the renderer on Linux: RS_GL_BACKEND=vulkan, the check of the graphics card and the way back to OpenGL.
// The caller sets the environment up for each case (linux/Makefile, check-vulkan) and reads the log's line.
//
//   vk_select_test <gl|vulkan> [select-gl | select-vulkan]   the backend expected, after a choice made in the program
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>

#include "rs_gfx.h"

#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    if (argc < 2)
        return 2;
    const char *names[] = {"gl", "metal", "vulkan"};
    if (argc > 2)
        rs_gfx_select(!strcmp(argv[2], "select-vulkan") ? RS_GFX_VULKAN : RS_GFX_GL);
    rs_gfx_backend_t b = rs_gfx_backend();
    int bad = strcmp(names[b], argv[1]) != 0;
    if (b == RS_GFX_GL) {  // and OpenGL draws, whatever was asked for
        rs_gfx_context *c = rs_gfx_create_offscreen(16, 16);
        unsigned char px[4] = {0};
        rs_gfx_make_current(c);
        glClearColor(0, 1, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glReadPixels(3, 3, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
        bad |= !c || px[0] || px[1] != 255 || px[2] || glGetError();
        // a context is there now: the choice is made
        bad |= rs_gfx_select(RS_GFX_VULKAN) != RS_GFX_GL;
        rs_gfx_destroy(c);
    }
    printf("%s: the backend is %s, expected %s\n", bad ? "FAIL" : "ok", names[b], argv[1]);
    return bad;
}
