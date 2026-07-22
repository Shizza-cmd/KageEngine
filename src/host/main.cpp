/**
 * @file main.cpp
 * @brief Host: плагины, SDL-окно, RHI clear/draw/present.
 */

#include "mesh_gltf.h"
#include "texture_stb.h"
#include "window_sdl.h"

#if defined(KAGE_HAS_IMGUI)
#include "imgui_layer.h"
#endif

#if defined(KAGE_HAS_FLECS)
#include "ecs_world.h"
#endif

#include "kage/api.h"
#include "kage/event.h"
#include "kage/log.h"
#include "kage/plugin.h"
#include "kage/rhi/rhi.h"

#include "../../shaders/tri_tex_spirv.h"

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
  kage_rhi_buffer *vbo;
  kage_rhi_buffer *ibo;
  kage_rhi_pipeline *pipeline;
  kage_rhi_texture *texture;
  uint32_t draw_vertices;
  uint32_t draw_indices;
#if defined(KAGE_HAS_IMGUI)
  kage_imgui_layer *imgui;
  const char *rhi_plugin_path;
#endif
#if defined(KAGE_HAS_FLECS)
  kage_ecs_world *ecs;
#endif
};

struct draw_ctx {
  host_state *st;
  kage_rhi_cmd *cmd;
  int rc;
  int drew;
};

static void kage_on_signal(int /*sig*/) {
  g_running.store(false);
}

/** Парсит N кадров; 0 = бесконечно (до закрытия окна / сигнала). */
static int parse_frames_arg(const char *s) {
  char *end = nullptr;
  unsigned long value = 0ul;
  if (s == nullptr || *s == '\0') {
    return 3;
  }
  value = std::strtoul(s, &end, 10);
  if (end == s || *end != '\0' || value > (unsigned long)INT_MAX) {
    return 3;
  }
  return (int)value;
}

static void host_cleanup(host_state *st) {
  if (st == nullptr) {
    return;
  }
  if (st->rhi != nullptr) {
#if defined(KAGE_HAS_IMGUI)
    if (st->imgui != nullptr) {
      kage_imgui_destroy(st->imgui);
      st->imgui = nullptr;
    }
#endif
    if (st->pipeline != nullptr && st->rhi->pipeline_destroy != nullptr) {
      st->rhi->pipeline_destroy(st->pipeline);
      st->pipeline = nullptr;
    }
    if (st->texture != nullptr && st->rhi->texture_destroy != nullptr) {
      st->rhi->texture_destroy(st->texture);
      st->texture = nullptr;
    }
    if (st->ibo != nullptr && st->rhi->buffer_destroy != nullptr) {
      st->rhi->buffer_destroy(st->ibo);
      st->ibo = nullptr;
    }
    if (st->vbo != nullptr && st->rhi->buffer_destroy != nullptr) {
      st->rhi->buffer_destroy(st->vbo);
      st->vbo = nullptr;
    }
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
#if defined(KAGE_HAS_FLECS)
  if (st->ecs != nullptr) {
    kage_ecs_destroy(st->ecs);
    st->ecs = nullptr;
  }
#endif
  if (st->mgr != nullptr) {
    kage_plugin_manager_shutdown(st->mgr);
  }
  if (st->rt != nullptr) {
    kage_api_shutdown(st->rt);
  }
}

static int host_draw_mesh(host_state *st, kage_rhi_cmd *cmd) {
  if (st == nullptr || cmd == nullptr || st->rhi == nullptr ||
      st->pipeline == nullptr || st->vbo == nullptr) {
    return -1;
  }
  if (st->ibo != nullptr && st->draw_indices > 0u &&
      st->rhi->cmd_draw_indexed != nullptr) {
    return st->rhi->cmd_draw_indexed(cmd, st->pipeline, st->vbo, st->ibo,
                                     st->draw_indices);
  }
  return st->rhi->cmd_draw(cmd, st->pipeline, st->vbo, st->draw_vertices);
}

#if defined(KAGE_HAS_FLECS)
static void host_draw_at_position(const kage_ecs_position *pos, void *user) {
  draw_ctx *ctx = (draw_ctx *)user;
  if (ctx == nullptr || ctx->rc != 0 || pos == nullptr || ctx->st == nullptr ||
      ctx->st->rhi == nullptr) {
    return;
  }
  if (ctx->st->rhi->cmd_set_translation == nullptr ||
      ctx->st->rhi->cmd_set_translation(ctx->cmd, pos->x, pos->y) != 0) {
    ctx->rc = -1;
    return;
  }
  ctx->rc = host_draw_mesh(ctx->st, ctx->cmd);
  ctx->drew = 1;
}
#endif

int main(int argc, char **argv) {
  const char *plugins[KAGE_PLUGIN_MAX];
  uint32_t plugin_count = 0;
  int frames = 3;
  int use_window = 0;
  int enable_validation = 0;
  int use_imgui = 0;
  int use_ecs = 0;
  int use_texture = 0;
  int exit_code = 0;
  const char *mesh_path = nullptr;
  const char *texture_path = nullptr;
  kage_runtime rt{};
  kage_plugin_manager mgr{};
  host_state st{};
  uint32_t win_w = 1280u;
  uint32_t win_h = 720u;
  kage_rhi_clear clear{};
  kage_mesh_cpu mesh{};
  /* float2 pos + float3 color */
  const float tri_verts[] = {
      0.0f, -0.5f, 1.0f,  0.2f, 0.2f, 0.5f, 0.5f, 0.2f,
      1.0f, 0.2f,  -0.5f, 0.5f, 0.2f, 0.2f, 1.0f,
  };

  st.rt = &rt;
  st.mgr = &mgr;
  st.draw_vertices = 3u;

  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--plugin") == 0 && i + 1 < argc) {
      if (plugin_count >= KAGE_PLUGIN_MAX) {
        std::fprintf(stderr, "too many plugins\n");
        return 1;
      }
      plugins[plugin_count++] = argv[++i];
    } else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
      frames = parse_frames_arg(argv[++i]);
    } else if (std::strcmp(argv[i], "--window") == 0) {
      use_window = 1;
    } else if (std::strcmp(argv[i], "--validation") == 0) {
      enable_validation = 1;
    } else if (std::strcmp(argv[i], "--mesh") == 0 && i + 1 < argc) {
      mesh_path = argv[++i];
    } else if (std::strcmp(argv[i], "--texture") == 0) {
      use_texture = 1;
      if (i + 1 < argc && argv[i + 1][0] != '-') {
        texture_path = argv[++i];
      } else {
        texture_path = "assets/pixel.png";
      }
    } else if (std::strcmp(argv[i], "--imgui") == 0) {
      use_imgui = 1;
    } else if (std::strcmp(argv[i], "--ecs") == 0) {
      use_ecs = 1;
    } else if (std::strcmp(argv[i], "--help") == 0) {
      std::printf("usage: kage_host [--plugin path]... [--frames N] "
                  "[--window] [--validation] [--mesh path.gltf] "
                  "[--texture [path.png]] [--imgui] [--ecs]\n"
                  "  --frames 0  run until window close / Ctrl+C\n");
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

#if defined(KAGE_HAS_FLECS)
  if (use_ecs) {
    st.ecs = kage_ecs_create();
    if (st.ecs == nullptr) {
      kage_log_error(&rt.log, "ecs create failed");
      exit_code = 1;
      goto cleanup;
    }
    (void)kage_ecs_spawn(st.ecs, -0.25f, 0.15f);
    (void)kage_ecs_spawn(st.ecs, 0.25f, -0.15f);
    kage_log_info(&rt.log, "ecs ready (2 entities)");
  }
#else
  if (use_ecs) {
    kage_log_error(&rt.log, "built without KAGE_HAS_FLECS");
    exit_code = 1;
    goto cleanup;
  }
#endif

  for (uint32_t i = 0; i < plugin_count; ++i) {
    const int rc = kage_plugin_load(&mgr, plugins[i]);
    if (rc != KAGE_PLUGIN_OK) {
      kage_log_error(&rt.log, "failed to load plugin %s (code %d)", plugins[i],
                     rc);
      exit_code = 1;
      goto cleanup;
    }
    kage_log_info(&rt.log, "loaded plugin: %s", plugins[i]);
#if defined(KAGE_HAS_IMGUI)
    if (std::strstr(plugins[i], "rhi_vulkan") != nullptr) {
      st.rhi_plugin_path = plugins[i];
    }
#endif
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
      if (st.rhi->buffer_create == nullptr || st.rhi->buffer_write == nullptr ||
          st.rhi->pipeline_create == nullptr || st.rhi->cmd_draw == nullptr ||
          st.rhi->cmd_bind_texture == nullptr ||
          st.rhi->cmd_set_translation == nullptr) {
        kage_log_error(&rt.log, "rhi vtable missing draw path");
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

      if (mesh_path != nullptr) {
        if (kage_mesh_load_gltf(mesh_path, &mesh) != 0 ||
            mesh.vertex_count == 0u) {
          kage_log_error(&rt.log, "mesh load failed: %s", mesh_path);
          exit_code = 1;
          goto cleanup;
        }
        const size_t vbytes = (size_t)mesh.vertex_count * 5u * sizeof(float);
        if (st.rhi->buffer_create(st.device, vbytes, KAGE_RHI_BUFFER_VERTEX,
                                  &st.vbo) != 0 ||
            st.rhi->buffer_write(st.vbo, mesh.vertices, vbytes) != 0) {
          kage_log_error(&rt.log, "mesh vbo failed");
          exit_code = 1;
          goto cleanup;
        }
        st.draw_vertices = mesh.vertex_count;
        if (mesh.index_count > 0u && mesh.indices != nullptr) {
          const size_t ibytes = (size_t)mesh.index_count * sizeof(uint32_t);
          if (st.rhi->buffer_create(st.device, ibytes, KAGE_RHI_BUFFER_INDEX,
                                    &st.ibo) != 0 ||
              st.rhi->buffer_write(st.ibo, mesh.indices, ibytes) != 0) {
            kage_log_error(&rt.log, "mesh ibo failed");
            exit_code = 1;
            goto cleanup;
          }
          st.draw_indices = mesh.index_count;
        }
        kage_log_info(&rt.log, "mesh loaded: %u verts %u indices",
                      st.draw_vertices, st.draw_indices);
        kage_mesh_cpu_free(&mesh);
      } else if (st.rhi->buffer_create(st.device, sizeof(tri_verts),
                                       KAGE_RHI_BUFFER_VERTEX, &st.vbo) != 0 ||
                 st.vbo == nullptr ||
                 st.rhi->buffer_write(st.vbo, tri_verts, sizeof(tri_verts)) !=
                     0) {
        kage_log_error(&rt.log, "rhi triangle buffer failed");
        exit_code = 1;
        goto cleanup;
      }

      if (use_texture) {
        int tw = 0;
        int th = 0;
        unsigned char *rgba = kage_texture_load_rgba(texture_path, &tw, &th);
        if (rgba == nullptr || tw <= 0 || th <= 0) {
          kage_log_error(&rt.log, "texture load failed: %s", texture_path);
          exit_code = 1;
          goto cleanup;
        }
        if (st.rhi->texture_create == nullptr ||
            st.rhi->texture_write == nullptr ||
            st.rhi->texture_create(st.device, (uint32_t)tw, (uint32_t)th,
                                   KAGE_RHI_FORMAT_RGBA8_UNORM,
                                   &st.texture) != 0 ||
            st.rhi->texture_write(st.texture, rgba,
                                  (size_t)tw * (size_t)th * 4u) != 0) {
          kage_texture_free(rgba);
          kage_log_error(&rt.log, "rhi texture upload failed");
          exit_code = 1;
          goto cleanup;
        }
        kage_texture_free(rgba);
        kage_log_info(&rt.log, "texture ready: %s (%dx%d)", texture_path, tw,
                      th);
      }

      kage_rhi_pipeline_desc pdesc{};
      pdesc.vs_spirv = kage_tri_tex_vert_spirv;
      pdesc.vs_bytes = kage_tri_tex_vert_spirv_WORDS * sizeof(uint32_t);
      pdesc.fs_spirv = kage_tri_tex_frag_spirv;
      pdesc.fs_bytes = kage_tri_tex_frag_spirv_WORDS * sizeof(uint32_t);
      if (st.rhi->pipeline_create(st.device, &pdesc, &st.pipeline) != 0 ||
          st.pipeline == nullptr) {
        kage_log_error(&rt.log, "rhi pipeline_create failed");
        exit_code = 1;
        goto cleanup;
      }
      kage_log_info(&rt.log, "rhi pipeline ready");

#if defined(KAGE_HAS_IMGUI)
      if (use_imgui) {
        if (st.rhi_plugin_path == nullptr) {
          kage_log_error(&rt.log, "--imgui requires kage_rhi_vulkan plugin");
          exit_code = 1;
          goto cleanup;
        }
        st.imgui = kage_imgui_create(kage_window_raw(st.window), st.device,
                                     st.sc, st.rhi_plugin_path);
        if (st.imgui == nullptr) {
          kage_log_error(&rt.log, "imgui create failed");
          exit_code = 1;
          goto cleanup;
        }
        kage_window_set_event_hook(
            st.window,
            [](const void *ev, void *user) {
              kage_imgui_process_event((kage_imgui_layer *)user, ev);
            },
            st.imgui);
        kage_log_info(&rt.log, "imgui ready");
      }
#else
      if (use_imgui) {
        kage_log_error(&rt.log, "built without KAGE_HAS_IMGUI");
        exit_code = 1;
        goto cleanup;
      }
#endif
    }
  }

  clear.r = 0.12f;
  clear.g = 0.18f;
  clear.b = 0.28f;
  clear.a = 1.0f;

  for (int frame = 0; (frames == 0 || frame < frames) && g_running.load();
       ++frame) {
    uint32_t resized_w = 0u;
    uint32_t resized_h = 0u;
    if (st.window != nullptr) {
      const int poll = kage_window_poll(st.window);
      if (poll == 0) {
        break;
      }
      if (kage_window_consume_resize(st.window, &resized_w, &resized_h) != 0 &&
          st.rhi != nullptr && st.rhi->swapchain_resize != nullptr &&
          st.sc != nullptr) {
        const int rrc = st.rhi->swapchain_resize(st.sc, resized_w, resized_h);
        if (rrc < 0) {
          kage_log_error(&rt.log, "rhi swapchain_resize failed");
          exit_code = 1;
          goto cleanup;
        }
      }
    }

    kage_arena_reset(&rt.frame_arena);
    const float dt = 1.0f / 60.0f;

#if defined(KAGE_HAS_FLECS)
    if (st.ecs != nullptr) {
      uint32_t active = 0u;
      kage_ecs_progress(st.ecs, dt, &active);
      if (frame == 0) {
        kage_log_info(&rt.log, "ecs active entities: %u", active);
      }
    }
#endif

    if (use_window && st.rhi != nullptr && st.device != nullptr &&
        st.sc != nullptr) {
      kage_rhi_cmd *cmd = nullptr;
      const int begin = st.rhi->cmd_begin(st.device, st.sc, &cmd);
      if (begin == 1) {
        /* minimized / swapchain deferred */
      } else if (begin != 0 || st.rhi->cmd_clear(cmd, &clear) != 0) {
        kage_log_error(&rt.log, "rhi window frame failed");
        exit_code = 1;
        goto cleanup;
      } else {
        int draw_rc = 0;
        if (st.rhi->cmd_bind_texture(cmd, st.texture) != 0) {
          draw_rc = -1;
        } else if (st.pipeline != nullptr && st.vbo != nullptr) {
#if defined(KAGE_HAS_FLECS)
          if (st.ecs != nullptr) {
            draw_ctx ctx{};
            ctx.st = &st;
            ctx.cmd = cmd;
            kage_ecs_foreach_position(st.ecs, host_draw_at_position, &ctx);
            draw_rc = ctx.rc;
            if (draw_rc == 0 && ctx.drew == 0) {
              /* все sleeping — пустой кадр ok */
            }
          } else
#endif
          {
            if (st.rhi->cmd_set_translation(cmd, 0.0f, 0.0f) != 0) {
              draw_rc = -1;
            } else {
              draw_rc = host_draw_mesh(&st, cmd);
            }
          }
        }
#if defined(KAGE_HAS_IMGUI)
        if (draw_rc == 0 && st.imgui != nullptr) {
          draw_rc = kage_imgui_render(st.imgui, cmd, dt, &clear, plugin_count);
        }
#endif
        if (draw_rc != 0 || st.rhi->cmd_end_submit(cmd) != 0 ||
            st.rhi->swapchain_present(st.sc) != 0) {
          kage_log_error(&rt.log, "rhi window frame failed");
          exit_code = 1;
          goto cleanup;
        }
      }
    }

    kage_plugin_tick_all(&mgr, dt);
    (void)kage_event_publish(&rt.bus, KAGE_EVENT_FRAME, &dt);
  }

cleanup:
  kage_mesh_cpu_free(&mesh);
  host_cleanup(&st);
  return exit_code;
}
