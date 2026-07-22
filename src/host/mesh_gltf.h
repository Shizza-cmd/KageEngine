/**
 * @file mesh_gltf.h
 * @brief Загрузка glTF (POSITION + COLOR_0) в interleaved float2+float3.
 */
#ifndef KAGE_MESH_GLTF_H
#define KAGE_MESH_GLTF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kage_mesh_cpu {
  float *vertices;   /**< stride 20: pos.xy + color.rgb */
  uint32_t *indices; /**< может быть NULL (non-indexed) */
  uint32_t vertex_count;
  uint32_t index_count;
} kage_mesh_cpu;

/**
 * Загружает первый mesh/primitive из glTF (.gltf/.glb).
 * Оптимизирует индексы через meshoptimizer, если есть.
 *
 * @return 0 ok; -1 ошибка. Вызывающий освобождает через kage_mesh_cpu_free.
 */
int kage_mesh_load_gltf(const char *path, kage_mesh_cpu *out_mesh);

void kage_mesh_cpu_free(kage_mesh_cpu *mesh);

#ifdef __cplusplus
}
#endif

#endif /* KAGE_MESH_GLTF_H */
