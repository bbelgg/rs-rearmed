// Vulkan core: the window: its surface and swapchain, the last pass into it, the present, and the wait for the screen.
//
// A frame's end (rsm_present, on the game's thread):
//   1. the frame's list is handed over: the graphics card is at work before anything waits for the desktop;
//   2. what is left is a job for the lists' thread, which comes after that list (show_job): the window's next image is
//      fetched, one last pass draws the picture into it (turned upright, fitted, sharpened, graded), and it goes to the
//      desktop with a number of its own.
// Everything of the swapchain belongs to that thread. The program's window is asked on the game's thread alone, as SDL
// wants to be: its size with every frame, and a new surface when the old one is lost.
//
// The wait for the screen (rsmtl_gfx_wait) is a job as well, and the game's thread waits for its answer. With vertical
// sync, and where the driver tells when a frame is on the screen (VK_KHR_present_wait or its second version), two frames
// at most are on their way there: one that waits for the screen, and the one just made; three or four, where the program's
// last wait asked for no more than that (BEHIND 2, 3). When the one before those has not
// come, the desktop takes none: that wait has a limit, and after it frames are dropped until it has been shown
// (rs_gfx_screen::stalled). On Wayland without its fifo protocol a present itself waits for the one before it, and behind
// a window no one sees for good. The program says so of its desktop (rs_gfx_window::holds): the last frame then has to
// be on the screen before the next goes to the desktop. Where the driver doesn't tell of that, no present waits: the
// newest frame is shown, and the program keeps the rate. Where the program doesn't say it, a present made while the
// last frame is still on its way shows it (present_holds, for the first of them). With low latency there is no such
// present: there a frame whose wait ran out has to come first (stalled_on).
//
//   RS_VK_FRAME_LOG=1  a line a second: how many frames, how long from a frame's beginning to its being on the screen
#include "vk_present.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "rsp_hdr.h"

enum { TURNS = 3, IMAGES = 16, LOOKS = 30 };
#define MS 1000000ull

static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

typedef struct {  // what a frame's last pass and present need, used again once the card is done with it
    VkCommandPool pool;
    VkCommandBuffer cb;
    VkSemaphore got;  // the window's image is ours to draw into
    VkDescriptorSet set;
    uint64_t done;  // of the window's timeline
} turn_t;

typedef struct {
    VkImage img;
    VkImageView view;
    VkSemaphore drawn;  // the last pass is done: an image's own, as it is free again when that image comes back
} image_t;

typedef struct rsm_window {
    rs_gfx_window prog;
    int refs;
    struct rsm_window *next;
    // The program's word, from any thread
    _Atomic int vsync, hidden;
    _Atomic uint64_t held;  // since when the lists' thread is in a call that waits for the desktop; 0: it isn't
    // The surface: the game's thread's, but for LOST, which the lists' thread says
    VkSurfaceKHR surface;
    _Atomic bool lost;
    uint64_t retry;  // a new surface isn't asked for before
    // The lists' thread's, under OWN: two contexts with one window have two of those threads
    pthread_mutex_t own;
    VkSwapchainKHR chain;
    VkFormat fmt;
    VkColorSpaceKHR space;
    VkPresentModeKHR mode;
    // HDR: how the window comes to it, and the format for it
    struct rsm_hdr_way {
        int way;  // RS_GFX_HDR_*
        VkFormat fmt;
        VkColorSpaceKHR space;
    } hdr;
    bool bright;       // RS_GFX_HDR_DRIVER: the frame goes into an HDR10 chain, else into the ordinary one
    float told_peak;   // what this chain's metadata say; 0: nothing yet
    VkExtent2D extent;
    image_t img[IMAGES];
    uint32_t n_img;
    int asked_w, asked_h, asked_vsync;  // what the chain was made for
    uint64_t room;                      // frames that may be on their way as another goes to the desktop: 1 to 3
    bool stale, failed;                 // to be made again; it couldn't be, and the log says so
    uint64_t made, remake;              // when it was made; not again before
    bool told1, told2;                  // the driver tells when a frame is on the screen: which of its ways
    turn_t turn[TURNS];
    uint64_t submits;
    VkSemaphore timeline;
    int early;  // an image fetched ahead of its frame (without the driver's word), or -1
    turn_t *early_turn;
    VkDescriptorSetLayout set_layout;
    VkPipelineLayout layout;
    VkDescriptorPool pool;
    struct {
        VkFormat fmt;
        unsigned what;
        VkPipeline pipe;
    } pipes[24];
    int n_pipes;
    uint64_t sent, chain_first;  // frames handed to the desktop; the first of this chain's
    uint64_t seen, seen_at;      // the last known to be shown, and when
    uint64_t not_yet, not_yet_at;  // the last one looked for that wasn't there, and when
    bool stalled;                // the desktop takes no frames
    uint64_t stalled_at, stalled_on;  // since when, and the frame that didn't come (0: no image was free)
    bool holds;                  // a present waits for the one before it: the program's word, or seen
    int looked;                  // the presents looked at for that
    uint64_t in_them, frames_of_them, presented;  // the time in those calls, their frames', and the end of the last call
    // Between the two: the answers to rsmtl_gfx_wait
    pthread_mutex_t mu;
    pthread_cond_t answer;
    uint64_t asked, answered;
    rs_gfx_screen screen;
    // RS_VK_FRAME_LOG
    struct {
        uint64_t begun[8], since, sum, most;
        int frames, known, late;
    } log;
} rsm_window;

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static rsm_window *g_windows;

// --- What the host asks as it opens Vulkan for a window (vk_host.c) -----------------------------------------------
static struct {
    const rs_gfx_window *win;  // while one is being opened
    VkSurfaceKHR surface;
    bool caps2, id, wait, id2, wait2, spaces, metadata;
} host;

bool rsv_window_instance(rsv_exts *have, const char **ext, uint32_t *n, char *why, size_t size) {
    if (!host.win)
        return true;
    unsigned k = 0;
    const char *const *want = host.win->extensions(host.win->user, &k);
    if (!want || !k) {
        snprintf(why, size, "the window system says nothing of Vulkan");
        return false;
    }
    for (unsigned i = 0; i < k; i++) {
        if (!rsv_has(have, want[i])) {
            snprintf(why, size, "this system's Vulkan has no %s", want[i]);
            return false;
        }
        ext[(*n)++] = want[i];
    }
    if ((host.caps2 = rsv_has(have, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME)))
        ext[(*n)++] = VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME;
    if ((host.spaces = host.win->hdr && rsv_has(have, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME)))
        ext[(*n)++] = VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME;
    return true;
}

bool rsv_window_surface(char *why, size_t size) {
    if (!host.win)
        return true;
#define X(f) \
    if (!(vk.f = (PFN_##f)vk.vkGetInstanceProcAddr(rsv.instance, #f))) { \
        snprintf(why, size, "this system's Vulkan has no %s", #f); \
        return false; \
    }
    RSV_INSTANCE_FNS_WINDOW(X)
#undef X
    if (host.caps2)
        vk.vkGetPhysicalDeviceSurfaceCapabilities2KHR =
            (PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR)vk.vkGetInstanceProcAddr(
                rsv.instance, "vkGetPhysicalDeviceSurfaceCapabilities2KHR");
    uint64_t s = 0;
    if (!host.win->surface(host.win->user, rsv.instance, &s) || !s) {
        snprintf(why, size, "the window has no surface for it");
        return false;
    }
    host.surface = (VkSurfaceKHR)s;
    return true;
}

bool rsv_window_family(VkPhysicalDevice d, uint32_t family) {
    VkBool32 can = VK_FALSE;
    return !host.win || (!vk.vkGetPhysicalDeviceSurfaceSupportKHR(d, family, host.surface, &can) && can);
}

const char *rsv_window_card(rsv_exts *have) {
    return host.win && !rsv_has(have, VK_KHR_SWAPCHAIN_EXTENSION_NAME) ? VK_KHR_SWAPCHAIN_EXTENSION_NAME : NULL;
}

void *rsv_window_device(VkPhysicalDevice d, rsv_exts *have, bool less, const char **ext, uint32_t *n, void *next) {
    static VkPhysicalDevicePresentIdFeaturesKHR id;
    static VkPhysicalDevicePresentWaitFeaturesKHR wait;
    static VkPhysicalDevicePresentId2FeaturesKHR id2;
    static VkPhysicalDevicePresentWait2FeaturesKHR wait2;
    host.id = host.wait = host.id2 = host.wait2 = host.metadata = false;
    if (!host.win)
        return next;
    ext[(*n)++] = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    if (less)
        return next;
    if ((host.metadata = host.spaces && rsv_has(have, VK_EXT_HDR_METADATA_EXTENSION_NAME)))
        ext[(*n)++] = VK_EXT_HDR_METADATA_EXTENSION_NAME;
    // (each asked about only where the card has its extension)
    id = (VkPhysicalDevicePresentIdFeaturesKHR){VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR, NULL, 0};
    wait =
        (VkPhysicalDevicePresentWaitFeaturesKHR){VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR, &id, 0};
    id2 = (VkPhysicalDevicePresentId2FeaturesKHR){VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_2_FEATURES_KHR, NULL, 0};
    wait2 = (VkPhysicalDevicePresentWait2FeaturesKHR){VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_2_FEATURES_KHR,
                                                      &id2, 0};
    VkPhysicalDeviceFeatures2 f = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, NULL, {0}};
    if (rsv_has(have, VK_KHR_PRESENT_ID_EXTENSION_NAME) && rsv_has(have, VK_KHR_PRESENT_WAIT_EXTENSION_NAME)) {
        f.pNext = &wait;
        vk.vkGetPhysicalDeviceFeatures2(d, &f);
        host.id = host.wait = id.presentId && wait.presentWait;
    }
    if (host.caps2 && rsv_has(have, VK_KHR_PRESENT_ID_2_EXTENSION_NAME) &&
        rsv_has(have, VK_KHR_PRESENT_WAIT_2_EXTENSION_NAME)) {
        f.pNext = &wait2;
        vk.vkGetPhysicalDeviceFeatures2(d, &f);
        host.id2 = host.wait2 = id2.presentId2 && wait2.presentWait2;
    }
    if (host.wait) {
        ext[(*n)++] = VK_KHR_PRESENT_ID_EXTENSION_NAME;
        ext[(*n)++] = VK_KHR_PRESENT_WAIT_EXTENSION_NAME;
        id.pNext = next;
        next = &wait;
    }
    if (host.wait2) {
        ext[(*n)++] = VK_KHR_PRESENT_ID_2_EXTENSION_NAME;
        ext[(*n)++] = VK_KHR_PRESENT_WAIT_2_EXTENSION_NAME;
        id2.pNext = next;
        next = &wait2;
    }
    return next;
}

const char *rsv_window_functions(void) {
    if (!host.win)
        return NULL;
#define X(f) \
    if (!(vk.f = (PFN_##f)vk.vkGetDeviceProcAddr(rsv.dev, #f))) \
        return #f;
    RSV_DEVICE_FNS_WINDOW(X)
#undef X
    if (host.wait &&
        !(vk.vkWaitForPresentKHR = (PFN_vkWaitForPresentKHR)vk.vkGetDeviceProcAddr(rsv.dev, "vkWaitForPresentKHR")))
        host.wait = false;
    if (host.wait2 &&
        !(vk.vkWaitForPresent2KHR = (PFN_vkWaitForPresent2KHR)vk.vkGetDeviceProcAddr(rsv.dev, "vkWaitForPresent2KHR")))
        host.wait2 = false;
    if (host.metadata &&
        !(vk.vkSetHdrMetadataEXT = (PFN_vkSetHdrMetadataEXT)vk.vkGetDeviceProcAddr(rsv.dev, "vkSetHdrMetadataEXT")))
        host.metadata = false;
    return NULL;
}

void rsv_window_drop(void) {  // the instance is about to go
    if (host.surface)
        vk.vkDestroySurfaceKHR(rsv.instance, host.surface, NULL);
    host.surface = VK_NULL_HANDLE;
}

// --- The swapchain (the lists' thread) ----------------------------------------------------------------------------
static void queue_idle(void) {
    pthread_mutex_lock(&rsv.queue_mu);
    vk.vkQueueWaitIdle(rsv.queue);
    pthread_mutex_unlock(&rsv.queue_mu);
}

static VkSemaphore new_semaphore(void) {
    VkSemaphoreCreateInfo ci = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkSemaphore s = VK_NULL_HANDLE;
    return vk.vkCreateSemaphore(rsv.dev, &ci, NULL, &s) ? VK_NULL_HANDLE : s;
}

static void images_free(const image_t *img, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) {
        vk.vkDestroyImageView(rsv.dev, img[i].view, NULL);
        vk.vkDestroySemaphore(rsv.dev, img[i].drawn, NULL);
    }
}

static void chain_free(rsm_window *w) {
    if (!w->chain)
        return;
    queue_idle();
    if (w->early >= 0) {  // (its semaphore is signalled for an image that is never drawn into)
        vk.vkDestroySemaphore(rsv.dev, w->early_turn->got, NULL);
        w->early_turn->got = new_semaphore();
        w->early = -1;
    }
    images_free(w->img, w->n_img);
    vk.vkDestroySwapchainKHR(rsv.dev, w->chain, NULL);
    w->chain = VK_NULL_HANDLE;
    w->n_img = 0;
}

// The surface's formats: 8 bits a colour, shown as they are, as OpenGL's window has them. (An HDR window's: hdr_way.)
static bool pick_format(VkSurfaceKHR s, VkFormat *fmt, VkColorSpaceKHR *space) {
    static const VkFormat want[] = {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_A8B8G8R8_UNORM_PACK32,
                                    VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_A2R10G10B10_UNORM_PACK32};
    VkSurfaceFormatKHR f[128];
    uint32_t n = 128;
    if (vk.vkGetPhysicalDeviceSurfaceFormatsKHR(rsv.phys, s, &n, f) < 0)
        return false;
    for (size_t k = 0; k < sizeof want / sizeof *want; k++)
        for (uint32_t i = 0; i < n; i++)
            if (f[i].format == want[k] && f[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                *fmt = f[i].format;
                *space = f[i].colorSpace;
                return true;
            }
    return false;
}

// The way to an HDR window (rs_gfx.h). The driver's own first: where it offers an HDR10 swapchain, it talks to the desktop
// of the window's colours itself, and a window can have one that does. Else the program does, in a swapchain whose colours
// the driver leaves alone: VK_COLOR_SPACE_PASS_THROUGH_EXT says that of one, and a driver that offers the ordinary colours
// and nothing else has nothing to tell the desktop either.
static struct rsm_hdr_way hdr_way(VkSurfaceKHR s, const rs_gfx_window *win) {
    struct rsm_hdr_way no = {RS_GFX_HDR_NO, VK_FORMAT_UNDEFINED, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}, w = no;
    static const VkFormat ten[] = {VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_A2R10G10B10_UNORM_PACK32},
                          eight[] = {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM};
    VkSurfaceFormatKHR f[256];
    uint32_t n = 256;
    if (vk.vkGetPhysicalDeviceSurfaceFormatsKHR(rsv.phys, s, &n, f) < 0)
        return no;
    bool others = false, pass = false;
    for (uint32_t i = 0; i < n; i++) {
        others |= f[i].colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        pass |= f[i].colorSpace == VK_COLOR_SPACE_PASS_THROUGH_EXT;
    }
#define FIND(formats, sp)                                                              \
    for (int k = 0; k < 2; k++)                                                        \
        for (uint32_t i = 0; i < n; i++)                                               \
            if (f[i].format == (formats)[k] && f[i].colorSpace == (sp))                \
                return w.fmt = f[i].format, w.space = f[i].colorSpace, w
    const bool vivid = win->hdr == RS_GFX_HDR_VIVID;
    if (!vivid && win->hdr_bits != 8 && !win->hdr_alone) {
        w.way = RS_GFX_HDR_DRIVER;
        FIND(ten, VK_COLOR_SPACE_HDR10_ST2084_EXT);
    }
    if (others && !pass && !win->hdr_alone)
        return no;
    w.way = RS_GFX_HDR_PROGRAM;
    const VkColorSpaceKHR space = pass ? VK_COLOR_SPACE_PASS_THROUGH_EXT : VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    if (!vivid && win->hdr_bits != 8)
        FIND(ten, space);
    if (vivid || win->hdr_bits != 10)
        FIND(eight, space);
#undef FIND
    return no;
}

static float least_step(VkFormat fmt) {  // between two of its values
    return fmt == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || fmt == VK_FORMAT_A2R10G10B10_UNORM_PACK32 ? 1.0f / 1023 : 1.0f / 255;
}

static VkPresentModeKHR pick_mode(VkSurfaceKHR s, bool vsync) {
    VkPresentModeKHR m[16];
    uint32_t n = 16;
    if (vsync || vk.vkGetPhysicalDeviceSurfacePresentModesKHR(rsv.phys, s, &n, m) < 0)
        return VK_PRESENT_MODE_FIFO_KHR;  // (every surface has it)
    VkPresentModeKHR best = VK_PRESENT_MODE_FIFO_KHR;
    for (uint32_t i = 0; i < n; i++)
        if (m[i] == VK_PRESENT_MODE_MAILBOX_KHR ||
            (m[i] == VK_PRESENT_MODE_IMMEDIATE_KHR && best == VK_PRESENT_MODE_FIFO_KHR))
            best = m[i];
    return best;
}

// Whether this surface tells when a frame is on the screen, by the second version, which each surface answers for
static bool surface_tells(VkSurfaceKHR s) {
    if (!host.wait2)
        return false;
    VkSurfaceCapabilitiesPresentWait2KHR wait = {VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_PRESENT_WAIT_2_KHR, NULL, 0};
    VkSurfaceCapabilitiesPresentId2KHR id = {VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_PRESENT_ID_2_KHR, &wait, 0};
    VkSurfaceCapabilities2KHR c = {VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR, &id, {0}};
    VkPhysicalDeviceSurfaceInfo2KHR i = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR, NULL, s};
    return !vk.vkGetPhysicalDeviceSurfaceCapabilities2KHR(rsv.phys, &i, &c) && id.presentId2Supported &&
           wait.presentWait2Supported;
}

static const char *result_name(VkResult r) {
    static char other[32];
    switch (r) {
    case VK_ERROR_SURFACE_LOST_KHR: return "the surface is lost";
    case VK_ERROR_OUT_OF_DATE_KHR: return "it is out of date";
    case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "another renderer has the window";
    case VK_ERROR_OUT_OF_HOST_MEMORY:
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "out of memory";
    case VK_ERROR_INITIALIZATION_FAILED: return "the window system refuses it";
    default: snprintf(other, sizeof other, "the driver says %d", r); return other;
    }
}

static void say_holds(void) {
    rsm_log("the desktop holds a frame until the last is on the screen: each waits for that before it is handed over");
}

// The swapchain for a window of WW x WH. false: none now, and WHY says it (NULL: the window has no size).
static bool chain_make(rsm_window *w, int ww, int wh, bool vsync, const char **why) {
    VkSurfaceCapabilitiesKHR c;
    *why = NULL;
    w->stale = false;
    w->asked_w = ww, w->asked_h = wh, w->asked_vsync = vsync;
    w->made = now_ns();
    VkResult r = vk.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(rsv.phys, w->surface, &c);
    if (r) {
        w->lost |= r == VK_ERROR_SURFACE_LOST_KHR;
        *why = result_name(r);
        return false;
    }
    // (Wayland leaves the size to us; X11 has the window's, which can be a moment ahead of what the program was told)
    VkExtent2D e = c.currentExtent;
    if (e.width == UINT32_MAX)
        e = (VkExtent2D){(uint32_t)ww, (uint32_t)wh};
    e.width = e.width > c.maxImageExtent.width ? c.maxImageExtent.width : e.width;
    e.height = e.height > c.maxImageExtent.height ? c.maxImageExtent.height : e.height;
    if (!e.width || !e.height) {
        w->stale = true;
        return false;
    }
    VkFormat fmt;
    VkColorSpaceKHR space;
    if (w->hdr.way == RS_GFX_HDR_PROGRAM || (w->hdr.way == RS_GFX_HDR_DRIVER && w->bright)) {
        fmt = w->hdr.fmt;
        space = w->hdr.space;
    } else if (!pick_format(w->surface, &fmt, &space)) {
        *why = "the window takes no picture of 8 bits a colour";
        return false;
    }
    if (!(c.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) {
        *why = "the window's pictures can't be drawn into";
        return false;
    }
    // One on the screen, one on its way there, one being drawn; and where the driver tells when a frame is on the screen,
    // one for each more under way up to a fifth, and one the desktop may still hold. (Where it doesn't, the wait is for a free
    // image, and one more would be one more frame.)
    bool tells2 = surface_tells(w->surface);
    // (a present that waits for the last frame, and no word of when that is there: it could wait for good)
    bool newest = vsync && w->prog.holds && !tells2 && !host.wait;
    uint32_t want = tells2 || host.wait ? 7 : 3, n = c.minImageCount > want ? c.minImageCount : want;
    n = c.maxImageCount && n > c.maxImageCount ? c.maxImageCount : n;
    static const VkCompositeAlphaFlagBitsKHR alphas[] = {
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR};
    int a = 0;
    while (a < 3 && !(c.supportedCompositeAlpha & alphas[a]))
        a++;
    VkSwapchainCreateInfoKHR ci = {
        VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .flags = tells2 ? VK_SWAPCHAIN_CREATE_PRESENT_ID_2_BIT_KHR | VK_SWAPCHAIN_CREATE_PRESENT_WAIT_2_BIT_KHR : 0,
        .surface = w->surface,
        .minImageCount = n,
        .imageFormat = fmt,
        .imageColorSpace = space,
        .imageExtent = e,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = c.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                            ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                            : c.currentTransform,
        .compositeAlpha = alphas[a],
        .presentMode = pick_mode(w->surface, vsync && !newest),
        .clipped = VK_TRUE,
        .oldSwapchain = w->chain};
    VkSwapchainKHR chain = VK_NULL_HANDLE;
    r = vk.vkCreateSwapchainKHR(rsv.dev, &ci, NULL, &chain);
    chain_free(w);  // (the old one is retired by the call, whether that worked or not)
    if (r) {
        w->lost |= r == VK_ERROR_SURFACE_LOST_KHR;
        *why = result_name(r);
        return false;
    }
    w->chain = chain;
    VkImage img[IMAGES];
    n = IMAGES;
    if ((r = vk.vkGetSwapchainImagesKHR(rsv.dev, chain, &n, img)) < 0) {
        *why = result_name(r);
        chain_free(w);
        return false;
    }
    for (uint32_t i = 0; i < n; i++) {
        VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img[i],
                                    .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = fmt,
                                    .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        w->img[i] = (image_t){.img = img[i], .drawn = new_semaphore()};
        w->n_img = i + 1;
        if (vk.vkCreateImageView(rsv.dev, &vi, NULL, &w->img[i].view) || !w->img[i].drawn) {
            *why = "out of memory";
            chain_free(w);
            return false;
        }
    }
    bool first = !w->sent && !w->failed, other = w->mode != ci.presentMode || w->space != space;
    w->told_peak = 0;
    w->fmt = fmt, w->space = space, w->mode = ci.presentMode, w->extent = e;
    w->told2 = tells2;
    w->told1 = !tells2 && host.wait;
    w->chain_first = w->sent + 1;
    w->seen = w->sent;  // (an older chain's frames are out of our hands)
    w->seen_at = 0;
    w->stalled = false;
    if (first || other || w->failed)
        rsm_log("the window: %ux%u, %u images, %s%s%s", e.width, e.height, n,
                space == VK_COLOR_SPACE_HDR10_ST2084_EXT ? "HDR10, " : "",
                w->mode == VK_PRESENT_MODE_FIFO_KHR      ? "vertical sync"
                : w->mode == VK_PRESENT_MODE_MAILBOX_KHR ? "no vertical sync, the newest frame shown"
                                                         : "no vertical sync",
                w->told1 || w->told2 ? ", and the driver tells when a frame is on the screen"
                : newest             ? " (with it this desktop could hold the game)"
                                     : "");
    if (w->holds && !w->looked && w->mode == VK_PRESENT_MODE_FIFO_KHR && (w->told1 || w->told2)) {
        w->looked = LOOKS;  // (there is nothing to look for, and it is said once)
        say_holds();
    }
    w->failed = false;
    return true;
}

// The chain can't be used any more, or can't be made: again later, and the log says it once
static void chain_trouble(rsm_window *w, const char *why) {
    if (!why)
        return;
    if (!w->failed && !w->lost)
        rsm_log("no frames in the window for now: %s", why);
    w->failed = true;
    w->remake = now_ns() + 500 * MS;
}

// (as for a list: the game's pictures are gone with the card)
static __attribute__((noreturn)) void card_gone(VkResult r) {
    rsm_stop(r == VK_ERROR_DEVICE_LOST ? "the graphics card was lost"
             : r == VK_TIMEOUT         ? "the graphics card has stopped answering"
                                       : "the graphics card has stopped answering (%d)",
             r);
}

static void result(rsm_window *w, VkResult r) {  // of a call about the chain
    if (r == VK_SUBOPTIMAL_KHR)  // (it works all the same: once a second at most, as a new one may be no better)
        w->stale |= now_ns() - w->made > 1000 * MS;
    else if (r == VK_ERROR_OUT_OF_DATE_KHR)
        w->stale = true;
    else if (r == VK_ERROR_SURFACE_LOST_KHR)
        w->lost = true;
    else if (r == VK_ERROR_DEVICE_LOST)
        card_gone(r);
    else if (r < 0) {
        chain_trouble(w, result_name(r));
        w->stale = true;
    }
}

// --- When a frame is on the screen ------------------------------------------------------------------
static void frame_shown(rsm_window *w, uint64_t id, uint64_t at) {
    if (id <= w->seen)
        return;
    w->seen = id;
    w->seen_at = at;
    uint64_t begun = w->log.begun[id % 8];
    if (begun && at) {
        uint64_t d = at - begun;
        w->log.known++;
        w->log.sum += d;
        w->log.most = d > w->log.most ? d : w->log.most;
    } else if (begun) {
        w->log.late++;
    }
}

// Waits until frame ID is on the screen, at most LIMIT ns: false when it isn't then
static bool wait_shown(rsm_window *w, uint64_t id, uint64_t limit) {
    if (id <= w->seen || !w->chain || id < w->chain_first)
        return true;
    bool waited = false;
    VkResult r;
    for (;; waited = true) {  // (not at all first: a frame that is there already came at a time no one knows)
        uint64_t t = waited ? limit : 0;
        if (w->told2) {
            VkPresentWait2InfoKHR i = {VK_STRUCTURE_TYPE_PRESENT_WAIT_2_INFO_KHR, NULL, id, t};
            r = vk.vkWaitForPresent2KHR(rsv.dev, w->chain, &i);
        } else {
            r = vk.vkWaitForPresentKHR(rsv.dev, w->chain, id, t);
        }
        if (r == VK_ERROR_DEVICE_LOST)  // (Mesa before 26.2.6, in an X11 window: the time is up. A card that is lost
            r = VK_TIMEOUT;             // is told by the next list, or by the wait for it.)
        if (r != VK_TIMEOUT || waited || !limit)
            break;
    }
    uint64_t t = now_ns();
    if (r == VK_TIMEOUT) {
        w->not_yet = id, w->not_yet_at = t;
        return false;
    }
    result(w, r);
    if (r >= 0)  // (or a look a moment ago didn't find it)
        frame_shown(w, id, waited || (w->not_yet == id && t - w->not_yet_at < MS / 2) ? t : 0);
    return true;
}

// --- The last pass (the lists' thread) --------------------------------------------------------------
static VkPipeline last_pipeline(rsm_window *w, unsigned what) {
    for (int i = 0; i < w->n_pipes; i++)
        if (w->pipes[i].fmt == w->fmt && w->pipes[i].what == what)
            return w->pipes[i].pipe;
    if (w->n_pipes == sizeof w->pipes / sizeof *w->pipes) {  // (a window of many kinds: from the start again)
        queue_idle();
        while (w->n_pipes)
            vk.vkDestroyPipeline(rsv.dev, w->pipes[--w->n_pipes].pipe, NULL);
    }
    VkShaderModule mod[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    char *fs = rsm_show_glsl(what, false), *err = NULL;
    const char *text[2] = {rsm_show_vs, fs};
    bool ok = fs != NULL;
    for (int i = 0; i < 2 && ok; i++) {
        rsv_spirv *s = calloc(1, sizeof *s);
        ok = s && rsv_compile(text[i], i == 1, s, &err);
        VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = ok ? s->bytes : 0,
                                       .pCode = ok ? s->code : NULL};
        ok = ok && !vk.vkCreateShaderModule(rsv.dev, &mi, NULL, &mod[i]);
        rsv_spirv_free(s);
    }
    if (!ok)
        rsm_log("the last pass's shader %u: %s", what, err ? err : "?");
    free(err);
    free(fs);
    VkPipelineShaderStageCreateInfo st[2];
    for (int i = 0; i < 2; i++)
        st[i] = (VkPipelineShaderStageCreateInfo){
            VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT, .module = mod[i], .pName = "main"};
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                 .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1,
                                            .scissorCount = 1};
    VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                                                 .lineWidth = 1};
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                               .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    VkPipelineColorBlendAttachmentState ba = {.colorWriteMask = 15};
    VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                              .attachmentCount = 1, .pAttachments = &ba};
    static const VkDynamicState dy[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dn = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2,
                                           .pDynamicStates = dy};
    VkPipelineRenderingCreateInfo ri = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, .colorAttachmentCount = 1,
                                        .pColorAttachmentFormats = &w->fmt};
    VkGraphicsPipelineCreateInfo gi = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
                                       &ri,
                                       .stageCount = 2,
                                       .pStages = st,
                                       .pVertexInputState = &vi,
                                       .pInputAssemblyState = &ia,
                                       .pViewportState = &vp,
                                       .pRasterizationState = &rs,
                                       .pMultisampleState = &ms,
                                       .pColorBlendState = &cb,
                                       .pDynamicState = &dn,
                                       .layout = w->layout};
    VkPipeline p = VK_NULL_HANDLE;
    if (ok && vk.vkCreateGraphicsPipelines(rsv.dev, VK_NULL_HANDLE, 1, &gi, NULL, &p)) {
        rsm_log("the last pass's pipeline %u couldn't be made", what);
        p = VK_NULL_HANDLE;
    }
    for (int i = 0; i < 2; i++)
        if (mod[i])
            vk.vkDestroyShaderModule(rsv.dev, mod[i], NULL);
    // (one that failed is kept as that, and not tried with every frame)
    w->pipes[w->n_pipes].fmt = w->fmt;
    w->pipes[w->n_pipes].what = what;
    w->pipes[w->n_pipes++].pipe = p;
    return p;
}

typedef struct {
    rsm_window *w;
    int ww, wh;  // the window
    bool vsync, hidden;
    bool top;  // the picture's rows run from the top
    RSMImage *pic, *cube;
    VkImageView view, cube_view;
    VkSampler nearest, linear;
    unsigned what;  // RSM_SHOW_SHARPEN, RSM_SHOW_GRADE
    float k;
    rs_gfx_hdr hdr;  // where it goes on an HDR screen
    uint64_t begun;  // when the frame was begun, for the log
} frame_t;

static void barrier(VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to) {
    // (both ways at the stage that draws, where the wait for the image is as well)
    bool in = to == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkImageMemoryBarrier2 b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                               .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                               .srcAccessMask = in ? 0 : VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                               .dstStageMask =
                                   in ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT : VK_PIPELINE_STAGE_2_NONE,
                               .dstAccessMask = in ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT : 0,
                               .oldLayout = from,
                               .newLayout = to,
                               .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                               .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                               .image = img,
                               .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkDependencyInfo d = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &b};
    vk.vkCmdPipelineBarrier2(cb, &d);
}

// Until the card is done with the window's frame VALUE, at most LIMIT ns: false when it isn't then
static bool card_done(rsm_window *w, uint64_t value, uint64_t limit) {
    VkSemaphoreWaitInfo i = {VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, .semaphoreCount = 1, .pSemaphores = &w->timeline,
                             .pValues = &value};
    VkResult r = value ? vk.vkWaitSemaphores(rsv.dev, &i, limit) : VK_SUCCESS;
    if (r == VK_TIMEOUT && limit < 10000 * MS)
        return false;
    if (r)
        card_gone(r);
    return true;
}
static void card_wait(rsm_window *w, uint64_t value) { card_done(w, value, 10000 * MS); }

static turn_t *next_turn(rsm_window *w) {
    turn_t *t = &w->turn[w->submits % TURNS];
    card_wait(w, t->done);
    t->done = 0;
    vk.vkResetCommandPool(rsv.dev, t->pool, 0);
    return t;
}

// The desktop takes no frames, from now on or still: frame ON didn't come on the screen (0: no image is free)
static void stall(rsm_window *w, uint64_t on) {
    if (!w->stalled)
        w->stalled_at = now_ns();
    w->stalled = true;
    w->stalled_on = on;
}

// The window's next image: its index, or -1 with no frame shown this time
static int fetch(rsm_window *w, turn_t *t, uint64_t limit) {
    uint32_t i = 0;
    atomic_store(&w->held, now_ns());
    VkResult r = vk.vkAcquireNextImageKHR(rsv.dev, w->chain, limit, t->got, VK_NULL_HANDLE, &i);
    atomic_store(&w->held, 0);
    if (r == VK_TIMEOUT || r == VK_NOT_READY) {
        stall(w, 0);
        return -1;
    }
    result(w, r);
    return r < 0 ? -1 : (int)i;
}

static void draw_last(rsm_window *w, const frame_t *f, turn_t *t, const image_t *img, VkPipeline pipe, unsigned what,
                      const rsm_show_args *a) {
    bool grade = what & RSM_SHOW_GRADE;
    // (with no grade the cube's place in the set has the picture: an earlier frame's cube may be gone)
    VkDescriptorImageInfo info[2] = {
        {(what & RSM_FIT) == RSM_FIT_SAME ? f->nearest : f->linear, f->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {f->linear, grade ? f->cube_view : f->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    VkWriteDescriptorSet ws[2];
    for (uint32_t i = 0; i < 2; i++)
        ws[i] = (VkWriteDescriptorSet){VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                       .dstSet = t->set,
                                       .dstBinding = i,
                                       .descriptorCount = 1,
                                       .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                       .pImageInfo = &info[i]};
    vk.vkUpdateDescriptorSets(rsv.dev, 2, ws, 0, NULL);
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                   .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    vk.vkBeginCommandBuffer(t->cb, &bi);
    rsm_image_to(t->cb, f->pic, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    if (grade)
        rsm_image_to(t->cb, f->cube, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                     VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    barrier(t->cb, img->img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    // (every pixel is drawn: nothing to load)
    VkRenderingAttachmentInfo ca = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = img->view,
                                    .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                    .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .storeOp = VK_ATTACHMENT_STORE_OP_STORE};
    VkRect2D all = {{0, 0}, w->extent};
    VkRenderingInfo ri = {VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = all, .layerCount = 1,
                          .colorAttachmentCount = 1, .pColorAttachments = &ca};
    VkViewport vp = {0, 0, (float)w->extent.width, (float)w->extent.height, 0, 1};
    vk.vkCmdBeginRendering(t->cb, &ri);
    vk.vkCmdBindPipeline(t->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    vk.vkCmdBindDescriptorSets(t->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, w->layout, 0, 1, &t->set, 0, NULL);
    vk.vkCmdPushConstants(t->cb, w->layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof *a, a);
    vk.vkCmdSetViewport(t->cb, 0, 1, &vp);
    vk.vkCmdSetScissor(t->cb, 0, 1, &all);
    vk.vkCmdDraw(t->cb, 3, 1, 0, 0);
    vk.vkCmdEndRendering(t->cb);
    barrier(t->cb, img->img, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    VkResult r = vk.vkEndCommandBuffer(t->cb);  // (whatever went wrong since its beginning)
    if (r)
        rsm_stop("the graphics card's driver has no memory left for a frame's commands (%d)", r);
}

static void submit(rsm_window *w, turn_t *t, VkSemaphore wait, VkSemaphore signal) {
    t->done = ++w->submits;
    VkCommandBufferSubmitInfo ci = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = t->cb};
    VkSemaphoreSubmitInfo wi = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = wait,
                                .stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT},
                          si[2] = {{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = w->timeline, .value = t->done,
                                    .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT},
                                   {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = signal,
                                    .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT}};
    VkSubmitInfo2 su = {VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .waitSemaphoreInfoCount = wait ? 1 : 0,
                        .pWaitSemaphoreInfos = &wi,      .commandBufferInfoCount = 1,
                        .pCommandBufferInfos = &ci,      .signalSemaphoreInfoCount = signal ? 2 : 1,
                        .pSignalSemaphoreInfos = si};
    rsm_submit(&su);
}

static void frame_log(rsm_window *w, uint64_t begun) {
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RS_VK_FRAME_LOG");
        on = e && *e && *e != '0';
    }
    if (!on)
        return;
    w->log.begun[w->sent % 8] = begun;
    w->log.frames++;
    uint64_t t = now_ns();
    if (!w->log.since)
        w->log.since = t;
    if (t - w->log.since < 1000 * MS)
        return;
    rsm_log("%.1f frames a second; begun %.1f ms before they are on the screen, %.1f at most (%d seen come, %d too "
            "late to see)",
            w->log.frames * 1e9 / (double)(t - w->log.since),
            w->log.known ? (double)w->log.sum / w->log.known / 1e6 : 0, (double)w->log.most / 1e6, w->log.known,
            w->log.late);
    w->log.since = t;
    w->log.sum = w->log.most = 0;
    w->log.frames = w->log.known = w->log.late = 0;
}

// Whether a present waits for the one before it: a call that took TOOK ns of its frame's FRAME, with that one still on its
// way. A present that waits has most of a refresh in it. One that doesn't takes some tenths of a ms, or some ms on a PC that
// is busy, of which there may be many: so a third of the time in all of them is the mark.
static void present_holds(rsm_window *w, uint64_t took, uint64_t frame) {
    w->in_them += took;
    w->frames_of_them += frame;
    if (++w->looked == LOOKS && w->in_them * 3 > w->frames_of_them) {
        w->holds = true;
        say_holds();
    }
}

// What the driver tells the desktop of an HDR10 chain's pictures: how bright they get. (Without it a desktop may take them
// for PQ's 10,000 nits, and darken all of it.) Whole and in order, whatever the player has set: a driver may hand on what
// makes no sense, and the desktop end the program for it.
static void tell_peak(rsm_window *w, const rs_gfx_hdr *h) {
    if (!host.metadata || w->told_peak == h->peak)
        return;
    const float peak = h->peak < 1 ? 1 : h->peak > 10000 ? 10000 : h->peak, white = h->white < peak ? h->white : peak;
    VkHdrMetadataEXT m = {VK_STRUCTURE_TYPE_HDR_METADATA_EXT,
                          .displayPrimaryRed = {0.708f, 0.292f},
                          .displayPrimaryGreen = {0.170f, 0.797f},
                          .displayPrimaryBlue = {0.131f, 0.046f},
                          .whitePoint = {0.3127f, 0.3290f},
                          .maxLuminance = peak,
                          .minLuminance = 0.005f,
                          .maxContentLightLevel = peak,
                          .maxFrameAverageLightLevel = white > 1 ? white : 1};
    vk.vkSetHdrMetadataEXT(rsv.dev, 1, &w->chain, &m);
    w->told_peak = h->peak;
}

static void show_frame(rsm_window *w, const frame_t *f) {
    if (f->hidden || f->ww <= 0 || f->wh <= 0 || w->lost)
        return;
    // (a screen that shows no more than white, any more or again: the driver's way has a swapchain for each)
    if (w->hdr.way == RS_GFX_HDR_DRIVER && w->bright != (f->hdr.kind == RSP_HDR_PQ)) {
        w->bright = !w->bright;
        w->stale = true;
    }
    if (w->chain && (w->stale || f->ww != w->asked_w || f->wh != w->asked_h || f->vsync != (bool)w->asked_vsync))
        w->stale = true;
    if (!w->chain || w->stale) {
        const char *why;
        if (now_ns() < w->remake)
            return;
        if (!chain_make(w, f->ww, f->wh, f->vsync, &why)) {
            chain_trouble(w, why);
            return;
        }
    }
    bool sync = w->mode == VK_PRESENT_MODE_FIFO_KHR, told = w->told1 || w->told2;
    bool look = false;
    if (sync && told) {  // the last frame but one has to be on the screen (with room for two the one before), or the last
        uint64_t room = w->holds ? 0 : w->room > 1 ? w->room : 1, before = w->sent > room ? w->sent - room : 0;
        // (or the one whose wait ran out, with low latency the last: the next present may wait for that one for good)
        before = w->stalled && w->stalled_on > before ? w->stalled_on : before;
        card_wait(w, before);  // (a slow card is no desktop that takes no frames)
        if (!wait_shown(w, before, w->stalled ? 0 : 100 * MS)) {
            // (should the word never come, though the window can be seen, a new chain begins anew: every two seconds)
            if (w->stalled && now_ns() - w->stalled_at > 2000 * MS)
                w->stale = true;
            stall(w, before);
            return;
        }
        w->stalled = false;
        if (w->stale || w->lost)
            return;
        look = !w->holds && w->looked < LOOKS && w->sent >= w->chain_first;
    }
    if (w->hdr.way == RS_GFX_HDR_DRIVER && w->bright)
        tell_peak(w, &f->hdr);
    rsm_show_args a = {.k = f->k, .room = f->hdr.room, .scale = f->hdr.scale, .least = least_step(w->fmt),
                       .kind = (float)f->hdr.kind};
    unsigned what =
        rsm_fit(f->pic->w, f->pic->h, (int)w->extent.width, (int)w->extent.height, true, !f->top, &a) | f->what;
    VkPipeline pipe = last_pipeline(w, what);
    if (!pipe)  // (the window would stay black)
        rsm_stop("the last pass into the window couldn't be made");
    turn_t *t = w->early >= 0 ? w->early_turn : next_turn(w);
    int i = w->early >= 0 ? w->early : fetch(w, t, w->stalled ? 0 : 100 * MS);
    if (i < 0)
        return;
    w->early = -1;
    w->stalled = false;
    draw_last(w, f, t, &w->img[i], pipe, what, &a);
    submit(w, t, t->got, w->img[i].drawn);
    uint64_t id = ++w->sent;
    VkPresentIdKHR id1 = {VK_STRUCTURE_TYPE_PRESENT_ID_KHR, NULL, 1, &id};
    VkPresentId2KHR id2 = {VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR, NULL, 1, &id};
    uint32_t index = (uint32_t)i;
    VkPresentInfoKHR pi = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
                           w->told2   ? (void *)&id2
                           : w->told1 ? (void *)&id1
                                      : NULL,
                           .waitSemaphoreCount = 1,
                           .pWaitSemaphores = &w->img[i].drawn,
                           .swapchainCount = 1,
                           .pSwapchains = &w->chain,
                           .pImageIndices = &index};
    frame_log(w, f->begun);
    look = look && !wait_shown(w, id - 1, 0);
    pthread_mutex_lock(&rsv.queue_mu);
    uint64_t from = now_ns();
    atomic_store(&w->held, from);
    VkResult r = vk.vkQueuePresentKHR(rsv.queue, &pi);
    atomic_store(&w->held, 0);
    uint64_t end = now_ns(), last = w->presented;
    w->presented = end;
    pthread_mutex_unlock(&rsv.queue_mu);
    if (look && !r && last)
        present_holds(w, end - from, end - last);
    result(w, r);
    if (r < 0)  // (it was never shown, and no one has to wait for it)
        w->seen = w->sent;
}

static void show_job(RSMContext *ctx, void *arg) {
    (void)ctx;
    frame_t *f = arg;
    rsm_window *w = f->w;
    pthread_mutex_lock(&w->own);
    if (f->hdr.change)  // (it holds from the next picture the desktop gets, whichever that is)
        w->prog.hdr_change(w->prog.user, f->hdr.change);
    show_frame(w, f);
    pthread_mutex_unlock(&w->own);
    free(f);
}

// --- The wait for the screen ------------------------------------------------------------------------
typedef struct {
    rsm_window *w;
    int behind;
    uint64_t limit, ticket;
} ask_t;

static void ask_job(RSMContext *ctx, void *arg) {
    (void)ctx;
    ask_t *q = arg;
    rsm_window *w = q->w;
    bool look = q->behind & RS_GFX_LOOK;
    uint64_t behind = (uint64_t)(q->behind & ~RS_GFX_LOOK), free_at = 0, queued = 0;
    pthread_mutex_lock(&w->own);
    bool told = w->told1 || w->told2;
    w->room = look ? w->room : behind;
    if (w->chain && !w->stalled && w->sent >= w->chain_first) {
        if (told) {  // (the card first: while it draws, the time is up and nothing is stalled)
            uint64_t from = now_ns(), id = w->sent > behind ? w->sent - behind : 0, spent = 0;
            // With a third under way or more, when the card is done with the last but one too: whichever comes first, each is seen
            // as it does
            if (behind > 1 && w->sent > w->chain_first + behind) {
                wait_shown(w, id, 0);
                while (!card_done(w, w->sent - 1, MS / 4) && (spent = now_ns() - from) < q->limit)
                    wait_shown(w, id, 0);
                if (spent < q->limit) {
                    free_at = now_ns(), queued = free_at - from;
                    queued = queued > MS / 10 ? queued : 0;  // (a look alone)
                }
            }
            if (card_done(w, id, q->limit) && (spent = now_ns() - from) < q->limit &&
                !wait_shown(w, id, q->limit - spent) && !look && w->mode == VK_PRESENT_MODE_FIFO_KHR)
                stall(w, id);
        } else if (!look) {
            // The driver can't say: as far as the card is with the frames, and then the wait for a free image, here and
            // not when the next frame is drawn
            if (w->submits > behind)
                card_wait(w, w->submits - behind);
            w->seen = w->sent > behind ? w->sent - behind : w->seen;
            w->seen_at = 0;
            if (w->mode == VK_PRESENT_MODE_FIFO_KHR && w->early < 0 && !w->stale) {
                w->early_turn = next_turn(w);
                w->early = fetch(w, w->early_turn, q->limit);
            }
        }
    }
    rs_gfx_screen now = {w->sent, w->seen, w->seen_at, told, w->stalled || !w->chain,
                         card_done(w, w->submits, 0), free_at, queued};
    pthread_mutex_unlock(&w->own);
    pthread_mutex_lock(&w->mu);
    w->screen = now;
    w->answered = q->ticket > w->answered ? q->ticket : w->answered;
    pthread_cond_broadcast(&w->answer);
    pthread_mutex_unlock(&w->mu);
    free(q);
}

void rsmtl_gfx_wait(rs_gfx_context *c, int behind, uint64_t limit_ns, rs_gfx_screen *out) {
    RSMContext *ctx = (RSMContext *)c;
    rsm_window *w = ctx->show ? ctx->show->win : NULL;
    ask_t *q = w ? malloc(sizeof *q) : NULL;
    if (!q)
        return;
    pthread_mutex_lock(&w->mu);
    uint64_t ticket = ++w->asked;
    pthread_mutex_unlock(&w->mu);
    *q = (ask_t){w, behind > 0 ? behind : 0, limit_ns, ticket};
    rsm_hand_job(ctx, ask_job, q);
    // The answer comes once the lists' thread has done what it had, and the card with it. Not waited for: a call of the
    // window system's that holds that thread
    uint64_t end = now_ns() + limit_ns + 20 * MS, from;
    bool late = false;
    pthread_mutex_lock(&w->mu);
    while (w->answered < ticket && !late) {
        struct timespec t = {(time_t)(end / 1000000000ull), (long)(end % 1000000000ull)};
        if (pthread_cond_timedwait(&w->answer, &w->mu, &t) == ETIMEDOUT) {
            late = (from = atomic_load(&w->held)) && now_ns() - from > limit_ns;
            end = now_ns() + 20 * MS;
        }
    }
    rs_gfx_screen s = w->screen;
    pthread_mutex_unlock(&w->mu);
    s.stalled |= late;
    ctx->show->begun = now_ns();
    if (out)
        *out = s;
}

// --- The colour grade's cube ------------------------------------------------------------------------
typedef struct {
    RSMImage *cube;
    VkBuffer from;
    void *mem;
    int size;
} cube_t;

static void cube_job(RSMContext *ctx, void *arg) {
    (void)ctx;
    cube_t *u = arg;
    // (a mod changes it now and then: a command buffer of its own, waited for)
    VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                  .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, .queueFamilyIndex = rsv.family};
    VkCommandPool pool;
    VkCommandBuffer cb;
    if (!vk.vkCreateCommandPool(rsv.dev, &pi, NULL, &pool)) {
        VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
                                          .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
        VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                       .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
        if (!vk.vkAllocateCommandBuffers(rsv.dev, &ai, &cb) && !vk.vkBeginCommandBuffer(cb, &bi)) {
            uint32_t n = (uint32_t)u->size;
            VkBufferImageCopy c = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {n, n, n}};
            rsm_image_to(cb, u->cube, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                         VK_ACCESS_2_TRANSFER_WRITE_BIT);
            vk.vkCmdCopyBufferToImage(cb, u->from, u->cube->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
            rsm_image_to(cb, u->cube, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                         VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            vk.vkEndCommandBuffer(cb);
            VkCommandBufferSubmitInfo ci = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = cb};
            VkSubmitInfo2 su = {VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .commandBufferInfoCount = 1,
                                .pCommandBufferInfos = &ci};
            rsm_submit(&su);
            queue_idle();
        }
        vk.vkDestroyCommandPool(rsv.dev, pool, NULL);
    }
    rsv_buffer_free(u->from, u->mem);
    free(u);
}

void rsm_cube_upload(RSMContext *ctx, RSMImage *cube, VkBuffer from, void *mem, int size) {
    cube_t *u = malloc(sizeof *u);
    if (!u)
        abort();
    *u = (cube_t){cube, from, mem, size};
    rsm_hand_job(ctx, cube_job, u);
}

// --- The game's thread: a frame's end ---------------------------------------------------------------
static void lost_job(RSMContext *ctx, void *arg) {
    (void)ctx;
    rsm_window *w = arg;
    pthread_mutex_lock(&w->own);
    chain_free(w);
    pthread_mutex_unlock(&w->own);
}

// The surface is lost (the desktop was started again, say): a new one from the program, tried once a second
static void new_surface(RSMContext *ctx, rsm_window *w) {
    uint64_t t = now_ns(), s = 0;
    if (t < w->retry)
        return;
    if (!w->retry || t - w->retry > 10000 * MS)  // (once, not for each try)
        rsm_log("the window's surface is lost: another is asked for");
    w->retry = t + 1000 * MS;
    rsm_hand_job(ctx, lost_job, w);
    rsm_hand_wait(ctx, 0);
    if (w->surface)
        vk.vkDestroySurfaceKHR(rsv.instance, w->surface, NULL);
    w->surface = VK_NULL_HANDLE;
    VkBool32 can = VK_FALSE;
    if (!w->prog.surface(w->prog.user, rsv.instance, &s) || !s)
        return;
    w->surface = (VkSurfaceKHR)s;
    if (vk.vkGetPhysicalDeviceSurfaceSupportKHR(rsv.phys, rsv.family, w->surface, &can) || !can)
        return;
    w->lost = false;
}

void rsm_show_gone(RSMContext *ctx, const RSMImage *im) {
    if (ctx->show && ctx->show->last == im)
        ctx->show->last = NULL;
}

// Where the next of the game's frames goes on an HDR screen, before it begins
static void next_frame(RSMContext *ctx) {
    rsm_show *s = ctx->show;
    if (!s->win || !s->win->prog.hdr)
        return;
    memset(&s->hdr, 0, sizeof s->hdr);
    s->win->prog.hdr_next(s->win->prog.user, &s->hdr);
    if (ctx->hdr)
        rsm_hdr_frame(ctx, s->hdr.kind == RSP_HDR_ORDINARY ? 1 : s->hdr.top);
}

void rsm_present(RSMContext *ctx, RSMImage *pic, bool top) {
    rsm_show *s = ctx->show;
    rsm_window *w = s->win;
    int ww = pic->w, wh = pic->h;
    if (w)
        w->prog.size(w->prog.user, &ww, &wh);
    // Sharpened at the window's own size, and so in a pass of its own where the picture has another
    float k = s->sharpened ? 0 : rsm_sharpen();
    if (k > 0 && ww > 0 && wh > 0 && (pic->w != ww || pic->h != wh) &&
        rsm_show_image(ctx, &s->fitted, ww, wh, rsm_show_format(ctx))) {
        rsm_show_args a = {.k = 0};
        unsigned what = rsm_fit(pic->w, pic->h, ww, wh, top, false, &a);
        rsm_show_pass(ctx, s->fitted, pic, what | (ctx->hdr ? RSM_SHOW_LIGHT : 0), &a);
        pic = s->fitted;
    }
    unsigned what = (k > 0 ? RSM_SHOW_SHARPEN : 0) | (s->cube ? RSM_SHOW_GRADE : 0) |
                    (ctx->hdr ? RSM_SHOW_LIGHT | RSM_SHOW_SIGNAL : 0);
    const rsm_view *v = rsm_image_sampled(ctx, pic, RSM_SWZ_NONE);
    rsm_commit(ctx, false);
    s->last = pic;
    s->last_what = what;
    s->last_args = (rsm_show_args){.k = k, .room = s->hdr.room, .scale = s->hdr.scale, .kind = (float)s->hdr.kind,
                                   .least = least_step(w && s->hdr.kind ? w->hdr.fmt : VK_FORMAT_UNDEFINED)};
    s->last_w = ww;
    s->last_h = wh;
    s->last_top = top;
    if (w && w->lost)
        new_surface(ctx, w);
    frame_t *f = w && v ? malloc(sizeof *f) : NULL;
    if (f) {
        *f = (frame_t){.w = w,
                       .ww = ww,
                       .wh = wh,
                       .vsync = atomic_load(&w->vsync),
                       .hidden = atomic_load(&w->hidden),
                       .top = top,
                       .pic = pic,
                       .cube = s->cube,
                       .view = v->view,
                       .cube_view = s->cube ? s->cube->views[0].view : VK_NULL_HANDLE,
                       .nearest = s->nearest.smp,
                       .linear = s->linear.smp,
                       .what = what,
                       .k = k,
                       .hdr = s->hdr,
                       .begun = s->begun};
        rsm_hand_job(ctx, show_job, f);
    }
    if (w && w->prog.presented)
        w->prog.presented(w->prog.user);
    rsm_scene_over(ctx);
    s->sharpened = false;
    next_frame(ctx);
}

void rsmtl_gfx_window_state(rs_gfx_context *c, int vsync, int hidden) {
    RSMContext *ctx = (RSMContext *)c;
    if (!ctx->show || !ctx->show->win)
        return;
    atomic_store(&ctx->show->win->vsync, vsync != 0);
    atomic_store(&ctx->show->win->hidden, hidden != 0);
}

// --- Opened and closed ------------------------------------------------------------------------------
static bool window_parts(rsm_window *w) {
    VkDescriptorSetLayoutBinding b[2];
    for (uint32_t i = 0; i < 2; i++)
        b[i] = (VkDescriptorSetLayoutBinding){i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                              VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    VkDescriptorSetLayoutCreateInfo li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2,
                                          .pBindings = b};
    if (vk.vkCreateDescriptorSetLayout(rsv.dev, &li, NULL, &w->set_layout))
        return false;
    VkPushConstantRange pc = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(rsm_show_args)};
    VkPipelineLayoutCreateInfo pi = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1,
                                     .pSetLayouts = &w->set_layout, .pushConstantRangeCount = 1,
                                     .pPushConstantRanges = &pc};
    VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 * TURNS};
    VkDescriptorPoolCreateInfo di = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = TURNS,
                                     .poolSizeCount = 1, .pPoolSizes = &ps};
    VkSemaphoreTypeCreateInfo ty = {VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
                                    .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE};
    VkSemaphoreCreateInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &ty};
    if (vk.vkCreatePipelineLayout(rsv.dev, &pi, NULL, &w->layout) ||
        vk.vkCreateDescriptorPool(rsv.dev, &di, NULL, &w->pool) ||
        vk.vkCreateSemaphore(rsv.dev, &si, NULL, &w->timeline))
        return false;
    for (int i = 0; i < TURNS; i++) {
        turn_t *t = &w->turn[i];
        VkCommandPoolCreateInfo ci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                      .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, .queueFamilyIndex = rsv.family};
        if (vk.vkCreateCommandPool(rsv.dev, &ci, NULL, &t->pool))
            return false;
        VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = t->pool,
                                          .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
        VkDescriptorSetAllocateInfo da = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = w->pool,
                                          .descriptorSetCount = 1, .pSetLayouts = &w->set_layout};
        if (vk.vkAllocateCommandBuffers(rsv.dev, &ai, &t->cb) || vk.vkAllocateDescriptorSets(rsv.dev, &da, &t->set) ||
            !(t->got = new_semaphore()))
            return false;
    }
    return true;
}

static void window_free(rsm_window *w) {
    queue_idle();
    chain_free(w);
    for (int i = 0; i < w->n_pipes; i++)
        if (w->pipes[i].pipe)
            vk.vkDestroyPipeline(rsv.dev, w->pipes[i].pipe, NULL);
    for (int i = 0; i < TURNS; i++) {
        if (w->turn[i].pool)
            vk.vkDestroyCommandPool(rsv.dev, w->turn[i].pool, NULL);
        if (w->turn[i].got)
            vk.vkDestroySemaphore(rsv.dev, w->turn[i].got, NULL);
    }
    if (w->timeline)
        vk.vkDestroySemaphore(rsv.dev, w->timeline, NULL);
    if (w->pool)
        vk.vkDestroyDescriptorPool(rsv.dev, w->pool, NULL);
    if (w->layout)
        vk.vkDestroyPipelineLayout(rsv.dev, w->layout, NULL);
    if (w->set_layout)
        vk.vkDestroyDescriptorSetLayout(rsv.dev, w->set_layout, NULL);
    if (w->surface)
        vk.vkDestroySurfaceKHR(rsv.instance, w->surface, NULL);
    pthread_mutex_destroy(&w->own);
    pthread_mutex_destroy(&w->mu);
    pthread_cond_destroy(&w->answer);
    free(w);
}

void rsm_window_close(RSMContext *ctx) {
    rsm_window *w = ctx->show->win;
    if (!w)
        return;
    rsm_hand_wait(ctx, 0);
    ctx->show->win = NULL;
    pthread_mutex_lock(&g_mu);
    bool gone = !--w->refs;
    for (rsm_window **at = &g_windows; gone && *at; at = &(*at)->next)
        if (*at == w) {
            *at = w->next;
            break;
        }
    pthread_mutex_unlock(&g_mu);
    if (gone)
        window_free(w);
}

typedef struct {
    rsm_window *w;
    int ww, wh;
    const char *why;
} first_t;
static void first_job(RSMContext *ctx, void *arg) {
    (void)ctx;
    first_t *a = arg;
    chain_make(a->w, a->ww, a->wh, atomic_load(&a->w->vsync), &a->why);
}

rs_gfx_context *rsmtl_gfx_create_window(const rs_gfx_window *win, int fw, int fh, char *why, size_t n) {
    pthread_mutex_lock(&g_mu);
    rsm_window *w = g_windows;
    while (w && w->prog.user != win->user)
        w = w->next;
    if (w)
        w->refs++;
    pthread_mutex_unlock(&g_mu);
    struct rsm_hdr_way way = {0};
    if (!w) {
        // Vulkan is opened again, for a window of this kind: its extensions, its surface, a card that can show in it
        if (rsm_contexts()) {
            snprintf(why, n, "it draws elsewhere already");
            return NULL;
        }
        host.win = win;
        rsv_host_close();
        bool ok = rsv_host_open(why, n);
        host.win = NULL;
        rsm_hdr_level = 0;
        if (ok && win->hdr) {
            way = hdr_way(host.surface, win);
            rsm_hdr_level = way.way && win->hdr != RS_GFX_HDR_VIVID ? win->hdr : 0;
            win->hdr_way(win->user, way.way, way.fmt && least_step(way.fmt) < 1.0f / 1000 ? 10 : 8);
        }
        rsv_cuts = rsm_hdr_level != 0;
        if (!ok)
            return NULL;
    }
    RSMContext *ctx = (RSMContext *)rsm_context_new(fw, fh);
    if (!ctx || !rsm_show_open(ctx)) {
        snprintf(why, n, "the graphics card is out of memory");
        rsmtl_gfx_destroy((rs_gfx_context *)ctx);
        return NULL;
    }
    ctx->show->win = w;
    if (!w) {
        w = ctx->show->win = calloc(1, sizeof *w);
        if (!w)
            abort();
        w->refs = 1;
        w->prog = *win;
        w->holds = win->holds;
        w->hdr = way;
        w->prog.hdr = way.way ? win->hdr : 0;
        w->vsync = 1;
        w->early = -1;
        w->surface = host.surface;
        host.surface = VK_NULL_HANDLE;
        pthread_mutex_init(&w->own, NULL);
        pthread_mutex_init(&w->mu, NULL);
        pthread_condattr_t a;
        pthread_condattr_init(&a);
        pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
        pthread_cond_init(&w->answer, &a);
        pthread_condattr_destroy(&a);
        pthread_mutex_lock(&g_mu);
        w->next = g_windows;
        g_windows = w;
        pthread_mutex_unlock(&g_mu);
        // Its swapchain now, so that a window it can't be had for is OpenGL's from the start
        first_t f = {.w = w, .why = NULL};
        win->size(win->user, &f.ww, &f.wh);
        f.ww = f.ww > 0 ? f.ww : fw;
        f.wh = f.wh > 0 ? f.wh : fh;
        if (window_parts(w)) {
            rsm_hand_job(ctx, first_job, &f);
            rsm_hand_wait(ctx, 0);
        } else {
            f.why = "the graphics card is out of memory";
        }
        if (f.why) {
            snprintf(why, n, "the window has no swapchain: %s", f.why);
            rsmtl_gfx_destroy((rs_gfx_context *)ctx);
            rsm_hdr_level = 0, rsv_cuts = false;
            return NULL;
        }
    }
    next_frame(ctx);
    rsm_context_told();
    return (rs_gfx_context *)ctx;
}
