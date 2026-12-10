// Built like abi_test.cpp (gnu_abi.h, -nostdinc++) twice, against /usr/lib/libstdc++.6.dylib and against gnu/,
// and run against each (ctest libstdcxx.system.stress, libstdcxx.gnu.stress, and libstdcxx.gnu.behaviour, which
// diffs the two outputs):
//   - random inserts and erases on the tree base, checked for the red-black rules and the order; random edits
//     of refcounted strings (shared, leaked, aliased), checked against a plain buffer;
//   - a transcript of what the stream members the game imports do with the fields its inlined code sets:
//     numbers and strings written with every flag, width, fill and precision that matters, numbers read in
//     every base from good and bad input, and the string buffer's str() after seeks and growth. The two
//     libraries' transcripts must be the same, character for character;
//   - the edges: a string made from a null pointer, a stream buffer that throws under each output member, a new
//     stream's iword/pword words.
#include "gnu_abi.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef std::basic_ostringstream<char> OStr;
typedef std::basic_istringstream<char> IStr;

static int g_fail;

// --- The tree base -----------------------------------------------------------------------------------------
struct Node : std::_Rb_tree_node_base {
    int key;
};

static int black_height(std::_Rb_tree_node_base *n, int *ok) {
    if (!n) return 1;
    if (n->_M_color == std::_S_red && ((n->_M_left && n->_M_left->_M_color == std::_S_red) ||
                                       (n->_M_right && n->_M_right->_M_color == std::_S_red)))
        *ok = 0;
    if ((n->_M_left && n->_M_left->_M_parent != n) || (n->_M_right && n->_M_right->_M_parent != n)) *ok = 0;
    int l = black_height(n->_M_left, ok), r = black_height(n->_M_right, ok);
    if (l != r) *ok = 0;
    return l + (n->_M_color == std::_S_black);
}

static void stress_tree() {
    enum { K = 512 };
    static Node nodes[K];
    static bool in[K];
    std::_Rb_tree_node_base h;
    h._M_color = std::_S_red;
    h._M_parent = 0;
    h._M_left = h._M_right = &h;
    for (int step = 0; step < 200000; step++) {
        int k = rand() % K;
        Node *z = &nodes[k];
        if (!in[k]) {  // _M_insert_unique's descent, as the game inlines it
            z->key = k;
            std::_Rb_tree_node_base *y = &h, *x = h._M_parent;
            bool left = true;
            while (x) {
                y = x;
                left = k < static_cast<Node *>(x)->key;
                x = left ? x->_M_left : x->_M_right;
            }
            std::_Rb_tree_insert_and_rebalance(y == &h || left, z, y, h);
        } else if (std::_Rb_tree_rebalance_for_erase(z, h) != z) {
            printf("tree: erase returned another node at step %d\n", step);
            g_fail++;
            return;
        }
        in[k] = !in[k];
        if (step % 997) continue;
        int ok = 1, prev = -1, count = 0, want = 0;
        if (h._M_parent) {
            black_height(h._M_parent, &ok);
            ok &= h._M_parent->_M_parent == &h && h._M_parent->_M_color == std::_S_black;
        }
        for (int i = 0; i < K; i++) want += in[i];
        for (std::_Rb_tree_node_base *it = h._M_left; it != &h; it = std::_Rb_tree_increment(it), count++) {
            ok &= static_cast<Node *>(it)->key > prev;
            prev = static_cast<Node *>(it)->key;
        }
        ok &= count == want;
        if (count) ok &= std::_Rb_tree_decrement(&h) == h._M_right;
        if (!ok) {
            printf("tree: broken at step %d\n", step);
            g_fail++;
            return;
        }
    }
    printf("tree: 200000 inserts and erases ok\n");
}

// --- Refcounted strings ------------------------------------------------------------------------------------
static void stress_string() {
    char model[4096];
    size_t len = 0;
    std::string s("");
    for (int step = 0; step < 100000; step++) {
        char buf[16];
        int op = rand() % 7, n = rand() % 12;
        for (int i = 0; i < n; i++) buf[i] = 'a' + rand() % 26;
        if (len + 24 > sizeof model) {
            s.assign("", 0);
            len = 0;
        }
        switch (op) {
        case 0:
            s.append(buf, n);
            memcpy(model + len, buf, n);
            len += n;
            break;
        case 1:
            s.push_back('Z');
            model[len++] = 'Z';
            break;
        case 2: {
            size_t p = len ? rand() % (len + 1) : 0, n1 = rand() % 5;
            s.replace(p, n1, buf, n);
            if (n1 > len - p) n1 = len - p;
            memmove(model + p + n, model + p + n1, len - p - n1);
            memcpy(model + p, buf, n);
            len += n - n1;
            break;
        }
        case 3: {  // shares, then unshares
            std::string c(s);
            c.append(3, 'q');
            s.assign(c);
            memset(model + len, 'q', 3);
            len += 3;
            break;
        }
        case 4: {  // a leaked string is copied, not shared
            std::string c(s);
            s._M_leak_hard();
            std::string d(s);
            s.append("!", 1);
            model[len++] = '!';
            if (d.size() != len - 1 || c.size() != len - 1) g_fail++;
            break;
        }
        case 5:
            if (len) {  // the source inside the string itself
                size_t p = rand() % len, m = len - p > 8 ? 8 : len - p;
                s.append(s.data() + p, m);
                memmove(model + len, model + p, m);
                len += m;
            }
            break;
        case 6:
            if (len) {  // assign from inside the string
                size_t p = rand() % len;
                s.assign(s.data() + p, len - p);
                memmove(model, model + p, len - p);
                len -= p;
            }
            break;
        }
        if (s.size() != len || memcmp(s.data(), model, len) || s.data()[len]) {
            printf("string: wrong after step %d (op %d)\n", step, op);
            g_fail++;
            return;
        }
    }
    printf("string: 100000 edits ok\n");
}

// --- Streams -----------------------------------------------------------------------------------------------
enum {
    kBoolalpha = 1, kDec = 2, kFixed = 4, kHex = 8, kInternal = 16, kLeft = 32, kOct = 64, kRight = 128,
    kScientific = 256, kShowbase = 512, kShowpoint = 1024, kShowpos = 2048, kSkipws = 4096, kUppercase = 16384,
};

// The stringbuf's six pointers (after its vptr) and its vtable slots, as the game's inlined code uses them.
struct Buf {
    void *vptr;
    char *in_beg, *in_cur, *in_end, *out_beg, *out_cur, *out_end;
};
struct Pos {  // fpos<mbstate_t>
    long long off;
    char state[128];
};
typedef Pos (*SeekOff)(void *, long long, int, int);
enum { kSlotSeekoff = 4 };

static unsigned char *ios_of(void *stream) { return (unsigned char *)stream + *(long *)(*(char **)stream - 24); }
static void set_format(void *stream, int flags, long width, long precision, char fill) {
    unsigned char *ios = ios_of(stream);
    *(int *)(ios + gnu::kIosFlagsOffset) = flags;
    *(long *)(ios + gnu::kIosWidthOffset) = width;
    *(long *)(ios + gnu::kIosPrecisionOffset) = precision;
    if (fill) {
        ios[gnu::kIosFillOffset] = fill;
        ios[gnu::kIosFillOffset + 1] = 1;
    }
}
static int state_of(void *stream) { return *(int *)(ios_of(stream) + gnu::kIosStateOffset); }
static long width_of(void *stream) { return *(long *)(ios_of(stream) + gnu::kIosWidthOffset); }
static std::basic_stringbuf<char> *buf_of(void *stream) {
    return (std::basic_stringbuf<char> *)(*(void **)(ios_of(stream) + gnu::kIosStreambufOffset));
}
static void print_str(void *stream) {
    std::string s = buf_of(stream)->str();
    printf("\"%.*s\"", (int)s.size(), s.data());
}
static long long seek(void *stream, long long off, int way, int mode) {
    void *b = buf_of(stream);
    return ((SeekOff)(*(void ***)b)[kSlotSeekoff])(b, off, way, mode).off;
}

static void write_numbers() {
    static const unsigned long ints[] = {0, 1, 42, 255, 1234567890123UL, ~0UL};
    static const int bases[] = {kDec, kHex, kOct, 0};
    static const int int_flags[] = {0, kShowbase, kShowbase | kUppercase, kShowpos};
    static const int adjusts[] = {0, kLeft, kRight, kInternal};
    for (unsigned long v : ints)
        for (int base : bases)
            for (int f : int_flags)
                for (int w = 0; w < 5; w++) {
                    OStr *o = new OStr(std::_S_out);
                    int flags = base | f | (w ? adjusts[w - 1] : 0);
                    set_format(o, flags, w ? 12 : 0, 6, w ? '*' : 0);
                    ((std::ostream *)o)->_M_insert(v);
                    printf("ulong %lu flags %#x width %d: ", v, flags, w ? 12 : 0);
                    print_str(o);
                    printf(" state %d width %ld\n", state_of(o), width_of(o));
                    delete o;
                }

    static const double reals[] = {0.0, -0.0, 1.0, 3.25, -2.5, 0.1, 1e-7, 123456.789, 1234567.0, 1e21, 1e300,
                                   __builtin_inf(), -__builtin_inf(), __builtin_nan("")};
    static const int fields[] = {0, kFixed, kScientific, kFixed | kScientific};
    static const long precisions[] = {0, 1, 6, 17, -1};
    static const int real_flags[] = {0, kShowpos, kShowpoint, kUppercase, kShowpos | kShowpoint | kUppercase};
    for (double v : reals)
        for (int field : fields)
            for (long p : precisions)
                for (int f : real_flags) {
                    OStr *o = new OStr(std::_S_out);
                    set_format(o, kDec | field | f, 0, p, 0);
                    ((std::ostream *)o)->_M_insert(v);
                    printf("double %g flags %#x precision %ld: ", v, kDec | field | f, p);
                    print_str(o);
                    printf("\n");
                    delete o;
                }
    static const double signed_reals[] = {-2.5, 3.25};
    for (double v : signed_reals)
        for (int a : adjusts) {
            OStr *o = new OStr(std::_S_out);
            set_format(o, kDec | kShowpos | a, 10, 3, '_');
            ((std::ostream *)o)->_M_insert(v);
            printf("double %g adjust %#x width 10: ", v, a);
            print_str(o);
            printf("\n");
            delete o;
        }

    static const long widths[] = {0, 2, 6};
    for (long w : widths)
        for (int a : adjusts) {
            OStr *o = new OStr(std::_S_out);
            set_format(o, kDec | a, w, 6, w ? '.' : 0);
            std::__ostream_insert(*(std::ostream *)o, "abc", 3);
            ((std::ostream *)o)->put('|').write("de", 2);
            printf("string width %ld adjust %#x: ", w, a);
            print_str(o);
            printf(" width %ld\n", width_of(o));
            delete o;
        }
}

template <typename V> static void read_one(const char *in, int flags, const char *type) {
    IStr *is = new IStr(std::string(in), std::_S_in);
    set_format(is, flags, 0, 6, 0);
    V v = 77;
    ((std::istream *)is)->_M_extract(v);
    Buf *b = (Buf *)buf_of(is);
    printf("read %s \"%s\" flags %#x: %llu state %d rest \"%.*s\"\n", type, in, flags, (unsigned long long)v,
           state_of(is), (int)(b->in_end - b->in_cur), b->in_cur);
    delete is;
}

static void read_numbers() {
    static const char *inputs[] = {"42", "  42 ", "\t\n7", "-5", "+7", "0x1F", "0X1f", "017", "0", "08", "1e5",
                                   "99999999999999999999", "", "   ", "abc", "12abc", "65535", "65536",
                                   "4294967295", "4294967296", "18446744073709551615", "18446744073709551616",
                                   "0x", "-0", "1 2"};
    static const int bases[] = {kDec, kHex, kOct, 0}, skips[] = {kSkipws, 0};
    for (const char *in : inputs)
        for (int base : bases)
            for (int ws : skips) {
                read_one<unsigned int>(in, base | ws, "uint");
                read_one<unsigned short>(in, base | ws, "ushort");
                read_one<unsigned long long>(in, base | ws, "ullong");
            }
    // one after another, as the game's parsers do
    IStr *is = new IStr(std::string("7 8\n9"), std::_S_in);
    unsigned int a = 0, b = 0, c = 0, d = 5;
    ((std::istream *)is)->_M_extract(a)._M_extract(b)._M_extract(c)._M_extract(d);
    printf("read 4 in a row: %u %u %u %u state %d\n", a, b, c, d, state_of(is));
    delete is;
}

enum { kBeg = 0, kCur = 1, kEnd = 2, kIn = 8, kOut = 16 };

static void string_buffers() {
    OStr *o = new OStr(std::_S_out);
    std::ostream &os = *(std::ostream *)o;
    std::__ostream_insert(os, "hello world", 11);
    printf("tellp %lld, ", seek(o, 0, kCur, kOut));
    printf("seekp(6) %lld, ", seek(o, 6, kBeg, kOut));
    os.write("WORLD", 5);
    print_str(o);
    printf(", seekp(-3, end) %lld, ", seek(o, -3, kEnd, kOut));
    os.put('!');
    print_str(o);
    printf(", seekp(99) %lld, seekg %lld\n", seek(o, 99, kBeg, kOut), seek(o, 0, kBeg, kIn));
    // from the put position ("hello WO!"), the buffer growing (overflow) many times
    for (int i = 0; i < 3000; i++) os.put('a' + i % 26);
    std::string s = buf_of(o)->str();
    int ok = s.size() == 3009;
    for (int i = 0; ok && i < 3000; i++) ok = s.data()[9 + i] == 'a' + i % 26;
    printf("3000 more: size %lu %s, state %d\n", (unsigned long)s.size(), ok ? "in order" : "WRONG", state_of(o));
    if (!ok) g_fail++;
    delete o;

    IStr *is = new IStr(std::string("12 34 56"), std::_S_in);
    unsigned int v = 0;
    printf("seekg(-2, end) %lld: ", seek(is, -2, kEnd, kIn));
    ((std::istream *)is)->_M_extract(v);
    printf("%u, tellg %lld, seekp %lld, ", v, seek(is, 0, kCur, kIn), seek(is, 0, kBeg, kOut));
    print_str(is);
    printf("\n");
    delete is;

    std::basic_ios<char> &ios = *(std::basic_ios<char> *)ios_of(o = new OStr(std::_S_out));
    ios.clear(std::_S_eofbit);
    printf("clear(eof): state %d, widen %c, ", state_of(o), ios.widen('w'));
    ((std::ostream *)o)->put('x');
    printf("put after eof: state %d ", state_of(o));
    print_str(o);
    printf("\n");
    delete o;
}

// A stream buffer's overflow and xsputn (vtable slots 13 and 12) that throw
static int throwing_overflow(void *, int) { throw 7; }
static long throwing_xsputn(void *, const char *, long) { throw 7; }
enum { kSlotXsputn = 12, kSlotOverflow = 13 };

void *operator new(std::size_t, void *p) throw() { return p; }

static void edges() {
    try {
        std::string s((const char *)0, 3);
        printf("string(NULL, 3): made\n");
    } catch (std::exception &e) {
        printf("string(NULL, 3): %s\n", e.what());
    }
    std::string empty((const char *)0, 0);
    printf("string(NULL, 0): size %lu\n", (unsigned long)empty.size());

    // badbit, and the exception goes on only when exceptions() has badbit
    static const char *const ops[] = {"put", "write", "_M_insert", "__ostream_insert"};
    static void *vt[2 + 14];
    for (int mask = 0; mask <= 1; mask++)
        for (int op = 0; op < 4; op++) {
            OStr *o = new OStr(std::_S_out);
            void **b = (void **)buf_of(o), *vptr = *b;
            memcpy(vt, (void **)vptr - 2, sizeof vt);
            vt[2 + kSlotXsputn] = (void *)throwing_xsputn;
            vt[2 + kSlotOverflow] = (void *)throwing_overflow;
            *b = vt + 2;
            *(int *)(ios_of(o) + gnu::kIosExceptionOffset) = mask;  // _S_badbit
            std::ostream &os = *(std::ostream *)o;
            const char *how = "returned";
            try {
                if (op == 0) os.put('x');
                else if (op == 1) os.write("xy", 2);
                else if (op == 2) os._M_insert(42ul);
                else std::__ostream_insert(os, "xy", 2);
            } catch (int) {
                how = "its exception went on";
            } catch (...) {
                how = "another exception";
            }
            printf("%s, the buffer throwing, exceptions() %d: %s, state %d\n", ops[op], mask, how, state_of(o));
            *b = vptr;
            delete o;
        }

    // the words iword() and pword() read before any grows them: zero, whatever the memory held
    alignas(16) static unsigned char mem[sizeof(OStr)];
    memset(mem, 0xa5, sizeof mem);
    OStr *o = new (mem) OStr(std::_S_out);
    const unsigned char *w = ios_of(o) + gnu::kIosLocalWordOffset;
    int zero = 1;
    for (int i = 0; i < 8 * 16; i++) zero &= !w[i];
    printf("a new stream's local words: %s\n", zero ? "zero" : "NOT ZERO");
    if (!zero) g_fail++;
    o->~OStr();
}

int main() {
    srand(1);
    stress_tree();
    stress_string();
    static std::ios_base::Init init;
    write_numbers();
    read_numbers();
    string_buffers();
    edges();
    printf("stress: %s\n", g_fail ? "FAILED" : "ok");
    return g_fail != 0;
}
