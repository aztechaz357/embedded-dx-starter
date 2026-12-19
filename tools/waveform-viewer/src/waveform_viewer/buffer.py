"""受信したサンプルを保持するリングバッファ（SPEC-TOOL-008）.

取得スレッドが書き込み、描画（GUI のスレッド）が読み出す。
描画が遅れても受信したサンプルは捨てず、容量を超えたときだけ古い順に捨てて件数を数える。
"""

from __future__ import annotations

import threading
from collections import deque

from waveform_viewer.samples import Sample

#: 既定の容量: 600 s 分（tool_buffer_length_s ÷ tool_sample_period_s = 600 ÷ 0.01）
DEFAULT_CAPACITY = 60_000


# @trace SPEC-TOOL-008
class SampleBuffer:
    """スレッドから安全に使えるサンプルのリングバッファ."""

    def __init__(self, capacity: int = DEFAULT_CAPACITY) -> None:
        """空のバッファを作る.

        Args:
            capacity: 保持するサンプルの最大数（1 以上）

        Raises:
            ValueError: capacity が 1 未満のとき

        """
        if capacity < 1:
            raise ValueError("capacity must be >= 1")
        self._samples: deque[Sample] = deque(maxlen=capacity)
        self._lock = threading.Lock()
        self._total = 0
        self._dropped = 0

    @property
    def capacity(self) -> int:
        """保持できるサンプルの最大数."""
        return self._samples.maxlen or 0

    @property
    def total(self) -> int:
        """これまでに追加したサンプルの数（捨てた分を含む）."""
        with self._lock:
            return self._total

    @property
    def dropped(self) -> int:
        """容量を超えて捨てた古いサンプルの数."""
        with self._lock:
            return self._dropped

    def __len__(self) -> int:
        """今保持しているサンプルの数."""
        with self._lock:
            return len(self._samples)

    def append(self, sample: Sample) -> None:
        """サンプルを 1 件追加する. 一杯なら最も古いサンプルを捨てて数える.

        Args:
            sample: 追加するサンプル

        """
        with self._lock:
            if len(self._samples) == self._samples.maxlen:
                self._dropped += 1
            self._samples.append(sample)
            self._total += 1

    def snapshot(self, last_n: int | None = None) -> list[Sample]:
        """今保持しているサンプルの写しを古い順に返す（描画用）.

        Args:
            last_n: 新しい方から何件返すか。``None`` なら全件。

        Returns:
            サンプルのリスト（呼び出し後にバッファが変わっても影響しない）

        """
        with self._lock:
            if last_n is None or last_n >= len(self._samples):
                return list(self._samples)
            if last_n <= 0:
                return []
            return list(self._samples)[-last_n:]

    def since(self, seen: int) -> tuple[list[Sample], int]:
        """前に見た後に追加されたサンプルを、抜けも重なりもなく返す.

        Args:
            seen: 前に見たときの ``total``

        Returns:
            新しいサンプル（古い順。容量を超えて捨てた分は含まない）と、今の ``total``

        """
        with self._lock:
            count = min(self._total - seen, len(self._samples))
            return (list(self._samples)[-count:] if count > 0 else []), self._total

    def clear(self) -> None:
        """サンプルと件数をすべて消す（再生の読み込み前など）."""
        with self._lock:
            self._samples.clear()
            self._total = 0
            self._dropped = 0
