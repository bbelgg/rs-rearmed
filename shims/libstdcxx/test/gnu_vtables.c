// Prints every word of the seven stream vtables and VTTs the game imports as data, as the symbol (plus offset)
// dladdr names it or as a number: built once against /usr/lib/libstdc++.6.dylib and once with gnu/, the two
// outputs are diffed (ctest libstdcxx.gnu.vtables), so the replacement's vtables, construction vtables, VTTs,
// virtual-base offsets and thunks are the system library's slot for slot.
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>

#define TABLE(var, sym) extern char var[] __asm__(sym);
TABLE(vt_streambuf, "__ZTVSt15basic_streambufIcSt11char_traitsIcEE")
TABLE(vt_stringbuf, "__ZTVSt15basic_stringbufIcSt11char_traitsIcESaIcEE")
TABLE(vt_ostringstream, "__ZTVSt19basic_ostringstreamIcSt11char_traitsIcESaIcEE")
TABLE(vt_stringstream, "__ZTVSt18basic_stringstreamIcSt11char_traitsIcESaIcEE")
TABLE(vt_basic_ios, "__ZTVSt9basic_iosIcSt11char_traitsIcEE")
TABLE(vtt_ostringstream, "__ZTTSt19basic_ostringstreamIcSt11char_traitsIcESaIcEE")
TABLE(vtt_stringstream, "__ZTTSt18basic_stringstreamIcSt11char_traitsIcESaIcEE")

static void word(const void *p) {
    Dl_info i;
    if (dladdr(p, &i) && i.dli_sname) {
        long off = (const char *)p - (const char *)i.dli_saddr;
        printf(off ? "%s+%ld\n" : "%s\n", i.dli_sname, off);
    } else {
        printf("%ld\n", (long)(intptr_t)p);
    }
}

// A table ends where dladdr's nearest symbol is no longer the table's own.
static void dump(const char *label, char *t) {
    Dl_info first, at;
    if (!dladdr(t, &first)) {
        printf("== %s: not found\n", label);
        return;
    }
    printf("== %s\n", label);
    for (int k = 0; k < 64; k++) {
        if (k && (!dladdr(t + 8 * k, &at) || at.dli_saddr != first.dli_saddr)) break;
        printf("  [%2d] ", k);
        word(*(void **)(t + 8 * k));
    }
}

int main(void) {
    dump("vtable basic_streambuf", vt_streambuf);
    dump("vtable basic_stringbuf", vt_stringbuf);
    dump("vtable basic_ostringstream", vt_ostringstream);
    dump("vtable basic_stringstream", vt_stringstream);
    dump("vtable basic_ios", vt_basic_ios);
    dump("VTT basic_ostringstream", vtt_ostringstream);
    dump("VTT basic_stringstream", vtt_stringstream);
    return 0;
}
