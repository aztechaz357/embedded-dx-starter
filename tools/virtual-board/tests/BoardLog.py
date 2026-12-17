"""仮想評価ボードの UART の記録（CSV と通知）を調べる Robot Framework のキーワード."""

from __future__ import annotations

from pathlib import Path

HEADER = "time_s,state,freq_hz,voltage_v,current_a"


class BoardLog:
    """UART の記録ファイルを読む."""

    ROBOT_LIBRARY_SCOPE = "TEST"

    def __init__(self) -> None:
        """記録ファイルを決めずに作る."""
        self._path = Path()

    def open_board_log(self, path: str) -> None:
        """記録ファイルを決める（読むのは各キーワードの中）."""
        self._path = Path(path)

    def _lines(self) -> list[str]:
        # 最後の改行より後ろは、送信の途中の行なので捨てる
        return self._path.read_text(encoding="utf-8").split("\n")[:-1]

    def _rows(self) -> list[tuple[float, str, float, float, float]]:
        rows = []
        for line in self._lines():
            if line.startswith("#") or line == HEADER:
                continue
            t, state, freq, volt, cur = line.split(",")
            rows.append((float(t), state, float(freq), float(volt), float(cur)))
        return rows

    def last_row_should_be(self, state: str, freq_hz: str, voltage_v: str) -> None:
        """最後の行の状態・周波数・電圧を確かめる."""
        row = self._rows()[-1]
        expected = (state, float(freq_hz), float(voltage_v))
        if row[1:4] != expected:
            raise AssertionError(f"last row is {row}, expected {expected}")

    def log_should_contain(self, text: str) -> None:
        """記録のどこかに、指定した文字列を含む行がある."""
        if not any(text in line for line in self._lines()):
            raise AssertionError(f"no line contains {text!r}: {self._lines()[-5:]}")

    def log_should_have_no_gaps(self) -> None:
        """見出しで始まり、0.01 s ごとに 1 行あり、抜けがない."""
        if self._lines()[0] != HEADER:
            raise AssertionError(f"first line is {self._lines()[0]!r}")
        ticks = [round(r[0] * 100) for r in self._rows()]
        if ticks != list(range(len(ticks))):
            raise AssertionError("rows are not 0.01 s apart")

    def states_should_be(self, *states: str) -> None:
        """状態の移り変わり（同じ状態の続きは 1 つにまとめる）が、指定したとおりになる."""
        seen: list[str] = []
        for row in self._rows():
            if not seen or seen[-1] != row[1]:
                seen.append(row[1])
        if seen != list(states):
            raise AssertionError(f"states are {seen}, expected {list(states)}")

    def frequency_should_change_by_at_most(self, step_hz: str) -> None:
        """運転中、出力周波数の 1 制御周期あたりの変化が、指定した値以下である."""
        rows = [r for r in self._rows() if r[1] == "RUN"]
        worst = max(abs(b[2] - a[2]) for a, b in zip(rows, rows[1:]))
        if worst > float(step_hz) + 0.001:
            raise AssertionError(f"frequency changed by {worst} Hz in one period")

    def trip_row_should_follow_consecutive_above(self, threshold_a: str, count: str) -> None:
        """計測した電流がしきい値を超えた（または NaN の）行が count 行続いた、その count 行目で FAULT・0 V になっている.

        count 行続くまでは FAULT にならないこと（ノイズで誤トリップしないこと、SPEC-PROT-011）も確かめる。
        """
        consecutive = 0
        for row in self._rows():
            above = not abs(row[4]) <= float(threshold_a)
            consecutive = consecutive + 1 if above else 0
            if row[1] == "FAULT":
                if consecutive != int(count) or row[3] != 0.0:
                    raise AssertionError(f"tripped after {consecutive} rows above the threshold, expected {count}: {row}")
                return
            if consecutive >= int(count):
                raise AssertionError(f"not shut down after {count} rows above the threshold: {row}")
        raise AssertionError("never tripped")

    def timing_interval_should_be_within(self, nominal: str, tolerance: str) -> None:
        """`# timing:` の行の間隔の最小・最大が、nominal ± tolerance [サイクル] に入る."""
        line = next(line for line in reversed(self._lines()) if line.startswith("# timing:"))
        values = dict(item.split("=") for item in line.split() if "=" in item)
        for key in ("interval_min", "interval_max"):
            if abs(int(values[key]) - int(nominal)) > int(tolerance):
                raise AssertionError(f"{key} is out of range: {line}")
