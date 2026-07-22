/**
 * @file main.cpp
 * @brief Тонкий host: загрузка плагинов и кадр с EVENT_FRAME.
 */

#include "kage/api.h"
#include "kage/event.h"
#include "kage/log.h"
#include "kage/plugin.h"

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstring>

static std::atomic<bool> g_running{true};

static void kage_on_signal(int /*sig*/) {
  g_running.store(false);
}

static int parse_positive_int(const char *s) {
  int value = 0;
  if (s == nullptr || *s == '\0') {
    return 1;
  }
  for (const char *p = s; *p != '\0'; ++p) {
    if (*p < '0' || *p > '9') {
      return 1;
    }
    value = value * 10 + (*p - '0');
  }
  return value > 0 ? value : 1;
}

int main(int argc, char **argv) {
  const char *plugins[KAGE_PLUGIN_MAX];
  uint32_t plugin_count = 0;
  int frames = 3;

  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--plugin") == 0 && i + 1 < argc) {
      if (plugin_count >= KAGE_PLUGIN_MAX) {
        std::fprintf(stderr, "too many plugins\n");
        return 1;
      }
      plugins[plugin_count++] = argv[++i];
    } else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
      frames = parse_positive_int(argv[++i]);
    } else if (std::strcmp(argv[i], "--help") == 0) {
      std::printf("usage: kage_host [--plugin path.so]... [--frames N]\n");
      return 0;
    } else {
      std::fprintf(stderr, "unknown arg: %s\n", argv[i]);
      return 1;
    }
  }

  std::signal(SIGINT, kage_on_signal);

  kage_runtime rt;
  if (kage_api_init(&rt, 1024u * 1024u) != 0) {
    std::fprintf(stderr, "kage_api_init failed\n");
    return 1;
  }

  kage_plugin_manager mgr;
  kage_plugin_manager_init(&mgr, &rt.api);

  for (uint32_t i = 0; i < plugin_count; ++i) {
    const int rc = kage_plugin_load(&mgr, plugins[i]);
    if (rc != KAGE_PLUGIN_OK) {
      kage_log_error(&rt.log, "failed to load plugin %s (code %d)", plugins[i],
                     rc);
      kage_plugin_manager_shutdown(&mgr);
      kage_api_shutdown(&rt);
      return 1;
    }
    kage_log_info(&rt.log, "loaded plugin: %s", plugins[i]);
  }

  for (int frame = 0; frame < frames && g_running.load(); ++frame) {
    kage_arena_reset(&rt.frame_arena);
    const float dt = 1.0f / 60.0f;
    kage_plugin_tick_all(&mgr, dt);
    (void)kage_event_publish(&rt.bus, KAGE_EVENT_FRAME, &dt);
  }

  kage_plugin_manager_shutdown(&mgr);
  kage_api_shutdown(&rt);
  return 0;
}
