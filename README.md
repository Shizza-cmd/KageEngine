# Kage Engine

Микроядро на **C11** с плагинами, SDL3-host и Hybrid RHI (null + Vulkan draw).

## Быстрый старт (Linux)

```bash
# Зависимости (Ubuntu): libvulkan-dev, vulkan-validationlayers, xvfb, X11/Wayland headers
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure

./build/kage_host --plugin ./build/plugins/kage_rhi_null.so --frames 3
xvfb-run -a ./build/kage_host --plugin ./build/plugins/kage_rhi_vulkan.so \
  --window --texture --ecs --frames 60
```

Или: `make build && make test`.

## Быстрый старт (Windows)

Целевая платформа для запуска host. Нужны: **Visual Studio 2022** (C++), **CMake**, **Vulkan SDK**, сеть для FetchContent SDL3 при отсутствии системного пакета.

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure

build\Debug\kage_host.exe --plugin build\Debug\plugins\kage_rhi_null.dll --frames 3
build\Debug\kage_host.exe --plugin build\Debug\plugins\kage_rhi_vulkan.dll --window --texture --ecs --frames 60
```

С Ninja + MSVC:

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
build\kage_host.exe --plugin build\plugins\kage_rhi_vulkan.dll --window --texture --frames 60
```

### Windows smoke checklist

- [ ] `kage_rhi_null.dll` загружается (`--frames 3`)
- [ ] `kage_rhi_vulkan.dll` + `--window` рисует треугольник без ошибки
- [ ] `--texture` / `--ecs` без ERROR
- [ ] Закрытие окна / Ctrl+C завершает host (`--frames 0`)

SDL3: `find_package(SDL3)` или FetchContent (release-3.2.10).

## CLI host

```
kage_host [--plugin path]... [--frames N] [--window] [--validation]
          [--mesh path] [--texture [path]] [--imgui] [--ecs]
```

| Флаг | Назначение |
|------|------------|
| `--plugin` | Путь к `.so` / `.dll` (можно несколько) |
| `--frames N` | Число кадров; `0` = до закрытия окна / Ctrl+C |
| `--window` | SDL3 окно + clear/draw/present |
| `--validation` | `VK_LAYER_KHRONOS_validation` |
| `--mesh path` | glTF вместо встроенного треугольника |
| `--texture [path]` | RGBA текстура (default `assets/pixel.png`) |
| `--imgui` | Dear ImGui overlay (FPS / clear color) |
| `--ecs` | Flecs: Position → `cmd_set_translation` + draw |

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

- CMake 3.20+, GCC/Clang C11/C++20 или MSVC 2022
- Linux: `dlopen`; Windows: `LoadLibrary`
- Vulkan loader + GPU-драйвер для окна
- Для Linux CI без дисплея: Xvfb

## Make

```bash
make build
make test
make format
make format-check
make lint
```
