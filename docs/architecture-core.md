# Архитектура микроядра Kage

Микроядро — статический `kage_core` с C11 ABI: аллокаторы, лог, sync event bus, менеджер плагинов. Host загружает `.so` / `.dll`, опционально открывает SDL3-окно и крутит кадр RHI.

## Зачем

Один стабильный контракт для RHI, ECS и редактора: модули подключаются без переписывания ядра.

## Быстрый пример

```bash
# Null RHI (без GPU)
./build/kage_host --plugin ./build/plugins/kage_rhi_null.so --frames 3

# Vulkan clear + triangle (нужен дисплей или xvfb-run)
xvfb-run -a ./build/kage_host --plugin ./build/plugins/kage_rhi_vulkan.so --window --frames 60
```

Windows:

```bat
build\kage_host.exe --plugin build\plugins\kage_rhi_vulkan.dll --window --frames 60
```

## Цикл кадра (с `--window`)

1. `kage_api_init` — arena, log, bus; `api.rhi = NULL`.
2. `kage_plugin_load` — RHI-плагин пишет `api.rhi`.
3. SDL3-окно → `device_create` → `swapchain_create` → buffer/pipeline (triangle SPIR-V).
4. Кадр: poll/resize → `cmd_begin` → `cmd_clear` → `cmd_draw` → `cmd_end_submit` → `present` → tick → `EVENT_FRAME`.
5. Destroy resources → shutdown плагинов → `kage_api_shutdown`.

Без `--window`: **device-only smoke** — host создаёт device и не вызывает `cmd_*` / present.

## ABI плагина

| Поле | Тип | Описание |
|------|-----|----------|
| `abi_version` | `uint32_t` | Должен быть `KAGE_ABI_VERSION` (сейчас `4`) |
| `name` | `const char *` | Имя модуля |
| `init` | `int (*)(kage_api *)` | Обязателен; `0` = успех |
| `tick` | `void (*)(float)` | Опционально |
| `shutdown` | `void (*)(void)` | Опционально |

Экспорт: символ `kage_plugin_entry` через макрос `KAGE_PLUGIN_EXPORT` (`.so` / `.dll`).

Загрузка: Linux `dlopen`, Windows `LoadLibraryA` + `GetProcAddress`.

## Сервисы `kage_api`

- `frame_arena` + `arena_alloc` / `arena_reset`
- `log` + `log_write`
- `bus` + `subscribe` / `unsubscribe` / `publish`
- `rhi` — `kage_rhi_vtable *` (NULL до регистрации)

Поле `rhi` пишет **один** RHI-плагин при `init`.

## RHI ABI 4

Контракт: [`include/kage/rhi/rhi.h`](../include/kage/rhi/rhi.h).

| Вызов | Поведение |
|-------|-----------|
| `cmd_begin` | `0` ok; `1` try later; `-1` ошибка |
| `cmd_clear` | Begin render pass + clear |
| `cmd_draw` / `cmd_draw_indexed` | После clear, до end |
| `cmd_end_submit` | End render pass + QueueSubmit |
| `swapchain_present` | Present; `OUT_OF_DATE` → soft recreate |
| `swapchain_resize` | Soft recreate под новый размер |
| `buffer_*` / `pipeline_*` | Vertex/index HOST_VISIBLE; pipeline после swapchain |
| `texture_*` | RGBA8 create/write (Vulkan + null) |

Vertex layout: `float2 pos + float3 color` (stride 20).

Host CLI extras: `--mesh`, `--imgui`, `--ecs`.

| Плагин | Описание |
|--------|----------|
| `kage_rhi_null` | Заглушка для CI |
| `kage_rhi_vulkan` | Clear + draw + present + resize |

## Коды ошибок плагинов

| Код | Значение |
|-----|----------|
| `KAGE_PLUGIN_OK` | Успех |
| `KAGE_PLUGIN_ERR_FULL` | Лимит слотов |
| `KAGE_PLUGIN_ERR_OPEN` | `dlopen` / `LoadLibrary` |
| `KAGE_PLUGIN_ERR_SYMBOL` | Нет entry |
| `KAGE_PLUGIN_ERR_ABI` | Несовпадение версии |
| `KAGE_PLUGIN_ERR_INIT` | `init` вернул ошибку |
| `KAGE_PLUGIN_ERR_ARG` | NULL-аргументы |

## Troubleshooting

| Симптом | Что сделать |
|---------|-------------|
| Нет `libvulkan` / CMake skip plugin | Установить Vulkan SDK, `KAGE_WITH_VULKAN=ON` |
| `--validation` падает | Установить validation layers |
| Нет окна / DISPLAY | Linux: `xvfb-run -a … --window` |
| `SDL3` not found | Системный SDL3 или FetchContent / `PATH` |
| Windows `LoadLibrary` fail | Проверить путь к `.dll` и зависимости (Vulkan, SDL3) |

## См. также

- [postulates.md](postulates.md) — DOD и правила JPL
- [README.md](../README.md)
