/**
 * @file imgui_layer.cpp
 * @brief ImGui SDL3+Vulkan overlay.
 */

#include "imgui_layer.h"

#include "kage/rhi/rhi_vulkan_native.h"

#include <SDL3/SDL.h>

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_vulkan.h"

#include <cstdio>
#include <cstring>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

struct kage_imgui_layer {
  VkDescriptorPool pool;
  int initialized;
};

typedef VkInstance (*fn_instance)(kage_rhi_device *);
typedef VkPhysicalDevice (*fn_physical)(kage_rhi_device *);
typedef VkDevice (*fn_device)(kage_rhi_device *);
typedef VkQueue (*fn_queue)(kage_rhi_device *);
typedef uint32_t (*fn_qf)(kage_rhi_device *);
typedef VkRenderPass (*fn_rp)(kage_rhi_swapchain *);
typedef VkCommandBuffer (*fn_cmd)(kage_rhi_cmd *);
typedef VkExtent2D (*fn_extent)(kage_rhi_swapchain *);

struct vk_native_fns {
  fn_instance instance;
  fn_physical physical;
  fn_device device;
  fn_queue queue;
  fn_qf queue_family;
  fn_rp render_pass;
  fn_cmd cmd_buffer;
  fn_extent extent;
};

static void *load_plugin_handle(const char *path) {
#if defined(_WIN32)
  return (void *)LoadLibraryA(path);
#else
  void *h = dlopen(path, RTLD_NOLOAD | RTLD_NOW);
  if (h == nullptr) {
    h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  }
  return h;
#endif
}

static void *load_sym(void *handle, const char *name) {
#if defined(_WIN32)
  return (void *)GetProcAddress((HMODULE)handle, name);
#else
  return dlsym(handle, name);
#endif
}

static int load_native(const char *plugin_path, vk_native_fns *out) {
  void *handle = load_plugin_handle(plugin_path);
  if (handle == nullptr) {
    std::fprintf(stderr, "imgui: cannot open plugin %s\n", plugin_path);
    return -1;
  }
  out->instance = (fn_instance)load_sym(handle, "kage_rhi_vk_instance");
  out->physical = (fn_physical)load_sym(handle, "kage_rhi_vk_physical");
  out->device = (fn_device)load_sym(handle, "kage_rhi_vk_device_handle");
  out->queue = (fn_queue)load_sym(handle, "kage_rhi_vk_queue");
  out->queue_family = (fn_qf)load_sym(handle, "kage_rhi_vk_queue_family");
  out->render_pass = (fn_rp)load_sym(handle, "kage_rhi_vk_render_pass");
  out->cmd_buffer = (fn_cmd)load_sym(handle, "kage_rhi_vk_cmd_buffer");
  out->extent = (fn_extent)load_sym(handle, "kage_rhi_vk_extent");
  if (out->instance == nullptr || out->device == nullptr ||
      out->render_pass == nullptr || out->cmd_buffer == nullptr) {
    std::fprintf(stderr, "imgui: native symbols missing\n");
    return -1;
  }
  return 0;
}

static vk_native_fns g_native{};
static kage_rhi_device *g_device = nullptr;
static kage_rhi_swapchain *g_sc = nullptr;

kage_imgui_layer *kage_imgui_create(void *sdl_window, kage_rhi_device *device,
                                    kage_rhi_swapchain *swapchain,
                                    const char *plugin_path) {
  if (sdl_window == nullptr || device == nullptr || swapchain == nullptr ||
      plugin_path == nullptr) {
    return nullptr;
  }
  if (load_native(plugin_path, &g_native) != 0) {
    return nullptr;
  }

  VkDevice vkdev = g_native.device(device);
  VkInstance inst = g_native.instance(device);
  VkPhysicalDevice phys = g_native.physical(device);
  VkQueue queue = g_native.queue(device);
  uint32_t qf = g_native.queue_family(device);
  VkRenderPass rp = g_native.render_pass(swapchain);
  if (vkdev == VK_NULL_HANDLE || rp == VK_NULL_HANDLE) {
    return nullptr;
  }

  auto *layer = new kage_imgui_layer{};
  VkDescriptorPoolSize pool_sizes[] = {
      {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64},
  };
  VkDescriptorPoolCreateInfo pool_info{};
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
  pool_info.maxSets = 64;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = pool_sizes;
  if (vkCreateDescriptorPool(vkdev, &pool_info, nullptr, &layer->pool) !=
      VK_SUCCESS) {
    delete layer;
    return nullptr;
  }

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui::StyleColorsDark();
  ImGui_ImplSDL3_InitForVulkan((SDL_Window *)sdl_window);

  ImGui_ImplVulkan_InitInfo init{};
  init.Instance = inst;
  init.PhysicalDevice = phys;
  init.Device = vkdev;
  init.QueueFamily = qf;
  init.Queue = queue;
  init.DescriptorPool = layer->pool;
  init.MinImageCount = 2;
  init.ImageCount = 2;
  init.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
  init.RenderPass = rp;
  if (!ImGui_ImplVulkan_Init(&init)) {
    vkDestroyDescriptorPool(vkdev, layer->pool, nullptr);
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    delete layer;
    return nullptr;
  }

  g_device = device;
  g_sc = swapchain;
  layer->initialized = 1;
  return layer;
}

void kage_imgui_destroy(kage_imgui_layer *layer) {
  if (layer == nullptr) {
    return;
  }
  if (layer->initialized && g_native.device != nullptr && g_device != nullptr) {
    VkDevice vkdev = g_native.device(g_device);
    vkDeviceWaitIdle(vkdev);
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    if (layer->pool != VK_NULL_HANDLE) {
      vkDestroyDescriptorPool(vkdev, layer->pool, nullptr);
    }
  }
  delete layer;
  g_device = nullptr;
  g_sc = nullptr;
}

void kage_imgui_process_event(kage_imgui_layer *layer, const void *sdl_event) {
  if (layer == nullptr || !layer->initialized || sdl_event == nullptr) {
    return;
  }
  ImGui_ImplSDL3_ProcessEvent((const SDL_Event *)sdl_event);
}

int kage_imgui_render(kage_imgui_layer *layer, kage_rhi_cmd *cmd, float dt,
                      kage_rhi_clear *inout_clear, uint32_t plugin_count) {
  if (layer == nullptr || !layer->initialized || cmd == nullptr ||
      g_native.cmd_buffer == nullptr) {
    return -1;
  }
  VkCommandBuffer vkcmd = g_native.cmd_buffer(cmd);
  if (vkcmd == VK_NULL_HANDLE) {
    return -1;
  }

  ImGui_ImplVulkan_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();

  ImGui::Begin("Kage");
  const float fps = dt > 0.0f ? (1.0f / dt) : 0.0f;
  ImGui::Text("FPS: %.1f", (double)fps);
  ImGui::Text("Plugins: %u", plugin_count);
  if (inout_clear != nullptr) {
    float col[3] = {inout_clear->r, inout_clear->g, inout_clear->b};
    if (ImGui::ColorEdit3("Clear", col)) {
      inout_clear->r = col[0];
      inout_clear->g = col[1];
      inout_clear->b = col[2];
    }
  }
  ImGui::End();

  ImGui::Render();
  ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), vkcmd);
  return 0;
}
