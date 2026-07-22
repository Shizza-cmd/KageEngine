/**
 * @file test_rhi_include.c
 * @brief Smoke: заголовок RHI компилируется.
 */

#include "kage/rhi/rhi.h"

#include <stdio.h>

int main(void) {
  kage_rhi_vtable vt;
  kage_rhi_clear clear;
  vt.device_create = NULL;
  vt.device_destroy = NULL;
  vt.swapchain_create = NULL;
  vt.swapchain_destroy = NULL;
  vt.swapchain_present = NULL;
  vt.cmd_begin = NULL;
  vt.cmd_clear = NULL;
  vt.cmd_bind_texture = NULL;
  vt.cmd_set_translation = NULL;
  vt.cmd_end_submit = NULL;
  vt.buffer_create = NULL;
  vt.buffer_destroy = NULL;
  vt.texture_create = NULL;
  vt.texture_destroy = NULL;
  vt.pipeline_create = NULL;
  vt.pipeline_destroy = NULL;
  clear.r = clear.g = clear.b = 0.0f;
  clear.a = 1.0f;
  (void)vt;
  (void)clear;
  printf("test_rhi_include: ok\n");
  return 0;
}
