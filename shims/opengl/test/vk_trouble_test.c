// The Vulkan renderer when a graphics card has too little memory or goes away (vk_stop.c). The card's troubles are
// vk_poor_card.c's; check_vulkan.sh reads the log's lines and starts a program again to see it on OpenGL.
//
//   vk_trouble_test frames       30 frames, each drawn and read back: as good as any program
//   vk_trouble_test textures     textures of 4 MB until long after the memory is full. The run goes on: those that were made are
//                                right, and once they are deleted there is room for others
//   vk_trouble_test churn        a new texture in each frame and the last one deleted, 40 times what the memory holds: what is
//                                deleted comes back in time
//   vk_trouble_test empty        a texture that was only asked for, or filled in part, where others were before: black, and none
//                                of theirs
//   vk_trouble_test msaa         MSAA asked for where there is no room for its samples: the picture without it
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>

#include "rs_gfx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad;
static void check(int ok, const char *what, int k) {
    if (!ok) {
        printf("FAIL %s (%d)\n", what, k);
        bad++;
    }
}

enum { S = 1024 };
static GLuint texture(int k) {  // a colour of its own, in 4 MB
    static uint32_t *px;
    GLuint t;
    px = px ? px : malloc(S * S * 4);
    for (int i = 0; i < S * S; i++)
        px[i] = 0xFF000000u | (uint32_t)(k + 1);
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, S, S, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    return t;
}

static int drawn(void) {  // the whole target with the texture that is bound: its colour, as texture() numbers them
    unsigned char c[4] = {0};
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c);
    return c[0] | c[1] << 8 | c[2] << 16;
}

static GLuint shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    return s;
}

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "frames";
    rs_gfx_context *c = rs_gfx_create_offscreen(1024, 1024);
    if (!c)
        return printf("FAIL no context\n"), 1;
    rs_gfx_make_current(c);
    static const float large[6] = {-1, -1, 3, -1, -1, 3};
    GLuint p = glCreateProgram(), b;
    glAttachShader(p, shader(GL_VERTEX_SHADER, "#version 120\nattribute vec2 a;\nvarying vec2 t;\n"
                                              "void main() { t = a * 0.5 + 0.5; gl_Position = vec4(a, 0.0, 1.0); }\n"));
    glAttachShader(p, shader(GL_FRAGMENT_SHADER, "#version 120\nuniform sampler2D s;\nvarying vec2 t;\n"
                                                "void main() { gl_FragColor = texture2D(s, t); }\n"));
    glBindAttribLocation(p, 0, "a");
    glLinkProgram(p);
    glUseProgram(p);
    glGenBuffers(1, &b);
    glBindBuffer(GL_ARRAY_BUFFER, b);
    glBufferData(GL_ARRAY_BUFFER, sizeof large, large, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    if (!strcmp(mode, "frames")) {
        GLuint t = texture(77);
        for (int i = 0; i < 30; i++) {
            check(drawn() == 78 && t, "a frame", i);
            rs_gfx_present(c);
        }
    } else if (!strcmp(mode, "textures")) {
        enum { N = 160 };  // (640 MB: far more than the test lets the card have)
        static GLuint t[N];
        int right = 0, black = 0;
        for (int i = 0; i < N; i++) {
            t[i] = texture(i);
            if (i % 8 == 7)
                rs_gfx_present(c);
        }
        for (int i = 0; i < N; i++) {
            glBindTexture(GL_TEXTURE_2D, t[i]);
            int k = drawn();
            check(k == i + 1 || !k, "a texture is itself, or black", i);
            right += k == i + 1, black += !k;
        }
        printf("%d textures right, %d without memory\n", right, black);
        check(right >= 10 && black >= 10, "some had memory, and some hadn't", right);
        glDeleteTextures(N, t);
        rs_gfx_present(c);
        for (int i = 0; i < 10; i++) {
            t[i] = texture(1000 + i);
            check(drawn() == 1001 + i, "room again", i);
        }
    } else if (!strcmp(mode, "churn")) {
        GLuint last = 0;
        for (int i = 0; i < 1000; i++) {
            GLuint t = texture(i);
            if (i % 50 == 0)
                check(drawn() == i + 1, "a new texture in place of the last", i);
            else
                glDrawArrays(GL_TRIANGLES, 0, 3);
            glDeleteTextures(1, &last);
            last = t;
            if (i % 3 == 0)
                rs_gfx_present(c);
        }
    } else if (!strcmp(mode, "empty")) {
        GLuint t[20], e;
        for (int i = 0; i < 20; i++)
            t[i] = texture(0xFFFFF0 + i % 8);
        drawn();
        glDeleteTextures(20, t);
        rs_gfx_present(c);
        glFinish();
        rs_gfx_present(c);
        for (int i = 0; i < 20; i++) {
            glGenTextures(1, &e);
            glBindTexture(GL_TEXTURE_2D, e);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, S, S, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
            if (i % 2) {  // (looked at at its left, below)
                static uint32_t px[64];
                glTexSubImage2D(GL_TEXTURE_2D, 0, S - 8, S - 8, 8, 8, GL_RGBA, GL_UNSIGNED_BYTE, px);
            }
            check(!drawn(), i % 2 ? "a corner filled, and nothing in the rest" : "nothing in it", i);
        }
    } else if (!strcmp(mode, "msaa")) {
        GLuint f, color, ds, t = texture(5);
        glGenTextures(1, &color);
        glBindTexture(GL_TEXTURE_2D, color);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1024, 1024, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glGenRenderbuffers(1, &ds);
        glBindRenderbuffer(GL_RENDERBUFFER, ds);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 1024, 1024);
        glGenFramebuffers(1, &f);
        glBindFramebuffer(GL_FRAMEBUFFER, f);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ds);
        glBindTexture(GL_TEXTURE_2D, t);
        for (int i = 0; i < 5; i++) {
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            check(drawn() == 6, "the picture without MSAA", i);
            rs_gfx_present(c);
        }
    }
    while (glGetError())
        ;
    rs_gfx_destroy(c);
    printf("%s: %d failed\n", mode, bad);
    return bad != 0;
}
