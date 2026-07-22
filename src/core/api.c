/**
 * @file api.c
 * @brief Сборка kage_api и lifecycle runtime.
 */

#include "kage/api.h"
#include "kage/assert.h"

#include <string.h>

int kage_api_init(kage_runtime *rt, size_t arena_bytes) {
  KAGE_REQUIRE(rt != NULL);
  KAGE_REQUIRE(arena_bytes > 0u);

  memset(rt, 0, sizeof(*rt));

  if (kage_arena_init(&rt->frame_arena, arena_bytes) != 0) {
    return -1;
  }
  kage_log_init(&rt->log, KAGE_LOG_INFO);
  kage_event_bus_init(&rt->bus);

  rt->api.abi_version = KAGE_ABI_VERSION;
  rt->api.frame_arena = &rt->frame_arena;
  rt->api.log = &rt->log;
  rt->api.bus = &rt->bus;
  rt->api.rhi = NULL;
  rt->api.arena_alloc = kage_arena_alloc;
  rt->api.arena_reset = kage_arena_reset;
  rt->api.log_write = kage_log_write;
  rt->api.subscribe = kage_event_subscribe;
  rt->api.unsubscribe = kage_event_unsubscribe;
  rt->api.publish = kage_event_publish;
  rt->initialized = 1;
  return 0;
}

void kage_api_shutdown(kage_runtime *rt) {
  KAGE_REQUIRE(rt != NULL);
  if (!rt->initialized) {
    return;
  }
  kage_arena_shutdown(&rt->frame_arena);
  memset(rt, 0, sizeof(*rt));
}
