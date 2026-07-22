/**
 * @file alloc.c
 * @brief Реализация arena и pool аллокаторов.
 */

#include "kage/alloc.h"
#include "kage/assert.h"

#include <stdlib.h>
#include <string.h>

static size_t align_up(size_t value, size_t align) {
  KAGE_ASSERT(align != 0u);
  KAGE_ASSERT((align & (align - 1u)) == 0u);
  return (value + (align - 1u)) & ~(align - 1u);
}

int kage_arena_init(kage_arena *arena, size_t capacity) {
  KAGE_REQUIRE(arena != NULL);
  KAGE_REQUIRE(capacity > 0u);

  arena->base = (uint8_t *)malloc(capacity);
  if (arena->base == NULL) {
    return -1;
  }
  arena->capacity = capacity;
  arena->offset = 0u;
  return 0;
}

void kage_arena_shutdown(kage_arena *arena) {
  KAGE_REQUIRE(arena != NULL);
  free(arena->base);
  arena->base = NULL;
  arena->capacity = 0u;
  arena->offset = 0u;
}

void *kage_arena_alloc(kage_arena *arena, size_t size, size_t align) {
  KAGE_REQUIRE(arena != NULL);
  KAGE_REQUIRE(arena->base != NULL);
  KAGE_REQUIRE(size > 0u);
  KAGE_REQUIRE(align > 0u);

  const size_t aligned = align_up(arena->offset, align);
  if (aligned > arena->capacity || size > arena->capacity - aligned) {
    return NULL;
  }
  void *ptr = arena->base + aligned;
  arena->offset = aligned + size;
  return ptr;
}

void kage_arena_reset(kage_arena *arena) {
  KAGE_REQUIRE(arena != NULL);
  arena->offset = 0u;
}

int kage_pool_init(kage_pool *pool, size_t block_size, size_t block_count) {
  KAGE_REQUIRE(pool != NULL);
  KAGE_REQUIRE(block_count > 0u);
  KAGE_REQUIRE(block_size >= sizeof(void *));

  const size_t total = block_size * block_count;
  pool->base = (uint8_t *)malloc(total);
  if (pool->base == NULL) {
    return -1;
  }

  pool->block_size = block_size;
  pool->block_count = block_count;
  pool->free_head = NULL;
  pool->free_count = 0u;

  for (size_t i = 0u; i < block_count; ++i) {
    void *block = pool->base + (i * block_size);
    *(void **)block = pool->free_head;
    pool->free_head = block;
    pool->free_count++;
  }
  return 0;
}

void kage_pool_shutdown(kage_pool *pool) {
  KAGE_REQUIRE(pool != NULL);
  free(pool->base);
  pool->base = NULL;
  pool->block_size = 0u;
  pool->block_count = 0u;
  pool->free_head = NULL;
  pool->free_count = 0u;
}

void *kage_pool_alloc(kage_pool *pool) {
  KAGE_REQUIRE(pool != NULL);
  if (pool->free_head == NULL) {
    return NULL;
  }
  void *block = pool->free_head;
  pool->free_head = *(void **)block;
  pool->free_count--;
  memset(block, 0, pool->block_size);
  return block;
}

int kage_pool_free(kage_pool *pool, void *ptr) {
  KAGE_REQUIRE(pool != NULL);
  if (ptr == NULL) {
    return -1;
  }

  const uintptr_t base = (uintptr_t)pool->base;
  const uintptr_t p = (uintptr_t)ptr;
  if (p < base) {
    return -1;
  }
  const uintptr_t rel = p - base;
  if ((rel % pool->block_size) != 0u) {
    return -1;
  }
  if ((rel / pool->block_size) >= pool->block_count) {
    return -1;
  }

  /* Double-free: ptr уже в freelist. */
  for (void *it = pool->free_head; it != NULL; it = *(void **)it) {
    if (it == ptr) {
      return -1;
    }
  }

  *(void **)ptr = pool->free_head;
  pool->free_head = ptr;
  pool->free_count++;
  return 0;
}
