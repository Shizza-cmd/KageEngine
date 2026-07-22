/**
 * @file rhi_vulkan.c
 * @brief Vulkan RHI: device, swapchain, clear color, present.
 */

#include "kage/log.h"
#include "kage/plugin.h"
#include "kage/rhi/rhi.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include <string.h>

#define KAGE_VK_FRAMES 2u
#define KAGE_VK_MAX_IMAGES 8u
#define KAGE_VK_MAX_EXTS 64u
#define KAGE_VK_MAX_LAYERS 32u
#define KAGE_VK_MAX_DEVICES 16u
#define KAGE_VK_MAX_QUEUE_FAMILIES 32u

#define KAGE_VK_OK(r) ((r) == VK_SUCCESS || (r) == VK_INCOMPLETE)

static kage_api *g_api;
static int g_device_alive;

struct kage_rhi_device {
  VkInstance instance;
  VkPhysicalDevice physical;
  VkDevice device;
  VkQueue queue;
  uint32_t queue_family;
  int validation_enabled;
};

struct kage_rhi_swapchain {
  kage_rhi_device *device;
  SDL_Window *window;
  uint32_t width;
  uint32_t height;
  VkSurfaceKHR surface;
  VkSwapchainKHR swapchain;
  VkFormat format;
  VkColorSpaceKHR color_space;
  VkExtent2D extent;
  uint32_t image_count;
  VkImage images[KAGE_VK_MAX_IMAGES];
  VkImageView views[KAGE_VK_MAX_IMAGES];
  VkCommandPool cmd_pool;
  VkCommandBuffer cmds[KAGE_VK_FRAMES];
  VkSemaphore image_available[KAGE_VK_FRAMES];
  VkSemaphore render_finished[KAGE_VK_FRAMES];
  VkFence in_flight[KAGE_VK_FRAMES];
  uint32_t frame_index;
  uint32_t current_image;
  int acquired;
};

struct kage_rhi_cmd {
  kage_rhi_swapchain *swapchain;
  VkCommandBuffer buffer;
  uint32_t frame_index;
  int recording;
  int cleared;
};

struct kage_rhi_buffer {
  int unused;
};
struct kage_rhi_texture {
  int unused;
};
struct kage_rhi_pipeline {
  int unused;
};

static kage_rhi_device g_device;
static kage_rhi_swapchain g_swapchain;
static kage_rhi_cmd g_cmd;

static void vk_log_error(const char *msg, VkResult result) {
  if (g_api != NULL && g_api->log_write != NULL && g_api->log != NULL) {
    g_api->log_write(g_api->log, KAGE_LOG_ERROR, "rhi_vulkan: %s (VkResult=%d)",
                     msg, (int)result);
  }
}

static int has_layer(const char *name) {
  uint32_t count = 0u;
  VkLayerProperties layers[KAGE_VK_MAX_LAYERS];
  uint32_t i;
  VkResult result = vkEnumerateInstanceLayerProperties(&count, NULL);
  if (result != VK_SUCCESS) {
    return 0;
  }
  if (count > KAGE_VK_MAX_LAYERS) {
    count = KAGE_VK_MAX_LAYERS;
  }
  result = vkEnumerateInstanceLayerProperties(&count, layers);
  if (!KAGE_VK_OK(result)) {
    return 0;
  }
  for (i = 0u; i < count; ++i) {
    if (strcmp(layers[i].layerName, name) == 0) {
      return 1;
    }
  }
  return 0;
}

static int pick_queue_family(VkPhysicalDevice phys, uint32_t *out_family) {
  uint32_t count = 0u;
  VkQueueFamilyProperties props[KAGE_VK_MAX_QUEUE_FAMILIES];
  uint32_t i;
  vkGetPhysicalDeviceQueueFamilyProperties(phys, &count, NULL);
  if (count == 0u) {
    return -1;
  }
  if (count > KAGE_VK_MAX_QUEUE_FAMILIES) {
    count = KAGE_VK_MAX_QUEUE_FAMILIES;
  }
  vkGetPhysicalDeviceQueueFamilyProperties(phys, &count, props);
  for (i = 0u; i < count; ++i) {
    if ((props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0u) {
      *out_family = i;
      return 0;
    }
  }
  return -1;
}

static VkCompositeAlphaFlagBitsKHR
pick_composite_alpha(VkCompositeAlphaFlagsKHR supported) {
  const VkCompositeAlphaFlagBitsKHR prefer[] = {
      VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
      VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
      VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
      VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
  };
  uint32_t i;
  for (i = 0u; i < (uint32_t)(sizeof(prefer) / sizeof(prefer[0])); ++i) {
    if ((supported & prefer[i]) != 0u) {
      return prefer[i];
    }
  }
  return (VkCompositeAlphaFlagBitsKHR)0;
}

static void image_barrier(VkCommandBuffer cmd, VkImage image,
                          VkImageLayout old_layout, VkImageLayout new_layout,
                          VkAccessFlags src_access, VkAccessFlags dst_access,
                          VkPipelineStageFlags src_stage,
                          VkPipelineStageFlags dst_stage) {
  VkImageMemoryBarrier barrier;
  memset(&barrier, 0, sizeof(barrier));
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.oldLayout = old_layout;
  barrier.newLayout = new_layout;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = image;
  barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  barrier.subresourceRange.levelCount = 1u;
  barrier.subresourceRange.layerCount = 1u;
  barrier.srcAccessMask = src_access;
  barrier.dstAccessMask = dst_access;
  vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0u, 0u, NULL, 0u, NULL, 1u,
                       &barrier);
}

static int create_instance(const kage_rhi_device_desc *desc,
                           const char *const *layers, uint32_t layer_count) {
  VkApplicationInfo app_info;
  VkInstanceCreateInfo inst_info;
  const char *const *sdl_exts = NULL;
  uint32_t sdl_ext_count = 0u;
  VkResult result;

  if (SDL_WasInit(SDL_INIT_VIDEO) != 0u) {
    sdl_exts =
        (const char *const *)SDL_Vulkan_GetInstanceExtensions(&sdl_ext_count);
    if (sdl_exts == NULL) {
      vk_log_error("SDL_Vulkan_GetInstanceExtensions",
                   VK_ERROR_INITIALIZATION_FAILED);
      return -1;
    }
  }

  memset(&app_info, 0, sizeof(app_info));
  app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app_info.pApplicationName = desc->app_name != NULL ? desc->app_name : "kage";
  app_info.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
  app_info.pEngineName = "kage";
  app_info.engineVersion = VK_MAKE_VERSION(0, 1, 0);
  app_info.apiVersion = VK_API_VERSION_1_1;

  memset(&inst_info, 0, sizeof(inst_info));
  inst_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  inst_info.pApplicationInfo = &app_info;
  inst_info.enabledLayerCount = layer_count;
  inst_info.ppEnabledLayerNames = layer_count > 0u ? layers : NULL;
  inst_info.enabledExtensionCount = sdl_ext_count;
  inst_info.ppEnabledExtensionNames = sdl_ext_count > 0u ? sdl_exts : NULL;

  result = vkCreateInstance(&inst_info, NULL, &g_device.instance);
  if (result != VK_SUCCESS) {
    vk_log_error("vkCreateInstance", result);
    return -1;
  }
  return 0;
}

static int pick_physical_device(void) {
  VkPhysicalDevice physicals[KAGE_VK_MAX_DEVICES];
  uint32_t phys_count = 0u;
  uint32_t family = 0u;
  uint32_t i;
  VkResult result =
      vkEnumeratePhysicalDevices(g_device.instance, &phys_count, NULL);
  if (result != VK_SUCCESS || phys_count == 0u) {
    vk_log_error("no physical devices", result);
    return -1;
  }
  if (phys_count > KAGE_VK_MAX_DEVICES) {
    phys_count = KAGE_VK_MAX_DEVICES;
  }
  result =
      vkEnumeratePhysicalDevices(g_device.instance, &phys_count, physicals);
  if (!KAGE_VK_OK(result)) {
    vk_log_error("vkEnumeratePhysicalDevices", result);
    return -1;
  }
  g_device.physical = VK_NULL_HANDLE;
  for (i = 0u; i < phys_count; ++i) {
    if (pick_queue_family(physicals[i], &family) == 0) {
      g_device.physical = physicals[i];
      g_device.queue_family = family;
      return 0;
    }
  }
  vk_log_error("no graphics queue family", VK_ERROR_INITIALIZATION_FAILED);
  return -1;
}

static int create_logical_device(const char *const *layers,
                                 uint32_t layer_count) {
  float queue_priority = 1.0f;
  VkDeviceQueueCreateInfo queue_info;
  VkDeviceCreateInfo device_info;
  const char *device_exts[1];
  VkResult result;

  memset(&queue_info, 0, sizeof(queue_info));
  queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
  queue_info.queueFamilyIndex = g_device.queue_family;
  queue_info.queueCount = 1u;
  queue_info.pQueuePriorities = &queue_priority;

  device_exts[0] = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
  memset(&device_info, 0, sizeof(device_info));
  device_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
  device_info.queueCreateInfoCount = 1u;
  device_info.pQueueCreateInfos = &queue_info;
  device_info.enabledExtensionCount = 1u;
  device_info.ppEnabledExtensionNames = device_exts;
  if (layer_count > 0u) {
    device_info.enabledLayerCount = layer_count;
    device_info.ppEnabledLayerNames = layers;
  }

  result =
      vkCreateDevice(g_device.physical, &device_info, NULL, &g_device.device);
  if (result != VK_SUCCESS) {
    vk_log_error("vkCreateDevice", result);
    return -1;
  }
  vkGetDeviceQueue(g_device.device, g_device.queue_family, 0u, &g_device.queue);
  return 0;
}

static int vk_device_create(const kage_rhi_device_desc *desc,
                            kage_rhi_device **out_device) {
  const char *layers[1];
  uint32_t layer_count = 0u;

  if (desc == NULL || out_device == NULL || g_device_alive) {
    return -1;
  }
  memset(&g_device, 0, sizeof(g_device));

  if (desc->enable_validation != 0u) {
    if (!has_layer("VK_LAYER_KHRONOS_validation")) {
      vk_log_error("validation layer requested but missing",
                   VK_ERROR_LAYER_NOT_PRESENT);
      return -1;
    }
    layers[0] = "VK_LAYER_KHRONOS_validation";
    layer_count = 1u;
    g_device.validation_enabled = 1;
  }

  if (create_instance(desc, layers, layer_count) != 0) {
    return -1;
  }
  if (pick_physical_device() != 0) {
    vkDestroyInstance(g_device.instance, NULL);
    memset(&g_device, 0, sizeof(g_device));
    return -1;
  }
  if (create_logical_device(layers, layer_count) != 0) {
    vkDestroyInstance(g_device.instance, NULL);
    memset(&g_device, 0, sizeof(g_device));
    return -1;
  }

  g_device_alive = 1;
  *out_device = &g_device;
  if (g_api != NULL && g_api->log_write != NULL && g_api->log != NULL) {
    g_api->log_write(g_api->log, KAGE_LOG_INFO, "rhi_vulkan: device ready");
  }
  return 0;
}

static void destroy_swapchain_chain(kage_rhi_swapchain *sc,
                                    int destroy_surface) {
  uint32_t i;
  if (sc == NULL || sc->device == NULL ||
      sc->device->device == VK_NULL_HANDLE) {
    return;
  }
  vkDeviceWaitIdle(sc->device->device);
  for (i = 0u; i < KAGE_VK_FRAMES; ++i) {
    if (sc->in_flight[i] != VK_NULL_HANDLE) {
      vkDestroyFence(sc->device->device, sc->in_flight[i], NULL);
      sc->in_flight[i] = VK_NULL_HANDLE;
    }
    if (sc->render_finished[i] != VK_NULL_HANDLE) {
      vkDestroySemaphore(sc->device->device, sc->render_finished[i], NULL);
      sc->render_finished[i] = VK_NULL_HANDLE;
    }
    if (sc->image_available[i] != VK_NULL_HANDLE) {
      vkDestroySemaphore(sc->device->device, sc->image_available[i], NULL);
      sc->image_available[i] = VK_NULL_HANDLE;
    }
  }
  if (sc->cmd_pool != VK_NULL_HANDLE) {
    vkDestroyCommandPool(sc->device->device, sc->cmd_pool, NULL);
    sc->cmd_pool = VK_NULL_HANDLE;
  }
  for (i = 0u; i < sc->image_count && i < KAGE_VK_MAX_IMAGES; ++i) {
    if (sc->views[i] != VK_NULL_HANDLE) {
      vkDestroyImageView(sc->device->device, sc->views[i], NULL);
      sc->views[i] = VK_NULL_HANDLE;
    }
  }
  if (sc->swapchain != VK_NULL_HANDLE) {
    vkDestroySwapchainKHR(sc->device->device, sc->swapchain, NULL);
    sc->swapchain = VK_NULL_HANDLE;
  }
  if (destroy_surface && sc->surface != VK_NULL_HANDLE) {
    vkDestroySurfaceKHR(sc->device->instance, sc->surface, NULL);
    sc->surface = VK_NULL_HANDLE;
  }
  sc->image_count = 0u;
  sc->acquired = 0;
}

static void destroy_swapchain_resources(kage_rhi_swapchain *sc) {
  destroy_swapchain_chain(sc, 1);
}

static void vk_device_destroy(kage_rhi_device *device) {
  if (device == NULL || device != &g_device || !g_device_alive) {
    return;
  }
  if (g_swapchain.device == device) {
    destroy_swapchain_resources(&g_swapchain);
    memset(&g_swapchain, 0, sizeof(g_swapchain));
  }
  if (device->device != VK_NULL_HANDLE) {
    vkDeviceWaitIdle(device->device);
    vkDestroyDevice(device->device, NULL);
  }
  if (device->instance != VK_NULL_HANDLE) {
    vkDestroyInstance(device->instance, NULL);
  }
  memset(&g_device, 0, sizeof(g_device));
  g_device_alive = 0;
  memset(&g_cmd, 0, sizeof(g_cmd));
}

static int choose_surface_format(VkPhysicalDevice phys, VkSurfaceKHR surface,
                                 VkSurfaceFormatKHR *out_format) {
  uint32_t count = 0u;
  VkSurfaceFormatKHR formats[16];
  uint32_t i;
  VkResult result =
      vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &count, NULL);
  if (result != VK_SUCCESS || count == 0u) {
    return -1;
  }
  if (count > 16u) {
    count = 16u;
  }
  result = vkGetPhysicalDeviceSurfaceFormatsKHR(phys, surface, &count, formats);
  if (!KAGE_VK_OK(result)) {
    return -1;
  }
  for (i = 0u; i < count; ++i) {
    if (formats[i].format == VK_FORMAT_B8G8R8A8_UNORM ||
        formats[i].format == VK_FORMAT_B8G8R8A8_SRGB) {
      *out_format = formats[i];
      return 0;
    }
  }
  *out_format = formats[0];
  return 0;
}

static int create_swapchain_images(kage_rhi_swapchain *sc) {
  uint32_t i;
  VkResult result = vkGetSwapchainImagesKHR(sc->device->device, sc->swapchain,
                                            &sc->image_count, NULL);
  if (result != VK_SUCCESS || sc->image_count == 0u) {
    vk_log_error("get swapchain images", result);
    return -1;
  }
  if (sc->image_count > KAGE_VK_MAX_IMAGES) {
    vk_log_error("swapchain image count exceeds KAGE_VK_MAX_IMAGES",
                 VK_ERROR_INITIALIZATION_FAILED);
    return -1;
  }
  result = vkGetSwapchainImagesKHR(sc->device->device, sc->swapchain,
                                   &sc->image_count, sc->images);
  if (!KAGE_VK_OK(result)) {
    vk_log_error("get swapchain images data", result);
    return -1;
  }
  for (i = 0u; i < sc->image_count; ++i) {
    VkImageViewCreateInfo view_info;
    memset(&view_info, 0, sizeof(view_info));
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = sc->images[i];
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = sc->format;
    view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    view_info.subresourceRange.levelCount = 1u;
    view_info.subresourceRange.layerCount = 1u;
    result =
        vkCreateImageView(sc->device->device, &view_info, NULL, &sc->views[i]);
    if (result != VK_SUCCESS) {
      uint32_t j;
      vk_log_error("vkCreateImageView", result);
      for (j = 0u; j < i; ++j) {
        vkDestroyImageView(sc->device->device, sc->views[j], NULL);
        sc->views[j] = VK_NULL_HANDLE;
      }
      return -1;
    }
  }
  return 0;
}

static int create_frame_sync(kage_rhi_swapchain *sc) {
  VkCommandPoolCreateInfo pool_info;
  VkCommandBufferAllocateInfo alloc_info;
  VkSemaphoreCreateInfo sem_info;
  VkFenceCreateInfo fence_info;
  uint32_t i;
  VkResult result;

  memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pool_info.queueFamilyIndex = sc->device->queue_family;
  result =
      vkCreateCommandPool(sc->device->device, &pool_info, NULL, &sc->cmd_pool);
  if (result != VK_SUCCESS) {
    vk_log_error("vkCreateCommandPool", result);
    return -1;
  }

  memset(&alloc_info, 0, sizeof(alloc_info));
  alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  alloc_info.commandPool = sc->cmd_pool;
  alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  alloc_info.commandBufferCount = KAGE_VK_FRAMES;
  result = vkAllocateCommandBuffers(sc->device->device, &alloc_info, sc->cmds);
  if (result != VK_SUCCESS) {
    vk_log_error("vkAllocateCommandBuffers", result);
    return -1;
  }

  memset(&sem_info, 0, sizeof(sem_info));
  sem_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
  memset(&fence_info, 0, sizeof(fence_info));
  fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
  for (i = 0u; i < KAGE_VK_FRAMES; ++i) {
    if (vkCreateSemaphore(sc->device->device, &sem_info, NULL,
                          &sc->image_available[i]) != VK_SUCCESS ||
        vkCreateSemaphore(sc->device->device, &sem_info, NULL,
                          &sc->render_finished[i]) != VK_SUCCESS ||
        vkCreateFence(sc->device->device, &fence_info, NULL,
                      &sc->in_flight[i]) != VK_SUCCESS) {
      vk_log_error("create sync objects", VK_ERROR_INITIALIZATION_FAILED);
      return -1;
    }
  }
  return 0;
}

static int query_swapchain_extent(kage_rhi_swapchain *sc, VkExtent2D *out,
                                  VkSurfaceCapabilitiesKHR *out_caps) {
  VkSurfaceCapabilitiesKHR caps;
  VkResult result;

  if (sc == NULL || sc->device == NULL || out == NULL) {
    return -1;
  }
  result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(sc->device->physical,
                                                     sc->surface, &caps);
  if (result != VK_SUCCESS) {
    vk_log_error("surface capabilities", result);
    return -1;
  }
  if (caps.currentExtent.width != UINT32_MAX) {
    *out = caps.currentExtent;
  } else {
    out->width = sc->width;
    out->height = sc->height;
  }
  if (out_caps != NULL) {
    *out_caps = caps;
  }
  return 0;
}

static void destroy_swapchain_images_only(kage_rhi_swapchain *sc) {
  uint32_t i;
  if (sc == NULL || sc->device == NULL ||
      sc->device->device == VK_NULL_HANDLE) {
    return;
  }
  for (i = 0u; i < sc->image_count && i < KAGE_VK_MAX_IMAGES; ++i) {
    if (sc->views[i] != VK_NULL_HANDLE) {
      vkDestroyImageView(sc->device->device, sc->views[i], NULL);
      sc->views[i] = VK_NULL_HANDLE;
    }
  }
  if (sc->swapchain != VK_NULL_HANDLE) {
    vkDestroySwapchainKHR(sc->device->device, sc->swapchain, NULL);
    sc->swapchain = VK_NULL_HANDLE;
  }
  sc->image_count = 0u;
  sc->acquired = 0;
}

static int create_swapchain_objects(kage_rhi_swapchain *sc) {
  VkSurfaceCapabilitiesKHR caps;
  VkSurfaceFormatKHR format;
  VkSwapchainCreateInfoKHR sc_info;
  VkCompositeAlphaFlagBitsKHR composite;
  uint32_t image_count = 0u;
  VkResult result;

  if (choose_surface_format(sc->device->physical, sc->surface, &format) != 0) {
    vk_log_error("no surface format", VK_ERROR_INITIALIZATION_FAILED);
    return -1;
  }
  sc->format = format.format;
  sc->color_space = format.colorSpace;

  if (query_swapchain_extent(sc, &sc->extent, &caps) != 0) {
    return -1;
  }
  if (sc->extent.width == 0u || sc->extent.height == 0u) {
    vk_log_error("swapchain extent is zero", VK_ERROR_INITIALIZATION_FAILED);
    return -1;
  }

  composite = pick_composite_alpha(caps.supportedCompositeAlpha);
  if (composite == 0) {
    vk_log_error("no composite alpha", VK_ERROR_INITIALIZATION_FAILED);
    return -1;
  }

  image_count = caps.minImageCount + 1u;
  if (caps.maxImageCount > 0u && image_count > caps.maxImageCount) {
    image_count = caps.maxImageCount;
  }
  if (image_count > KAGE_VK_MAX_IMAGES) {
    image_count = KAGE_VK_MAX_IMAGES;
  }

  memset(&sc_info, 0, sizeof(sc_info));
  sc_info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
  sc_info.surface = sc->surface;
  sc_info.minImageCount = image_count;
  sc_info.imageFormat = sc->format;
  sc_info.imageColorSpace = sc->color_space;
  sc_info.imageExtent = sc->extent;
  sc_info.imageArrayLayers = 1u;
  sc_info.imageUsage =
      VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  sc_info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
  sc_info.preTransform = caps.currentTransform;
  sc_info.compositeAlpha = composite;
  sc_info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
  sc_info.clipped = VK_TRUE;
  sc_info.oldSwapchain = VK_NULL_HANDLE;

  result =
      vkCreateSwapchainKHR(sc->device->device, &sc_info, NULL, &sc->swapchain);
  if (result != VK_SUCCESS) {
    vk_log_error("vkCreateSwapchainKHR", result);
    return -1;
  }
  if (create_swapchain_images(sc) != 0) {
    destroy_swapchain_images_only(sc);
    return -1;
  }
  return 0;
}

/**
 * Пересоздание swapchain. Surface всегда сохраняется.
 * hard=1 — после acquire с «живым» binary-semaphore: сносим sync и создаём заново.
 * hard=0 — OUT_OF_DATE / minimize: семафоры в валидном состоянии, только images.
 * Returns: 0 ok, 1 deferred (extent 0), -1 error (состояние чистое: swapchain NULL).
 */
static int recreate_swapchain(kage_rhi_swapchain *sc, int hard) {
  VkExtent2D extent;
  if (sc == NULL || sc->device == NULL || sc->surface == VK_NULL_HANDLE) {
    return -1;
  }
  memset(&g_cmd, 0, sizeof(g_cmd));
  sc->acquired = 0;

  if (hard) {
    destroy_swapchain_chain(sc, 0);
  } else {
    vkDeviceWaitIdle(sc->device->device);
    destroy_swapchain_images_only(sc);
  }

  if (query_swapchain_extent(sc, &extent, NULL) != 0) {
    return -1;
  }
  if (extent.width == 0u || extent.height == 0u) {
    return 1;
  }
  sc->extent = extent;
  sc->width = extent.width;
  sc->height = extent.height;

  if (hard || sc->cmd_pool == VK_NULL_HANDLE) {
    if (create_frame_sync(sc) != 0) {
      destroy_swapchain_chain(sc, 0);
      return -1;
    }
  }
  if (create_swapchain_objects(sc) != 0) {
    destroy_swapchain_images_only(sc);
    return -1;
  }
  return 0;
}

/** Сброс после неудачного кадра с уже acquired image. */
static void reset_after_acquire(kage_rhi_swapchain *sc) {
  (void)recreate_swapchain(sc, 1);
}

static int vk_swapchain_create(kage_rhi_device *device, void *window_handle,
                               uint32_t width, uint32_t height,
                               kage_rhi_swapchain **out_swapchain) {
  SDL_Window *sdl_window;
  VkBool32 present_support = VK_FALSE;
  VkResult result;

  if (device == NULL || device != &g_device || !g_device_alive ||
      window_handle == NULL || width == 0u || height == 0u ||
      out_swapchain == NULL || g_swapchain.swapchain != VK_NULL_HANDLE) {
    return -1;
  }

  sdl_window = (SDL_Window *)window_handle;
  memset(&g_swapchain, 0, sizeof(g_swapchain));
  g_swapchain.device = device;
  g_swapchain.window = sdl_window;
  g_swapchain.width = width;
  g_swapchain.height = height;
  g_swapchain.extent.width = width;
  g_swapchain.extent.height = height;

  if (!SDL_Vulkan_CreateSurface(sdl_window, device->instance, NULL,
                                &g_swapchain.surface)) {
    vk_log_error("SDL_Vulkan_CreateSurface", VK_ERROR_INITIALIZATION_FAILED);
    memset(&g_swapchain, 0, sizeof(g_swapchain));
    return -1;
  }

  result = vkGetPhysicalDeviceSurfaceSupportKHR(
      device->physical, device->queue_family, g_swapchain.surface,
      &present_support);
  if (result != VK_SUCCESS || present_support != VK_TRUE) {
    vk_log_error("surface present not supported", result);
    destroy_swapchain_resources(&g_swapchain);
    memset(&g_swapchain, 0, sizeof(g_swapchain));
    return -1;
  }

  if (create_swapchain_objects(&g_swapchain) != 0 ||
      create_frame_sync(&g_swapchain) != 0) {
    destroy_swapchain_resources(&g_swapchain);
    memset(&g_swapchain, 0, sizeof(g_swapchain));
    return -1;
  }

  *out_swapchain = &g_swapchain;
  return 0;
}

static void vk_swapchain_destroy(kage_rhi_swapchain *swapchain) {
  if (swapchain == NULL || swapchain != &g_swapchain) {
    return;
  }
  destroy_swapchain_resources(swapchain);
  memset(&g_swapchain, 0, sizeof(g_swapchain));
  memset(&g_cmd, 0, sizeof(g_cmd));
}

static int cmd_begin_acquire(kage_rhi_device *device, kage_rhi_swapchain *sc,
                             uint32_t frame) {
  VkResult result;
  VkCommandBufferBeginInfo begin_info;

  if (sc->swapchain == VK_NULL_HANDLE) {
    return 1;
  }

  result = vkWaitForFences(device->device, 1u, &sc->in_flight[frame], VK_TRUE,
                           UINT64_MAX);
  if (result != VK_SUCCESS) {
    vk_log_error("vkWaitForFences", result);
    return -1;
  }

  result = vkAcquireNextImageKHR(device->device, sc->swapchain, UINT64_MAX,
                                 sc->image_available[frame], VK_NULL_HANDLE,
                                 &sc->current_image);
  if (result == VK_ERROR_OUT_OF_DATE_KHR) {
    return 1;
  }
  if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
    vk_log_error("vkAcquireNextImageKHR", result);
    return -1;
  }
  if (sc->current_image >= sc->image_count) {
    reset_after_acquire(sc);
    return -1;
  }
  sc->acquired = 1;

  /* ResetFences — только перед QueueSubmit в cmd_end_submit. */
  result = vkResetCommandBuffer(sc->cmds[frame], 0u);
  if (result != VK_SUCCESS) {
    vk_log_error("vkResetCommandBuffer", result);
    reset_after_acquire(sc);
    return -1;
  }

  memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  result = vkBeginCommandBuffer(sc->cmds[frame], &begin_info);
  if (result != VK_SUCCESS) {
    vk_log_error("vkBeginCommandBuffer", result);
    reset_after_acquire(sc);
    return -1;
  }

  g_cmd.swapchain = sc;
  g_cmd.buffer = sc->cmds[frame];
  g_cmd.frame_index = frame;
  g_cmd.recording = 1;
  g_cmd.cleared = 0;
  return 0;
}

static int vk_cmd_begin(kage_rhi_device *device, kage_rhi_swapchain *swapchain,
                        kage_rhi_cmd **out_cmd) {
  uint32_t frame;
  int rc;
  int rrc;

  if (device == NULL || swapchain == NULL || swapchain != &g_swapchain ||
      out_cmd == NULL || g_cmd.recording) {
    return -1;
  }

  frame = swapchain->frame_index % KAGE_VK_FRAMES;

  if (swapchain->swapchain == VK_NULL_HANDLE) {
    rrc = recreate_swapchain(swapchain, swapchain->cmd_pool == VK_NULL_HANDLE);
    if (rrc == 1) {
      return 1;
    }
    if (rrc != 0) {
      return -1;
    }
  }

  rc = cmd_begin_acquire(device, swapchain, frame);
  if (rc == 1) {
    rrc = recreate_swapchain(swapchain, 0);
    if (rrc == 1) {
      return 1;
    }
    if (rrc != 0) {
      return -1;
    }
    rc = cmd_begin_acquire(device, swapchain, frame);
  }
  if (rc == 1) {
    return 1;
  }
  if (rc != 0) {
    return -1;
  }
  *out_cmd = &g_cmd;
  return 0;
}

static int vk_cmd_clear(kage_rhi_cmd *cmd, const kage_rhi_clear *color) {
  VkClearColorValue clear_color;
  VkImageSubresourceRange range;
  kage_rhi_swapchain *sc;

  if (cmd == NULL || cmd != &g_cmd || !g_cmd.recording || color == NULL ||
      g_cmd.swapchain == NULL) {
    return -1;
  }
  sc = g_cmd.swapchain;
  if (sc->current_image >= sc->image_count) {
    reset_after_acquire(sc);
    return -1;
  }

  image_barrier(
      g_cmd.buffer, sc->images[sc->current_image], VK_IMAGE_LAYOUT_UNDEFINED,
      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0u, VK_ACCESS_TRANSFER_WRITE_BIT,
      VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);

  clear_color.float32[0] = color->r;
  clear_color.float32[1] = color->g;
  clear_color.float32[2] = color->b;
  clear_color.float32[3] = color->a;
  memset(&range, 0, sizeof(range));
  range.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  range.levelCount = 1u;
  range.layerCount = 1u;
  vkCmdClearColorImage(g_cmd.buffer, sc->images[sc->current_image],
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clear_color, 1u,
                       &range);

  image_barrier(g_cmd.buffer, sc->images[sc->current_image],
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT,
                0u, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
  g_cmd.cleared = 1;
  return 0;
}

static int vk_cmd_end_submit(kage_rhi_cmd *cmd) {
  kage_rhi_swapchain *sc;
  kage_rhi_device *device;
  VkSubmitInfo submit_info;
  VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
  uint32_t frame;
  VkResult result;

  if (cmd == NULL || cmd != &g_cmd || !g_cmd.recording ||
      g_cmd.swapchain == NULL || !g_cmd.cleared) {
    if (cmd == &g_cmd && g_cmd.swapchain != NULL && g_cmd.swapchain->acquired) {
      reset_after_acquire(g_cmd.swapchain);
    }
    return -1;
  }
  sc = g_cmd.swapchain;
  device = sc->device;
  frame = g_cmd.frame_index;

  result = vkEndCommandBuffer(g_cmd.buffer);
  if (result != VK_SUCCESS) {
    vk_log_error("vkEndCommandBuffer", result);
    reset_after_acquire(sc);
    return -1;
  }

  result = vkResetFences(device->device, 1u, &sc->in_flight[frame]);
  if (result != VK_SUCCESS) {
    vk_log_error("vkResetFences", result);
    reset_after_acquire(sc);
    return -1;
  }

  memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.waitSemaphoreCount = 1u;
  submit_info.pWaitSemaphores = &sc->image_available[frame];
  submit_info.pWaitDstStageMask = &wait_stage;
  submit_info.commandBufferCount = 1u;
  submit_info.pCommandBuffers = &g_cmd.buffer;
  submit_info.signalSemaphoreCount = 1u;
  submit_info.pSignalSemaphores = &sc->render_finished[frame];

  result = vkQueueSubmit(device->queue, 1u, &submit_info, sc->in_flight[frame]);
  if (result != VK_SUCCESS) {
    vk_log_error("vkQueueSubmit", result);
    reset_after_acquire(sc);
    return -1;
  }

  g_cmd.recording = 0;
  return 0;
}

static int vk_swapchain_present(kage_rhi_swapchain *swapchain) {
  VkPresentInfoKHR present_info;
  VkResult result;
  uint32_t frame;
  int rrc;

  if (swapchain == NULL || swapchain != &g_swapchain || !swapchain->acquired ||
      swapchain->device == NULL || swapchain->swapchain == VK_NULL_HANDLE) {
    return -1;
  }

  frame = swapchain->frame_index % KAGE_VK_FRAMES;
  memset(&present_info, 0, sizeof(present_info));
  present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
  present_info.waitSemaphoreCount = 1u;
  present_info.pWaitSemaphores = &swapchain->render_finished[frame];
  present_info.swapchainCount = 1u;
  present_info.pSwapchains = &swapchain->swapchain;
  present_info.pImageIndices = &swapchain->current_image;

  result = vkQueuePresentKHR(swapchain->device->queue, &present_info);
  if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
    swapchain->acquired = 0;
    swapchain->frame_index = (swapchain->frame_index + 1u) % KAGE_VK_FRAMES;
    rrc = recreate_swapchain(swapchain, 0);
    if (rrc < 0) {
      return -1;
    }
    return 0;
  }
  if (result != VK_SUCCESS) {
    vk_log_error("vkQueuePresentKHR", result);
    reset_after_acquire(swapchain);
    return -1;
  }

  swapchain->frame_index = (swapchain->frame_index + 1u) % KAGE_VK_FRAMES;
  swapchain->acquired = 0;
  return 0;
}

static int vk_stub_any(void) {
  return -1;
}
static void vk_stub_nop(void) {}

static int vk_stub_buffer_create(kage_rhi_device *device, size_t size,
                                 uint32_t usage, kage_rhi_buffer **out_buffer) {
  (void)device;
  (void)size;
  (void)usage;
  (void)out_buffer;
  return vk_stub_any();
}

static void vk_stub_buffer_destroy(kage_rhi_buffer *buffer) {
  (void)buffer;
  vk_stub_nop();
}

static int vk_stub_texture_create(kage_rhi_device *device, uint32_t width,
                                  uint32_t height, uint32_t format,
                                  kage_rhi_texture **out_texture) {
  (void)device;
  (void)width;
  (void)height;
  (void)format;
  (void)out_texture;
  return vk_stub_any();
}

static void vk_stub_texture_destroy(kage_rhi_texture *texture) {
  (void)texture;
  vk_stub_nop();
}

static int vk_stub_pipeline_create(kage_rhi_device *device, const void *desc,
                                   kage_rhi_pipeline **out_pipeline) {
  (void)device;
  (void)desc;
  (void)out_pipeline;
  return vk_stub_any();
}

static void vk_stub_pipeline_destroy(kage_rhi_pipeline *pipeline) {
  (void)pipeline;
  vk_stub_nop();
}

static const kage_rhi_vtable g_vk_vtable = {
    .device_create = vk_device_create,
    .device_destroy = vk_device_destroy,
    .swapchain_create = vk_swapchain_create,
    .swapchain_destroy = vk_swapchain_destroy,
    .swapchain_present = vk_swapchain_present,
    .cmd_begin = vk_cmd_begin,
    .cmd_clear = vk_cmd_clear,
    .cmd_end_submit = vk_cmd_end_submit,
    .buffer_create = vk_stub_buffer_create,
    .buffer_destroy = vk_stub_buffer_destroy,
    .texture_create = vk_stub_texture_create,
    .texture_destroy = vk_stub_texture_destroy,
    .pipeline_create = vk_stub_pipeline_create,
    .pipeline_destroy = vk_stub_pipeline_destroy,
};

static int rhi_vulkan_init(kage_api *api) {
  if (api == NULL || api->rhi != NULL) {
    return -1;
  }
  g_api = api;
  g_device_alive = 0;
  memset(&g_device, 0, sizeof(g_device));
  memset(&g_swapchain, 0, sizeof(g_swapchain));
  memset(&g_cmd, 0, sizeof(g_cmd));
  api->rhi = &g_vk_vtable;
  if (api->log_write != NULL && api->log != NULL) {
    api->log_write(api->log, KAGE_LOG_INFO, "rhi_vulkan: init ok");
  }
  return 0;
}

static void rhi_vulkan_shutdown(void) {
  if (g_device_alive) {
    vk_device_destroy(&g_device);
  }
  if (g_api != NULL) {
    if (g_api->rhi == &g_vk_vtable) {
      g_api->rhi = NULL;
    }
    if (g_api->log_write != NULL && g_api->log != NULL) {
      g_api->log_write(g_api->log, KAGE_LOG_INFO, "rhi_vulkan: shutdown");
    }
  }
  g_api = NULL;
}

static const kage_plugin_desc g_rhi_vulkan_desc = {
    .abi_version = KAGE_ABI_VERSION,
    .name = "rhi_vulkan",
    .init = rhi_vulkan_init,
    .tick = NULL,
    .shutdown = rhi_vulkan_shutdown,
};

__attribute__((visibility("default"))) const kage_plugin_desc *
kage_plugin_entry(void) {
  return &g_rhi_vulkan_desc;
}
