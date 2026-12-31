// The choice of the renderer on Linux: RS_GL_BACKEND=vulkan, the check of the graphics card and the way back to OpenGL.
// The caller sets the environment up for each case (linux/Makefile, check-vulkan) and reads the log's line.
//
//   vk_select_test <gl|vulkan> [select-gl | select-vulkan]   the backend expected, after a choice made in the program
//
// A mod's texture rule, taken before that choice as in a mod's constructor, is one of the renderer that draws then:
// the pixels the mod gave before it and after it are in the picture, and the same texture still gives the same rule.
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>

#include "../../include/rs_render.h"
#include "rs_gfx.h"

#include <stdio.h>
#include <string.h>

static const unsigned char kGame[2][16] = {
    {255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255},
    {0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255}};
static const unsigned char kMod[4] = {0, 255, 0, 255};
static rs_tex_rule *rule[2];

static GLuint shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    return s;
}

static int drawn_green(const unsigned char *texels) {  // over a white picture
    GLuint t;
    unsigned char px[4] = {0};
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    glClearColor(1, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(3, 3, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    printf("drawn: %d %d %d\n", px[0], px[1], px[2]);
    return !px[0] && px[1] == 255 && !px[2];
}

static int rules_kept(void) {
    static const float quad[] = {-1, -1, 3, -1, -1, 3};
    GLuint prog = glCreateProgram(), vbo;
    glAttachShader(prog, shader(GL_VERTEX_SHADER, "#version 120\nattribute vec2 pos;\n"
                                                  "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n"));
    glAttachShader(prog, shader(GL_FRAGMENT_SHADER, "#version 120\nuniform sampler2D tex;\n"
                                                    "void main() { gl_FragColor = texture2D(tex, vec2(0.5)); }\n"));
    glBindAttribLocation(prog, 0, "pos");
    glLinkProgram(prog);
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "tex"), 0);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, (const void *)0);
    glEnableVertexAttribArray(0);
    int ok = rs_render_match(2, 2, rs_render_hash(kGame[0], 16)) == rule[0];
    ok &= drawn_green(kGame[0]);                         // given before the choice
    ok &= !rs_render_replace(rule[1], 1, 1, kMod) && drawn_green(kGame[1]);  // and after it
    return ok;
}

int main(int argc, char **argv) {
    if (argc < 2)
        return 2;
    const char *names[] = {"gl", "metal", "vulkan"};
    for (int i = 0; i < 2; i++)
        rule[i] = rs_render_match(2, 2, rs_render_hash(kGame[i], 16));
    rs_render_replace(rule[0], 1, 1, kMod);
    if (argc > 2)
        rs_gfx_select(!strcmp(argv[2], "select-vulkan") ? RS_GFX_VULKAN : RS_GFX_GL);
    rs_gfx_backend_t b = rs_gfx_backend();
    int bad = strcmp(names[b], argv[1]) != 0;
    {  // and it draws, whatever was asked for
        rs_gfx_context *c = rs_gfx_create_offscreen(16, 16);
        unsigned char px[4] = {0};
        rs_gfx_make_current(c);
        glClearColor(0, 1, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glReadPixels(3, 3, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
        bad |= !rules_kept();
        bad |= !c || px[0] || px[1] != 255 || px[2] || glGetError();
        // a context is there now: the choice is made
        bad |= rs_gfx_select(b == RS_GFX_GL ? RS_GFX_VULKAN : RS_GFX_GL) != b;
        rs_gfx_destroy(c);
    }
    printf("%s: the backend is %s, expected %s\n", bad ? "FAIL" : "ok", names[b], argv[1]);
    return bad;
}
