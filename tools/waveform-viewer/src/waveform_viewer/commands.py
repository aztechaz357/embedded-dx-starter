"""接続先に送る指令（SPEC-SIM-007 の形式. C 版・Rust 版の sim_inv と同じ）.

| 指令         | 意味                                                   |
|--------------|--------------------------------------------------------|
| ``run <Hz>`` | 目標周波数を指定して運転（FAULT 中は無視される）       |
| ``stop``     | 減速して停止                                           |
| ``reset``    | FAULT をリセットして STOP へ                           |
| ``load <Ω>`` | シミュレーションの負荷抵抗を変える（シミュレータのみ） |
| ``params``   | 設定値の一覧を返させる（シミュレータのみ）             |
| ``set <名前> <値>`` | 設定値を変える（シミュレータのみ）              |
| ``vars``     | 変数の一覧を返させる（シミュレータのみ）               |
| ``watch <名前>,…`` | 選んだ変数を出させる（シミュレータのみ）         |
| ``period <ms>`` | 選んだ変数を出す間隔を変える（ベクトル制御のシミュレータのみ） |
| ``quit``     | シミュレーションを終える                               |

値の範囲は sim_inv と同じにし、範囲の外の値は送る前に :class:`CommandError` で止める。
"""

from __future__ import annotations

import math
from collections.abc import Sequence

#: run で指定できる周波数の範囲 [Hz]（0 より大きく、この値以下）
MAX_FREQ_HZ = 400.0
#: load で指定できる抵抗の範囲 [Ω]
MIN_LOAD_OHM = 0.1
MAX_LOAD_OHM = 1000.0


class CommandError(ValueError):
    """指令の値が範囲の外."""


def _format(value: float) -> str:
    """値を指令の文字列にする（不要な 0 を付けない. 例: 50 → "50"、12.5 → "12.5"）."""
    return f"{value:g}"


# @trace SPEC-TOOL-009
def run(freq_hz: float) -> str:
    """運転の指令を作る.

    Args:
        freq_hz: 目標周波数 [Hz]（0 より大きく 400 以下）

    Returns:
        指令の文字列（改行なし）

    Raises:
        CommandError: 周波数が範囲の外

    """
    if not (math.isfinite(freq_hz) and 0.0 < freq_hz <= MAX_FREQ_HZ):
        raise CommandError(f"目標周波数は 0 より大きく {MAX_FREQ_HZ:g} Hz 以下です: {freq_hz}")
    return f"run {_format(freq_hz)}"


# @trace SPEC-TOOL-009
def stop() -> str:
    """停止の指令を作る.

    Returns:
        指令の文字列（改行なし）

    """
    return "stop"


# @trace SPEC-TOOL-009
def reset() -> str:
    """異常リセットの指令を作る.

    Returns:
        指令の文字列（改行なし）

    """
    return "reset"


# @trace SPEC-TOOL-010
def load(resistance_ohm: float) -> str:
    """負荷抵抗を変える指令を作る（シミュレータのみ）.

    Args:
        resistance_ohm: 負荷抵抗 [Ω]（0.1〜1000）

    Returns:
        指令の文字列（改行なし）

    Raises:
        CommandError: 抵抗が範囲の外

    """
    if not (math.isfinite(resistance_ohm) and MIN_LOAD_OHM <= resistance_ohm <= MAX_LOAD_OHM):
        raise CommandError(
            f"負荷抵抗は {MIN_LOAD_OHM:g}〜{MAX_LOAD_OHM:g} Ω です: {resistance_ohm}"
        )
    return f"load {_format(resistance_ohm)}"


# @trace SPEC-TOOL-015
def params() -> str:
    """設定値の一覧を返させる指令を作る.

    Returns:
        指令の文字列（改行なし）

    """
    return "params"


# @trace SPEC-TOOL-015 SPEC-TOOL-028
def set_param(name: str, value: float, duration_s: float = 0.0) -> str:
    """設定値を変える指令を作る（範囲は :meth:`waveform_viewer.parameters.Parameter.parse` で調べる）.

    Args:
        name: 設定値の名前
        value: 新しい値
        duration_s: この時間の後に元の値へ戻す [s]（0 なら戻さない。仮想モータの条件だけで使える）

    Returns:
        指令の文字列（改行なし）

    """
    line = f"set {name} {value!r}"
    return f"{line} for {duration_s:g}" if duration_s > 0 else line


# @trace SPEC-TOOL-018
def variables() -> str:
    """変数の一覧を返させる指令を作る.

    Returns:
        指令の文字列（改行なし）

    """
    return "vars"


# @trace SPEC-TOOL-018
def watch(names: Sequence[str]) -> str:
    """変数を選ぶ指令を作る.

    Args:
        names: 変数の名前（空なら、出すのを止める）

    Returns:
        指令の文字列（改行なし）

    """
    return "watch " + (",".join(names) or "off")


# @trace SPEC-TOOL-021
def period(period_ms: int) -> str:
    """選んだ変数を出す間隔を変える指令を作る.

    Args:
        period_ms: 間隔 [ms]（接続先が一覧で返した値）

    Returns:
        指令の文字列（改行なし）

    """
    return f"period {period_ms}"


# @trace SPEC-TOOL-023
def capture(word: str) -> str:
    """1 ms ごとの記録の指令を作る.

    Args:
        word: on（始める）・off（やめる）・now（今の前後を送らせる）

    Returns:
        指令の文字列（改行なし）

    """
    return f"capture {word}"


def quit_() -> str:
    """終了の指令を作る（``quit`` は Python の組み込みと同じ名前なので ``quit_``）.

    Returns:
        指令の文字列（改行なし）

    """
    return "quit"
