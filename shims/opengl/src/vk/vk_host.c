// Vulkan core: the system's libvulkan.so.1, opened as the game runs and never shipped, so that its layers (MangoHud's,
// gamescope's) work; the graphics card; the check of the base, and libRSVulkan.so's one export.
//
// The base: a Vulkan 1.1 device with dynamic rendering, synchronization2, timeline semaphores (extensions there, core
// in later versions), one queue for drawing, and the formats every card has. Everything is asked for by feature, never
// by version: a card that says 1.2 may have them all. Extended dynamic state 1 is used where it is there,
// and so are the words for a target that a pass leaves alone (load_store_op_none).
//
//   RS_VK_DEVICE=<part of a name>  the card to take, a software driver too, which is never taken by itself
//   RS_GRAPHICS_CARD=<vendor>:<device>[@<PCI address>]  the card the player chose (linux/install/rs_cards.py), by
//                     its PCI numbers in hex; "auto" or empty: the first that will do. RS_VK_DEVICE goes before it
//   RS_VK_VALIDATE=1  a test's: with Vulkan's validation layer. Its messages go to stderr, "[rs-vk] validation ..."
//   RS_VK_LESS=1      a test's: as a card with the base and nothing more
#include "vk_host.h"

#include "gl_api.h"
#include "rsvk.h"
#include "vk_mem.h"
#include "vk_present.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

rsv_fns vk;
rsv_device rsv = {.queue_mu = PTHREAD_MUTEX_INITIALIZER};
static VkDebugUtilsMessengerEXT messenger;

static bool env_on(const char *name) {
    const char *e = getenv(name);
    return e && *e && *e != '0';
}

bool rsv_has(const rsv_exts *l, const char *name) {
    for (uint32_t i = 0; i < l->n; i++)
        if (!strcmp(l->e[i].extensionName, name))
            return true;
    return false;
}

// The base's extensions, with the version of Vulkan that took each in
static const struct {
    const char *name;
    uint32_t core;
} kBase[] = {
    {VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME, VK_API_VERSION_1_3},
    {VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME, VK_API_VERSION_1_2},
    {VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME, VK_API_VERSION_1_2},
    {VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME, VK_API_VERSION_1_3},
    {VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME, VK_API_VERSION_1_2},
};
enum { N_BASE = sizeof kBase / sizeof kBase[0] };

typedef struct {
    VkPhysicalDevice d;
    VkPhysicalDeviceProperties props;
    rsv_exts ext;
    uint32_t api, family;
    bool eds, driver;
    const char *none;
    VkPhysicalDeviceFeatures features;
} candidate;

bool rsv_format_can(VkFormat f, VkFormatFeatureFlags want) {
    VkFormatProperties p;
    vk.vkGetPhysicalDeviceFormatProperties(rsv.phys, f, &p);
    return (p.optimalTilingFeatures & want) == want;
}

static const char kNoCard[] = "no driver here offers a graphics card";

// Can the renderer use this card? false: WHY says what it lacks, as the end of a sentence.
static bool check_card(candidate *c, uint32_t instance_api, char *why, size_t n) {
    vk.vkGetPhysicalDeviceProperties(c->d, &c->props);
    c->api = c->props.apiVersion < instance_api ? c->props.apiVersion : instance_api;
    if (c->api < VK_API_VERSION_1_1) {
        snprintf(why, n, "%s has Vulkan %u.%u, older than 1.1", c->props.deviceName,
                 VK_API_VERSION_MAJOR(c->props.apiVersion), VK_API_VERSION_MINOR(c->props.apiVersion));
        return false;
    }
    vk.vkEnumerateDeviceExtensionProperties(c->d, NULL, &c->ext.n, NULL);
    c->ext.e = calloc(c->ext.n + 1u, sizeof *c->ext.e);
    if (!c->ext.e || vk.vkEnumerateDeviceExtensionProperties(c->d, NULL, &c->ext.n, c->ext.e) < 0)
        c->ext.n = 0;
    for (int i = 0; i < N_BASE; i++)
        if (!rsv_has(&c->ext, kBase[i].name) && c->api < kBase[i].core) {
            snprintf(why, n, "the driver of %s has no %s", c->props.deviceName, kBase[i].name);
            return false;
        }
    c->eds = !env_on("RS_VK_LESS") &&
             (rsv_has(&c->ext, VK_EXT_EXTENDED_DYNAMIC_STATE_EXTENSION_NAME) || c->api >= VK_API_VERSION_1_3);
    // (its second name is Khronos's, and from Vulkan 1.4 on it needs none: this asks for 1.3 at most)
    c->none = env_on("RS_VK_LESS")                                            ? NULL
              : rsv_has(&c->ext, VK_KHR_LOAD_STORE_OP_NONE_EXTENSION_NAME) ? VK_KHR_LOAD_STORE_OP_NONE_EXTENSION_NAME
              : rsv_has(&c->ext, VK_EXT_LOAD_STORE_OP_NONE_EXTENSION_NAME) ? VK_EXT_LOAD_STORE_OP_NONE_EXTENSION_NAME
                                                                              : NULL;
    c->driver = rsv_has(&c->ext, VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME) || c->api >= VK_API_VERSION_1_2;
    // (the structures of extensions the card has, or that its version took in: the others may not be asked about)
    VkPhysicalDeviceExtendedDynamicStateFeaturesEXT eds = {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT, NULL, 0};
    VkPhysicalDeviceTimelineSemaphoreFeatures ts = {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES,
        rsv_has(&c->ext, VK_EXT_EXTENDED_DYNAMIC_STATE_EXTENSION_NAME) ? &eds : NULL, 0};
    VkPhysicalDeviceSynchronization2Features s2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES, &ts,
                                                   0};
    VkPhysicalDeviceDynamicRenderingFeatures dr = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES, &s2,
                                                   0};
    VkPhysicalDeviceFeatures2 f = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &dr, {0}};
    vk.vkGetPhysicalDeviceFeatures2(c->d, &f);
    c->features = f.features;
    if (env_on("RS_VK_LESS"))
        c->features.fillModeNonSolid = VK_FALSE;
    const char *lack = !dr.dynamicRendering    ? "dynamic rendering"
                       : !s2.synchronization2  ? "synchronization2"
                       : !ts.timelineSemaphore ? "timeline semaphores"
                                               : NULL;
    if (lack) {
        snprintf(why, n, "%s can't do %s", c->props.deviceName, lack);
        return false;
    }
    if (ts.pNext && !eds.extendedDynamicState)
        c->eds = false;
    if ((lack = rsv_window_card(&c->ext))) {
        snprintf(why, n, "the driver of %s has no %s", c->props.deviceName, lack);
        return false;
    }
    VkQueueFamilyProperties q[32];
    uint32_t nq = 32, draws = 0;
    vk.vkGetPhysicalDeviceQueueFamilyProperties(c->d, &nq, q);
    for (c->family = 0; c->family < nq; c->family++) {
        bool can = q[c->family].queueFlags & VK_QUEUE_GRAPHICS_BIT;
        draws += can;
        if (can && rsv_window_family(c->d, c->family))
            break;
    }
    if (c->family == nq) {
        snprintf(why, n, draws ? "%s can't draw into this window" : "%s has no queue to draw with", c->props.deviceName);
        return false;
    }
    const VkPhysicalDeviceLimits *l = &c->props.limits;
    if (l->maxUniformBufferRange < 16384 || l->maxPerStageDescriptorSamplers < 16 || l->maxVertexInputBindings < 16 ||
        l->maxImageDimension2D < 4096) {
        snprintf(why, n, "%s is too small for the renderer", c->props.deviceName);
        return false;
    }
    return true;
}

static VKAPI_ATTR VkBool32 VKAPI_CALL on_message(VkDebugUtilsMessageSeverityFlagBitsEXT sev,
                                                 VkDebugUtilsMessageTypeFlagsEXT type,
                                                 const VkDebugUtilsMessengerCallbackDataEXT *d, void *user) {
    (void)type, (void)user;
    fprintf(stderr, "[rs-vk] validation %s: %s\n",
            sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? "error" : "warning", d->pMessage);
    return VK_FALSE;
}

static bool make_instance(char *why, size_t n) {
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)vk.vkGetInstanceProcAddr(NULL, "vkCreateInstance");
    PFN_vkEnumerateInstanceVersion version =
        (PFN_vkEnumerateInstanceVersion)vk.vkGetInstanceProcAddr(NULL, "vkEnumerateInstanceVersion");
    uint32_t v = VK_API_VERSION_1_0;
    if (!create || !version || version(&v) || v < VK_API_VERSION_1_1) {
        snprintf(why, n, "this system's Vulkan is older than 1.1");
        return false;
    }
    rsv.api = v >= VK_API_VERSION_1_3 ? VK_API_VERSION_1_3 : v;
    if (env_on("RS_VK_LESS"))
        rsv.api = VK_API_VERSION_1_1;
    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "RS Re-ARMed",
                             .pEngineName = "libRSVulkan", .apiVersion = rsv.api};
    VkInstanceCreateInfo ci = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
    static const char *const layers[] = {"VK_LAYER_KHRONOS_validation"};
    const char *exts[16];
    PFN_vkEnumerateInstanceExtensionProperties all =
        (PFN_vkEnumerateInstanceExtensionProperties)vk.vkGetInstanceProcAddr(NULL, "vkEnumerateInstanceExtensionProperties");
    rsv_exts have = {0};
    if (all && all(NULL, &have.n, NULL) >= 0 && (have.e = calloc(have.n + 1u, sizeof *have.e)))
        all(NULL, &have.n, have.e);
    bool ok = rsv_window_instance(&have, exts, &ci.enabledExtensionCount, why, n);
    free(have.e);
    if (!ok)
        return false;
    ci.ppEnabledExtensionNames = exts;
    VkDebugUtilsMessengerCreateInfoEXT dm = {VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
                                             .messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT |
                                                                VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT,
                                             .messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                                            VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT,
                                             .pfnUserCallback = on_message};
    // (with the layer's own checks of what needs a barrier: the renderer places every one itself)
    static const VkValidationFeatureEnableEXT more[] = {VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
    VkValidationFeaturesEXT vf = {VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT, &dm, 1, more, 0, NULL};
    bool validate = env_on("RS_VK_VALIDATE");
    if (validate) {
        ci.pNext = &vf;
        ci.enabledLayerCount = 1;
        ci.ppEnabledLayerNames = layers;
        exts[ci.enabledExtensionCount++] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
    }
    VkResult r = create(&ci, NULL, &rsv.instance);
    if (r) {
        if (r == VK_ERROR_INCOMPATIBLE_DRIVER)  // (the loader's answer when no Vulkan driver is installed)
            snprintf(why, n, "%s", kNoCard);
        else if (validate && r == VK_ERROR_LAYER_NOT_PRESENT)
            snprintf(why, n, "RS_VK_VALIDATE=1 needs the Khronos validation layer");
        else
            snprintf(why, n, "vkCreateInstance says %d", r);
        return false;
    }
#define X(f) vk.f = (PFN_##f)vk.vkGetInstanceProcAddr(rsv.instance, #f);
    RSV_INSTANCE_FNS(X)
#undef X
    PFN_vkCreateDebugUtilsMessengerEXT msg = validate ? (PFN_vkCreateDebugUtilsMessengerEXT)vk.vkGetInstanceProcAddr(
                                                            rsv.instance, "vkCreateDebugUtilsMessengerEXT")
                                                      : NULL;
    if (msg && !msg(rsv.instance, &dm, NULL, &messenger))
        fprintf(stderr, "[rs-vk] validation on (RS_VK_VALIDATE)\n");
    return true;
}

// RS_GRAPHICS_CARD's card. false: none is chosen
typedef struct {
    unsigned vendor, device, at[4];  // (AT: domain, bus, device, function)
    bool placed;                     // it says where the card is, for one of two alike
} chosen_card;
static bool chosen(chosen_card *c) {
    const char *e = getenv("RS_GRAPHICS_CARD");
    if (!e || sscanf(e, "%x:%x", &c->vendor, &c->device) != 2)
        return false;
    const char *at = strchr(e, '@');
    c->placed = at && sscanf(at, "@%x:%x:%x.%x", &c->at[0], &c->at[1], &c->at[2], &c->at[3]) == 4;
    return true;
}

// How well a card fits the choice: 2 it is the one, 1 one like it at another place (it was moved to another slot), 0 not
static int fits(VkPhysicalDevice d, const VkPhysicalDeviceProperties *p, const chosen_card *c) {
    if (p->vendorID != c->vendor || p->deviceID != c->device)
        return 0;
    if (!c->placed)
        return 2;
    rsv_exts ext = {0};
    vk.vkEnumerateDeviceExtensionProperties(d, NULL, &ext.n, NULL);
    ext.e = calloc(ext.n + 1u, sizeof *ext.e);
    bool tells = ext.e && vk.vkEnumerateDeviceExtensionProperties(d, NULL, &ext.n, ext.e) >= 0 &&
                 p->apiVersion >= VK_API_VERSION_1_1 && rsv.api >= VK_API_VERSION_1_1 &&
                 rsv_has(&ext, VK_EXT_PCI_BUS_INFO_EXTENSION_NAME);
    free(ext.e);
    if (!tells)
        return 1;
    VkPhysicalDevicePCIBusInfoPropertiesEXT at = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PCI_BUS_INFO_PROPERTIES_EXT};
    VkPhysicalDeviceProperties2 p2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &at, {0}};
    vk.vkGetPhysicalDeviceProperties2(d, &p2);
    return at.pciDomain == c->at[0] && at.pciBus == c->at[1] && at.pciDevice == c->at[2] && at.pciFunction == c->at[3]
               ? 2
               : 1;
}

// The player's card (RS_GRAPHICS_CARD), else the first real one the loader lists that will do; RS_VK_DEVICE picks one
// by a part of its name instead. Where the player's can't be used the answer is no, and OpenGL draws, on that card: a start
// asks for a card that is in the PC alone (rs_cards.py), so what is missing is its Vulkan.
static bool pick_card(candidate *best, char *why, size_t n) {
    VkPhysicalDevice d[16];
    uint32_t nd = 16;
    if (vk.vkEnumeratePhysicalDevices(rsv.instance, &nd, d) < 0)
        nd = 0;
    const char *want = getenv("RS_VK_DEVICE");
    if (want && !*want)
        want = NULL;
    chosen_card mine;
    bool by_choice = !want && chosen(&mine);
    int best_fit = 0;
    for (uint32_t i = 0; by_choice && i < nd; i++) {
        VkPhysicalDeviceProperties p;
        vk.vkGetPhysicalDeviceProperties(d[i], &p);
        int f = fits(d[i], &p, &mine);
        if (f > best_fit)
            best_fit = f, d[0] = d[i];
    }
    if (by_choice)
        nd = best_fit ? 1 : 0;
    if (by_choice && !best_fit)
        snprintf(why, n, "no Vulkan driver here offers the graphics card that was chosen (RS_GRAPHICS_CARD=%04x:%04x)",
                 mine.vendor, mine.device);
    else if (want && nd)
        snprintf(why, n, "no graphics card's name has \"%s\" in it (RS_VK_DEVICE)", want);
    else
        snprintf(why, n, "%s", kNoCard);
    for (uint32_t i = 0; i < nd; i++) {
        candidate c = {.d = d[i]};
        VkPhysicalDeviceProperties p;
        vk.vkGetPhysicalDeviceProperties(d[i], &p);
        if (want ? !strcasestr(p.deviceName, want) : !by_choice && p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) {
            if (!want && i == 0)
                snprintf(why, n, "there is only a software driver (%s)", p.deviceName);
            continue;
        }
        if (check_card(&c, rsv.api, why, n)) {
            *best = c;
            return true;
        }
        free(c.ext.e);
        if (want)
            break;
    }
    return false;
}

static bool make_device(candidate *c, char *why, size_t n) {
    const char *ext[24];
    uint32_t ne = 0;
    for (int i = 0; i < N_BASE; i++)
        if (rsv_has(&c->ext, kBase[i].name))
            ext[ne++] = kBase[i].name;
    if (c->eds && rsv_has(&c->ext, VK_EXT_EXTENDED_DYNAMIC_STATE_EXTENSION_NAME))
        ext[ne++] = VK_EXT_EXTENDED_DYNAMIC_STATE_EXTENSION_NAME;
    if (c->none)
        ext[ne++] = c->none;
    VkPhysicalDeviceExtendedDynamicStateFeaturesEXT eds = {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT, NULL, 1};
    VkPhysicalDeviceTimelineSemaphoreFeatures ts = {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES,
        c->eds && rsv_has(&c->ext, VK_EXT_EXTENDED_DYNAMIC_STATE_EXTENSION_NAME) ? &eds : NULL, 1};
    VkPhysicalDeviceSynchronization2Features s2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES, &ts,
                                                   1};
    VkPhysicalDeviceDynamicRenderingFeatures dr = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES, &s2,
                                                   1};
    VkPhysicalDeviceFeatures2 f = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &dr, {0}};
    f.features.samplerAnisotropy = c->features.samplerAnisotropy;
    f.features.textureCompressionBC = c->features.textureCompressionBC;
    f.features.fillModeNonSolid = c->features.fillModeNonSolid;
    float one = 1;
    VkDeviceQueueCreateInfo q = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = c->family,
                                 .queueCount = 1, .pQueuePriorities = &one};
    f.pNext = rsv_window_device(c->d, &c->ext, env_on("RS_VK_LESS"), ext, &ne, &dr);
    VkDeviceCreateInfo ci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                             &f,
                             .queueCreateInfoCount = 1,
                             .pQueueCreateInfos = &q,
                             .enabledExtensionCount = ne,
                             .ppEnabledExtensionNames = ext};
    VkResult r = vk.vkCreateDevice(c->d, &ci, NULL, &rsv.dev);
    if (r) {
        rsv.dev = VK_NULL_HANDLE;
        snprintf(why, n, "vkCreateDevice says %d on %s", r, c->props.deviceName);
        return false;
    }
    const char *miss = NULL;
#define X(f) \
    if (!(vk.f = (PFN_##f)vk.vkGetDeviceProcAddr(rsv.dev, #f))) \
        miss = #f;
    RSV_DEVICE_FNS(X)
#undef X
#define X(f, suffix) \
    if (!(vk.f = (PFN_##f)vk.vkGetDeviceProcAddr(rsv.dev, #f suffix)) && \
        !(vk.f = (PFN_##f)vk.vkGetDeviceProcAddr(rsv.dev, #f))) \
        miss = #f;
    RSV_DEVICE_FNS_EXT(X)
    if (c->eds) {
        RSV_DEVICE_FNS_EDS(X)
    }
#undef X
    if (!miss)
        miss = rsv_window_functions();
    if (miss) {
        snprintf(why, n, "the driver of %s has no %s", c->props.deviceName, miss);
        return false;
    }
    return true;
}

static void name_card(const candidate *c) {
    VkPhysicalDeviceDriverProperties dp = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 p = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, c->driver ? &dp : NULL, {0}};
    vk.vkGetPhysicalDeviceProperties2(c->d, &p);
    snprintf(rsv.name, sizeof rsv.name, "Vulkan %u.%u on %s%s%s", VK_API_VERSION_MAJOR(c->props.apiVersion),
             VK_API_VERSION_MINOR(c->props.apiVersion), c->props.deviceName, *dp.driverInfo ? ", " : "", dp.driverInfo);
}

bool rsv_host_open(char *why, size_t n) {
    static void *lib;
    if (!lib && !(lib = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL)) &&
        !(lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL))) {
        snprintf(why, n, "there is no libvulkan.so.1 on this system");
        return false;
    }
    vk.vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    if (!vk.vkGetInstanceProcAddr) {
        snprintf(why, n, "libvulkan.so.1 has no vkGetInstanceProcAddr");
        return false;
    }
    candidate c = {0};
    bool ok = make_instance(why, n) && rsv_window_surface(why, n) && pick_card(&c, why, n) && make_device(&c, why, n);
    if (ok) {
        rsv.phys = c.d;
        rsv.props = c.props;
        rsv.family = c.family;
        rsv.eds = c.eds;
        rsv.aniso = c.features.samplerAnisotropy;
        rsv.lines = c.features.fillModeNonSolid;
        rsv.none = c.none;
        vk.vkGetDeviceQueue(rsv.dev, rsv.family, 0, &rsv.queue);
        vk.vkGetPhysicalDeviceMemoryProperties(rsv.phys, &rsv.mem);
        rsv.lazy = false;
        for (uint32_t i = 0; i < rsv.mem.memoryTypeCount; i++)
            rsv.lazy |= !!(rsv.mem.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT);
        const VkFormatFeatureFlags ds = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
        rsv.depth_stencil = rsv_format_can(VK_FORMAT_D32_SFLOAT_S8_UINT, ds) ? VK_FORMAT_D32_SFLOAT_S8_UINT
                                                                             : VK_FORMAT_D24_UNORM_S8_UINT;
        const VkFormatFeatureFlags smp = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                         VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
                                         VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        // (S3TC format by format, and never by the feature textureCompressionBC, which is a promise of all seven BC
        // formats: the Raspberry Pi 5 says no to it, and samples these three)
        static const VkFormat s3tc[] = {VK_FORMAT_BC1_RGBA_UNORM_BLOCK, VK_FORMAT_BC1_RGBA_SRGB_BLOCK,
                                        VK_FORMAT_BC2_UNORM_BLOCK,      VK_FORMAT_BC2_SRGB_BLOCK,
                                        VK_FORMAT_BC3_UNORM_BLOCK,      VK_FORMAT_BC3_SRGB_BLOCK};
        rsv.bc = true;
        for (size_t i = 0; i < sizeof s3tc / sizeof *s3tc; i++)
            rsv.bc &= rsv_format_can(s3tc[i], smp);
        name_card(&c);
    }
    free(c.ext.e);
    if (!ok)
        rsv_host_close();
    return ok;
}

void rsv_host_close(void) {
    rsv_mem_close();
    if (rsv.dev) {
        vk.vkDeviceWaitIdle(rsv.dev);
        vk.vkDestroyDevice(rsv.dev, NULL);
        rsv.dev = VK_NULL_HANDLE;
    }
    if (messenger) {
        PFN_vkDestroyDebugUtilsMessengerEXT gone = (PFN_vkDestroyDebugUtilsMessengerEXT)vk.vkGetInstanceProcAddr(
            rsv.instance, "vkDestroyDebugUtilsMessengerEXT");
        if (gone)
            gone(rsv.instance, messenger, NULL);
        messenger = VK_NULL_HANDLE;
    }
    if (rsv.instance) {
        rsv_window_drop();
        vk.vkDestroyInstance(rsv.instance, NULL);
    }
    rsv.instance = VK_NULL_HANDLE;
}

// --- libRSVulkan.so's export -----------------------------------------------------------------------------
// (the generated weak stubs, as in the Metal core)
void rsmtl_unimplemented(int idx, const char *name) {
    static _Atomic unsigned char told[RS_GL_COUNT];
    if (idx >= 0 && idx < RS_GL_COUNT && !told[idx]++)
        fprintf(stderr, "[rs-vk] unimplemented %s\n", name);
}

// (what has no meaning here, or not yet: a CAMetalLayer, an output size, the shader cache made ready)
static rs_gfx_context *no_layer(void *layer, int w, int h) { return (void)layer, (void)w, (void)h, NULL; }
static void no_output_size(rs_gfx_context *c, int w, int h) { (void)c, (void)w, (void)h; }
static int no_prepare(rs_gfx_context *c, double s) { return (void)c, (void)s, 0; }
static int no_progress(rs_gfx_context *c, int *done, int *total) {
    (void)c;
    if (done)
        *done = 0;
    if (total)
        *total = 0;
    return 0;
}
static int no_flush(double s) { return (void)s, 0; }

static const rs_core_gfx kGfx = {rsmtl_gfx_create_offscreen,
                                 no_layer,
                                 rsmtl_gfx_destroy,
                                 rsmtl_gfx_make_current,
                                 rsmtl_gfx_current,
                                 rsmtl_gfx_resize,
                                 no_output_size,
                                 rsmtl_gfx_set_switch,
                                 rsmtl_gfx_present,
                                 rsmtl_gfx_lock,
                                 rsmtl_gfx_unlock,
                                 rsmtl_gfx_cgl,
                                 no_prepare,
                                 no_progress,
                                 no_flush,
                                 rsmtl_render_match,
                                 rsmtl_render_replace,
                                 rsmtl_render_hide,
                                 rsmtl_gfx_buffer_memory,
                                 rsmtl_gfx_create_window,
                                 rsmtl_gfx_window_state,
                                 rsmtl_gfx_scene_end,
                                 rsmtl_gfx_grade,
                                 rsmtl_gfx_read_shown,
                                 rsmtl_gfx_wait,
                                 rsmtl_gfx_present_texture,
                                 rsmtl_gfx_back_texture};

static void *const kGl[RS_GL_COUNT] = {
#define RS_GL_FN(ret, name, params, args) (void *)rsmtl_##name,
#define RS_GL_VOID(name, params, args) (void *)rsmtl_##name,
#include "gl_api.inc"
#undef RS_GL_FN
#undef RS_GL_VOID
};

__attribute__((visibility("default"))) const rsvk_api *rsvk_open(int version, int n_gl, char *why, size_t n) {
    static const rsvk_api api = {kGl, &kGfx, rsv_host_close};
    if (version != RSVK_VERSION || n_gl != RS_GL_COUNT) {
        snprintf(why, n, "its library is of another build");
        return NULL;
    }
    const char *last = rsm_stopped();
    if (last) {
        snprintf(why, n, "the last game drawn with it had to stop: %s", last);
        return NULL;
    }
    return rsv_host_open(why, n) ? &api : NULL;
}
