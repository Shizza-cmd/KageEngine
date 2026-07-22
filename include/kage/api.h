/**
 * @file api.h
 * @brief Сервисы ядра, передаваемые плагину при init (стабильные указатели).
 */
#ifndef KAGE_API_H
#define KAGE_API_H

#include "kage/alloc.h"
#include "kage/event.h"
#include "kage/log.h"
#include "kage/rhi/rhi.h"
#include "kage/version.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Публичный фасад ядра для плагинов.
 * Указатели на функции и сервисы не меняются после kage_api_init (JPL №9),
 * кроме однократной регистрации `rhi` RHI-плагином при init.
 */
typedef struct kage_api {
  uint32_t abi_version;
  kage_arena *frame_arena;
  kage_log *log;
  kage_event_bus *bus;
  /** Таблица RHI; NULL до регистрации бэкенда. Пишет только RHI-плагин. */
  const kage_rhi_vtable *rhi;

  void *(*arena_alloc)(kage_arena *arena, size_t size, size_t align);
  void (*arena_reset)(kage_arena *arena);
  void (*log_write)(kage_log *log, kage_log_level level, const char *fmt, ...);
  int (*subscribe)(kage_event_bus *bus, uint32_t event_id, kage_event_fn fn,
                   void *user_data);
  int (*unsubscribe)(kage_event_bus *bus, int sub_index);
  int (*publish)(kage_event_bus *bus, uint32_t event_id, const void *payload);
} kage_api;

/**
 * Владеющее состояние ядра (host создаёт один раз).
 */
typedef struct kage_runtime {
  kage_arena frame_arena;
  kage_log log;
  kage_event_bus bus;
  kage_api api;
  int initialized;
} kage_runtime;

/**
 * Инициализирует runtime и заполняет api (malloc только здесь).
 *
 * @param rt Runtime.
 * @param arena_bytes Размер frame arena.
 * @return 0 при успехе, -1 при ошибке.
 */
int kage_api_init(kage_runtime *rt, size_t arena_bytes);

/**
 * Уничтожает runtime.
 *
 * @param rt Runtime.
 */
void kage_api_shutdown(kage_runtime *rt);

#ifdef __cplusplus
}
#endif

#endif /* KAGE_API_H */
