/**
 * @file sample_plugin.c
 * @brief Демо-плагин: подписка на KAGE_EVENT_FRAME и лог через kage_api.
 */

#include "kage/event.h"
#include "kage/log.h"
#include "kage/plugin.h"

static kage_api *g_api;
static int g_sub = -1;

static void on_frame(uint32_t event_id, void *user_data, const void *payload) {
  (void)user_data;
  (void)event_id;
  const float dt = payload != NULL ? *(const float *)payload : 0.0f;
  if (g_api != NULL && g_api->log_write != NULL && g_api->log != NULL) {
    g_api->log_write(g_api->log, KAGE_LOG_INFO,
                     "sample_plugin: frame event dt=%.4f", (double)dt);
  }
}

static int sample_init(kage_api *api) {
  if (api == NULL || api->bus == NULL || api->subscribe == NULL ||
      api->log_write == NULL || api->log == NULL) {
    return -1;
  }
  g_api = api;
  g_sub = api->subscribe(api->bus, KAGE_EVENT_FRAME, on_frame, NULL);
  if (g_sub < 0) {
    return -1;
  }
  api->log_write(api->log, KAGE_LOG_INFO, "sample_plugin: init ok (sub=%d)",
                 g_sub);
  return 0;
}

static void sample_tick(float dt) {
  (void)dt;
}

static void sample_shutdown(void) {
  if (g_api != NULL && g_api->unsubscribe != NULL && g_api->bus != NULL &&
      g_sub >= 0) {
    (void)g_api->unsubscribe(g_api->bus, g_sub);
  }
  if (g_api != NULL && g_api->log_write != NULL && g_api->log != NULL) {
    g_api->log_write(g_api->log, KAGE_LOG_INFO, "sample_plugin: shutdown");
  }
  g_api = NULL;
  g_sub = -1;
}

static const kage_plugin_desc g_sample_desc = {
    .abi_version = KAGE_ABI_VERSION,
    .name = "sample",
    .init = sample_init,
    .tick = sample_tick,
    .shutdown = sample_shutdown,
};

__attribute__((visibility("default"))) const kage_plugin_desc *
kage_plugin_entry(void) {
  return &g_sample_desc;
}
