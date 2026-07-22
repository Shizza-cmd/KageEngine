/**
 * @file alloc.h
 * @brief Arena и Pool аллокаторы поверх заранее выделенного backing (JPL №3).
 */
#ifndef KAGE_ALLOC_H
#define KAGE_ALLOC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Линейный (bump) аллокатор: сброс за O(1) в конце кадра. */
typedef struct kage_arena {
  uint8_t *base;   /**< Непрерывный буфер. */
  size_t capacity; /**< Размер backing в байтах. */
  size_t offset;   /**< Текущая позиция bump. */
} kage_arena;

/**
 * Выделяет backing через malloc (только на этапе init).
 *
 * @param arena Целевая арена.
 * @param capacity Размер буфера в байтах.
 * @return 0 при успехе, -1 при ошибке.
 */
int kage_arena_init(kage_arena *arena, size_t capacity);

/**
 * Освобождает backing арены.
 *
 * @param arena Арена.
 */
void kage_arena_shutdown(kage_arena *arena);

/**
 * Выделяет блок из арены без системного malloc.
 *
 * @param arena Арена.
 * @param size Размер в байтах.
 * @param align Выравнивание (степень двойки).
 * @return Указатель или NULL, если места нет.
 */
void *kage_arena_alloc(kage_arena *arena, size_t size, size_t align);

/**
 * Сбрасывает offset в 0 (начало кадра).
 *
 * @param arena Арена.
 */
void kage_arena_reset(kage_arena *arena);

/** Пул фиксированных блоков со free-list. */
typedef struct kage_pool {
  uint8_t *base;      /**< Непрерывный backing. */
  size_t block_size;  /**< Размер одного блока. */
  size_t block_count; /**< Число блоков. */
  void *free_head;    /**< Голова списка свободных. */
  size_t free_count;  /**< Сколько блоков свободно. */
} kage_pool;

/**
 * Создаёт пул: malloc backing один раз при init.
 *
 * @param pool Целевой пул.
 * @param block_size Размер блока (>= sizeof(void*)).
 * @param block_count Число блоков.
 * @return 0 при успехе, -1 при ошибке.
 */
int kage_pool_init(kage_pool *pool, size_t block_size, size_t block_count);

/**
 * Освобождает backing пула.
 *
 * @param pool Пул.
 */
void kage_pool_shutdown(kage_pool *pool);

/**
 * Берёт блок из free-list.
 *
 * @param pool Пул.
 * @return Указатель на блок или NULL.
 */
void *kage_pool_alloc(kage_pool *pool);

/**
 * Возвращает блок в free-list.
 *
 * @param pool Пул.
 * @param ptr Блок, ранее полученный из этого пула.
 * @return 0 при успехе, -1 при ошибке.
 */
int kage_pool_free(kage_pool *pool, void *ptr);

#ifdef __cplusplus
}
#endif

#endif /* KAGE_ALLOC_H */
