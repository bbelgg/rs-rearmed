// Vulkan core: pipelines, their key, descriptor sets.
//
// A pipeline is a pair of shaders made ready for the graphics card together with the state it is drawn with: made at
// the first draw that needs it, and kept. With extended dynamic state (every card met so far) culling, depth and
// stencil are no part of it, so the same pair in another state costs nothing. Those a run will need are known for the
// most part, and vk_ready.c has made them by then: the driver finds them in the context's cache.
#include "vk_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// --- Vertex formats ----------------------------------------------------------------------------
// Whole numbers read as floats are fetched as fractions (every chip has a format for that) and multiplied back in the
// shader: vk_glsl.c.
static const struct {
    VkFormat f;
    uint8_t whole;
} k_vfmt[] = {
    {VK_FORMAT_UNDEFINED, 0},
#define FLOATS(a, b, c, d) {a, 0}, {b, 0}, {c, 0}, {d, 0}
    FLOATS(VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT),
    FLOATS(VK_FORMAT_R16_SFLOAT, VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT),
#define FRACTIONS(a, b, d, whole) \
    {a, 0}, {b, 0}, {d, 0}, {d, 0}, {a, whole}, {b, whole}, {d, whole}, { d, whole }
    FRACTIONS(VK_FORMAT_R8_UNORM, VK_FORMAT_R8G8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, RSV_WHOLE_UBYTE),
    FRACTIONS(VK_FORMAT_R8_SNORM, VK_FORMAT_R8G8_SNORM, VK_FORMAT_R8G8B8A8_SNORM, RSV_WHOLE_BYTE),
    FRACTIONS(VK_FORMAT_R16_UNORM, VK_FORMAT_R16G16_UNORM, VK_FORMAT_R16G16B16A16_UNORM, RSV_WHOLE_USHORT),
    FRACTIONS(VK_FORMAT_R16_SNORM, VK_FORMAT_R16G16_SNORM, VK_FORMAT_R16G16B16A16_SNORM, RSV_WHOLE_SHORT),
    {VK_FORMAT_B8G8R8A8_UNORM, 0},
};
enum {
    RSM_VF_FLOAT = 1,
    RSM_VF_HALF = 5,
    RSM_VF_UBYTE = 9,
    RSM_VF_BYTE = 17,
    RSM_VF_USHORT = 25,
    RSM_VF_SHORT = 33,
    RSM_VF_BGRA = 41
};
_Static_assert((int)RSM_VF_LAST == (int)RSM_VF_BGRA, "as vk_ready.c reads them");

uint8_t rsm_vfmt(GLint size, GLenum type, bool normalized, size_t *bytes, size_t *packed, uint32_t *pad) {
    int base, unit;
    *pad = 0;
    switch (type) {
    case GL_FLOAT: base = RSM_VF_FLOAT, unit = 4; break;
    case GL_HALF_FLOAT: base = RSM_VF_HALF, unit = 2; break;
    case GL_UNSIGNED_BYTE: base = RSM_VF_UBYTE, unit = 1; break;
    case GL_BYTE: base = RSM_VF_BYTE, unit = 1; break;
    case GL_UNSIGNED_SHORT: base = RSM_VF_USHORT, unit = 2; break;
    case GL_SHORT: base = RSM_VF_SHORT, unit = 2; break;
    default: return 0;
    }
    if (size == GL_BGRA) {
        *bytes = *packed = 4;
        return type == GL_UNSIGNED_BYTE ? RSM_VF_BGRA : 0;
    }
    if (size < 1 || size > 4)
        return 0;
    *bytes = (size_t)(size * unit);
    *packed = (*bytes + 3) & ~(size_t)3;
    // (there is no format of three small ones that every chip has: the fourth is read too, and has to be a one, which
    // only a copy can give it)
    if (size == 3 && unit < 4)
        *pad = unit == 2         ? type == GL_HALF_FLOAT ? 0x3C00
                                   : !normalized         ? 1
                                   : type == GL_SHORT    ? 32767
                                                         : 65535
               : !normalized     ? 1
               : type == GL_BYTE ? 127
                                 : 255;
    return (uint8_t)(base + size - 1 + (base >= RSM_VF_UBYTE && !normalized ? 4 : 0));
}

VkStencilOpState rsm_stencil_state(uint64_t ds, int face) {
    uint64_t k = ds >> (5 + 28 * face);
    return (VkStencilOpState){.failOp = (VkStencilOp)(k >> 3 & 7),
                              .passOp = (VkStencilOp)(k >> 9 & 7),
                              .depthFailOp = (VkStencilOp)(k >> 6 & 7),
                              .compareOp = (VkCompareOp)(k & 7),
                              .compareMask = (uint32_t)(k >> 12 & 0xFF),
                              .writeMask = (uint32_t)(k >> 20 & 0xFF)};
}

// --- Making one ----------------------------------------------------------------------------------
VkPipeline rsm_make(RSMContext *ctx, const rsm_pkey *k, VkShaderModule vs, VkShaderModule fs) {
    VkVertexInputBindingDescription vb[RSM_MAX_ATTRIBS];
    VkVertexInputAttributeDescription va[RSM_MAX_ATTRIBS];
    uint32_t n = 0, whole[3] = {0};  // and the sizes
    for (uint32_t i = 0; i < RSM_MAX_ATTRIBS; i++) {
        if (!k->fmt[i])
            continue;
        vb[n] = (VkVertexInputBindingDescription){
            i, k->stride[i], k->instanced >> i & 1 ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX};
        va[n++] = (VkVertexInputAttributeDescription){i, i, k_vfmt[k->fmt[i]].f, 0};
        whole[i / 8] |= (uint32_t)k_vfmt[k->fmt[i]].whole << i % 8 * 4;
        whole[2] |= (uint32_t)(k->fmt[i] == RSM_VF_BGRA ? 3 : (k->fmt[i] - 1) % 4) << 2 * i;
    }
    VkSpecializationMapEntry me[3] = {{RSV_SPEC_WHOLE_LO, 0, 4}, {RSV_SPEC_WHOLE_HI, 4, 4}, {RSV_SPEC_SIZES, 8, 4}},
                             fe[2] = {{RSV_SPEC_ALPHA, 0, 4}, {RSV_SPEC_CUT, 4, 4}};
    int32_t of_fs[2] = {k->alpha_func, k->cut};
    VkSpecializationInfo vsi = {3, me, 12, whole}, fsi = {k->cut ? 2 : 1, fe, k->cut ? 8 : 4, of_fs};
    VkPipelineShaderStageCreateInfo st[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs,
         .pName = "main", .pSpecializationInfo = &vsi},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs,
         .pName = "main", .pSpecializationInfo = &fsi}};
    VkPipelineVertexInputStateCreateInfo vi = {
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, .vertexBindingDescriptionCount = n,
        .pVertexBindingDescriptions = vb, .vertexAttributeDescriptionCount = n, .pVertexAttributeDescriptions = va};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                 .topology = (VkPrimitiveTopology)k->topology};
    VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1,
                                            .scissorCount = 1};
    VkPipelineRasterizationStateCreateInfo rs = {
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = k->lines ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL, .cullMode = k->raster & 3u,
        .frontFace = k->raster & 4u ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1};
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                               .rasterizationSamples = (VkSampleCountFlagBits)k->samples};
    VkPipelineDepthStencilStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
                                                .depthTestEnable =
                                                    (k->ds & 7) != VK_COMPARE_OP_ALWAYS || (k->ds >> 3 & 1),
                                                .depthWriteEnable = k->ds >> 3 & 1,
                                                .depthCompareOp = (VkCompareOp)(k->ds & 7),
                                                .stencilTestEnable = k->ds >> 4 & 1,
                                                .front = rsm_stencil_state(k->ds, 0),
                                                .back = rsm_stencil_state(k->ds, 1),
                                                .maxDepthBounds = 1};
    VkPipelineColorBlendAttachmentState ba = {k->blend, k->src_rgb, k->dst_rgb, k->eq_rgb,
                                              k->src_a, k->dst_a,   k->eq_a,    k->color_mask};
    VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                              .attachmentCount = k->color_fmt ? 1 : 0, .pAttachments = &ba};
    static const VkDynamicState dy[] = {
        VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS,
        VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK,
        // with extended dynamic state 1
        VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
        VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP, VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE,
        VK_DYNAMIC_STATE_STENCIL_OP};
    VkPipelineDynamicStateCreateInfo dn = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
                                           .dynamicStateCount = rsv.eds ? 13 : 6, .pDynamicStates = dy};
    VkFormat cf = (VkFormat)k->color_fmt, df = (VkFormat)k->depth_fmt;
    VkPipelineRenderingCreateInfo ri = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
                                        .colorAttachmentCount = cf ? 1 : 0, .pColorAttachmentFormats = &cf,
                                        .depthAttachmentFormat = df,
                                        .stencilAttachmentFormat = df == rsv.depth_stencil ? df : VK_FORMAT_UNDEFINED};
    VkGraphicsPipelineCreateInfo gi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
                                       &ri,
                                       .stageCount = 2,
                                       .pStages = st,
                                       .pVertexInputState = &vi,
                                       .pInputAssemblyState = &ia,
                                       .pViewportState = &vp,
                                       .pRasterizationState = &rs,
                                       .pMultisampleState = &ms,
                                       .pDepthStencilState = &ds,
                                       .pColorBlendState = &cb,
                                       .pDynamicState = &dn,
                                       .layout = ctx->layout[k->n_tex]};
    VkPipeline p = VK_NULL_HANDLE;
    VkResult r = vk.vkCreateGraphicsPipelines(rsv.dev, ctx->pcache, 1, &gi, NULL, &p);
    if (r) {
        rsm_log("vkCreateGraphicsPipelines failed (%d): its draws are left out", r);
        if (r == VK_ERROR_OUT_OF_DEVICE_MEMORY || r == VK_ERROR_OUT_OF_HOST_MEMORY)
            rsm_no_room("a pipeline");
        return VK_NULL_HANDLE;
    }
    return p;
}

enum { RSM_NO_PIPELINE = 1 };  // in the map: this one can't be made, and isn't tried again at every draw
static VkPipeline rsm_pipeline_of(RSMContext *ctx, rsm_module *vs, rsm_module *fs, const rsm_pkey *k) {
    uint64_t pipe = rsm_map_get(&ctx->pipelines, k);
    if (!pipe) {
        bool ok = rsm_module_wait(vs);
        if (rsm_module_wait(fs) && ok) {
            bool ready = rsm_ready_ask(ctx, vs, fs, k);
            double t = rsm_now_ms();
            pipe = (uint64_t)rsm_make(ctx, k, vs->mod, fs->mod);
            t = rsm_now_ms() - t;
            ctx->n_pipelines++;
            ctx->pipeline_ms += t;
            ctx->pipeline_most = t > ctx->pipeline_most ? t : ctx->pipeline_most;
            ctx->n_in_play += !ready;
            ctx->in_play_ms += ready ? 0 : t;
        }
        rsm_map_put(&ctx->pipelines, k, pipe = pipe ? pipe : RSM_NO_PIPELINE);
    }
    return pipe == RSM_NO_PIPELINE ? VK_NULL_HANDLE : (VkPipeline)pipe;
}
VkPipeline rsm_pipeline(RSMContext *ctx, RSMProgram *p, const rsm_pkey *k) {
    return rsm_pipeline_of(ctx, p->vs, p->fs, k);
}

// A clear of some of the colours, or of some of the stencil's bits: a triangle over the whole target, its colour a push
// constant, with DS for its state (rsm_dyn).
static const char kClearVS[] =
    "#version 450\nvoid main() {\n"
    "  gl_Position = vec4(gl_VertexIndex == 1 ? 3.0 : -1.0, gl_VertexIndex == 2 ? 3.0 : -1.0, 0.0, 1.0);\n}\n";
static const char kClearFS[] =
    "#version 450\nlayout(push_constant) uniform rs_push { layout(offset = 16) vec4 rs_color; };\n"
    "layout(location = 0) out vec4 color;\nvoid main() { color = rs_color; }\n";
VkPipeline rsm_clear_pipeline(RSMContext *ctx, unsigned mask, uint64_t ds) {
    rsm_pkey k = {.vs = ctx->clear_vs->uid,
                  .fs = ctx->clear_fs->uid,
                  .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
                  .color_fmt = ctx->pass_color_fmt,
                  .depth_fmt = ctx->pass_depth_fmt,
                  .color_mask = (uint8_t)mask,
                  .alpha_func = 7,
                  .samples = (uint8_t)ctx->pass_samples,
                  .ds = rsv.eds ? 0 : ds};
    return rsm_pipeline_of(ctx, ctx->clear_vs, ctx->clear_fs, &k);
}

// --- Descriptor sets ---------------------------------------------------------------------------------
VkDescriptorSet rsm_new_set(RSMContext *ctx, VkDescriptorSetLayout l) {
    if (!ctx->pool_left) {
        enum { SETS = 256 };
        VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SETS * RSM_MAX_UNITS},
                                      {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, SETS * 2}};
        VkDescriptorPoolCreateInfo pi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = SETS,
                                         .poolSizeCount = 2, .pPoolSizes = ps};
        VkDescriptorPool p;
        VkResult r = vk.vkCreateDescriptorPool(rsv.dev, &pi, NULL, &p);
        if (r)
            rsm_stop("the graphics card's driver has no memory left for a draw's textures (%d)", r);
        *rsm_push(&ctx->pools) = p;
        ctx->pool_left = SETS;
    }
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                      .descriptorPool = ctx->pools.v[ctx->pools.n - 1], .descriptorSetCount = 1,
                                      .pSetLayouts = &l};
    VkDescriptorSet s;
    VkResult r = vk.vkAllocateDescriptorSets(rsv.dev, &ai, &s);
    if (r)
        rsm_stop("the graphics card's driver has no memory left for a draw's textures (%d)", r);
    ctx->pool_left--;
    return s;
}

// A set of textures is made once for each content: a whole run has some hundreds.
typedef struct rsm_texset {
    struct rsm_texset *next;
    int n;
    uint32_t key[2 * RSM_MAX_UNITS];  // view and sampler, by their uid
    VkDescriptorSet set;
} rsm_texset;

VkDescriptorSet rsm_texture_set(RSMContext *ctx, const uint32_t *key, const VkDescriptorImageInfo *info, int n) {
    size_t bytes = (size_t)n * 8;
    rsm_texset **head = &ctx->sets[rsm_hash(key, bytes) & 1023];
    for (rsm_texset *s = *head; s; s = s->next)
        if (s->n == n && !memcmp(s->key, key, bytes))
            return s->set;
    rsm_texset *s = calloc(1, sizeof *s);
    if (!s)
        abort();
    s->next = *head;
    *head = s;
    s->n = n;
    memcpy(s->key, key, bytes);
    s->set = ctx->free_sets[n].n ? ctx->free_sets[n].v[--ctx->free_sets[n].n] : rsm_new_set(ctx, ctx->tex_layout[n]);
    VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = s->set, .descriptorCount = 1,
                              .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER};
    VkWriteDescriptorSet ws[RSM_MAX_UNITS];
    for (int i = 0; i < n; i++) {
        ws[i] = w;
        ws[i].dstBinding = (uint32_t)i;
        ws[i].pImageInfo = &info[i];
    }
    vk.vkUpdateDescriptorSets(rsv.dev, (uint32_t)n, ws, 0, NULL);
    return s->set;
}

void rsm_views_gone(RSMContext *ctx, const RSMImage *im) {
    if (!im->n_views)
        return;
    uint32_t lo = UINT32_MAX, hi = 0;
    for (int i = 0; i < im->n_views; i++) {
        lo = im->views[i].uid < lo ? im->views[i].uid : lo;
        hi = im->views[i].uid > hi ? im->views[i].uid : hi;
    }
    for (int h = 0; h < 1024; h++)
        for (rsm_texset **at = &ctx->sets[h], *s; (s = *at);) {
            bool gone = false;
            for (int i = 0; i < s->n && !gone; i++)
                if (s->key[2 * i] >= lo && s->key[2 * i] <= hi)
                    for (int v = 0; v < im->n_views; v++)
                        gone |= im->views[v].uid == s->key[2 * i];
            if (!gone) {
                at = &s->next;
                continue;
            }
            *at = s->next;
            rsm_retire(ctx, RSM_GONE_SET, (uint64_t)s->set, NULL, s->n);
            free(s);
        }
    ctx->cur_set = VK_NULL_HANDLE;
}

// --- What every pipeline shares --------------------------------------------------------------------------
bool rsm_pipes_open(RSMContext *ctx) {
    rsm_map_init(&ctx->pipelines, sizeof(rsm_pkey));
    rsm_map_init(&ctx->samplers, sizeof(uint64_t));
    rsm_map_init(&ctx->modules, sizeof(uint64_t));
    ctx->clear_vs = rsm_module_own(ctx, kClearVS, false);
    ctx->clear_fs = rsm_module_own(ctx, kClearFS, true);
    VkDescriptorSetLayoutBinding b[RSM_MAX_UNITS] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT, NULL},
        {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL}};
    VkDescriptorSetLayoutCreateInfo li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2,
                                          .pBindings = b};
    if (vk.vkCreateDescriptorSetLayout(rsv.dev, &li, NULL, &ctx->block_layout))
        return false;
    for (uint32_t i = 0; i < RSM_MAX_UNITS; i++)
        b[i] = (VkDescriptorSetLayoutBinding){i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                              VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    // (the alpha test's reference, and at 16 the clear's colour)
    VkPushConstantRange pc = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, 32};
    for (uint32_t n = 0; n <= RSM_MAX_UNITS; n++) {
        li.bindingCount = n;
        if (vk.vkCreateDescriptorSetLayout(rsv.dev, &li, NULL, &ctx->tex_layout[n]))
            return false;
        VkDescriptorSetLayout sl[2] = {ctx->block_layout, ctx->tex_layout[n]};
        VkPipelineLayoutCreateInfo pi = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 2,
                                         .pSetLayouts = sl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pc};
        if (vk.vkCreatePipelineLayout(rsv.dev, &pi, NULL, &ctx->layout[n]))
            return false;
    }
    VkPipelineCacheCreateInfo ci = {VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    if (vk.vkCreatePipelineCache(rsv.dev, &ci, NULL, &ctx->pcache))
        return false;
    rsm_ready_open(ctx);
    return true;
}

void rsm_pipes_close(RSMContext *ctx) {
    rsm_ready_close(ctx);
    for (uint32_t i = 0; i < ctx->pipelines.cap; i++)
        if (ctx->pipelines.hashes[i] && ctx->pipelines.vals[i] != RSM_NO_PIPELINE)
            vk.vkDestroyPipeline(rsv.dev, (VkPipeline)ctx->pipelines.vals[i], NULL);
    for (uint32_t i = 0; i < ctx->modules.cap; i++)
        if (ctx->modules.hashes[i])
            rsm_module_free((rsm_module *)ctx->modules.vals[i]);
    rsm_module_free(ctx->clear_vs);
    rsm_module_free(ctx->clear_fs);
    for (uint32_t i = 0; i < ctx->smps.n; i++)
        vk.vkDestroySampler(rsv.dev, ctx->smps.v[i].smp, NULL);
    for (uint32_t i = 0; i < ctx->pools.n; i++)
        vk.vkDestroyDescriptorPool(rsv.dev, ctx->pools.v[i], NULL);
    for (int h = 0; h < 1024; h++)
        for (rsm_texset *s = ctx->sets[h], *next; s; s = next) {
            next = s->next;
            free(s);
        }
    for (int n = 0; n <= RSM_MAX_UNITS; n++) {
        if (ctx->layout[n])
            vk.vkDestroyPipelineLayout(rsv.dev, ctx->layout[n], NULL);
        if (ctx->tex_layout[n])
            vk.vkDestroyDescriptorSetLayout(rsv.dev, ctx->tex_layout[n], NULL);
        free(ctx->free_sets[n].v);
    }
    if (ctx->block_layout)
        vk.vkDestroyDescriptorSetLayout(rsv.dev, ctx->block_layout, NULL);
    if (ctx->pcache)
        vk.vkDestroyPipelineCache(rsv.dev, ctx->pcache, NULL);
    rsm_map_free(&ctx->pipelines);
    rsm_map_free(&ctx->samplers);
    rsm_map_free(&ctx->modules);
    free(ctx->smps.v);
    free(ctx->pools.v);
    free(ctx->free_blocks.v);
}
