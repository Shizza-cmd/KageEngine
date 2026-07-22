/**
 * @file texture_stb.h
 * @brief Загрузка текстур через stb_image.
 */
#ifndef KAGE_TEXTURE_STB_H
#define KAGE_TEXTURE_STB_H

#ifdef __cplusplus
extern "C" {
#endif

unsigned char *kage_texture_load_rgba(const char *path, int *out_w, int *out_h);
void kage_texture_free(unsigned char *data);

#ifdef __cplusplus
}
#endif

#endif
