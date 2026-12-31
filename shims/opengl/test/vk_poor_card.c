// The rest of vk_poor.c: a small graphics card's limits and memory, and a card that goes away. What the renderer asks for
// is held against them, and whatever is too much is said ("vk_poor: too much: ...") or refused.
//
//   RS_POOR_LIMITS=1        the least that Vulkan lets a card have, for what the renderer uses
//   RS_POOR_MEMORY=<MB>     so much memory in all, for the card's own and the rest: no more is given
//   RS_POOR_LAZY=1          a phone's kind of memory that is only there once something is stored in it
//   RS_POOR_LOST=<n>        the card is lost at the n-th vkQueueSubmit2
//   RS_POOR_STUCK=<n>       it never gets done with the n-th
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int on(const char *name) {
    const char *e = getenv(name);
    return e ? atoi(e) : 0;
}
#define TOO_MUCH(...) (fprintf(stderr, "vk_poor: too much: " __VA_ARGS__), fputc('\n', stderr))

void poor_limits(VkPhysicalDeviceLimits *l) {
    if (!on("RS_POOR_LIMITS"))
        return;
    l->maxImageDimension2D = l->maxImageDimensionCube = 4096;
    l->maxUniformBufferRange = 16384;
    l->maxPushConstantsSize = 128;
    l->maxMemoryAllocationCount = 4096;
    l->maxSamplerAllocationCount = 4000;
    l->bufferImageGranularity = 131072;
    l->maxPerStageDescriptorSamplers = l->maxPerStageDescriptorSampledImages = 16;
    l->maxDescriptorSetUniformBuffersDynamic = 8;
    l->maxVertexInputAttributes = l->maxVertexInputBindings = 16;
    l->maxVertexInputAttributeOffset = 2047;
    l->maxVertexInputBindingStride = 2048;
    l->minUniformBufferOffsetAlignment = 256;
    l->nonCoherentAtomSize = 256;
    l->framebufferColorSampleCounts &= VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT;
    l->framebufferDepthSampleCounts &= VK_SAMPLE_COUNT_1_BIT | VK_SAMPLE_COUNT_4_BIT;
}

// --- Memory --------------------------------------------------------------------------------------
static PFN_vkGetPhysicalDeviceMemoryProperties r_mem;
static PFN_vkGetPhysicalDeviceMemoryProperties2 r_mem2;
static PFN_vkAllocateMemory r_allocate;
static PFN_vkFreeMemory r_free;
static PFN_vkCreateImage r_image;
static PFN_vkGetImageMemoryRequirements r_need;
static PFN_vkGetImageMemoryRequirements2 r_need2;
static uint32_t lazy_type = UINT32_MAX, lazy_real;
static _Atomic long long used;
static _Atomic int allocations;

static void mem_of(VkPhysicalDeviceMemoryProperties *m) {
    if (on("RS_POOR_MEMORY"))
        for (uint32_t i = 0; i < m->memoryHeapCount; i++) {
            VkDeviceSize most = (VkDeviceSize)on("RS_POOR_MEMORY") << 20;
            m->memoryHeaps[i].size = m->memoryHeaps[i].size > most ? most : m->memoryHeaps[i].size;
        }
    if (on("RS_POOR_LIMITS"))  // (nothing the CPU writes is seen without a flush)
        for (uint32_t i = 0; i < m->memoryTypeCount; i++)
            m->memoryTypes[i].propertyFlags &= ~(VkMemoryPropertyFlags)VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    if (on("RS_POOR_LAZY") && m->memoryTypeCount < VK_MAX_MEMORY_TYPES) {
        lazy_type = m->memoryTypeCount++;
        for (lazy_real = 0; !(m->memoryTypes[lazy_real].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);)
            lazy_real++;
        m->memoryTypes[lazy_type] = (VkMemoryType){
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT, m->memoryTypes[lazy_real].heapIndex};
    }
}
static VKAPI_ATTR void VKAPI_CALL mem(VkPhysicalDevice d, VkPhysicalDeviceMemoryProperties *m) { r_mem(d, m), mem_of(m); }
static VKAPI_ATTR void VKAPI_CALL mem2(VkPhysicalDevice d, VkPhysicalDeviceMemoryProperties2 *m) {
    r_mem2(d, m);
    mem_of(&m->memoryProperties);
}

enum { MOST = 1 << 16 };
static struct {
    _Atomic uint64_t of;
    _Atomic long long bytes;
} known[MOST];  // sizes, by the memory's handle
static VKAPI_ATTR VkResult VKAPI_CALL allocate(VkDevice d, const VkMemoryAllocateInfo *ai, const VkAllocationCallbacks *a,
                                               VkDeviceMemory *out) {
    VkMemoryAllocateInfo i = *ai;
    long long most = (long long)on("RS_POOR_MEMORY") << 20, n = (long long)i.allocationSize;
    if (most && used + n > most)
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    if (i.memoryTypeIndex == lazy_type) {
        static _Atomic int told;
        if (!told++)
            fprintf(stderr, "vk_poor: memory of the lazy kind is used\n");
        i.memoryTypeIndex = lazy_real;
    }
    VkResult r = r_allocate(d, &i, a, out);
    if (r)
        return r;
    used += n;
    if (on("RS_POOR_LIMITS") && ++allocations > 4096)
        TOO_MUCH("%d pieces of memory", (int)allocations);
    uint64_t none = 0, h = (uint64_t)*out;
    size_t k = (size_t)(h * 11400714819323198485ull >> 48);
    while (!atomic_compare_exchange_strong(&known[k].of, &none, h))
        none = 0, k = (k + 1) % MOST;
    known[k].bytes = n;
    return r;
}
static VKAPI_ATTR void VKAPI_CALL give_back(VkDevice d, VkDeviceMemory m, const VkAllocationCallbacks *a) {
    if (m)
        for (size_t k = (size_t)((uint64_t)m * 11400714819323198485ull >> 48), n = 0; n < MOST; n++, k = (k + 1) % MOST)
            if (known[k].of == (uint64_t)m) {
                used -= known[k].bytes;
                allocations--;
                known[k].of = 0;  // (a gap in a chain only means a few looks more: the table is never near full)
                break;
            }
    r_free(d, m, a);
}

static _Atomic uint64_t lazy_images[256];
static VKAPI_ATTR VkResult VKAPI_CALL image(VkDevice d, const VkImageCreateInfo *ci, const VkAllocationCallbacks *a,
                                            VkImage *out) {
    if (on("RS_POOR_LIMITS") && (ci->extent.width > 4096 || ci->extent.height > 4096))
        TOO_MUCH("an image of %u x %u", ci->extent.width, ci->extent.height);
    VkResult r = r_image(d, ci, a, out);
    static _Atomic unsigned next;
    if (!r && ci->usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT)
        lazy_images[next++ % 256] = (uint64_t)*out;
    return r;
}
static void need_of(VkImage im, VkMemoryRequirements *r) {
    for (int i = 0; lazy_type != UINT32_MAX && i < 256; i++)
        if (lazy_images[i] == (uint64_t)im && im)
            r->memoryTypeBits |= 1u << lazy_type;
}
static VKAPI_ATTR void VKAPI_CALL need(VkDevice d, VkImage im, VkMemoryRequirements *r) { r_need(d, im, r), need_of(im, r); }
static VKAPI_ATTR void VKAPI_CALL need2(VkDevice d, const VkImageMemoryRequirementsInfo2 *i, VkMemoryRequirements2 *r) {
    r_need2(d, i, r);
    need_of(i->image, &r->memoryRequirements);
}

// --- What is asked for -------------------------------------------------------------------------------
static PFN_vkCreateDescriptorSetLayout r_layout;
static PFN_vkCreateGraphicsPipelines r_pipelines;
static PFN_vkCreateSampler r_sampler;
static PFN_vkCmdBindDescriptorSets r_bind;
static PFN_vkUpdateDescriptorSets r_update;
static PFN_vkCreateDescriptorPool r_pool;
static VKAPI_ATTR VkResult VKAPI_CALL layout(VkDevice d, const VkDescriptorSetLayoutCreateInfo *ci,
                                             const VkAllocationCallbacks *a, VkDescriptorSetLayout *out) {
    uint32_t images = 0, moving = 0;
    for (uint32_t i = 0; i < ci->bindingCount; i++) {
        images += ci->pBindings[i].descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER ? ci->pBindings[i].descriptorCount : 0;
        moving += ci->pBindings[i].descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC ? ci->pBindings[i].descriptorCount : 0;
    }
    if (images > 16 || moving > 8)
        TOO_MUCH("%u textures and %u uniform buffers in a set", images, moving);
    return r_layout(d, ci, a, out);
}
static VKAPI_ATTR VkResult VKAPI_CALL pipelines(VkDevice d, VkPipelineCache c, uint32_t n, const VkGraphicsPipelineCreateInfo *ci,
                                                const VkAllocationCallbacks *a, VkPipeline *out) {
    for (uint32_t i = 0; i < n; i++) {
        const VkPipelineVertexInputStateCreateInfo *v = ci[i].pVertexInputState;
        for (uint32_t b = 0; v && b < v->vertexBindingDescriptionCount; b++)
            if (v->pVertexBindingDescriptions[b].stride > 2048 || v->vertexBindingDescriptionCount > 16)
                TOO_MUCH("vertices of %u bytes from %u buffers", v->pVertexBindingDescriptions[b].stride, v->vertexBindingDescriptionCount);
    }
    return r_pipelines(d, c, n, ci, a, out);
}
static VKAPI_ATTR VkResult VKAPI_CALL sampler(VkDevice d, const VkSamplerCreateInfo *ci, const VkAllocationCallbacks *a,
                                              VkSampler *out) {
    static _Atomic int n;
    if (++n > 4000)
        TOO_MUCH("%d samplers", (int)n);
    return r_sampler(d, ci, a, out);
}
static VKAPI_ATTR void VKAPI_CALL bind(VkCommandBuffer cb, VkPipelineBindPoint p, VkPipelineLayout l, uint32_t first, uint32_t n,
                                       const VkDescriptorSet *s, uint32_t k, const uint32_t *off) {
    for (uint32_t i = 0; i < k; i++)
        if (off[i] % 256)
            TOO_MUCH("a uniform block at %u", off[i]);
    r_bind(cb, p, l, first, n, s, k, off);
}
static VKAPI_ATTR void VKAPI_CALL update(VkDevice d, uint32_t n, const VkWriteDescriptorSet *w, uint32_t c,
                                         const VkCopyDescriptorSet *cs) {
    for (uint32_t i = 0; i < n; i++)
        if (w[i].descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC && w[i].pBufferInfo->range > 16384)
            TOO_MUCH("a uniform block of %llu bytes", (unsigned long long)w[i].pBufferInfo->range);
    r_update(d, n, w, c, cs);
}
static VKAPI_ATTR VkResult VKAPI_CALL pool(VkDevice d, const VkDescriptorPoolCreateInfo *ci, const VkAllocationCallbacks *a,
                                           VkDescriptorPool *out) {
    static _Atomic int n;
    if (++n > 64)
        TOO_MUCH("%d pools of descriptors", (int)n);
    return r_pool(d, ci, a, out);
}

// --- The queue -----------------------------------------------------------------------------------------
static PFN_vkQueueSubmit2 r_submit;
static PFN_vkWaitSemaphores r_wait;
static _Atomic int submits;
static VKAPI_ATTR VkResult VKAPI_CALL submit(VkQueue q, uint32_t n, const VkSubmitInfo2 *s, VkFence f) {
    int k = ++submits;
    if (on("RS_POOR_LOST") && k >= on("RS_POOR_LOST"))
        return VK_ERROR_DEVICE_LOST;
    return r_submit(q, n, s, f);
}
static VKAPI_ATTR VkResult VKAPI_CALL wait_for(VkDevice d, const VkSemaphoreWaitInfo *i, uint64_t limit) {
    if (on("RS_POOR_STUCK") && submits >= on("RS_POOR_STUCK"))
        return VK_TIMEOUT;  // (at once: a test needn't wait)
    return r_wait(d, i, limit);
}

static PFN_vkGetDeviceProcAddr r_proc;
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL card_function(VkDevice d, const char *name) {
    PFN_vkVoidFunction f = r_proc(d, name);
#define WRAP(when, fn, keep, mine) \
    if (f && (when) && (!strcmp(name, #fn) || !strcmp(name, #fn "KHR"))) { \
        keep = (PFN_##fn)f; \
        return (PFN_vkVoidFunction)mine; \
    }
    const int limits = on("RS_POOR_LIMITS"), memory = limits || on("RS_POOR_MEMORY") || on("RS_POOR_LAZY");
    WRAP(memory, vkAllocateMemory, r_allocate, allocate)
    WRAP(memory, vkFreeMemory, r_free, give_back)
    WRAP(memory, vkCreateImage, r_image, image)
    WRAP(memory, vkGetImageMemoryRequirements, r_need, need)
    WRAP(memory, vkGetImageMemoryRequirements2, r_need2, need2)
    WRAP(limits, vkCreateDescriptorSetLayout, r_layout, layout)
    WRAP(limits, vkCreateGraphicsPipelines, r_pipelines, pipelines)
    WRAP(limits, vkCreateSampler, r_sampler, sampler)
    WRAP(limits, vkCmdBindDescriptorSets, r_bind, bind)
    WRAP(limits, vkUpdateDescriptorSets, r_update, update)
    WRAP(limits, vkCreateDescriptorPool, r_pool, pool)
    WRAP(1, vkQueueSubmit2, r_submit, submit)
    WRAP(1, vkWaitSemaphores, r_wait, wait_for)
#undef WRAP
    return f;
}

// F, the real function NAME, or one of these in its place
PFN_vkVoidFunction poor_card(const char *name, PFN_vkVoidFunction f) {
    if (f && !strcmp(name, "vkGetPhysicalDeviceMemoryProperties"))
        return r_mem = (PFN_vkGetPhysicalDeviceMemoryProperties)f, (PFN_vkVoidFunction)mem;
    if (f && !strcmp(name, "vkGetPhysicalDeviceMemoryProperties2"))
        return r_mem2 = (PFN_vkGetPhysicalDeviceMemoryProperties2)f, (PFN_vkVoidFunction)mem2;
    if (f && !strcmp(name, "vkGetDeviceProcAddr"))
        return r_proc = (PFN_vkGetDeviceProcAddr)f, (PFN_vkVoidFunction)card_function;
    return f;
}
