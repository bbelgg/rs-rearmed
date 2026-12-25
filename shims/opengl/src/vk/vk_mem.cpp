// Vulkan core: memory, by the Vulkan Memory Allocator (one header, MIT), which picks the kind of memory and cuts the
// big blocks the driver gives into buffers and images.
#include "vk_mem.h"

#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 0
#define VMA_VULKAN_VERSION 1001000
#define VMA_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#include <vk_mem_alloc.h>
#pragma GCC diagnostic pop

static VmaAllocator vma;

static size_t g_now[RSV_M_KINDS], g_most[RSV_M_KINDS];
void rsv_mem_count(int kind, ptrdiff_t bytes) {
    size_t n = __atomic_add_fetch(&g_now[kind], (size_t)bytes, __ATOMIC_RELAXED);
    size_t most = __atomic_load_n(&g_most[kind], __ATOMIC_RELAXED);
    while (bytes > 0 && n > most &&
           !__atomic_compare_exchange_n(&g_most[kind], &most, n, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
        ;
}
void rsv_mem_use(size_t now[RSV_M_KINDS], size_t most[RSV_M_KINDS]) {
    for (int k = 0; k < RSV_M_KINDS; k++) {
        now[k] = __atomic_load_n(&g_now[k], __ATOMIC_RELAXED);
        most[k] = __atomic_load_n(&g_most[k], __ATOMIC_RELAXED);
    }
}
static size_t size_of(VmaAllocation a) {
    VmaAllocationInfo i = {};
    vmaGetAllocationInfo(vma, a, &i);
    return (size_t)i.size;
}
static void VKAPI_PTR asked(VmaAllocator, uint32_t, VkDeviceMemory, VkDeviceSize n, void *) {
    rsv_mem_count(RSV_M_DRIVER, (ptrdiff_t)n);
}
static void VKAPI_PTR given_back(VmaAllocator, uint32_t, VkDeviceMemory, VkDeviceSize n, void *) {
    rsv_mem_count(RSV_M_DRIVER, -(ptrdiff_t)n);
}

// (one more function that VMA wants from its 3.4.0 on, and has no place for before)
template <typename F> static auto properties2(F &f, int) -> decltype((void)f.vkGetPhysicalDeviceProperties2KHR) {
    f.vkGetPhysicalDeviceProperties2KHR = vk.vkGetPhysicalDeviceProperties2;
}
template <typename F> static void properties2(F &, long) {}

bool rsv_mem_open(void) {
    if (vma)
        return true;
    VmaVulkanFunctions f = {};
    f.vkGetInstanceProcAddr = vk.vkGetInstanceProcAddr;
    f.vkGetDeviceProcAddr = vk.vkGetDeviceProcAddr;
    // clang-format off
#define F(n) f.n = vk.n;
    F(vkGetPhysicalDeviceProperties) F(vkGetPhysicalDeviceMemoryProperties) F(vkAllocateMemory) F(vkFreeMemory)
    F(vkMapMemory) F(vkUnmapMemory) F(vkFlushMappedMemoryRanges) F(vkInvalidateMappedMemoryRanges)
    F(vkBindBufferMemory) F(vkBindImageMemory) F(vkGetBufferMemoryRequirements) F(vkGetImageMemoryRequirements)
    F(vkCreateBuffer) F(vkDestroyBuffer) F(vkCreateImage) F(vkDestroyImage) F(vkCmdCopyBuffer)
#undef F
    // clang-format on
    f.vkGetBufferMemoryRequirements2KHR = vk.vkGetBufferMemoryRequirements2;
    f.vkGetImageMemoryRequirements2KHR = vk.vkGetImageMemoryRequirements2;
    f.vkBindBufferMemory2KHR = vk.vkBindBufferMemory2;
    f.vkBindImageMemory2KHR = vk.vkBindImageMemory2;
    f.vkGetPhysicalDeviceMemoryProperties2KHR = vk.vkGetPhysicalDeviceMemoryProperties2;
    properties2(f, 0);
    VmaAllocatorCreateInfo ci = {};
    ci.physicalDevice = rsv.phys;
    ci.device = rsv.dev;
    ci.instance = rsv.instance;
    ci.pVulkanFunctions = &f;
    ci.vulkanApiVersion = VK_API_VERSION_1_1;
    // (the allocator's own 256 MB leave a third of what the driver gives unused: the games' pictures are 300 MB in all)
    ci.preferredLargeHeapBlockSize = 64u << 20;
    VmaDeviceMemoryCallbacks cb = {asked, given_back, nullptr};
    ci.pDeviceMemoryCallbacks = &cb;
    return vmaCreateAllocator(&ci, &vma) == VK_SUCCESS;
}

void rsv_mem_close(void) {
    if (vma)
        vmaDestroyAllocator(vma);
    vma = nullptr;
}

VkBuffer rsv_buffer_new(size_t size, VkBufferUsageFlags usage, int where, void **mem, void **map) {
    VkBufferCreateInfo ci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    ci.size = size ? size : 4;
    ci.usage = usage;
    VmaAllocationCreateInfo ai = {};
    ai.usage = where == RSV_READ ? VMA_MEMORY_USAGE_AUTO_PREFER_HOST : VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    ai.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT |
               (where == RSV_READ    ? VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT
                : where == RSV_WRITE ? VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT
                                     : VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                                           VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT);
    VkBuffer b = VK_NULL_HANDLE;
    VmaAllocation a = nullptr;
    VmaAllocationInfo info = {};
    *mem = nullptr;
    if (map)
        *map = nullptr;
    if (vmaCreateBuffer(vma, &ci, &ai, &b, &a, &info) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    *mem = a;
    if (map)
        *map = info.pMappedData;
    const int kind = where == RSV_GPU ? RSV_M_BUFFERS : RSV_M_FRAMES;
    vmaSetAllocationUserData(vma, a, (void *)(intptr_t)kind);
    rsv_mem_count(kind, (ptrdiff_t)info.size);
    return b;
}

void rsv_buffer_free(VkBuffer b, void *mem) {
    VmaAllocationInfo i = {};
    vmaGetAllocationInfo(vma, (VmaAllocation)mem, &i);
    rsv_mem_count((int)(intptr_t)i.pUserData, -(ptrdiff_t)i.size);
    vmaDestroyBuffer(vma, b, (VmaAllocation)mem);
}
void rsv_buffer_written(void *mem, size_t off, size_t size) { vmaFlushAllocation(vma, (VmaAllocation)mem, off, size); }
void rsv_buffer_read(void *mem, size_t off, size_t size) {
    vmaInvalidateAllocation(vma, (VmaAllocation)mem, off, size);
}

bool rsv_image_new(const VkImageCreateInfo *ci, VkImage *img, void **mem) {
    VmaAllocationCreateInfo ai = {};
    VmaAllocation a = nullptr;
    *img = VK_NULL_HANDLE;
    *mem = nullptr;
    // What is only ever drawn into may never leave the chip's tiles (vk_rules.c). A phone's driver has memory for that which
    // costs nothing until something is stored in it.
    ai.usage = VMA_MEMORY_USAGE_GPU_LAZILY_ALLOCATED;
    bool lazy = ci->usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT &&
                vmaCreateImage(vma, ci, &ai, img, &a, nullptr) == VK_SUCCESS;
    ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    if (!lazy && vmaCreateImage(vma, ci, &ai, img, &a, nullptr) != VK_SUCCESS)
        return false;
    *mem = a;
    rsv_mem_count(RSV_M_IMAGES, (ptrdiff_t)size_of(a));
    return true;
}
void rsv_image_free(VkImage img, void *mem) {
    rsv_mem_count(RSV_M_IMAGES, -(ptrdiff_t)size_of((VmaAllocation)mem));
    vmaDestroyImage(vma, img, (VmaAllocation)mem);
}
