/**
 * @file test_ecs.c
 * @brief Flecs smoke: spawn, sleep, progress.
 */

#include "ecs_world.h"

#include <stdio.h>

static void count_pos(const kage_ecs_position *pos, void *user) {
  uint32_t *n = (uint32_t *)user;
  if (pos != NULL && n != NULL) {
    (*n)++;
  }
}

int main(void) {
  kage_ecs_world *world = kage_ecs_create();
  uint64_t a;
  uint64_t b;
  uint32_t active = 0u;

  if (world == NULL) {
    fprintf(stderr, "FAIL: create\n");
    return 1;
  }
  a = kage_ecs_spawn(world, 0.0f, 0.0f);
  b = kage_ecs_spawn(world, 1.0f, 2.0f);
  if (a == 0u || b == 0u) {
    fprintf(stderr, "FAIL: spawn\n");
    kage_ecs_destroy(world);
    return 1;
  }
  kage_ecs_progress(world, 1.0f / 60.0f, &active);
  if (active != 2u) {
    fprintf(stderr, "FAIL: active=%u want 2\n", active);
    kage_ecs_destroy(world);
    return 1;
  }
  if (kage_ecs_sleep(world, b) != 0) {
    fprintf(stderr, "FAIL: sleep\n");
    kage_ecs_destroy(world);
    return 1;
  }
  kage_ecs_progress(world, 1.0f / 60.0f, &active);
  if (active != 1u) {
    fprintf(stderr, "FAIL: after sleep active=%u\n", active);
    kage_ecs_destroy(world);
    return 1;
  }
  if (kage_ecs_wake(world, b) != 0) {
    fprintf(stderr, "FAIL: wake\n");
    kage_ecs_destroy(world);
    return 1;
  }
  kage_ecs_progress(world, 1.0f / 60.0f, &active);
  if (active != 2u) {
    fprintf(stderr, "FAIL: after wake active=%u\n", active);
    kage_ecs_destroy(world);
    return 1;
  }
  {
    uint32_t seen = 0u;
    kage_ecs_foreach_position(world, count_pos, &seen);
    if (seen != 2u) {
      fprintf(stderr, "FAIL: foreach seen=%u\n", seen);
      kage_ecs_destroy(world);
      return 1;
    }
  }
  kage_ecs_destroy(world);
  printf("test_ecs: ok\n");
  return 0;
}
