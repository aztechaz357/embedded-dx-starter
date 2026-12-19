"""接続先がためた、1 ms ごとの電流の記録（SPEC-TOOL-023・024。形式は SPEC-FW-016）.

ASP3 を使う調整用のファームウェアは、過電流を 1 ms ごとに判定する。10 ms ごとの波形では見えない FAULT の直前の様子を、
メモリにためておき、後から送ってくる。取得スレッドが :meth:`CaptureStore.feed` で書き込み、GUI のスレッドが読み出す。

| 行 | 意味 |
|---|---|
| ``# capture 1`` | 記録ができる接続先である（変数の一覧の返事に付く） |
| ``# ok capture on``・``off``・``now`` | 指令を受け付けた |
| ``# error capture <理由>`` | 指令を断った |
| ``# capture <fault か now> <きっかけの時刻 s> <行の数>`` | 記録の始まり |
| ``^<時刻 s>,<電流 A>,<過電流の判定が続いた回数>`` | 記録の 1 行 |
| ``# end capture`` | 記録の終わり |
"""

from __future__ import annotations

import threading
from dataclasses import dataclass
from pathlib import Path

import numpy as np

#: 記録の CSV の見出し
CAPTURE_HEADER = "time_s,current_a,oc_count"


@dataclass(frozen=True, slots=True, eq=False)
class Capture:
    """1 ms ごとの記録 1 つ."""

    by_fault: bool  #: きっかけが FAULT か（False なら「今を記録」）
    trigger_s: float  #: きっかけの時刻 [s]
    time_s: np.ndarray  #: 時刻 [s]
    current_a: np.ndarray  #: 電流 [A]
    oc_count: np.ndarray  #: 過電流の判定が続いた回数

    @property
    def title(self) -> str:
        """画面に出す説明."""
        cause = "FAULT" if self.by_fault else "今を記録"
        return f"{cause}: {self.trigger_s:.3f} s（{len(self.time_s)} 行）"


# @trace SPEC-TOOL-023
class CaptureStore:
    """接続先の行から、1 ms ごとの記録を作る. 最後まで届いた、いちばん新しい記録だけを残す."""

    def __init__(self) -> None:
        """何も受け取っていない状態で作る."""
        self._lock = threading.Lock()
        self._supported = False
        self._enabled = False
        self._message = ""
        self._latest: Capture | None = None
        # 受信の途中の記録（きっかけ・時刻・行の数）と、その行
        self._header: tuple[bool, float, int] | None = None
        self._rows: list[tuple[float, float, float]] = []

    @property
    def supported(self) -> bool:
        """記録ができる接続先か."""
        with self._lock:
            return self._supported

    @property
    def enabled(self) -> bool:
        """接続先が、記録を始める指令を受け付けたか."""
        with self._lock:
            return self._enabled

    @property
    def latest(self) -> Capture | None:
        """最後まで届いた、いちばん新しい記録（なければ None）."""
        with self._lock:
            return self._latest

    @property
    def message(self) -> str:
        """受信の進み具合か、断られた理由."""
        with self._lock:
            if self._header is not None:
                return f"受信中 {len(self._rows)} / {self._header[2]} 行"
            return self._message

    def feed(self, line: str) -> bool:
        """受信した 1 行を読む.

        Args:
            line: 受信した行

        Returns:
            記録の行として読んだか（False なら、ほかの行か壊れた行）

        """
        if line.startswith("^"):
            return self._feed_row(line[1:])
        words = line.split()
        if words[:1] != ["#"]:
            return False
        with self._lock:
            match words[1:]:
                case ["capture", "1"]:
                    self._supported = True
                case ["capture", "fault" | "now" as cause, trigger, count]:
                    return self._start(cause, trigger, count)
                case ["end", "capture"]:
                    self._finish()
                case ["ok", "capture", "on" | "off" as word]:
                    self._enabled = word == "on"
                    self._message = ""
                case ["ok", "capture", "now"]:
                    self._message = "指令した時刻の後の 0.1 s を待っています"
                case ["error", "capture", *reason]:
                    self._message = " ".join(reason)
                case _:
                    return False
        return True

    def _start(self, cause: str, trigger: str, count: str) -> bool:
        """記録の見出しを読む（ロックの中で呼ぶ）."""
        try:
            self._header = (cause == "fault", float(trigger), int(count))
        except ValueError:
            return False
        self._rows = []
        return True

    def _feed_row(self, text: str) -> bool:
        """記録の 1 行を読む（見出しの前の行と、壊れた行は捨てる）."""
        try:
            time_s, current_a, count = (float(v) for v in text.split(","))
        except ValueError:
            return False
        with self._lock:
            if self._header is None:
                return False
            self._rows.append((time_s, current_a, count))
        return True

    def _finish(self) -> None:
        """記録の終わり. 行が足りなければ使わず、前の記録を残す（ロックの中で呼ぶ）."""
        if self._header is None:
            return
        by_fault, trigger_s, count = self._header
        self._header = None
        if count != len(self._rows) or not count:
            self._message = f"記録の行が足りないので使いません（{len(self._rows)} / {count} 行）"
            return
        self._latest = Capture(by_fault, trigger_s, *np.array(self._rows).T)
        self._message = self._latest.title


# @trace SPEC-TOOL-024
def save_capture(capture: Capture, path: str | Path) -> int:
    """記録を CSV で保存する（1 行目は見出し。時刻は小数点以下 3 桁）.

    Args:
        capture: 記録
        path: 保存先のファイル

    Returns:
        保存した行の数

    """
    with Path(path).open("w", encoding="utf-8", newline="\n") as f:
        f.write(CAPTURE_HEADER + "\n")
        rows = zip(capture.time_s, capture.current_a, capture.oc_count, strict=True)
        for time_s, current_a, count in rows:
            f.write(f"{time_s:.3f},{current_a:.3f},{count:.0f}\n")
    return len(capture.time_s)
