/**
 * @file test_rhi_null.c
 * @brief Null-RHI: smoke, ABI edge cases, clear/present.
 */

#include "kage/api.h"
#include "kage/plugin.h"
#include "kage/rhi/rhi.h"

#include <stdio.h>
#include <string.h>

static int g_failures;

static void expect(int cond, const char *msg) {
  if (!cond) {
    fprintf(stderr, "FAIL: %s\n", msg);
    g_failures++;
  }
}

const kage_plugin_desc *kage_plugin_entry(void);

static const kage_rhi_vtable *load_rhi(kage_runtime *rt,
                                       kage_plugin_manager *mgr) {
  expect(kage_api_init(rt, 4096) == 0, "api_init");
  kage_plugin_manager_init(mgr, &rt->api);
  expect(kage_plugin_register_static(mgr, kage_plugin_entry) == KAGE_PLUGIN_OK,
         "register rhi_null");
  expect(rt->api.rhi != NULL, "rhi set");
  return rt->api.rhi;
}

static void test_rhi_register_and_smoke(void) {
  kage_runtime rt;
  kage_plugin_manager mgr;
  const kage_rhi_vtable *rhi;
  kage_rhi_device *device = NULL;
  kage_rhi_swapchain *sc = NULL;
  kage_rhi_cmd *cmd = NULL;
  kage_rhi_device_desc desc;
  kage_rhi_clear clear;

  rhi = load_rhi(&rt, &mgr);
  expect(rhi->cmd_clear != NULL, "cmd_clear");
  expect(rhi->swapchain_present != NULL, "swapchain_present");

  desc.app_name = "test_rhi_null";
  desc.enable_validation = 0u;
  expect(rhi->device_create(&desc, &device) == 0, "device_create ok");
  expect(device != NULL, "device non-null");
  expect(rhi->swapchain_create(device, NULL, 64u, 64u, &sc) == 0,
         "swapchain_create ok");
  expect(rhi->cmd_begin(device, sc, &cmd) == 0, "cmd_begin ok");
  clear.r = 0.1f;
  clear.g = 0.2f;
  clear.b = 0.3f;
  clear.a = 1.0f;
  expect(rhi->cmd_clear(cmd, &clear) == 0, "cmd_clear ok");
  {
    kage_rhi_buffer *vbo = NULL;
    kage_rhi_pipeline *pipe = NULL;
    kage_rhi_pipeline_desc pdesc;
    float verts[15];
    memset(&pdesc, 0, sizeof(pdesc));
    memset(verts, 0, sizeof(verts));
    expect(rhi->buffer_create(device, sizeof(verts), KAGE_RHI_BUFFER_VERTEX,
                              &vbo) == 0,
           "vbo");
    expect(rhi->buffer_write(vbo, verts, sizeof(verts)) == 0, "vbo write");
    expect(rhi->pipeline_create(device, &pdesc, &pipe) == 0, "pipeline");
    expect(rhi->cmd_bind_texture(cmd, NULL) == 0, "bind white");
    expect(rhi->cmd_set_translation(cmd, 0.1f, -0.05f) == 0, "translation");
    expect(rhi->cmd_draw(cmd, pipe, vbo, 3u) == 0, "draw");
    {
      kage_rhi_texture *tex = NULL;
      unsigned char px[4] = {255u, 0u, 0u, 255u};
      expect(rhi->texture_create(device, 1u, 1u, KAGE_RHI_FORMAT_RGBA8_UNORM,
                                 &tex) == 0,
             "tex create");
      expect(rhi->texture_write(tex, px, 4u) == 0, "tex write");
      expect(rhi->cmd_bind_texture(cmd, tex) == 0, "bind tex");
      expect(rhi->cmd_draw(cmd, pipe, vbo, 3u) == 0, "draw textured");
      rhi->texture_destroy(tex);
    }
    rhi->pipeline_destroy(pipe);
    rhi->buffer_destroy(vbo);
  }
  expect(rhi->cmd_end_submit(cmd) == 0, "cmd_end_submit ok");
  expect(rhi->swapchain_present(sc) == 0, "present ok");
  expect(rhi->swapchain_resize(sc, 128u, 96u) == 0, "resize");
  rhi->swapchain_destroy(sc);
  rhi->device_destroy(device);

  kage_plugin_manager_shutdown(&mgr);
  expect(rt.api.rhi == NULL, "rhi cleared on shutdown");
  kage_api_shutdown(&rt);
}

static void test_rhi_edge_cases(void) {
  kage_runtime rt;
  kage_plugin_manager mgr;
  const kage_rhi_vtable *rhi;
  kage_rhi_device *device = NULL;
  kage_rhi_device *device2 = NULL;
  kage_rhi_swapchain *sc = NULL;
  kage_rhi_cmd *cmd = NULL;
  kage_rhi_device_desc desc;
  kage_rhi_clear clear;

  rhi = load_rhi(&rt, &mgr);
  desc.app_name = "edge";
  desc.enable_validation = 0u;

  expect(rhi->device_create(NULL, &device) == -1, "device_create NULL desc");
  expect(rhi->device_create(&desc, NULL) == -1, "device_create NULL out");
  expect(rhi->device_create(&desc, &device) == 0, "device_create");
  expect(rhi->device_create(&desc, &device2) == -1, "double device_create");

  expect(rhi->swapchain_create(device, NULL, 0u, 64u, &sc) == -1, "width 0");
  expect(rhi->swapchain_create(device, NULL, 64u, 0u, &sc) == -1, "height 0");
  expect(rhi->swapchain_create(NULL, NULL, 64u, 64u, &sc) == -1,
         "swapchain NULL device");
  expect(rhi->swapchain_create((kage_rhi_device *)(void *)0x1, NULL, 64u, 64u,
                               &sc) == -1,
         "foreign device rejected");
  expect(rhi->swapchain_create(device, NULL, 64u, 64u, NULL) == -1,
         "swapchain NULL out");
  expect(rhi->swapchain_create(device, NULL, 64u, 64u, &sc) == 0,
         "swapchain ok");

  expect(rhi->cmd_begin(NULL, sc, &cmd) == -1, "cmd_begin NULL device");
  expect(rhi->cmd_begin(device, sc, NULL) == -1, "cmd_begin NULL out");
  expect(rhi->cmd_begin(device, NULL, &cmd) == 0, "cmd_begin NULL sc ok");
  expect(rhi->cmd_clear(NULL, &clear) == -1, "cmd_clear NULL cmd");
  clear.r = clear.g = clear.b = 0.0f;
  clear.a = 1.0f;
  expect(rhi->cmd_clear(cmd, NULL) == -1, "cmd_clear NULL color");
  expect(rhi->cmd_clear(cmd, &clear) == 0, "cmd_clear ok");
  expect(rhi->cmd_end_submit(NULL) == -1, "cmd_end NULL");
  expect(rhi->cmd_end_submit(cmd) == 0, "cmd_end ok");

  expect(rhi->swapchain_present(NULL) == -1, "present NULL");
  expect(rhi->swapchain_present(sc) == 0, "present ok");

  rhi->device_destroy(NULL);
  rhi->swapchain_destroy(NULL);
  rhi->buffer_destroy(NULL);
  rhi->texture_destroy(NULL);
  rhi->pipeline_destroy(NULL);

  /* Destroy device while swapchain alive — cascade reset. */
  rhi->device_destroy(device);
  expect(rhi->swapchain_present(sc) == -1, "present after device destroy");

  kage_plugin_manager_shutdown(&mgr);
  kage_api_shutdown(&rt);
}

static void test_rhi_double_register_fails(void) {
  kage_runtime rt;
  kage_plugin_manager mgr;

  expect(kage_api_init(&rt, 4096) == 0, "api_init");
  kage_plugin_manager_init(&mgr, &rt.api);
  expect(kage_plugin_register_static(&mgr, kage_plugin_entry) == KAGE_PLUGIN_OK,
         "first register");
  expect(kage_plugin_register_static(&mgr, kage_plugin_entry) ==
             KAGE_PLUGIN_ERR_INIT,
         "second register rejected");
  kage_plugin_manager_shutdown(&mgr);
  kage_api_shutdown(&rt);
}

int main(void) {
  test_rhi_register_and_smoke();
  test_rhi_edge_cases();
  test_rhi_double_register_fails();
  if (g_failures != 0) {
    fprintf(stderr, "%d failures\n", g_failures);
    return 1;
  }
  printf("test_rhi_null: ok\n");
  return 0;
}
