/**
 * @file test_plugin.c
 * @brief Тесты ABI mismatch и static registry.
 */

#include "kage/api.h"
#include "kage/plugin.h"

#include <stdio.h>

static int g_failures;
static int g_inited;

static void expect(int cond, const char *msg) {
  if (!cond) {
    fprintf(stderr, "FAIL: %s\n", msg);
    g_failures++;
  }
}

static int good_init(kage_api *api) {
  (void)api;
  g_inited = 1;
  return 0;
}

static void good_shutdown(void) {
  g_inited = 0;
}

static const kage_plugin_desc g_good = {
    .abi_version = KAGE_ABI_VERSION,
    .name = "good",
    .init = good_init,
    .tick = NULL,
    .shutdown = good_shutdown,
};

static const kage_plugin_desc g_bad_abi = {
    .abi_version = KAGE_ABI_VERSION + 99u,
    .name = "bad",
    .init = good_init,
    .tick = NULL,
    .shutdown = NULL,
};

static const kage_plugin_desc *entry_good(void) {
  return &g_good;
}

static const kage_plugin_desc *entry_bad(void) {
  return &g_bad_abi;
}

static void test_static_ok(void) {
  kage_runtime rt;
  expect(kage_api_init(&rt, 4096) == 0, "api_init");
  kage_plugin_manager mgr;
  kage_plugin_manager_init(&mgr, &rt.api);
  g_inited = 0;
  expect(kage_plugin_register_static(&mgr, entry_good) == KAGE_PLUGIN_OK,
         "register good");
  expect(g_inited == 1, "init called");
  kage_plugin_manager_shutdown(&mgr);
  expect(g_inited == 0, "shutdown called");
  kage_api_shutdown(&rt);
}

static void test_abi_mismatch(void) {
  kage_runtime rt;
  expect(kage_api_init(&rt, 4096) == 0, "api_init");
  kage_plugin_manager mgr;
  kage_plugin_manager_init(&mgr, &rt.api);
  expect(kage_plugin_register_static(&mgr, entry_bad) == KAGE_PLUGIN_ERR_ABI,
         "abi mismatch");
  kage_plugin_manager_shutdown(&mgr);
  kage_api_shutdown(&rt);
}

int main(void) {
  test_static_ok();
  test_abi_mismatch();
  if (g_failures != 0) {
    fprintf(stderr, "%d failures\n", g_failures);
    return 1;
  }
  printf("test_plugin: ok\n");
  return 0;
}
