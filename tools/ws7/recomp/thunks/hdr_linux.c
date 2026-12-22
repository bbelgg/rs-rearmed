// The headers of what answers the Mac game's imports on arm64 Linux besides the Darwin layer (gen_thunks.py --host
// linux): the host's own functions (linux/darwin-imports.tsv `same`: the C library, libm, pthreads) and the renderer's
// OpenGL (`shim`, libRSOpenGL). The Darwin layer's functions come first, from their own definitions; Cg, Steam and the
// C++ runtime's from protos_extra.c. Parsed by sigs.py; never compiled to code.
#define _GNU_SOURCE
#define GL_GLEXT_PROTOTYPES
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <wctype.h>
#include <math.h>
#include <pthread.h>
#include <semaphore.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <setjmp.h>
#include <stdarg.h>
#include <time.h>
#include <locale.h>
#include <wchar.h>
#include <termios.h>
#include <dirent.h>
#include <poll.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <dlfcn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/select.h>
#include <sys/mman.h>
#include <arpa/inet.h>
#include <sched.h>
// (everything past OpenGL 1.3, the core profile's too, is glext.h's: no glcorearb.h, as the Mac needs gl3.h)
#include <GL/gl.h>
#include <GL/glext.h>

// What glibc declares only when the build is fortified (the game calls the Darwin one; the format goes to
// __vsprintf_chk and __vsnprintf_chk, gen_thunks.py's FMT_VARIADIC)
int __sprintf_chk(char *, int, size_t, const char *, ...);
int __snprintf_chk(char *, size_t, int, size_t, const char *, ...);
