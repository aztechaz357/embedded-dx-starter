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
            if line.startswith(("#", "@")) or line == HEADER:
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

    def log_should_not_contain(self, text: str) -> None:
        """記録のどこにも、指定した文字列を含む行がない."""
        found = [line for line in self._lines() if text in line]
        if found:
            raise AssertionError(f"lines contain {text!r}: {found[:3]}")

    def command_errors_should_be(self, count: str) -> None:
        """断られた指令の数が、指定した値と同じである."""
        errors = [line for line in self._lines() if line.startswith("# command error")]
        if len(errors) != int(count):
            raise AssertionError(f"{len(errors)} command errors, expected {count}: {errors}")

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

    def frequency_should_reach_step(self, step_hz: str) -> None:
        """運転中、出力周波数が 1 制御周期に step_hz 以上変わったところがある."""
        rows = [r for r in self._rows() if r[1] == "RUN"]
        best = max(abs(b[2] - a[2]) for a, b in zip(rows, rows[1:]))
        if best < float(step_hz) - 0.001:
            raise AssertionError(f"frequency changed by {best} Hz at most")

    def watched_rows_should_match_csv(self, *names: str) -> None:
        """選んだ変数の行が、直前の CSV の行と同じ時刻・同じ値で、選んだ後のすべての行に付いている.

        Args:
            names: 変数の行の始めの方の列（CSV の列の名前）

        """
        columns = HEADER.split(",")
        lines = self._lines()
        start = next(i for i, line in enumerate(lines) if line.startswith("# ok watch"))
        data = [line for line in lines[start:] if not line.startswith("#")]
        pairs = list(zip(data[::2], data[1::2]))
        if len(pairs) < 100:
            raise AssertionError(f"only {len(pairs)} rows")
        for csv, watched in pairs:
            if not watched.startswith("@"):
                raise AssertionError(f"no watched row after {csv!r}: {watched!r}")
            row, values = csv.split(","), watched[1:].split(",")
            expected = [row[0], *(row[columns.index(n)] for n in names)]
            if any(abs(float(a) - float(b)) > 0.0051 for a, b in zip(expected, values)):
                raise AssertionError(f"{csv!r} does not match {watched!r}")

    def uart_load_should_be_below(self, bits_per_second: str) -> None:
        """どの 0.1 s（記録 10 行分）でも、送った量が UART の速さに収まる.

        仮想評価ボードの UART は送る時間が掛からないので、文字の数（1 文字 10 bit）で確かめる。
        """
        sizes: list[int] = []  # 記録の行と、その次の記録の行までに送ったバイト数
        for line in self._lines():
            if line[:1] not in ("#", "@") and line != HEADER:
                sizes.append(0)
            if sizes:
                sizes[-1] += len(line.encode()) + 1
        worst = max(sum(sizes[i : i + 10]) for i in range(len(sizes) - 9)) * 10 * 10
        print(f"UART: {worst} bit/s at most")
        if worst >= int(bits_per_second):
            raise AssertionError(f"UART needs {worst} bit/s")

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
