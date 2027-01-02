"""制御ブロック図の内容（blocks）のコンポーネントテスト（UT-BLK-01〜04）."""

from __future__ import annotations

import itertools

import pytest

from waveform_viewer.block_view import SUM_RADIUS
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


def touches(diagram: Diagram, x: int, y: int) -> bool:
    """点が、箱・札・加え合わせ点・棒の縁か、ほかの線の途中にあるか."""
    rects = [(c.x, c.y, CHIP_WIDTH, CHIP_HEIGHT) for c in diagram.chips]
    rects += [(b.x, b.y, b.width, b.height) for b in diagram.blocks]
    on_part = any(
        (x in (a, a + w) and b <= y <= b + h) or (y in (b, b + h) and a <= x <= a + w)
        for a, b, w, h in rects
    )
    on_sum = any(abs(x - s.x) + abs(y - s.y) == SUM_RADIUS for s in diagram.sums)
    on_bar = any(
        x == bar.points[0][0] and bar.points[0][1] <= y <= bar.points[1][1] for bar in diagram.bars
    )
    return on_part or on_sum or on_bar or (x, y) in diagram.branches


# UT-BLK-03 線は箱や札を横切らず、端は必ず何かにつながる
#
# - **目的**: 線の行き先を読み違えないことを確認する。
# - **技法**: 図のすべての線と部品の組み合わせ
# - **手順**:
#   1. 2 つの図のすべての線を、縦と横の区間に分け、箱と札の内側を通るかを調べる
#   2. 線の始めと終わりが、部品の縁か、ほかの線の途中にあるかを調べる
# - **期待値**:
#   - 手順 1: 縦でも横でもない区間はなく、内側を通る線もない
#   - 手順 2: どこにもつながらない端はない
# - **Verifies**: SPEC-TOOL-041
@pytest.mark.parametrize("diagram", [VF, VECTOR], ids=["vf", "vector"])
def test_wires_connect_parts(diagram: Diagram):
    rects = [(c.name, c.x, c.y, CHIP_WIDTH, CHIP_HEIGHT) for c in diagram.chips]
    rects += [(b.title, b.x, b.y, b.width, b.height) for b in diagram.blocks]
    for wire in diagram.wires:
        for (x0, y0), (x1, y1) in itertools.pairwise(wire.points):
            assert (x0 == x1) != (y0 == y1), wire
            for name, x, y, w, h in rects:
                outside = (
                    max(x0, x1) <= x
                    or min(x0, x1) >= x + w
                    or max(y0, y1) <= y
                    or min(y0, y1) >= y + h
                )
                assert outside, (name, wire)
        assert touches(diagram, *wire.points[0]), wire
        assert touches(diagram, *wire.points[-1]), wire


# UT-BLK-04 分かれる所に ●、つながらない交わりに半円を付ける
#
# - **目的**: つながっている線と、交わるだけの線を見分けられることを確認する。
# - **技法**: 同値分割（分かれる・交わるだけ・途中の札・終わりの札）
# - **手順**:
#   1. ベクトル制御の図で、● の位置と、電流の帰還の線がまたぐ位置を求める
#   2. 札に着く線の矢印を調べる
# - **期待値**:
#   - 手順 1: ● は 7 か所。交わるだけの所は ● にならず、q 軸電流の線は速度の線だけを、三相の電流の線は電気角の線をまたぐ
#   - 手順 2: 途中の札に着く線には矢印がなく、終わりの札（発生トルク）に着く線にはある
# - **Verifies**: SPEC-TOOL-041
def test_branches_and_jumps():
    crossings = {p for w in VECTOR.wires for p in VECTOR.jumps(w)}
    assert set(VECTOR.branches) == {
        (1142, 120),
        (1142, 274),
        (632, 240),
        (656, 274),
        (680, 372),
        (930, 372),
        (930, 340),
    }
    assert not crossings & set(VECTOR.branches)
    by_start = {w.points[0]: w for w in VECTOR.wires}
    assert VECTOR.jumps(by_start[(734, 274)]) == ((680, 274),)
    assert [VECTOR.jumps(by_start[(944, y)]) for y in (240, 274, 308)] == [
        ((930, y),) for y in (240, 274, 308)
    ]
    assert VF.branches == ((372, 89),) and not any(VF.jumps(w) for w in VF.wires)
    assert not VECTOR.has_arrow(by_start[(196, 120)])
    assert VECTOR.has_arrow(by_start[(1211, 145)])
