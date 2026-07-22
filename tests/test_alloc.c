/**
 * @file test_alloc.c
 * @brief Тесты arena и pool.
 */

#include "kage/alloc.h"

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

static void test_arena_reset(void) {
  kage_arena arena;
  expect(kage_arena_init(&arena, 256) == 0, "arena_init");
  void *a = kage_arena_alloc(&arena, 64, 8);
  expect(a != NULL, "arena_alloc first");
  kage_arena_reset(&arena);
  void *b = kage_arena_alloc(&arena, 64, 8);
  expect(b != NULL, "arena_alloc after reset");
  expect(a == b, "arena reuses base after reset");
  kage_arena_shutdown(&arena);
}

static void test_pool_reuse(void) {
  kage_pool pool;
  expect(kage_pool_init(&pool, 32, 4) == 0, "pool_init");
  void *p1 = kage_pool_alloc(&pool);
  void *p2 = kage_pool_alloc(&pool);
  expect(p1 != NULL && p2 != NULL && p1 != p2, "pool_alloc distinct");
  expect(kage_pool_free(&pool, p1) == 0, "pool_free");
  void *p3 = kage_pool_alloc(&pool);
  expect(p3 == p1, "pool reuses freed block");
  kage_pool_shutdown(&pool);
}

static void test_pool_double_free(void) {
  kage_pool pool;
  expect(kage_pool_init(&pool, 32, 2) == 0, "pool_init");
  void *p = kage_pool_alloc(&pool);
  expect(p != NULL, "alloc");
  expect(kage_pool_free(&pool, p) == 0, "free once");
  expect(kage_pool_free(&pool, p) == -1, "double free rejected");
  kage_pool_shutdown(&pool);
}

int main(void) {
  test_arena_reset();
  test_pool_reuse();
  test_pool_double_free();
  if (g_failures != 0) {
    fprintf(stderr, "%d failures\n", g_failures);
    return 1;
  }
  printf("test_alloc: ok\n");
  return 0;
}
