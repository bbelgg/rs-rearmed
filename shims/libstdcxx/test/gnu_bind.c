// Usage: gnu_bind < game-imports.txt
// Binds each name the way the runtime binds the game's libstdc++ imports when the app carries gnu/
// (rc_image.c: dlsym(RTLD_DEFAULT), the app's own exports first) and says where each one landed: in this
// executable (gnu/, linked in as the app links it) or in a system library (libc++abi, libc++). Fails if a
// name is unresolved, or if /usr/lib/libstdc++.6.dylib is in the process at all.
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    char line[4096];
    int total = 0, own = 0, missing = 0;
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] != '_') continue;
        total++;
        Dl_info i;
        void *p = dlsym(RTLD_DEFAULT, line + 1);
        if (!p || !dladdr(p, &i)) {
            printf("unresolved %s\n", line);
            missing++;
        } else if (i.dli_fbase == (void *)_dyld_get_image_header(0)) {
            own++;
        }
    }
    int stdcxx = 0;
    for (uint32_t k = 0; k < _dyld_image_count(); k++)
        if (strstr(_dyld_get_image_name(k), "libstdc++")) {
            printf("loaded: %s\n", _dyld_get_image_name(k));
            stdcxx++;
        }
    printf("%d/%d resolved, %d in the executable, %d from the system\n", total - missing, total, own,
           total - missing - own);
    return missing || stdcxx;
}
