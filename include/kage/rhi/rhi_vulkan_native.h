/**
 * @file rhi_vulkan_native.h
 * @brief Нативные Vulkan-хендлы для ImGui (только rhi_vulkan).
 */
#ifndef KAGE_RHI_VULKAN_NATIVE_H
#define KAGE_RHI_VULKAN_NATIVE_H

#include "kage/rhi/rhi.h"

#include <vulkan/vulkan.h>

#if defined(_WIN32) && defined(KAGE_RHI_VULKAN_BUILD)
#define KAGE_VK_NATIVE_API __declspec(dllexport)
#elif defined(_WIN32)
#define KAGE_VK_NATIVE_API __declspec(dllimport)
#elif defined(__GNUC__)
#define KAGE_VK_NATIVE_API __attribute__((visibility("default")))
#else
#define KAGE_VK_NATIVE_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

KAGE_VK_NATIVE_API VkInstance kage_rhi_vk_instance(kage_rhi_device *device);
KAGE_VK_NATIVE_API VkPhysicalDevice
kage_rhi_vk_physical(kage_rhi_device *device);
KAGE_VK_NATIVE_API VkDevice kage_rhi_vk_device_handle(kage_rhi_device *device);
KAGE_VK_NATIVE_API VkQueue kage_rhi_vk_queue(kage_rhi_device *device);
KAGE_VK_NATIVE_API uint32_t kage_rhi_vk_queue_family(kage_rhi_device *device);
KAGE_VK_NATIVE_API VkRenderPass
kage_rhi_vk_render_pass(kage_rhi_swapchain *swapchain);
KAGE_VK_NATIVE_API VkCommandBuffer kage_rhi_vk_cmd_buffer(kage_rhi_cmd *cmd);
KAGE_VK_NATIVE_API VkExtent2D kage_rhi_vk_extent(kage_rhi_swapchain *swapchain);

#ifdef __cplusplus
}
#endif

#endif /* KAGE_RHI_VULKAN_NATIVE_H */
