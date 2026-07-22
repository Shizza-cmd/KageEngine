/**
 * @file assert.h
 * @brief Макросы проверки инвариантов (JPL №5).
 *
 * В Debug падают на нарушении инварианта. В Release (NDEBUG) полностью
 * отключаются и не оставляют накладных расходов.
 */
#ifndef KAGE_ASSERT_H
#define KAGE_ASSERT_H

#include <stdio.h>
#include <stdlib.h>

#ifdef NDEBUG
#define KAGE_ASSERT(cond) ((void)0)
#define KAGE_REQUIRE(cond) ((void)0)
#else
/**
 * Проверяет инвариант. При ложном условии печатает место и abort().
 *
 * @param cond Условие, которое должно быть истинным.
 */
#define KAGE_ASSERT(cond)                                                      \
  do {                                                                         \
    if (!(cond)) {                                                             \
      fprintf(stderr, "KAGE_ASSERT failed: %s (%s:%d)\n", #cond, __FILE__,     \
              __LINE__);                                                       \
      abort();                                                                 \
    }                                                                          \
  } while (0)

/**
 * То же, что KAGE_ASSERT; имя подчёркивает обязательное предусловие API.
 *
 * @param cond Условие, которое должно быть истинным.
 */
#define KAGE_REQUIRE(cond) KAGE_ASSERT(cond)
#endif

#endif /* KAGE_ASSERT_H */
