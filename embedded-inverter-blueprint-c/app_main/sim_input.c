/**
 * @file sim_input.c
 * @brief 標準入力から指令の行を受け取るスレッド（sim_input.h を参照）
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /**< read / pthread を使うため */
#endif

#include "sim_input.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <pthread.h>
#include <unistd.h>
#endif

/** @brief 行の待ち行列（スレッドの間で共有する） */
typedef struct {
    char lines[SIM_INPUT_QUEUE][SIM_INPUT_LINE]; /**< 行（終端付き） */
    size_t head;                                 /**< 次に取り出す位置 */
    size_t count;                                /**< 入っている行の数 */
} LineQueue;

static LineQueue g_queue; /**< 待ち行列 */

#ifdef _WIN32
static CRITICAL_SECTION g_lock; /**< 待ち行列のロック */

/** @brief 待ち行列をロックする */
static void lock(void)
{
    EnterCriticalSection(&g_lock);
}

/** @brief 待ち行列のロックを外す */
static void unlock(void)
{
    LeaveCriticalSection(&g_lock);
}

/**
 * @brief 標準入力から読む
 * @param buf  読み込み先
 * @param size buf の大きさ [byte]
 * @return 読んだバイト数（0: EOF、負: エラー）
 */
static long read_stdin(char *buf, size_t size)
{
    DWORD got = 0;

    if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), buf, (DWORD)size, &got, NULL)) {
        return (GetLastError() == ERROR_BROKEN_PIPE) ? 0 : -1;
    }
    return (long)got;
}
#else
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER; /**< 待ち行列のロック */

/** @brief 待ち行列をロックする */
static void lock(void)
{
    (void)pthread_mutex_lock(&g_lock);
}

/** @brief 待ち行列のロックを外す */
static void unlock(void)
{
    (void)pthread_mutex_unlock(&g_lock);
}

/**
 * @brief 標準入力から読む（シグナルで中断されたら読み直す）
 * @param buf  読み込み先
 * @param size buf の大きさ [byte]
 * @return 読んだバイト数（0: EOF、負: エラー）
 */
static long read_stdin(char *buf, size_t size)
{
    for (;;) {
        ssize_t n = read(STDIN_FILENO, buf, size);
        if (n >= 0 || errno != EINTR) {
            return (long)n;
        }
    }
}
#endif

/**
 * @brief 1 行を待ち行列に入れる（一杯なら捨てて標準エラーに出す）
 * @param line 行（終端付き、SIM_INPUT_LINE 未満）
 */
static void push_line(const char *line)
{
    bool full;

    lock();
    full = (g_queue.count == SIM_INPUT_QUEUE);
    if (!full) {
        size_t tail = (g_queue.head + g_queue.count) % SIM_INPUT_QUEUE;
        (void)strcpy(g_queue.lines[tail], line);
        ++g_queue.count;
    }
    unlock();
    if (full) {
        (void)fputs("sim_inv: 指令が多すぎるため捨てました\n", stderr);
    }
}

/**
 * @brief 標準入力を EOF まで読み、行に分けて待ち行列に入れる（スレッドの本体）
 */
static void reader_loop(void)
{
    char chunk[256];
    char line[SIM_INPUT_LINE];
    size_t len = 0U;
    bool too_long = false;
    long n;

    while ((n = read_stdin(chunk, sizeof chunk)) > 0) {
        long i;
        for (i = 0; i < n; ++i) {
            const char c = chunk[i];
            if (c == '\n') {
                if (too_long) {
                    (void)fputs("sim_inv: 長すぎる指令を捨てました\n", stderr);
                } else {
                    line[len] = '\0';
                    push_line(line);
                }
                len = 0U;
                too_long = false;
            } else if (len + 1U < sizeof line) {
                line[len++] = c;
            } else {
                too_long = true;
            }
        }
    }
    if (len > 0U && !too_long) { /* 改行なしで終わった最後の行 */
        line[len] = '\0';
        push_line(line);
    }
}

#ifdef _WIN32
/**
 * @brief Win32 スレッドの入口
 * @param arg 使わない
 * @return 0
 */
static DWORD WINAPI reader_thread(LPVOID arg)
{
    (void)arg;
    reader_loop();
    return 0;
}

bool sim_input_begin(void)
{
    HANDLE th;

    InitializeCriticalSection(&g_lock);
    th = CreateThread(NULL, 0, reader_thread, NULL, 0, NULL);
    if (th == NULL) {
        return false;
    }
    (void)CloseHandle(th); /* 終了を待たない（プロセスの終了で止まる） */
    return true;
}
#else
/**
 * @brief POSIX スレッドの入口
 * @param arg 使わない
 * @return NULL
 */
static void *reader_thread(void *arg)
{
    (void)arg;
    reader_loop();
    return NULL;
}

bool sim_input_begin(void)
{
    pthread_t th;

    if (pthread_create(&th, NULL, reader_thread, NULL) != 0) {
        return false;
    }
    (void)pthread_detach(th); /* 終了を待たない（プロセスの終了で止まる） */
    return true;
}
#endif

bool sim_input_poll(char *line, size_t size)
{
    bool got = false;

    lock();
    if (g_queue.count > 0U) {
        (void)snprintf(line, size, "%s", g_queue.lines[g_queue.head]);
        g_queue.head = (g_queue.head + 1U) % SIM_INPUT_QUEUE;
        --g_queue.count;
        got = true;
    }
    unlock();
    return got;
}
