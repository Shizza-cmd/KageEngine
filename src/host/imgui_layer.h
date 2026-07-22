/**
 * @file imgui_layer.h
 * @brief Dear ImGui overlay (SDL3 + Vulkan) для kage_host.
 */
#ifndef KAGE_IMGUI_LAYER_H
#define KAGE_IMGUI_LAYER_H

#include "kage/rhi/rhi.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kage_imgui_layer kage_imgui_layer;

/**
 * Создаёт ImGui поверх уже готовых device/swapchain.
 * @param plugin_path Путь к kage_rhi_vulkan.so/.dll для dlsym native API.
 */
kage_imgui_layer *kage_imgui_create(void *sdl_window, kage_rhi_device *device,
                                    kage_rhi_swapchain *swapchain,
                                    const char *plugin_path);

void kage_imgui_destroy(kage_imgui_layer *layer);

/** Обработка SDL-событий (вызывать из poll или отдельно). */
void kage_imgui_process_event(kage_imgui_layer *layer, const void *sdl_event);

/**
 * Рисует UI в текущий cmd (после clear/draw сцены, до end_submit).
 * Показывает FPS и clear color.
 */
int kage_imgui_render(kage_imgui_layer *layer, kage_rhi_cmd *cmd, float dt,
                      kage_rhi_clear *inout_clear, uint32_t plugin_count);

#ifdef __cplusplus
}
#endif

#endif /* KAGE_IMGUI_LAYER_H */
