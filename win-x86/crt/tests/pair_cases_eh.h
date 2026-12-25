// pair_cases.cpp's harder part of exceptions and casts, for the native ones (win-x86/shims/win32_crteh.c): what is thrown
// again and from where, catches in catches, what a handler takes and what it doesn't, structured and C++ frames mixed,
// jumps out of handlers, and dynamic_cast over every kind of base. Included there, whose types and words it uses.

// --- which handler takes it -------------------------------------------------------------------------------------------
struct Base { int a; virtual int id() { return 10; } Base() : a(1) {} };
struct LeftOf : Base { int l; int id() { return 11; } };
struct RightOf : Base { int r; int id() { return 12; } };
struct Twice : LeftOf, RightOf { int id() { return 13; } };      // two Bases: neither is meant by a Base &
struct Hidden : private Base { int h; int id() { return 14; } Base *base() { return this; } };
struct Pad { int p[3]; Pad() { p[0] = 6; } virtual ~Pad() {} };
struct Far : Pad, Error { Far(int c) : Error(c) { p[0] = 7; } const char *what() const { return "a far one"; } };
struct Virtual : virtual Counted { int more; Virtual(int v) : Counted(v), more(v * 2) {} Virtual(const Virtual &o) : Counted(o), more(o.more) {} };
struct Below : Pad, Virtual { Below(int v) : Counted(v), Virtual(v) {} };
enum Colour { RED = 3 };
static int cell = 5;

NOINLINE static void throw_kind(int k) {
  static Bottom bottom;
  static Far far(20);
  static Twice twice;
  Counted local(k);
  switch (k) {
    case 0: throw (const Left *)&bottom;
    case 1: throw (Bottom *)0;
    case 2: throw &bottom;
    case 3: throw &cell;
    case 4: throw (const int *)&cell;
    case 5: throw Twice();
    case 6: throw &twice;
    case 7: throw Hidden();
    case 8: throw Far(21);
    case 9: throw &far;
    case 10: throw Virtual(30);
    case 11: throw Below(31);
    case 12: throw RED;
    case 13: throw 'c';
    case 14: throw 5ull;
    case 15: throw 1.5f;
    case 16: throw throw_kind;
    case 17: throw (void *)&cell;
    case 18: throw (volatile int *)&cell;
    case 19: throw true;
    case 20: throw std::exception();
  }
}
NOINLINE static void by_pointer(int k) {
  try { throw_kind(k); }
  catch (Top *t) { say("  Top * %d", t ? t->id() : 0); }
  catch (const Top *t) { say("  const Top * %d", const_cast<Top *>(t)->id()); }
  catch (int *p) { say("  int * %d", *p); }
  catch (Base *b) { say("  Base * %d", b->id()); }
  catch (Pad *p) { say("  Pad * %d", p->p[0]); }
  catch (void *p) { say("  void * %d", p == &cell); }
  catch (const void *p) { say("  const void * %d", p == &cell); }
  catch (...) { say("  none of the pointers"); }
}
NOINLINE static void by_reference(int k) {
  try { throw_kind(k); }
  catch (Left *&p) { say("  Left *& %d", p != 0); }
  catch (int *const &p) { say("  int *const & %d", *p); }
  catch (const void *const &p) { say("  const void *const & %d", p == &cell); }
  catch (Base &b) { say("  Base & %d", b.id()); }
  catch (RightOf &r) { say("  RightOf & %d", r.id()); }
  catch (std::exception &e) { say("  exception & \"%s\" %s", e.what(), type_of(&e)); }
  catch (Counted &c) { say("  Counted & %d, %d alive", c.v, alive); c.v = 0; }
  catch (int &) { say("  int &"); }
  catch (const float &f) { say("  float %d", (int)(f * 10)); }
  catch (const unsigned long long &v) { say("  unsigned long long %d", (int)v); }
  catch (...) { say("  none of the references, uncaught %d", (int)std::uncaught_exception()); }
}
NOINLINE static void by_value(int k) {
  try { throw_kind(k); }
  catch (LeftOf l) { say("  LeftOf %d %d", l.a, l.id()); }
  catch (Hidden h) { say("  Hidden %d", h.base()->a); }
  catch (Error e) { say("  Error %d \"%s\"", e.code, e.what()); }
  catch (std::exception e) { say("  exception \"%s\"", e.what()); }
  catch (Pad p) { say("  Pad %d", p.p[0]); }
  catch (Counted c) { say("  Counted %d, %d alive", c.v, alive); }
  catch (Colour c) { say("  Colour %d", (int)c); }
  catch (char c) { say("  char %d", c); }
  catch (bool c) { say("  bool %d", (int)c); }
  catch (unsigned long long v) { say("  unsigned long long %d", (int)v); }
  catch (float v) { say("  float %d", (int)(v * 10)); }
  catch (void (*f)(int)) { say("  a function %d", f == throw_kind); }
  catch (volatile int *p) { say("  volatile int * %d", *p); }
  catch (...) { say("  none of the values"); }
}
NOINLINE static void whole_value(int k) {  // with a virtual base, copied whole; and a handler that doesn't name its object
  try { throw_kind(k); }
  catch (Below b) { say("  Below %d %d %d, %d alive", b.v, b.more, b.p[0], alive); }
  catch (Virtual v) { say("  Virtual %d %d, %d alive", v.v, v.more, alive); v.v = 1; }
  catch (Far) { say("  Far, not named"); }
  catch (...) { say("  neither"); }
}

// A thrown type as clang never writes one: to be caught by reference alone (its copy is no public one)
extern "C" __declspec(noreturn) void __stdcall _CxxThrowException(void *, const void *);
struct Only { int v; };
struct OnlyType { int flags; const type_info *type; int m, p, v, size; void *copy; };
struct OnlyTypes { int n; const OnlyType *type; };
struct OnlyThrown { int flags; void *end, *compatible; const OnlyTypes *types; };
// A type's information as another DLL has it: the same name at another place
static const type_info *elsewhere(const type_info &t) {
  static char all[4][64];
  static int n;
  char *to = all[n++ & 3];
  return (const type_info *)memcpy(to, &t, 8 + strlen(t.decorated) + 1);
}
NOINLINE static void by_reference_alone() {
  OnlyType type = {2, &typeid(Only), 0, -1, 0, 4, 0};
  OnlyTypes types = {1, &type};
  OnlyThrown thrown = {0, 0, 0, &types};
  Only o = {77};
  try { try { _CxxThrowException(&o, &thrown); } catch (Only c) { say("  by value %d", c.v); } }
  catch (Only &r) { say("  by reference alone %d", r.v); }
  type.flags = 0, type.type = elsewhere(typeid(Only)), o.v++;
  try { _CxxThrowException(&o, &thrown); } catch (Only c) { say("  thrown by another DLL %d", c.v); }
}

// The word of the frame that says how far the function is: in a handler, and where the function goes on after it
NOINLINE static int states(int k) {
  volatile int *state = *(int *__attribute__((address_space(257))) *)0 + 2;  // (fs:0, this function's by now)
  int in = 0, after = 0, out = 0;
  try {
    Counted a(1);
    try { Counted b(2); if (k) throw k; throw Counted(3); } catch (int) { in = *state; } catch (Counted &) { in = *state + 100; }
    after = *state;
    throw 4u;
  } catch (unsigned) { out = *state; }
  return in * 10000 + after * 100 + out * 10 + *state;
}

// --- thrown again -----------------------------------------------------------------------------------------------------
NOINLINE static void thrown_again() { throw; }
NOINLINE static int which() {  // what is caught at the moment, asked by throwing it again
  try { thrown_again(); }
  catch (Counted &c) { return c.v; }
  catch (int v) { return -v; }
  catch (Error &e) { return e.code; }
  catch (...) { return 0; }
  return 1;
}
struct Asks { int n; Asks(int k) : n(k) {} ~Asks() { say("  asked at the end of %d: uncaught %d", n, (int)std::uncaught_exception()); } };
NOINLINE static void catches_in_catches() {
  try { throw Counted(50); }
  catch (Counted &a) {
    say("  the first is %d", which());
    try { throw 60; }
    catch (int) {
      say("  the second is %d", which());
      try { throw Error(70); }
      catch (std::exception &) { say("  the third is %d", which()); a.v++; }
      say("  the second again %d", which());
    }
    say("  the first again %d, %d alive", which(), alive);
    try {
      Asks q(1);
      try { throw; }
      catch (Counted &b) { say("  the same object %d", &a == &b); throw; }
    } catch (Counted &b) { say("  still the same object %d", &a == &b); }
    say("  and once more %d, %d alive", which(), alive);
  }
  say("  after it %d alive", alive);
}
NOINLINE static int up_again(int n, int every) {  // caught and thrown again on the way up, by its own or by a new object
  Counted c(n);
  if (!n) throw Counted(500);
  try { return up_again(n - 1, every); }
  catch (Counted &o) {
    if (every && n % every == 0) throw Counted(o.v + 1);
    o.v++;
    throw;
  }
}
NOINLINE static int left_from_catch(int k) {  // a handler that is left by return, break, continue, goto, with things to destroy
  int r = 0;
  for (int n = 0; n < 6; n++) {
    Counted a(n);
    try {
      Counted b(n);
      if (n & 1) throw Counted(n);
      throw n;
    } catch (Counted o) {
      Counted d(9);
      if (k == 0 && n == 3) return r * 10 + alive;
      if (k == 1 && n == 3) break;
      if (k == 2) continue;
      if (k == 3 && n == 5) goto out;
      r += o.v % 1000;
    } catch (int v) {
      Counted d(8);
      try { if (v == 2) throw Counted(1); r += 100; } catch (Counted &) { if (k == 4) return r; r += 7; continue; }
    }
    r += alive;
  }
out:
  return r * 10 + alive;
}
struct Part { int n; Part(int k) : n(k) { if (k == 3) throw Error(k + 80); say("  part %d made", k); } ~Part() { say("  part %d gone", n); } };
struct Parts { Part a, b; Counted c; Part d; Parts(int k) : a(1), b(2), c(4), d(k) {} ~Parts() { say("  the whole gone"); } };
NOINLINE static void half_made() {
  for (int k = 3; k < 5; k++)
    try { Parts *p = new Parts(k); delete p; } catch (Error &e) { say("  a part threw %d, %d alive", e.code, alive); }
}
struct Fatal {  // a destructor that throws where nothing else is under way
  int k;
  Fatal(int n) : k(n) {}
  ~Fatal() noexcept(false) { if (!std::uncaught_exception()) throw Counted(k); }
};
NOINLINE static void ends_with_a_throw() {
  try { Says s("beside it"); Fatal f(90); say("  the end of the block"); } catch (Counted &o) { say("  thrown by a destructor %d, %d alive", o.v, alive); }
  try { try { throw 5; } catch (int) { Fatal f(91); } } catch (Counted &o) { say("  by one in a handler %d, %d alive", o.v, alive); }
  try { Fatal f(92); throw 6; } catch (int v) { say("  by none while unwinding %d, %d alive", v, alive); } catch (Counted &) { say("  no"); }
}
struct Nested {  // work of every kind in a destructor while another exception passes
  ~Nested() {
    int before = std::uncaught_exception(), in = 0;
    try { try { Counted c(1); throw Counted(2); } catch (Counted &) { in = std::uncaught_exception(); throw Error(3); } } catch (std::exception &) {}
    say("  a destructor's own: before %d, in a handler %d, after %d", before, in, (int)std::uncaught_exception());
  }
};
NOINLINE static void in_destructors() {
  try { Nested a; { Nested b; } Counted c(4); throw Counted(5); } catch (Counted &o) { say("  the one that passed %d, %d alive", o.v, alive); Nested in; }
  say("  %d alive", alive);
}

// --- structured and C++ frames ----------------------------------------------------------------------------------------
NOINLINE static void finally_around(int k, int *marks) {
  __try { *marks = *marks * 10 + 1; throw_kind(k); *marks = *marks * 10 + 2; }
  __finally { *marks = *marks * 10 + 3 + (_abnormal_termination() != 0); }
}
NOINLINE static int through_finally(int k) {
  int marks = 0;
  try { Says s("over a __finally"); finally_around(k, &marks); }
  catch (Counted &o) { marks = marks * 10 + 5; }
  catch (int *) { marks = marks * 10 + 6; }
  return marks;
}
NOINLINE static int cxx_inside(int k) { try { throw Counted(k); } catch (Counted &o) { return o.v == k; } }
NOINLINE static int asks_with_cxx(DWORD code) { return cxx_inside(3) && code == 0xe0004000u; }  // a filter that throws and catches
NOINLINE static int filter_with_cxx() {
  int r = 0;
  __try {
    __try { raises(0xe0004000u); }
    __finally { r = 10 * cxx_inside(4); }  // and a __finally that does
  } __except (asks_with_cxx(_exception_code())) { r += 1 + cxx_inside(5); }
  return r;
}
NOINLINE static void raises_in_finally() { __try { raises(0xe0005001u); } __finally { say("  the __finally raises"); raises(0xe0005002u); } }
NOINLINE static int another_in_finally() {
  __try { raises_in_finally(); }
  __except (say("  asked about 0x%x", (unsigned)_exception_code()), 1) { return _exception_code() & 15; }
}
NOINLINE static int raise_in_except() {
  int r = 0;
  __try {
    __try { raises(0xe0006001u); }
    __except (1) { r = 1; raises(0xe0006002u); }
  } __except (_exception_code() == 0xe0006002u ? 1 : 0) { r = r * 10 + 2; }
  __try { __try { r = r * 10 + 3; __leave; } __finally { r = r * 10 + _abnormal_termination(); } } __except (1) { r = 0; }
  return r;
}
NOINLINE static int object_at_except(int k) {  // the thrown object is destroyed where a __except takes it
  __try { throw_kind(k); } __except (1) { return alive; }
  return -1;
}
NOINLINE static void rethrows() { try { throw Counted(8); } catch (Counted &) { Counted more(1); throw; } }
NOINLINE static int rethrown_to_except() {
  __try { rethrows(); } __except (1) { return alive; }
  return -1;
}
NOINLINE static int except_in_catch() {  // a structured exception handled while a C++ one is
  try { throw Counted(40); }
  catch (Counted &o) { int r = trying(0xe0001001u) + trying(0xe0001002u); return r * 100 + which() + o.v; }
}

// A raised exception at a "catch (...)" that takes those too, as Visual C++ writes one with /EHa. clang writes the other
// kind here, so the function's own tables are changed: its handler begins with a move of their address into eax
NOINLINE static int taken_by_any(DWORD code, int async) {
  char **node = *(char **__attribute__((address_space(257))) *)0;  // (fs:0, this function's by now)
  int *info = *(int **)(node[1] + 1);
  info[8] = !async;                                // of C++ exceptions alone
  ((int **)((int *)info[4])[4])[0] = (int *)(async ? 0 : 0x40);  // the first word of the first handler
  try { Counted c(1); raises(code); } catch (...) { return 1; }
  return 0;
}
NOINLINE static int at_any(DWORD code, int async) { __try { return taken_by_any(code, async); } __except (1) { return 2; } }
// Members that raise a structured exception: the copy for a handler, the end of the caught object, one that is unwound
static void throw_bad();
struct Breaks {
  int k;
  Breaks(int n) : k(n) {}
  Breaks(const Breaks &o) noexcept(false) : k(0) { if (o.k == 1) raises(0xe0007001u); }
  ~Breaks() noexcept(false) { if (k == 2) raises(0xe0007002u); }
};
NOINLINE static void broken(int k) {
  if (k == 1) try { throw Breaks(1); } catch (Breaks b) { say("  no"); }
  if (k == 2) try { throw Breaks(2); } catch (Breaks &b) { say("  caught"); }
  if (k == 3) try { Breaks b(2); throw 1; } catch (int) { say("  no"); }
  if (k == 4) try { throw Breaks(2); } catch (Breaks &b) { throw 1; }
  if (k == 5) throw Breaks(2);
  if (k == 6) throw_bad();
}
NOINLINE static int breaks(int k) { __try { broken(k); return 0; } __except (1) { return _exception_code() & 15; } }

// --- jumps ------------------------------------------------------------------------------------------------------------
static int back[16];
NOINLINE static void out_of_catch(int k) {
  try { throw Counted(k); }
  catch (Counted &o) {
    try { if (k & 1) throw Error(3); }
    catch (Error &) { longjmp(back, 40 + k); }
    longjmp(back, 20 + k);
  }
}
NOINLINE static void over_finally() { __try { longjmp(back, 9); } __finally { say("  a __finally jumped over, abnormal %d", _abnormal_termination() != 0); } }
struct JumpsAway { ~JumpsAway() noexcept(false) { if (std::uncaught_exception()) longjmp(back, 11); } };
NOINLINE static void out_of_destructor() { try { JumpsAway j; throw Counted(3); } catch (Counted &) { say("  no"); } }
NOINLINE static int jumped(int k) {
  int v = _setjmp3(back, 0);
  if (v) return v;
  switch (k) {
    case 0: case 1: out_of_catch(k);
    case 2: over_finally();
    case 3: out_of_destructor();
  }
  return 0;
}
static int told_level;
static void __stdcall unwinder(int *buf) { told_level = buf[7] * 100 + buf[10] * 10 + buf[11]; }
NOINLINE static int with_an_unwinder() {  // as a function with a __try or a try block of its own calls _setjmp3
  int buf[16];
  volatile int n = 0;
  __try {
    int v = _setjmp3(buf, 4, (int)unwinder, 7, 5, 6);
    if (++n == 1) jumps_back(buf, 1, 3);
    return v * 10000 + told_level;
  } __except (1) { return -1; }
}

// --- msvcp100's own frames --------------------------------------------------------------------------------------------
class Refuses : public Text {  // a buffer that throws after some characters
 public:
  int left;
  Refuses(const char *s, int n) : Text(s), left(n) { *pleft_at = 0; }
  int overflow(int c) {
    if (!left--) throw Counted(c);
    *pleft_at = 1;
    *_Pninc() = (char)c;
    *pleft_at = 0;
    return c;
  }
  int underflow() { throw Error(66); }
  int sync() { throw 67; }
};
class Refusing : public std::basic_iostream<char, traits> {
 public:
  Refuses text;
  Refusing(int n) : std::basic_iostream<char, traits>(&text), text("", n) {}
  ostream &out() { return *this; }
};
NOINLINE static void through_streams(int except, int room) {
  Refusing s(room);
  s.except = except;
  for (int k = 0; k < 4; k++) {
    s.state = 0;
    try {
      unsigned v = 3;
      if (k == 0) s.out() << 12345u;
      else if (k == 1) s.out().put('x').write("yz", 2);
      else if (k == 2) s >> v;
      else s.flush();
      say("  %d: no exception, state %d", k, s.state);
    } catch (Counted &o) { say("  %d: Counted %d, state %d, %d alive", k, o.v, s.state, alive);
    } catch (Error &e) { say("  %d: Error %d, state %d", k, e.code, s.state);
    } catch (int v) { say("  %d: int %d, state %d", k, v, s.state);
    } catch (std::exception &e) { say("  %d: \"%s\", state %d", k, e.what(), s.state); }
  }
}

NOINLINE static void more_exceptions() {
  for (int k = 0; k <= 20; k++) {
    say("kind %d", k);
    by_pointer(k), by_reference(k), by_value(k), whole_value(k);
    if (alive) say("  %d alive", alive);
  }
  by_reference_alone();
  say("states %d %d", states(0), states(1));
  say("catches in catches");
  catches_in_catches();
  for (int every = 0; every < 4; every++)
    try { up_again(30, every); } catch (Counted &o) { say("up 30 frames, a new one every %d: %d, %d alive", every, o.v, alive); }
  for (int k = 0; k < 6; k++) say("a handler left in way %d: %d, %d alive", k, left_from_catch(k), alive);
  half_made();
  ends_with_a_throw();
  in_destructors();
  for (int k = 0; k < 4; k++) say("through a __finally %d, %d alive", through_finally(k == 0 ? 3 : k == 1 ? 10 : k == 2 ? 11 : 99), alive);
  say("a filter and a __finally with C++ in them %d, %d alive", filter_with_cxx(), alive);
  say("another exception in a __finally %d", another_in_finally());
  say("another in an __except block %d", raise_in_except());
  say("a __except takes the object, %d %d %d alive", object_at_except(10), object_at_except(8), object_at_except(3));
  say("and one thrown again, %d alive, %d after it", rethrown_to_except(), alive);
  say("structured ones in a handler %d, %d alive", except_in_catch(), alive);
  static const DWORD codes[] = {0xe0001234u, 0x80000003u, 0x80000004u, 0xc0000005u, 0xc0000094u, 0xe06d7363u, 0x80000026u};
  for (int k = 0; k < 7; k++) {
    int any = at_any(codes[k], 1), cxx = at_any(codes[k], 0);
    say("  0x%x at a catch (...): %d %d, %d alive", (unsigned)codes[k], any, cxx, alive);
  }
  alive = 0;  // (what a frame of C++ exceptions alone has is left as it is)
  for (int k = 0; k < 3; k++) { int v = jumped(k); say("a jump %d, %d alive, uncaught %d", v, alive, (int)std::uncaught_exception()); }
  alive = 0;
  say("a jump that tells the frame %d", with_an_unwinder());
  static const char *const no_text = 0, *const empty = "";
  std::exception a(no_text), b(no_text, 1), c(a), d(empty), e(d);
  say("texts \"%s\" \"%s\" \"%s\" \"%s\" \"%s\"", a.what(), b.what(), c.what(), d.what(), e.what());
}

NOINLINE static void throwing_buffers() {
  for (int k = 0; k < 6; k++) say("  throws at %d, room %d", k % 2 * 7, k / 2 * 2), through_streams(k % 2 * 7, k / 2 * 2);
}

// --- what ends a program ----------------------------------------------------------------------------------------------
struct Bad { int k; Bad(int n) : k(n) {} Bad(const Bad &) noexcept(false) { throw 1; } ~Bad() noexcept(false) { if (k == 1) throw 2; } };
NOINLINE static void throw_bad() { throw Bad(1); }
static volatile int one = 1;  // (known to the compiler, it takes the handler away)
NOINLINE static void ends(int k) {
  try {
    if (k == 0) { Bad b(one); throw 5; }              // a destructor throws while another exception passes
    if (k == 1) throw;                               // nothing to throw again
    if (k == 2) try { throw Counted(1); } catch (Counted o) { Bad b(one); throw_kind(0); }  // the same in a handler
    if (k == 3) try { throw Bad(0); } catch (Bad b) { say("  no"); }  // the copy for the handler can't be made
  } catch (...) { say("  caught"); }
  if (k == 4) { int v = jumped(3); say("a jump out of a destructor %d, uncaught %d", v, (int)std::uncaught_exception()); }
  if (k == 7) try { try { throw Bad(1); } catch (Bad &b) { say("  the object's end throws"); } } catch (...) { say("  no"); }
  if (k == 8) try { try { throw Bad(1); } catch (Bad &b) { throw 5; } } catch (...) { say("  no"); }
  // by a structured one: the copy, the object's end, the same where the handler is left by an exception, where a __except
  // takes the object, and there by a C++ one; and a destructor's while another exception passes
  static const int which[] = {1, 2, 0, 0, 4, 5, 6, 3};
  if (k >= 5 && which[k - 5]) say("  0x%x went on", breaks(which[k - 5]));
}

// --- casts ------------------------------------------------------------------------------------------------------------
// Every pair of types below, from every base of an object: where the cast goes, as an offset into the object. The function
// is called as the compiler does, but for the casts that it makes itself or refuses (to a base, to a hidden one)
extern "C" IMP void *__cdecl __RTDynamicCast(void *, long, const type_info *, const type_info *, int);
struct R0 { virtual ~R0() {} int x; };
struct R1 : R0 { int x; };
struct R2 : R0 { int x; };
struct R3 : R1, R2 { int x; };                    // two R0
struct V1 : virtual R0 { virtual void fV1() {} int x; };
struct V2 : virtual R0 { virtual void fV2() {} int x; };
struct V3 : V1, V2 { int x; };                    // one R0
struct V4 : V3, R1 { int x; };                    // one that is shared and one that isn't
struct P1 : private R1 { int x; R1 *up() { return this; } };
struct P2 : P1, V1 { int x; };
struct P3 : protected V2, public P1 { int x; V2 *v2() { return this; } };
struct Q1 : R3, V3 { int x; };
struct Alone { virtual void f() {} int y; };
struct N1 : R1, private Alone { int x; Alone *alone() { return this; } };
struct N2 : N1, R2 { int x; };                    // several bases, some hidden, none virtual
struct N3 : private N2, Pad { int x; N2 *n2() { return this; } };
struct T1 : virtual R0 { virtual void fT1() {} int x; };
struct T2 : T1 { int x; };
struct T3 : T2, T1 { int x; };                    // two T1 that share an R0
struct T4 : private T1 { int x; T1 *t1() { return this; } };
struct W1 : virtual R0 { int x; };                // no functions of its own: its table is the shared base's
struct W2 : virtual R0 { int x; };
struct W3 : W1, W2, Pad { int x; };
struct Q2 : Q1, private Alone { int x; Alone *alone() { return this; } };
template <class T, class S, class O> NOINLINE static int to(S *s, O *whole) {
  void *t = __RTDynamicCast((void *)s, 0, &typeid(S), &typeid(T), 0);
  return t ? (int)((char *)t - (char *)whole) : -1;
}
template <class S, class O> NOINLINE static void casts(const char *what, S *s, O *o) {
  say("  %s: %d %d %d %d, %d %d %d %d, %d %d %d, %d %d %d", what, to<R0>(s, o), to<R1>(s, o), to<R2>(s, o), to<R3>(s, o),
      to<V1>(s, o), to<V2>(s, o), to<V3>(s, o), to<V4>(s, o), to<P1>(s, o), to<P2>(s, o), to<P3>(s, o), to<Alone>(s, o),
      to<Q1>(s, o), to<Q2>(s, o));
}
template <class T, class S> NOINLINE static int refers(S &s) {
  try { dynamic_cast<T &>(s); return 1; } catch (std::exception &e) { say("  \"%s\" %s", e.what(), type_of(&e)); return 0; }
}
NOINLINE static void more_casts() {
  R0 r0; R1 r1; R3 r3; V3 v3; V4 v4; P1 p1; P2 p2; P3 p3; Q1 q1; Q2 q2; Alone alone;
  casts("R0", &r0, &r0), casts("R1 by R0", (R0 *)&r1, &r1), casts("R1", &r1, &r1);
  casts("R3 by R1's R0", (R0 *)(R1 *)&r3, &r3), casts("R3 by R2's R0", (R0 *)(R2 *)&r3, &r3), casts("R3 by R2", (R2 *)&r3, &r3);
  casts("V3 by R0", (R0 *)&v3, &v3), casts("V3 by V2", (V2 *)&v3, &v3), casts("V3", &v3, &v3);
  casts("V4 by the shared R0", (R0 *)(V1 *)&v4, &v4), casts("V4 by R1's R0", (R0 *)(R1 *)&v4, &v4), casts("V4 by V1", (V1 *)&v4, &v4);
  casts("P1 by its hidden R1", p1.up(), &p1), casts("P1 by the R0 in it", (R0 *)p1.up(), &p1), casts("P1", &p1, &p1);
  casts("P2 by V1", (V1 *)&p2, &p2), casts("P2 by P1", (P1 *)&p2, &p2), casts("P2 by the hidden R1", ((P1 *)&p2)->up(), &p2);
  casts("P2 by the R0 in P1", (R0 *)((P1 *)&p2)->up(), &p2), casts("P2 by the shared R0", (R0 *)(V1 *)&p2, &p2);
  casts("P3 by the R0 in P1", (R0 *)((P1 *)&p3)->up(), &p3), casts("P3 by the R1 in P1", ((P1 *)&p3)->up(), &p3);
  casts("P3 by the hidden V2", p3.v2(), &p3), casts("P3 by P1", (P1 *)&p3, &p3), casts("P3 by the R0 of V2", (R0 *)p3.v2(), &p3);
  casts("Q1 by R3", (R3 *)&q1, &q1), casts("Q1 by V2", (V2 *)&q1, &q1), casts("Q1 by the shared R0", (R0 *)(V1 *)&q1, &q1);
  casts("Q2 by Alone", q2.alone(), &q2), casts("Q2 by Q1", (Q1 *)&q2, &q2), casts("Q2 by R2", (R2 *)&q2, &q2);
  casts("Alone", &alone, &alone), casts("nothing", (R0 *)0, &alone);
  N1 n1; N2 n2; N3 n3;
#define NS(what, s, o) say("  %s: %d %d %d %d, %d %d %d %d", what, to<R0>(s, o), to<R1>(s, o), to<R2>(s, o), to<Alone>(s, o), \
                           to<N1>(s, o), to<N2>(s, o), to<N3>(s, o), to<Pad>(s, o))
  NS("N1 by R1", (R1 *)&n1, &n1), NS("N1 by Alone", n1.alone(), &n1), NS("N1", &n1, &n1);
  NS("N2 by R2", (R2 *)&n2, &n2), NS("N2 by R1", (R1 *)&n2, &n2), NS("N2 by Alone", n2.alone(), &n2), NS("N2 by R2's R0", (R0 *)(R2 *)&n2, &n2);
  NS("N3 by Pad", (Pad *)&n3, &n3), NS("N3 by N2", n3.n2(), &n3), NS("N3 by R2", (R2 *)n3.n2(), &n3), NS("N3 by Alone", n3.n2()->alone(), &n3);
  NS("N3 by R1's R0", (R0 *)(R1 *)n3.n2(), &n3), NS("N3", &n3, &n3);
  T3 t3; T4 t4;
  R0 *shared = (R0 *)(T2 *)&t3, *behind = (R0 *)t4.t1();
  say("  T3 by the shared R0 %d %d %d, T4 by the R0 behind T1 %d %d", to<T1>(shared, &t3), to<T2>(shared, &t3), to<T3>(shared, &t3),
      to<T1>(behind, &t4), to<T4>(behind, &t4));
  W3 w3;
  W2 *w2 = dynamic_cast<W2 *>((W1 *)&w3);
  say("  with the table in the shared base %d %d %d %d", w2 == &w3, dynamic_cast<W3 *>(w2) == &w3, dynamic_cast<Pad *>(w2) == &w3,
      dynamic_cast<R1 *>((W1 *)&w3) != 0);
  R0 *r = &r1;
  say("  a type of another DLL's %d %d", __RTDynamicCast(r, 0, &typeid(R0), elsewhere(typeid(R1)), 0) == &r1,
      __RTDynamicCast(r, 0, elsewhere(typeid(R0)), &typeid(R1), 0) == &r1);
  say("  by reference %d", refers<R1>((R0 &)r1));
}
NOINLINE static void refused() {
  R1 r1; V4 v4;
  say("  %d", refers<R2>((R0 &)r1));
  say("  %d", refers<R3>((V1 &)v4));
}
NOINLINE static int casting(int n) {  // for the threads: the same casts, and what they add up to
  V4 v4; Q2 q2; R1 r1; int r = 0;
  while (n--) r += to<R1>((V1 *)&v4, &v4) + to<V3>((V2 *)&q2, &q2) + to<R2>((R0 *)&r1, &r1) + to<R0>((R1 *)&v4, &v4);
  return r;
}
