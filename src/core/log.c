/**
 * @file log.c
 * @brief Реализация простого логгера.
 */

#include "kage/log.h"
#include "kage/assert.h"

#include <stdarg.h>
#include <stdio.h>

void kage_log_init(kage_log *log, kage_log_level min_level) {
  KAGE_REQUIRE(log != NULL);
  log->min_level = min_level;
}

static const char *level_tag(kage_log_level level) {
  switch (level) {
  case KAGE_LOG_TRACE:
    return "TRACE";
  case KAGE_LOG_INFO:
    return "INFO";
  case KAGE_LOG_WARN:
    return "WARN";
  case KAGE_LOG_ERROR:
    return "ERROR";
  }
  return "INFO";
}

void kage_log_write(kage_log *log, kage_log_level level, const char *fmt, ...) {
  KAGE_REQUIRE(log != NULL);
  KAGE_REQUIRE(fmt != NULL);

  if (level < log->min_level) {
    return;
  }

  FILE *out = (level >= KAGE_LOG_WARN) ? stderr : stdout;
  fprintf(out, "[%s] ", level_tag(level));

  va_list args;
  va_start(args, fmt);
  vfprintf(out, fmt, args);
  va_end(args);

  fputc('\n', out);
}
