/**
 * @file test_rhi_vulkan.c
 * @brief Vulkan RHI: device smoke и краевые случаи (без окна).
 */

#include "kage/api.h"
#include "kage/plugin.h"
#include "kage/rhi/rhi.h"

#include <stdio.h>
#include <stdlib.h>

static int g_failures;
static int g_skip;

static void expect(int cond, const char *msg) {
  if (!cond) {
    fprintf(stderr, "FAIL: %s\n", msg);
    g_failures++;
  }
}

const kage_plugin_desc *kage_plugin_entry(void);

static const kage_rhi_vtable *load_vk(kage_runtime *rt,
                                      kage_plugin_manager *mgr) {
  expect(kage_api_init(rt, 4096) == 0, "api_init");
  kage_plugin_manager_init(mgr, &rt->api);
  expect(kage_plugin_register_static(mgr, kage_plugin_entry) == KAGE_PLUGIN_OK,
         "register rhi_vulkan");
  expect(rt->api.rhi != NULL, "rhi set");
  return rt->api.rhi;
}

static void test_device_smoke(void) {
  kage_runtime rt;
  kage_plugin_manager mgr;
  const kage_rhi_vtable *rhi;
  kage_rhi_device *device = NULL;
  kage_rhi_device_desc desc;

  rhi = load_vk(&rt, &mgr);
  desc.app_name = "test_rhi_vulkan";
  desc.enable_validation = 0u;
  if (rhi->device_create(&desc, &device) != 0) {
    fprintf(stderr, "SKIP: no usable Vulkan device\n");
    g_skip = 1;
    kage_plugin_manager_shutdown(&mgr);
    kage_api_shutdown(&rt);
    return;
  }
  expect(device != NULL, "device non-null");
  rhi->device_destroy(device);
  kage_plugin_manager_shutdown(&mgr);
  kage_api_shutdown(&rt);
}

static void test_validation_layer(void) {
  kage_runtime rt;
  kage_plugin_manager mgr;
  const kage_rhi_vtable *rhi;
  kage_rhi_device *device = NULL;
  kage_rhi_device_desc desc;

  if (g_skip) {
    return;
  }

  rhi = load_vk(&rt, &mgr);
  desc.app_name = "test_validation";
  desc.enable_validation = 1u;
  /* Слой установлен в CI/dev; при отсутствии — ожидаем -1. */
  if (rhi->device_create(&desc, &device) == 0) {
    expect(device != NULL, "validation device");
    rhi->device_destroy(device);
  } else {
    fprintf(stderr, "INFO: validation create failed (layer may be absent)\n");
  }
  kage_plugin_manager_shutdown(&mgr);
  kage_api_shutdown(&rt);
}

static void test_edge_cases(void) {
  kage_runtime rt;
  kage_plugin_manager mgr;
  const kage_rhi_vtable *rhi;
  kage_rhi_device *device = NULL;
  kage_rhi_device *device2 = NULL;
  kage_rhi_swapchain *sc = NULL;
  kage_rhi_cmd *cmd = NULL;
  kage_rhi_buffer *buf = NULL;
  kage_rhi_pipeline *pipe = NULL;
  kage_rhi_device_desc desc;
  kage_rhi_clear clear;

  if (g_skip) {
    return;
  }

  rhi = load_vk(&rt, &mgr);
  desc.app_name = "edges";
  desc.enable_validation = 0u;

  expect(rhi->device_create(NULL, &device) == -1, "NULL desc");
  expect(rhi->device_create(&desc, NULL) == -1, "NULL out");
  expect(rhi->device_create(&desc, &device) == 0, "device_create");
  expect(rhi->device_create(&desc, &device2) == -1, "double device");

  expect(rhi->swapchain_create(device, NULL, 64u, 64u, &sc) == -1,
         "NULL window");
  expect(rhi->swapchain_create(device, NULL, 0u, 64u, &sc) == -1, "width 0");
  expect(rhi->cmd_begin(device, NULL, &cmd) == -1, "NULL swapchain");
  expect(rhi->swapchain_present(NULL) == -1, "present NULL");
  expect(rhi->cmd_clear(NULL, &clear) == -1, "clear NULL cmd");
  expect(rhi->buffer_create(device, 64u, 0u, &buf) == -1, "buffer bad usage");
  expect(rhi->pipeline_create(device, NULL, &pipe) == -1, "pipeline NULL desc");
  expect(rhi->buffer_create(device, 64u, KAGE_RHI_BUFFER_VERTEX, &buf) == 0,
         "vertex buffer");
  expect(buf != NULL, "vertex buffer non-null");
  rhi->buffer_destroy(buf);

  rhi->device_destroy(NULL);
  rhi->swapchain_destroy(NULL);
  /* Destroy device while no swapchain — ok. */
  rhi->device_destroy(device);

  kage_plugin_manager_shutdown(&mgr);
  kage_api_shutdown(&rt);
}

int main(void) {
  int require_gpu = 0;
#if defined(_MSC_VER)
  {
    char *buf = NULL;
    size_t len = 0u;
    if (_dupenv_s(&buf, &len, "KAGE_TEST_REQUIRE_GPU") == 0 && buf != NULL &&
        buf[0] == '1') {
      require_gpu = 1;
    }
    free(buf);
  }
#else
  {
    const char *v = getenv("KAGE_TEST_REQUIRE_GPU");
    require_gpu = (v != NULL && v[0] == '1') ? 1 : 0;
  }
#endif

  test_device_smoke();
  if (g_skip && require_gpu != 0) {
    fprintf(stderr, "KAGE_TEST_REQUIRE_GPU=1 but no device\n");
    return 1;
  }
  test_validation_layer();
  test_edge_cases();

  if (g_failures != 0) {
    fprintf(stderr, "%d failures\n", g_failures);
    return 1;
  }
  printf("test_rhi_vulkan: ok%s\n", g_skip ? " (skipped device tests)" : "");
  return 0;
}
