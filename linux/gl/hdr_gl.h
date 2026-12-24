// What of HDR happens inside the game's frame (hdr_gl.c), between libRSSystemGL's own files. Nothing here is called
// with rs_hdr_gl at 0, as it is without RS_HDR=auto or glow.
#ifndef RS_HDR_GL_H
#define RS_HDR_GL_H

#include <GL/gl.h>
#include <GL/glext.h>

extern int rs_hdr_gl;  // 0 none, 1 Auto HDR, 2 Real glow

// --- hdr_gl.c ---
// Whether this frame's stage is finished, and what is drawn now goes over it
int rs_hdr_gl_over(void);
// A video's picture was drawn on this frame's stage, which is not lifted then
void rs_hdr_gl_video(void);
// Around the draw that ends the stage, an opaque one of all of FBO (the driver's name of the framebuffer it draws into,
// W x H). Before it: with ALONE it goes to a texture of ours in FBO's place (it tests and writes no depth or stencil,
// which that has not got), which spares a copy of the frame. After it: what it drew is lifted into FBO. The state it
// takes is put back, but the caller binds its own program, textures and active unit again.
void rs_hdr_gl_lift_begin(GLuint fbo, int w, int h, int alone);
void rs_hdr_gl_lift_end(void);
// A copy of TEXTURE (W x H) cut off at white, as 8 bits hold it: its name
GLuint rs_hdr_gl_cut_copy(GLuint texture, int w, int h);
// The fragment shaders' colours cut off at white, as a target of 8 bits cuts them, or not
void rs_hdr_gl_cut(int on);
// A program's text with an end of ours, which keeps what it writes to a float target to what can be drawn over
// (Real glow): the colour not below 0, the alpha 0 to 1. Allocated, NULL where the text is left as it is.
char *rs_hdr_gl_arb(const char *text, int n, int *out);
char *rs_hdr_gl_glsl(int count, const char *const *text, const GLint *length);

// --- picture_gl.c ---
// Before a draw of COUNT vertices: 1 when hdr_drawn is to be called after it
int rs_picture_gl_hdr_draw(GLsizei count);
void rs_picture_gl_hdr_drawn(void);
// Whether what is drawn next is cut off at white (rs_hdr_gl_cut), asked again after what it hangs on has changed
void rs_picture_gl_hdr_cut(void);

// --- render_gl.c ---
int rs_render_gl_size(GLuint texture, GLsizei *w, GLsizei *h);  // of its level 0, 0 not known
extern int rs_render_gl_videos;                // how many textures there are that hold a video's picture
int rs_render_gl_video(GLuint texture);       // whether this is one
void rs_render_gl_made_video(GLuint texture);  // this is one now: a video's planes were drawn into it

#endif
