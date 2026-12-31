// Vulkan core: the system's Vulkan, the graphics card and what it can do (vk_host.c). One device for the process,
// shared by its contexts.
#pragma once
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>

#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The functions, from the loader for the instance and from the driver for the device. A function that came to Vulkan as
// an extension is asked for by the extension's name, and by its own when the card has it in its core version alone.
// clang-format off
#define RSV_INSTANCE_FNS(X) \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) \
    X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceFeatures2) X(vkGetPhysicalDeviceFormatProperties) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceMemoryProperties2) \
    X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkEnumerateDeviceExtensionProperties) X(vkCreateDevice) \
    X(vkGetDeviceProcAddr)
#define RSV_DEVICE_FNS(X) \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory) \
    X(vkUnmapMemory) X(vkFlushMappedMemoryRanges) X(vkInvalidateMappedMemoryRanges) X(vkBindBufferMemory) \
    X(vkBindImageMemory) X(vkGetBufferMemoryRequirements) X(vkGetImageMemoryRequirements) X(vkBindBufferMemory2) \
    X(vkBindImageMemory2) X(vkGetBufferMemoryRequirements2) X(vkGetImageMemoryRequirements2) X(vkCreateBuffer) \
    X(vkDestroyBuffer) X(vkCreateImage) X(vkDestroyImage) X(vkCreateImageView) X(vkDestroyImageView) \
    X(vkCreateSampler) X(vkDestroySampler) X(vkCreateShaderModule) X(vkDestroyShaderModule) \
    X(vkCreateDescriptorSetLayout) X(vkDestroyDescriptorSetLayout) X(vkCreateDescriptorPool) \
    X(vkDestroyDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreatePipelineLayout) \
    X(vkDestroyPipelineLayout) X(vkCreatePipelineCache) X(vkDestroyPipelineCache) X(vkCreateGraphicsPipelines) \
    X(vkDestroyPipeline) X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkResetCommandPool) \
    X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkCreateSemaphore) \
    X(vkDestroySemaphore) X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdBindVertexBuffers) \
    X(vkCmdBindIndexBuffer) X(vkCmdDraw) X(vkCmdDrawIndexed) X(vkCmdPushConstants) X(vkCmdSetViewport) \
    X(vkCmdSetScissor) X(vkCmdSetStencilReference) X(vkCmdSetStencilCompareMask) \
    X(vkCmdSetStencilWriteMask) X(vkCmdSetBlendConstants) X(vkCmdClearAttachments) \
    X(vkCreateQueryPool) X(vkDestroyQueryPool) X(vkGetQueryPoolResults) X(vkCmdResetQueryPool) X(vkCmdWriteTimestamp) \
    X(vkCmdClearColorImage) X(vkCmdClearDepthStencilImage) \
    X(vkCmdCopyBuffer) X(vkCmdCopyImage) X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdBlitImage)
// (extensions of the base: NAME, the extension's suffix)
#define RSV_DEVICE_FNS_EXT(X) \
    X(vkCmdBeginRendering, "KHR") X(vkCmdEndRendering, "KHR") X(vkCmdPipelineBarrier2, "KHR") \
    X(vkQueueSubmit2, "KHR") X(vkWaitSemaphores, "KHR") X(vkGetSemaphoreCounterValue, "KHR")
// (extended dynamic state 1: only when the card has it)
#define RSV_DEVICE_FNS_EDS(X) \
    X(vkCmdSetCullMode, "EXT") X(vkCmdSetFrontFace, "EXT") X(vkCmdSetDepthTestEnable, "EXT") \
    X(vkCmdSetDepthWriteEnable, "EXT") X(vkCmdSetDepthCompareOp, "EXT") X(vkCmdSetStencilTestEnable, "EXT") \
    X(vkCmdSetStencilOp, "EXT")
// (a window's, vk_present.c: only with one)
#define RSV_INSTANCE_FNS_WINDOW(X) \
    X(vkDestroySurfaceKHR) X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR) X(vkGetPhysicalDeviceSurfacePresentModesKHR)
#define RSV_DEVICE_FNS_WINDOW(X) \
    X(vkCreateSwapchainKHR) X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) \
    X(vkQueuePresentKHR) X(vkQueueWaitIdle)
// clang-format on

typedef struct {
    PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;
#define X(n) PFN_##n n;
    RSV_INSTANCE_FNS(X)
    RSV_DEVICE_FNS(X)
#undef X
#define X(n, s) PFN_##n n;
    RSV_DEVICE_FNS_EXT(X)
    RSV_DEVICE_FNS_EDS(X)
#undef X
#define X(n) PFN_##n n;
    RSV_INSTANCE_FNS_WINDOW(X)
    RSV_DEVICE_FNS_WINDOW(X)
#undef X
    // (each only where the card or the system has it)
    PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR vkGetPhysicalDeviceSurfaceCapabilities2KHR;
    PFN_vkWaitForPresentKHR vkWaitForPresentKHR;
    PFN_vkWaitForPresent2KHR vkWaitForPresent2KHR;
    PFN_vkSetHdrMetadataEXT vkSetHdrMetadataEXT;
} rsv_fns;
extern rsv_fns vk;

typedef struct {
    VkInstance instance;
    VkPhysicalDevice phys;
    VkDevice dev;
    VkQueue queue;
    uint32_t family;
    pthread_mutex_t queue_mu;  // vkQueueSubmit2, from any context's thread
    uint32_t api;              // the version instance and device are used at
    VkPhysicalDeviceProperties props;
    VkPhysicalDeviceMemoryProperties mem;
    VkFormat depth_stencil;  // D32_SFLOAT_S8_UINT, or D24_UNORM_S8_UINT (the Pi)
    bool eds;                // extended dynamic state 1: culling, depth and stencil state set per draw
    bool bc;                 // BC1, BC2 and BC3 can be sampled and filtered
    bool aniso;
    bool lines;              // triangles can be drawn as their edges (glPolygonMode)
    bool lazy;               // it has memory that is only there once something is stored in it (phones)
    bool none;               // a pass can leave a target alone: neither loaded nor stored (load_store_op_none)
    char name[640];  // "Vulkan 1.4 on AMD Radeon Graphics (RADV RENOIR), Mesa 26.3.1"
} rsv_device;
extern rsv_device rsv;

const char *rsm_stopped(void);  // why the last run with it couldn't go on (vk_stop.c); NULL: it could

// Opens the system's Vulkan and picks the card. false: WHY says what is missing.
bool rsv_host_open(char *why, size_t n);
void rsv_host_close(void);
bool rsv_format_can(VkFormat f, VkFormatFeatureFlags want);  // of an image in the driver's own layout

typedef struct {
    VkExtensionProperties *e;
    uint32_t n;
} rsv_exts;
bool rsv_has(const rsv_exts *l, const char *name);
// What a window needs as Vulkan is opened for it (vk_present.c). Without one each does nothing and is content.
bool rsv_window_instance(rsv_exts *have, const char **ext, uint32_t *n, char *why, size_t size);  // its extensions, added
bool rsv_window_surface(char *why, size_t size);                                                  // the instance is there
const char *rsv_window_card(rsv_exts *have);  // an extension the card lacks for it, or NULL
bool rsv_window_family(VkPhysicalDevice d, uint32_t family);
void *rsv_window_device(VkPhysicalDevice d, rsv_exts *have, bool less, const char **ext, uint32_t *n, void *next);
const char *rsv_window_functions(void);       // the device is there; a function it lacks, or NULL
void rsv_window_drop(void);                   // before the instance goes
#ifdef __cplusplus
}
#endif
