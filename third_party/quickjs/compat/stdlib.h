#pragma once
#include <stddef.h>
#include <limits.h>
void *malloc(size_t n);
void *calloc(size_t n, size_t size);
void *realloc(void *p, size_t n);
void free(void *p);
size_t _msize(void *p);
__declspec(noreturn) void abort(void);
__declspec(noreturn) void exit(int code);
int abs(int x);
long labs(long x);
long long llabs(long long x);
double strtod(const char *s, char **end);
long strtol(const char *s, char **end, int base);
unsigned long strtoul(const char *s, char **end, int base);
long long strtoll(const char *s, char **end, int base);
unsigned long long strtoull(const char *s, char **end, int base);
int atoi(const char *s);
void qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *));
char *getenv(const char *name);
#define EXIT_FAILURE 1
#define EXIT_SUCCESS 0
