/* Libreria C minima per QuickJS dentro Tiglio OS. SPDX-License-Identifier: MIT */
#pragma once
#include <vcruntime.h>
#ifndef offsetof
#define offsetof(type, member) ((size_t)&(((type *)0)->member))
#endif
typedef long long max_align_t;
