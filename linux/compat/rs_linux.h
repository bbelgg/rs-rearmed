// Included first in every file of the project's shared code built for Linux (-include): the two places where it
// names a macOS library to load, or expects a library's names to be the whole process's, Darwin's clock call, and
// the few other Darwin names that the Learn & Play edition's Win32 layer uses (a recursive mutex's initializer,
// random bytes, the machine's processors and memory).
//
//   dlopen("/System/Library/Frameworks/OpenGL.framework/...")   the system's OpenGL: here libRSSystemGL.so,
//       beside the library that asks (linux/gl/system_gl.c: Mesa, with CGL's calls over EGL).
//   dlsym(RTLD_DEFAULT, "rs_gfx_backend") and the like          libRSOpenGL's helpers, which on the Mac every
//       library sees; here libraries are loaded each to itself, so libRSOpenGL.so is asked as well.
#ifndef RS_COMPAT_RS_LINUX_H
#define RS_COMPAT_RS_LINUX_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#include <dlfcn.h>

#ifdef __cplusplus
extern "C" {
#endif
void *rs_compat_dlopen(const char *path, int flags);
void *rs_compat_dlsym(void *handle, const char *name);
#ifdef __cplusplus
}
#endif

#define dlopen rs_compat_dlopen
#define dlsym rs_compat_dlsym

// Darwin's sysctl by name, for the names the shared code asks: the most files a process may open, and the number of
// processors and the bytes of memory (hw.ncpu, hw.memsize).
#include <stddef.h>
#ifdef __cplusplus
extern "C"
#endif
int sysctlbyname(const char *name, void *old, size_t *oldlen, void *new_value, size_t newlen);

// The size of the huge pages to ask for (madvise's MADV_HUGEPAGE) for memory a game goes all over, 0 for none: 2 MB
// where the system has them and pages of 4 KB. With larger pages a huge one is 32 MB or more, for which nothing here is
// made, and the processor's address cache reaches further by itself. RS_HUGE_PAGES=0 turns them off.
#ifdef __cplusplus
extern "C"
#endif
size_t rs_huge_page(void);

// Darwin's clock by number of nanoseconds, and its clock that does not count sleep.
#include <stdint.h>
#include <time.h>
#ifndef CLOCK_UPTIME_RAW
#define CLOCK_UPTIME_RAW CLOCK_MONOTONIC
#endif
static inline uint64_t clock_gettime_nsec_np(clockid_t clock) {
  struct timespec t;
  clock_gettime(clock, &t);
  return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

// Darwin's static initializer of a recursive mutex: glibc spells it with _NP at the end.
#include <pthread.h>
#if !defined(PTHREAD_RECURSIVE_MUTEX_INITIALIZER) && defined(PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP)
#define PTHREAD_RECURSIVE_MUTEX_INITIALIZER PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP
#endif

// Darwin's random bytes. glibc has arc4random_buf from 2.36 on, newer than the oldest C library the Linux build runs
// on (2.35), so the kernel's bytes are taken here, from getrandom, whatever glibc the build has. (After <stdlib.h>, so
// that a glibc that declares its own declares it under its own name.) Darwin's can't fail, so a failure here other
// than a signal's stops the process, as glibc's own arc4random_buf does.
#include <errno.h>
#include <stdlib.h>
#include <sys/random.h>
static inline void rs_compat_arc4random_buf(void *buf, size_t n) {
  for (size_t got = 0; got < n;) {
    ssize_t r = getrandom((char *)buf + got, n - got, 0);
    if (r > 0) got += (size_t)r;
    else if (r < 0 && errno != EINTR) abort();
  }
}
#define arc4random_buf rs_compat_arc4random_buf

#endif
