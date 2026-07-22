/**
 * @file event.h
 * @brief Синхронный event bus с фиксированным лимитом подписок (JPL №2).
 */
#ifndef KAGE_EVENT_H
#define KAGE_EVENT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Максимум одновременных подписок (фиксированная граница цикла). */
#define KAGE_EVENT_MAX_SUBSCRIBERS 64u

/** Встроенное событие кадра. */
#define KAGE_EVENT_FRAME 1u

/**
 * Колбэк подписчика.
 *
 * @param event_id Идентификатор события.
 * @param user_data Контекст подписчика.
 * @param payload Полезная нагрузка (может быть NULL).
 */
typedef void (*kage_event_fn)(uint32_t event_id, void *user_data,
                              const void *payload);

/** Одна запись подписки. */
typedef struct kage_event_sub {
  uint32_t event_id;
  kage_event_fn fn;
  void *user_data;
  int active;
} kage_event_sub;

/** Шина событий: плоский массив подписок. */
typedef struct kage_event_bus {
  kage_event_sub subs[KAGE_EVENT_MAX_SUBSCRIBERS];
  uint32_t count;
} kage_event_bus;

/**
 * Обнуляет шину.
 *
 * @param bus Шина.
 */
void kage_event_bus_init(kage_event_bus *bus);

/**
 * Подписывает колбэк. Порядок вызова при publish = порядок регистрации.
 *
 * @param bus Шина.
 * @param event_id Идентификатор события.
 * @param fn Колбэк.
 * @param user_data Контекст.
 * @return Индекс подписки (>=0) или -1 при переполнении.
 */
int kage_event_subscribe(kage_event_bus *bus, uint32_t event_id,
                         kage_event_fn fn, void *user_data);

/**
 * Отключает подписку по индексу.
 *
 * @param bus Шина.
 * @param sub_index Индекс из subscribe.
 * @return 0 при успехе, -1 при ошибке.
 */
int kage_event_unsubscribe(kage_event_bus *bus, int sub_index);

/**
 * Синхронно вызывает активных подписчиков event_id.
 *
 * @param bus Шина.
 * @param event_id Идентификатор.
 * @param payload Нагрузка или NULL.
 * @return Число вызванных колбэков.
 */
int kage_event_publish(kage_event_bus *bus, uint32_t event_id,
                       const void *payload);

#ifdef __cplusplus
}
#endif

#endif /* KAGE_EVENT_H */
