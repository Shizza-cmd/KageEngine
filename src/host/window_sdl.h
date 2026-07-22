/**
 * @file window_sdl.h
 * @brief Тонкая обёртка SDL3-окна для host.
 */
#ifndef KAGE_WINDOW_SDL_H
#define KAGE_WINDOW_SDL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kage_window kage_window;

/**
 * Создаёт окно с флагом Vulkan (resize разрешён).
 *
 * @param title Заголовок.
 * @param width Ширина > 0.
 * @param height Высота > 0.
 * @return Окно или NULL при ошибке.
 */
kage_window *kage_window_create(const char *title, uint32_t width,
                                uint32_t height);

/** Уничтожает окно и вызывает SDL_Quit (один window на процесс). */
void kage_window_destroy(kage_window *window);

/**
 * Обрабатывает события. Возвращает 0, если запрошен quit.
 *
 * @param window Окно.
 * @return 1 — продолжать, 0 — выход.
 */
int kage_window_poll(kage_window *window);

/**
 * Забирает флаг resize с последнего poll.
 *
 * @return 1 если размер изменился; 0 иначе.
 */
int kage_window_consume_resize(kage_window *window, uint32_t *out_w,
                               uint32_t *out_h);

/** SDL_Window* для передачи в RHI как window_handle. */
void *kage_window_raw(kage_window *window);

void kage_window_size(kage_window *window, uint32_t *out_w, uint32_t *out_h);

/** Опциональный callback на каждое SDL_Event (ImGui). */
typedef void (*kage_window_event_fn)(const void *sdl_event, void *user);
void kage_window_set_event_hook(kage_window *window, kage_window_event_fn fn,
                                void *user);

#ifdef __cplusplus
}
#endif

#endif /* KAGE_WINDOW_SDL_H */
