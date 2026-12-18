/**
 * @file app_uses_hal.c
 * @brief Application 層と同じ依存で、HAL を直接使う違反コード（ビルドが失敗することを ctest が確かめる。AT-02）
 */
#include "app_state.h"
#include "hal_inverter.h"
