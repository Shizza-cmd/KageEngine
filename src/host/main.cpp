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
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static std::atomic<bool> g_running{true};

struct host_state {
  kage_runtime *rt;
  kage_plugin_manager *mgr;
  kage_window *window;
  const kage_rhi_vtable *rhi;
  kage_rhi_swapchain *sc;
  kage_rhi_device *device;
};

static void kage_on_signal(int /*sig*/) {
  g_running.store(false);
}

static int parse_positive_int(const char *s) {
  char *end = nullptr;
  unsigned long value = 0ul;
  if (s == nullptr || *s == '\0') {
    return 1;
  }
  value = std::strtoul(s, &end, 10);
  if (end == s || *end != '\0' || value == 0ul ||
      value > (unsigned long)INT_MAX) {
    return 1;
  }
  return (int)value;
}

static void host_cleanup(host_state *st) {
  if (st == nullptr) {
    return;
  }
  if (st->rhi != nullptr) {
    if (st->sc != nullptr && st->rhi->swapchain_destroy != nullptr) {
      st->rhi->swapchain_destroy(st->sc);
      st->sc = nullptr;
    }
    if (st->device != nullptr && st->rhi->device_destroy != nullptr) {
      st->rhi->device_destroy(st->device);
      st->device = nullptr;
    }
  }
  if (st->window != nullptr) {
    kage_window_destroy(st->window);
    st->window = nullptr;
  }
  if (st->mgr != nullptr) {
    kage_plugin_manager_shutdown(st->mgr);
  }
  if (st->rt != nullptr) {
    kage_api_shutdown(st->rt);
  }
}

int main(int argc, char **argv) {
  const char *plugins[KAGE_PLUGIN_MAX];
  uint32_t plugin_count = 0;
  int frames = 3;
  int use_window = 0;
  int enable_validation = 0;
  int exit_code = 0;
  kage_runtime rt{};
  kage_plugin_manager mgr{};
  host_state st{};
  uint32_t win_w = 1280u;
  uint32_t win_h = 720u;
  kage_rhi_clear clear{};

  st.rt = &rt;
  st.mgr = &mgr;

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

  if (kage_api_init(&rt, 1024u * 1024u) != 0) {
    std::fprintf(stderr, "kage_api_init failed\n");
    return 1;
  }
  kage_plugin_manager_init(&mgr, &rt.api);

  for (uint32_t i = 0; i < plugin_count; ++i) {
    const int rc = kage_plugin_load(&mgr, plugins[i]);
    if (rc != KAGE_PLUGIN_OK) {
      kage_log_error(&rt.log, "failed to load plugin %s (code %d)", plugins[i],
                     rc);
      exit_code = 1;
      goto cleanup;
    }
    kage_log_info(&rt.log, "loaded plugin: %s", plugins[i]);
  }

  if (use_window) {
    if (rt.api.rhi == nullptr) {
      kage_log_error(&rt.log, "--window requires an RHI plugin");
      exit_code = 1;
      goto cleanup;
    }
    st.window = kage_window_create("Kage", win_w, win_h);
    if (st.window == nullptr) {
      kage_log_error(&rt.log, "window create failed");
      exit_code = 1;
      goto cleanup;
    }
    kage_window_size(st.window, &win_w, &win_h);
  }

  st.rhi = rt.api.rhi;
  if (st.rhi != nullptr) {
    if (st.rhi->device_create == nullptr || st.rhi->device_destroy == nullptr ||
        st.rhi->cmd_begin == nullptr || st.rhi->cmd_end_submit == nullptr) {
      kage_log_error(&rt.log, "rhi vtable incomplete");
      exit_code = 1;
      goto cleanup;
    }

    kage_rhi_device_desc desc{};
    desc.app_name = "kage_host";
    desc.enable_validation = enable_validation != 0 ? 1u : 0u;
    if (st.rhi->device_create(&desc, &st.device) != 0 || st.device == nullptr) {
      kage_log_error(&rt.log, "rhi device_create failed");
      exit_code = 1;
      goto cleanup;
    }
    kage_log_info(&rt.log, "rhi device ready");

    if (use_window) {
      if (st.rhi->swapchain_create == nullptr ||
          st.rhi->swapchain_destroy == nullptr ||
          st.rhi->swapchain_present == nullptr ||
          st.rhi->cmd_clear == nullptr) {
        kage_log_error(&rt.log, "rhi vtable missing swapchain/clear");
        exit_code = 1;
        goto cleanup;
      }
      if (st.rhi->swapchain_create(st.device, kage_window_raw(st.window), win_w,
                                   win_h, &st.sc) != 0 ||
          st.sc == nullptr) {
        kage_log_error(&rt.log, "rhi swapchain_create failed");
        exit_code = 1;
        goto cleanup;
      }
      kage_log_info(&rt.log, "rhi swapchain ready %ux%u", win_w, win_h);
    }
  }

  clear.r = 0.12f;
  clear.g = 0.18f;
  clear.b = 0.28f;
  clear.a = 1.0f;

  for (int frame = 0; frame < frames && g_running.load(); ++frame) {
    if (st.window != nullptr && kage_window_poll(st.window) == 0) {
      break;
    }

    kage_arena_reset(&rt.frame_arena);
    const float dt = 1.0f / 60.0f;

    /* RHI-кадр только с окном; headless — device-only smoke. */
    if (use_window && st.rhi != nullptr && st.device != nullptr &&
        st.sc != nullptr) {
      kage_rhi_cmd *cmd = nullptr;
      const int begin = st.rhi->cmd_begin(st.device, st.sc, &cmd);
      if (begin == 1) {
        /* minimized / swapchain deferred — пропуск кадра */
      } else if (begin != 0 || st.rhi->cmd_clear(cmd, &clear) != 0 ||
                 st.rhi->cmd_end_submit(cmd) != 0 ||
                 st.rhi->swapchain_present(st.sc) != 0) {
        kage_log_error(&rt.log, "rhi window frame failed");
        exit_code = 1;
        goto cleanup;
      }
    }

    kage_plugin_tick_all(&mgr, dt);
    (void)kage_event_publish(&rt.bus, KAGE_EVENT_FRAME, &dt);
  }

cleanup:
  host_cleanup(&st);
  return exit_code;
}
