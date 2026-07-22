# Архитектура микроядра Kage

Микроядро — статический `kage_core` с C11 ABI: аллокаторы, лог, sync event bus, менеджер плагинов. Host загружает `.so`, опционально открывает SDL3-окно и крутит кадр RHI.

## Зачем

Один стабильный контракт для RHI, ECS и редактора: модули подключаются без переписывания ядра.

## Быстрый пример

```bash
# Null RHI (без GPU)
./build/kage_host --plugin ./build/plugins/kage_rhi_null.so --frames 3

# Vulkan clear color (нужен дисплей или xvfb-run)
xvfb-run -a ./build/kage_host --plugin ./build/plugins/kage_rhi_vulkan.so --window --frames 60
```

## Цикл кадра (с `--window`)

1. `kage_api_init` — arena, log, bus; `api.rhi = NULL`.
2. `kage_plugin_load` — RHI-плагин пишет `api.rhi`.
3. SDL3-окно → `device_create` → `swapchain_create(SDL_Window*)`.
4. Кадр: poll → `cmd_begin(sc)` → `cmd_clear` → `cmd_end_submit` → `swapchain_present` → tick → `EVENT_FRAME`.
5. Destroy swapchain/device → shutdown плагинов → `kage_api_shutdown`.

Без `--window`: device-only smoke (Vulkan отклоняет `cmd_begin` без swapchain — это ожидаемо).

## ABI плагина

| Поле | Тип | Описание |
|------|-----|----------|
| `abi_version` | `uint32_t` | Должен быть `KAGE_ABI_VERSION` (сейчас `3`) |
| `name` | `const char *` | Имя модуля |
| `init` | `int (*)(kage_api *)` | Обязателен; `0` = успех |
| `tick` | `void (*)(float)` | Опционально |
| `shutdown` | `void (*)(void)` | Опционально |

Экспорт в `.so`: символ `kage_plugin_entry`.

## Сервисы `kage_api`

- `frame_arena` + `arena_alloc` / `arena_reset`
- `log` + `log_write`
- `bus` + `subscribe` / `unsubscribe` / `publish`
- `rhi` — `kage_rhi_vtable *` (NULL до регистрации)

Поле `rhi` пишет **один** RHI-плагин при `init`.

## RHI ABI 3

Контракт: [`include/kage/rhi/rhi.h`](../include/kage/rhi/rhi.h).

| Вызов | Поведение |
|-------|-----------|
| `cmd_begin(device, swapchain, …)` | Vulkan: `swapchain` обязателен; null: допускается NULL |
| `cmd_clear(cmd, color)` | Clear; `color == NULL` → ошибка |
| `cmd_end_submit` | Submit |
| `swapchain_present` | Present |

| Плагин | Описание |
|--------|----------|
| `kage_rhi_null` | Заглушка для CI |
| `kage_rhi_vulkan` | Clear color + present (SDL surface) |

`buffer_*` / `texture_*` / `pipeline_*` в Vulkan — stub `-1`.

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

## Troubleshooting

| Симптом | Что сделать |
|---------|-------------|
| Нет `libvulkan` / CMake skip plugin | `apt install libvulkan-dev`, `KAGE_WITH_VULKAN=ON` |
| `--validation` падает | `apt install vulkan-validationlayers` |
| Нет окна / DISPLAY | `xvfb-run -a ./build/kage_host … --window` |
| `SDL3.so` not found | Собирать из `build/` или выставить `LD_LIBRARY_PATH=build/_deps/sdl3-build` |

## См. также

- [postulates.md](postulates.md) — DOD и правила JPL
- [README.md](../README.md)
