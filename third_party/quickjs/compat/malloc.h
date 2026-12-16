#pragma once
#include <stddef.h>
void *_alloca(size_t n);
#pragma intrinsic(_alloca)
size_t _msize(void *p);
