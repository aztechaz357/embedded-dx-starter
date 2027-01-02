"""仮想評価ボードの UART の記録（CSV と通知）を調べる Robot Framework のキーワード."""

from __future__ import annotations

import math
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
            if line.startswith(("#", "@", "^")) or line == HEADER:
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
        data = [line for line in lines[start:] if not line.startswith(("#", "^"))]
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

    def _watched(self, names: str) -> list[tuple[float, ...]]:
        """その変数を選んでから、次に選び直すまでの値を返す.

        Args:
            names: 選んだ変数（コンマ区切り）

        """
        lines = self._lines()
        rows: list[tuple[float, ...]] = []
        for line in lines[lines.index(f"# ok watch {names}") + 1 :]:
            if line.startswith("# ok watch"):
                break
            if line.startswith("@"):
                rows.append(tuple(float(v) for v in line.split(",")[1:]))
        if len(rows) < 20:
            raise AssertionError(f"{names}: only {len(rows)} rows")
        return rows

    def phase_currents_should_match_measured(self) -> None:
        """三相の電流の和が 0 で、大きさの最大が、保護に使う電流と同じになる."""
        rows = self._watched("iu_a,iv_a,iw_a,current_a")
        for row in rows:
            if abs(sum(row[:3])) > 0.0005 or abs(max(row[:3], key=abs) - row[3]) > 0.0005:
                raise AssertionError(f"phase currents do not match: {row}")
        if not min(r[0] for r in rows) < -0.1 < 0.1 < max(r[0] for r in rows):
            raise AssertionError("iu_a does not alternate")

    def phase_voltages_should_follow_phase(self, line_v: str) -> None:
        """三相の電圧が、送られてきた位相の正弦波になる.

        Args:
            line_v: 線間電圧の実効値 [V]

        """
        peak = float(line_v) * math.sqrt(2 / 3)
        rows = self._watched("vu_v,vv_v,vw_v,phase_rad")
        for *volts, phase in rows:
            expected = [peak * math.sin(phase - 2 * math.pi * k / 3) for k in range(3)]
            if any(abs(a - b) > 0.02 * peak for a, b in zip(volts, expected)):
                raise AssertionError(f"{volts} at {phase} rad, expected {expected}")
        if max(r[3] for r in rows) - min(r[3] for r in rows) < 5:
            raise AssertionError("phase_rad does not turn")

    def duties_should_make_line_voltage(self, line_v: str, dc_v: str) -> None:
        """ゲートが有効で、デューティ比の差から求めた線間電圧が、指令と同じ大きさになる.

        Args:
            line_v: 線間電圧の実効値 [V]
            dc_v: 直流電圧 [V]

        """
        for u, v, w, gate in self._watched("duty_u,duty_v,duty_w,gate_on"):
            squares = (u - v) ** 2 + (v - w) ** 2 + (w - u) ** 2
            volts = math.sqrt(squares / 3) * float(dc_v) / 100
            if gate != 1 or abs(volts - float(line_v)) > 0.02 * float(line_v):
                raise AssertionError(f"{volts} V from {(u, v, w)}, gate {gate}")

    def digital_signals_should_show_trip(self) -> None:
        """運転中は (ゲート 1, 状態 1, 異常 0)、止まった後は (0, 2, 1) で、ほかの組み合わせがない."""
        rows = self._watched("gate_on,state,fault,run_cmd")
        seen = list(dict.fromkeys(r[:3] for r in rows))
        if seen != [(1, 1, 0), (0, 2, 1)]:
            raise AssertionError(f"gate_on, state, fault: {seen}")

    def uart_load_should_be_below(self, bits_per_second: str) -> None:
        """どの 0.1 s（記録 10 行分）でも、送った量が UART の速さに収まる.

        仮想評価ボードの UART は送る時間が掛からないので、文字の数（1 文字 10 bit）で確かめる。
        """
        sizes: list[int] = []  # 記録の行と、その次の記録の行までに送ったバイト数
        for line in self._lines():
            if line[:1] not in ("#", "@", "^") and line != HEADER:
                sizes.append(0)
            if sizes:
                sizes[-1] += len(line.encode()) + 1
        worst = max(sum(sizes[i : i + 10]) for i in range(len(sizes) - 9)) * 10 * 10
        print(f"UART: {worst} bit/s at most")
        if worst >= int(bits_per_second):
            raise AssertionError(f"UART needs {worst} bit/s")

    def _captures(self) -> list[tuple[str, float, list[tuple[float, float, int]]]]:
        """送り終わった 1 ms ごとの記録（きっかけ・その時刻・行）. 見出しの数と行の数が違えば失敗にする."""
        captures = []
        header: list[str] = []
        rows: list[tuple[float, float, int]] = []
        for line in self._lines():
            if line.startswith(("# capture fault ", "# capture now ")):
                header, rows = line.split(), []
            elif line.startswith("^"):
                t, current, count = line[1:].split(",")
                rows.append((float(t), float(current), int(count)))
            elif line == "# end capture":
                if len(rows) != int(header[4]):
                    raise AssertionError(f"{len(rows)} rows in {header}")
                captures.append((header[2], float(header[3]), rows))
        return captures

    def captures_should_be(self, *causes: str) -> None:
        """送り終わった記録のきっかけが指定したとおりで、どれも 500 行が 1 ms ごとに並び、401 行目がきっかけの時刻である."""
        captures = self._captures()
        if [c[0] for c in captures] != list(causes):
            raise AssertionError(f"captures are {[c[:2] for c in captures]}, expected {causes}")
        for cause, trigger_s, rows in captures:
            first = round(trigger_s * 1000) - 400
            if [round(r[0] * 1000) for r in rows] != list(range(first, first + 500)):
                raise AssertionError(f"rows of {cause} {trigger_s} are not 1 ms apart")

    def captures_should_match_csv(self) -> None:
        """0.01 s ごとの行の電流が、同じ時刻の CSV の行と同じである."""
        csv = {round(r[0] * 1000): r[4] for r in self._rows()}
        for cause, trigger_s, rows in self._captures():
            pairs = [(r, csv[ms]) for r in rows if (ms := round(r[0] * 1000)) in csv]
            if len(pairs) != 50:
                raise AssertionError(f"{len(pairs)} common rows in {cause} {trigger_s}")
            for row, current in pairs:
                if abs(row[1] - current) > 0.0056:
                    raise AssertionError(f"{row} does not match {current} A")

    def capture_should_show_trip(self, threshold_a: str, count: str) -> None:
        """FAULT の直前に、しきい値を超えた行が続き、判定の回数が 1 から count - 1 まで増えている（FAULT の行では 0 に戻る）."""
        rows = self._captures()[0][2]
        trip = rows[401 - int(count) : 401]
        if [r[2] for r in trip] != [*range(1, int(count)), 0]:
            raise AssertionError(f"counts before the trip: {trip}")
        if any(abs(r[1]) <= float(threshold_a) - 0.006 for r in trip):
            raise AssertionError(f"currents before the trip: {trip}")

    def fault_time(self) -> float:
        """初めて FAULT になった行の時刻を返す."""
        return next(r[0] for r in self._rows() if r[1] == "FAULT")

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
