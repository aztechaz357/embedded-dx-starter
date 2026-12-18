/**
 * @file app_calls_hal.c
 * @brief Application 層と同じ依存で、入出力の中の HAL を呼ぶ違反コード（ビルドが失敗することを ctest が確かめる。AT-02）
 */
#include "app_state.h"

/**
 * @brief 入出力の中の HAL を直接呼ぶ（HAL の型の中身が見えないので、コンパイルできない）
 * @param app アプリ
 */
void call_hal(const AppContext *app);
void call_hal(const AppContext *app)
{
    app->io.hal->gate_shutdown(app->io.hal->ctx);
}
