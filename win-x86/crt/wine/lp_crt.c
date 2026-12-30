// The two DLLs of lp-crt.tar.xz in the program itself, beside their translated code: the runtime maps an image from here
// as it does from a file (rc32_image_add_data). So the code and the data it was made for can't come apart, and what
// carries the pair is one object, lp-crt.o (linux/lp/lp.mk).
//
// Compiled with LP_CRT_DIR, the folder with msvcr100.dll and msvcp100.dll (`lp-crt` of the pack), and LP_CRT_NAME, what
// the log calls the pair, as strings.
#include <stddef.h>
#include <string.h>

#ifdef __APPLE__
#define SECTION ".section __TEXT,__const"
#define BACK ".text"
#define SYM(s) "_" s
#else
#define SECTION ".pushsection .rodata"
#define BACK ".popsection"
#define SYM(s) s
#endif
#define FILE_HERE(id)                                                                                                \
  __asm__(SECTION "\n.balign 16\n.globl " SYM("lp_crt_" #id) "\n" SYM("lp_crt_" #id) ":\n.incbin \"" LP_CRT_DIR "/" #id \
          ".dll\"\n.globl " SYM("lp_crt_" #id "_end") "\n" SYM("lp_crt_" #id "_end") ":\n" BACK "\n");               \
  extern const unsigned char lp_crt_##id[], lp_crt_##id##_end[]
FILE_HERE(msvcr100);
FILE_HERE(msvcp100);

// The image of the DLL called so, *n its size; 0 for another DLL. Without this object the programs' own weak one answers,
// which has none (win-x86/app/lp_main.c)
const unsigned char *lp_crt_file(const char *dll, size_t *n) {
  static const struct { const char *name; const unsigned char *at, *end; } files[] = {
      {"msvcr100.dll", lp_crt_msvcr100, lp_crt_msvcr100_end}, {"msvcp100.dll", lp_crt_msvcp100, lp_crt_msvcp100_end}};
  for (int k = 0; k < 2; k++)
    if (!strcmp(dll, files[k].name)) {
      *n = (size_t)(files[k].end - files[k].at);
      return files[k].at;
    }
  return 0;
}
const char *lp_crt_name(void) { return LP_CRT_NAME; }
