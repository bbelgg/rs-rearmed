// Darwin's <mach-o/loader.h>, as much of it as the recompiler's runtime reads (tools/ws7/recomp/runtime/rc_image.c,
// which maps the Mac game's image for its translated code on arm64 Linux): the format's own names, numbers and
// layouts. (linux/src/macho.h is the x86-64 loader's own, with the dylib command's name flattened.)
#ifndef RS_COMPAT_MACH_O_LOADER_H
#define RS_COMPAT_MACH_O_LOADER_H

#include <stdint.h>

#define MH_MAGIC_64 0xfeedfacfu
#define CPU_TYPE_X86_64 0x01000007

#define LC_SEGMENT_64 0x19u
#define LC_LOAD_DYLIB 0xcu
#define LC_LOAD_WEAK_DYLIB 0x80000018u
#define LC_REEXPORT_DYLIB 0x8000001fu
#define LC_LOAD_UPWARD_DYLIB 0x80000023u
#define LC_DYLD_INFO 0x22u
#define LC_DYLD_INFO_ONLY 0x80000022u

#define SEG_PAGEZERO "__PAGEZERO"
#define SECTION_TYPE 0xffu
#define S_LAZY_SYMBOL_POINTERS 0x7u
#define S_MOD_INIT_FUNC_POINTERS 0x9u
#define S_MOD_TERM_FUNC_POINTERS 0xau

struct mach_header_64 {
  uint32_t magic;
  int32_t cputype, cpusubtype;
  uint32_t filetype, ncmds, sizeofcmds, flags, reserved;
};

struct load_command {
  uint32_t cmd, cmdsize;
};

struct segment_command_64 {
  uint32_t cmd, cmdsize;
  char segname[16];
  uint64_t vmaddr, vmsize, fileoff, filesize;
  int32_t maxprot, initprot;
  uint32_t nsects, flags;
};

struct section_64 {
  char sectname[16], segname[16];
  uint64_t addr, size;
  uint32_t offset, align, reloff, nreloc, flags, reserved1, reserved2, reserved3;
};

union lc_str {
  uint32_t offset;
};
struct dylib {
  union lc_str name;
  uint32_t timestamp, current_version, compatibility_version;
};
struct dylib_command {
  uint32_t cmd, cmdsize;
  struct dylib dylib;
};

struct dyld_info_command {
  uint32_t cmd, cmdsize;
  uint32_t rebase_off, rebase_size, bind_off, bind_size, weak_bind_off, weak_bind_size;
  uint32_t lazy_bind_off, lazy_bind_size, export_off, export_size;
};

#define REBASE_OPCODE_MASK 0xf0u
#define REBASE_IMMEDIATE_MASK 0x0fu
#define REBASE_OPCODE_DONE 0x00u
#define REBASE_OPCODE_SET_TYPE_IMM 0x10u
#define REBASE_OPCODE_SET_SEGMENT_AND_OFFSET_ULEB 0x20u
#define REBASE_OPCODE_ADD_ADDR_ULEB 0x30u
#define REBASE_OPCODE_ADD_ADDR_IMM_SCALED 0x40u
#define REBASE_OPCODE_DO_REBASE_IMM_TIMES 0x50u
#define REBASE_OPCODE_DO_REBASE_ULEB_TIMES 0x60u
#define REBASE_OPCODE_DO_REBASE_ADD_ADDR_ULEB 0x70u
#define REBASE_OPCODE_DO_REBASE_ULEB_TIMES_SKIPPING_ULEB 0x80u

#define BIND_OPCODE_MASK 0xf0u
#define BIND_IMMEDIATE_MASK 0x0fu
#define BIND_OPCODE_DONE 0x00u
#define BIND_OPCODE_SET_DYLIB_ORDINAL_IMM 0x10u
#define BIND_OPCODE_SET_DYLIB_ORDINAL_ULEB 0x20u
#define BIND_OPCODE_SET_DYLIB_SPECIAL_IMM 0x30u
#define BIND_OPCODE_SET_SYMBOL_TRAILING_FLAGS_IMM 0x40u
#define BIND_OPCODE_SET_TYPE_IMM 0x50u
#define BIND_OPCODE_SET_ADDEND_SLEB 0x60u
#define BIND_OPCODE_SET_SEGMENT_AND_OFFSET_ULEB 0x70u
#define BIND_OPCODE_ADD_ADDR_ULEB 0x80u
#define BIND_OPCODE_DO_BIND 0x90u
#define BIND_OPCODE_DO_BIND_ADD_ADDR_ULEB 0xa0u
#define BIND_OPCODE_DO_BIND_ADD_ADDR_IMM_SCALED 0xb0u
#define BIND_OPCODE_DO_BIND_ULEB_TIMES_SKIPPING_ULEB 0xc0u

#define EXPORT_SYMBOL_FLAGS_KIND_MASK 0x03u
#define EXPORT_SYMBOL_FLAGS_KIND_REGULAR 0x00u
#define EXPORT_SYMBOL_FLAGS_REEXPORT 0x08u
#define EXPORT_SYMBOL_FLAGS_STUB_AND_RESOLVER 0x10u

#endif
