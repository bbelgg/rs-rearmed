// libpng adapters that are not a plain translation.
#include <setjmp.h>

#include "png.h"
#include "rc_ov.h"

/* png_create_read_struct(user_png_ver, error_ptr, error_fn, warn_fn)
 * The game names the version it was built with, 1.5.13, and libpng 1.6 (Linux's) refuses another's.
 * 1.6 can stand in for it: the game keeps the png_struct and the png_info by their addresses alone. */
void RC_FN(png_create_read_struct)(rc_ctx *c) {
  OV_ARGS_OF(png_create_read_struct, a, c);
  png_const_charp ver = OV_PTR(a, const char);
  png_voidp error_ptr = OV_PTR(a, void);
  png_error_ptr error_fn = OV_FN(png_error_ptr, OV_U64(a));
  png_error_ptr warn_fn = OV_FN(png_error_ptr, OV_U64(a));
#if PNG_LIBPNG_VER >= 10600
  if (ver && strncmp(ver, "1.5.", 4) == 0) ver = PNG_LIBPNG_VER_STRING;
#endif
  OV_RET_PTR(c, png_create_read_struct(ver, error_ptr, error_fn, warn_fn));
}

/* png_set_longjmp_fn(png_ptr, longjmp_fn, jmp_buf_size)
 * The loader passes the C library's longjmp (a bound import) and sizeof(jmp_buf) of x86_64 macOS
 * (148). The jmp_buf it later fills with setjmp belongs to the translated code (rc_setjmp.c), so
 * the C library's longjmp must not be used on it: ov_longjmp unwinds through rc_longjmp. The
 * native jmp_buf is larger than 148 bytes; the guest only needs the address of the buffer. */
void RC_FN(png_set_longjmp_fn)(rc_ctx *c) {
  OV_ARGS_OF(png_set_longjmp_fn, a, c);
  png_structp png = OV_PTR(a, struct png_struct_def);
  uint64_t fn = OV_U64(a);
  size_t size = (size_t)OV_U64(a);
  png_longjmp_ptr f = ov_is_libc_longjmp((void *)(uintptr_t)fn) ? (png_longjmp_ptr)ov_longjmp
                                                                : OV_FN(png_longjmp_ptr, fn);
  jmp_buf *r = png_set_longjmp_fn(png, f, size == RC_OFF(guest_jmp_buf_size) ? sizeof(jmp_buf) : size);
  OV_RET_PTR(c, r);
}
