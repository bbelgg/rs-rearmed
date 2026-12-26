// A libvulkan.so.1 for tests that stands before the system's and hides what a poorer graphics card or driver lacks, so
// that this PC can try the renderer's fallbacks (docs/linux/TESTING.md). Found first through LD_LIBRARY_PATH; it opens
// the real one by RS_VK_REAL (its full path).
//
//   RS_POOR_EXT=<name,name>   those device extensions aren't there
//   RS_POOR_API=<1.0-1.3>     the devices' version
//   RS_POOR_FORMATS=pi        a Raspberry Pi 5's: no D32_SFLOAT_S8; of the BC (S3TC) formats only BC1 to BC3, and the
//                             feature that promises them all says no
//   RS_POOR_FORMATS=none      no D32_SFLOAT_S8 and no BC format at all
//   RS_POOR_NONE=1            no device at all
//   RS_POOR_WINDOW=<call>@<n>:<answer>,...   that answer from the n-th call: a call is swapchain, acquire or present, an answer
//                             out-of-date, suboptimal, lost (the surface), timeout, failed, or a number to go on with it so
//                             often (present@40:lost*3)
//   RS_POOR_SHOWN=1           a wait for a frame to be on the screen that takes longer than its limit answers that the
//                             device is lost, as Mesa's before 26.2.6 does in an X11 window
//   RS_POOR_HOLDS=1           a present waits until the one before it is on the screen, however long that takes, as Mesa's
//                             does on a Wayland desktop without the fifo protocol
//   RS_POOR_SCREEN=<from>-<to>   a made-up screen of 60 Hz that the driver tells of (VK_KHR_present_wait, which Mesa's
//                             software driver hasn't got). No frame comes on it from FROM to TO seconds after the
//                             first, as with a window no one sees. The log has each swapchain's number
//   RS_POOR_DESK=<Hz>,<ms>    that screen at another rate, on which a frame is with the first refresh so long after it was
//                             handed over: a desktop that takes several refreshes to show one
//   ... and what vk_poor_card.c has: its limits, its memory, and one that goes away
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>

#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void poor_limits(VkPhysicalDeviceLimits *l);  // (vk_poor_card.c)
PFN_vkVoidFunction poor_card(const char *name, PFN_vkVoidFunction f);

static PFN_vkGetInstanceProcAddr real;
static PFN_vkEnumeratePhysicalDevices r_devices;
static PFN_vkGetPhysicalDeviceProperties r_props;
static PFN_vkGetPhysicalDeviceFormatProperties r_format;
static PFN_vkEnumerateDeviceExtensionProperties r_ext;
static PFN_vkGetPhysicalDeviceFeatures2 r_features;
static PFN_vkGetDeviceProcAddr r_device;
static PFN_vkCreateSwapchainKHR r_swapchain;
static PFN_vkAcquireNextImageKHR r_acquire;
static PFN_vkQueuePresentKHR r_present;
static PFN_vkWaitForPresentKHR r_shown;
static PFN_vkWaitForPresent2KHR r_shown2;
static PFN_vkCreateDevice r_create;
static VkDevice device;

// --- the made-up screen (RS_POOR_SCREEN) ---
static struct {
    int on;
    double from, to, first;  // (seconds; FIRST: the first present)
    double hz, desk;         // (RS_POOR_DESK; HZ 0: none)
    VkSwapchainKHR chain;    // the one its frames are of
    double at[64];           // when a frame is on the screen, by its number
    uint64_t last;           // the last frame's number
    pthread_mutex_t mu;
} screen = {.mu = PTHREAD_MUTEX_INITIALIZER};
static double seconds(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
static void until(double at) {
    double s = at - seconds();
    struct timespec t = {(time_t)s, (long)((s - (double)(time_t)s) * 1e9)};
    if (s > 0)
        nanosleep(&t, NULL);
}
static int made_up(const char *name) {
    return screen.on && (strstr(name, "VK_KHR_present_id") || strstr(name, "VK_KHR_present_wait"));
}
static uint64_t number(const VkPresentInfoKHR *pi) {
    for (const VkBaseInStructure *s = pi->pNext; s; s = s->pNext)
        if (s->sType == VK_STRUCTURE_TYPE_PRESENT_ID_KHR)
            return ((const VkPresentIdKHR *)s)->pPresentIds[0];
    return 0;
}
static void onto_screen(const VkPresentInfoKHR *pi) {
    double now = seconds(), last;
    uint64_t id = number(pi);
    pthread_mutex_lock(&screen.mu);
    screen.first = screen.first > 0 ? screen.first : now;
    last = screen.last && screen.chain == pi->pSwapchains[0] ? screen.at[screen.last % 64] : 0;
    pthread_mutex_unlock(&screen.mu);
    if (getenv("RS_POOR_HOLDS") && last > now)
        until(last), now = seconds();
    double at = (last > now ? last : now) + 1 / 60.0;
    if (screen.hz > 0) {
        double refresh = 1 / screen.hz, n = (now + screen.desk - screen.first) / refresh;
        at = screen.first + ((double)(long)n + 1) * refresh;
        at = at < last + refresh / 2 ? last + refresh : at;
    }
    at = at >= screen.first + screen.from && at < screen.first + screen.to ? screen.first + screen.to : at;
    pthread_mutex_lock(&screen.mu);
    screen.chain = pi->pSwapchains[0], screen.last = id, screen.at[id % 64] = at;
    pthread_mutex_unlock(&screen.mu);
}
static VkResult on_screen(uint64_t id, uint64_t limit) {
    pthread_mutex_lock(&screen.mu);
    double at = screen.at[id % 64], end = seconds() + (double)limit / 1e9;
    pthread_mutex_unlock(&screen.mu);
    until(at < end ? at : end);
    return at <= seconds() ? VK_SUCCESS : VK_TIMEOUT;
}
static VKAPI_ATTR VkResult VKAPI_CALL create(VkPhysicalDevice d, const VkDeviceCreateInfo *ci,
                                             const VkAllocationCallbacks *a, VkDevice *out) {
    VkDeviceCreateInfo c = *ci;  // (the driver is asked for nothing it hasn't got)
    const char *names[128];
    c.enabledExtensionCount = 0, c.ppEnabledExtensionNames = names;
    for (uint32_t i = 0; i < ci->enabledExtensionCount && i < 128; i++)
        if (!made_up(ci->ppEnabledExtensionNames[i]))
            names[c.enabledExtensionCount++] = ci->ppEnabledExtensionNames[i];
    for (VkBaseOutStructure *s = (VkBaseOutStructure *)&c; screen.on && s->pNext;)
        if (s->pNext->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR ||
            s->pNext->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR)
            s->pNext = s->pNext->pNext;
        else
            s = s->pNext;
    return r_create(d, &c, a, out);
}

static int hidden(const char *name) {
    const char *l = getenv("RS_POOR_EXT"), *p = l ? strstr(l, name) : NULL;
    size_t n = strlen(name);
    return p && (p == l || p[-1] == ',') && (!p[n] || p[n] == ',');
}
static VKAPI_ATTR VkResult VKAPI_CALL devices(VkInstance i, uint32_t *n, VkPhysicalDevice *d) {
    if (getenv("RS_POOR_NONE"))
        return *n = 0, VK_SUCCESS;
    return r_devices(i, n, d);
}
static VKAPI_ATTR void VKAPI_CALL props(VkPhysicalDevice d, VkPhysicalDeviceProperties *p) {
    r_props(d, p);
    unsigned major, minor;
    const char *e = getenv("RS_POOR_API");
    if (e && sscanf(e, "%u.%u", &major, &minor) == 2)
        p->apiVersion = VK_MAKE_API_VERSION(0, major, minor, 0);
    poor_limits(&p->limits);
}
static VKAPI_ATTR void VKAPI_CALL format(VkPhysicalDevice d, VkFormat f, VkFormatProperties *p) {
    r_format(d, f, p);
    const char *few = getenv("RS_POOR_FORMATS");
    VkFormat bc = few && !strcmp(few, "pi") ? VK_FORMAT_BC4_UNORM_BLOCK : VK_FORMAT_BC1_RGB_UNORM_BLOCK;
    if (few && (f == VK_FORMAT_D32_SFLOAT_S8_UINT || (f >= bc && f <= VK_FORMAT_BC7_SRGB_BLOCK)))
        memset(p, 0, sizeof *p);
}
static VKAPI_ATTR void VKAPI_CALL features(VkPhysicalDevice d, VkPhysicalDeviceFeatures2 *f) {
    r_features(d, f);
    if (getenv("RS_POOR_FORMATS"))
        f->features.textureCompressionBC = 0;
    for (VkBaseOutStructure *s = f->pNext; screen.on && s; s = s->pNext)
        if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR)
            ((VkPhysicalDevicePresentIdFeaturesKHR *)s)->presentId = VK_TRUE;
        else if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR)
            ((VkPhysicalDevicePresentWaitFeaturesKHR *)s)->presentWait = VK_TRUE;
}
static VKAPI_ATTR VkResult VKAPI_CALL ext(VkPhysicalDevice d, const char *layer, uint32_t *n,
                                          VkExtensionProperties *out) {
    static VkExtensionProperties all[1024];
    uint32_t have = 1022, k = 0, real_ones = 0;
    r_ext(d, layer, &have, all);
    for (uint32_t i = 0; screen.on && i < have; i++)
        if (!made_up(all[i].extensionName))
            all[real_ones++] = all[i];
    if (screen.on) {
        all[real_ones++] = (VkExtensionProperties){VK_KHR_PRESENT_ID_EXTENSION_NAME, 1};
        all[real_ones++] = (VkExtensionProperties){VK_KHR_PRESENT_WAIT_EXTENSION_NAME, 1};
        have = real_ones;
    }
    for (uint32_t i = 0; i < have; i++)
        if (!hidden(all[i].extensionName)) {
            if (out && k < *n)
                out[k] = all[i];
            k++;
        }
    *n = k;
    return VK_SUCCESS;
}

// --- trouble with the window ---
static VkResult trouble(const char *call, int *n) {  // what this call's turn gives; VK_SUCCESS: nothing
    static const struct {
        const char *name;
        VkResult r;
    } answers[] = {{"out-of-date", VK_ERROR_OUT_OF_DATE_KHR}, {"suboptimal", VK_SUBOPTIMAL_KHR},
                   {"lost", VK_ERROR_SURFACE_LOST_KHR},       {"timeout", VK_TIMEOUT},
                   {"failed", VK_ERROR_INITIALIZATION_FAILED}};
    const char *p = getenv("RS_POOR_WINDOW");
    size_t len = strlen(call);
    ++*n;
    for (; p && *p; p += strcspn(p, ","), p += *p == ',') {
        int at = 0, times = 1;
        char what[32] = "";
        if (strncmp(p, call, len) || p[len] != '@' || sscanf(p + len, "@%d:%31[a-z-]*%d", &at, what, &times) < 2 || *n < at ||
            *n >= at + times)
            continue;
        for (size_t k = 0; k < sizeof answers / sizeof *answers; k++)
            if (!strcmp(what, answers[k].name)) {
                fprintf(stderr, "vk_poor: %s %d: %s\n", call, *n, what);
                return answers[k].r;
            }
    }
    return VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL swapchain(VkDevice d, const VkSwapchainCreateInfoKHR *ci, const VkAllocationCallbacks *a,
                                                VkSwapchainKHR *out) {
    static int n;
    VkResult r = trouble("swapchain", &n);
    if (screen.on)
        fprintf(stderr, "vk_poor: swapchain %d\n", n);
    return r < 0 ? r : r_swapchain(d, ci, a, out);
}
static VKAPI_ATTR VkResult VKAPI_CALL acquire(VkDevice d, VkSwapchainKHR s, uint64_t limit, VkSemaphore sem, VkFence f,
                                              uint32_t *i) {
    static int n;
    VkResult r = trouble("acquire", &n), q = r < 0 || r == VK_TIMEOUT ? r : r_acquire(d, s, limit, sem, f, i);
    return q ? q : r;
}
static void hold(const VkPresentInfoKHR *pi) {
    static VkSwapchainKHR chain;
    static uint64_t last;
    uint64_t id = 0;
    int second = 0;  // (the extensions' second versions: the surface may have the first alone)
    for (const VkBaseInStructure *s = pi->pNext; s; s = s->pNext)
        if (s->sType == VK_STRUCTURE_TYPE_PRESENT_ID_KHR || s->sType == VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR) {
            id = ((const VkPresentIdKHR *)s)->pPresentIds[0];
            second = s->sType == VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR;
        }
    VkPresentWait2InfoKHR i = {VK_STRUCTURE_TYPE_PRESENT_WAIT_2_INFO_KHR, NULL, last, UINT64_MAX};
    if (last && chain == pi->pSwapchains[0] && second)
        r_shown2(device, chain, &i);
    else if (last && chain == pi->pSwapchains[0] && id)
        r_shown(device, chain, last, UINT64_MAX);
    chain = pi->pSwapchains[0];
    last = id;
}
static VKAPI_ATTR VkResult VKAPI_CALL present(VkQueue q, const VkPresentInfoKHR *pi) {
    static int n;
    VkPresentInfoKHR i = *pi;
    if (screen.on)
        onto_screen(pi), i.pNext = NULL, pi = &i;
    else if (getenv("RS_POOR_HOLDS"))
        hold(pi);
    VkResult r = trouble("present", &n), done = r_present(q, pi);  // (its semaphore is waited for whatever it answers)
    return r ? r : done;
}
static VKAPI_ATTR VkResult VKAPI_CALL shown(VkDevice d, VkSwapchainKHR s, uint64_t id, uint64_t limit) {
    VkResult r = screen.on ? on_screen(id, limit) : r_shown(d, s, id, limit);
    return r == VK_TIMEOUT && getenv("RS_POOR_SHOWN") ? VK_ERROR_DEVICE_LOST : r;
}
static VKAPI_ATTR VkResult VKAPI_CALL shown2(VkDevice d, VkSwapchainKHR s, const VkPresentWait2InfoKHR *i) {
    VkResult r = r_shown2(d, s, i);
    return r == VK_TIMEOUT && getenv("RS_POOR_SHOWN") ? VK_ERROR_DEVICE_LOST : r;
}
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL device_function(VkDevice d, const char *name) {
    PFN_vkVoidFunction f = r_device(d, name);
    device = d;
    if (screen.on && !strcmp(name, "vkWaitForPresentKHR"))
        return (PFN_vkVoidFunction)shown;
    if (f && !strcmp(name, "vkCreateSwapchainKHR"))
        return r_swapchain = (PFN_vkCreateSwapchainKHR)f, (PFN_vkVoidFunction)swapchain;
    if (f && !strcmp(name, "vkAcquireNextImageKHR"))
        return r_acquire = (PFN_vkAcquireNextImageKHR)f, (PFN_vkVoidFunction)acquire;
    if (f && !strcmp(name, "vkQueuePresentKHR"))
        return r_present = (PFN_vkQueuePresentKHR)f, (PFN_vkVoidFunction)present;
    if (f && !strcmp(name, "vkWaitForPresentKHR"))
        return r_shown = (PFN_vkWaitForPresentKHR)f, (PFN_vkVoidFunction)shown;
    if (f && !strcmp(name, "vkWaitForPresent2KHR"))
        return r_shown2 = (PFN_vkWaitForPresent2KHR)f, (PFN_vkVoidFunction)shown2;
    return f;
}

__attribute__((visibility("default"))) VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL
vkGetInstanceProcAddr(VkInstance i, const char *name) {
    if (!real) {
        void *lib = dlopen(getenv("RS_VK_REAL"), RTLD_NOW | RTLD_LOCAL);
        real = lib ? (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr") : NULL;
        if (!real) {
            fprintf(stderr, "vk_poor: RS_VK_REAL has to name the system's libvulkan.so.1\n");
            exit(2);
        }
        const char *e = getenv("RS_POOR_SCREEN");
        screen.on = e && sscanf(e, "%lf-%lf", &screen.from, &screen.to) == 2;
        e = getenv("RS_POOR_DESK");
        if (e && sscanf(e, "%lf,%lf", &screen.hz, &screen.desk) == 2)
            screen.desk /= 1000;
        else
            screen.hz = 0;
    }
    PFN_vkVoidFunction f = poor_card(name, real(i, name));  // (the window's part goes over that one's)
#define WRAP(fn, keep, mine) \
    if (!strcmp(name, #fn)) { \
        keep = (PFN_##fn)f; \
        return (PFN_vkVoidFunction)mine; \
    }
    WRAP(vkEnumeratePhysicalDevices, r_devices, devices)
    WRAP(vkGetPhysicalDeviceProperties, r_props, props)
    WRAP(vkGetPhysicalDeviceFormatProperties, r_format, format)
    WRAP(vkEnumerateDeviceExtensionProperties, r_ext, ext)
    WRAP(vkGetPhysicalDeviceFeatures2, r_features, features)
    if (screen.on)
        WRAP(vkCreateDevice, r_create, create)
    if (getenv("RS_POOR_WINDOW") || getenv("RS_POOR_SHOWN") || getenv("RS_POOR_HOLDS") || screen.on)
        WRAP(vkGetDeviceProcAddr, r_device, device_function)
    return f;
}
