/**
 * @file test_rhi_include.c
 * @brief Smoke: заголовок RHI компилируется.
 */

#include "kage/rhi/rhi.h"

#include <stdio.h>

int main(void) {
  kage_rhi_vtable vt;
  vt.device_create = NULL;
  vt.device_destroy = NULL;
  vt.swapchain_create = NULL;
  vt.swapchain_destroy = NULL;
  vt.cmd_begin = NULL;
  vt.cmd_end_submit = NULL;
  vt.buffer_create = NULL;
  vt.buffer_destroy = NULL;
  vt.texture_create = NULL;
  vt.texture_destroy = NULL;
  vt.pipeline_create = NULL;
  vt.pipeline_destroy = NULL;
  (void)vt;
  printf("test_rhi_include: ok\n");
  return 0;
}
