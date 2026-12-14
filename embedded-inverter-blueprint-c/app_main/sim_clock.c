/**
 * @file sim_clock.c
 * @brief 実時間モード用の時計（sim_clock.h を参照）
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
/** @brief POSIX の clock_gettime / clock_nanosleep を使うための機能テストマクロ（C11 の厳密モードでは既定で無効） */
#define _POSIX_C_SOURCE 200809L
#endif

#include "sim_clock.h"

#ifdef _WIN32
#include <windows.h>

#include <timeapi.h>

void sim_clock_begin(void)
{
    (void)timeBeginPeriod(1U);
}

void sim_clock_end(void)
{
    (void)timeEndPeriod(1U);
}

double sim_clock_now_s(void)
{
    LARGE_INTEGER freq;
    LARGE_INTEGER now;

    (void)QueryPerformanceFrequency(&freq);
    (void)QueryPerformanceCounter(&now);
    return (double)now.QuadPart / (double)freq.QuadPart;
}

void sim_clock_sleep_until(double t_s)
{
    double remain = t_s - sim_clock_now_s();

    /* Sleep は 1 ms 単位で遅れがちなので、残り 2 ms からは譲りながら待つ */
    while (remain > 0.0) {
        if (remain > 0.002) {
            Sleep((DWORD)((remain - 0.001) * 1000.0));
        } else {
            Sleep(0U);
        }
        remain = t_s - sim_clock_now_s();
    }
}

#else
#include <errno.h>
#include <time.h>

void sim_clock_begin(void)
{
}

void sim_clock_end(void)
{
}

double sim_clock_now_s(void)
{
    struct timespec ts;

    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

void sim_clock_sleep_until(double t_s)
{
    struct timespec ts;
    double whole;

    if (t_s <= 0.0) {
        return;
    }
    whole = (double)(time_t)t_s;
    ts.tv_sec = (time_t)whole;
    ts.tv_nsec = (long)((t_s - whole) * 1e9);
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
        /* シグナルで起こされたら、同じ時刻まで待ち直す */
    }
}
#endif
