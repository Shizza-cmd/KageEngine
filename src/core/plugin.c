/**
 * @file plugin.c
 * @brief Загрузка плагинов через dlopen / LoadLibrary и static registry.
 */

#include "kage/plugin.h"
#include "kage/assert.h"

#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

void kage_plugin_manager_init(kage_plugin_manager *mgr, kage_api *api) {
  KAGE_REQUIRE(mgr != NULL);
  KAGE_REQUIRE(api != NULL);
  memset(mgr, 0, sizeof(*mgr));
  mgr->api = api;
}

static int activate_plugin(kage_plugin_manager *mgr, void *handle,
                           const kage_plugin_desc *desc) {
  KAGE_ASSERT(mgr != NULL);
  KAGE_ASSERT(desc != NULL);

  if (mgr->count >= KAGE_PLUGIN_MAX) {
    return KAGE_PLUGIN_ERR_FULL;
  }
  if (desc->abi_version != KAGE_ABI_VERSION) {
    return KAGE_PLUGIN_ERR_ABI;
  }
  if (desc->init == NULL) {
    return KAGE_PLUGIN_ERR_INIT;
  }

  const int rc = desc->init(mgr->api);
  if (rc != 0) {
    return KAGE_PLUGIN_ERR_INIT;
  }

  kage_plugin_slot *slot = &mgr->slots[mgr->count];
  slot->handle = handle;
  slot->desc = desc;
  slot->loaded = 1;
  mgr->count++;
  return KAGE_PLUGIN_OK;
}

int kage_plugin_register_static(kage_plugin_manager *mgr,
                                kage_plugin_entry_fn entry) {
  if (mgr == NULL || entry == NULL) {
    return KAGE_PLUGIN_ERR_ARG;
  }
  const kage_plugin_desc *desc = entry();
  if (desc == NULL) {
    return KAGE_PLUGIN_ERR_SYMBOL;
  }
  return activate_plugin(mgr, NULL, desc);
}

static void log_plugin_error(kage_plugin_manager *mgr, const char *prefix,
                             const char *detail) {
  if (mgr != NULL && mgr->api != NULL && mgr->api->log_write != NULL &&
      mgr->api->log != NULL) {
    mgr->api->log_write(mgr->api->log, KAGE_LOG_ERROR, "%s: %s", prefix,
                        detail != NULL ? detail : "unknown");
  } else {
    fprintf(stderr, "%s: %s\n", prefix, detail != NULL ? detail : "unknown");
  }
}

int kage_plugin_load(kage_plugin_manager *mgr, const char *path) {
  if (mgr == NULL || path == NULL) {
    return KAGE_PLUGIN_ERR_ARG;
  }
  if (mgr->count >= KAGE_PLUGIN_MAX) {
    return KAGE_PLUGIN_ERR_FULL;
  }

#if defined(_WIN32)
  HMODULE handle = LoadLibraryA(path);
  if (handle == NULL) {
    char buf[64];
    snprintf(buf, sizeof(buf), "GetLastError=%lu",
             (unsigned long)GetLastError());
    log_plugin_error(mgr, "LoadLibrary failed", buf);
    return KAGE_PLUGIN_ERR_OPEN;
  }

  union {
    FARPROC proc;
    kage_plugin_entry_fn fn;
  } sym;
  sym.proc = GetProcAddress(handle, "kage_plugin_entry");
  if (sym.proc == NULL || sym.fn == NULL) {
    log_plugin_error(mgr, "GetProcAddress failed", "kage_plugin_entry");
    FreeLibrary(handle);
    return KAGE_PLUGIN_ERR_SYMBOL;
  }

  const kage_plugin_desc *desc = sym.fn();
  if (desc == NULL) {
    FreeLibrary(handle);
    return KAGE_PLUGIN_ERR_SYMBOL;
  }

  const int rc = activate_plugin(mgr, (void *)handle, desc);
  if (rc != KAGE_PLUGIN_OK) {
    FreeLibrary(handle);
    return rc;
  }
  return KAGE_PLUGIN_OK;
#else
  void *handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  if (handle == NULL) {
    const char *dlerr = dlerror();
    log_plugin_error(mgr, "dlopen failed", dlerr);
    return KAGE_PLUGIN_ERR_OPEN;
  }

  dlerror();
  /* POSIX: dlsym возвращает void*; union обходит pedantic C (object→function).
   */
  union {
    void *obj;
    kage_plugin_entry_fn fn;
  } sym;
  sym.obj = dlsym(handle, "kage_plugin_entry");
  const char *err = dlerror();
  if (err != NULL || sym.fn == NULL) {
    log_plugin_error(mgr, "dlsym failed", err != NULL ? err : "NULL entry");
    dlclose(handle);
    return KAGE_PLUGIN_ERR_SYMBOL;
  }
  kage_plugin_entry_fn entry = sym.fn;

  const kage_plugin_desc *desc = entry();
  if (desc == NULL) {
    dlclose(handle);
    return KAGE_PLUGIN_ERR_SYMBOL;
  }

  const int rc = activate_plugin(mgr, handle, desc);
  if (rc != KAGE_PLUGIN_OK) {
    dlclose(handle);
    return rc;
  }
  return KAGE_PLUGIN_OK;
#endif
}

void kage_plugin_tick_all(kage_plugin_manager *mgr, float dt) {
  KAGE_REQUIRE(mgr != NULL);
  for (uint32_t i = 0u; i < mgr->count && i < KAGE_PLUGIN_MAX; ++i) {
    kage_plugin_slot *slot = &mgr->slots[i];
    if (slot->loaded && slot->desc != NULL && slot->desc->tick != NULL) {
      slot->desc->tick(dt);
    }
  }
}

void kage_plugin_manager_shutdown(kage_plugin_manager *mgr) {
  KAGE_REQUIRE(mgr != NULL);
  /* Выгрузка в обратном порядке. */
  for (uint32_t n = mgr->count; n > 0u; --n) {
    const uint32_t i = n - 1u;
    kage_plugin_slot *slot = &mgr->slots[i];
    if (!slot->loaded) {
      continue;
    }
    if (slot->desc != NULL && slot->desc->shutdown != NULL) {
      slot->desc->shutdown();
    }
    if (slot->handle != NULL) {
#if defined(_WIN32)
      FreeLibrary((HMODULE)slot->handle);
#else
      dlclose(slot->handle);
#endif
    }
    slot->handle = NULL;
    slot->desc = NULL;
    slot->loaded = 0;
  }
  mgr->count = 0u;
  mgr->api = NULL;
}
