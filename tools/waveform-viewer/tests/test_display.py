"""表示の判断（display）のコンポーネントテスト（UT-DSP-01〜10）. 画面を使わずに振る舞いを確かめる."""

from __future__ import annotations

import time

import pytest

from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.display import (
    REDRAW_PERIOD_S,
    DisplayController,
    Mode,
    Segment,
    TriggerDetector,
    state_segments,
    to_series,
)
from waveform_viewer.samples import Sample


def scenario(n: int) -> list[Sample]:
    """標準シナリオに似たサンプル列（0.1 s で RUN、1.52 s で FAULT）を n 件作る."""
    out = []
    for k in range(n):
        t = round(k * 0.01, 2)
        state = "STOP" if t < 0.1 else ("RUN" if t < 1.52 else "FAULT")
        out.append(Sample(t, state, 50.0 if state == "RUN" else 0.0, 200.0, 10.0))
    return out


def running(n: int) -> list[Sample]:
    """ずっと RUN のサンプル列（0.00 s から 10 ms ごと）を n 件作る（トリガがかからない）."""
    return [Sample(round(k * 0.01, 2), "RUN", 50.0, 200.0, 10.0) for k in range(n)]


def fill(buf: SampleBuffer, samples: list[Sample]) -> None:
    """サンプルをバッファに入れる（取得スレッドの代わり）."""
    for s in samples:
        buf.append(s)


# UT-DSP-01 4 信号を同じ時間軸の配列にし、状態を区間に分ける
#
# - **目的**: 3 つのグラフを共通の時間軸で描き、状態を背景の帯にできることを確認する。
# - **技法**: 同値分割（状態が 3 回変わる列）
# - **手順**:
#   1. STOP 2 件・RUN 2 件・FAULT 1 件（0.00〜0.04 s）を配列と区間にする
# - **期待値**:
#   - 4 つの配列はどれも 5 件
#   - 区間は STOP [0.00, 0.02)、RUN [0.02, 0.04)、FAULT [0.04, 0.05)
#   - 空の列なら区間なし
# - **Verifies**: SPEC-TOOL-001
def test_series_and_state_segments():
    states = ["STOP", "STOP", "RUN", "RUN", "FAULT"]
    samples = [Sample(k * 0.01, st, k, 2 * k, 3 * k) for k, st in enumerate(states)]
    series = to_series(samples)
    assert len(series) == 5
    assert list(series.voltage_v) == [0, 2, 4, 6, 8]
    segs = state_segments(samples)
    assert [s.state for s in segs] == ["STOP", "RUN", "FAULT"]
    assert segs[0] == Segment(0.0, 0.02, "STOP")
    assert segs[1].start_s == pytest.approx(0.02)
    assert segs[2].end_s == pytest.approx(0.05)
    assert state_segments([]) == []


# UT-DSP-02 流れる表示は、最新の時刻から表示幅分をさかのぼる
#
# - **目的**: 時間軸が最新の時刻に合わせて流れ、表示幅の分だけを描くことを確認する。
# - **技法**: 同値分割（表示幅 1 s、データ 3 s 分）
# - **前提**: ずっと RUN のサンプル（トリガがかからない）
# - **手順**:
#   1. 0.00〜2.99 s のサンプルを入れ、表示幅 1 s で update する
#   2. さらに 1 s 分を入れて update する
# - **期待値**:
#   - 手順 1: 時間軸 (1.99, 2.99)、描くのは 1.99〜2.99 s の 101 件、モードは LIVE
#   - 手順 2: 時間軸 (2.99, 3.99)
# - **Verifies**: SPEC-TOOL-003
def test_live_frame_follows_latest():
    buf = SampleBuffer()
    fill(buf, running(300))
    ctl = DisplayController(buf, window_s=1.0)
    frame = ctl.update()
    assert frame.mode is Mode.LIVE
    assert frame.x_range == pytest.approx((1.99, 2.99))
    assert len(frame.series) == 101
    assert frame.series.time_s[0] == pytest.approx(1.99)
    fill(buf, running(400)[300:])
    assert ctl.update().x_range == pytest.approx((2.99, 3.99))


# UT-DSP-03 表示幅は 1〜60 s に丸める
#
# - **目的**: 表示幅を tool_display_window_s の範囲で変えられることを確認する。
# - **技法**: 境界値（0.5・1・60・100 s）
# - **手順**:
#   1. 表示幅に 0.5、1、60、100 を設定する
# - **期待値**:
#   - それぞれ 1、1、60、60
#   - 既定値は 5 s
# - **Verifies**: SPEC-TOOL-003
def test_window_is_clamped():
    ctl = DisplayController(SampleBuffer())
    assert ctl.window_s == 5.0
    for value, expected in [(0.5, 1.0), (1.0, 1.0), (60.0, 60.0), (100.0, 60.0)]:
        ctl.window_s = value
        assert ctl.window_s == expected


# UT-DSP-04 一時停止中は受信を続けたまま表示を止め、再開で最新に戻る
#
# - **目的**: 一時停止で波形を止めて拡大・移動でき、再開すると最新の表示に戻ることを確認する。
# - **技法**: 状態遷移（LIVE → PAUSED → LIVE）
# - **手順**:
#   1. 0〜0.99 s を入れて一時停止する
#   2. 1.00〜1.99 s を入れて 2 回 update する
#   3. 再開して update する
# - **期待値**:
#   - 手順 2: モードは PAUSED、描く最後の時刻は 0.99 s のまま
#   - 手順 2: 1 回目は時間軸 (−4.01, 0.99) を返し、2 回目は None（利用者の拡大・移動を保つ）
#   - 手順 2: バッファには 200 件ある（受信は続いている）
#   - 手順 3: モードは LIVE、最後の時刻は 1.99 s
# - **Verifies**: SPEC-TOOL-004
def test_pause_freezes_view_and_resume_returns_to_latest():
    buf = SampleBuffer()
    fill(buf, scenario(100))
    ctl = DisplayController(buf)
    ctl.pause()
    fill(buf, scenario(200)[100:])
    first, second = ctl.update(), ctl.update()
    assert first.mode is second.mode is Mode.PAUSED
    assert first.series.time_s[-1] == pytest.approx(0.99)
    assert first.x_range == pytest.approx((-4.01, 0.99))
    assert second.x_range is None
    assert len(buf) == 200
    ctl.resume()
    frame = ctl.update()
    assert frame.mode is Mode.LIVE
    assert frame.series.time_s[-1] == pytest.approx(1.99)


# UT-DSP-05 FAULT への遷移でトリガをかけ、前後 1 s を止めて表示する
#
# - **目的**: 過電流トリップの瞬間の前後の波形を、見逃さずに止めて表示できることを確認する。
# - **技法**: 状態遷移（LIVE → トリガ待ち → TRIGGERED）
# - **手順**:
#   1. 0〜2.00 s を入れて update する（1.52 s で FAULT）
#   2. 2.01〜2.60 s を入れて update する
# - **期待値**:
#   - 手順 1: モードは LIVE、トリガ待ち（後ろ 1 s がまだ届いていない）
#   - 手順 2: モードは TRIGGERED、トリガ時刻 1.52 s、時間軸 (0.52, 2.52)
#   - 手順 2: 描くのは 0.52〜2.52 s の 201 件
# - **Verifies**: SPEC-TOOL-005
def test_trigger_freezes_around_fault():
    buf = SampleBuffer()
    samples = scenario(261)
    fill(buf, samples[:201])
    ctl = DisplayController(buf)
    assert ctl.update().mode is Mode.LIVE
    assert ctl.trigger_pending
    fill(buf, samples[201:])
    frame = ctl.update()
    assert frame.mode is Mode.TRIGGERED
    assert frame.trigger_s == pytest.approx(1.52)
    assert frame.x_range == pytest.approx((0.52, 2.52))
    assert len(frame.series) == 201
    assert frame.series.time_s[0] == pytest.approx(0.52)
    assert frame.series.time_s[-1] == pytest.approx(2.52)


# UT-DSP-06 トリガを無効にすると、FAULT になっても流れ続ける
#
# - **目的**: トリガの有効・無効を画面で切り替えられることを確認する。
# - **技法**: 同値分割（トリガ無効）
# - **手順**:
#   1. トリガを無効にして 0〜2.60 s を入れ、update する
# - **期待値**:
#   - モードは LIVE、トリガ待ちもない
# - **Verifies**: SPEC-TOOL-005
def test_trigger_can_be_disabled():
    buf = SampleBuffer()
    ctl = DisplayController(buf)
    ctl.trigger_enabled = False
    fill(buf, scenario(261))
    frame = ctl.update()
    assert frame.mode is Mode.LIVE
    assert not ctl.trigger_pending


# UT-DSP-07 取得元が終わったら、後ろの時間が足りなくても届いた分で止める
#
# - **目的**: 標準シナリオ（2.5 s で終了）でも、FAULT の前後を止めて表示できることを確認する。
# - **技法**: 境界値（後ろの時間が 0.98 s しかない）
# - **手順**:
#   1. 0〜2.50 s を入れて update する（トリガ待ちになる）
#   2. finish を呼んで update する
# - **期待値**:
#   - 手順 2: モードは TRIGGERED、描く最後の時刻は 2.50 s
# - **Verifies**: SPEC-TOOL-005
def test_finish_freezes_pending_trigger():
    buf = SampleBuffer()
    fill(buf, scenario(251))
    ctl = DisplayController(buf)
    ctl.update()
    assert ctl.trigger_pending
    ctl.finish()
    frame = ctl.update()
    assert frame.mode is Mode.TRIGGERED
    assert frame.series.time_s[-1] == pytest.approx(2.50)


# UT-DSP-08 トリガで止めた後に再開すると、次の FAULT への遷移を待つ
#
# - **目的**: 再開後も FAULT が続いているだけではトリガがかからず、次の遷移でかかることを確認する。
# - **技法**: 状態遷移（TRIGGERED → LIVE → TRIGGERED）
# - **手順**:
#   1. 標準シナリオでトリガをかけて止め、再開する
#   2. FAULT のままのサンプルを 1 s 分入れて update する
#   3. STOP を 1 件、続けて FAULT を 1.1 s 分入れて update する
# - **期待値**:
#   - 手順 2: モードは LIVE
#   - 手順 3: モードは TRIGGERED、トリガ時刻は 3.62 s
# - **Verifies**: SPEC-TOOL-005
def test_resume_after_trigger_waits_for_next_transition():
    buf = SampleBuffer()
    fill(buf, scenario(261))
    ctl = DisplayController(buf)
    ctl.update()
    ctl.resume()
    fill(buf, [Sample(round(2.61 + k * 0.01, 2), "FAULT", 0, 0, 0) for k in range(100)])
    assert ctl.update().mode is Mode.LIVE
    fill(buf, [Sample(3.61, "STOP", 0, 0, 0)])
    fill(buf, [Sample(round(3.62 + k * 0.01, 2), "FAULT", 0, 0, 0) for k in range(110)])
    frame = ctl.update()
    assert frame.mode is Mode.TRIGGERED
    assert frame.trigger_s == pytest.approx(3.62)


# UT-DSP-09 トリガの検出は呼び出しをまたいで前の状態を覚える
#
# - **目的**: 再描画の区切りで FAULT への遷移を取りこぼさず、最初のサンプルが FAULT でもかからないことを確認する。
# - **技法**: 境界値（呼び出しの区切りでの遷移・最初のサンプル）
# - **手順**:
#   1. [FAULT] を渡す
#   2. [STOP] を渡す
#   3. [FAULT, FAULT] を渡す
# - **期待値**:
#   - 手順 1: None（前の状態が分からない）
#   - 手順 2: None
#   - 手順 3: 1 件目の時刻
# - **Verifies**: SPEC-TOOL-005
def test_trigger_detector_keeps_previous_state():
    det = TriggerDetector()
    assert det.feed([Sample(0.0, "FAULT", 0, 0, 0)]) is None
    assert det.feed([Sample(0.01, "STOP", 0, 0, 0)]) is None
    assert det.feed([Sample(0.02, "FAULT", 0, 0, 0), Sample(0.03, "FAULT", 0, 0, 0)]) == 0.02


# UT-DSP-10 表示幅 60 s（6,000 件）でも 1 回の更新は再描画周期より十分短い
#
# - **目的**: 100 Hz で受信しながら 20 fps 以上で再描画できる（表示の判断が追いつく）ことを確認する。
# - **技法**: 性能（表示幅の最大値）
# - **手順**:
#   1. 70 s 分のサンプルを入れ、表示幅 60 s で update を 20 回呼んで平均時間を測る
# - **期待値**:
#   - 再描画周期 REDRAW_PERIOD_S は 0.05 s 以下
#   - 1 回の update は平均で再描画周期の半分（0.025 s）未満
# - **Verifies**: SPEC-TOOL-002
def test_update_is_fast_enough_for_60s_window():
    assert REDRAW_PERIOD_S <= 0.05
    buf = SampleBuffer()
    fill(buf, [Sample(round(k * 0.01, 2), "RUN", 50, 200, 10) for k in range(7000)])
    ctl = DisplayController(buf, window_s=60.0)
    t0 = time.perf_counter()
    for _ in range(20):
        frame = ctl.update()
    avg = (time.perf_counter() - t0) / 20
    assert len(frame.series) == 6001
    assert avg < REDRAW_PERIOD_S / 2


# UT-DSP-11 全体を止めて表示し、読み込み前の状態に戻せる
#
# - **目的**: 読み込んだ記録や長い受信を全体で見直し、そのまま保存できること、記録の読み込み前に表示を初期化できることを確認する。
# - **技法**: 状態遷移（流れる表示 → 全体 → 再開、初期化）
# - **手順**:
#   1. RUN だけの 1,001 件（0〜10 s）を入れ、表示幅 5 s で update する
#   2. show_all() して update を 2 回呼ぶ
#   3. resume() して update する
#   4. 標準シナリオでトリガを待たせた状態から、バッファを空にして reset() する
# - **期待値**:
#   - 手順 1: 描いたサンプルは 501 件
#   - 手順 2: 1 回目は 1,001 件全部、時間軸は 0〜10.01 s、モードは一時停止。2 回目は時間軸を返さない（拡大・移動を保つ）
#   - 手順 3: 流れる表示（501 件）に戻る
#   - 手順 4: 流れる表示で、トリガ待ちもない。空のバッファの全体表示は 0 件
# - **Verifies**: SPEC-TOOL-011
def test_show_all_and_reset():
    buf = SampleBuffer()
    fill(buf, running(1001))
    ctl = DisplayController(buf, window_s=5.0)
    assert len(ctl.update().samples) == 501
    ctl.show_all()
    first = ctl.update()
    assert len(first.samples) == 1001
    assert first.x_range == pytest.approx((0.0, 10.01))
    assert first.mode is Mode.PAUSED
    assert ctl.update().x_range is None
    ctl.resume()
    assert len(ctl.update().samples) == 501

    buf2 = SampleBuffer()
    fill(buf2, scenario(160))  # 1.52 s で FAULT、後ろ 1 s はまだ届いていない
    ctl2 = DisplayController(buf2)
    ctl2.update()
    assert ctl2.trigger_pending
    buf2.clear()
    ctl2.reset()
    assert ctl2.mode is Mode.LIVE
    assert not ctl2.trigger_pending
    ctl2.show_all()
    assert len(ctl2.update().samples) == 0
