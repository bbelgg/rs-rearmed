// Vulkan core: memory for buffers and images, by the Vulkan Memory Allocator (vk_mem.cpp).
#pragma once
#include "vk_host.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    RSV_GPU,    // the GPU's own; *map set where the CPU can write it as well (graphics in the processor)
    RSV_WRITE,  // the CPU writes it in order and never reads it, the GPU reads it: in the GPU's memory where it can be
    RSV_READ,   // the GPU writes it, the CPU reads it
};
bool rsv_mem_open(void);
void rsv_mem_close(void);
VkBuffer rsv_buffer_new(size_t size, VkBufferUsageFlags usage, int where, void **mem, void **map);
void rsv_buffer_free(VkBuffer b, void *mem);
void rsv_buffer_written(void *mem, size_t off, size_t size);  // by the CPU, for the GPU
void rsv_buffer_read(void *mem, size_t off, size_t size);     // by the GPU, for the CPU
bool rsv_image_new(const VkImageCreateInfo *ci, VkImage *img, void **mem);
void rsv_image_free(VkImage img, void *mem);

// What it all comes to, for the log (RS_METAL_CACHE_STATS=1): bytes now and at most
enum {
    RSV_M_IMAGES,   // textures, and what passes draw into
    RSV_M_BUFFERS,  // written once
    RSV_M_FRAMES,   // the frames' own memory, and what is read back
    RSV_M_COPIES,   // the processor's copies of buffers: ordinary memory
    RSV_M_DRIVER,   // what the driver was asked for, for the first three
    RSV_M_KINDS
};
void rsv_mem_count(int kind, ptrdiff_t bytes);  // any thread
void rsv_mem_use(size_t now[RSV_M_KINDS], size_t most[RSV_M_KINDS]);

#ifdef __cplusplus
}
#endif
