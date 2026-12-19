"""受信した 1 行をサンプルに変換する（SPEC-TOOL-007）.

行の形式はシミュレータの CSV（SPEC-SIM-003）と同じ ``time_s,state,freq_hz,voltage_v,current_a``。
ベクトル制御の CSV（SPEC-VEC-017）は後ろに 3 列多い。始めの 5 列だけを使う（残りは変数の選択で見られる）。
ヘッダ行・形式の違う行・途中で切れた行は ``None`` にして捨て、表示は続ける。
"""

from __future__ import annotations

import math
from dataclasses import dataclass

#: CSV のヘッダ行（SPEC-SIM-003）
CSV_HEADER = "time_s,state,freq_hz,voltage_v,current_a"
#: ベクトル制御の CSV のヘッダ行（SPEC-VEC-017）
VECTOR_CSV_HEADER = CSV_HEADER + ",speed_hz,id_a,iq_a"

#: 状態の名前（SPEC-CMD-008）
STATES = ("STOP", "RUN", "FAULT")


# @trace SPEC-TOOL-007
@dataclass(frozen=True, slots=True)
class Sample:
    """1 制御周期分の測定値."""

    time_s: float  #: 時刻 [s]
    state: str  #: 状態（STOP / RUN / FAULT）
    freq_hz: float  #: 出力周波数 [Hz]
    voltage_v: float  #: 出力電圧 [V]
    current_a: float  #: 出力電流 [A]

    def to_csv(self) -> str:
        """CSV の 1 行（改行なし）にする. 書式はシミュレータと同じ（小数 2 桁、電流は 3 桁）."""
        return (
            f"{self.time_s:.2f},{self.state},{self.freq_hz:.2f},"
            f"{self.voltage_v:.2f},{self.current_a:.3f}"
        )


# @trace SPEC-TOOL-007
def parse_line(line: str | bytes) -> Sample | None:
    """受信した 1 行をサンプルに変換する.

    Args:
        line: 受信した行（末尾の改行はあってもよい）。bytes は UTF-8 として読む。

    Returns:
        変換したサンプル。ヘッダ行・空行・形式の違う行・途中で切れた行は ``None``。

    """
    if isinstance(line, bytes):
        try:
            line = line.decode("utf-8")
        except UnicodeDecodeError:
            return None
    fields = line.strip().split(",")
    if len(fields) not in (5, 8):
        return None
    state = fields.pop(1)
    if state not in STATES:
        return None
    try:
        values = [float(v) for v in fields]
    except ValueError:
        return None
    if not all(math.isfinite(v) for v in values):
        return None
    return Sample(values[0], state, values[1], values[2], values[3])


# @trace SPEC-TOOL-007
class LineSplitter:
    r"""バイト列の断片を行に組み立てる（UART・UDP のように、受信の区切りが行と一致しない取得元向け）.

    改行（``\\n``。``\\r\\n`` も可）までを 1 行とし、改行の来ていない残りは次の断片とつなぐ。
    改行が来ないまま ``max_line`` バイトを超えた断片は、壊れた行として捨てる。
    """

    def __init__(self, max_line: int = 256) -> None:
        """組み立て途中の行を空にして作る.

        Args:
            max_line: 1 行の最大長 [byte]。超えたら捨てる（ノイズで改行が届かないときの対策）。

        """
        self._pending = bytearray()
        self._max_line = max_line
        self.discarded = 0  #: 長すぎて捨てた断片の数

    def feed(self, chunk: bytes) -> list[str]:
        """断片を加え、完成した行を返す.

        Args:
            chunk: 受信したバイト列

        Returns:
            完成した行（改行なし）。UTF-8 として読めない行は、置換文字入りのまま返す（変換で捨てる）。

        """
        self._pending.extend(chunk)
        lines: list[str] = []
        while (i := self._pending.find(b"\n")) >= 0:
            raw = bytes(self._pending[:i]).rstrip(b"\r")
            del self._pending[: i + 1]
            lines.append(raw.decode("utf-8", errors="replace"))
        if len(self._pending) > self._max_line:
            self._pending.clear()
            self.discarded += 1
        return lines
