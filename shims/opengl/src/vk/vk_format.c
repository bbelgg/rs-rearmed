// Vulkan core: pixel formats, and pixels from one to another. The Metal core's (metal/mtl_objects.m) with Vulkan's
// names for the formats, to be one text with it later: change both.
#include "vk_internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// --- Pixel formats ---------------------------------------------------------------------
bool rsm_is_dxt(GLenum internal) {
    return internal == GL_COMPRESSED_RGB_S3TC_DXT1_EXT || internal == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT ||
           internal == GL_COMPRESSED_RGBA_S3TC_DXT3_EXT || internal == GL_COMPRESSED_RGBA_S3TC_DXT5_EXT ||
           internal == GL_COMPRESSED_SRGB_S3TC_DXT1_EXT || internal == GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT ||
           internal == GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT ||
           internal == GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT;
}

bool rsm_choose_format(GLenum internal, GLenum format, rsm_texfmt *f) {
    memset(f, 0, sizeof *f);
    switch (internal) {
    case GL_RGBA: case GL_RGBA8: case 4: case GL_RGBA4: case GL_RGB5_A1: case GL_RGBA2:
    case GL_RGB10_A2: case GL_RGBA12: case GL_RGBA16:
        f->fmt = format == GL_BGRA ? VK_FORMAT_B8G8R8A8_UNORM : VK_FORMAT_R8G8B8A8_UNORM;
        return true;
    case GL_RGB: case GL_RGB8: case 3: case GL_RGB5: case GL_RGB4: case GL_R3_G3_B2: case GL_RGB10:
    case GL_RGB12: case GL_RGB16:
        f->fmt = format == GL_BGRA || format == GL_BGR ? VK_FORMAT_B8G8R8A8_UNORM : VK_FORMAT_R8G8B8A8_UNORM;
        f->swz = RSM_SWZ_RGB1;
        return true;
    case GL_SRGB: case GL_SRGB8:
        f->fmt = VK_FORMAT_R8G8B8A8_SRGB;
        f->swz = RSM_SWZ_RGB1;
        return true;
    case GL_SRGB_ALPHA: case GL_SRGB8_ALPHA8:
        f->fmt = VK_FORMAT_R8G8B8A8_SRGB;
        return true;
    case GL_LUMINANCE: case GL_LUMINANCE8: case 1: case GL_LUMINANCE4: case GL_LUMINANCE16:
        f->fmt = VK_FORMAT_R8_UNORM; f->swz = RSM_SWZ_LUM; return true;
    case GL_ALPHA: case GL_ALPHA8: case GL_ALPHA4: case GL_ALPHA16:
        f->fmt = VK_FORMAT_R8_UNORM; f->swz = RSM_SWZ_ALPHA; return true;
    case GL_INTENSITY: case GL_INTENSITY8: case GL_INTENSITY4: case GL_INTENSITY16:
        f->fmt = VK_FORMAT_R8_UNORM; f->swz = RSM_SWZ_INTENSITY; return true;
    case GL_LUMINANCE_ALPHA: case GL_LUMINANCE8_ALPHA8: case 2: case GL_LUMINANCE4_ALPHA4:
    case GL_LUMINANCE16_ALPHA16:
        f->fmt = VK_FORMAT_R8G8_UNORM; f->swz = RSM_SWZ_LUM_ALPHA; return true;
    case GL_RED: case GL_R8: f->fmt = VK_FORMAT_R8_UNORM; f->swz = RSM_SWZ_RED; return true;
    case GL_RG: case GL_RG8: f->fmt = VK_FORMAT_R8G8_UNORM; f->swz = RSM_SWZ_RG; return true;
    case GL_R16F: f->fmt = VK_FORMAT_R16_SFLOAT; f->swz = RSM_SWZ_RED; return true;
    case GL_R32F: f->fmt = VK_FORMAT_R32_SFLOAT; f->swz = RSM_SWZ_RED; return true;
    case GL_RG16F: f->fmt = VK_FORMAT_R16G16_SFLOAT; f->swz = RSM_SWZ_RG; return true;
    case GL_RG32F: f->fmt = VK_FORMAT_R32G32_SFLOAT; f->swz = RSM_SWZ_RG; return true;
    case GL_RGBA16F_ARB: f->fmt = VK_FORMAT_R16G16B16A16_SFLOAT; return true;
    case GL_RGBA32F_ARB: f->fmt = VK_FORMAT_R32G32B32A32_SFLOAT; return true;
    case GL_RGB16F_ARB: f->fmt = VK_FORMAT_R16G16B16A16_SFLOAT; f->swz = RSM_SWZ_RGB1; return true;
    case GL_RGB32F_ARB: f->fmt = VK_FORMAT_R32G32B32A32_SFLOAT; f->swz = RSM_SWZ_RGB1; return true;
    case GL_R11F_G11F_B10F_EXT: f->fmt = VK_FORMAT_B10G11R11_UFLOAT_PACK32; f->swz = RSM_SWZ_RGB1; return true;
    case GL_DEPTH_COMPONENT: case GL_DEPTH_COMPONENT16: case GL_DEPTH_COMPONENT24:
    case GL_DEPTH_COMPONENT32: case GL_DEPTH_COMPONENT32F:
        f->fmt = VK_FORMAT_D32_SFLOAT; f->depth = true; return true;
    case GL_DEPTH_STENCIL_EXT: case GL_DEPTH24_STENCIL8_EXT: case GL_DEPTH32F_STENCIL8:
        f->fmt = rsv.depth_stencil; f->depth = f->stencil = true; return true;
    case GL_STENCIL_INDEX8: case GL_STENCIL_INDEX:
        f->fmt = VK_FORMAT_S8_UINT; f->stencil = true; return true;
    case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:
        f->fmt = VK_FORMAT_BC1_RGBA_UNORM_BLOCK; f->swz = RSM_SWZ_RGB1; f->compressed = true; return true;
    case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT: f->fmt = VK_FORMAT_BC1_RGBA_UNORM_BLOCK; f->compressed = true; return true;
    case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT: f->fmt = VK_FORMAT_BC2_UNORM_BLOCK; f->compressed = true; return true;
    case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT: f->fmt = VK_FORMAT_BC3_UNORM_BLOCK; f->compressed = true; return true;
    case GL_COMPRESSED_SRGB_S3TC_DXT1_EXT:
        f->fmt = VK_FORMAT_BC1_RGBA_SRGB_BLOCK; f->swz = RSM_SWZ_RGB1; f->compressed = true; return true;
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT:
        f->fmt = VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
        f->compressed = true;
        return true;
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT: f->fmt = VK_FORMAT_BC2_SRGB_BLOCK; f->compressed = true; return true;
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT: f->fmt = VK_FORMAT_BC3_SRGB_BLOCK; f->compressed = true; return true;
    }
    return false;
}

size_t rsm_fmt_bytes(VkFormat f) {
    switch (f) {
    case VK_FORMAT_R8_UNORM: case VK_FORMAT_S8_UINT: return 1;
    case VK_FORMAT_R8G8_UNORM: case VK_FORMAT_R16_SFLOAT: return 2;
    case VK_FORMAT_R16G16B16A16_SFLOAT: case VK_FORMAT_R32G32_SFLOAT: return 8;
    case VK_FORMAT_R32G32B32A32_SFLOAT: return 16;
    case VK_FORMAT_D32_SFLOAT_S8_UINT: return 8;  // (its two aspects are copied one by one)
    case VK_FORMAT_BC1_RGBA_UNORM_BLOCK: case VK_FORMAT_BC1_RGBA_SRGB_BLOCK: return 8;    // per block
    case VK_FORMAT_BC2_UNORM_BLOCK: case VK_FORMAT_BC2_SRGB_BLOCK:
    case VK_FORMAT_BC3_UNORM_BLOCK: case VK_FORMAT_BC3_SRGB_BLOCK: return 16;   // per block
    default: return 4;
    }
}

bool rsm_fmt_compressed(VkFormat f) {
    return f == VK_FORMAT_BC1_RGBA_UNORM_BLOCK || f == VK_FORMAT_BC1_RGBA_SRGB_BLOCK ||
           f == VK_FORMAT_BC2_UNORM_BLOCK || f == VK_FORMAT_BC2_SRGB_BLOCK || f == VK_FORMAT_BC3_UNORM_BLOCK ||
           f == VK_FORMAT_BC3_SRGB_BLOCK;
}

bool rsm_fmt_depth_stencil(VkFormat f) {
    return f == VK_FORMAT_D32_SFLOAT || f == VK_FORMAT_D32_SFLOAT_S8_UINT ||
           f == VK_FORMAT_D24_UNORM_S8_UINT || f == VK_FORMAT_S8_UINT;
}

// --- Pixel conversion ----------------------------------------------------------------
static int rsm_format_components(GLenum format) {
    switch (format) {
    case GL_RED: case GL_GREEN: case GL_BLUE: case GL_ALPHA: case GL_LUMINANCE:
    case GL_DEPTH_COMPONENT: case GL_STENCIL_INDEX: case GL_INTENSITY:
    case 0x84F9 /* GL_DEPTH_STENCIL */:
        return 1;
    case GL_LUMINANCE_ALPHA: case GL_RG: return 2;
    case GL_RGB: case GL_BGR: return 3;
    case GL_RGBA: case GL_BGRA: case GL_ABGR_EXT: return 4;
    }
    return 0;
}

static int rsm_packed_components(GLenum type) {  // >0: packed type with that many fields
    switch (type) {
    case GL_UNSIGNED_BYTE_3_3_2: case GL_UNSIGNED_BYTE_2_3_3_REV: case GL_UNSIGNED_SHORT_5_6_5:
    case GL_UNSIGNED_SHORT_5_6_5_REV:
        return 3;
    case GL_UNSIGNED_SHORT_4_4_4_4: case GL_UNSIGNED_SHORT_4_4_4_4_REV: case GL_UNSIGNED_SHORT_5_5_5_1:
    case GL_UNSIGNED_SHORT_1_5_5_5_REV: case GL_UNSIGNED_INT_8_8_8_8: case GL_UNSIGNED_INT_8_8_8_8_REV:
    case GL_UNSIGNED_INT_10_10_10_2: case GL_UNSIGNED_INT_2_10_10_10_REV:
        return 4;
    case 0x84FA /* GL_UNSIGNED_INT_24_8 */:
        return 2;
    case GL_UNSIGNED_INT_10F_11F_11F_REV_EXT:
        return 3;
    }
    return 0;
}

static int rsm_type_size(GLenum type) {
    switch (type) {
    case GL_UNSIGNED_BYTE: case GL_BYTE: case GL_UNSIGNED_BYTE_3_3_2: case GL_UNSIGNED_BYTE_2_3_3_REV:
        return 1;
    case GL_UNSIGNED_SHORT: case GL_SHORT: case GL_HALF_FLOAT: case GL_UNSIGNED_SHORT_5_6_5:
    case GL_UNSIGNED_SHORT_5_6_5_REV: case GL_UNSIGNED_SHORT_4_4_4_4: case GL_UNSIGNED_SHORT_4_4_4_4_REV:
    case GL_UNSIGNED_SHORT_5_5_5_1: case GL_UNSIGNED_SHORT_1_5_5_5_REV:
        return 2;
    case GL_UNSIGNED_INT: case GL_INT: case GL_FLOAT: case GL_UNSIGNED_INT_8_8_8_8:
    case GL_UNSIGNED_INT_8_8_8_8_REV: case GL_UNSIGNED_INT_10_10_10_2: case GL_UNSIGNED_INT_2_10_10_10_REV:
    case 0x84FA /* GL_UNSIGNED_INT_24_8 */: case GL_UNSIGNED_INT_10F_11F_11F_REV_EXT:
        return 4;
    }
    return 0;
}

// Bytes per pixel of client data, 0 for an unsupported combination.
size_t rsm_pixel_size(GLenum format, GLenum type) {
    int n = rsm_format_components(format), s = rsm_type_size(type);
    if (!n || !s)
        return 0;
    return rsm_packed_components(type) ? (size_t)s : (size_t)(n * s);
}

static size_t rsm_row_pitch(GLenum format, GLenum type, int width, int row_length, int alignment) {
    int l = row_length > 0 ? row_length : width;
    size_t s = (size_t)rsm_type_size(type), px = rsm_pixel_size(format, type);
    size_t bytes = px * (size_t)l;
    if (rsm_packed_components(type) || s < (size_t)alignment)
        bytes = (bytes + (size_t)alignment - 1) / (size_t)alignment * (size_t)alignment;
    return bytes;
}

// Bytes of client memory a w x h image spans with this pack/unpack state.
size_t rsm_image_bytes(GLenum format, GLenum type, int w, int h, int row_length, int alignment,
                              int skip_rows, int skip_pixels) {
    if (w <= 0 || h <= 0)
        return 0;
    size_t sp = rsm_row_pitch(format, type, w, row_length, alignment);
    return sp * ((size_t)skip_rows + (size_t)h - 1) + rsm_pixel_size(format, type) * ((size_t)skip_pixels + (size_t)w);
}

static float rsm_half_to_float(uint16_t h) {
    uint32_t s = (uint32_t)(h & 0x8000) << 16, e = (h >> 10) & 31, m = h & 1023, u;
    if (e == 31)
        u = s | 0x7F800000 | m << 13;
    else if (e)
        u = s | (e + 112) << 23 | m << 13;
    else
        return ldexpf((float)m, -24) * (s ? -1 : 1);
    float f;
    memcpy(&f, &u, 4);
    return f;
}

static uint16_t rsm_float_to_half(float v) {
    uint32_t u;
    memcpy(&u, &v, 4);
    uint16_t s = (uint16_t)(u >> 16 & 0x8000);
    float a = fabsf(v);
    if (a != a)
        return s | 0x7E00;
    if (a >= 65520.0f)
        return s | 0x7C00;
    if (a < 6.103515625e-05f)  // a denormal there
        return s | (uint16_t)lrintf(a * 16777216.0f);
    int e;
    float m =
        frexpf(a, &e);  // m in [0.5, 1): 11 bits of it, to the nearest, ties to even; a carry runs into the exponent
    return s | (uint16_t)(((uint32_t)(e + 13) << 10) + (uint32_t)lrintf(m * 2048.0f));
}

// Unsigned floats of GL_R11F_G11F_B10F (EXT_packed_float): no sign, a 5-bit exponent (bias 15) and `mbits` of
// mantissa, 6 for red and green and 5 for blue. One texel is red | green << 11 | blue << 22, which is also
// GL_UNSIGNED_INT_10F_11F_11F_REV and VK_FORMAT_B10G11R11_UFLOAT_PACK32. Packing rounds to the nearest (ties to even);
// a negative number or -Inf is 0, a number over the largest finite one is the largest finite one, +Inf and NaN
// stay what they are.
static uint32_t rsm_float_to_uf(float v, int mbits) {
    uint32_t u;
    memcpy(&u, &v, 4);
    uint32_t e = (u >> 23) & 0xFF, m = u & 0x7FFFFF, inf = 31u << mbits;
    if (e == 0xFF)
        return m ? inf | 1 : u >> 31 ? 0 : inf;
    if (u >> 31)
        return 0;
    int ex = (int)e - 127 + 15, shift = 23 - mbits;
    uint32_t top = 0;
    if (ex >= 31)
        return inf - 1;
    if (ex <= 0) {  // a denormal here (or 0): the implicit 1 becomes a mantissa bit
        shift += 1 - ex;
        if (shift > 24 || !e)
            return 0;
        m |= 0x800000;
    } else {
        top = (uint32_t)ex << mbits;
    }
    uint32_t q = m >> shift, rest = m & ((1u << shift) - 1), half = 1u << (shift - 1);
    if (rest > half || (rest == half && (q & 1)))
        q++;  // may carry into the exponent, which is the next number up
    q += top;
    return q >= inf ? inf - 1 : q;
}

static float rsm_uf_to_float(uint32_t v, int mbits) {
    uint32_t e = v >> mbits, m = v & ((1u << mbits) - 1);
    if (e == 31)
        return m ? NAN : INFINITY;
    return e ? ldexpf((float)(m | 1u << mbits), (int)e - 15 - mbits) : ldexpf((float)m, -14 - mbits);
}

static uint32_t rsm_rg11b10_pack(float r, float g, float b) {
    return rsm_float_to_uf(r, 6) | rsm_float_to_uf(g, 6) << 11 | rsm_float_to_uf(b, 5) << 22;
}

static void rsm_rg11b10_unpack(uint32_t v, float c[3]) {
    c[0] = rsm_uf_to_float(v & 0x7FF, 6);
    c[1] = rsm_uf_to_float((v >> 11) & 0x7FF, 6);
    c[2] = rsm_uf_to_float(v >> 22, 5);
}

// One client pixel -> components in format order (normalized to [0,1] for
// unsigned normalized types, as GL converts them).
static void rsm_decode_px(const uint8_t *p, GLenum format, GLenum type, float out[4]) {
    int n = rsm_format_components(format);
    int pk = rsm_packed_components(type);
    float c[4] = {0, 0, 0, 1};
    if (type == GL_UNSIGNED_INT_10F_11F_11F_REV_EXT) {
        uint32_t v;
        memcpy(&v, p, 4);
        rsm_rg11b10_unpack(v, c);
    } else if (pk) {
        uint32_t v = type == GL_UNSIGNED_BYTE_3_3_2 || type == GL_UNSIGNED_BYTE_2_3_3_REV ? p[0]
                     : rsm_type_size(type) == 2 ? *(const uint16_t *)p
                                                : *(const uint32_t *)p;
        static const struct { GLenum t; int rev; int bits[4]; } L[] = {
            {GL_UNSIGNED_BYTE_3_3_2, 0, {3, 3, 2, 0}}, {GL_UNSIGNED_BYTE_2_3_3_REV, 1, {3, 3, 2, 0}},
            {GL_UNSIGNED_SHORT_5_6_5, 0, {5, 6, 5, 0}}, {GL_UNSIGNED_SHORT_5_6_5_REV, 1, {5, 6, 5, 0}},
            {GL_UNSIGNED_SHORT_4_4_4_4, 0, {4, 4, 4, 4}}, {GL_UNSIGNED_SHORT_4_4_4_4_REV, 1, {4, 4, 4, 4}},
            {GL_UNSIGNED_SHORT_5_5_5_1, 0, {5, 5, 5, 1}}, {GL_UNSIGNED_SHORT_1_5_5_5_REV, 1, {5, 5, 5, 1}},
            {GL_UNSIGNED_INT_8_8_8_8, 0, {8, 8, 8, 8}}, {GL_UNSIGNED_INT_8_8_8_8_REV, 1, {8, 8, 8, 8}},
            {GL_UNSIGNED_INT_10_10_10_2, 0, {10, 10, 10, 2}}, {GL_UNSIGNED_INT_2_10_10_10_REV, 1, {10, 10, 10, 2}},
        };
        for (unsigned k = 0; k < sizeof L / sizeof L[0]; k++) {
            if (L[k].t != type)
                continue;
            int total = 0;
            for (int i = 0; i < pk; i++)
                total += L[k].bits[i];
            int shift = L[k].rev ? 0 : total;
            for (int i = 0; i < pk; i++) {
                int b = L[k].bits[i];
                if (!L[k].rev)
                    shift -= b;
                c[i] = (float)((v >> shift) & ((1u << b) - 1)) / (float)((1u << b) - 1);
                if (L[k].rev)
                    shift += b;
            }
        }
    } else {
        for (int i = 0; i < n; i++) {
            switch (type) {
            case GL_UNSIGNED_BYTE: c[i] = p[i] / 255.0f; break;
            case GL_BYTE: c[i] = fmaxf(((const int8_t *)p)[i] / 127.0f, -1); break;
            case GL_UNSIGNED_SHORT: c[i] = ((const uint16_t *)p)[i] / 65535.0f; break;
            case GL_SHORT: c[i] = fmaxf(((const int16_t *)p)[i] / 32767.0f, -1); break;
            case GL_UNSIGNED_INT: c[i] = (float)(((const uint32_t *)p)[i] / 4294967295.0); break;
            case GL_INT: c[i] = (float)fmax(((const int32_t *)p)[i] / 2147483647.0, -1); break;
            case GL_FLOAT: c[i] = ((const float *)p)[i]; break;
            case GL_HALF_FLOAT: c[i] = rsm_half_to_float(((const uint16_t *)p)[i]); break;
            }
        }
    }
    // Format order -> RGBA meaning.
    float r = 0, g = 0, b = 0, a = 1;
    switch (format) {
    case GL_RED: case GL_DEPTH_COMPONENT: case GL_STENCIL_INDEX: r = c[0]; break;
    case GL_GREEN: g = c[0]; break;
    case GL_BLUE: b = c[0]; break;
    case GL_ALPHA: a = c[0]; break;
    case GL_LUMINANCE: r = g = b = c[0]; break;
    case GL_INTENSITY: r = g = b = a = c[0]; break;
    case GL_LUMINANCE_ALPHA: r = g = b = c[0]; a = c[1]; break;
    case GL_RG: r = c[0]; g = c[1]; break;
    case GL_RGB: r = c[0]; g = c[1]; b = c[2]; break;
    case GL_BGR: b = c[0]; g = c[1]; r = c[2]; break;
    case GL_RGBA: r = c[0]; g = c[1]; b = c[2]; a = c[3]; break;
    case GL_BGRA: b = c[0]; g = c[1]; r = c[2]; a = c[3]; break;
    case GL_ABGR_EXT: a = c[0]; b = c[1]; g = c[2]; r = c[3]; break;
    }
    out[0] = r; out[1] = g; out[2] = b; out[3] = a;
}

static uint8_t rsm_unorm8(float v) {
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    return (uint8_t)lrintf(v * 255.0f);
}

// RGBA meaning -> one texel of the image's format chosen for (internal, swizzle).
static void rsm_encode_texel(const float c[4], VkFormat fmt, int swz, uint8_t *d) {
    float r = c[0], g = c[1], b = c[2], a = c[3];
    float s0 = r, s1 = g;  // single / dual channel stores
    switch (swz) {
    case RSM_SWZ_ALPHA: s0 = a; break;
    case RSM_SWZ_LUM_ALPHA: s1 = a; break;
    case RSM_SWZ_INTENSITY: s0 = r; break;
    }
    switch (fmt) {
    case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB:
        d[0] = rsm_unorm8(r); d[1] = rsm_unorm8(g); d[2] = rsm_unorm8(b); d[3] = rsm_unorm8(a); break;
    case VK_FORMAT_B8G8R8A8_UNORM:
        d[0] = rsm_unorm8(b); d[1] = rsm_unorm8(g); d[2] = rsm_unorm8(r); d[3] = rsm_unorm8(a); break;
    case VK_FORMAT_R8_UNORM: d[0] = rsm_unorm8(s0); break;
    case VK_FORMAT_R8G8_UNORM: d[0] = rsm_unorm8(s0); d[1] = rsm_unorm8(s1); break;
    case VK_FORMAT_R16_SFLOAT: ((uint16_t *)d)[0] = rsm_float_to_half(s0); break;
    case VK_FORMAT_R16G16_SFLOAT:
        ((uint16_t *)d)[0] = rsm_float_to_half(s0); ((uint16_t *)d)[1] = rsm_float_to_half(s1); break;
    case VK_FORMAT_R16G16B16A16_SFLOAT:
        for (int i = 0; i < 4; i++) ((uint16_t *)d)[i] = rsm_float_to_half(c[i]);
        break;
    case VK_FORMAT_R32_SFLOAT: case VK_FORMAT_D32_SFLOAT: ((float *)d)[0] = s0; break;
    case VK_FORMAT_R32G32_SFLOAT: ((float *)d)[0] = s0; ((float *)d)[1] = s1; break;
    case VK_FORMAT_R32G32B32A32_SFLOAT: memcpy(d, c, 16); break;
    case VK_FORMAT_B10G11R11_UFLOAT_PACK32: {
        uint32_t v = rsm_rg11b10_pack(r, g, b);
        memcpy(d, &v, 4);
        break;
    }
    default: break;
    }
}

// One texel of an image -> RGBA meaning as glGetTexImage / glReadPixels see
// it (luminance reads back as R, GL's rule for luminance -> RGBA packing).
static void rsm_decode_texel(const uint8_t *s, VkFormat fmt, int swz, float c[4]) {
    float v[4] = {0, 0, 0, 1};
    switch (fmt) {
    case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SRGB:
        for (int i = 0; i < 4; i++) v[i] = s[i] / 255.0f;
        break;
    case VK_FORMAT_B8G8R8A8_UNORM:
        v[0] = s[2] / 255.0f; v[1] = s[1] / 255.0f; v[2] = s[0] / 255.0f; v[3] = s[3] / 255.0f; break;
    case VK_FORMAT_R8_UNORM: case VK_FORMAT_S8_UINT: v[0] = s[0] / 255.0f; break;
    case VK_FORMAT_R8G8_UNORM: v[0] = s[0] / 255.0f; v[1] = s[1] / 255.0f; break;
    case VK_FORMAT_R16_SFLOAT: v[0] = rsm_half_to_float(((const uint16_t *)s)[0]); break;
    case VK_FORMAT_R16G16_SFLOAT:
        v[0] = rsm_half_to_float(((const uint16_t *)s)[0]); v[1] = rsm_half_to_float(((const uint16_t *)s)[1]); break;
    case VK_FORMAT_R16G16B16A16_SFLOAT:
        for (int i = 0; i < 4; i++) v[i] = rsm_half_to_float(((const uint16_t *)s)[i]);
        break;
    case VK_FORMAT_R32_SFLOAT: case VK_FORMAT_D32_SFLOAT: v[0] = ((const float *)s)[0]; break;
    case VK_FORMAT_D24_UNORM_S8_UINT:  // its depth, as a copy gives it: the low 24 bits
        v[0] = (float)((*(const uint32_t *)s & 0xFFFFFF) / 16777215.0); break;
    case VK_FORMAT_R32G32_SFLOAT: v[0] = ((const float *)s)[0]; v[1] = ((const float *)s)[1]; break;
    case VK_FORMAT_R32G32B32A32_SFLOAT: memcpy(v, s, 16); break;
    case VK_FORMAT_B10G11R11_UFLOAT_PACK32: {
        uint32_t t;
        memcpy(&t, s, 4);
        rsm_rg11b10_unpack(t, v);
        break;
    }
    default: break;
    }
    switch (swz) {
    case RSM_SWZ_RGB1: v[3] = 1; break;
    case RSM_SWZ_ALPHA: v[3] = v[0]; v[0] = 0; break;
    case RSM_SWZ_LUM_ALPHA: v[3] = v[1]; v[1] = 0; break;
    case RSM_SWZ_LUM: case RSM_SWZ_RED: v[1] = v[2] = 0; v[3] = 1; break;
    case RSM_SWZ_INTENSITY: v[1] = v[2] = 0; v[3] = 1; break;
    case RSM_SWZ_RG: v[2] = 0; v[3] = 1; break;
    }
    memcpy(c, v, sizeof v);
}

// RGBA meaning -> one client pixel.
static void rsm_encode_px(const float c[4], GLenum format, GLenum type, uint8_t *p) {
    float v[4] = {0};
    int n = rsm_format_components(format);
    switch (format) {
    case GL_RED: case GL_LUMINANCE: case GL_DEPTH_COMPONENT: case GL_STENCIL_INDEX: case GL_INTENSITY:
        v[0] = c[0]; break;
    case GL_GREEN: v[0] = c[1]; break;
    case GL_BLUE: v[0] = c[2]; break;
    case GL_ALPHA: v[0] = c[3]; break;
    case GL_LUMINANCE_ALPHA: v[0] = c[0]; v[1] = c[3]; break;
    case GL_RG: v[0] = c[0]; v[1] = c[1]; break;
    case GL_RGB: v[0] = c[0]; v[1] = c[1]; v[2] = c[2]; break;
    case GL_BGR: v[0] = c[2]; v[1] = c[1]; v[2] = c[0]; break;
    case GL_RGBA: memcpy(v, c, 16); break;
    case GL_BGRA: v[0] = c[2]; v[1] = c[1]; v[2] = c[0]; v[3] = c[3]; break;
    case GL_ABGR_EXT: v[0] = c[3]; v[1] = c[2]; v[2] = c[1]; v[3] = c[0]; break;
    }
    int pk = rsm_packed_components(type);
    if (type == GL_UNSIGNED_INT_10F_11F_11F_REV_EXT) {
        uint32_t out = rsm_rg11b10_pack(v[0], v[1], v[2]);
        memcpy(p, &out, 4);
        return;
    }
    if (pk) {
        static const struct { GLenum t; int rev; int bits[4]; } L[] = {
            {GL_UNSIGNED_SHORT_5_6_5, 0, {5, 6, 5, 0}}, {GL_UNSIGNED_SHORT_5_6_5_REV, 1, {5, 6, 5, 0}},
            {GL_UNSIGNED_SHORT_4_4_4_4, 0, {4, 4, 4, 4}}, {GL_UNSIGNED_SHORT_4_4_4_4_REV, 1, {4, 4, 4, 4}},
            {GL_UNSIGNED_SHORT_5_5_5_1, 0, {5, 5, 5, 1}}, {GL_UNSIGNED_SHORT_1_5_5_5_REV, 1, {5, 5, 5, 1}},
            {GL_UNSIGNED_INT_8_8_8_8, 0, {8, 8, 8, 8}}, {GL_UNSIGNED_INT_8_8_8_8_REV, 1, {8, 8, 8, 8}},
            {GL_UNSIGNED_INT_10_10_10_2, 0, {10, 10, 10, 2}}, {GL_UNSIGNED_INT_2_10_10_10_REV, 1, {10, 10, 10, 2}},
        };
        uint32_t out = 0;
        for (unsigned k = 0; k < sizeof L / sizeof L[0]; k++) {
            if (L[k].t != type)
                continue;
            int total = 0;
            for (int i = 0; i < pk; i++)
                total += L[k].bits[i];
            int shift = L[k].rev ? 0 : total;
            for (int i = 0; i < pk; i++) {
                int b = L[k].bits[i];
                if (!L[k].rev)
                    shift -= b;
                float x = v[i] < 0 ? 0 : v[i] > 1 ? 1 : v[i];
                out |= (uint32_t)lrintf(x * (float)((1u << b) - 1)) << shift;
                if (L[k].rev)
                    shift += b;
            }
        }
        if (rsm_type_size(type) == 2)
            *(uint16_t *)p = (uint16_t)out;
        else
            *(uint32_t *)p = out;
        return;
    }
    for (int i = 0; i < n; i++) {
        float x = v[i];
        float u = x < 0 ? 0 : x > 1 ? 1 : x;
        switch (type) {
        case GL_UNSIGNED_BYTE: p[i] = (uint8_t)lrintf(u * 255.0f); break;
        case GL_BYTE: ((int8_t *)p)[i] = (int8_t)lrintf(fmaxf(fminf(x, 1), -1) * 127.0f); break;
        case GL_UNSIGNED_SHORT: ((uint16_t *)p)[i] = (uint16_t)lrintf(u * 65535.0f); break;
        case GL_SHORT: ((int16_t *)p)[i] = (int16_t)lrintf(fmaxf(fminf(x, 1), -1) * 32767.0f); break;
        case GL_UNSIGNED_INT: ((uint32_t *)p)[i] = (uint32_t)llrint(u * 4294967295.0); break;
        case GL_INT: ((int32_t *)p)[i] = (int32_t)llrint(fmax(fmin(x, 1), -1) * 2147483647.0); break;
        case GL_FLOAT: ((float *)p)[i] = x; break;
        case GL_HALF_FLOAT: ((uint16_t *)p)[i] = rsm_float_to_half(x); break;
        }
    }
}

// Client pixels (unpack state) -> tightly packed texels of `fmt`. Returns the
// source itself when no conversion is needed (*pitch then is the client pitch).
const void *rsm_unpack(RSMContext *ctx, const void *data, int w, int h, GLenum format,
                              GLenum type, VkFormat fmt, int swz, size_t *pitch, void **owned) {
    *owned = NULL;
    size_t px = rsm_pixel_size(format, type);
    size_t sp = rsm_row_pitch(format, type, w, ctx->unpack_row_length, ctx->unpack_alignment);
    const uint8_t *src = (const uint8_t *)data + (size_t)ctx->unpack_skip_rows * sp +
                         (size_t)ctx->unpack_skip_pixels * px;
    bool rgba8 = (type == GL_UNSIGNED_BYTE || type == GL_UNSIGNED_INT_8_8_8_8_REV);
    bool direct = (fmt == VK_FORMAT_R8G8B8A8_UNORM || fmt == VK_FORMAT_R8G8B8A8_SRGB)
                      ? format == GL_RGBA && rgba8
                  : fmt == VK_FORMAT_B8G8R8A8_UNORM ? format == GL_BGRA && rgba8
                  : fmt == VK_FORMAT_R8_UNORM
                      ? type == GL_UNSIGNED_BYTE &&
                            (format == GL_LUMINANCE || format == GL_ALPHA || format == GL_RED ||
                             format == GL_INTENSITY)
                  : fmt == VK_FORMAT_R8G8_UNORM
                      ? type == GL_UNSIGNED_BYTE && (format == GL_LUMINANCE_ALPHA || format == GL_RG)
                  : fmt == VK_FORMAT_R32G32B32A32_SFLOAT ? format == GL_RGBA && type == GL_FLOAT
                  : fmt == VK_FORMAT_R16G16B16A16_SFLOAT ? format == GL_RGBA && type == GL_HALF_FLOAT
                  : fmt == VK_FORMAT_B10G11R11_UFLOAT_PACK32
                      ? format == GL_RGB && type == GL_UNSIGNED_INT_10F_11F_11F_REV_EXT
                  : fmt == VK_FORMAT_R32_SFLOAT || fmt == VK_FORMAT_D32_SFLOAT
                      ? type == GL_FLOAT && rsm_format_components(format) == 1
                      : false;
    if (direct) {
        *pitch = sp;
        return src;
    }
    size_t tb = rsm_fmt_bytes(fmt);
    uint8_t *out = malloc((size_t)w * (size_t)h * tb + 16);
    for (int y = 0; y < h; y++) {
        const uint8_t *s = src + (size_t)y * sp;
        uint8_t *d = out + (size_t)y * (size_t)w * tb;
        if ((fmt == VK_FORMAT_R8G8B8A8_UNORM || fmt == VK_FORMAT_R8G8B8A8_SRGB ||
             fmt == VK_FORMAT_B8G8R8A8_UNORM) && type == GL_UNSIGNED_BYTE &&
            (format == GL_RGB || format == GL_BGR || format == GL_RGBA || format == GL_BGRA)) {
            // Fast paths: 8-bit RGB(A)/BGR(A) into RGBA8/BGRA8 (sRGB takes the same bytes).
            int n = format == GL_RGB || format == GL_BGR ? 3 : 4;
            bool swap = (format == GL_BGR || format == GL_BGRA) != (fmt == VK_FORMAT_B8G8R8A8_UNORM);
            for (int x = 0; x < w; x++, s += n, d += 4) {
                d[0] = swap ? s[2] : s[0];
                d[1] = s[1];
                d[2] = swap ? s[0] : s[2];
                d[3] = n == 4 ? s[3] : 255;
            }
            continue;
        }
        for (int x = 0; x < w; x++, s += px, d += tb) {
            float c[4];
            rsm_decode_px(s, format, type, c);
            rsm_encode_texel(c, fmt, swz, d);
        }
    }
    *owned = out;
    *pitch = (size_t)w * tb;
    return out;
}

void rsm_pack_pixels(RSMContext *ctx, const void *src, VkFormat sfmt, int swz, int w, int h,
                     GLenum format, GLenum type, void *dst) {
    size_t px = rsm_pixel_size(format, type);
    size_t dp = rsm_row_pitch(format, type, w, ctx->pack_row_length, ctx->pack_alignment);
    uint8_t *base = (uint8_t *)dst + (size_t)ctx->pack_skip_rows * dp + (size_t)ctx->pack_skip_pixels * px;
    size_t tb = rsm_fmt_bytes(sfmt);
    for (int y = 0; y < h; y++) {
        const uint8_t *s = (const uint8_t *)src + (size_t)y * (size_t)w * tb;
        uint8_t *d = base + (size_t)y * dp;
        if (swz == RSM_SWZ_NONE && type == GL_UNSIGNED_BYTE &&
            ((sfmt == VK_FORMAT_R8G8B8A8_UNORM && format == GL_RGBA) ||
             (sfmt == VK_FORMAT_B8G8R8A8_UNORM && format == GL_BGRA))) {
            memcpy(d, s, (size_t)w * 4);
            continue;
        }
        if (swz == RSM_SWZ_NONE && type == GL_UNSIGNED_BYTE &&
            ((sfmt == VK_FORMAT_R8G8B8A8_UNORM && format == GL_BGRA) ||
             (sfmt == VK_FORMAT_B8G8R8A8_UNORM && format == GL_RGBA))) {
            for (int x = 0; x < w; x++, s += 4, d += 4) {
                d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = s[3];
            }
            continue;
        }
        for (int x = 0; x < w; x++, s += tb, d += px) {
            float c[4];
            rsm_decode_texel(s, sfmt, swz, c);
            rsm_encode_px(c, format, type, d);
        }
    }
}

// --- BC1/2/3 decode (glGetTexImage of a DXT texture) -------------------------------
static void rsm_bc_colors(const uint8_t *b, bool dxt1, uint8_t pal[4][4]) {
    uint16_t c0 = (uint16_t)(b[0] | b[1] << 8), c1 = (uint16_t)(b[2] | b[3] << 8);
    for (int i = 0; i < 2; i++) {
        uint16_t c = i ? c1 : c0;
        pal[i][0] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
        pal[i][1] = (uint8_t)(((c >> 5) & 63) * 255 / 63);
        pal[i][2] = (uint8_t)((c & 31) * 255 / 31);
        pal[i][3] = 255;
    }
    for (int k = 0; k < 3; k++) {
        if (c0 > c1 || !dxt1) {
            pal[2][k] = (uint8_t)((2 * pal[0][k] + pal[1][k]) / 3);
            pal[3][k] = (uint8_t)((pal[0][k] + 2 * pal[1][k]) / 3);
        } else {
            pal[2][k] = (uint8_t)((pal[0][k] + pal[1][k]) / 2);
            pal[3][k] = 0;
        }
    }
    pal[2][3] = 255;
    pal[3][3] = (c0 > c1 || !dxt1) ? 255 : 0;
}

static void rsm_bc_decode(const uint8_t *blk, VkFormat fmt, uint8_t out[16][4]) {
    bool bc1 = fmt == VK_FORMAT_BC1_RGBA_UNORM_BLOCK || fmt == VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
    bool bc2 = fmt == VK_FORMAT_BC2_UNORM_BLOCK || fmt == VK_FORMAT_BC2_SRGB_BLOCK;
    const uint8_t *cb = bc1 ? blk : blk + 8;
    uint8_t pal[4][4];
    rsm_bc_colors(cb, bc1, pal);
    uint32_t idx = (uint32_t)(cb[4] | cb[5] << 8 | cb[6] << 16 | (uint32_t)cb[7] << 24);
    for (int i = 0; i < 16; i++)
        memcpy(out[i], pal[(idx >> (2 * i)) & 3], 4);
    if (bc2) {
        for (int i = 0; i < 16; i++)
            out[i][3] = (uint8_t)(((blk[i / 2] >> (4 * (i & 1))) & 15) * 17);
    } else if (!bc1) {
        uint8_t a[8] = {blk[0], blk[1]};
        if (a[0] > a[1])
            for (int i = 1; i < 7; i++)
                a[i + 1] = (uint8_t)(((7 - i) * a[0] + i * a[1]) / 7);
        else {
            for (int i = 1; i < 5; i++)
                a[i + 1] = (uint8_t)(((5 - i) * a[0] + i * a[1]) / 5);
            a[6] = 0;
            a[7] = 255;
        }
        uint64_t bits = 0;
        for (int i = 0; i < 6; i++)
            bits |= (uint64_t)blk[2 + i] << (8 * i);
        for (int i = 0; i < 16; i++)
            out[i][3] = a[(bits >> (3 * i)) & 7];
    }
}

// fmt (a BC format) as the RGBA8 format its blocks decode to
void rsm_bc_as_rgba(rsm_texfmt *f) {
    bool srgb = f->fmt == VK_FORMAT_BC1_RGBA_SRGB_BLOCK || f->fmt == VK_FORMAT_BC2_SRGB_BLOCK ||
                f->fmt == VK_FORMAT_BC3_SRGB_BLOCK;
    f->fmt = srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
    f->compressed = false;
}

// A w x h region of BC blocks (pitch bytes a row of blocks) as RGBA8 rows of w * 4 bytes; malloc'd
uint8_t *rsm_bc_expand(const uint8_t *src, VkFormat bc, int w, int h, size_t pitch) {
    uint8_t *out = malloc((size_t)w * (size_t)h * 4);
    if (!out)
        return NULL;
    size_t bb = rsm_fmt_bytes(bc);
    for (int by = 0; by < (h + 3) / 4; by++)
        for (int bx = 0; bx < (w + 3) / 4; bx++) {
            uint8_t px[16][4];
            rsm_bc_decode(src + (size_t)by * pitch + (size_t)bx * bb, bc, px);
            for (int i = 0; i < 16; i++) {
                int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                if (x < w && y < h)
                    memcpy(out + ((size_t)y * (size_t)w + (size_t)x) * 4, px[i], 4);
            }
        }
    return out;
}
