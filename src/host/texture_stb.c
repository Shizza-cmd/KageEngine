/**
 * @file texture_stb.c
 * @brief Загрузка RGBA8 через stb_image.
 */
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <stdint.h>
#include <stdlib.h>

/**
 * Загружает PNG/JPEG в плотный RGBA8.
 * @return Буфер (free) или NULL; out_* заполняются при успехе.
 */
unsigned char *kage_texture_load_rgba(const char *path, int *out_w,
                                      int *out_h) {
  int w = 0;
  int h = 0;
  int comp = 0;
  unsigned char *data;
  if (path == NULL) {
    return NULL;
  }
  data = stbi_load(path, &w, &h, &comp, 4);
  if (data == NULL || w <= 0 || h <= 0) {
    return NULL;
  }
  if (out_w != NULL) {
    *out_w = w;
  }
  if (out_h != NULL) {
    *out_h = h;
  }
  return data;
}

void kage_texture_free(unsigned char *data) {
  stbi_image_free(data);
}
