"""トリガの条件（trigger）と、繰り返し・観測の停止（display）のコンポーネントテスト（UT-TRG-01〜04）."""

from __future__ import annotations

import numpy as np
import pytest
from test_display import fill, running

from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.display import DisplayController, Mode
from waveform_viewer.samples import Sample
from waveform_viewer.trigger import Slope, TriggerCondition, TriggerDetector, TriggerSource


def wave(values: list[float], start: int = 0) -> list[Sample]:
    """電流だけが変わる RUN のサンプルを作る."""
    return [
        Sample(round((start + k) * 0.01, 2), "RUN", 50.0, 200.0, v) for k, v in enumerate(values)
    ]


# UT-TRG-01 信号が値を横切った向きで、トリガをかける
#
# - **目的**: 選んだ信号・向き・値のとおりに、横切った瞬間だけを見つけることを確認する。
# - **技法**: デシジョンテーブル（向き × 変化）、境界値分析（値ちょうど）
# - **手順**:
#   1. 電流 0・5・10・5・0 A を、値 5 A・上がるときと下がるときで調べる
#   2. 始めから値を超えている列を調べる
# - **期待値**:
#   - 手順 1: 上がるときは 0.01 s、下がるときは 0.03 s（ちょうど 5 A に届いた時刻）
#   - 手順 2: 見つからない
# - **Verifies**: SPEC-TOOL-037
@pytest.mark.parametrize(("slope", "expected"), [(Slope.RISING, 0.01), (Slope.FALLING, 0.03)])
def test_level_trigger_finds_crossing(slope, expected):
    condition = TriggerCondition(TriggerSource.CURRENT, slope, 5.0)
    assert TriggerDetector(condition).feed(wave([0, 5, 10, 5, 0])) == pytest.approx(expected)
    assert TriggerDetector(condition).feed(wave([9, 9, 9])) is None


# UT-TRG-02 繰り返しでは次のトリガで表示を新しくし、単発では止めたままにする
#
# - **目的**: オシロスコープの単発と繰り返しの違いを確認する。
# - **技法**: 状態遷移テスト（単発 / 繰り返し）
# - **手順**:
#   1. 電流 5 A でかけ、1 回目の山（0.50 s）と後ろ 1 s 分を入れて update する
#   2. 2 回目の山（2.50 s）と後ろ 1 s 分を入れて update する
# - **期待値**:
#   - 手順 1: どちらも 0.50 s で止まる
#   - 手順 2: 単発は 0.50 s のまま。繰り返しは 2.50 s に替わり、時間軸の範囲を返す
# - **Verifies**: SPEC-TOOL-037
@pytest.mark.parametrize(("repeat", "second"), [(False, 0.5), (True, 2.5)])
def test_repeat_trigger_renews_view(repeat, second):
    buf = SampleBuffer()
    ctl = DisplayController(buf)
    ctl.trigger_condition = TriggerCondition(TriggerSource.CURRENT, Slope.RISING, 5.0)
    ctl.trigger_repeat = repeat
    hill = [0.0] * 50 + [10.0] * 10 + [0.0] * 140
    fill(buf, wave(hill))
    first = ctl.update()
    assert first.mode is Mode.TRIGGERED and first.trigger_s == pytest.approx(0.5)
    fill(buf, wave(hill, start=200))
    frame = ctl.update()
    assert frame.trigger_s == pytest.approx(second)
    assert (frame.x_range is not None) is repeat


# UT-TRG-03 条件を変えると、前の条件で待っていたトリガを取り消す
#
# - **目的**: 条件を変えた後に、古い条件で止まらないことを確認する。
# - **技法**: 状態遷移テスト（待っている → 条件の変更）
# - **手順**:
#   1. 電流 5 A のトリガを待たせ、FAULT に変える
#   2. 後ろ 1 s 分を入れて update する
# - **期待値**:
#   - 手順 1: 待っている状態でなくなる
#   - 手順 2: 流れる表示のまま
# - **Verifies**: SPEC-TOOL-037
def test_changing_condition_cancels_pending():
    buf = SampleBuffer()
    ctl = DisplayController(buf)
    ctl.trigger_condition = TriggerCondition(TriggerSource.CURRENT, Slope.RISING, 5.0)
    fill(buf, wave([0.0, 10.0]))
    ctl.update()
    assert ctl.trigger_pending
    ctl.trigger_condition = TriggerCondition()
    assert not ctl.trigger_pending
    fill(buf, wave([10.0] * 200, start=2))
    assert ctl.update().mode is Mode.LIVE


# UT-TRG-04 観測を止めた間は線と帯を切り、またいだ変化ではトリガをかけない
#
# - **目的**: 止めていた間に何があったか分からないことが、波形から読み取れることを確認する。
# - **技法**: 状態遷移テスト（観測 → 停止 → 観測）、同値分割（サンプルの間隔が広い記録）
# - **手順**:
#   1. 10 s 分を入れて hold し、時間軸と、持っているサンプルの数を調べる
#   2. 5 s 空けて FAULT のサンプルを入れ、restart して update する
#   3. 間隔が 0.5 s の記録を update する
# - **期待値**:
#   - 手順 1: 時間軸は止めたときの 5 s。サンプルは全体（1,000 件）
#   - 手順 2: 流れる表示で、トリガはかからない。途切れに NaN が 1 つ入り、RUN の帯は止めた時刻で終わる
#   - 手順 3: 途切れとみなさない
# - **Verifies**: SPEC-TOOL-036
def test_observation_gap_breaks_lines_and_bands():
    buf = SampleBuffer()
    fill(buf, running(1000))
    ctl = DisplayController(buf)
    ctl.update()
    ctl.hold()
    held = ctl.update()
    assert held.mode is Mode.PAUSED and len(held.samples) == 1000
    assert held.x_range == pytest.approx((4.99, 9.99))
    ctl.window_s = 20.0
    fill(buf, [Sample(round(15 + 0.01 * k, 2), "FAULT", 0, 0, 0) for k in range(10)])
    ctl.restart()
    frame = ctl.update()
    assert frame.mode is Mode.LIVE and not ctl.trigger_pending
    assert int(np.isnan(frame.series.current_a).sum()) == 1
    assert [s.state for s in frame.segments] == ["RUN", "FAULT"]
    assert frame.segments[0].end_s == pytest.approx(10.0)
    sparse = SampleBuffer()
    fill(sparse, [Sample(0.5 * k, "RUN", 1, 1, 1) for k in range(10)])
    assert len(DisplayController(sparse).update().series) == 10
