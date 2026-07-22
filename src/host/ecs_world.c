/**
 * @file ecs_world.c
 * @brief Flecs: Position + Sleep tag, система сдвигает x.
 */

#include "ecs_world.h"

#include <flecs.h>

#include <stdlib.h>

struct kage_ecs_world {
  ecs_world_t *world;
  ecs_entity_t pos_comp;
  ecs_entity_t sleep_tag;
  ecs_query_t *active_query;
  uint32_t last_moved;
};

static void MoveSystem(ecs_iter_t *it) {
  kage_ecs_position *p = ecs_field(it, kage_ecs_position, 0);
  kage_ecs_world *self = (kage_ecs_world *)it->ctx;
  int32_t i;
  for (i = 0; i < it->count; ++i) {
    p[i].x += it->delta_time * 0.1f;
  }
  if (self != NULL) {
    self->last_moved += (uint32_t)it->count;
  }
}

kage_ecs_world *kage_ecs_create(void) {
  kage_ecs_world *w = (kage_ecs_world *)calloc(1u, sizeof(kage_ecs_world));
  if (w == NULL) {
    return NULL;
  }
  w->world = ecs_init();
  if (w->world == NULL) {
    free(w);
    return NULL;
  }

  w->pos_comp = ecs_component(
      w->world, {.entity = ecs_entity(w->world, {.name = "kage_ecs_position"}),
                 .type = {.size = sizeof(kage_ecs_position),
                          .alignment = ECS_ALIGNOF(kage_ecs_position)}});

  w->sleep_tag = ecs_new(w->world);
  ecs_set_name(w->world, w->sleep_tag, "Sleeping");

  ecs_system(w->world,
             {.entity = ecs_entity(
                  w->world, {.name = "MoveSystem",
                             .add = ecs_ids(ecs_dependson(EcsOnUpdate))}),
              .query.terms =
                  {
                      {.id = w->pos_comp},
                      {.id = w->sleep_tag, .oper = EcsNot},
                  },
              .callback = MoveSystem,
              .ctx = w});

  w->active_query = ecs_query(
      w->world,
      {.terms = {{.id = w->pos_comp}, {.id = w->sleep_tag, .oper = EcsNot}}});
  return w;
}

void kage_ecs_destroy(kage_ecs_world *world) {
  if (world == NULL) {
    return;
  }
  if (world->active_query != NULL) {
    ecs_query_fini(world->active_query);
  }
  if (world->world != NULL) {
    ecs_fini(world->world);
  }
  free(world);
}

uint64_t kage_ecs_spawn(kage_ecs_world *world, float x, float y) {
  ecs_entity_t e;
  kage_ecs_position pos;
  if (world == NULL || world->world == NULL) {
    return 0u;
  }
  e = ecs_new(world->world);
  pos.x = x;
  pos.y = y;
  ecs_set_id(world->world, e, world->pos_comp, sizeof(pos), &pos);
  return (uint64_t)e;
}

int kage_ecs_sleep(kage_ecs_world *world, uint64_t id) {
  if (world == NULL || world->world == NULL || id == 0u) {
    return -1;
  }
  ecs_add_id(world->world, (ecs_entity_t)id, world->sleep_tag);
  return 0;
}

int kage_ecs_wake(kage_ecs_world *world, uint64_t id) {
  if (world == NULL || world->world == NULL || id == 0u) {
    return -1;
  }
  ecs_remove_id(world->world, (ecs_entity_t)id, world->sleep_tag);
  return 0;
}

void kage_ecs_progress(kage_ecs_world *world, float dt, uint32_t *out_active) {
  uint32_t active = 0u;
  ecs_iter_t it;
  if (world == NULL || world->world == NULL) {
    return;
  }
  world->last_moved = 0u;
  ecs_progress(world->world, dt);
  if (world->active_query != NULL) {
    it = ecs_query_iter(world->world, world->active_query);
    while (ecs_query_next(&it)) {
      active += (uint32_t)it.count;
    }
  }
  if (out_active != NULL) {
    *out_active = active;
  }
  (void)world->last_moved;
}

void kage_ecs_foreach_position(kage_ecs_world *world, kage_ecs_position_fn fn,
                               void *user) {
  ecs_iter_t it;
  if (world == NULL || world->world == NULL || world->active_query == NULL ||
      fn == NULL) {
    return;
  }
  it = ecs_query_iter(world->world, world->active_query);
  while (ecs_query_next(&it)) {
    kage_ecs_position *p = ecs_field(&it, kage_ecs_position, 0);
    int32_t i;
    for (i = 0; i < it.count; ++i) {
      fn(&p[i], user);
    }
  }
}
