/**
 * @file log.h
 * @brief Простой логгер без внешних зависимостей.
 */
#ifndef KAGE_LOG_H
#define KAGE_LOG_H

#ifdef __cplusplus
extern "C" {
#endif

/** Уровни сообщений. */
typedef enum kage_log_level {
  KAGE_LOG_TRACE = 0,
  KAGE_LOG_INFO = 1,
  KAGE_LOG_WARN = 2,
  KAGE_LOG_ERROR = 3
} kage_log_level;

/** Состояние логгера. */
typedef struct kage_log {
  kage_log_level min_level; /**< Сообщения ниже уровня отбрасываются. */
} kage_log;

/**
 * Инициализирует логгер.
 *
 * @param log Логгер.
 * @param min_level Минимальный уровень.
 */
void kage_log_init(kage_log *log, kage_log_level min_level);

/**
 * Печатает сообщение, если level >= min_level.
 *
 * @param log Логгер.
 * @param level Уровень.
 * @param fmt Формат printf.
 */
void kage_log_write(kage_log *log, kage_log_level level, const char *fmt, ...);

#define kage_log_trace(log, ...)                                               \
  kage_log_write((log), KAGE_LOG_TRACE, __VA_ARGS__)
#define kage_log_info(log, ...)                                                \
  kage_log_write((log), KAGE_LOG_INFO, __VA_ARGS__)
#define kage_log_warn(log, ...)                                                \
  kage_log_write((log), KAGE_LOG_WARN, __VA_ARGS__)
#define kage_log_error(log, ...)                                               \
  kage_log_write((log), KAGE_LOG_ERROR, __VA_ARGS__)

#ifdef __cplusplus
}
#endif

#endif /* KAGE_LOG_H */
