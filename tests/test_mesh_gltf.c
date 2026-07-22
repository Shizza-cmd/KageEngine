/**
 * @file test_mesh_gltf.c
 * @brief Загрузка assets/triangle.gltf.
 */

#include "mesh_gltf.h"

#include <stdio.h>

int main(void) {
  kage_mesh_cpu mesh;
  if (kage_mesh_load_gltf("assets/triangle.gltf", &mesh) != 0) {
    fprintf(stderr, "FAIL: load\n");
    return 1;
  }
  if (mesh.vertex_count != 3u || mesh.index_count != 3u ||
      mesh.vertices == NULL || mesh.indices == NULL) {
    fprintf(stderr, "FAIL: counts v=%u i=%u\n", mesh.vertex_count,
            mesh.index_count);
    kage_mesh_cpu_free(&mesh);
    return 1;
  }
  kage_mesh_cpu_free(&mesh);
  printf("test_mesh_gltf: ok\n");
  return 0;
}
