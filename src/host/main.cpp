/**
 * @file main.cpp
 * @brief Host: плагины, опциональное SDL-окно, RHI clear/present.
 */

#include "window_sdl.h"

#include "kage/api.h"
#include "kage/event.h"
#include "kage/log.h"
#include "kage/plugin.h"
#include "kage/rhi/rhi.h"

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

static void cleanup_rhi(const kage_rhi_vtable *rhi, kage_rhi_swapchain *sc,
                        kage_rhi_device *device) {
  if (rhi == nullptr) {
    return;
  }
  if (sc != nullptr && rhi->swapchain_destroy != nullptr) {
    rhi->swapchain_destroy(sc);
  }
  if (device != nullptr && rhi->device_destroy != nullptr) {
    rhi->device_destroy(device);
  }
}

int main(int argc, char **argv) {
  const char *plugins[KAGE_PLUGIN_MAX];
  uint32_t plugin_count = 0;
  int frames = 3;
  int use_window = 0;
  int enable_validation = 0;

  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--plugin") == 0 && i + 1 < argc) {
      if (plugin_count >= KAGE_PLUGIN_MAX) {
        std::fprintf(stderr, "too many plugins\n");
        return 1;
      }
      plugins[plugin_count++] = argv[++i];
    } else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
      frames = parse_positive_int(argv[++i]);
    } else if (std::strcmp(argv[i], "--window") == 0) {
      use_window = 1;
    } else if (std::strcmp(argv[i], "--validation") == 0) {
      enable_validation = 1;
    } else if (std::strcmp(argv[i], "--help") == 0) {
      std::printf("usage: kage_host [--plugin path.so]... [--frames N] "
                  "[--window] [--validation]\n");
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

  kage_window *window = nullptr;
  uint32_t win_w = 1280u;
  uint32_t win_h = 720u;
  if (use_window) {
    if (rt.api.rhi == nullptr) {
      kage_log_error(&rt.log, "--window requires an RHI plugin");
      kage_plugin_manager_shutdown(&mgr);
      kage_api_shutdown(&rt);
      return 1;
    }
    window = kage_window_create("Kage", win_w, win_h);
    if (window == nullptr) {
      kage_log_error(&rt.log, "window create failed");
      kage_plugin_manager_shutdown(&mgr);
      kage_api_shutdown(&rt);
      return 1;
    }
    kage_window_size(window, &win_w, &win_h);
  }

  kage_rhi_device *rhi_device = nullptr;
  kage_rhi_swapchain *rhi_sc = nullptr;
  const kage_rhi_vtable *rhi = rt.api.rhi;

  if (rhi != nullptr) {
    if (rhi->device_create == nullptr || rhi->device_destroy == nullptr ||
        rhi->cmd_begin == nullptr || rhi->cmd_end_submit == nullptr) {
      kage_log_error(&rt.log, "rhi vtable incomplete");
      kage_window_destroy(window);
      kage_plugin_manager_shutdown(&mgr);
      kage_api_shutdown(&rt);
      return 1;
    }

    kage_rhi_device_desc desc{};
    desc.app_name = "kage_host";
    desc.enable_validation = enable_validation != 0 ? 1u : 0u;
    if (rhi->device_create(&desc, &rhi_device) != 0 || rhi_device == nullptr) {
      kage_log_error(&rt.log, "rhi device_create failed");
      kage_window_destroy(window);
      kage_plugin_manager_shutdown(&mgr);
      kage_api_shutdown(&rt);
      return 1;
    }
    kage_log_info(&rt.log, "rhi device ready");

    if (use_window) {
      if (rhi->swapchain_create == nullptr ||
          rhi->swapchain_destroy == nullptr ||
          rhi->swapchain_present == nullptr || rhi->cmd_clear == nullptr) {
        kage_log_error(&rt.log, "rhi vtable missing swapchain/clear");
        cleanup_rhi(rhi, nullptr, rhi_device);
        kage_window_destroy(window);
        kage_plugin_manager_shutdown(&mgr);
        kage_api_shutdown(&rt);
        return 1;
      }
      if (rhi->swapchain_create(rhi_device, kage_window_raw(window), win_w,
                                win_h, &rhi_sc) != 0 ||
          rhi_sc == nullptr) {
        kage_log_error(&rt.log, "rhi swapchain_create failed");
        cleanup_rhi(rhi, nullptr, rhi_device);
        kage_window_destroy(window);
        kage_plugin_manager_shutdown(&mgr);
        kage_api_shutdown(&rt);
        return 1;
      }
      kage_log_info(&rt.log, "rhi swapchain ready %ux%u", win_w, win_h);
    }
  }

  kage_rhi_clear clear{};
  clear.r = 0.12f;
  clear.g = 0.18f;
  clear.b = 0.28f;
  clear.a = 1.0f;

  for (int frame = 0; frame < frames && g_running.load(); ++frame) {
    if (window != nullptr && kage_window_poll(window) == 0) {
      break;
    }

    kage_arena_reset(&rt.frame_arena);
    const float dt = 1.0f / 60.0f;

    if (rhi != nullptr && rhi_device != nullptr && use_window) {
      kage_rhi_cmd *cmd = nullptr;
      if (rhi->cmd_begin(rhi_device, rhi_sc, &cmd) != 0 ||
          rhi->cmd_clear(cmd, &clear) != 0 || rhi->cmd_end_submit(cmd) != 0 ||
          rhi->swapchain_present(rhi_sc) != 0) {
        kage_log_error(&rt.log, "rhi window frame failed");
        cleanup_rhi(rhi, rhi_sc, rhi_device);
        kage_window_destroy(window);
        kage_plugin_manager_shutdown(&mgr);
        kage_api_shutdown(&rt);
        return 1;
      }
    } else if (rhi != nullptr && rhi_device != nullptr && !use_window) {
      /* Headless: кадр без swapchain (null допускает NULL sc). */
      kage_rhi_cmd *cmd = nullptr;
      if (rhi->cmd_begin(rhi_device, nullptr, &cmd) == 0) {
        if (rhi->cmd_end_submit(cmd) != 0) {
          kage_log_error(&rt.log, "rhi headless frame failed");
          cleanup_rhi(rhi, nullptr, rhi_device);
          kage_plugin_manager_shutdown(&mgr);
          kage_api_shutdown(&rt);
          return 1;
        }
      }
      /* Vulkan отклоняет NULL swapchain — device-only smoke, ок. */
    }

    kage_plugin_tick_all(&mgr, dt);
    (void)kage_event_publish(&rt.bus, KAGE_EVENT_FRAME, &dt);
  }

  cleanup_rhi(rhi, rhi_sc, rhi_device);
  kage_window_destroy(window);
  kage_plugin_manager_shutdown(&mgr);
  kage_api_shutdown(&rt);
  return 0;
}
