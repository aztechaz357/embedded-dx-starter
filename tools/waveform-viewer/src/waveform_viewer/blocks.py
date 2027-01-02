"""制御ブロック図の内容（SPEC-TOOL-041）. GUI に依存しない.

図は、制御のソース（V/f 制御は ``app_state.c`` と ``control_vf.c``、ベクトル制御は ``app_vec.c`` と ``control_vec.c``、
状態の切り替えと保護はどちらも ``inverter_core.c``）の計算の順に合わせる。制御の流れを変えたら、この図も変える。

線は、制御ブロック線図の決まりに合わせる。線の途中から分かれる所は ●（引き出し点）、
つながっていない線の交わりは半円でまたぎ、足し引きは ○（加え合わせ点）と符号で表す。
● と半円の位置は、線の通り道から求める。
"""

from __future__ import annotations

from dataclasses import dataclass
from itertools import pairwise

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
class Sum:
    """加え合わせ点（○）. 左から入る信号を足し、下から入る信号を引く."""

    x: int  #: 中心
    y: int  #: 中心


@dataclass(frozen=True, slots=True)
class Wire:
    """信号の流れ 1 本（縦と横の線だけをつなぐ）."""

    points: tuple[Point, ...]  #: 通る点（始めから終わりへ流れる）
    count: int = 1  #: まとめた信号の数（2 以上なら、斜めの線と数を添える）


@dataclass(frozen=True, slots=True)
class Diagram:
    """ブロック図 1 つ."""

    title: str  #: 制御方式
    width: int  #: 図の幅
    height: int  #: 図の高さ
    blocks: tuple[Block, ...]  #: 計算のまとまり
    chips: tuple[Chip, ...]  #: 信号の札（線の途中に置いた札は、その線の名前を表す）
    wires: tuple[Wire, ...]  #: 信号の流れ
    sums: tuple[Sum, ...] = ()  #: 加え合わせ点
    bars: tuple[Wire, ...] = ()  #: まとめた信号を 1 本ずつに分ける棒

    def chip_at(self, x: float, y: float) -> Chip | None:
        """図の座標にある札を返す（なければ None）.

        Args:
            x: 横の位置
            y: 縦の位置

        """
        return next((c for c in self.chips if c.contains(x, y)), None)

    @property
    def branches(self) -> tuple[Point, ...]:
        """引き出し点（●）: ほかの線の途中から始まる線の、始めの点."""
        return tuple(
            dict.fromkeys(
                w.points[0]
                for w in self.wires
                if any(_passes(other, w.points[0]) for other in self.wires if other is not w)
            )
        )

    def jumps(self, wire: Wire) -> tuple[Point, ...]:
        """横の線が、つながっていない縦の線をまたぐ点を返す.

        Args:
            wire: 調べる線

        """
        found = []
        for (x0, y0), (x1, y1) in pairwise(wire.points):
            if y0 != y1:
                continue
            for other in self.wires:
                for (u0, v0), (u1, v1) in pairwise(other.points):
                    if (
                        u0 == u1
                        and min(x0, x1) < u0 < max(x0, x1)
                        and min(v0, v1) < y0 < max(v0, v1)
                    ):
                        found.append((u0, y0))
        return tuple(found)

    def has_arrow(self, wire: Wire) -> bool:
        """線の終わりに矢印を付けるか. 途中の札と、信号を分ける棒に着く線には付けない.

        Args:
            wire: 調べる線

        """
        end = wire.points[-1]
        if any(_on(bar.points, end) for bar in self.bars):
            return False
        chip = self.chip_at(*end)
        return chip is None or not any(chip.contains(*w.points[0]) for w in self.wires)


def _on(points: tuple[Point, ...], p: Point) -> bool:
    """折れ線の上の点か."""
    return any(
        min(x0, x1) <= p[0] <= max(x0, x1) and min(y0, y1) <= p[1] <= max(y0, y1)
        for (x0, y0), (x1, y1) in pairwise(points)
    )


def _passes(wire: Wire, p: Point) -> bool:
    """線が点を通り過ぎるか（始めと終わりの点は含まない）."""
    return p not in (wire.points[0], wire.points[-1]) and _on(wire.points, p)


#: V/f 制御
VF = Diagram(
    "V/f 制御",
    1130,
    264,
    blocks=(
        Block("加減速ランプ", 130, 64, 110, 50),
        Block("V/f 変換\n（上限あり）", 394, 64, 110, 50),
        Block("インバータ", 654, 64, 110, 50),
        Block("モータ", 824, 64, 110, 50),
        Block("過電流の判定\n（続いた回数）", 824, 196, 110, 50),
        Block("状態の管理", 540, 184, 110, 74),
    ),
    chips=(
        Chip("target_hz", "目標周波数", 16, 74),
        Chip("run_cmd", "運転指令", 143, 12),
        Chip("freq_hz", "出力周波数", 268, 74),
        Chip("voltage_v", "出力電圧", 536, 74),
        Chip("gate_on", "ゲート", 667, 132),
        Chip("motor_r_ohm", "負荷抵抗", 837, 12),
        Chip("current_a", "出力電流", 980, 74),
        Chip("oc_count", "判定の回数", 694, 206),
        Chip("state", "状態", 420, 189),
        Chip("fault", "異常停止", 420, 223),
    ),
    wires=(
        Wire(((100, 89), (130, 89))),
        Wire(((185, 42), (185, 64))),
        Wire(((240, 89), (268, 89))),
        Wire(((352, 89), (394, 89))),
        # 周波数は、インバータにも渡す
        Wire(((372, 89), (372, 40), (709, 40), (709, 64))),
        Wire(((504, 89), (536, 89))),
        Wire(((620, 89), (654, 89))),
        Wire(((764, 89), (824, 89))),
        Wire(((879, 42), (879, 64))),
        Wire(((934, 89), (980, 89))),
        Wire(((1064, 89), (1100, 89), (1100, 221), (934, 221))),
        Wire(((824, 221), (778, 221))),
        Wire(((694, 221), (650, 221))),
        Wire(((540, 204), (504, 204))),
        Wire(((540, 238), (504, 238))),
        Wire(((595, 184), (595, 147), (667, 147))),
        Wire(((709, 132), (709, 114))),
    ),
)

#: ベクトル制御
VECTOR = Diagram(
    "ベクトル制御",
    1310,
    500,
    blocks=(
        Block("加減速ランプ", 112, 95, 84, 50),
        Block("速度制御\n（PI）", 344, 95, 80, 50),
        Block("電流制御（PI）\n＋非干渉制御", 596, 64, 120, 112),
        Block("dq → 三相\n変換", 836, 64, 80, 112),
        Block("インバータ", 1044, 64, 76, 112),
        Block("モータ", 1166, 95, 90, 50),
        Block("三相 → dq\n変換", 836, 218, 80, 112),
        Block("速度の計算", 836, 350, 80, 44),
        Block("電気角の計算\n（× 極対数）", 1036, 350, 94, 44),
        Block("過電流の判定", 836, 418, 80, 44),
        Block("状態の管理", 596, 406, 120, 68),
    ),
    chips=(
        Chip("target_hz", "目標周波数", 8, 105),
        Chip("run_cmd", "運転指令", 112, 22),
        Chip("freq_hz", "速度の目標", 210, 105),
        Chip("speed_integral_a", "速度の積分項", 342, 22),
        Chip("id_ref_a", "d 軸の目標", 440, 71),
        Chip("iq_ref_a", "q 軸の目標", 440, 105),
        Chip("id_integral_v", "d 軸の積分項", 524, 6),
        Chip("iq_integral_v", "q 軸の積分項", 614, 6),
        Chip("voltage_limited", "電圧の制限", 704, 6),
        Chip("vd_v", "d 軸電圧", 734, 71),
        Chip("vq_v", "q 軸電圧", 734, 105),
        Chip("voltage_v", "電圧の大きさ", 734, 139),
        Chip("vu_v", "U 相電圧", 936, 71),
        Chip("vv_v", "V 相電圧", 936, 105),
        Chip("vw_v", "W 相電圧", 936, 139),
        Chip("gate_on", "ゲート", 1040, 20),
        Chip("load_nm", "負荷トルク", 1169, 20),
        Chip("torque_nm", "発生トルク", 1169, 162),
        Chip("motor_speed_rad_s", "機械角速度", 1169, 205),
        Chip("iu_a", "U 相電流", 944, 225),
        Chip("iv_a", "V 相電流", 944, 259),
        Chip("iw_a", "W 相電流", 944, 293),
        Chip("id_a", "d 軸電流", 734, 225),
        Chip("iq_a", "q 軸電流", 734, 259),
        Chip("current_a", "電流の大きさ", 734, 293),
        Chip("angle_rad", "機械角", 1160, 357),
        Chip("elec_angle_rad", "電気角", 942, 357),
        Chip("speed_hz", "回転速度", 440, 357),
        Chip("oc_count", "判定の回数", 734, 425),
        Chip("state", "状態", 440, 408),
        Chip("fault", "異常停止", 440, 442),
    ),
    sums=(Sum(318, 120), Sum(544, 120), Sum(566, 86)),
    bars=(Wire(((1050, 232), (1050, 316))),),
    wires=(
        # 速度制御
        Wire(((92, 120), (112, 120))),
        Wire(((154, 52), (154, 95))),
        Wire(((196, 120), (210, 120))),
        Wire(((294, 120), (310, 120))),
        Wire(((326, 120), (344, 120))),
        Wire(((384, 95), (384, 52))),
        # 電流制御
        Wire(((424, 120), (440, 120))),
        Wire(((524, 86), (558, 86))),
        Wire(((524, 120), (536, 120))),
        Wire(((574, 86), (596, 86))),
        Wire(((552, 120), (596, 120))),
        Wire(((620, 64), (620, 50), (566, 50), (566, 36))),
        Wire(((656, 64), (656, 36))),
        Wire(((692, 64), (692, 50), (746, 50), (746, 36))),
        Wire(((716, 86), (734, 86))),
        Wire(((716, 120), (734, 120))),
        Wire(((716, 154), (734, 154))),
        # 電圧の出力
        Wire(((818, 86), (836, 86))),
        Wire(((818, 120), (836, 120))),
        Wire(((916, 86), (936, 86))),
        Wire(((916, 120), (936, 120))),
        Wire(((916, 154), (936, 154))),
        Wire(((1020, 86), (1044, 86))),
        Wire(((1020, 120), (1044, 120))),
        Wire(((1020, 154), (1044, 154))),
        Wire(((1120, 120), (1166, 120)), count=3),
        # モータ
        Wire(((1211, 50), (1211, 95))),
        Wire(((1211, 145), (1211, 162))),
        Wire(((1256, 130), (1268, 130), (1268, 220), (1253, 220))),
        Wire(((1256, 108), (1282, 108), (1282, 372), (1244, 372))),
        # 電流の帰還
        Wire(((1142, 120), (1142, 274), (1050, 274)), count=3),
        Wire(((1050, 240), (1028, 240))),
        Wire(((1050, 274), (1028, 274))),
        Wire(((1050, 308), (1028, 308))),
        Wire(((944, 240), (916, 240))),
        Wire(((944, 274), (916, 274))),
        Wire(((944, 308), (916, 308))),
        Wire(((836, 240), (818, 240))),
        Wire(((836, 274), (818, 274))),
        Wire(((836, 308), (818, 308))),
        Wire(((734, 240), (566, 240), (566, 94))),
        Wire(((734, 274), (544, 274), (544, 128))),
        # 非干渉制御に使う、電流と速度
        Wire(((632, 240), (632, 176))),
        Wire(((656, 274), (656, 176))),
        Wire(((680, 372), (680, 176))),
        # 角度と速度
        Wire(((1160, 372), (1130, 372))),
        Wire(((1036, 372), (1026, 372))),
        Wire(((942, 372), (916, 372))),
        Wire(((930, 372), (930, 340), (876, 340), (876, 330))),
        Wire(((930, 340), (930, 198), (876, 198), (876, 176))),
        Wire(((836, 372), (524, 372))),
        Wire(((440, 372), (318, 372), (318, 128))),
        # 保護
        Wire(((1142, 274), (1142, 440), (916, 440)), count=3),
        Wire(((836, 440), (818, 440))),
        Wire(((734, 440), (716, 440))),
        Wire(((596, 423), (524, 423))),
        Wire(((596, 457), (524, 457))),
        Wire(((656, 474), (656, 490), (1298, 490), (1298, 8), (1082, 8), (1082, 20))),
        Wire(((1082, 50), (1082, 64))),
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
