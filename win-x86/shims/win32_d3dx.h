// Native D3DX (win32_d3dx.c, win32_d3dx_effect.c): what the two files share.
#ifndef WIN32_D3DX_H
#define WIN32_D3DX_H

#include <stdint.h>

#include "d3d9/d3d9_thunk.h"

// The results are to have the bits x86 gives: no product fused with a sum, as arm64's compilers would
#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#else
#pragma GCC optimize("fp-contract=off")
#endif

// Kinds of object, after the D3D9 layer's own (d3d9_internal.h): the same table holds them.
enum { D3DXK_BUFFER = 64, D3DXK_CONSTANTS, D3DXK_EFFECT };

#define D3DX_INVALIDCALL 0x8876086cu  // D3DERR_INVALIDCALL
#define D3DX_INVALIDDATA 0x88760b59u  // D3DXERR_INVALIDDATA
#define D3DX_E_FAIL 0x80004005u
#define D3DX_E_NOTIMPL 0x80004001u
#define D3DX_E_NOINTERFACE 0x80004002u
#define D3DX_E_OUTOFMEMORY 0x8007000eu

// D3DXPARAMETER_CLASS and D3DXPARAMETER_TYPE, as the files and the descriptions have them
enum { PC_SCALAR, PC_VECTOR, PC_MATRIX_ROWS, PC_MATRIX_COLUMNS, PC_OBJECT, PC_STRUCT };
enum {
  PT_VOID, PT_BOOL, PT_INT, PT_FLOAT, PT_STRING, PT_TEXTURE, PT_TEXTURE1D, PT_TEXTURE2D, PT_TEXTURE3D, PT_TEXTURECUBE,
  PT_SAMPLER, PT_SAMPLER1D, PT_SAMPLER2D, PT_SAMPLER3D, PT_SAMPLERCUBE, PT_PIXELSHADER, PT_VERTEXSHADER,
};
enum { RS_BOOL, RS_INT4, RS_FLOAT4, RS_SAMPLER };  // D3DXREGISTER_SET

// The constant table a compiler leaves in a shader's bytecode (a CTAB comment), read in place. Every offset is
// checked against the comment's length: the bytecode is a file's.
typedef struct {
  const char *name;    // 0: none, or not inside the table
  uint32_t set, reg, count;                       // the registers
  uint32_t cls, type, rows, cols, elements, members;
  uint32_t dflt;       // the default value's offset, 0 for none
} d3dx_constant;
typedef struct {
  const uint8_t *p;    // the table, after its tag
  uint32_t n;          // its bytes
  uint32_t constants;  // how many
} d3dx_ctab;
// The length in DWORDs of the bytecode at tok, its end token included, looking at no more than max; 0 when it has none.
uint32_t d3dx_shader_len(const uint32_t *tok, uint32_t max);
// The comment tagged `tag` in tok[1..n): its DWORDs after the tag, and how many (*len); 0 when there is none.
const uint32_t *d3dx_comment(const uint32_t *tok, uint32_t n, uint32_t tag, uint32_t *len);
int d3dx_ctab_open(d3dx_ctab *t, const uint32_t *tok, uint32_t n);  // 1 when the bytecode has a table
int d3dx_ctab_get(const d3dx_ctab *t, uint32_t k, d3dx_constant *c);  // 1 when constant k reads whole
#define D3DX_TAG(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

// D3DXCreateEffect of a compiled effect (fx_2_0): the guest's ID3DXEffect in *out, or an error.
uint32_t d3dx_effect_new(rc_ctx *c, uint32_t dev, uint32_t data, uint32_t size, uint32_t *out);

// IUnknown's three for an object of this kind (vtable slots 0-2)
uint64_t d3dx_query_interface(rc_ctx *c, uint32_t self, const uint32_t *a);
uint64_t d3dx_add_ref(rc_ctx *c, uint32_t self, const uint32_t *a);
uint64_t d3dx_release(rc_ctx *c, uint32_t self, const uint32_t *a);

// obj->vtable[slot](obj, args...), whoever made obj: the game, or the D3D9 layer
uint32_t d3dx_com(rc_ctx *c, uint32_t obj, int slot, int nargs, const uint32_t *args);

#endif
