// Vulkan core: a stage's GLSL 1.20 as SPIR-V: a pass over its words into GLSL for Vulkan (vk_glsl.c), then glslang
// (vk_spirv.cpp). One shader at a time: a fragment shader needs nothing of the vertex shader it is linked with, so both
// are made once however many programs they are in.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Where the two stages meet: a place for each varying, by its name (rsv_varyings).
enum { RSV_PLACES = 16 };
typedef struct {
    char name[RSV_PLACES][64];
    uint8_t place[RSV_PLACES];
    int n;
} rsv_places;

typedef struct {
    char *name;
    int type;  // GL_FLOAT_VEC4, ...
    int array_size, offset, stride;
} rsv_uniform;

typedef struct {
    int n_attribs;  // of a vertex shader, by their place: the order of the source
    char *attribs[16];
    uint8_t attrib_parts[16];  // 1 to 4
    int n_samplers;  // by their binding: the order of the source, an array's elements one after the other
    char *samplers[16];
    int sampler_element[16];  // of the array of that name; 0 for one alone
    int sampler_type[16];     // GL_SAMPLER_2D or GL_SAMPLER_CUBE
    int n_uniforms;           // the others, in one block
    rsv_uniform *uniforms;
    int block_size;
    bool discards;            // of a fragment shader: it leaves pixels out itself
    uint32_t *code;  // SPIR-V, by rsv_compile
    size_t bytes;
} rsv_spirv;
enum { RSV_UNIFORMS = 256 };  // in one stage at most

// The descriptor sets. In the first, binding 0 is the vertex shader's block, 1 the fragment shader's
enum { RSV_SET_BLOCKS = 0, RSV_SET_TEXTURES = 1 };
// The specialization constants
enum { RSV_SPEC_WHOLE_LO, RSV_SPEC_WHOLE_HI, RSV_SPEC_SIZES };  // vertex: 4 bits a place, RSV_WHOLE_*; 2 bits, size - 1
enum { RSV_SPEC_ALPHA, RSV_SPEC_CUT };  // fragment: the alpha test's function - GL_NEVER, 7 for none; and with HDR RSV_CUT_*
// What a target of 8 bits does to a colour, for one of half floats that stands in its place (HDR: vk_hdr.c)
enum { RSV_CUT_NONE, RSV_CUT_WHITE, RSV_CUT_LIGHT };  // 0 to 1; its light as it is, its alpha 0 to 1
extern bool rsv_cuts;  // the fragment shaders have that: set before the first is made
enum { RSV_WHOLE_NONE, RSV_WHOLE_UBYTE, RSV_WHOLE_BYTE, RSV_WHOLE_USHORT, RSV_WHOLE_SHORT };

// The places of the varyings the two sources share. The games' names have fixed ones, so that a stage's source gives
// the same module in every program; for others the places follow from the pair. false: more than there are.
bool rsv_varyings(const char *vs, const char *fs, rsv_places *out);
// SRC in GLSL for Vulkan, malloc'd; its attributes, samplers and uniforms go into OUT (zeroed by the caller). NULL: *err
// says why.
char *rsv_glsl(const char *src, bool fragment, const rsv_places *places, rsv_spirv *out, char **err);
// The generic attribute that feeds a built-in one of GL's ("gl_Color"); -1: not such a name
int rsv_builtin_index(const char *name);
// TEXT, GLSL for Vulkan, into OUT->code. Any thread. false: *err (malloc'd) says why.
bool rsv_compile(const char *text, bool fragment, rsv_spirv *out, char **err);
// The first one takes 300 ms more than the others, unless this has been called before it. Any thread.
void rsv_compile_ready(void);
// What makes the SPIR-V, for the name of the folder it is kept in: "16.6.0"
void rsv_compiler(char *out, size_t n);
void rsv_spirv_free(rsv_spirv *s);

#ifdef __cplusplus
}
#endif
