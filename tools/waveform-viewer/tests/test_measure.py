"""縦軸の合わせ方とカーソルの計算（measure）のコンポーネントテスト（UT-MSR-01〜02）."""

from __future__ import annotations

import math

import numpy as np
import pytest

from waveform_viewer.measure import VerticalFit, fit_range, measure

TIME = np.array([0.0, 1.0, 2.0, 3.0])
VALUES = np.array([-2.0, 4.0, np.nan, 100.0])
#: 合わせ方と、0〜2 s を見ているときの範囲
FITS = [
    (VerticalFit.DATA, (-2.3, 4.3)),
    (VerticalFit.SYMMETRIC, (-4.4, 4.4)),
    (VerticalFit.THRESHOLD, (-16.5, 16.5)),
]


# UT-MSR-01 見えている波形に、選んだ方法で縦軸を合わせる
#
# - **目的**: 表示の最適化の種類ごとに、範囲が決まったとおりになることを確認する。
# - **技法**: 同値分割（合わせ方・変化のない波形・見えている値なし）
# - **手順**:
#   1. 0〜2 s を見えている範囲として、3 つの合わせ方で範囲を求める（しきい値 15）
#   2. 値が 5 のまま変わらない波形と、何も見えない範囲で求める
# - **期待値**:
#   - 手順 1: 波形だけは −2〜4、対称は ±4、しきい値は ±15 に、幅の 5 % ずつを足した範囲。見えていない 100 は使わない
#   - 手順 2: 5 を含む幅のある範囲。見えなければ None
# - **Verifies**: SPEC-TOOL-039
@pytest.mark.parametrize(("fit", "expected"), FITS)
def test_fits_visible_values(fit, expected):
    assert fit_range([(TIME, VALUES)], (0.0, 2.0), fit, 15.0) == pytest.approx(expected)
    lo, hi = fit_range([(TIME, np.full(4, 5.0))], (0.0, 2.0), VerticalFit.DATA)
    assert lo < 5.0 < hi
    assert fit_range([(TIME, VALUES)], (8.0, 9.0), fit) is None


# UT-MSR-02 カーソルの位置の値と、間の計算値を求める
#
# - **目的**: 2 本のカーソルで、差・最大と最小・平均・実効値を測れることを確認する。
# - **技法**: 同値分割（波形の中・外、A と B の前後）、正弦波での検算
# - **手順**:
#   1. 振幅 10 の正弦波 1 周期を、両端にカーソルを置いて測る
#   2. A を波形の外、B を 1 s に置いて測る
#   3. 間にサンプルがない位置で測る
# - **期待値**:
#   - 手順 1: 最大 − 最小は 20、平均は 0、実効値は 10/√2
#   - 手順 2: A の値と差は NaN、B の値は 4。間の計算は、ある分（−2 と 4）で行う
#   - 手順 3: 間の計算値は NaN
# - **Verifies**: SPEC-TOOL-040
def test_measures_between_cursors():
    t = np.linspace(0, 1, 1001)
    m = measure(t, 10 * np.sin(2 * np.pi * t), 0.0, 1.0)
    assert m.peak_to_peak == pytest.approx(20, abs=1e-3)
    assert m.mean == pytest.approx(0, abs=1e-6)
    assert m.rms == pytest.approx(10 / math.sqrt(2), rel=1e-3)
    out = measure(TIME, VALUES, -1.0, 1.0)
    assert math.isnan(out.at_a) and math.isnan(out.difference) and out.at_b == 4
    assert (out.minimum, out.maximum, out.mean) == (-2, 4, 1)
    assert math.isnan(measure(TIME, VALUES, 0.2, 0.4).rms)
