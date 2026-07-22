/**
 * @file rhi.h
 * @brief Контракт Hybrid RHI (opaque handles + vtable).
 *
 * Реализации — отдельные плагины (null / Vulkan / WebGPU / …).
 * Плагин регистрирует таблицу в `kage_api.rhi` при init.
 */
#ifndef KAGE_RHI_H
#define KAGE_RHI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kage_rhi_device kage_rhi_device;
typedef struct kage_rhi_swapchain kage_rhi_swapchain;
typedef struct kage_rhi_cmd kage_rhi_cmd;
typedef struct kage_rhi_buffer kage_rhi_buffer;
typedef struct kage_rhi_texture kage_rhi_texture;
typedef struct kage_rhi_pipeline kage_rhi_pipeline;

/** Флаги usage для buffer_create. */
#define KAGE_RHI_BUFFER_VERTEX (1u << 0)
#define KAGE_RHI_BUFFER_INDEX (1u << 1)

/** Формат текстуры (texture_create). */
#define KAGE_RHI_FORMAT_RGBA8_UNORM 1u

/** Описание создания устройства. */
typedef struct kage_rhi_device_desc {
  const char *app_name;
  uint32_t enable_validation;
} kage_rhi_device_desc;

/** Цвет clear (линейный RGBA 0..1). */
typedef struct kage_rhi_clear {
  float r;
  float g;
  float b;
  float a;
} kage_rhi_clear;

/**
 * Описание graphics pipeline.
 * Вершинный layout фиксирован: float2 pos + float3 color (stride 20).
 */
typedef struct kage_rhi_pipeline_desc {
  const uint32_t *vs_spirv;
  size_t vs_bytes;
  const uint32_t *fs_spirv;
  size_t fs_bytes;
} kage_rhi_pipeline_desc;

/**
 * Таблица функций бэкенда. Указатели задаются при init плагина и не меняются.
 */
typedef struct kage_rhi_vtable {
  int (*device_create)(const kage_rhi_device_desc *desc,
                       kage_rhi_device **out_device);
  void (*device_destroy)(kage_rhi_device *device);

  int (*swapchain_create)(kage_rhi_device *device, void *window_handle,
                          uint32_t width, uint32_t height,
                          kage_rhi_swapchain **out_swapchain);
  void (*swapchain_destroy)(kage_rhi_swapchain *swapchain);
  int (*swapchain_present)(kage_rhi_swapchain *swapchain);
  /** Soft recreate под новый размер (0 ok, 1 deferred/minimize, -1 error). */
  int (*swapchain_resize)(kage_rhi_swapchain *swapchain, uint32_t width,
                          uint32_t height);

  /**
   * Начинает кадр. Для Vulkan `swapchain` обязателен; для null допускается
   * NULL.
   *
   * Returns: 0 — ok; 1 — try later (minimized / нет swapchain); -1 — ошибка.
   */
  int (*cmd_begin)(kage_rhi_device *device, kage_rhi_swapchain *swapchain,
                   kage_rhi_cmd **out_cmd);
  int (*cmd_clear)(kage_rhi_cmd *cmd, const kage_rhi_clear *color);
  /**
   * Рисует triangle list. Вызывать после cmd_clear, до cmd_end_submit.
   */
  int (*cmd_draw)(kage_rhi_cmd *cmd, kage_rhi_pipeline *pipeline,
                  kage_rhi_buffer *vertex_buffer, uint32_t vertex_count);
  int (*cmd_draw_indexed)(kage_rhi_cmd *cmd, kage_rhi_pipeline *pipeline,
                          kage_rhi_buffer *vertex_buffer,
                          kage_rhi_buffer *index_buffer, uint32_t index_count);
  /**
   * Привязывает sampled texture к последующим draw.
   * texture == NULL — белая 1x1 (без внешнего ассета).
   */
  int (*cmd_bind_texture)(kage_rhi_cmd *cmd, kage_rhi_texture *texture);
  /** Push-constant смещение XY в NDC (до следующего draw). */
  int (*cmd_set_translation)(kage_rhi_cmd *cmd, float x, float y);
  int (*cmd_end_submit)(kage_rhi_cmd *cmd);

  int (*buffer_create)(kage_rhi_device *device, size_t size, uint32_t usage,
                       kage_rhi_buffer **out_buffer);
  void (*buffer_destroy)(kage_rhi_buffer *buffer);
  /** Запись HOST_VISIBLE буфера (size <= созданный). */
  int (*buffer_write)(kage_rhi_buffer *buffer, const void *data, size_t size);

  int (*texture_create)(kage_rhi_device *device, uint32_t width,
                        uint32_t height, uint32_t format,
                        kage_rhi_texture **out_texture);
  void (*texture_destroy)(kage_rhi_texture *texture);
  int (*texture_write)(kage_rhi_texture *texture, const void *rgba8,
                       size_t size);

  int (*pipeline_create)(kage_rhi_device *device,
                         const kage_rhi_pipeline_desc *desc,
                         kage_rhi_pipeline **out_pipeline);
  void (*pipeline_destroy)(kage_rhi_pipeline *pipeline);
} kage_rhi_vtable;

#ifdef __cplusplus
}
#endif

#endif /* KAGE_RHI_H */
