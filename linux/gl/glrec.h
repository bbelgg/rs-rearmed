// The OpenGL call recorder (glrec.c), built in where the OpenGL ES layer is (gles.h)
#ifndef RS_GLREC_H
#define RS_GLREC_H
#if defined(__ANDROID__) || defined(RS_GLES)
int rs_glrec_on(void);                  // RS_GL_RECORD=FILE
void *rs_glrec_find(const char *name);  // the recording wrapper of a call; NULL when not recording, or not recorded
void rs_glrec_frame(void);              // a frame is about to be shown
#else
static inline int rs_glrec_on(void) { return 0; }
static inline void *rs_glrec_find(const char *name) { return (void)name, (void *)0; }
static inline void rs_glrec_frame(void) {}
#endif
#endif
