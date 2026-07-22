/**
 * @file event.c
 * @brief Реализация синхронного event bus.
 */

#include "kage/event.h"
#include "kage/assert.h"

void kage_event_bus_init(kage_event_bus *bus) {
  KAGE_REQUIRE(bus != NULL);
  bus->count = 0u;
  for (uint32_t i = 0u; i < KAGE_EVENT_MAX_SUBSCRIBERS; ++i) {
    bus->subs[i].event_id = 0u;
    bus->subs[i].fn = NULL;
    bus->subs[i].user_data = NULL;
    bus->subs[i].active = 0;
  }
}

int kage_event_subscribe(kage_event_bus *bus, uint32_t event_id,
                         kage_event_fn fn, void *user_data) {
  KAGE_REQUIRE(bus != NULL);
  KAGE_REQUIRE(fn != NULL);
  KAGE_REQUIRE(event_id != 0u);

  /* Переиспользуем неактивный слот, чтобы count не рос навсегда. */
  for (uint32_t i = 0u; i < bus->count && i < KAGE_EVENT_MAX_SUBSCRIBERS; ++i) {
    if (!bus->subs[i].active) {
      kage_event_sub *slot = &bus->subs[i];
      slot->event_id = event_id;
      slot->fn = fn;
      slot->user_data = user_data;
      slot->active = 1;
      return (int)i;
    }
  }

  if (bus->count >= KAGE_EVENT_MAX_SUBSCRIBERS) {
    return -1;
  }

  const int index = (int)bus->count;
  kage_event_sub *sub = &bus->subs[bus->count];
  sub->event_id = event_id;
  sub->fn = fn;
  sub->user_data = user_data;
  sub->active = 1;
  bus->count++;
  return index;
}

int kage_event_unsubscribe(kage_event_bus *bus, int sub_index) {
  KAGE_REQUIRE(bus != NULL);
  if (sub_index < 0 || (uint32_t)sub_index >= bus->count) {
    return -1;
  }
  bus->subs[sub_index].active = 0;
  bus->subs[sub_index].fn = NULL;
  bus->subs[sub_index].user_data = NULL;
  return 0;
}

int kage_event_publish(kage_event_bus *bus, uint32_t event_id,
                       const void *payload) {
  KAGE_REQUIRE(bus != NULL);
  KAGE_REQUIRE(event_id != 0u);

  int called = 0;
  /* Фиксированная верхняя граница: count <= KAGE_EVENT_MAX_SUBSCRIBERS. */
  for (uint32_t i = 0u; i < bus->count && i < KAGE_EVENT_MAX_SUBSCRIBERS; ++i) {
    kage_event_sub *sub = &bus->subs[i];
    if (sub->active && sub->event_id == event_id && sub->fn != NULL) {
      sub->fn(event_id, sub->user_data, payload);
      called++;
    }
  }
  return called;
}
