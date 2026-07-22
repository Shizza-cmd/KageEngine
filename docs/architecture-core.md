# Архитектура микроядра Kage

Микроядро — статический `kage_core` с C11 ABI: аллокаторы, лог, sync event bus, менеджер плагинов. Host загружает `.so` и крутит кадр.

## Зачем

Один стабильный контракт для RHI, ECS и редактора: модули подключаются без переписывания ядра.

## Быстрый пример

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./build/kage_host --plugin ./build/plugins/kage_sample_plugin.so --frames 3
```

Ожидаемый лог: `sample_plugin: init ok`, затем `sample_plugin: frame event`.

## Цикл кадра

1. `kage_api_init` — arena, log, bus (malloc только здесь).
2. `kage_plugin_load` — `dlopen` → `kage_plugin_entry` → проверка `abi_version` → `init`.
3. Кадр: `arena_reset` → `plugin_tick_all` → `publish(KAGE_EVENT_FRAME)`.
4. Shutdown плагинов в обратном порядке → `kage_api_shutdown`.

## ABI плагина

| Поле | Тип | Описание |
|------|-----|----------|
| `abi_version` | `uint32_t` | Должен быть `KAGE_ABI_VERSION` (сейчас `1`) |
| `name` | `const char *` | Имя модуля |
| `init` | `int (*)(kage_api *)` | Обязателен; `0` = успех |
| `tick` | `void (*)(float)` | Опционально |
| `shutdown` | `void (*)(void)` | Опционально |

Экспорт в `.so`: символ `kage_plugin_entry` → `const kage_plugin_desc *`.

Для WASM (позже): тот же ABI через `kage_plugin_register_static` без `dlopen`.

## Сервисы `kage_api`

- `frame_arena` + `arena_alloc` / `arena_reset`
- `log` + `log_write`
- `bus` + `subscribe` / `unsubscribe` / `publish`

Указатели на функции **не меняются** после init.

## Коды ошибок плагинов

| Код | Значение |
|-----|----------|
| `KAGE_PLUGIN_OK` | Успех |
| `KAGE_PLUGIN_ERR_FULL` | Лимит слотов |
| `KAGE_PLUGIN_ERR_OPEN` | `dlopen` / платформа |
| `KAGE_PLUGIN_ERR_SYMBOL` | Нет entry |
| `KAGE_PLUGIN_ERR_ABI` | Несовпадение версии |
| `KAGE_PLUGIN_ERR_INIT` | `init` вернул ошибку |
| `KAGE_PLUGIN_ERR_ARG` | NULL-аргументы |

## RHI

Контракт-черновик: [`include/kage/rhi/rhi.h`](../include/kage/rhi/rhi.h). Реализации — отдельные плагины (этап 1).

## См. также

- [postulates.md](postulates.md) — DOD и правила JPL
- [README.md](../README.md)
