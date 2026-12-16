#pragma once
#ifdef NDEBUG
#define assert(x) ((void)0)
#else
void tiglio_assert_fail(const char *expr, const char *file, int line);
#define assert(x) ((x) ? (void)0 : tiglio_assert_fail(#x, __FILE__, __LINE__))
#endif
#define static_assert _Static_assert
