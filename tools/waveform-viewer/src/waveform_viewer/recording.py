"""記録と再生: 波形を CSV で保存し、保存した CSV や sim_inv の出力を読み込んで再生する（SPEC-TOOL-011）.

保存の形式はシミュレータの CSV（SPEC-SIM-003）と同じ ``time_s,state,freq_hz,voltage_v,current_a``。
sim_inv の出力を読み込んで全体を保存すると、元のファイルと 1 バイトも変わらない。

再生は取得元の 1 つ（:class:`FileSource`）として作るので、受信と同じ画面・同じトリガで見られる。
"""

from __future__ import annotations

import time
from collections.abc import Iterable, Iterator
from pathlib import Path
from typing import TextIO

from waveform_viewer.samples import CSV_HEADER, Sample, parse_line
from waveform_viewer.sources import POLL_TIMEOUT_S, Source

#: 再生の速さの既定値（実時間の倍率。0 は待たずに一度に読み込む）
DEFAULT_REPLAY_SPEED = 1.0


# @trace SPEC-TOOL-011
def save_csv(samples: Iterable[Sample], path: str | Path) -> int:
    """サンプルを SPEC-SIM-003 の CSV 形式で保存する（ヘッダ行付き、改行は LF）.

    Args:
        samples: 古い順のサンプル
        path: 保存先のファイル

    Returns:
        保存したサンプルの数

    """
    count = 0
    with Path(path).open("w", encoding="utf-8", newline="\n") as f:
        f.write(CSV_HEADER + "\n")
        for s in samples:
            f.write(s.to_csv() + "\n")
            count += 1
    return count


# @trace SPEC-TOOL-011
class FileSource(Source):
    """保存した CSV（または sim_inv の出力）を読み、サンプルの時刻に合わせて行を返す取得元.

    ``speed`` が 1 なら記録したときと同じ速さ、2 なら 2 倍の速さで再生する。0 なら待たずに一度に読み込む。
    指令は送れない（記録を見るだけ）。
    """

    def __init__(self, path: str | Path, speed: float = DEFAULT_REPLAY_SPEED) -> None:
        """読み込むファイルと再生の速さを決める（まだ開かない）.

        Args:
            path: CSV ファイル
            speed: 再生の速さ（実時間の倍率。0 は一度に読み込む）

        Raises:
            ValueError: speed が負のとき

        """
        super().__init__()
        if speed < 0:
            raise ValueError("speed must be >= 0")
        self.path = Path(path)
        self.speed = speed
        self._file: TextIO | None = None

    def start(self) -> None:
        """ファイルを開く（なければ OSError）."""
        self._file = self.path.open(encoding="utf-8", errors="replace")

    def lines(self) -> Iterator[str]:
        """ファイルの行を返す. 再生の速さに合わせてサンプルの時刻まで待つ.

        Raises:
            RuntimeError: ``start()`` の前に呼んだとき

        """
        if self._file is None:
            raise RuntimeError("start() has not been called")
        t0_file: float | None = None
        t0_wall = time.monotonic()
        with self._file:
            for line in self._file:
                if self.stopping:
                    break
                if self.speed > 0 and (sample := parse_line(line)) is not None:
                    if t0_file is None:
                        t0_file = sample.time_s
                    due = t0_wall + (sample.time_s - t0_file) / self.speed
                    while not self.stopping and (wait := due - time.monotonic()) > 0:
                        self._stopping.wait(min(wait, POLL_TIMEOUT_S))
                    if self.stopping:
                        break
                yield line.rstrip("\r\n")

    def _close(self) -> None:
        """何もしない. ファイルは ``lines()`` が終わるときに閉じる（読んでいる途中なら、次の行で終わる）."""

    def describe(self) -> str:
        """ファイルと再生の速さ."""
        speed = "一括" if self.speed == 0 else f"×{self.speed:g}"
        return f"file: {self.path} ({speed})"
