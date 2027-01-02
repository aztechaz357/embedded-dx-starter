"""制御ブロック図の内容（blocks）のコンポーネントテスト（UT-BLK-01〜02）."""

from __future__ import annotations

import itertools

import pytest

from waveform_viewer.blocks import CHIP_HEIGHT, CHIP_WIDTH, VECTOR, VF, Diagram, diagram_for


# UT-BLK-01 接続先の信号の一覧から、制御方式に合う図を選ぶ
#
# - **目的**: つないだ相手と違う制御方式の図を出さないことを確認する。
# - **技法**: 同値分割（ベクトル制御・V/f 制御・一覧なし）
# - **手順**:
#   1. それぞれの信号の名前で図を選ぶ
# - **期待値**:
#   - q 軸電流の目標があればベクトル制御、目標周波数だけなら V/f 制御、空なら図なし
# - **Verifies**: SPEC-TOOL-041
def test_chooses_diagram_by_signals():
    assert diagram_for(frozenset({"target_hz", "iq_ref_a"})) is VECTOR
    assert diagram_for(frozenset({"target_hz", "run_cmd"})) is VF
    assert diagram_for(frozenset()) is None


# UT-BLK-02 札と箱が重ならず、図からはみ出さない
#
# - **目的**: どの札も読めて、押した札と違う信号が選ばれないことを確認する。
# - **技法**: 図のすべての部品の組み合わせ
# - **手順**:
#   1. 2 つの図で、札と箱の四角をすべての組で比べ、札の中央の座標から札を探す
# - **期待値**:
#   - 重なりも、はみ出しも、同じ名前の札もない。中央の座標から、その札が見つかる
# - **Verifies**: SPEC-TOOL-041
@pytest.mark.parametrize("diagram", [VF, VECTOR], ids=["vf", "vector"])
def test_parts_do_not_overlap(diagram: Diagram):
    rects = [(c.name, c.x, c.y, CHIP_WIDTH, CHIP_HEIGHT) for c in diagram.chips]
    rects += [(b.title, b.x, b.y, b.width, b.height) for b in diagram.blocks]
    for a, b in itertools.combinations(rects, 2):
        apart = (
            a[1] + a[3] <= b[1] or b[1] + b[3] <= a[1] or a[2] + a[4] <= b[2] or b[2] + b[4] <= a[2]
        )
        assert apart, (a, b)
    for _, x, y, w, h in rects:
        assert x >= 0 and y >= 0 and x + w <= diagram.width and y + h <= diagram.height
    assert len({c.name for c in diagram.chips}) == len(diagram.chips)
    for c in diagram.chips:
        assert diagram.chip_at(c.x + CHIP_WIDTH / 2, c.y + CHIP_HEIGHT / 2) is c
