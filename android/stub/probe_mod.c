// A library as a mod is: it finds the app's exported functions by name
#include <dlfcn.h>
int rs_probe_mod(void) {
  int (*back)(void) = dlsym(RTLD_DEFAULT, "rs_probe_back");
  if (!back) {
    void *m = dlopen("libmain.so", RTLD_NOW | RTLD_NOLOAD);
    back = m ? dlsym(m, "rs_probe_back") : 0;
  }
  return back ? back() + 1 : -1;
}
