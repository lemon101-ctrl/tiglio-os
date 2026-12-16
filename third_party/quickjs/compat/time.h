#pragma once
typedef long long time_t;
struct timespec { time_t tv_sec; long tv_nsec; };
struct tm { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; long tm_gmtoff; };
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
int clock_gettime(int clk, struct timespec *ts);
time_t time(time_t *t);
struct timeval { long long tv_sec; long tv_usec; };
int gettimeofday(struct timeval *tv, void *tz);
