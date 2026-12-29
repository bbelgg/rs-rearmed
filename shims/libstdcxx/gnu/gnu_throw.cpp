// The throws of gnu_stdcxx.cpp that need the standard exception classes. Those are the same unversioned types
// (std::length_error, ...) in libc++ and in the game's GNU code, with one runtime, libc++abi, so this file is
// compiled against libc++ and a game's catch of the GNU type catches them.
#include <stdexcept>

extern "C" [[noreturn]] void rs_gnu_throw_logic_error(const char *s) { throw std::logic_error(s); }
extern "C" [[noreturn]] void rs_gnu_throw_out_of_range(const char *s) { throw std::out_of_range(s); }

#ifdef __APPLE__
#define US "_"  // Mach-O's underscore before each name
#else
#define US ""
#endif
// GNU's std::__throw_length_error(const char *), which the game imports: under its mangled name, since libc++'s
// own is std::__1::.
extern "C" [[noreturn]] void rs_gnu_throw_length_error(const char *s) __asm__(US "_ZSt20__throw_length_errorPKc");
extern "C" void rs_gnu_throw_length_error(const char *s) { throw std::length_error(s); }
