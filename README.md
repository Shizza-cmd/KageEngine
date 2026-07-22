# Kage Engine

Микроядро на **C11** с загрузкой плагинов, sync event bus и кастомными аллокаторами. Этап 0: каркас без графики и ECS.

## Быстрый старт

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/kage_host --plugin ./build/plugins/kage_sample_plugin.so --frames 3
```

Или: `make build && make test`.

## Документация

- [Архитектура ядра и ABI](docs/architecture-core.md)
- [Постулаты DOD и правила JPL](docs/postulates.md)

## Цели CMake

| Target | Описание |
|--------|----------|
| `kage_core` | Статическая библиотека ядра |
| `kage_host` | CLI host |
| `kage_sample_plugin` | Демо-плагин (`.so`) |
| `test_*` | Unit-тесты |

## Требования

- CMake 3.20+
- GCC/Clang с C11 и C++20
- Linux (этап 0; `dlopen`)

## Make

```bash
make build        # configure + compile
make test         # ctest
make format       # clang-format
make format-check
make lint         # clang-tidy по src/core
```
