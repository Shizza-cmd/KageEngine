/**
 * @file rhi_vulkan.c
 * @brief Vulkan RHI: device, swapchain, clear/draw/present.
 */

#include "kage/log.h"
#include "kage/plugin.h"
#include "kage/rhi/rhi.h"
#include "kage/rhi/rhi_vulkan_native.h"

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
  VkFramebuffer framebuffers[KAGE_VK_MAX_IMAGES];
  VkRenderPass render_pass;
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
  int pass_begun;
};

struct kage_rhi_buffer {
  int alive;
  VkBuffer buffer;
  VkDeviceMemory memory;
  void *mapped;
  size_t size;
  uint32_t usage;
};
struct kage_rhi_texture {
  int alive;
  VkImage image;
  VkDeviceMemory memory;
  VkImageView view;
  uint32_t width;
  uint32_t height;
  VkImageLayout layout;
};
struct kage_rhi_pipeline {
  int alive;
  VkShaderModule vs;
  VkShaderModule fs;
  VkPipelineLayout layout;
  VkPipeline pipeline;
};

static kage_rhi_device g_device;
static kage_rhi_swapchain g_swapchain;
static kage_rhi_cmd g_cmd;
static kage_rhi_buffer g_buffer;
static kage_rhi_buffer g_index_buffer;
static kage_rhi_pipeline g_pipeline;
static kage_rhi_texture g_texture;
static kage_rhi_texture g_white_texture;
static VkSampler g_sampler;
static VkDescriptorSetLayout g_tex_dsl;
static VkDescriptorPool g_tex_pool;
static VkDescriptorSet g_tex_set;
static int g_tex_infra_ready;
static float g_translation_x;
static float g_translation_y;

static void vk_log_error(const char *msg, VkResult result) {
  if (g_api != NULL && g_api->log_write != NULL && g_api->log != NULL) {
    g_api->log_write(g_api->log, KAGE_LOG_ERROR, "rhi_vulkan: %s (VkResult=%d)",
                     msg, (int)result);
  }
}

static void vk_pipeline_destroy(kage_rhi_pipeline *pipeline);
static void vk_buffer_destroy(kage_rhi_buffer *buffer);
static void vk_texture_destroy(kage_rhi_texture *texture);
static void destroy_framebuffers(kage_rhi_swapchain *sc);
static void destroy_tex_infra(void);
static int ensure_tex_infra(kage_rhi_device *device);
static int update_bound_texture(kage_rhi_texture *texture);

static uint32_t find_memory_type(VkPhysicalDevice phys, uint32_t type_filter,
                                 VkMemoryPropertyFlags props) {
  VkPhysicalDeviceMemoryProperties mem_props;
  uint32_t i;
  vkGetPhysicalDeviceMemoryProperties(phys, &mem_props);
  for (i = 0u; i < mem_props.memoryTypeCount; ++i) {
    if ((type_filter & (1u << i)) != 0u &&
        (mem_props.memoryTypes[i].propertyFlags & props) == props) {
      return i;
    }
  }
  return UINT32_MAX;
}

static int transition_texture_layout(kage_rhi_texture *texture,
                                     VkImageLayout new_layout) {
  VkCommandPoolCreateInfo pool_info;
  VkCommandPool pool = VK_NULL_HANDLE;
  VkCommandBufferAllocateInfo alloc_info;
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  VkCommandBufferBeginInfo begin_info;
  VkImageMemoryBarrier barrier;
  VkSubmitInfo submit_info;
  VkFenceCreateInfo fence_info;
  VkFence fence = VK_NULL_HANDLE;
  VkResult result;

  if (texture == NULL || !texture->alive || g_device.device == VK_NULL_HANDLE ||
      texture->layout == new_layout) {
    return 0;
  }

  memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  pool_info.queueFamilyIndex = g_device.queue_family;
  pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
  result = vkCreateCommandPool(g_device.device, &pool_info, NULL, &pool);
  if (result != VK_SUCCESS) {
    return -1;
  }
  memset(&alloc_info, 0, sizeof(alloc_info));
  alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  alloc_info.commandPool = pool;
  alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  alloc_info.commandBufferCount = 1u;
  result = vkAllocateCommandBuffers(g_device.device, &alloc_info, &cmd);
  if (result != VK_SUCCESS) {
    vkDestroyCommandPool(g_device.device, pool, NULL);
    return -1;
  }
  memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  result = vkBeginCommandBuffer(cmd, &begin_info);
  if (result != VK_SUCCESS) {
    vkDestroyCommandPool(g_device.device, pool, NULL);
    return -1;
  }
  memset(&barrier, 0, sizeof(barrier));
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.oldLayout = texture->layout;
  barrier.newLayout = new_layout;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = texture->image;
  barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  barrier.subresourceRange.levelCount = 1u;
  barrier.subresourceRange.layerCount = 1u;
  barrier.srcAccessMask = VK_ACCESS_HOST_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_HOST_BIT,
                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0u, 0u, NULL, 0u,
                       NULL, 1u, &barrier);
  result = vkEndCommandBuffer(cmd);
  if (result != VK_SUCCESS) {
    vkDestroyCommandPool(g_device.device, pool, NULL);
    return -1;
  }
  memset(&fence_info, 0, sizeof(fence_info));
  fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
  result = vkCreateFence(g_device.device, &fence_info, NULL, &fence);
  if (result != VK_SUCCESS) {
    vkDestroyCommandPool(g_device.device, pool, NULL);
    return -1;
  }
  memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1u;
  submit_info.pCommandBuffers = &cmd;
  result = vkQueueSubmit(g_device.queue, 1u, &submit_info, fence);
  if (result == VK_SUCCESS) {
    result = vkWaitForFences(g_device.device, 1u, &fence, VK_TRUE, UINT64_MAX);
  }
  vkDestroyFence(g_device.device, fence, NULL);
  vkDestroyCommandPool(g_device.device, pool, NULL);
  if (result != VK_SUCCESS) {
    return -1;
  }
  texture->layout = new_layout;
  return 0;
}

static int update_bound_texture(kage_rhi_texture *texture) {
  VkDescriptorImageInfo image_info;
  VkWriteDescriptorSet write;
  if (!g_tex_infra_ready || texture == NULL || !texture->alive ||
      texture->view == VK_NULL_HANDLE) {
    return -1;
  }
  if (transition_texture_layout(
          texture, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) != 0) {
    if (transition_texture_layout(texture, VK_IMAGE_LAYOUT_GENERAL) != 0) {
      return -1;
    }
  }
  memset(&image_info, 0, sizeof(image_info));
  image_info.sampler = g_sampler;
  image_info.imageView = texture->view;
  image_info.imageLayout = texture->layout;
  memset(&write, 0, sizeof(write));
  write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  write.dstSet = g_tex_set;
  write.dstBinding = 0u;
  write.descriptorCount = 1u;
  write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  write.pImageInfo = &image_info;
  vkUpdateDescriptorSets(g_device.device, 1u, &write, 0u, NULL);
  return 0;
}

static void destroy_tex_infra(void) {
  if (g_device.device != VK_NULL_HANDLE) {
    if (g_tex_pool != VK_NULL_HANDLE) {
      vkDestroyDescriptorPool(g_device.device, g_tex_pool, NULL);
      g_tex_pool = VK_NULL_HANDLE;
      g_tex_set = VK_NULL_HANDLE;
    }
    if (g_tex_dsl != VK_NULL_HANDLE) {
      vkDestroyDescriptorSetLayout(g_device.device, g_tex_dsl, NULL);
      g_tex_dsl = VK_NULL_HANDLE;
    }
    if (g_sampler != VK_NULL_HANDLE) {
      vkDestroySampler(g_device.device, g_sampler, NULL);
      g_sampler = VK_NULL_HANDLE;
    }
  }
  if (g_white_texture.alive) {
    vk_texture_destroy(&g_white_texture);
  }
  g_tex_infra_ready = 0;
  g_translation_x = 0.0f;
  g_translation_y = 0.0f;
}

static int create_white_texture(kage_rhi_device *device) {
  const unsigned char white[4] = {255u, 255u, 255u, 255u};
  if (g_white_texture.alive) {
    return 0;
  }
  /* Reuse texture_create path via temporary swap of g_texture is messy;
   * build 1x1 inline. */
  {
    VkImageCreateInfo img_info;
    VkMemoryRequirements mem_req;
    VkMemoryAllocateInfo alloc_info;
    VkImageViewCreateInfo view_info;
    uint32_t mem_type;
    VkResult result;
    void *mapped = NULL;

    memset(&g_white_texture, 0, sizeof(g_white_texture));
    memset(&img_info, 0, sizeof(img_info));
    img_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    img_info.imageType = VK_IMAGE_TYPE_2D;
    img_info.format = VK_FORMAT_R8G8B8A8_UNORM;
    img_info.extent.width = 1u;
    img_info.extent.height = 1u;
    img_info.extent.depth = 1u;
    img_info.mipLevels = 1u;
    img_info.arrayLayers = 1u;
    img_info.samples = VK_SAMPLE_COUNT_1_BIT;
    img_info.tiling = VK_IMAGE_TILING_LINEAR;
    img_info.usage =
        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    img_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    img_info.initialLayout = VK_IMAGE_LAYOUT_PREINITIALIZED;
    result =
        vkCreateImage(device->device, &img_info, NULL, &g_white_texture.image);
    if (result != VK_SUCCESS) {
      return -1;
    }
    vkGetImageMemoryRequirements(device->device, g_white_texture.image,
                                 &mem_req);
    mem_type = find_memory_type(device->physical, mem_req.memoryTypeBits,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (mem_type == UINT32_MAX) {
      vkDestroyImage(device->device, g_white_texture.image, NULL);
      memset(&g_white_texture, 0, sizeof(g_white_texture));
      return -1;
    }
    memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = mem_req.size;
    alloc_info.memoryTypeIndex = mem_type;
    result = vkAllocateMemory(device->device, &alloc_info, NULL,
                              &g_white_texture.memory);
    if (result != VK_SUCCESS) {
      vkDestroyImage(device->device, g_white_texture.image, NULL);
      memset(&g_white_texture, 0, sizeof(g_white_texture));
      return -1;
    }
    result = vkBindImageMemory(device->device, g_white_texture.image,
                               g_white_texture.memory, 0u);
    if (result != VK_SUCCESS) {
      vkFreeMemory(device->device, g_white_texture.memory, NULL);
      vkDestroyImage(device->device, g_white_texture.image, NULL);
      memset(&g_white_texture, 0, sizeof(g_white_texture));
      return -1;
    }
    result = vkMapMemory(device->device, g_white_texture.memory, 0u, 4u, 0u,
                         &mapped);
    if (result != VK_SUCCESS) {
      vkFreeMemory(device->device, g_white_texture.memory, NULL);
      vkDestroyImage(device->device, g_white_texture.image, NULL);
      memset(&g_white_texture, 0, sizeof(g_white_texture));
      return -1;
    }
    memcpy(mapped, white, 4u);
    vkUnmapMemory(device->device, g_white_texture.memory);
    memset(&view_info, 0, sizeof(view_info));
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = g_white_texture.image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = VK_FORMAT_R8G8B8A8_UNORM;
    view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    view_info.subresourceRange.levelCount = 1u;
    view_info.subresourceRange.layerCount = 1u;
    result = vkCreateImageView(device->device, &view_info, NULL,
                               &g_white_texture.view);
    if (result != VK_SUCCESS) {
      vkFreeMemory(device->device, g_white_texture.memory, NULL);
      vkDestroyImage(device->device, g_white_texture.image, NULL);
      memset(&g_white_texture, 0, sizeof(g_white_texture));
      return -1;
    }
    g_white_texture.alive = 1;
    g_white_texture.width = 1u;
    g_white_texture.height = 1u;
    g_white_texture.layout = VK_IMAGE_LAYOUT_PREINITIALIZED;
  }
  return 0;
}

static int ensure_tex_infra(kage_rhi_device *device) {
  VkSamplerCreateInfo sampler_info;
  VkDescriptorSetLayoutBinding binding;
  VkDescriptorSetLayoutCreateInfo dsl_info;
  VkDescriptorPoolSize pool_size;
  VkDescriptorPoolCreateInfo pool_info;
  VkDescriptorSetAllocateInfo set_alloc;
  VkResult result;

  if (g_tex_infra_ready) {
    return 0;
  }
  if (device == NULL || device->device == VK_NULL_HANDLE) {
    return -1;
  }
  if (create_white_texture(device) != 0) {
    return -1;
  }

  memset(&sampler_info, 0, sizeof(sampler_info));
  sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
  sampler_info.magFilter = VK_FILTER_NEAREST;
  sampler_info.minFilter = VK_FILTER_NEAREST;
  sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  result = vkCreateSampler(device->device, &sampler_info, NULL, &g_sampler);
  if (result != VK_SUCCESS) {
    destroy_tex_infra();
    return -1;
  }

  memset(&binding, 0, sizeof(binding));
  binding.binding = 0u;
  binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  binding.descriptorCount = 1u;
  binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  memset(&dsl_info, 0, sizeof(dsl_info));
  dsl_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  dsl_info.bindingCount = 1u;
  dsl_info.pBindings = &binding;
  result =
      vkCreateDescriptorSetLayout(device->device, &dsl_info, NULL, &g_tex_dsl);
  if (result != VK_SUCCESS) {
    destroy_tex_infra();
    return -1;
  }

  memset(&pool_size, 0, sizeof(pool_size));
  pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  pool_size.descriptorCount = 1u;
  memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1u;
  pool_info.poolSizeCount = 1u;
  pool_info.pPoolSizes = &pool_size;
  result =
      vkCreateDescriptorPool(device->device, &pool_info, NULL, &g_tex_pool);
  if (result != VK_SUCCESS) {
    destroy_tex_infra();
    return -1;
  }
  memset(&set_alloc, 0, sizeof(set_alloc));
  set_alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc.descriptorPool = g_tex_pool;
  set_alloc.descriptorSetCount = 1u;
  set_alloc.pSetLayouts = &g_tex_dsl;
  result = vkAllocateDescriptorSets(device->device, &set_alloc, &g_tex_set);
  if (result != VK_SUCCESS) {
    destroy_tex_infra();
    return -1;
  }

  g_tex_infra_ready = 1;
  g_translation_x = 0.0f;
  g_translation_y = 0.0f;
  if (update_bound_texture(&g_white_texture) != 0) {
    destroy_tex_infra();
    return -1;
  }
  return 0;
}

static int create_render_pass(kage_rhi_swapchain *sc) {
  VkAttachmentDescription color_att;
  VkAttachmentReference color_ref;
  VkSubpassDescription subpass;
  VkSubpassDependency dep;
  VkRenderPassCreateInfo rp_info;
  VkResult result;
  if (sc == NULL || sc->device == NULL) {
    return -1;
  }
  if (sc->render_pass != VK_NULL_HANDLE) {
    return 0;
  }
  memset(&color_att, 0, sizeof(color_att));
  color_att.format = sc->format;
  color_att.samples = VK_SAMPLE_COUNT_1_BIT;
  color_att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  color_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  color_att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  color_att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  color_att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  color_att.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  memset(&color_ref, 0, sizeof(color_ref));
  color_ref.attachment = 0u;
  color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  memset(&subpass, 0, sizeof(subpass));
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1u;
  subpass.pColorAttachments = &color_ref;
  memset(&dep, 0, sizeof(dep));
  dep.srcSubpass = VK_SUBPASS_EXTERNAL;
  dep.dstSubpass = 0u;
  dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  memset(&rp_info, 0, sizeof(rp_info));
  rp_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
  rp_info.attachmentCount = 1u;
  rp_info.pAttachments = &color_att;
  rp_info.subpassCount = 1u;
  rp_info.pSubpasses = &subpass;
  rp_info.dependencyCount = 1u;
  rp_info.pDependencies = &dep;
  result =
      vkCreateRenderPass(sc->device->device, &rp_info, NULL, &sc->render_pass);
  if (result != VK_SUCCESS) {
    vk_log_error("vkCreateRenderPass", result);
    return -1;
  }
  return 0;
}

static int create_framebuffers(kage_rhi_swapchain *sc) {
  uint32_t i;
  VkResult result;
  if (sc == NULL || sc->device == NULL || sc->render_pass == VK_NULL_HANDLE ||
      sc->image_count == 0u) {
    return -1;
  }
  for (i = 0u; i < sc->image_count; ++i) {
    VkFramebufferCreateInfo fb_info;
    VkImageView attachments[1];
    attachments[0] = sc->views[i];
    memset(&fb_info, 0, sizeof(fb_info));
    fb_info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fb_info.renderPass = sc->render_pass;
    fb_info.attachmentCount = 1u;
    fb_info.pAttachments = attachments;
    fb_info.width = sc->extent.width;
    fb_info.height = sc->extent.height;
    fb_info.layers = 1u;
    result = vkCreateFramebuffer(sc->device->device, &fb_info, NULL,
                                 &sc->framebuffers[i]);
    if (result != VK_SUCCESS) {
      uint32_t j;
      vk_log_error("vkCreateFramebuffer", result);
      for (j = 0u; j < i; ++j) {
        vkDestroyFramebuffer(sc->device->device, sc->framebuffers[j], NULL);
        sc->framebuffers[j] = VK_NULL_HANDLE;
      }
      return -1;
    }
  }
  return 0;
}

static void destroy_framebuffers(kage_rhi_swapchain *sc) {
  uint32_t i;
  if (sc == NULL || sc->device == NULL ||
      sc->device->device == VK_NULL_HANDLE) {
    return;
  }
  for (i = 0u; i < KAGE_VK_MAX_IMAGES; ++i) {
    if (sc->framebuffers[i] != VK_NULL_HANDLE) {
      vkDestroyFramebuffer(sc->device->device, sc->framebuffers[i], NULL);
      sc->framebuffers[i] = VK_NULL_HANDLE;
    }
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
  destroy_framebuffers(sc);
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
  if (sc->render_pass != VK_NULL_HANDLE) {
    vkDestroyRenderPass(sc->device->device, sc->render_pass, NULL);
    sc->render_pass = VK_NULL_HANDLE;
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
  vk_pipeline_destroy(&g_pipeline);
  vk_buffer_destroy(&g_buffer);
  vk_buffer_destroy(&g_index_buffer);
  vk_texture_destroy(&g_texture);
  destroy_tex_infra();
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
  destroy_framebuffers(sc);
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
 * hard=1 — после acquire с «живым» binary-semaphore: сносим sync и создаём
 * заново. hard=0 — OUT_OF_DATE / minimize: семафоры в валидном состоянии,
 * только images. Returns: 0 ok, 1 deferred (extent 0), -1 error (состояние
 * чистое: swapchain NULL).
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
  if (create_render_pass(sc) != 0 || create_framebuffers(sc) != 0) {
    destroy_swapchain_images_only(sc);
    if (sc->render_pass != VK_NULL_HANDLE) {
      vkDestroyRenderPass(sc->device->device, sc->render_pass, NULL);
      sc->render_pass = VK_NULL_HANDLE;
    }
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
      create_frame_sync(&g_swapchain) != 0 ||
      create_render_pass(&g_swapchain) != 0 ||
      create_framebuffers(&g_swapchain) != 0) {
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
  g_cmd.pass_begun = 0;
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
  kage_rhi_swapchain *sc;
  VkClearValue clear_value;
  VkRenderPassBeginInfo rp_begin;
  VkViewport viewport;
  VkRect2D scissor;

  if (cmd == NULL || cmd != &g_cmd || !g_cmd.recording || color == NULL ||
      g_cmd.swapchain == NULL || g_cmd.pass_begun) {
    return -1;
  }
  sc = g_cmd.swapchain;
  if (sc->render_pass == VK_NULL_HANDLE ||
      sc->current_image >= sc->image_count ||
      sc->framebuffers[sc->current_image] == VK_NULL_HANDLE) {
    reset_after_acquire(sc);
    return -1;
  }

  clear_value.color.float32[0] = color->r;
  clear_value.color.float32[1] = color->g;
  clear_value.color.float32[2] = color->b;
  clear_value.color.float32[3] = color->a;

  memset(&rp_begin, 0, sizeof(rp_begin));
  rp_begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
  rp_begin.renderPass = sc->render_pass;
  rp_begin.framebuffer = sc->framebuffers[sc->current_image];
  rp_begin.renderArea.extent = sc->extent;
  rp_begin.clearValueCount = 1u;
  rp_begin.pClearValues = &clear_value;
  vkCmdBeginRenderPass(g_cmd.buffer, &rp_begin, VK_SUBPASS_CONTENTS_INLINE);

  viewport.x = 0.0f;
  viewport.y = 0.0f;
  viewport.width = (float)sc->extent.width;
  viewport.height = (float)sc->extent.height;
  viewport.minDepth = 0.0f;
  viewport.maxDepth = 1.0f;
  scissor.offset.x = 0;
  scissor.offset.y = 0;
  scissor.extent = sc->extent;
  vkCmdSetViewport(g_cmd.buffer, 0u, 1u, &viewport);
  vkCmdSetScissor(g_cmd.buffer, 0u, 1u, &scissor);

  g_cmd.pass_begun = 1;
  g_cmd.cleared = 1;
  return 0;
}

static int vk_cmd_draw(kage_rhi_cmd *cmd, kage_rhi_pipeline *pipeline,
                       kage_rhi_buffer *vertex_buffer, uint32_t vertex_count) {
  VkDeviceSize offset = 0u;
  float translation[2];
  if (cmd == NULL || cmd != &g_cmd || !g_cmd.recording || !g_cmd.pass_begun ||
      !g_cmd.cleared || pipeline == NULL || pipeline != &g_pipeline ||
      !pipeline->alive || vertex_buffer == NULL || vertex_buffer != &g_buffer ||
      !vertex_buffer->alive || vertex_count == 0u || !g_tex_infra_ready) {
    return -1;
  }
  translation[0] = g_translation_x;
  translation[1] = g_translation_y;
  vkCmdBindPipeline(g_cmd.buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    pipeline->pipeline);
  vkCmdBindDescriptorSets(g_cmd.buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          pipeline->layout, 0u, 1u, &g_tex_set, 0u, NULL);
  vkCmdPushConstants(g_cmd.buffer, pipeline->layout, VK_SHADER_STAGE_VERTEX_BIT,
                     0u, sizeof(translation), translation);
  vkCmdBindVertexBuffers(g_cmd.buffer, 0u, 1u, &vertex_buffer->buffer, &offset);
  vkCmdDraw(g_cmd.buffer, vertex_count, 1u, 0u, 0u);
  return 0;
}

static int vk_cmd_draw_indexed(kage_rhi_cmd *cmd, kage_rhi_pipeline *pipeline,
                               kage_rhi_buffer *vertex_buffer,
                               kage_rhi_buffer *index_buffer,
                               uint32_t index_count) {
  VkDeviceSize offset = 0u;
  float translation[2];
  if (cmd == NULL || cmd != &g_cmd || !g_cmd.recording || !g_cmd.pass_begun ||
      !g_cmd.cleared || pipeline == NULL || pipeline != &g_pipeline ||
      !pipeline->alive || vertex_buffer == NULL || vertex_buffer != &g_buffer ||
      !vertex_buffer->alive || index_buffer == NULL ||
      index_buffer != &g_index_buffer || !index_buffer->alive ||
      index_count == 0u || !g_tex_infra_ready) {
    return -1;
  }
  translation[0] = g_translation_x;
  translation[1] = g_translation_y;
  vkCmdBindPipeline(g_cmd.buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                    pipeline->pipeline);
  vkCmdBindDescriptorSets(g_cmd.buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          pipeline->layout, 0u, 1u, &g_tex_set, 0u, NULL);
  vkCmdPushConstants(g_cmd.buffer, pipeline->layout, VK_SHADER_STAGE_VERTEX_BIT,
                     0u, sizeof(translation), translation);
  vkCmdBindVertexBuffers(g_cmd.buffer, 0u, 1u, &vertex_buffer->buffer, &offset);
  vkCmdBindIndexBuffer(g_cmd.buffer, index_buffer->buffer, 0u,
                       VK_INDEX_TYPE_UINT32);
  vkCmdDrawIndexed(g_cmd.buffer, index_count, 1u, 0u, 0u, 0u);
  return 0;
}

static int vk_cmd_bind_texture(kage_rhi_cmd *cmd, kage_rhi_texture *texture) {
  if (cmd == NULL || cmd != &g_cmd || !g_cmd.recording || !g_tex_infra_ready) {
    return -1;
  }
  if (texture == NULL) {
    return update_bound_texture(&g_white_texture);
  }
  if (texture != &g_texture || !texture->alive) {
    return -1;
  }
  return update_bound_texture(texture);
}

static int vk_cmd_set_translation(kage_rhi_cmd *cmd, float x, float y) {
  if (cmd == NULL || cmd != &g_cmd || !g_cmd.recording) {
    return -1;
  }
  g_translation_x = x;
  g_translation_y = y;
  return 0;
}

static int vk_cmd_end_submit(kage_rhi_cmd *cmd) {
  kage_rhi_swapchain *sc;
  kage_rhi_device *device;
  VkSubmitInfo submit_info;
  VkPipelineStageFlags wait_stage =
      VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  uint32_t frame;
  VkResult result;

  if (cmd == NULL || cmd != &g_cmd || !g_cmd.recording ||
      g_cmd.swapchain == NULL || !g_cmd.cleared) {
    if (cmd == &g_cmd && g_cmd.swapchain != NULL && g_cmd.swapchain->acquired) {
      reset_after_acquire(g_cmd.swapchain);
    }
    return -1;
  }
  if (g_cmd.pass_begun) {
    vkCmdEndRenderPass(g_cmd.buffer);
    g_cmd.pass_begun = 0;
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
  g_cmd.cleared = 0;
  return 0;
}

static int vk_swapchain_resize(kage_rhi_swapchain *swapchain, uint32_t width,
                               uint32_t height) {
  if (swapchain == NULL || swapchain != &g_swapchain ||
      swapchain->device == NULL) {
    return -1;
  }
  if (width == 0u || height == 0u) {
    return 1;
  }
  swapchain->width = width;
  swapchain->height = height;
  return recreate_swapchain(swapchain, 0);
}

static int vk_buffer_create(kage_rhi_device *device, size_t size,
                            uint32_t usage, kage_rhi_buffer **out_buffer) {
  kage_rhi_buffer *buf;
  VkBufferCreateInfo buf_info;
  VkMemoryRequirements mem_req;
  VkMemoryAllocateInfo alloc_info;
  VkBufferUsageFlags vk_usage = 0u;
  uint32_t mem_type;
  VkResult result;

  if (device == NULL || device != &g_device || !g_device_alive || size == 0u ||
      out_buffer == NULL) {
    return -1;
  }
  if ((usage & KAGE_RHI_BUFFER_VERTEX) != 0u) {
    if (g_buffer.alive) {
      return -1;
    }
    buf = &g_buffer;
    vk_usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
  } else if ((usage & KAGE_RHI_BUFFER_INDEX) != 0u) {
    if (g_index_buffer.alive) {
      return -1;
    }
    buf = &g_index_buffer;
    vk_usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
  } else {
    return -1;
  }

  memset(buf, 0, sizeof(*buf));
  memset(&buf_info, 0, sizeof(buf_info));
  buf_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buf_info.size = size;
  buf_info.usage = vk_usage;
  buf_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  result = vkCreateBuffer(device->device, &buf_info, NULL, &buf->buffer);
  if (result != VK_SUCCESS) {
    vk_log_error("vkCreateBuffer", result);
    return -1;
  }
  vkGetBufferMemoryRequirements(device->device, buf->buffer, &mem_req);
  mem_type = find_memory_type(device->physical, mem_req.memoryTypeBits,
                              VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                  VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  if (mem_type == UINT32_MAX) {
    vkDestroyBuffer(device->device, buf->buffer, NULL);
    memset(buf, 0, sizeof(*buf));
    return -1;
  }
  memset(&alloc_info, 0, sizeof(alloc_info));
  alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  alloc_info.allocationSize = mem_req.size;
  alloc_info.memoryTypeIndex = mem_type;
  result = vkAllocateMemory(device->device, &alloc_info, NULL, &buf->memory);
  if (result != VK_SUCCESS) {
    vkDestroyBuffer(device->device, buf->buffer, NULL);
    memset(buf, 0, sizeof(*buf));
    return -1;
  }
  result = vkBindBufferMemory(device->device, buf->buffer, buf->memory, 0u);
  if (result != VK_SUCCESS) {
    vkFreeMemory(device->device, buf->memory, NULL);
    vkDestroyBuffer(device->device, buf->buffer, NULL);
    memset(buf, 0, sizeof(*buf));
    return -1;
  }
  result = vkMapMemory(device->device, buf->memory, 0u, size, 0u, &buf->mapped);
  if (result != VK_SUCCESS) {
    vkFreeMemory(device->device, buf->memory, NULL);
    vkDestroyBuffer(device->device, buf->buffer, NULL);
    memset(buf, 0, sizeof(*buf));
    return -1;
  }
  buf->alive = 1;
  buf->size = size;
  buf->usage = usage;
  *out_buffer = buf;
  return 0;
}

static void vk_buffer_destroy(kage_rhi_buffer *buffer) {
  kage_rhi_device *device;
  if (buffer == NULL || (buffer != &g_buffer && buffer != &g_index_buffer) ||
      !buffer->alive) {
    return;
  }
  device = &g_device;
  if (device->device != VK_NULL_HANDLE) {
    if (buffer->mapped != NULL) {
      vkUnmapMemory(device->device, buffer->memory);
    }
    if (buffer->buffer != VK_NULL_HANDLE) {
      vkDestroyBuffer(device->device, buffer->buffer, NULL);
    }
    if (buffer->memory != VK_NULL_HANDLE) {
      vkFreeMemory(device->device, buffer->memory, NULL);
    }
  }
  memset(buffer, 0, sizeof(*buffer));
}

static int vk_buffer_write(kage_rhi_buffer *buffer, const void *data,
                           size_t size) {
  if (buffer == NULL || (buffer != &g_buffer && buffer != &g_index_buffer) ||
      !buffer->alive || data == NULL || size == 0u || size > buffer->size ||
      buffer->mapped == NULL) {
    return -1;
  }
  memcpy(buffer->mapped, data, size);
  return 0;
}

static VkShaderModule create_shader_module(VkDevice dev, const uint32_t *code,
                                           size_t bytes) {
  VkShaderModuleCreateInfo sm_info;
  VkShaderModule module = VK_NULL_HANDLE;
  VkResult result;
  if (code == NULL || bytes == 0u || (bytes % 4u) != 0u) {
    return VK_NULL_HANDLE;
  }
  memset(&sm_info, 0, sizeof(sm_info));
  sm_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  sm_info.codeSize = bytes;
  sm_info.pCode = code;
  result = vkCreateShaderModule(dev, &sm_info, NULL, &module);
  if (result != VK_SUCCESS) {
    vk_log_error("vkCreateShaderModule", result);
    return VK_NULL_HANDLE;
  }
  return module;
}

static void vk_pipeline_destroy(kage_rhi_pipeline *pipeline) {
  kage_rhi_device *device;
  if (pipeline == NULL || pipeline != &g_pipeline) {
    return;
  }
  device = &g_device;
  if (device->device != VK_NULL_HANDLE) {
    if (pipeline->pipeline != VK_NULL_HANDLE) {
      vkDestroyPipeline(device->device, pipeline->pipeline, NULL);
    }
    if (pipeline->layout != VK_NULL_HANDLE) {
      vkDestroyPipelineLayout(device->device, pipeline->layout, NULL);
    }
    if (pipeline->fs != VK_NULL_HANDLE) {
      vkDestroyShaderModule(device->device, pipeline->fs, NULL);
    }
    if (pipeline->vs != VK_NULL_HANDLE) {
      vkDestroyShaderModule(device->device, pipeline->vs, NULL);
    }
  }
  memset(pipeline, 0, sizeof(*pipeline));
}

static int vk_pipeline_create(kage_rhi_device *device,
                              const kage_rhi_pipeline_desc *desc,
                              kage_rhi_pipeline **out_pipeline) {
  VkPipelineShaderStageCreateInfo stages[2];
  VkVertexInputBindingDescription binding;
  VkVertexInputAttributeDescription attrs[2];
  VkPipelineVertexInputStateCreateInfo vertex_input;
  VkPipelineInputAssemblyStateCreateInfo input_asm;
  VkPipelineViewportStateCreateInfo viewport_state;
  VkPipelineRasterizationStateCreateInfo raster;
  VkPipelineMultisampleStateCreateInfo ms;
  VkPipelineColorBlendAttachmentState blend_att;
  VkPipelineColorBlendStateCreateInfo blend;
  VkDynamicState dyn_states[2];
  VkPipelineDynamicStateCreateInfo dynamic;
  VkPipelineLayoutCreateInfo layout_info;
  VkGraphicsPipelineCreateInfo pipe_info;
  VkResult result;

  if (device == NULL || device != &g_device || !g_device_alive ||
      desc == NULL || out_pipeline == NULL || g_pipeline.alive ||
      g_swapchain.render_pass == VK_NULL_HANDLE) {
    return -1;
  }
  if (ensure_tex_infra(device) != 0) {
    return -1;
  }

  memset(&g_pipeline, 0, sizeof(g_pipeline));
  g_pipeline.vs =
      create_shader_module(device->device, desc->vs_spirv, desc->vs_bytes);
  g_pipeline.fs =
      create_shader_module(device->device, desc->fs_spirv, desc->fs_bytes);
  if (g_pipeline.vs == VK_NULL_HANDLE || g_pipeline.fs == VK_NULL_HANDLE) {
    vk_pipeline_destroy(&g_pipeline);
    return -1;
  }

  memset(stages, 0, sizeof(stages));
  stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = g_pipeline.vs;
  stages[0].pName = "main";
  stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = g_pipeline.fs;
  stages[1].pName = "main";

  binding.binding = 0u;
  binding.stride = 20u;
  binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
  attrs[0].location = 0u;
  attrs[0].binding = 0u;
  attrs[0].format = VK_FORMAT_R32G32_SFLOAT;
  attrs[0].offset = 0u;
  attrs[1].location = 1u;
  attrs[1].binding = 0u;
  attrs[1].format = VK_FORMAT_R32G32B32_SFLOAT;
  attrs[1].offset = 8u;

  memset(&vertex_input, 0, sizeof(vertex_input));
  vertex_input.sType =
      VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
  vertex_input.vertexBindingDescriptionCount = 1u;
  vertex_input.pVertexBindingDescriptions = &binding;
  vertex_input.vertexAttributeDescriptionCount = 2u;
  vertex_input.pVertexAttributeDescriptions = attrs;

  memset(&input_asm, 0, sizeof(input_asm));
  input_asm.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
  input_asm.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

  memset(&viewport_state, 0, sizeof(viewport_state));
  viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
  viewport_state.viewportCount = 1u;
  viewport_state.scissorCount = 1u;

  memset(&raster, 0, sizeof(raster));
  raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = VK_CULL_MODE_NONE;
  raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  raster.lineWidth = 1.0f;

  memset(&ms, 0, sizeof(ms));
  ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  memset(&blend_att, 0, sizeof(blend_att));
  blend_att.colorWriteMask =
      VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
      VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  memset(&blend, 0, sizeof(blend));
  blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
  blend.attachmentCount = 1u;
  blend.pAttachments = &blend_att;

  dyn_states[0] = VK_DYNAMIC_STATE_VIEWPORT;
  dyn_states[1] = VK_DYNAMIC_STATE_SCISSOR;
  memset(&dynamic, 0, sizeof(dynamic));
  dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
  dynamic.dynamicStateCount = 2u;
  dynamic.pDynamicStates = dyn_states;

  memset(&layout_info, 0, sizeof(layout_info));
  layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  layout_info.setLayoutCount = 1u;
  layout_info.pSetLayouts = &g_tex_dsl;
  {
    VkPushConstantRange push_range;
    memset(&push_range, 0, sizeof(push_range));
    push_range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    push_range.offset = 0u;
    push_range.size = sizeof(float) * 2u;
    layout_info.pushConstantRangeCount = 1u;
    layout_info.pPushConstantRanges = &push_range;
    result = vkCreatePipelineLayout(device->device, &layout_info, NULL,
                                    &g_pipeline.layout);
  }
  if (result != VK_SUCCESS) {
    vk_log_error("vkCreatePipelineLayout", result);
    vk_pipeline_destroy(&g_pipeline);
    return -1;
  }

  memset(&pipe_info, 0, sizeof(pipe_info));
  pipe_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
  pipe_info.stageCount = 2u;
  pipe_info.pStages = stages;
  pipe_info.pVertexInputState = &vertex_input;
  pipe_info.pInputAssemblyState = &input_asm;
  pipe_info.pViewportState = &viewport_state;
  pipe_info.pRasterizationState = &raster;
  pipe_info.pMultisampleState = &ms;
  pipe_info.pColorBlendState = &blend;
  pipe_info.pDynamicState = &dynamic;
  pipe_info.layout = g_pipeline.layout;
  pipe_info.renderPass = g_swapchain.render_pass;
  pipe_info.subpass = 0u;
  result = vkCreateGraphicsPipelines(device->device, VK_NULL_HANDLE, 1u,
                                     &pipe_info, NULL, &g_pipeline.pipeline);
  if (result != VK_SUCCESS) {
    vk_log_error("vkCreateGraphicsPipelines", result);
    vk_pipeline_destroy(&g_pipeline);
    return -1;
  }
  g_pipeline.alive = 1;
  *out_pipeline = &g_pipeline;
  return 0;
}

static int vk_texture_create(kage_rhi_device *device, uint32_t width,
                             uint32_t height, uint32_t format,
                             kage_rhi_texture **out_texture) {
  VkImageCreateInfo img_info;
  VkMemoryRequirements mem_req;
  VkMemoryAllocateInfo alloc_info;
  VkImageViewCreateInfo view_info;
  uint32_t mem_type;
  VkResult result;

  if (device == NULL || device != &g_device || !g_device_alive ||
      out_texture == NULL || width == 0u || height == 0u || g_texture.alive ||
      format != KAGE_RHI_FORMAT_RGBA8_UNORM) {
    return -1;
  }

  memset(&g_texture, 0, sizeof(g_texture));
  memset(&img_info, 0, sizeof(img_info));
  img_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  img_info.imageType = VK_IMAGE_TYPE_2D;
  img_info.format = VK_FORMAT_R8G8B8A8_UNORM;
  img_info.extent.width = width;
  img_info.extent.height = height;
  img_info.extent.depth = 1u;
  img_info.mipLevels = 1u;
  img_info.arrayLayers = 1u;
  img_info.samples = VK_SAMPLE_COUNT_1_BIT;
  img_info.tiling = VK_IMAGE_TILING_LINEAR;
  img_info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  img_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  img_info.initialLayout = VK_IMAGE_LAYOUT_PREINITIALIZED;
  result = vkCreateImage(device->device, &img_info, NULL, &g_texture.image);
  if (result != VK_SUCCESS) {
    /* Fallback: optimal tiling without CPU map — create only, write via staging
     * later. */
    img_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    img_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    result = vkCreateImage(device->device, &img_info, NULL, &g_texture.image);
    if (result != VK_SUCCESS) {
      vk_log_error("vkCreateImage", result);
      return -1;
    }
  }
  vkGetImageMemoryRequirements(device->device, g_texture.image, &mem_req);
  mem_type = find_memory_type(device->physical, mem_req.memoryTypeBits,
                              VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                  VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  if (mem_type == UINT32_MAX) {
    mem_type = find_memory_type(device->physical, mem_req.memoryTypeBits,
                                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  }
  if (mem_type == UINT32_MAX) {
    vkDestroyImage(device->device, g_texture.image, NULL);
    memset(&g_texture, 0, sizeof(g_texture));
    return -1;
  }
  memset(&alloc_info, 0, sizeof(alloc_info));
  alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  alloc_info.allocationSize = mem_req.size;
  alloc_info.memoryTypeIndex = mem_type;
  result =
      vkAllocateMemory(device->device, &alloc_info, NULL, &g_texture.memory);
  if (result != VK_SUCCESS) {
    vkDestroyImage(device->device, g_texture.image, NULL);
    memset(&g_texture, 0, sizeof(g_texture));
    return -1;
  }
  result =
      vkBindImageMemory(device->device, g_texture.image, g_texture.memory, 0u);
  if (result != VK_SUCCESS) {
    vkFreeMemory(device->device, g_texture.memory, NULL);
    vkDestroyImage(device->device, g_texture.image, NULL);
    memset(&g_texture, 0, sizeof(g_texture));
    return -1;
  }
  memset(&view_info, 0, sizeof(view_info));
  view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  view_info.image = g_texture.image;
  view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
  view_info.format = VK_FORMAT_R8G8B8A8_UNORM;
  view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  view_info.subresourceRange.levelCount = 1u;
  view_info.subresourceRange.layerCount = 1u;
  result = vkCreateImageView(device->device, &view_info, NULL, &g_texture.view);
  if (result != VK_SUCCESS) {
    vkFreeMemory(device->device, g_texture.memory, NULL);
    vkDestroyImage(device->device, g_texture.image, NULL);
    memset(&g_texture, 0, sizeof(g_texture));
    return -1;
  }
  g_texture.alive = 1;
  g_texture.width = width;
  g_texture.height = height;
  g_texture.layout = img_info.initialLayout;
  *out_texture = &g_texture;
  return 0;
}

static void vk_texture_destroy(kage_rhi_texture *texture) {
  kage_rhi_device *device;
  if (texture == NULL || !texture->alive ||
      (texture != &g_texture && texture != &g_white_texture)) {
    return;
  }
  device = &g_device;
  if (device->device != VK_NULL_HANDLE) {
    if (texture->view != VK_NULL_HANDLE) {
      vkDestroyImageView(device->device, texture->view, NULL);
    }
    if (texture->image != VK_NULL_HANDLE) {
      vkDestroyImage(device->device, texture->image, NULL);
    }
    if (texture->memory != VK_NULL_HANDLE) {
      vkFreeMemory(device->device, texture->memory, NULL);
    }
  }
  memset(texture, 0, sizeof(*texture));
}

static int vk_texture_write(kage_rhi_texture *texture, const void *rgba8,
                            size_t size) {
  void *mapped = NULL;
  VkResult result;
  size_t expect;
  if (texture == NULL || texture != &g_texture || !texture->alive ||
      rgba8 == NULL || g_device.device == VK_NULL_HANDLE) {
    return -1;
  }
  expect = (size_t)texture->width * (size_t)texture->height * 4u;
  if (size < expect) {
    return -1;
  }
  result =
      vkMapMemory(g_device.device, texture->memory, 0u, expect, 0u, &mapped);
  if (result != VK_SUCCESS) {
    vk_log_error("vkMapMemory texture", result);
    return -1;
  }
  memcpy(mapped, rgba8, expect);
  vkUnmapMemory(g_device.device, texture->memory);
  texture->layout = VK_IMAGE_LAYOUT_PREINITIALIZED;
  if (transition_texture_layout(
          texture, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) != 0) {
    (void)transition_texture_layout(texture, VK_IMAGE_LAYOUT_GENERAL);
  }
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

static const kage_rhi_vtable g_vk_vtable = {
    .device_create = vk_device_create,
    .device_destroy = vk_device_destroy,
    .swapchain_create = vk_swapchain_create,
    .swapchain_destroy = vk_swapchain_destroy,
    .swapchain_present = vk_swapchain_present,
    .swapchain_resize = vk_swapchain_resize,
    .cmd_begin = vk_cmd_begin,
    .cmd_clear = vk_cmd_clear,
    .cmd_draw = vk_cmd_draw,
    .cmd_draw_indexed = vk_cmd_draw_indexed,
    .cmd_bind_texture = vk_cmd_bind_texture,
    .cmd_set_translation = vk_cmd_set_translation,
    .cmd_end_submit = vk_cmd_end_submit,
    .buffer_create = vk_buffer_create,
    .buffer_destroy = vk_buffer_destroy,
    .buffer_write = vk_buffer_write,
    .texture_create = vk_texture_create,
    .texture_destroy = vk_texture_destroy,
    .texture_write = vk_texture_write,
    .pipeline_create = vk_pipeline_create,
    .pipeline_destroy = vk_pipeline_destroy,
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
  memset(&g_buffer, 0, sizeof(g_buffer));
  memset(&g_index_buffer, 0, sizeof(g_index_buffer));
  memset(&g_pipeline, 0, sizeof(g_pipeline));
  memset(&g_texture, 0, sizeof(g_texture));
  memset(&g_white_texture, 0, sizeof(g_white_texture));
  g_sampler = VK_NULL_HANDLE;
  g_tex_dsl = VK_NULL_HANDLE;
  g_tex_pool = VK_NULL_HANDLE;
  g_tex_set = VK_NULL_HANDLE;
  g_tex_infra_ready = 0;
  g_translation_x = 0.0f;
  g_translation_y = 0.0f;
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

VkInstance kage_rhi_vk_instance(kage_rhi_device *device) {
  return (device == &g_device) ? g_device.instance : VK_NULL_HANDLE;
}
VkPhysicalDevice kage_rhi_vk_physical(kage_rhi_device *device) {
  return (device == &g_device) ? g_device.physical : VK_NULL_HANDLE;
}
VkDevice kage_rhi_vk_device_handle(kage_rhi_device *device) {
  return (device == &g_device) ? g_device.device : VK_NULL_HANDLE;
}
VkQueue kage_rhi_vk_queue(kage_rhi_device *device) {
  return (device == &g_device) ? g_device.queue : VK_NULL_HANDLE;
}
uint32_t kage_rhi_vk_queue_family(kage_rhi_device *device) {
  return (device == &g_device) ? g_device.queue_family : 0u;
}
VkRenderPass kage_rhi_vk_render_pass(kage_rhi_swapchain *swapchain) {
  return (swapchain == &g_swapchain) ? g_swapchain.render_pass : VK_NULL_HANDLE;
}
VkCommandBuffer kage_rhi_vk_cmd_buffer(kage_rhi_cmd *cmd) {
  return (cmd == &g_cmd && g_cmd.recording) ? g_cmd.buffer : VK_NULL_HANDLE;
}
VkExtent2D kage_rhi_vk_extent(kage_rhi_swapchain *swapchain) {
  VkExtent2D z = {0u, 0u};
  return (swapchain == &g_swapchain) ? g_swapchain.extent : z;
}

KAGE_PLUGIN_EXPORT const kage_plugin_desc *kage_plugin_entry(void) {
  return &g_rhi_vulkan_desc;
}
