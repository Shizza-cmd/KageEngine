/**
 * @file window_sdl.c
 * @brief Реализация SDL3-окна для kage_host (C11).
 */

#include "window_sdl.h"

#include <SDL3/SDL.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct kage_window {
  SDL_Window *sdl;
  uint32_t width;
  uint32_t height;
};

static int g_sdl_inited;

kage_window *kage_window_create(const char *title, uint32_t width,
                                uint32_t height) {
  kage_window *window;
  if (title == NULL || width == 0u || height == 0u) {
    return NULL;
  }
  if (!g_sdl_inited) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
      fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
      return NULL;
    }
    g_sdl_inited = 1;
  }

  window = (kage_window *)calloc(1u, sizeof(kage_window));
  if (window == NULL) {
    return NULL;
  }
  window->width = width;
  window->height = height;

  window->sdl =
      SDL_CreateWindow(title, (int)width, (int)height, SDL_WINDOW_VULKAN);
  if (window->sdl == NULL) {
    fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
    free(window);
    return NULL;
  }
  return window;
}

void kage_window_destroy(kage_window *window) {
  if (window == NULL) {
    return;
  }
  if (window->sdl != NULL) {
    SDL_DestroyWindow(window->sdl);
    window->sdl = NULL;
  }
  free(window);
  if (g_sdl_inited) {
    SDL_Quit();
    g_sdl_inited = 0;
  }
}

int kage_window_poll(kage_window *window) {
  SDL_Event event;
  if (window == NULL) {
    return 0;
  }
  while (SDL_PollEvent(&event)) {
    if (event.type == SDL_EVENT_QUIT) {
      return 0;
    }
    if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
      return 0;
    }
  }
  return 1;
}

void *kage_window_raw(kage_window *window) {
  if (window == NULL) {
    return NULL;
  }
  return window->sdl;
}

void kage_window_size(kage_window *window, uint32_t *out_w, uint32_t *out_h) {
  int w = 0;
  int h = 0;
  if (window == NULL || window->sdl == NULL) {
    return;
  }
  if (!SDL_GetWindowSize(window->sdl, &w, &h) || w <= 0 || h <= 0) {
    if (out_w != NULL) {
      *out_w = window->width;
    }
    if (out_h != NULL) {
      *out_h = window->height;
    }
    return;
  }
  window->width = (uint32_t)w;
  window->height = (uint32_t)h;
  if (out_w != NULL) {
    *out_w = window->width;
  }
  if (out_h != NULL) {
    *out_h = window->height;
  }
}
