# Kage Engine

Микроядро на **C11** с плагинами, SDL3-host и Hybrid RHI (null + Vulkan clear).

## Быстрый старт

```bash
# Зависимости (Ubuntu): libvulkan-dev, vulkan-validationlayers, xvfb, X11/Wayland headers
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure

./build/kage_host --plugin ./build/plugins/kage_rhi_null.so --frames 3
xvfb-run -a ./build/kage_host --plugin ./build/plugins/kage_rhi_vulkan.so --window --frames 60
```

Или: `make build && make test`.

SDL3: `find_package(SDL3)` или FetchContent (release-3.2.10), если пакета нет.

## CLI host

```
kage_host [--plugin path.so]... [--frames N] [--window] [--validation]
```

| Флаг | Назначение |
|------|------------|
| `--plugin` | Путь к `.so` (можно несколько) |
| `--frames N` | Число кадров |
| `--window` | SDL3 1280×720 + swapchain clear/present |
| `--validation` | `VK_LAYER_KHRONOS_validation` |

## Документация

- [Архитектура ядра и ABI](docs/architecture-core.md)
- [Постулаты DOD и правила JPL](docs/postulates.md)

## Цели CMake

| Target | Описание |
|--------|----------|
| `kage_core` | Статическая библиотека ядра |
| `kage_host` | CLI host + SDL3 window |
| `kage_rhi_null` | Null RHI |
| `kage_rhi_vulkan` | Vulkan RHI (`KAGE_WITH_VULKAN`) |
| `test_*` | Unit / smoke тесты |

Опция: `-DKAGE_WITH_VULKAN=OFF` — без Vulkan-плагина.

## Требования

- CMake 3.20+, GCC/Clang C11/C++20
- Linux: `dlopen`, Vulkan loader, сеть при первом FetchContent SDL3
- Для окна: X11/Xvfb

## Make

```bash
make build
make test
make format
make format-check
make lint
```
