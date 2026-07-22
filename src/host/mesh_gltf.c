/**
 * @file mesh_gltf.c
 * @brief glTF → CPU mesh (cgltf + meshoptimizer).
 */

#include "mesh_gltf.h"

#include "cgltf.h"

#include <meshoptimizer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void kage_mesh_cpu_free(kage_mesh_cpu *mesh) {
  if (mesh == NULL) {
    return;
  }
  free(mesh->vertices);
  free(mesh->indices);
  memset(mesh, 0, sizeof(*mesh));
}

static int unpack_vertices(const cgltf_primitive *prim, float **out_verts,
                           uint32_t *out_count) {
  const cgltf_accessor *pos = NULL;
  const cgltf_accessor *col = NULL;
  cgltf_size i;
  float *verts;
  uint32_t count;

  for (i = 0; i < prim->attributes_count; ++i) {
    if (prim->attributes[i].type == cgltf_attribute_type_position) {
      pos = prim->attributes[i].data;
    } else if (prim->attributes[i].type == cgltf_attribute_type_color) {
      col = prim->attributes[i].data;
    }
  }
  if (pos == NULL || pos->count == 0) {
    return -1;
  }
  count = (uint32_t)pos->count;
  verts = (float *)malloc((size_t)count * 5u * sizeof(float));
  if (verts == NULL) {
    return -1;
  }
  for (i = 0; i < pos->count; ++i) {
    float p[3] = {0.0f, 0.0f, 0.0f};
    float c[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    (void)cgltf_accessor_read_float(pos, i, p, 3);
    if (col != NULL) {
      (void)cgltf_accessor_read_float(col, i, c, 4);
    }
    verts[i * 5u + 0u] = p[0];
    verts[i * 5u + 1u] = p[1];
    verts[i * 5u + 2u] = c[0];
    verts[i * 5u + 3u] = c[1];
    verts[i * 5u + 4u] = c[2];
  }
  *out_verts = verts;
  *out_count = count;
  return 0;
}

int kage_mesh_load_gltf(const char *path, kage_mesh_cpu *out_mesh) {
  cgltf_options options;
  cgltf_data *data = NULL;
  cgltf_result result;
  const cgltf_mesh *mesh;
  const cgltf_primitive *prim;
  float *verts = NULL;
  uint32_t *indices = NULL;
  uint32_t vcount = 0u;
  uint32_t icount = 0u;
  cgltf_size i;

  if (path == NULL || out_mesh == NULL) {
    return -1;
  }
  memset(out_mesh, 0, sizeof(*out_mesh));
  memset(&options, 0, sizeof(options));
  result = cgltf_parse_file(&options, path, &data);
  if (result != cgltf_result_success) {
    fprintf(stderr, "cgltf_parse_file failed: %s\n", path);
    return -1;
  }
  result = cgltf_load_buffers(&options, data, path);
  if (result != cgltf_result_success) {
    fprintf(stderr, "cgltf_load_buffers failed: %s\n", path);
    cgltf_free(data);
    return -1;
  }
  if (data->meshes_count == 0 || data->meshes[0].primitives_count == 0) {
    cgltf_free(data);
    return -1;
  }
  mesh = &data->meshes[0];
  prim = &mesh->primitives[0];
  if (unpack_vertices(prim, &verts, &vcount) != 0) {
    cgltf_free(data);
    return -1;
  }

  if (prim->indices != NULL && prim->indices->count > 0) {
    icount = (uint32_t)prim->indices->count;
    indices = (uint32_t *)malloc((size_t)icount * sizeof(uint32_t));
    if (indices == NULL) {
      free(verts);
      cgltf_free(data);
      return -1;
    }
    for (i = 0; i < prim->indices->count; ++i) {
      indices[i] = (uint32_t)cgltf_accessor_read_index(prim->indices, i);
    }
    meshopt_optimizeVertexCache(indices, indices, icount, vcount);
    (void)meshopt_optimizeVertexFetch(verts, indices, icount, verts, vcount,
                                      20u);
  }

  cgltf_free(data);
  out_mesh->vertices = verts;
  out_mesh->indices = indices;
  out_mesh->vertex_count = vcount;
  out_mesh->index_count = icount;
  return 0;
}
