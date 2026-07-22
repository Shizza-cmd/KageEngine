/**
 * @file test_texture_stb.c
 * @brief stb_image + null texture_write.
 */

#include "texture_stb.h"

#include "kage/api.h"
#include "kage/plugin.h"
#include "kage/rhi/rhi.h"

#include <stdio.h>

const kage_plugin_desc *kage_plugin_entry(void);

int main(void) {
  int w = 0;
  int h = 0;
  unsigned char *rgba;
  kage_runtime rt;
  kage_plugin_manager mgr;
  const kage_rhi_vtable *rhi;
  kage_rhi_device *device = NULL;
  kage_rhi_texture *tex = NULL;
  kage_rhi_device_desc desc;

  rgba = kage_texture_load_rgba("assets/pixel.png", &w, &h);
  if (rgba == NULL || w != 2 || h != 2) {
    fprintf(stderr, "FAIL: stb load %dx%d\n", w, h);
    return 1;
  }

  if (kage_api_init(&rt, 4096) != 0) {
    kage_texture_free(rgba);
    return 1;
  }
  kage_plugin_manager_init(&mgr, &rt.api);
  if (kage_plugin_register_static(&mgr, kage_plugin_entry) != KAGE_PLUGIN_OK) {
    kage_texture_free(rgba);
    kage_api_shutdown(&rt);
    return 1;
  }
  rhi = rt.api.rhi;
  desc.app_name = "tex";
  desc.enable_validation = 0u;
  if (rhi->device_create(&desc, &device) != 0 ||
      rhi->texture_create(device, (uint32_t)w, (uint32_t)h,
                          KAGE_RHI_FORMAT_RGBA8_UNORM, &tex) != 0 ||
      rhi->texture_write(tex, rgba, (size_t)w * (size_t)h * 4u) != 0) {
    fprintf(stderr, "FAIL: texture path\n");
    kage_texture_free(rgba);
    kage_plugin_manager_shutdown(&mgr);
    kage_api_shutdown(&rt);
    return 1;
  }
  {
    kage_rhi_cmd *cmd = NULL;
    if (rhi->cmd_begin(device, NULL, &cmd) != 0 ||
        rhi->cmd_bind_texture(cmd, tex) != 0 ||
        rhi->cmd_set_translation(cmd, 0.0f, 0.0f) != 0 ||
        rhi->cmd_end_submit(cmd) != 0) {
      fprintf(stderr, "FAIL: bind texture path\n");
      rhi->texture_destroy(tex);
      rhi->device_destroy(device);
      kage_texture_free(rgba);
      kage_plugin_manager_shutdown(&mgr);
      kage_api_shutdown(&rt);
      return 1;
    }
  }
  rhi->texture_destroy(tex);
  rhi->device_destroy(device);
  kage_plugin_manager_shutdown(&mgr);
  kage_api_shutdown(&rt);
  kage_texture_free(rgba);
  printf("test_texture_stb: ok\n");
  return 0;
}
