/**
 * @file rhi_null.c
 * @brief Null-backend RHI: все вызовы success/no-op, без malloc в кадре.
 */

#include "kage/log.h"
#include "kage/plugin.h"
#include "kage/rhi/rhi.h"

#include <stddef.h>
#include <stdint.h>

static kage_api *g_api;

/* Статические opaque-объекты: malloc только запрещён в кадре (JPL №3). */
struct kage_rhi_device {
  int alive;
};
struct kage_rhi_swapchain {
  int alive;
  uint32_t width;
  uint32_t height;
};
struct kage_rhi_cmd {
  int alive;
  int cleared;
};
struct kage_rhi_buffer {
  int alive;
  size_t size;
};
struct kage_rhi_texture {
  int alive;
};
struct kage_rhi_pipeline {
  int alive;
};

static kage_rhi_device g_device;
static kage_rhi_swapchain g_swapchain;
static kage_rhi_cmd g_cmd;
static kage_rhi_buffer g_buffer;
static kage_rhi_buffer g_index_buffer;
static kage_rhi_texture g_texture;
static kage_rhi_pipeline g_pipeline;

static void null_reset_resources(void) {
  g_swapchain.alive = 0;
  g_swapchain.width = 0u;
  g_swapchain.height = 0u;
  g_cmd.alive = 0;
  g_cmd.cleared = 0;
  g_buffer.alive = 0;
  g_buffer.size = 0u;
  g_index_buffer.alive = 0;
  g_index_buffer.size = 0u;
  g_texture.alive = 0;
  g_pipeline.alive = 0;
}

static int null_device_create(const kage_rhi_device_desc *desc,
                              kage_rhi_device **out_device) {
  if (desc == NULL || out_device == NULL || g_device.alive) {
    return -1;
  }
  g_device.alive = 1;
  *out_device = &g_device;
  return 0;
}

static void null_device_destroy(kage_rhi_device *device) {
  if (device == NULL || device != &g_device) {
    return;
  }
  null_reset_resources();
  g_device.alive = 0;
}

static int null_swapchain_create(kage_rhi_device *device, void *window_handle,
                                 uint32_t width, uint32_t height,
                                 kage_rhi_swapchain **out_swapchain) {
  (void)window_handle;
  if (device == NULL || device != &g_device || !g_device.alive ||
      out_swapchain == NULL || width == 0u || height == 0u ||
      g_swapchain.alive) {
    return -1;
  }
  g_swapchain.alive = 1;
  g_swapchain.width = width;
  g_swapchain.height = height;
  *out_swapchain = &g_swapchain;
  return 0;
}

static void null_swapchain_destroy(kage_rhi_swapchain *swapchain) {
  if (swapchain == NULL || swapchain != &g_swapchain) {
    return;
  }
  if (g_cmd.alive) {
    g_cmd.alive = 0;
    g_cmd.cleared = 0;
  }
  g_swapchain.alive = 0;
  g_swapchain.width = 0u;
  g_swapchain.height = 0u;
}

static int null_swapchain_present(kage_rhi_swapchain *swapchain) {
  if (swapchain == NULL || swapchain != &g_swapchain || !g_swapchain.alive) {
    return -1;
  }
  return 0;
}

static int null_swapchain_resize(kage_rhi_swapchain *swapchain, uint32_t width,
                                 uint32_t height) {
  if (swapchain == NULL || swapchain != &g_swapchain || !g_swapchain.alive) {
    return -1;
  }
  if (width == 0u || height == 0u) {
    return 1;
  }
  g_swapchain.width = width;
  g_swapchain.height = height;
  return 0;
}

static int null_cmd_begin(kage_rhi_device *device,
                          kage_rhi_swapchain *swapchain,
                          kage_rhi_cmd **out_cmd) {
  (void)swapchain;
  if (device == NULL || device != &g_device || out_cmd == NULL ||
      !g_device.alive || g_cmd.alive) {
    return -1;
  }
  g_cmd.alive = 1;
  g_cmd.cleared = 0;
  *out_cmd = &g_cmd;
  return 0;
}

static int null_cmd_clear(kage_rhi_cmd *cmd, const kage_rhi_clear *color) {
  if (cmd == NULL || cmd != &g_cmd || !g_cmd.alive || color == NULL) {
    return -1;
  }
  g_cmd.cleared = 1;
  return 0;
}

static int null_cmd_draw(kage_rhi_cmd *cmd, kage_rhi_pipeline *pipeline,
                         kage_rhi_buffer *vertex_buffer,
                         uint32_t vertex_count) {
  if (cmd == NULL || cmd != &g_cmd || !g_cmd.alive || !g_cmd.cleared ||
      pipeline == NULL || pipeline != &g_pipeline || !g_pipeline.alive ||
      vertex_buffer == NULL || vertex_buffer != &g_buffer || !g_buffer.alive ||
      vertex_count == 0u) {
    return -1;
  }
  return 0;
}

static int null_cmd_draw_indexed(kage_rhi_cmd *cmd, kage_rhi_pipeline *pipeline,
                                 kage_rhi_buffer *vertex_buffer,
                                 kage_rhi_buffer *index_buffer,
                                 uint32_t index_count) {
  if (cmd == NULL || cmd != &g_cmd || !g_cmd.alive || !g_cmd.cleared ||
      pipeline == NULL || pipeline != &g_pipeline || !g_pipeline.alive ||
      vertex_buffer == NULL || vertex_buffer != &g_buffer || !g_buffer.alive ||
      index_buffer == NULL || index_buffer != &g_index_buffer ||
      !g_index_buffer.alive || index_count == 0u) {
    return -1;
  }
  return 0;
}

static int null_cmd_bind_texture(kage_rhi_cmd *cmd, kage_rhi_texture *texture) {
  if (cmd == NULL || cmd != &g_cmd || !g_cmd.alive) {
    return -1;
  }
  if (texture != NULL && (texture != &g_texture || !g_texture.alive)) {
    return -1;
  }
  return 0;
}

static int null_cmd_set_translation(kage_rhi_cmd *cmd, float x, float y) {
  (void)x;
  (void)y;
  if (cmd == NULL || cmd != &g_cmd || !g_cmd.alive) {
    return -1;
  }
  return 0;
}

static int null_cmd_end_submit(kage_rhi_cmd *cmd) {
  if (cmd == NULL || cmd != &g_cmd || !g_cmd.alive) {
    return -1;
  }
  g_cmd.alive = 0;
  g_cmd.cleared = 0;
  return 0;
}

static int null_buffer_create(kage_rhi_device *device, size_t size,
                              uint32_t usage, kage_rhi_buffer **out_buffer) {
  kage_rhi_buffer *buf;
  if (device == NULL || device != &g_device || !g_device.alive ||
      out_buffer == NULL || size == 0u) {
    return -1;
  }
  if ((usage & KAGE_RHI_BUFFER_VERTEX) != 0u) {
    if (g_buffer.alive) {
      return -1;
    }
    buf = &g_buffer;
  } else if ((usage & KAGE_RHI_BUFFER_INDEX) != 0u) {
    if (g_index_buffer.alive) {
      return -1;
    }
    buf = &g_index_buffer;
  } else {
    return -1;
  }
  buf->alive = 1;
  buf->size = size;
  *out_buffer = buf;
  return 0;
}

static void null_buffer_destroy(kage_rhi_buffer *buffer) {
  if (buffer == NULL) {
    return;
  }
  if (buffer == &g_buffer || buffer == &g_index_buffer) {
    buffer->alive = 0;
    buffer->size = 0u;
  }
}

static int null_buffer_write(kage_rhi_buffer *buffer, const void *data,
                             size_t size) {
  if (buffer == NULL || data == NULL || size == 0u || !buffer->alive ||
      size > buffer->size) {
    return -1;
  }
  return 0;
}

static int null_texture_create(kage_rhi_device *device, uint32_t width,
                               uint32_t height, uint32_t format,
                               kage_rhi_texture **out_texture) {
  (void)format;
  if (device == NULL || device != &g_device || !g_device.alive ||
      out_texture == NULL || width == 0u || height == 0u || g_texture.alive) {
    return -1;
  }
  g_texture.alive = 1;
  *out_texture = &g_texture;
  return 0;
}

static void null_texture_destroy(kage_rhi_texture *texture) {
  if (texture == NULL || texture != &g_texture) {
    return;
  }
  g_texture.alive = 0;
}

static int null_texture_write(kage_rhi_texture *texture, const void *rgba8,
                              size_t size) {
  if (texture == NULL || texture != &g_texture || !g_texture.alive ||
      rgba8 == NULL || size == 0u) {
    return -1;
  }
  return 0;
}

static int null_pipeline_create(kage_rhi_device *device,
                                const kage_rhi_pipeline_desc *desc,
                                kage_rhi_pipeline **out_pipeline) {
  if (device == NULL || device != &g_device || !g_device.alive ||
      desc == NULL || out_pipeline == NULL || g_pipeline.alive) {
    return -1;
  }
  g_pipeline.alive = 1;
  *out_pipeline = &g_pipeline;
  return 0;
}

static void null_pipeline_destroy(kage_rhi_pipeline *pipeline) {
  if (pipeline == NULL || pipeline != &g_pipeline) {
    return;
  }
  g_pipeline.alive = 0;
}

static const kage_rhi_vtable g_null_vtable = {
    .device_create = null_device_create,
    .device_destroy = null_device_destroy,
    .swapchain_create = null_swapchain_create,
    .swapchain_destroy = null_swapchain_destroy,
    .swapchain_present = null_swapchain_present,
    .swapchain_resize = null_swapchain_resize,
    .cmd_begin = null_cmd_begin,
    .cmd_clear = null_cmd_clear,
    .cmd_draw = null_cmd_draw,
    .cmd_draw_indexed = null_cmd_draw_indexed,
    .cmd_bind_texture = null_cmd_bind_texture,
    .cmd_set_translation = null_cmd_set_translation,
    .cmd_end_submit = null_cmd_end_submit,
    .buffer_create = null_buffer_create,
    .buffer_destroy = null_buffer_destroy,
    .buffer_write = null_buffer_write,
    .texture_create = null_texture_create,
    .texture_destroy = null_texture_destroy,
    .texture_write = null_texture_write,
    .pipeline_create = null_pipeline_create,
    .pipeline_destroy = null_pipeline_destroy,
};

static int rhi_null_init(kage_api *api) {
  if (api == NULL) {
    return -1;
  }
  if (api->rhi != NULL) {
    return -1;
  }
  g_device.alive = 0;
  null_reset_resources();
  g_api = api;
  api->rhi = &g_null_vtable;
  if (api->log_write != NULL && api->log != NULL) {
    api->log_write(api->log, KAGE_LOG_INFO, "rhi_null: init ok");
  }
  return 0;
}

static void rhi_null_shutdown(void) {
  if (g_api != NULL) {
    if (g_api->rhi == &g_null_vtable) {
      g_api->rhi = NULL;
    }
    if (g_api->log_write != NULL && g_api->log != NULL) {
      g_api->log_write(g_api->log, KAGE_LOG_INFO, "rhi_null: shutdown");
    }
  }
  g_device.alive = 0;
  null_reset_resources();
  g_api = NULL;
}

static const kage_plugin_desc g_rhi_null_desc = {
    .abi_version = KAGE_ABI_VERSION,
    .name = "rhi_null",
    .init = rhi_null_init,
    .tick = NULL,
    .shutdown = rhi_null_shutdown,
};

KAGE_PLUGIN_EXPORT const kage_plugin_desc *kage_plugin_entry(void) {
  return &g_rhi_null_desc;
}
