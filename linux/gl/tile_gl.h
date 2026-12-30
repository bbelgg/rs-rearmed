// tile_gl.c's hooks, which picture_gl.c and render_gl.c call where RS_TILES says so, and what it asks of picture_gl.c.
#ifndef RS_TILE_GL_H
#define RS_TILE_GL_H

#include <GL/gl.h>
#include <GL/glext.h>

extern int rs_tiles_on;     // -1: not decided yet (needs a context); 0 off
extern int rs_tiles_fresh;  // the target changed, and nothing was drawn into it since
int rs_tiles_decide(void);
#define RS_TILES (rs_tiles_on > 0 || (rs_tiles_on < 0 && rs_tiles_decide()))

void rs_tiles_clear(GLbitfield mask);  // before the game's glClear
// the first draw into a target, before it is drawn: TYPE 0 for glDrawArrays, INDICES an offset; PLAIN 0: an instanced
// one, which is no candidate (COUNT 0 when it has no instance)
void rs_tiles_draw(int plain, GLenum mode, GLint first, GLsizei count, GLenum type, const void *indices);
void rs_tiles_linked(GLuint program, int from_binary);          // a GLSL program linked, or loaded from a binary
void rs_tiles_arb(GLenum target, const char *text, GLsizei n);  // the text of the ARB program bound to TARGET, set
void rs_tiles_buffer(GLenum target);                            // what the buffer bound to TARGET holds changed

// picture_gl.c's: the game's bound framebuffer, as a draw meets it. 0 for one with a multisampled twin, with anything
// attached but a whole 2D picture and a depth, or where another is bound than the one the game bound last
typedef struct {
  GLuint color, depth;  // 0 none (COLOR of the window too)
  int depth_rb;         // DEPTH is a renderbuffer
  int stencil;          // DEPTH is the stencil too
  GLint w, h, depth_w, depth_h;  // (the window's: 0, as asking for them can cost a trip to the X server)
} rs_tiles_target;
int rs_picture_gl_target(rs_tiles_target *t);
void rs_picture_gl_window(GLint *w, GLint *h);  // the size of what the game's framebuffer 0 is, 0 unknown
int rs_picture_gl_samples_target(void);          // the next draw samples the picture it draws into
int rs_picture_gl_has(int major, int minor, const char *extension);  // the driver's version, or its own list
int rs_picture_gl_videocore(void);               // a Raspberry Pi's graphics
int rs_picture_gl_gap(void);  // the next draw samples a unit above one it doesn't, or may do so

// halves_gl.c's: before each draw, unless off; and an upload, 1 when it has given it in halves
extern int rs_halves_on;
void rs_halves_draw(void);
int rs_halves_image(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border, GLenum format,
                    GLenum type, const void *data);
int rs_halves_sub_image(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type,
                        const void *data);
int rs_halves_compressed(GLenum target, GLint level, GLenum internal, GLsizei w, GLsizei h, GLint border, GLsizei size,
                         const void *data);

#endif
