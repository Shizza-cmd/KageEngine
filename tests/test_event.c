/**
 * @file test_event.c
 * @brief Тесты порядка publish и лимита подписок.
 */

#include "kage/event.h"

#include <stdio.h>

static int g_failures;
static int g_order[8];
static int g_order_n;

static void expect(int cond, const char *msg) {
  if (!cond) {
    fprintf(stderr, "FAIL: %s\n", msg);
    g_failures++;
  }
}

static void on_a(uint32_t event_id, void *user_data, const void *payload) {
  (void)event_id;
  (void)payload;
  (void)user_data;
  if (g_order_n < 8) {
    g_order[g_order_n++] = 1;
  }
}

static void on_b(uint32_t event_id, void *user_data, const void *payload) {
  (void)event_id;
  (void)payload;
  (void)user_data;
  if (g_order_n < 8) {
    g_order[g_order_n++] = 2;
  }
}

static void test_order(void) {
  kage_event_bus bus;
  kage_event_bus_init(&bus);
  g_order_n = 0;
  expect(kage_event_subscribe(&bus, KAGE_EVENT_FRAME, on_a, NULL) == 0,
         "sub a");
  expect(kage_event_subscribe(&bus, KAGE_EVENT_FRAME, on_b, NULL) == 1,
         "sub b");
  expect(kage_event_publish(&bus, KAGE_EVENT_FRAME, NULL) == 2, "publish 2");
  expect(g_order_n == 2 && g_order[0] == 1 && g_order[1] == 2, "call order");
}

static void test_unsubscribe(void) {
  kage_event_bus bus;
  kage_event_bus_init(&bus);
  g_order_n = 0;
  int a = kage_event_subscribe(&bus, KAGE_EVENT_FRAME, on_a, NULL);
  int b = kage_event_subscribe(&bus, KAGE_EVENT_FRAME, on_b, NULL);
  expect(a >= 0 && b >= 0, "subs");
  expect(kage_event_unsubscribe(&bus, a) == 0, "unsub a");
  expect(kage_event_publish(&bus, KAGE_EVENT_FRAME, NULL) == 1, "only b");
  expect(g_order_n == 1 && g_order[0] == 2, "only b called");
}

static void test_reuse_inactive_slot(void) {
  kage_event_bus bus;
  kage_event_bus_init(&bus);
  g_order_n = 0;
  int a = kage_event_subscribe(&bus, KAGE_EVENT_FRAME, on_a, NULL);
  expect(a == 0, "first slot");
  expect(kage_event_unsubscribe(&bus, a) == 0, "unsub");
  int reused = kage_event_subscribe(&bus, KAGE_EVENT_FRAME, on_b, NULL);
  expect(reused == 0, "reuses inactive index");
  expect(kage_event_publish(&bus, KAGE_EVENT_FRAME, NULL) == 1, "one call");
  expect(g_order_n == 1 && g_order[0] == 2, "b called");
}

int main(void) {
  test_order();
  test_unsubscribe();
  test_reuse_inactive_slot();
  if (g_failures != 0) {
    fprintf(stderr, "%d failures\n", g_failures);
    return 1;
  }
  printf("test_event: ok\n");
  return 0;
}
