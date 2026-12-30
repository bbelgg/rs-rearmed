// C++ as the game has it, for the test of the two C runtime DLLs (pair_probe.c): exceptions, structured exceptions,
// setjmp, run-time types and streams over msvcr100 and msvcp100, by what the game itself imports of them and nothing
// else (win-x86/crt/wine/*.names). Each line it says is compared with what Microsoft's pair made it say
// (pair_answers.txt).
//
// clang builds it for i686-pc-windows-msvc, whose classes, exceptions and type information are Visual C++'s
// (pair_cases.py). There is no header of Microsoft's. The functions are declared here, by the names the DLLs export. The
// layouts are the ones Wine has (dlls/msvcp90/msvcp90.h and ios.c, dlls/msvcrt/cpp.c).
typedef unsigned int size_t;
typedef unsigned long DWORD;
#define IMP __declspec(dllimport)
#define NOINLINE __declspec(noinline)

// SYMBOL, which the compiler calls, jumps through the slot of the import that has another name. (In a section of its own, so
// that the jumps to it are long ones: as Visual C++ has them, and as the recompiler knows a function's handler by them.)
#define THUNK(symbol, import) \
  __asm__(".section .text$t,\"xr\"\n.globl \"" symbol "\"\n\"" symbol "\":\n jmp *\"__imp_" import "\"\n.text\n")

extern "C" {
IMP int __cdecl vsprintf(char *, const char *, __builtin_va_list);
IMP size_t __cdecl strlen(const char *);
IMP void *__cdecl memcpy(void *, const void *, size_t);
IMP void *__cdecl memset(void *, int, size_t);
IMP __declspec(noreturn) void __cdecl longjmp(int *, int);
IMP int __cdecl _setjmp3(int *, int, ...) __attribute__((returns_twice));
IMP int __cdecl _except_handler4_common(size_t *, void(__fastcall *)(size_t), void *, void *, void *, void *);
void *__stdcall GetStdHandle(DWORD);
int __stdcall WriteFile(void *, const void *, DWORD, DWORD *, void *);
void __stdcall RaiseException(DWORD, DWORD, DWORD, const DWORD *);
unsigned long __cdecl _exception_code(void);
void *__cdecl _exception_info(void);
int __cdecl _abnormal_termination(void);
int _fltused = 0;
int __cdecl atexit(void(__cdecl *)()) { return 0; }

// what a program of Visual C++'s has in itself: the stack cookie, and the handler of a function with __try
size_t __security_cookie = 0x5a3c0f17;
void __fastcall __security_check_cookie(size_t) {}
int __cdecl _except_handler4(void *record, void *frame, void *context, void *dispatch) {
  return _except_handler4_common(&__security_cookie, __security_check_cookie, record, frame, context, dispatch);
}
}
THUNK("_GetStdHandle@4", "_GetStdHandle");
THUNK("_WriteFile@20", "_WriteFile");
THUNK("_RaiseException@16", "_RaiseException");
THUNK("__CxxThrowException@8", "__CxxThrowException");
THUNK("___CxxFrameHandler3", "___CxxFrameHandler");

static void say(const char *f, ...) {
  char b[2048];
  DWORD wrote;
  __builtin_va_list ap;
  __builtin_va_start(ap, f);
  int n = vsprintf(b, f, ap);
  __builtin_va_end(ap);
  b[n++] = '\n';
  WriteFile(GetStdHandle((DWORD)-11), b, n, &wrote, 0);
}

// --- the C++ library, as far as the game takes it from the DLLs -------------------------------------------------------
struct __type_info_node { void *first, *next; };
class type_info {
 public:
  virtual ~type_info();
  IMP void __thiscall _type_info_dtor_internal_method();
  IMP bool __thiscall operator==(const type_info &) const;
  IMP bool __thiscall operator!=(const type_info &) const;
  IMP const char *__thiscall _name_internal_method(__type_info_node *) const;
  void *readable;     // the name for people, once it was asked for
  char decorated[1];  // the name as the compiler has it
};
// (the table every type's information points to; nothing calls through it)
__asm__(".section .rdata,\"dr\"\n.globl \"??_7type_info@@6B@\"\n\"??_7type_info@@6B@\": .long 0\n.text\n");
static __type_info_node names;
// An object's own type, by the table it points to: the word before the table leads to it (dlls/msvcrt/cxx.h). The game
// has no typeid of an object, and doesn't import what it would call
static const char *type_of(const void *object) {
  const void *const *table = *(const void *const *const *)object;
  return ((const type_info *)((const void *const *)table[-1])[3])->decorated;
}

namespace std {
using ::type_info;
class exception {
 public:
  IMP exception();
  IMP exception(const char *const &);
  IMP exception(const char *const &, int);  // the text is not copied
  IMP exception(const exception &);
  virtual ~exception();
  IMP virtual const char *what() const;
 private:
  const char *text;
  int own;
};
IMP void __cdecl _Xlength_error(const char *);
IMP void __cdecl _Xout_of_range(const char *);
IMP bool __cdecl uncaught_exception();
typedef void(__cdecl *new_handler)();
IMP new_handler __cdecl set_new_handler(new_handler);
}
// (msvcr100 has one function for several destructors, and the game's import table has it by this name)
THUNK("??1exception@std@@UAE@XZ", "??1__non_rtti_object@std@@UAE@XZ");

IMP void *__cdecl operator new(size_t);
IMP void __cdecl operator delete(void *);
IMP void *__cdecl operator new[](size_t);
IMP void __cdecl operator delete[](void *);
inline void __cdecl operator delete(void *p, size_t) { operator delete(p); }

// --- exceptions -------------------------------------------------------------------------------------------------------
static int alive, made;
struct Counted {
  int v;
  Counted(int x) : v(x) { alive++, made++; }
  Counted(const Counted &o) : v(o.v + 1000) { alive++, made++; }
  ~Counted() { alive--; }
};
struct Says {
  const char *name;
  Says(const char *n) : name(n) {}
  ~Says() { say("  %s unwound, uncaught %d", name, (int)std::uncaught_exception()); }
};
struct Top { virtual ~Top() {} virtual int id() { return 1; } int t; };
struct Left : virtual Top { int id() { return 2; } int l; };
struct Right : virtual Top { int id() { return 3; } int r; };
struct Bottom : Left, Right { int id() { return 4; } int b; };
struct Error : std::exception {
  int code;
  Error(int c) : std::exception("an error of ours"), code(c) {}
};
struct Special : Error {
  Special(int c) : Error(c * 2) {}
  const char *what() const { return "a special one"; }
};

NOINLINE static void throws(int k) {
  Says s("the thrower");
  static Bottom bottom;
  switch (k) {
    case 0: throw 42;
    case 1: throw Counted(7);
    case 2: throw Error(5);
    case 3: throw Special(6);
    case 4: throw "a text";
    case 5: throw (Left *)&bottom;
    case 6: throw Bottom();
    case 7: throw 2.5;
    case 8: std::_Xlength_error("too long");
    case 9: std::_Xout_of_range("out of range");
    case 10: throw 9u;
    case 11: throw (Counted *)0;
    case 12: say("  new gave %d", operator new(0x7ffffff0u) != 0);
  }
}
NOINLINE static void between(int k) {
  Says s("the one between");
  Counted local(100 + k);
  try {
    throws(k);
    say("  nothing was thrown");
  } catch (float) {
    say("  no: float");
  } catch (char) {
    say("  no: char");
  }
}
NOINLINE static void catches(int k) {
  try {
    between(k);
  } catch (int v) {
    say("  int %d", v);
  } catch (Counted &o) {
    say("  Counted %d, %d alive", o.v, alive);
  } catch (Error &e) {
    say("  Error %d \"%s\"", e.code, e.what());
  } catch (const std::exception &e) {
    say("  exception \"%s\" %s", e.what(), type_of(&e));
  } catch (const char *s) {
    say("  text \"%s\"", s);
  } catch (Top *t) {
    say("  Top * %d", t->id());
  } catch (Top &t) {
    say("  Top & %d", t.id());
  } catch (Counted *o) {
    say("  Counted * %d", o != 0);
  } catch (...) {
    say("  something else, uncaught %d", (int)std::uncaught_exception());
  }
  say("  %d alive", alive);
}

NOINLINE static int again(int k) {  // a catch block that throws: what it caught, or another
  int r = 0;
  try {
    try {
      Says s("the inner try");
      throw Counted(k);
    } catch (Counted &o) {
      say("  caught %d", o.v);
      o.v += 5;
      if (k & 1) throw;
      if (k & 2) throw Error(o.v);
      r = 1;
    }
    r += 10;
  } catch (Counted &o) {
    r = o.v;
    say("  thrown again %d", o.v);
  } catch (Error &e) {
    r = e.code;
    say("  another %d", e.code);
  }
  say("  %d alive, %d", alive, r);
  return r;
}
NOINLINE static void inside() {  // a try inside a catch, and a copy that is caught by value
  try {
    throw 1;
  } catch (int a) {
    try {
      try {
        throw Counted(a + 1);
      } catch (Counted o) {
        say("  by value %d, %d alive", o.v, alive);
        throw;
      }
    } catch (Counted &o) {
      say("  and once more %d, %d alive", o.v, alive);
    }
    try {
      throws(3);
    } catch (std::exception e) {
      say("  cut down to its base \"%s\"", e.what());
    }
    say("  still in the first catch %d", a);
  }
  say("  %d alive", alive);
}
struct ThrowsInside {
  ~ThrowsInside() {
    try {
      throw 77;
    } catch (int v) {
      say("  thrown and caught in a destructor %d, uncaught %d", v, (int)std::uncaught_exception());
    }
  }
};
NOINLINE static void while_unwinding() {
  try {
    ThrowsInside t;
    throw Counted(3);
  } catch (Counted &o) {
    say("  the outer one is still %d", o.v);
  }
  say("  %d alive", alive);
}
NOINLINE static int in_a_loop() {
  int sum = 0;
  for (int k = 0; k < 60; k++) {
    try {
      if (k % 3 == 0) throw k;
      if (k % 3 == 1) throw Counted(k);
      sum++;
    } catch (int v) {
      if (v == 33) continue;
      sum += v;
    } catch (Counted &o) {
      if (o.v == 52) break;
      sum += 2 * o.v;
    }
  }
  return sum;
}
// Whether the stack is where it was after each round of a loop: a catch block with a try of its own, left by an
// exception that a catch of the same function takes
NOINLINE static size_t stack_at(volatile int x) { return (size_t)&x; }
NOINLINE static int stack_moves() {
  size_t first = 0;
  int moved = 0;
  for (int k = 0; k < 40; k++) {
    try {
      try {
        throw k;
      } catch (int v) {
        try {
          if (v & 1) throw Counted(v);
        } catch (Counted &) {
        }
        throw Error(v);
      }
    } catch (Error &) {
    }
    size_t at = stack_at(k);
    if (!first) first = at;
    moved += at != first;
  }
  return moved;
}
NOINLINE static int deep(int n) {
  Counted c(n);
  if (!n) throw Error(9);
  try {
    return deep(n - 1) + 1;
  } catch (Counted &) {
    return -1;
  }
}
static void exceptions() {
  for (int k = 0; k <= 12; k++) {
    say("throw %d", k);
    catches(k);
  }
  say("throwing in a catch");
  for (int k = 0; k < 4; k++) again(k);
  say("a try in a catch");
  inside();
  say("a throw in a destructor");
  while_unwinding();
  say("in a loop %d, %d alive", in_a_loop(), alive);
  say("the stack moved %d times", stack_moves());
  try {
    deep(20);
  } catch (Error &e) {
    say("20 frames up %d, %d alive of %d", e.code, alive, made);
  }
}

// --- structured exceptions, setjmp ------------------------------------------------------------------------------------
struct Record { DWORD code, flags; Record *next; void *at; DWORD n, info[15]; };
struct Pointers { Record *record; void *context; };
static int filter(DWORD code, void *info, int depth) {
  Record *r = ((Pointers *)info)->record;
  say("  filter %d: 0x%x with %u, 0x%x", depth, (unsigned)code, (unsigned)r->n, r->n ? (unsigned)r->info[0] : 0);
  return code == 0xe0001000u + depth;
}
NOINLINE static void raises(DWORD code) {
  DWORD a[2] = {0x55, 0x66};
  RaiseException(code, 0, 2, a);
  say("  the raiser went on");
}
NOINLINE static int trying(DWORD code) {
  int r = 0;
  __try {
    __try {
      __try {
        raises(code);
        r |= 0x100;
      } __finally {
        r |= 1;
        say("  finally, abnormal %d", _abnormal_termination() != 0);
      }
    } __except (filter(_exception_code(), _exception_info(), 1)) {
      r |= 2;
      say("  the inner handler: 0x%x", (unsigned)_exception_code());
    }
    r |= 4;
  } __except (filter(_exception_code(), _exception_info(), 2)) {
    r |= 8;
    say("  the outer handler");
  }
  return r;
}
NOINLINE static int goes_on() {
  __try {
    raises(0xe0002000u);
    return 1;
  } __except (-1) {
    return 2;
  }
}
NOINLINE static int cxx_in_try() {
  __try {
    throws(1);
  } __except (_exception_code() == 0xe06d7363u) {
    return 5;
  }
  return 0;
}
NOINLINE static int raise_in_cxx() {
  try {
    Says s("a C++ frame");
    raises(0xe0003000u);
  } catch (int) {
    return 1;
  }
  return 2;
}
NOINLINE static int raise_through_cxx() {
  __try {
    return raise_in_cxx();
  } __except (1) {
    return 9;
  }
}
NOINLINE static void jumps_back(int *buf, int frames, int v) {
  if (frames) jumps_back(buf, frames - 1, v);
  longjmp(buf, v);
}
NOINLINE static void jumps_over_cxx(int *buf) {
  Says s("a frame that is jumped over");
  jumps_back(buf, 0, 6);
}
NOINLINE static int jumps() {
  int buf[16];
  volatile int round = 0, all = 0;
  int v = _setjmp3(buf, 0);
  all = all * 10 + v;
  switch (++round) {
    case 1: jumps_back(buf, 3, 2);
    case 2: jumps_back(buf, 0, 0);  // (which is a 1 there)
    case 3: jumps_over_cxx(buf);
  }
  return all;
}
static void structured() {
  for (int k = 1; k < 3; k++) say("  -> 0x%x", trying(0xe0001000u + k));
  say("a filter that goes on %d", goes_on());
  say("a C++ exception at a __try %d, %d alive", cxx_in_try(), alive);
  say("a raised one through a C++ function %d", raise_through_cxx());
  say("longjmp %d", jumps());
}

// --- run-time types ---------------------------------------------------------------------------------------------------
struct Plain { virtual void f() {} };
struct One : Plain { int x; };
struct Two : One { int y; };
struct Other { virtual void g() {} };
struct Mixed : Two, Other {};
static void types() {
  Mixed m;
  One one;
  Bottom b;
  Plain *p = &m, *q = &one, *none = 0;
  Other *o = &m;
  Top *t = &b;
  say("  down %d %d, across %d %d", dynamic_cast<Two *>(p) == &m, dynamic_cast<Two *>(q) != 0, dynamic_cast<Other *>(p) == o,
      dynamic_cast<Two *>(o) == &m);
  say("  from a virtual base %d %d %d, of nothing %d", dynamic_cast<Left *>(t) == &b, dynamic_cast<Right *>(t) == &b,
      dynamic_cast<Bottom *>(t)->id(), dynamic_cast<Two *>(none) != 0);
  say("  the same %d %d %d", typeid(Mixed) == typeid(Mixed), typeid(Mixed) != typeid(Two), typeid(int) == typeid(unsigned));
  say("  names \"%s\" \"%s\" \"%s\" \"%s\"", typeid(Mixed)._name_internal_method(&names),
      typeid(std::exception)._name_internal_method(&names), typeid(int *)._name_internal_method(&names),
      typeid(void (*)(int, const char *))._name_internal_method(&names));
  const char *kept = typeid(Mixed)._name_internal_method(&names);
  say("  a name is kept %d", typeid(Mixed)._name_internal_method(&names) == kept);
  const_cast<type_info &>(typeid(Mixed))._type_info_dtor_internal_method();
  say("  and made again once it is gone \"%s\"", typeid(Mixed)._name_internal_method(&names));
}

// --- streams: a buffer of this file's over msvcp100's classes, as the game's string streams are -----------------------
namespace std {
typedef long long streamoff, streamsize;
template <class C> struct char_traits {};
template <class S> class fpos {
 public:
  streamoff off;
  long long pos;
  S state;
  fpos(streamoff o = 0) : off(o), pos(0), state(0) {}
};
struct locale;
class ios_base {
 public:
  virtual ~ios_base();
  __declspec(align(8)) size_t number;
  int state, except, flags;
  streamsize precision, width;
  void *words, *calls;
  locale *loc;
 protected:
  ios_base();
};
template <class C, class T> class basic_streambuf {
 public:
  IMP virtual ~basic_streambuf();
  IMP virtual void _Lock();
  IMP virtual void _Unlock();
  IMP int sputc(C);
  IMP streamsize sputn(const C *, streamsize);
 protected:
  IMP basic_streambuf();
  virtual int overflow(int) = 0;
  virtual int pbackfail(int) = 0;
  virtual streamsize showmanyc() { return 0; }
  virtual int underflow() = 0;
  IMP virtual int uflow();
  IMP virtual streamsize xsgetn(C *, streamsize);
  IMP virtual streamsize xsputn(const C *, streamsize);
  virtual fpos<int> seekoff(streamoff, int, int) = 0;
  virtual fpos<int> seekpos(fpos<int>, int) = 0;
  IMP virtual basic_streambuf *setbuf(C *, streamsize);
  virtual int sync() { return 0; }
  virtual void imbue(const locale &) {}
  IMP C *_Pninc();  // the next place to write to, taken
 public:
  void *lock;
  C *gfirst, *pfirst, **gfirst_at, **pfirst_at, *gnext, *pnext, **gnext_at, **pnext_at;
  int gleft, pleft, *gleft_at, *pleft_at;
  locale *loc;
};
template <class C, class T> class basic_ios : public ios_base {
 public:
  IMP virtual ~basic_ios();
  IMP void clear(int, bool = false);
  IMP void setstate(int, bool = false);
  basic_streambuf<C, T> *buffer;
  void *tied;
  C fill;
 protected:
  IMP basic_ios();
};
template <class C, class T> class basic_ostream : virtual public basic_ios<C, T> {
 public:
  IMP basic_ostream(basic_streambuf<C, T> *, bool = false);
  virtual ~basic_ostream() {}
  IMP void _Osfx();  // after an insertion
  IMP basic_ostream &operator<<(unsigned short);
  IMP basic_ostream &operator<<(unsigned int);
  IMP basic_ostream &operator<<(double);
  IMP basic_ostream &put(C);
  IMP basic_ostream &write(const C *, streamsize);
  IMP basic_ostream &flush();
  IMP basic_ostream &seekp(streamoff, int);
};
template <class C, class T> class basic_istream : virtual public basic_ios<C, T> {
 public:
  IMP basic_istream(basic_streambuf<C, T> *, bool = false, bool = false);
  virtual ~basic_istream() {}
  IMP basic_istream &operator>>(basic_ios<C, T> &(__cdecl *)(basic_ios<C, T> &));
  IMP basic_istream &operator>>(unsigned short &);
  IMP basic_istream &operator>>(unsigned int &);
  IMP basic_istream &operator>>(unsigned long long &);
  IMP basic_istream &read(C *, streamsize);
  IMP basic_istream &seekg(streamoff, int);
  IMP fpos<int> tellg();
  streamsize count;
};
template <class C, class T> class basic_iostream : public basic_istream<C, T>, public basic_ostream<C, T> {
 public:
  IMP basic_iostream(basic_streambuf<C, T> *);
  IMP virtual ~basic_iostream();
};
template <class A> struct _Smanip { void(__cdecl *f)(ios_base &, A); A a; };
IMP _Smanip<streamsize> __cdecl setw(streamsize);
extern IMP const streamoff _BADOFF;
struct _Lockit { IMP _Lockit(int); IMP ~_Lockit(); int n; };
struct _Container_base12 { IMP _Container_base12(); IMP ~_Container_base12(); void *proxy; };
}
typedef std::char_traits<char> traits;
typedef std::basic_ios<char, traits> ios;
typedef std::basic_ostream<char, traits> ostream;
typedef std::basic_istream<char, traits> istream;
enum { EOFBIT = 1, FAILBIT = 2, BADBIT = 4 };
enum { SKIPWS = 1, UNITBUF = 2, UPPERCASE = 4, SHOWBASE = 8, SHOWPOINT = 0x10, SHOWPOS = 0x20, LEFT = 0x40, RIGHT = 0x80,
       INTERNAL = 0x100, ADJUST = 0x1c0, DEC = 0x200, OCT = 0x400, HEX = 0x800, SCIENTIFIC = 0x1000, FIXED = 0x2000 };

class Text : public std::basic_streambuf<char, traits> {  // 512 characters to read and to write
 public:
  char all[512], *end;  // the end of what was ever written
  Text(const char *s) {
    int n = (int)strlen(s);
    memset(all, 0, sizeof all);
    memcpy(all, s, n);
    end = all + n;
    *gfirst_at = *gnext_at = *pfirst_at = *pnext_at = all;
    *gleft_at = n;
    *pleft_at = sizeof all;
  }
  void written() { if (*pnext_at > end) end = *pnext_at; }
  int overflow(int c) {
    if (c == -1 || *pleft_at <= 0) return -1;
    *_Pninc() = (char)c;
    return c;
  }
  int underflow() {
    written();
    *gleft_at = (int)(end - *gnext_at);
    return *gleft_at > 0 ? (unsigned char)**gnext_at : -1;
  }
  int pbackfail(int) { return -1; }
  // from the start (0), the place (1) or the end (2); which: the place to read at (1), to write at (2)
  std::fpos<int> seekoff(std::streamoff by, int from, int which) {
    written();
    std::streamoff to = by + (from == 0 ? 0 : from == 2 ? end - all : (which & 1 ? *gnext_at : *pnext_at) - all);
    if (to < 0 || to > end - all) return std::fpos<int>(std::_BADOFF);
    if (which & 1) *gnext_at = all + to, *gleft_at = (int)(end - *gnext_at);
    if (which & 2) *pnext_at = all + to, *pleft_at = (int)(all + sizeof all - *pnext_at);
    return std::fpos<int>(to);
  }
  std::fpos<int> seekpos(std::fpos<int> p, int which) { return seekoff(p.off + p.pos, 0, which); }
};
class Stream : public std::basic_iostream<char, traits> {
 public:
  Text text;
  Stream(const char *s = "") : std::basic_iostream<char, traits>(&text), text(s) {}
  const char *all() { return text.written(), *text.end = 0, text.all; }
  ostream &out() { return *this; }
};
static ios &__cdecl in_hex(ios &s) {
  s.flags = s.flags & ~(DEC | OCT) | HEX;
  return s;
}
// A text put into a stream, as the standard has it: under the buffer's lock, filled up to the width, which is 0 after it
static ostream &operator<<(ostream &o, const char *s) {
  std::streamsize n = strlen(s), fill = o.width > n ? o.width - n : 0;
  bool good = true, left = (o.flags & ADJUST) == LEFT;
  o.buffer->_Lock();
  if (!left) for (; fill && good; fill--) good = o.buffer->sputc(o.fill) != -1;
  if (good) good = o.buffer->sputn(s, n) == n;
  for (; fill && good; fill--) good = o.buffer->sputc(o.fill) != -1;
  o.width = 0;
  o.setstate(good ? 0 : BADBIT);
  if (!std::uncaught_exception()) o._Osfx();
  o.buffer->_Unlock();
  return o;
}
static void state(const char *what, ios &s) {
  say("  %s: state %d, throws at %d, flags 0x%x, precision %d, width %d, fill %d", what, s.state, s.except, s.flags,
      (int)s.precision, (int)s.width, s.fill);
}

NOINLINE static void doubles(int flags, int precision) {
  static const double d[] = {0,    -0.0, 1,      -1,         0.1,       2.5,   3.14159265358979, 1e10,
                             1e15, 1e16, 1.5e-7, 123456.789, 1234567.0, 1e300, -4.9e-324,        1e100};
  Stream s;
  for (int k = 0; k < 16; k++) {
    if ((d[k] > 1e50) && (flags & FIXED)) continue;  // (hundreds of digits)
    s.flags = s.flags & (SKIPWS | DEC) | flags;
    s.precision = precision;
    if (k & 1) s.width = 14, s.fill = '*';
    (s.out() << d[k]).put(' ');
  }
  say("  0x%x, %d: \"%s\"", flags, precision, s.all());
}
NOINLINE static void wholes(int flags) {
  static const unsigned v[] = {0, 1, 255, 65535, 1234567, 0x7fffffff, 0xffffffffu};
  Stream s;
  for (int k = 0; k < 7; k++) {
    s.flags = flags | SKIPWS;
    if (k & 1) {
      std::_Smanip<std::streamsize> w = std::setw(12);
      w.f(s, w.a);
      s.fill = '.';
    }
    (s.out() << v[k]).put(' ');
    (s.out() << (unsigned short)v[k]).put('|');
  }
  say("  0x%x: \"%s\"", flags, s.all());
}
NOINLINE static void put_into_streams() {
  static const int real[] = {0, FIXED, SCIENTIFIC, SHOWPOINT, SHOWPOS, UPPERCASE | SCIENTIFIC, FIXED | SHOWPOINT,
                             SCIENTIFIC | FIXED, SHOWPOS | FIXED | INTERNAL, LEFT, RIGHT, INTERNAL | SHOWPOS};
  static const int whole[] = {DEC, HEX, OCT, HEX | SHOWBASE, OCT | SHOWBASE, HEX | SHOWBASE | UPPERCASE, DEC | SHOWPOS, 0,
                              HEX | SHOWBASE | INTERNAL, DEC | LEFT};
  Stream s;
  state("a new one", s);
  for (int f = 0; f < 12; f++) doubles(real[f], 6), doubles(real[f], 0), doubles(real[f], 12);
  for (int f = 0; f < 10; f++) wholes(whole[f]);
  s.width = 10;
  s.out() << "right" << "|";
  s.flags |= LEFT;
  s.width = 10;
  (s.out() << "left" << "|").write("written", 7).flush();
  s.seekp(3, 0).put('#');
  s.seekp(0, 2).put('$');
  state("written to", s);
  say("  \"%s\" read up to %d", s.all(), (int)s.tellg().off);
  s.seekp(-100, 1);
  state("sought before the start", s);
  s.put('x');
  s.clear(0);
  say("  \"%s\"", s.all());
}
// What was found where a number's text is half way between two (its digits are printf's), and a stream that another is
// tied to: each use of the one writes the other out
class Counts : public Text {
 public:
  int syncs, locks;
  Counts(const char *s) : Text(s), syncs(0), locks(0) {}
  void _Lock() { locks++, std::basic_streambuf<char, traits>::_Lock(); }
  int sync() { return syncs++, 0; }
};
class Other_stream : public std::basic_iostream<char, traits> {
 public:
  Counts text;
  Other_stream(const char *s = "") : std::basic_iostream<char, traits>(&text), text(s) {}
  ostream &out() { return *this; }
};
NOINLINE static void more_written() {
  static const double d[] = {1234565, 0.1234565, 2.5,    1.0000005, 999999.5, 9.9999995, 0.00001234565,
                             1e-5,    0.0001,    1e21,   5e-324,    123456789012.5};
  for (int precision = 1; precision < 18; precision += 5) {
    Stream s;
    s.precision = precision;
    for (int k = 0; k < 12; k++) (s.out() << d[k]).put(' ');
    s.flags = SKIPWS | DEC | FIXED;
    for (int k = 0; k < 12; k++) if (d[k] > 1e-6 && d[k] < 1e15) (s.out() << d[k]).put(' ');
    say("  to %d digits: \"%s\"", precision, s.all());
  }
  Stream s;
  s.fill = '_';
  s.flags = OCT | SHOWBASE | INTERNAL, s.width = 9;
  (s.out() << 64u).put('|');
  s.flags = DEC | SHOWPOS | SHOWBASE | LEFT, s.width = 9;
  (s.out() << 64u).put('|');
  s.flags = HEX | SHOWBASE | INTERNAL, s.width = 9;
  (s.out() << 0u).put('|');
  s.flags = DEC, s.width = -5;
  s.out() << 7u << "|";
  say("  \"%s\", width %d", s.all(), (int)s.width);
  Other_stream first, then("12 13");
  then.tied = &first.out();
  unsigned a = 0, b = 0;
  then >> a >> b;
  then.out() << 5u;
  first.flags |= UNITBUF;
  first.out() << 5u << 2.5;
  first.out().put('x').write("yz", 2);
  say("  tied: %u %u, written out %d and %d times, locked %d and %d", a, b, first.text.syncs, then.text.syncs,
      first.text.locks, then.text.locks);
  state("the second", then);
}
NOINLINE static void take_from_streams() {
  static const char *const t[] = {
      "12 34 56", "  7,8", "abc", "65536 1", "4294967296 5", "18446744073709551616", "0x1f 0X2G", "-1 -5 -9", "", "+3 077 08",
      "99999999999999999999999 1", "1,234,567 8", "12abc"};
  for (int k = 0; k < 13; k++)
    for (int f = 0; f < 3; f++) {
      Stream s(t[k]);
      unsigned short a = 7;
      unsigned b = 8;
      unsigned long long c = 9;
      s.flags = SKIPWS | (f == 0 ? DEC : f == 1 ? HEX : 0);
      s >> a;
      int after_a = s.state;
      if (after_a == FAILBIT) s.clear(0);
      s >> b;
      int after_b = s.state;
      if (after_b & ~EOFBIT) s.clear(0);
      s >> c;
      say("  \"%s\" %d: %u/%d %u/%d %I64u/%d, read up to %d", t[k], f, a, after_a, b, after_b, c, s.state, (int)s.tellg().off);
    }
  Stream h("ff 10 zz");
  unsigned x = 0, y = 0;
  h >> in_hex >> x >> y;
  say("  in hexadecimal %x %x", x, y);
  char b[16] = "";
  Stream r("0123456789");
  r.read(b, 4);
  say("  read \"%.4s\", %d", b, (int)r.count);
  r.seekg(2, 1).read(b, 8);
  say("  read \"%.4s\", %d", b, (int)r.count);
  state("read past the end", r);
  r.clear(0);
  r.seekg(-3, 2);
  say("  at %d", (int)r.tellg().off);
  r.seekg(55, 0);
  state("sought past the end", r);
  say("  at %d, nowhere is %d", (int)r.tellg().off, (int)std::_BADOFF);
  static const char *const odd[] = {"0x", "0xg", "-", "+ 5", "--5", "00x5", "-65535", "-65536", "-4294967295", "-4294967296",
                                    "0777777 7", "000000000000000000000000000000000000000000000000000000000012 1", "\t\r\n\v\f 9",
                                    "5\xa0" "6", "1e5"};
  for (int k = 0; k < 15; k++)
    for (int f = 0; f < 3; f++) {
      Stream s(odd[k]), t(odd[k]);
      unsigned short a = 7;
      unsigned b = 8;
      s.flags = t.flags = SKIPWS | (f == 0 ? DEC : f == 1 ? HEX : 0);
      s >> a, t >> b;
      say("  %d, %d: %u/%d %u/%d", k, f, a, s.state, b, t.state);
    }
  Stream n(" 5");
  n.flags = DEC;
  n >> x;
  say("  without skipping %d", n.state);
}
NOINLINE static void streams_that_throw() {
  Stream s;
  s.except = BADBIT;
  try {
    s.setstate(FAILBIT);
    say("  a state it doesn't throw at");
    s.setstate(BADBIT);
    say("  no");
  } catch (std::exception &e) {
    say("  setstate: \"%s\" %s", e.what(), type_of(&e));
  }
  state("after it", s);
  Stream j("junk");
  unsigned v = 1;
  j.except = FAILBIT;
  try {
    j >> v;
    say("  no %u", v);
  } catch (std::exception &e) {
    say("  a number that is none: \"%s\" %s, %u", e.what(), type_of(&e), v);
  }
  try {
    char b[9];
    j.clear(0);
    j.except = EOFBIT;
    j.read(b, 9);
    say("  no");
  } catch (std::exception &e) {
    say("  read: \"%s\"", e.what());
  }
  for (int k = 0; k < 4; k++) {  // a stream with a failure in it, or no room, asked to throw
    Stream f("5");
    f.state = k < 2 ? BADBIT : 0;
    if (k > 1) *f.text.pleft_at = 0, *f.text.gleft_at = 0, f.text.end = f.text.all;
    f.except = BADBIT | FAILBIT;
    try {
      if (k == 0) f.out() << 5u;
      else if (k == 1) f.seekg(0, 0);
      else if (k == 2) f.out().write("abc", 3);
      else f >> v;
      say("  %d: nothing", k);
    } catch (std::exception &e) {
      say("  %d: %s, state %d", k, type_of(&e), f.state);
    }
  }
}

// An exception that isn't C++'s, raised in the buffer: the stream doesn't take it, and the buffer is given back
class Raises : public Text {
 public:
  int locks, unlocks;
  Raises() : Text("12"), locks(0), unlocks(0) {}
  void _Lock() { locks++, std::basic_streambuf<char, traits>::_Lock(); }
  void _Unlock() { unlocks++, std::basic_streambuf<char, traits>::_Unlock(); }
  int overflow(int) { return raises(0xe0004000u), -1; }
  int underflow() { return raises(0xe0004000u), -1; }
  int sync() { return raises(0xe0004000u), -1; }
};
class Raising : public std::basic_iostream<char, traits> {
 public:
  Raises text;
  Raising() : std::basic_iostream<char, traits>(&text) { *text.pleft_at = 1; }
  ostream &out() { return *this; }
};
static Raising *raising;
static unsigned taken;
static int use;
NOINLINE static int uses() {
  Raising &s = *raising;
  if (use == 0) s.out() << 567u;
  else if (use == 1) s.out() << 2.5;
  else if (use == 2) s.out().write("abc", 3);
  else if (use == 3) s.out().put('a').put('b');
  else if (use == 4) s >> taken;
  else if (use == 5) s.out().flush();
  else s.out() << 5u;
  return 0;
}
NOINLINE static int raised() {
  __try {
    return uses();
  } __except (1) {
    return 9;
  }
}
NOINLINE static void streams_that_raise() {
  for (use = 0; use < 8; use++) {
    Raising s, tied;
    raising = &s, taken = 7;
    if (use == 6) s.flags |= UNITBUF;
    if (use == 7) s.tied = &tied.out();
    s.width = 2;
    int r = raised();
    say("  raised in it, %d: %d, state %d, width %d, locked %d, unlocked %d, %u", use, r, s.state, (int)s.width,
        s.text.locks, s.text.unlocks, taken);
  }
}

// --- the rest ---------------------------------------------------------------------------------------------------------
static int asked;
static void __cdecl no_memory() {
  say("  the new handler");
  if (++asked == 2) std::set_new_handler(0);
}
static void rest() {
  {
    std::_Lockit a(0), b(0), d(3);
    std::_Container_base12 c;
    say("  locks taken twice, a container's proxy %d", c.proxy != 0);
  }
  std::set_new_handler(no_memory);
  try {
    say("  no %d", operator new(0x7ffffff0u) != 0);
  } catch (std::exception &e) {
    say("  new: \"%s\" %s after %d", e.what(), type_of(&e), asked);
  }
  say("  a handler left %d", std::set_new_handler(0) != 0);
  static const char *const ours = "a text of ours", *const other = "one";
  std::exception none, a(other), b(a), c(ours, 1), d(c);
  say("  \"%s\" \"%s\" \"%s\" \"%s\" \"%s\", copied %d %d", none.what(), a.what(), b.what(), c.what(), d.what(),
      a.what() != other, c.what() != ours);
}

#include "pair_cases_eh.h"

// --- what the probe calls ---------------------------------------------------------------------------------------------
// a constant answer for each kind of work, to run on several threads at once
NOINLINE static int work(int k) {
  int r = 0;
  switch (k % 8) {
    case 0:
      for (int n = 0; n < 200; n++)
        try { throw n; } catch (int v) { r += v; }
      break;
    case 1:
      for (int n = 0; n < 200; n++)
        try { Counted c(n); throw Error(n); } catch (std::exception &e) { r += (int)strlen(e.what()); }
      break;
    case 2: {
      Mixed m;
      Plain *p = &m;
      for (int n = 0; n < 2000; n++) r += dynamic_cast<Other *>(p) != 0;
      break;
    }
    case 3:
      for (int n = 0; n < 100; n++) { Stream s; s.out() << 2.5 << (unsigned)n; r += s.all()[(n % 4)]; }
      break;
    case 4:
      for (int n = 0; n < 100; n++) { Stream s("123456 789"); unsigned a, b; s >> a >> b; r += a + b; }
      break;
    case 5:
      for (int n = 0; n < 5000; n++) { char *p = new char[24 + (n & 255)]; p[0] = 1; r += p[0]; delete[] p; }
      break;
    case 6:
      for (int n = 0; n < 20; n++)
        try { up_again(12, n % 5); } catch (Counted &o) { r += o.v; }
      break;
    case 7: r = casting(500); break;
  }
  return r;
}
extern "C" __declspec(dllexport) int __cdecl pair_work(int k) { return work(k); }
extern "C" __declspec(dllexport) void __cdecl pair_cases(int k) {
  switch (k) {
    case 0: exceptions(); break;
    case 1: structured(); break;
    case 2: types(); break;
    case 3: put_into_streams(), more_written(); break;
    case 4: take_from_streams(); break;
    case 5: streams_that_throw(), streams_that_raise(); break;
    case 6: rest(); break;
    case 7: more_exceptions(); break;
    case 8: more_casts(); break;
    case 9: refused(); break;
    case 10: throwing_buffers(); break;
    case 11: case 12: case 13: case 14: case 15: case 16: case 17: case 18: case 19:
    case 20: case 21: case 22: case 23: ends(k - 11); break;
  }
}
extern "C" int __stdcall start(void *, unsigned long, void *) { return 1; }
