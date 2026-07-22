/**
 * @file test_rhi_vulkan_present.c
 * @brief SDL window + Vulkan clear/present (под xvfb-run в CI).
 */

#include "window_sdl.h"

#include "kage/api.h"
#include "kage/plugin.h"
#include "kage/rhi/rhi.h"

#include "../shaders/tri_tex_spirv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures;

static void expect(int cond, const char *msg) {
  if (!cond) {
    fprintf(stderr, "FAIL: %s\n", msg);
    g_failures++;
  }
}

const kage_plugin_desc *kage_plugin_entry(void);

int main(void) {
  kage_runtime rt;
  kage_plugin_manager mgr;
  const kage_rhi_vtable *rhi;
  kage_window *window;
  kage_rhi_device *device = NULL;
  kage_rhi_swapchain *sc = NULL;
  kage_rhi_device_desc desc;
  kage_rhi_clear clear;
  uint32_t w = 320u;
  uint32_t h = 240u;
  int frame;

  /* DISPLAY нужен только на Unix (xvfb). На Windows SDL окно без него. */
#if !defined(_WIN32)
  if (getenv("DISPLAY") == NULL) {
    fprintf(stderr, "SKIP: DISPLAY not set (use xvfb-run)\n");
    return 77;
  }
#endif

  expect(kage_api_init(&rt, 4096) == 0, "api_init");
  kage_plugin_manager_init(&mgr, &rt.api);
  expect(kage_plugin_register_static(&mgr, kage_plugin_entry) == KAGE_PLUGIN_OK,
         "register");
  rhi = rt.api.rhi;
  expect(rhi != NULL, "rhi");

  window = kage_window_create("kage_present_test", w, h);
  if (window == NULL) {
    fprintf(stderr, "SKIP: window create failed\n");
    kage_plugin_manager_shutdown(&mgr);
    kage_api_shutdown(&rt);
    return 77;
  }

  desc.app_name = "present_test";
  desc.enable_validation = 0u;
  if (rhi->device_create(&desc, &device) != 0) {
    fprintf(stderr, "SKIP: device_create failed\n");
    kage_window_destroy(window);
    kage_plugin_manager_shutdown(&mgr);
    kage_api_shutdown(&rt);
    return 77;
  }

  expect(rhi->swapchain_create(device, kage_window_raw(window), w, h, &sc) == 0,
         "swapchain_create");
  if (sc == NULL) {
    rhi->device_destroy(device);
    kage_window_destroy(window);
    kage_plugin_manager_shutdown(&mgr);
    kage_api_shutdown(&rt);
    return g_failures != 0 ? 1 : 77;
  }

  clear.r = 0.2f;
  clear.g = 0.4f;
  clear.b = 0.8f;
  clear.a = 1.0f;

  {
    kage_rhi_buffer *vbo = NULL;
    kage_rhi_pipeline *pipe = NULL;
    kage_rhi_pipeline_desc pdesc;
    const float tri_verts[] = {
        0.0f, -0.5f, 1.0f,  0.2f, 0.2f, 0.5f, 0.5f, 0.2f,
        1.0f, 0.2f,  -0.5f, 0.5f, 0.2f, 0.2f, 1.0f,
    };
    expect(rhi->buffer_create(device, sizeof(tri_verts), KAGE_RHI_BUFFER_VERTEX,
                              &vbo) == 0,
           "vbo");
    expect(rhi->buffer_write(vbo, tri_verts, sizeof(tri_verts)) == 0, "write");
    memset(&pdesc, 0, sizeof(pdesc));
    pdesc.vs_spirv = kage_tri_tex_vert_spirv;
    pdesc.vs_bytes = kage_tri_tex_vert_spirv_WORDS * sizeof(uint32_t);
    pdesc.fs_spirv = kage_tri_tex_frag_spirv;
    pdesc.fs_bytes = kage_tri_tex_frag_spirv_WORDS * sizeof(uint32_t);
    expect(rhi->pipeline_create(device, &pdesc, &pipe) == 0, "pipeline");

    for (frame = 0; frame < 3; ++frame) {
      kage_rhi_cmd *cmd = NULL;
      expect(kage_window_poll(window) == 1, "poll");
      expect(rhi->cmd_begin(device, sc, &cmd) == 0, "cmd_begin");
      expect(rhi->cmd_clear(cmd, &clear) == 0, "cmd_clear");
      expect(rhi->cmd_bind_texture(cmd, NULL) == 0, "bind white");
      expect(rhi->cmd_set_translation(cmd, 0.05f * (float)frame, 0.0f) == 0,
             "translation");
      expect(rhi->cmd_draw(cmd, pipe, vbo, 3u) == 0, "draw");
      expect(rhi->cmd_end_submit(cmd) == 0, "cmd_end");
      expect(rhi->swapchain_present(sc) == 0, "present");
    }

    expect(rhi->swapchain_resize(sc, 400u, 300u) == 0, "resize");
    {
      kage_rhi_cmd *cmd = NULL;
      expect(rhi->cmd_begin(device, sc, &cmd) == 0, "begin after resize");
      expect(rhi->cmd_clear(cmd, &clear) == 0, "clear after resize");
      expect(rhi->cmd_bind_texture(cmd, NULL) == 0, "bind after resize");
      expect(rhi->cmd_set_translation(cmd, 0.0f, 0.0f) == 0,
             "trans after resize");
      expect(rhi->cmd_draw(cmd, pipe, vbo, 3u) == 0, "draw after resize");
      expect(rhi->cmd_end_submit(cmd) == 0, "end after resize");
      expect(rhi->swapchain_present(sc) == 0, "present after resize");
    }

    rhi->pipeline_destroy(pipe);
    rhi->buffer_destroy(vbo);
  }

  /* end без clear → hard reset → следующий кадр снова ok */
  {
    kage_rhi_cmd *cmd = NULL;
    expect(rhi->cmd_begin(device, sc, &cmd) == 0, "begin before bad end");
    expect(rhi->cmd_end_submit(cmd) != 0, "end without clear fails");
    expect(rhi->cmd_begin(device, sc, &cmd) == 0, "begin after hard reset");
    expect(rhi->cmd_clear(cmd, &clear) == 0, "clear after reset");
    expect(rhi->cmd_end_submit(cmd) == 0, "end after reset");
    expect(rhi->swapchain_present(sc) == 0, "present after reset");
  }

  rhi->swapchain_destroy(sc);
  rhi->device_destroy(device);
  kage_window_destroy(window);
  kage_plugin_manager_shutdown(&mgr);
  kage_api_shutdown(&rt);

  if (g_failures != 0) {
    fprintf(stderr, "%d failures\n", g_failures);
    return 1;
  }
  printf("test_rhi_vulkan_present: ok\n");
  return 0;
}
