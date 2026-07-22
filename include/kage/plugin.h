/**
 * @file plugin.h
 * @brief ABI загрузки плагинов (dlopen / LoadLibrary / static registry).
 */
#ifndef KAGE_PLUGIN_H
#define KAGE_PLUGIN_H

#include "kage/api.h"
#include "kage/version.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Максимум загруженных плагинов. */
#define KAGE_PLUGIN_MAX 16u

/** Экспорт символа entry из shared-плагина (.so / .dll). */
#if defined(_WIN32)
#define KAGE_PLUGIN_EXPORT __declspec(dllexport)
#else
#define KAGE_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

/**
 * Описание плагина. Экспортируется через kage_plugin_entry().
 */
typedef struct kage_plugin_desc {
  uint32_t abi_version;       /**< Должен быть == KAGE_ABI_VERSION. */
  const char *name;           /**< Человекочитаемое имя. */
  int (*init)(kage_api *api); /**< Инициализация; 0 = ok. */
  void (*tick)(float dt);     /**< Кадр; может быть NULL. */
  void (*shutdown)(void); /**< Финализация; может быть NULL. */
} kage_plugin_desc;

/** Тип entry-функции плагина (символ "kage_plugin_entry" в .so/.dll). */
typedef const kage_plugin_desc *(*kage_plugin_entry_fn)(void);

/** Запись загруженного плагина. */
typedef struct kage_plugin_slot {
  void *handle; /**< dlopen/LoadLibrary handle или NULL для static. */
  const kage_plugin_desc *desc;
  int loaded;
} kage_plugin_slot;

/** Менеджер плагинов. */
typedef struct kage_plugin_manager {
  kage_plugin_slot slots[KAGE_PLUGIN_MAX];
  uint32_t count;
  kage_api *api;
} kage_plugin_manager;

/**
 * Готовит менеджер.
 *
 * @param mgr Менеджер.
 * @param api API ядра (уже инициализированный).
 */
void kage_plugin_manager_init(kage_plugin_manager *mgr, kage_api *api);

/**
 * Загружает shared-плагин по пути (Linux: dlopen, Windows: LoadLibrary).
 *
 * @param mgr Менеджер.
 * @param path Путь к .so / .dll.
 * @return 0 при успехе, отрицательный код ошибки.
 */
int kage_plugin_load(kage_plugin_manager *mgr, const char *path);

/**
 * Регистрирует плагин без dlopen (задел под WASM static registry).
 *
 * @param mgr Менеджер.
 * @param entry Функция entry.
 * @return 0 при успехе, отрицательный код ошибки.
 */
int kage_plugin_register_static(kage_plugin_manager *mgr,
                                kage_plugin_entry_fn entry);

/**
 * Вызывает tick у всех плагинов.
 *
 * @param mgr Менеджер.
 * @param dt Дельта времени.
 */
void kage_plugin_tick_all(kage_plugin_manager *mgr, float dt);

/**
 * Shutdown и выгрузка в обратном порядке.
 *
 * @param mgr Менеджер.
 */
void kage_plugin_manager_shutdown(kage_plugin_manager *mgr);

/** Коды ошибок plugin API. */
enum {
  KAGE_PLUGIN_OK = 0,
  KAGE_PLUGIN_ERR_FULL = -1,
  KAGE_PLUGIN_ERR_OPEN = -2,
  KAGE_PLUGIN_ERR_SYMBOL = -3,
  KAGE_PLUGIN_ERR_ABI = -4,
  KAGE_PLUGIN_ERR_INIT = -5,
  KAGE_PLUGIN_ERR_ARG = -6
};

#ifdef __cplusplus
}
#endif

#endif /* KAGE_PLUGIN_H */
