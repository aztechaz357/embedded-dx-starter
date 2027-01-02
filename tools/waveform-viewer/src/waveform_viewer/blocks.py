"""制御ブロック図の内容（SPEC-TOOL-041）. GUI に依存しない.

図は、制御のソース（V/f 制御は ``app_state.c`` と ``control_vf.c``、ベクトル制御は ``app_vec.c`` と ``control_vec.c``）の
計算の順に合わせる。制御の流れを変えたら、この図も変える。
"""

from __future__ import annotations

from dataclasses import dataclass

#: 信号の札の大きさ（図の座標）
CHIP_WIDTH = 84
CHIP_HEIGHT = 30

Point = tuple[int, int]


@dataclass(frozen=True, slots=True)
class Block:
    """計算のまとまり 1 つ."""

    title: str  #: 名前（改行できる）
    x: int  #: 左の端
    y: int  #: 上の端
    width: int  #: 幅
    height: int  #: 高さ


@dataclass(frozen=True, slots=True)
class Chip:
    """波形に出せる信号 1 つの札."""

    name: str  #: 信号の名前（接続先の一覧と同じ）
    label: str  #: 図の中の短い名前
    x: int  #: 左の端
    y: int  #: 上の端

    def contains(self, x: float, y: float) -> bool:
        """図の座標が、札の中かを返す.

        Args:
            x: 横の位置
            y: 縦の位置

        """
        return self.x <= x <= self.x + CHIP_WIDTH and self.y <= y <= self.y + CHIP_HEIGHT


@dataclass(frozen=True, slots=True)
class Wire:
    """信号の流れ 1 本."""

    points: tuple[Point, ...]  #: 通る点（最後に矢印を付ける）
    arrow: bool = True  #: 矢印を付けるか


@dataclass(frozen=True, slots=True)
class Diagram:
    """ブロック図 1 つ."""

    title: str  #: 制御方式
    width: int  #: 図の幅
    height: int  #: 図の高さ
    blocks: tuple[Block, ...]  #: 計算のまとまり
    chips: tuple[Chip, ...]  #: 信号の札
    wires: tuple[Wire, ...]  #: 信号の流れ

    def chip_at(self, x: float, y: float) -> Chip | None:
        """図の座標にある札を返す（なければ None）.

        Args:
            x: 横の位置
            y: 縦の位置

        """
        return next((c for c in self.chips if c.contains(x, y)), None)


def _wires(*paths: tuple[Point, ...]) -> tuple[Wire, ...]:
    """矢印の付いた流れを並べる."""
    return tuple(Wire(p) for p in paths)


#: V/f 制御
VF = Diagram(
    "V/f 制御",
    1180,
    212,
    blocks=(
        Block("加減速ランプ", 130, 56, 110, 50),
        Block("V/f 変換\n（上限あり）", 380, 56, 110, 50),
        Block("インバータ", 640, 56, 110, 50),
        Block("モータ", 820, 56, 110, 50),
        Block("過電流の判定\n（続いた回数）", 820, 150, 110, 50),
        Block("状態の管理", 540, 150, 110, 50),
    ),
    chips=(
        Chip("target_hz", "目標周波数", 16, 66),
        Chip("run_cmd", "運転指令", 143, 8),
        Chip("freq_hz", "出力周波数", 268, 66),
        Chip("voltage_v", "出力電圧", 520, 66),
        Chip("gate_on", "ゲート", 653, 8),
        Chip("motor_r_ohm", "負荷抵抗", 833, 8),
        Chip("current_a", "出力電流", 1010, 66),
        Chip("oc_count", "判定の回数", 690, 160),
        Chip("state", "状態", 420, 160),
        Chip("fault", "異常停止", 300, 160),
    ),
    wires=_wires(
        ((100, 81), (130, 81)),
        ((185, 38), (185, 56)),
        ((240, 81), (268, 81)),
        ((352, 81), (380, 81)),
        ((490, 81), (520, 81)),
        ((604, 81), (640, 81)),
        ((695, 38), (695, 56)),
        ((750, 81), (820, 81)),
        ((875, 38), (875, 56)),
        ((930, 81), (1010, 81)),
        ((1052, 96), (1052, 175), (930, 175)),
        ((820, 175), (774, 175)),
        ((690, 175), (650, 175)),
        ((540, 175), (504, 175)),
        ((420, 175), (384, 175)),
    ),
)

#: ベクトル制御
VECTOR = Diagram(
    "ベクトル制御",
    1180,
    424,
    blocks=(
        Block("加減速ランプ", 116, 84, 84, 50),
        Block("速度制御\n（PI）", 310, 84, 90, 50),
        Block("電流制御（PI）\n＋非干渉制御", 512, 70, 110, 78),
        Block("dq → 三相\n変換", 734, 74, 84, 70),
        Block("インバータ", 930, 84, 84, 50),
        Block("モータ", 1060, 84, 96, 50),
        Block("三相 → dq\n変換", 734, 206, 84, 70),
        Block("速度の計算", 734, 318, 84, 44),
        Block("過電流の判定", 734, 374, 84, 44),
        Block("状態の管理", 512, 374, 110, 44),
    ),
    chips=(
        Chip("target_hz", "目標周波数", 8, 94),
        Chip("run_cmd", "運転指令", 116, 24),
        Chip("freq_hz", "速度の目標", 213, 94),
        Chip("speed_integral_a", "速度の積分項", 313, 24),
        Chip("id_ref_a", "d 軸の目標", 414, 60),
        Chip("iq_ref_a", "q 軸の目標", 414, 94),
        Chip("id_integral_v", "d 軸の積分項", 434, 8),
        Chip("iq_integral_v", "q 軸の積分項", 525, 8),
        Chip("voltage_limited", "電圧の制限", 616, 8),
        Chip("vd_v", "d 軸電圧", 636, 60),
        Chip("vq_v", "q 軸電圧", 636, 94),
        Chip("voltage_v", "電圧の大きさ", 636, 128),
        Chip("vu_v", "U 相電圧", 832, 60),
        Chip("vv_v", "V 相電圧", 832, 94),
        Chip("vw_v", "W 相電圧", 832, 128),
        Chip("gate_on", "ゲート", 930, 24),
        Chip("load_nm", "負荷トルク", 1066, 24),
        Chip("torque_nm", "発生トルク", 1066, 160),
        Chip("motor_speed_rad_s", "機械角速度", 1066, 325),
        Chip("iu_a", "U 相電流", 900, 192),
        Chip("iv_a", "V 相電流", 900, 226),
        Chip("iw_a", "W 相電流", 900, 260),
        Chip("id_a", "d 軸電流", 636, 192),
        Chip("iq_a", "q 軸電流", 636, 226),
        Chip("current_a", "電流の大きさ", 636, 260),
        Chip("angle_rad", "機械角", 900, 325),
        Chip("speed_hz", "回転速度", 414, 325),
        Chip("oc_count", "判定の回数", 636, 381),
        Chip("state", "状態", 414, 381),
        Chip("fault", "異常停止", 313, 381),
    ),
    wires=(
        *_wires(
            ((92, 109), (116, 109)),
            ((158, 54), (158, 84)),
            ((200, 109), (213, 109)),
            ((297, 109), (310, 109)),
            ((400, 109), (414, 109)),
            ((498, 109), (512, 109)),
            ((498, 75), (512, 75)),
            ((622, 75), (636, 75)),
            ((622, 109), (636, 109)),
            ((622, 143), (636, 143)),
            ((720, 75), (734, 75)),
            ((720, 109), (734, 109)),
            ((818, 75), (832, 75)),
            ((818, 109), (832, 109)),
            ((818, 143), (832, 143)),
            ((916, 109), (930, 109)),
            ((972, 54), (972, 84)),
            ((1014, 109), (1060, 109)),
            ((1108, 54), (1108, 84)),
            # 電流の帰還
            ((1037, 109), (1037, 241), (984, 241)),
            ((900, 241), (818, 241)),
            ((734, 207), (720, 207)),
            ((734, 241), (720, 241)),
            ((734, 275), (720, 275)),
            ((636, 207), (580, 207), (580, 148)),
            ((636, 241), (560, 241), (560, 148)),
            # 角度と速度
            ((1108, 134), (1108, 160)),
            ((1156, 109), (1170, 109), (1170, 300), (1108, 300), (1108, 325)),
            ((1108, 300), (942, 300), (942, 325)),
            ((900, 340), (818, 340)),
            ((860, 340), (860, 290), (776, 290), (776, 276)),
            ((776, 206), (776, 144)),
            ((734, 340), (498, 340)),
            ((414, 340), (355, 340), (355, 134)),
            # 保護
            ((1037, 241), (1037, 396), (818, 396)),
            ((734, 396), (720, 396)),
            ((636, 396), (622, 396)),
            ((512, 396), (498, 396)),
            ((414, 396), (397, 396)),
        ),
        # 計算の途中の値（矢印ではなく、線で結ぶ）
        Wire(((355, 54), (355, 84)), arrow=False),
        Wire(((476, 38), (476, 50), (530, 50), (530, 70)), arrow=False),
        Wire(((567, 38), (567, 70)), arrow=False),
        Wire(((658, 38), (658, 50), (604, 50), (604, 70)), arrow=False),
    ),
)


# @trace SPEC-TOOL-041
def diagram_for(names: frozenset[str]) -> Diagram | None:
    """接続先の信号の一覧に合うブロック図を返す.

    Args:
        names: 接続先が知らせた信号の名前

    Returns:
        q 軸電流の目標があればベクトル制御、目標周波数だけなら V/f 制御。どちらもなければ None

    """
    if "iq_ref_a" in names:
        return VECTOR
    return VF if "target_hz" in names else None
