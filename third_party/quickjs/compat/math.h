#pragma once
/* Funzioni matematiche: le implementa third_party/quickjs/jsmath.c */
#define HUGE_VAL ((double)INFINITY)
#define INFINITY ((float)(1e300 * 1e300))
#define NAN (-(float)(INFINITY * 0.0F))
typedef double double_t;
typedef float float_t;
#define M_PI 3.14159265358979323846
double fabs(double x); double sqrt(double x);
double floor(double x); double ceil(double x); double trunc(double x); double round(double x);
double rint(double x); double nearbyint(double x); long lrint(double x); long long llrint(double x);
double fmod(double x, double y); double remainder(double x, double y);
double sin(double x); double cos(double x); double tan(double x);
double asin(double x); double acos(double x); double atan(double x); double atan2(double y, double x);
double sinh(double x); double cosh(double x); double tanh(double x);
double asinh(double x); double acosh(double x); double atanh(double x);
double exp(double x); double expm1(double x); double exp2(double x);
double log(double x); double log1p(double x); double log2(double x); double log10(double x);
double pow(double x, double y); double cbrt(double x); double hypot(double x, double y);
double frexp(double x, int *e); double ldexp(double x, int e); double scalbn(double x, int e);
double modf(double x, double *ip); double copysign(double x, double y);
double fmin(double x, double y); double fmax(double x, double y);
float fabsf(float x); float sqrtf(float x); float roundf(float x);
double fma(double x, double y, double z);
int tiglio_fpclassify(double x);
#define FP_NAN 0
#define FP_INFINITE 1
#define FP_ZERO 2
#define FP_SUBNORMAL 3
#define FP_NORMAL 4
#define fpclassify(x) tiglio_fpclassify((double)(x))
#define isnan(x) ((x) != (x))
#define isinf(x) (fpclassify(x) == FP_INFINITE)
#define isfinite(x) (fpclassify(x) >= FP_ZERO)
#define isnormal(x) (fpclassify(x) == FP_NORMAL)
int tiglio_signbit(double x);
#define signbit(x) tiglio_signbit((double)(x))
#pragma intrinsic(fabs, sqrt)
