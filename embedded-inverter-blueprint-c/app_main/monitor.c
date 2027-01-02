/**
 * @file monitor.c
 * @brief Monitor オブジェクトの実装（monitor.h を参照）
 * @trace SPEC-PARAM-006 SPEC-PARAM-007
 */
#include "monitor.h"

#include <stdbool.h>
#include <string.h>

void monitor_init(Monitor *m, const MonitorSignal *signals, size_t signal_count, const void *source,
                  size_t limit)
{
    m->signals = signals;
    m->signal_count = signal_count;
    m->source = source;
    m->limit = (limit < (size_t)MONITOR_MAX) ? limit : (size_t)MONITOR_MAX;
    monitor_clear(m);
}

/**
 * @brief 名前に合う信号を探す
 * @param m    Monitor オブジェクト
 * @param name 名前の先頭（終端はなくてよい）
 * @param len  名前の長さ
 * @return 一覧の中の番号（なければ Monitor::signal_count）
 */
static size_t find_signal(const Monitor *m, const char *name, size_t len)
{
    size_t i = 0U;

    while ((i < m->signal_count) &&
           ((strlen(m->signals[i].name) != len) || (strncmp(m->signals[i].name, name, len) != 0))) {
        ++i;
    }
    return i;
}

/**
 * @brief その信号を、もう選んでいるか
 * @param m Monitor オブジェクト
 * @param i 一覧の中の番号
 * @return true: 選んでいる
 */
static bool is_selected(const Monitor *m, size_t i)
{
    size_t k;

    for (k = 0U; k < m->count; ++k) {
        if (m->index[k] == i) {
            return true;
        }
    }
    return false;
}

MonitorResult monitor_select(Monitor *m, const char *names, const char **bad, size_t *bad_len)
{
    Monitor next = *m;
    const char *p = names;
    bool more = true;

    next.count = 0U;
    while (more) {
        const size_t len = strcspn(p, ",");
        const size_t i = find_signal(m, p, len);

        *bad = p;
        *bad_len = len;
        if (i == m->signal_count) {
            return MONITOR_UNKNOWN;
        }
        if (is_selected(&next, i)) {
            return MONITOR_DUPLICATE;
        }
        if (next.count == next.limit) {
            return MONITOR_TOO_MANY;
        }
        next.index[next.count] = i;
        ++next.count;
        more = (p[len] == ',');
        p += len + 1U;
    }
    *m = next;
    return MONITOR_OK;
}

void monitor_clear(Monitor *m)
{
    m->count = 0U;
}

double monitor_read(const Monitor *m, size_t k)
{
    return m->signals[m->index[k]].read(m->source);
}

const char *monitor_kind_name(MonitorKind kind)
{
    static const char *const names[] = {"digital", "analog", "variable"};

    return names[kind];
}
