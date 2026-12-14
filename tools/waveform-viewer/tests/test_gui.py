"""波形表示の画面（gui）のテスト（UT-GUI-01〜06）. 画面を出さない Qt（offscreen）で動かす."""

from __future__ import annotations

import os
import time

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
pg = pytest.importorskip("pyqtgraph")

from test_acquisition import ListSource, row  # noqa: E402
from test_display import fill, running, scenario  # noqa: E402

from waveform_viewer.acquisition import Acquisition  # noqa: E402
from waveform_viewer.buffer import SampleBuffer  # noqa: E402
from waveform_viewer.display import REDRAW_PERIOD_S, DisplayController, Mode  # noqa: E402
from waveform_viewer.gui import WaveformWindow  # noqa: E402
from waveform_viewer.samples import Sample  # noqa: E402


@pytest.fixture(scope="module")
def app():
    """テスト全体で 1 つの Qt アプリケーション."""
    return pg.mkQApp("waveform-viewer-test")


def make_window(samples: list[Sample], **kw) -> WaveformWindow:
    """サンプルを入れたバッファで画面を作る（取得スレッドなし）."""
    buf = SampleBuffer()
    fill(buf, samples)
    return WaveformWindow(DisplayController(buf, **kw))


# UT-GUI-01 3 段のグラフに共通の時間軸で描き、状態を帯で示す
#
# - **目的**: 周波数・電圧・電流を縦に並べ、時間軸をそろえ、状態を背景の帯で色分けすることを確認する。
# - **技法**: 画面のスモークテスト（offscreen）
# - **手順**:
#   1. 標準シナリオの 0〜2.00 s を入れて refresh する（表示幅 5 s）
# - **期待値**:
#   - グラフは 3 つで、2・3 段目の時間軸は 1 段目に連動している
#   - 3 本の線はどれも 201 点
#   - 各グラフに帯が 3 つ（STOP・RUN・FAULT）
#   - 再描画の間隔は 50 ms
# - **Verifies**: SPEC-TOOL-001 SPEC-TOOL-002
def test_three_plots_share_time_axis_with_state_bands(app):
    win = make_window(scenario(201))
    win.refresh()
    assert len(win.plots) == 3
    assert all(p.getViewBox().linkedView(0) is win.plots[0].getViewBox() for p in win.plots[1:])
    assert all(len(c.xData) == 201 for c in win.curves.values())
    assert [b.visible_count for b in win.bands] == [3, 3, 3]
    assert win.timer.interval() == int(REDRAW_PERIOD_S * 1000)


# UT-GUI-02 表示幅の入力で時間軸の幅が変わる
#
# - **目的**: 画面の入力から表示幅を変えられることを確認する。
# - **技法**: 操作のテスト
# - **手順**:
#   1. ずっと RUN の 0〜2.99 s を入れ、表示幅の入力を 2 s にして refresh する
# - **期待値**:
#   - controller.window_s = 2
#   - 時間軸の範囲がおよそ (0.99, 2.99)
# - **Verifies**: SPEC-TOOL-003
def test_window_spinbox_changes_time_span(app):
    win = make_window(running(300))
    win.window_spin.setValue(2.0)
    win.refresh()
    assert win.controller.window_s == 2.0
    lo, hi = win.plots[0].getViewBox().viewRange()[0]
    assert lo == pytest.approx(0.99, abs=0.05)
    assert hi == pytest.approx(2.99, abs=0.05)


# UT-GUI-03 一時停止ボタンで止め、マウスで拡大・移動できるようにする
#
# - **目的**: 一時停止中は表示を止めて拡大・移動ができ、再開で流れる表示に戻ることを確認する。
# - **技法**: 操作のテスト（状態遷移）
# - **手順**:
#   1. refresh した後、一時停止ボタンを押す
#   2. もう一度押す
# - **期待値**:
#   - 手順 1: モードは PAUSED、ボタンは「再開」、マウス操作が有効
#   - 手順 2: モードは LIVE、ボタンは「一時停止」、マウス操作が無効
# - **Verifies**: SPEC-TOOL-004
def test_pause_button_toggles_mode_and_mouse(app):
    win = make_window(scenario(100))
    win.refresh()
    win.pause_button.click()
    assert win.controller.mode is Mode.PAUSED
    assert win.pause_button.text() == "再開"
    assert win.plots[0].getViewBox().state["mouseEnabled"] == [True, True]
    win.pause_button.click()
    assert win.controller.mode is Mode.LIVE
    assert win.pause_button.text() == "一時停止"
    assert win.plots[0].getViewBox().state["mouseEnabled"] == [False, False]


# UT-GUI-04 トリガで止めると、トリガ時刻に縦線を引く
#
# - **目的**: FAULT への遷移で止めた波形で、トリガの時刻が分かることを確認する。
# - **技法**: 画面のスモークテスト
# - **手順**:
#   1. 標準シナリオの 0〜2.60 s を入れて refresh する
#   2. トリガのチェックを外す
# - **期待値**:
#   - 手順 1: モードは TRIGGERED、3 段すべてに縦線が表示され、位置は 1.52 s
#   - 手順 2: controller のトリガが無効になる
# - **Verifies**: SPEC-TOOL-005
def test_trigger_line_marks_fault(app):
    win = make_window(scenario(261))
    frame = win.refresh()
    assert frame.mode is Mode.TRIGGERED
    assert all(line.isVisible() for line in win.trigger_lines)
    assert all(line.value() == pytest.approx(1.52) for line in win.trigger_lines)
    win.trigger_check.setChecked(False)
    assert not win.controller.trigger_enabled


# UT-GUI-05 表示幅 60 s（6,000 点 × 3 本）でも再描画は 50 ms 未満
#
# - **目的**: 100 Hz の受信で、最大の表示幅でも 20 fps 以上の再描画が追いつくことを確認する。
# - **技法**: 性能（表示幅の最大値、offscreen で実際に描く）
# - **手順**:
#   1. 70 s 分を入れ、表示幅 60 s で refresh と描画（processEvents）を 10 回行い、平均時間を測る
# - **期待値**:
#   - 平均 50 ms 未満
# - **Verifies**: SPEC-TOOL-002
def test_refresh_is_fast_enough_for_60s_window(app):
    samples = [Sample(round(k * 0.01, 2), "RUN", 50, 200, 10) for k in range(7000)]
    win = make_window(samples, window_s=60.0)
    win.show()
    win.refresh()
    app.processEvents()
    t0 = time.perf_counter()
    for _ in range(10):
        win.refresh()
        app.processEvents()
    avg = (time.perf_counter() - t0) / 10
    win.close()
    assert avg < REDRAW_PERIOD_S


# UT-GUI-06 受信の件数と取得元の終了を表示し、閉じると取得を止める
#
# - **目的**: 画面の下に受信・破棄の件数を出し、ウィンドウを閉じたら取得（シミュレータ）を止めることを確認する。
# - **技法**: 結合（取得スレッドと画面）
# - **手順**:
#   1. 正しい行 3 つと壊れた行 1 つを返す取得元で取得し、終わるまで待って refresh する
#   2. ウィンドウを閉じる
# - **期待値**:
#   - 手順 1: 状態表示に「受信 4」「破棄 1」「取得元が終了しました」が出る
#   - 手順 2: 取得元に停止が伝わっている
# - **Verifies**: SPEC-TOOL-001
def test_status_shows_counts_and_close_stops_acquisition(app):
    src = ListSource([row(0), row(1), "x", row(2)])
    acq = Acquisition(src, SampleBuffer())
    win = WaveformWindow(DisplayController(acq.buffer), acq)
    acq.start()
    acq.join(2.0)
    win.refresh()
    text = win.status.text()
    assert "受信 4" in text
    assert "破棄 1" in text
    assert "取得元が終了しました" in text
    win.close()
    assert src.stopping
