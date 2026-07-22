/**
 * @file ecs_world.h
 * @brief Тонкая обёртка Flecs: Position + sleeping + tick.
 */
#ifndef KAGE_ECS_WORLD_H
#define KAGE_ECS_WORLD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kage_ecs_world kage_ecs_world;

typedef struct kage_ecs_position {
  float x;
  float y;
} kage_ecs_position;

kage_ecs_world *kage_ecs_create(void);
void kage_ecs_destroy(kage_ecs_world *world);

/** Создаёт сущность с Position; возвращает id > 0. */
uint64_t kage_ecs_spawn(kage_ecs_world *world, float x, float y);

/** Помечает сущность sleeping (отключает компонент Position для систем). */
int kage_ecs_sleep(kage_ecs_world *world, uint64_t id);
int kage_ecs_wake(kage_ecs_world *world, uint64_t id);

/** Прогресс систем; out_count — число активных Position. */
void kage_ecs_progress(kage_ecs_world *world, float dt, uint32_t *out_active);

typedef void (*kage_ecs_position_fn)(const kage_ecs_position *pos, void *user);

/** Вызывает fn для каждой активной (не sleeping) Position. */
void kage_ecs_foreach_position(kage_ecs_world *world, kage_ecs_position_fn fn,
                               void *user);

#ifdef __cplusplus
}
#endif

#endif /* KAGE_ECS_WORLD_H */
