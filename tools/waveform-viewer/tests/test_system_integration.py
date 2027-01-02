"""システム統合テスト（SIT-TOOL-01〜18）: 波形表示ツールと、別のシステム（シミュレータ・評価ボード）をつなぐ.

テスト対象はツールと相手の間のインタフェース（標準入出力・CSV ファイル・UART）で、相手は本物を動かす。

- シミュレータ: C 版と Rust 版の sim_inv のそれぞれで同じテストを行う
- 評価ボード: 実機に書き込むのと同じファームウェアを仮想評価ボード（tools/virtual-board、Renode）で動かす。
  ``just test-integration``（C 版）・``just test-integration-rs``（Rust 版）で動かす

相手が用意されていないテストは飛ばす。環境変数 SIT_REQUIRED に c・rs・board を書くと、飛ばさずに失敗にする（CI 用）。
"""

from __future__ import annotations

import itertools
import math
import os
import socket
import subprocess
import time
from collections.abc import Callable, Iterator
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import pytest
from conftest import REPO_ROOT, missing_peer
from test_recording import replay

from waveform_viewer import commands, scenario_run
from waveform_viewer.acquisition import Acquisition, AcquisitionStats
from waveform_viewer.blocks import diagram_for
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.parameters import ParameterStore
from waveform_viewer.recording import save_csv
from waveform_viewer.samples import Sample
from waveform_viewer.scenario import load, parse
from waveform_viewer.scenario_run import Outcome, ScenarioRunner
from waveform_viewer.sources import MotorSource, ProcessSource, SerialSource
from waveform_viewer.templates import templates
from waveform_viewer.variables import Kind

#: 制御方式と、ブロック図の題名
DIAGRAMS = [("vf", "V/f 制御"), ("vector", "ベクトル制御")]


def wait_until(
    acq: Acquisition, what: str, cond: Callable[[Sample], bool], timeout_s: float = 3.0
) -> None:
    """最新のサンプルが条件を満たすまで待つ（満たさなければテストを失敗させる）."""
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        last = acq.buffer.snapshot(1)
        if last and cond(last[0]):
            return
        time.sleep(0.02)
    pytest.fail(f"{what} にならない")


def wait_state(acq: Acquisition, state: str, timeout_s: float = 3.0) -> None:
    """最新のサンプルがその状態になるまで待つ."""
    wait_until(acq, state, lambda s: s.state == state, timeout_s)


# SIT-TOOL-01 ビルド済みの sim_inv を実時間モードで起動して読む
#
# - **目的**: 実際のシミュレータ（C 版と Rust 版のそれぞれ）と、標準出力でつながることを確認する。
# - **技法**: システム統合テスト（別のシステムとして動く sim_inv の標準出力につなぐ）
# - **手順**:
#   1. sim_inv --realtime --duration 0.2 を ProcessSource で起動し、lines() を最後まで回す
# - **期待値**:
#   - ヘッダ 1 行 ＋ 21 行（0.00〜0.20 s）
#   - 最後の行は "0.20," で始まる
#   - 読み終えるまでに 0.15 s 以上かかる（実時間で届いている）
# - **Verifies**: SPEC-TOOL-006
def test_reads_built_sim_inv_in_realtime(sim_inv):
    src = ProcessSource([str(sim_inv), "--realtime", "--duration", "0.2"])
    t0 = time.monotonic()
    src.start()
    lines = list(src.lines())
    elapsed = time.monotonic() - t0
    src.stop()
    assert len(lines) == 22
    assert lines[-1].startswith("0.20,")
    assert elapsed >= 0.15


# SIT-TOOL-02 ビルド済みの sim_inv を操作パネルの指令で動かす
#
# - **目的**: ツールから送った運転・負荷抵抗・異常リセット・終了の指令で、実物のシミュレータが動くことを確認する。
# - **技法**: システム統合テスト（実物の sim_inv の標準入出力、標準シナリオなし）
# - **手順**:
#   1. sim_inv --realtime --manual --duration 0 で取得を始める
#   2. run 50 を送り、RUN になるまで待つ
#   3. load 1 を送り、FAULT になるまで待つ
#   4. 電流が 1 A 未満に下がるまで待ち（下がる前のリセットは再び過電流で FAULT になる）、reset を送って STOP になるまで待つ
#   5. quit を送り、取得が終わるまで待つ
# - **期待値**:
#   - 手順 2〜4: それぞれ 3 s 以内にその状態の行が届く
#   - 手順 5: 3 s 以内に取得元が終わり、異常はない
# - **Verifies**: SPEC-TOOL-009 SPEC-TOOL-010
def test_controls_built_sim_inv(sim_inv):
    acq = Acquisition(
        ProcessSource([str(sim_inv), "--realtime", "--manual", "--duration", "0"]), SampleBuffer()
    )

    acq.start()
    try:
        wait_state(acq, "STOP")
        acq.send(commands.run(50))
        wait_state(acq, "RUN")
        acq.send(commands.load(1))
        wait_state(acq, "FAULT")
        wait_until(acq, "電流 1 A 未満", lambda s: abs(s.current_a) < 1.0)
        acq.send(commands.reset())
        wait_state(acq, "STOP")
        acq.send(commands.quit_())
        acq.join(3.0)
        assert not acq.running
        assert acq.error is None
    finally:
        acq.stop()


# SIT-TOOL-17 シミュレータ用のテンプレートを、すべて実行する
#
# - **目的**: 置いてあるテンプレートが、C 版と Rust 版のどちらの sim_inv でも、描いたとおりに動くことを確認する。
# - **技法**: システム統合テスト（実物の sim_inv の標準入出力、標準シナリオなし）、状態遷移テスト
# - **手順**:
#   1. V/f 制御用とベクトル制御用のテンプレートを、それぞれ別の sim_inv で、同時に実行する
# - **期待値**:
#   - すべて合格。設定値は、始める前の値に戻る
#   - 負荷を段階的に上げるテンプレートは、最後の負荷で FAULT になる
#   - 揺れながら収まるステップ応答は、回転速度の最大が 1.5 Hz を超え、最後の 0.5 s は 1 Hz から 0.1 Hz 以内
# - **Verifies**: SPEC-TOOL-050 SPEC-TOOL-051
def test_runs_templates_with_sim_inv(sim_inv):
    jobs = [(t, c) for t in templates() for c in ("vf", "vector") if c in t.targets]

    def execute(job) -> tuple[scenario_run.Progress, Acquisition]:
        """テンプレート 1 つを、初めから終わりまで実行する."""
        template, control = job
        command = [str(sim_inv), "--realtime", "--manual", "--duration", "0", "--control", control]
        acq = Acquisition(ProcessSource(command), SampleBuffer())
        acq.start()
        try:
            return ScenarioRunner(load(template.path), acq).run(), acq
        finally:
            acq.stop()

    with ThreadPoolExecutor(len(jobs)) as pool:
        results = dict(zip(((t.name, c) for t, c in jobs), pool.map(execute, jobs), strict=True))
    assert len(results) >= 7
    for key, (progress, acq) in results.items():
        assert progress.outcome is Outcome.PASSED, (key, progress)
        params = acq.parameters
        assert all(p.value == params.default(p.name) for p in params.parameters), key

    progress, _ = results["load_ramp_trip", "vf"]
    assert [s.stage for s in progress.steps][-3:] == ["過負荷", "異常停止", "合格"]
    progress, acq = results["step_response_oscillating", "vector"]
    times = {s.stage: s.time_s for s in progress.steps}
    traces = acq.variables.traces(times["ステップ"], times["合格"])
    speed = traces.column("speed_hz")
    assert speed.max() > 1.5
    assert abs(speed[traces.time_s > times["合格"] - 0.5] - 1.0).max() < 0.1


# SIT-TOOL-06 ビルド済みの sim_inv の設定値を、運転中に変える
#
# - **目的**: ツールが読む返事の形式と、C 版と Rust 版の sim_inv が実際に出す返事が合っていることを確認する。
# - **技法**: システム統合テスト（実物の sim_inv の標準入出力、標準シナリオなし）
# - **手順**:
#   1. 取得を始めて params を送り、一覧が届くまで待つ
#   2. run 50 で RUN になるまで待ち、V/f 比を 3 に、過電流しきい値を 10 に変える指令を送る
#   3. 周波数が 50 Hz になるまで待つ
# - **期待値**:
#   - 手順 1: 8 つの設定値が届き、範囲は最小 ≦ 今の値 ≦ 最大
#   - 手順 2: V/f 比は成功、過電流しきい値は STOP のときだけという理由で断られる
#   - 手順 3: 電圧は 150 V（3 V/Hz × 50 Hz）。捨てた行はない
# - **Verifies**: SPEC-TOOL-015 SPEC-TOOL-016 SPEC-TOOL-017
def test_changes_parameters_of_built_sim_inv(sim_inv):
    acq = Acquisition(
        ProcessSource([str(sim_inv), "--realtime", "--manual", "--duration", "0"]), SampleBuffer()
    )
    store = acq.parameters
    acq.start()
    try:
        acq.request_parameters()
        wait_until(acq, "一覧の受信", lambda _: bool(store.parameters))
        assert len(store.parameters) == 8
        assert all(p.minimum <= p.value <= p.maximum for p in store.parameters)
        acq.send(commands.run(50))
        wait_state(acq, "RUN")
        acq.send(commands.set_param("v_per_hz", 3.0))
        acq.send(commands.set_param("oc_threshold_a", 10.0))
        wait_until(acq, "しきい値の返事", lambda _: store.result("oc_threshold_a") is not None)
        ok, refused = store.result("v_per_hz"), store.result("oc_threshold_a")
        assert ok is not None and ok.ok
        assert refused is not None and not refused.ok and "STOP のときだけ" in refused.text
        assert [c.after for c in store.changes] == [3.0]
        wait_until(acq, "50 Hz", lambda s: s.freq_hz == 50.0)
        assert acq.buffer.snapshot(1)[0].voltage_v == pytest.approx(150.0)
        assert acq.stats().rejected == 0
    finally:
        acq.stop()


# SIT-TOOL-07 ビルド済みの sim_inv の変数を選んで受け取る
#
# - **目的**: ツールが読む変数の形式と、C 版と Rust 版の sim_inv が実際に出す行が合っていることを確認する。
# - **技法**: システム統合テスト（実物の sim_inv の標準入出力、標準シナリオなし）
# - **手順**:
#   1. 取得を始めて vars を送り、一覧が届くまで待つ
#   2. 一覧の 10 すべてを選び、run 50 で 20 Hz を超えるまで待つ
# - **期待値**:
#   - 手順 1: 10 の信号が、種類と一緒に届く
#   - 手順 2: 同じ時刻の出力周波数・電圧・電流は、波形の行の値と一致する。目標周波数は 50 Hz になる。捨てた行はない
# - **Verifies**: SPEC-TOOL-018 SPEC-TOOL-019
def test_watches_variables_of_built_sim_inv(sim_inv):
    acq = Acquisition(
        ProcessSource([str(sim_inv), "--realtime", "--manual", "--duration", "0"]), SampleBuffer()
    )
    store = acq.variables
    acq.start()
    try:
        acq.request_variables()
        wait_until(acq, "一覧の受信", lambda _: bool(store.variables))
        names = [v.name for v in store.variables]
        assert len(names) == 10
        assert {v.kind for v in store.variables} == set(Kind)
        acq.send(commands.watch(names))
        wait_until(acq, "選択の返事", lambda _: store.selected == tuple(names))
        acq.send(commands.run(50))
        wait_until(acq, "20 Hz", lambda s: s.freq_hz > 20.0)
    finally:
        acq.stop()
    traces = store.traces(0.0, 60.0)
    samples = {s.time_s: s for s in acq.buffer.snapshot()}
    assert len(traces.time_s) > 30
    for k, t in enumerate(traces.time_s[:-1]):
        s = samples[float(t)]
        assert traces.column("freq_hz")[k] == pytest.approx(s.freq_hz, abs=0.0051)
        assert traces.column("voltage_v")[k] == pytest.approx(s.voltage_v, abs=0.0051)
        assert traces.column("current_a")[k] == pytest.approx(s.current_a, abs=0.00051)
    assert traces.column("target_hz")[-1] == 50.0
    assert acq.stats().rejected <= 1  # 止めた瞬間に切れた行だけ


# SIT-TOOL-08 ビルド済みの sim_inv のベクトル制御を、1 ms ごとに計測しながら調整する
#
# - **目的**: ベクトル制御でも、変数を選び、設定値を変え、その結果を波形で確かめられることを確認する。
# - **技法**: システム統合テスト（実物の sim_inv の標準入出力、標準シナリオなし）
# - **手順**:
#   1. --control vector で取得を始め、変数と設定値の一覧が届くまで待つ
#   2. 間隔を 1 ms にして iq_a・iq_ref_a・load_nm を選び、run 20 で 20 Hz になるまで待つ
#   3. 負荷トルクを 2 N·m に変え、0.3 s 待つ
# - **期待値**:
#   - 手順 1: 31 の信号、16 の設定値、間隔 10 ms と 1 ms
#   - 手順 2: 値の行は 1 ms ごとに抜けなく届く
#   - 手順 3: q 軸電流が、2 N·m に必要な 3.3 A（2 ÷ (1.5 × 極対数 2 × 0.2 Wb)）以上に増える。捨てた行はない
# - **Verifies**: SPEC-TOOL-018 SPEC-TOOL-021
def test_tunes_vector_control_of_built_sim_inv(sim_inv):
    args = ["--realtime", "--control", "vector", "--manual", "--duration", "0"]
    acq = Acquisition(ProcessSource([str(sim_inv), *args]), SampleBuffer())
    store = acq.variables
    acq.start()
    try:
        acq.request_variables()
        acq.request_parameters()
        wait_until(acq, "一覧の受信", lambda _: bool(store.variables and acq.parameters.parameters))
        assert len(store.variables) == 31 and store.periods == (10, 1)
        assert len(acq.parameters.parameters) == 16
        acq.send(commands.period(1))
        acq.send(commands.watch(["iq_a", "iq_ref_a", "load_nm"]))
        acq.send(commands.run(20))
        wait_until(acq, "20 Hz", lambda s: s.freq_hz == 20.0)
        before = store.traces(0.0, 60.0).column("iq_a")[-1]
        acq.send(commands.set_param("load_nm", 2.0))
        wait_until(acq, "負荷トルクの返事", lambda _: bool(acq.parameters.changes))
        changed = acq.parameters.changes[0].time_s
        wait_until(acq, "0.3 s 後", lambda s: s.time_s > changed + 0.3)
    finally:
        acq.stop()
    traces = store.traces(0.0, 60.0)
    steps = [round((b - a) * 1000) for a, b in itertools.pairwise(traces.time_s)]
    assert len(steps) > 600 and set(steps) == {1}
    assert traces.column("load_nm")[-1] == 2.0
    assert before < 3.0 < 3.3 < traces.column("iq_a")[-1]
    assert acq.stats().rejected <= 1  # 止めた瞬間に切れた行だけ


# SIT-TOOL-15 ビルド済みの sim_inv の、すべての信号を 1 ms ごとに同時に受け取る
#
# - **目的**: ディジタル・アナログ・変数のすべてを一度に観測でき、値が互いに矛盾しないことを確認する。
# - **技法**: システム統合テスト（実物の sim_inv の標準入出力、標準シナリオなし）、境界値分析（一覧のすべて）
# - **手順**:
#   1. --control vector で取得を始め、一覧が届くまで待つ
#   2. 間隔を 1 ms にしてすべての信号を選び、run 20 で 20 Hz になるまで待つ
# - **期待値**:
#   - 手順 2: 値の行は 1 ms ごとに抜けなく届く
#   - 三相の電流の和と電圧の和は 0（誤差 0.001 以内）。三相の電流から求めた大きさは、電流ベクトルの大きさと同じ（誤差 0.001 A 以内）
#   - ゲート・運転指令は 1、異常停止は 0。機械角は 0〜2π の中で変わる
#   - 電気角は 0〜2π の中で変わり、機械角の 2 倍（極対数）より、制御周期 1 回分（20 Hz で 0.013 rad）だけ遅れる（誤差 0.005 rad 以内）
# - **Verifies**: SPEC-TOOL-018 SPEC-TOOL-019
def test_watches_all_signals_of_built_sim_inv(sim_inv):
    args = ["--realtime", "--control", "vector", "--manual", "--duration", "0"]
    acq = Acquisition(ProcessSource([str(sim_inv), *args]), SampleBuffer())
    store = acq.variables
    acq.start()
    try:
        acq.request_variables()
        wait_until(acq, "一覧の受信", lambda _: bool(store.variables))
        names = tuple(v.name for v in store.variables)
        acq.send(commands.period(1))
        acq.send(commands.watch(names))
        wait_until(acq, "選択の返事", lambda _: store.selected == names)
        acq.send(commands.run(20))
        wait_until(acq, "20 Hz", lambda s: s.freq_hz == 20.0)
    finally:
        acq.stop()
    traces = store.traces(0.0, 60.0)
    steps = [round((b - a) * 1000) for a, b in itertools.pairwise(traces.time_s)]
    assert len(steps) > 300 and set(steps) == {1}
    current = [traces.column(n) for n in ("iu_a", "iv_a", "iw_a")]
    voltage = [traces.column(n) for n in ("vu_v", "vv_v", "vw_v")]
    assert abs(sum(current)).max() < 0.001 and abs(sum(voltage)).max() < 0.001
    size = (sum(i**2 for i in current) * 2 / 3) ** 0.5
    assert abs(size - traces.column("current_a")).max() < 0.001
    last = {n: traces.column(n)[-1] for n in names}
    assert (last["gate_on"], last["run_cmd"], last["fault"], last["state"]) == (1, 1, 0, 1)
    angle = traces.column("angle_rad")
    assert angle.min() >= 0.0 and 3.0 < angle.max() < 6.2832
    elec = traces.column("elec_angle_rad")
    assert elec.min() >= 0.0 and 6.0 < elec.max() < 6.2833
    lag = (2 * angle - elec + math.pi) % (2 * math.pi) - math.pi
    assert lag.min() > -0.001 and lag.max() < 20 * 2 * math.pi * 1e-4 + 0.005
    assert acq.stats().rejected <= 1  # 止めた瞬間に切れた行だけ


# SIT-TOOL-16 制御ブロック図の信号が、ビルド済みの sim_inv の一覧と一致する
#
# - **目的**: 図の中のどの信号を押しても、実物のシミュレータで波形を観測できることを確認する。
# - **技法**: システム統合テスト（実物の sim_inv の標準入出力）、同値分割（V/f 制御・ベクトル制御）
# - **手順**:
#   1. それぞれの制御方式で起動し、一覧が届くまで待って、図を選ぶ
# - **期待値**:
#   - 制御方式に合う図が選ばれ、図の信号はすべて一覧にある
# - **Verifies**: SPEC-TOOL-041
@pytest.mark.parametrize(("control", "title"), DIAGRAMS, ids=["vf", "vec"])
def test_diagram_signals_exist_in_built_sim_inv(sim_inv, control, title):
    args = ["--realtime", "--control", control, "--manual", "--duration", "0"]
    acq = Acquisition(ProcessSource([str(sim_inv), *args]), SampleBuffer())
    acq.start()
    try:
        acq.request_variables()
        wait_until(acq, "一覧の受信", lambda _: bool(acq.variables.variables))
    finally:
        acq.stop()
    names = frozenset(v.name for v in acq.variables.variables)
    diagram = diagram_for(names)
    assert diagram is not None and diagram.title == title
    assert {c.name for c in diagram.chips} <= names


# SIT-TOOL-18 ビルド済みの sim_inv の制御方式を、起動したまま切り替える
#
# - **目的**: 実物のシミュレータで、同じ接続のまま V/f 制御とベクトル制御を行き来できることを確認する。
# - **技法**: システム統合テスト（実物の sim_inv の標準入出力）、状態遷移（V/f 制御 → ベクトル制御 → V/f 制御）
# - **手順**:
#   1. V/f 制御で起動し、一覧が届いたらベクトル制御に切り替え、ベクトル制御の図に変わるまで待つ
#   2. q 軸電流の目標を選んで 10 Hz で運転し、値が届いたら、運転中に V/f 制御に切り替える
#   3. 止めてから V/f 制御に切り替え、V/f 制御の図に変わるまで待つ
# - **期待値**:
#   - 手順 1・3: 切り替わる（テンプレートを選ぶための、接続先の種類も変わる）。手順 2: 切り替えは断られる
#   - 波形の時刻は戻らず、捨てた行は、止めた瞬間に切れた 1 行まで
# - **Verifies**: SPEC-TOOL-042
def test_switches_control_of_built_sim_inv(sim_inv):
    args = ["--realtime", "--manual", "--duration", "0"]
    acq = Acquisition(ProcessSource([str(sim_inv), *args]), SampleBuffer())

    def title() -> str:
        diagram = diagram_for(frozenset(v.name for v in acq.variables.variables))
        return "" if diagram is None else diagram.title

    acq.start()
    try:
        acq.request_parameters()
        acq.request_variables()
        wait_until(acq, "V/f 制御の図", lambda _: title() == "V/f 制御")
        acq.send(commands.set_param("control_mode", 1.0))
        wait_until(acq, "ベクトル制御の図", lambda _: title() == "ベクトル制御")
        wait_until(acq, "ベクトル制御の接続先", lambda _: scenario_run.target_of(acq) == "vector")
        acq.send(commands.watch(["iq_ref_a"]))
        acq.send(commands.run(10))
        wait_state(acq, "RUN")
        wait_until(acq, "選んだ変数の受信", lambda _: len(acq.variables.traces(0, 1e9).time_s) > 5)
        acq.send(commands.set_param("control_mode", 0.0))
        wait_until(acq, "断る返事", lambda _: not acq.parameters.result("control_mode").ok)
        assert acq.parameters.control_mode == 1
        acq.send(commands.stop())
        wait_state(acq, "STOP")
        acq.send(commands.set_param("control_mode", 0.0))
        wait_until(acq, "V/f 制御の図", lambda _: title() == "V/f 制御")
        assert acq.variables.selected == ()
    finally:
        acq.stop()
    times = [s.time_s for s in acq.buffer.snapshot()]
    assert all(a < b for a, b in itertools.pairwise(times))
    assert acq.stats().rejected <= 1


# SIT-TOOL-03 ビルド済みの sim_inv の出力を読み込み、そのまま保存し直す
#
# - **目的**: 本物のシミュレータの CSV（標準シナリオ 2.5 s）を読み込んで再生でき、保存した CSV が元と一致することを確認する。
# - **技法**: システム統合テスト（実際の sim_inv のファイル形式）、往復
# - **手順**:
#   1. sim_inv を一括モードで実行し、標準出力を CSV ファイルにする
#   2. そのファイルを一括で再生し、バッファ全体を保存する
# - **期待値**:
#   - 251 件すべてを変換し、捨てた行はない
#   - 保存した CSV は sim_inv の出力と 1 バイトも変わらない
# - **Verifies**: SPEC-TOOL-011
def test_round_trips_built_sim_inv_output(sim_inv, tmp_path):
    out = subprocess.run([str(sim_inv)], capture_output=True, check=True, timeout=30).stdout
    src = tmp_path / "sim.csv"
    src.write_bytes(out)
    acq = replay(src)
    assert acq.stats() == AcquisitionStats(received=251, accepted=251, rejected=0, dropped=0)
    saved = tmp_path / "saved.csv"
    save_csv(acq.buffer.snapshot(), saved)
    assert saved.read_bytes() == out


class VirtualBoard:
    """実時間で動く仮想評価ボード（Renode）."""

    def __init__(self, renode: Path, firmware: Path) -> None:
        """空いているポートに UART をつなぎ、ボードの電源を入れる."""
        with (
            socket.create_server(("127.0.0.1", 0)) as s,
            socket.create_server(("127.0.0.1", 0)) as m,
        ):
            self.port, self.motor_port = s.getsockname()[1], m.getsockname()[1]
        board = os.environ.get("SIT_BOARD", "nucleo_g474re")  # ASP3 を使う版は nucleo_g474re_asp3
        resc = REPO_ROOT / "tools" / "virtual-board" / f"{board}.resc"
        script = (
            f"$bin=@{firmware}; include @{resc}; "
            # ツールは UART につながると窓口にもつなぐので、窓口を先に開く
            f'emulation CreateServerSocketTerminal {self.motor_port} "motor" false; '
            "connector Connect sysbus.tim1.motor motor; "
            f'emulation CreateServerSocketTerminal {self.port} "uart" false; '
            "connector Connect lpuart1 uart; start"
        )
        self._proc = subprocess.Popen(
            [str(renode), "--console", "--disable-gui", "-e", script],
            stdin=subprocess.PIPE,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            text=True,
        )

    def monitor(self, command: str) -> None:
        """Renode のモニタに入力する（モータの負荷を変えるなど、ファームウェアの外の操作）."""
        assert self._proc.stdin is not None
        self._proc.stdin.write(command + "\n")
        self._proc.stdin.flush()

    def connect(self) -> Acquisition:
        """UART の準備ができるのを待ち、実機と同じ取得元でつなぐ."""
        deadline = time.monotonic() + 60.0
        while True:
            motor = Acquisition(
                MotorSource(f"socket://127.0.0.1:{self.motor_port}"), SampleBuffer()
            )
            acq = Acquisition(
                SerialSource(f"socket://127.0.0.1:{self.port}"), SampleBuffer(), motor
            )
            try:
                acq.start()
                return acq
            except OSError:
                if self._proc.poll() is not None or time.monotonic() > deadline:
                    pytest.fail("仮想評価ボードにつながらない")
                time.sleep(0.3)

    def close(self) -> None:
        """自分で起動した Renode を終わらせる."""
        self._proc.terminate()
        try:
            self._proc.wait(10.0)
        except subprocess.TimeoutExpired:
            self._proc.kill()


@pytest.fixture
def board() -> Iterator[VirtualBoard]:
    """ファームウェアを動かした仮想評価ボード. 用意されていなければテストを飛ばす."""
    renode = Path(os.environ.get("SIT_RENODE", "renode"))
    firmware = Path(os.environ.get("SIT_FIRMWARE", "firmware.elf"))
    if not (renode.is_file() and firmware.is_file()):
        missing_peer(
            "board", "仮想評価ボードは tools/virtual-board の just test-integration で動かす"
        )
    b = VirtualBoard(renode, firmware)
    yield b
    b.close()


# SIT-TOOL-04 評価ボードの UART につなぎ、運転・過負荷・異常リセット・停止を観測して操作する
#
# - **目的**: 実機に書き込むのと同じファームウェアと、UART の両方向（CSV と指令）でつながることを確認する。
# - **技法**: システム統合テスト（仮想評価ボードの UART を TCP でつなぐ。それ以外は実機と同じ接続）
# - **前提**: 仮想評価ボードが実時間で動いている
# - **手順**:
#   1. つないで、STOP の行が届くまで待つ
#   2. run 20 を送り、20 Hz の RUN になるまで待つ
#   3. モータの軸を固定し、run 50 を送って FAULT になるまで待つ
#   4. 軸の固定を外し、reset を送って STOP、run 10 を送って RUN になるまで待つ
#   5. stop を送り、STOP になるまで待つ
# - **期待値**:
#   - 手順 1〜5: それぞれの状態の行が届く（計算機が遅いことがあるので 30 s まで待つ）
#   - 届いた時刻は増え続け、間隔はすべて制御周期の 0.01 s（行が欠けていない）
# - **Verifies**: SPEC-TOOL-006 SPEC-TOOL-009
def test_observes_and_controls_firmware(board):
    acq = board.connect()
    try:
        wait_state(acq, "STOP", 30.0)
        acq.send(commands.run(20))
        wait_until(acq, "20 Hz", lambda s: s.state == "RUN" and s.freq_hz == 20.0, 30.0)
        board.monitor("sysbus.tim1.motor Locked true")
        acq.send(commands.run(50))
        wait_state(acq, "FAULT", 30.0)
        board.monitor("sysbus.tim1.motor Locked false")
        acq.send(commands.reset())
        wait_state(acq, "STOP", 30.0)
        acq.send(commands.run(10))
        wait_state(acq, "RUN", 30.0)
        acq.send(commands.stop())
        wait_state(acq, "STOP", 30.0)
    finally:
        acq.stop()
    times = [s.time_s for s in acq.buffer.snapshot()]
    assert all(
        b - a == pytest.approx(0.01, abs=1e-6) for a, b in zip(times, times[1:], strict=False)
    )


# SIT-TOOL-05 評価ボードが指令を断っても、波形の受信を続ける
#
# - **目的**: ファームウェアが断った理由の行（CSV ではない）を、ツールが波形と取り違えないことを確認する。
# - **技法**: システム統合テスト（エラー推測。シミュレータだけの指令を評価ボードに送る）
# - **手順**:
#   1. STOP の行が届いたら load 5 を送り、捨てた行が増えるまで待つ
#   2. その後に届いた行を調べる
# - **期待値**:
#   - 手順 1: 理由の行を、変換できない行として数える
#   - 手順 2: 受信は続き、状態は STOP のまま
# - **Verifies**: SPEC-TOOL-006 SPEC-TOOL-007
def test_keeps_receiving_after_firmware_rejects_command(board):
    acq = board.connect()
    try:
        wait_state(acq, "STOP", 30.0)
        before = acq.stats().rejected
        acq.send(commands.load(5))
        wait_until(acq, "理由の行", lambda _: acq.stats().rejected > before, 30.0)
        last = acq.buffer.snapshot(1)[0].time_s
        wait_until(acq, "受信の継続", lambda s: s.time_s > last + 0.1, 30.0)
        assert acq.buffer.snapshot(1)[0].state == "STOP"
        assert acq.error is None
    finally:
        acq.stop()


# SIT-TOOL-09 評価ボードの変数を選び、設定値を変えて、波形で確かめる
#
# - **目的**: 調整用のファームウェアと、実機と同じ接続（UART）で、変数の選択と設定値の変更ができることを確認する。
# - **技法**: システム統合テスト（仮想評価ボードの UART を TCP でつなぐ）
# - **前提**: 調整用のファームウェア（nucleo_g474re_tune か nucleo_g474re_asp3_tune）が実時間で動いている
# - **手順**:
#   1. STOP の行が届いたら、変数と設定値の一覧を頼み、届くまで待つ
#   2. current_a・target_hz・run_cmd・oc_count を選び、過電流しきい値を 12 A、加減速レートを 100 Hz/s にする
#   3. run 50 で 50 Hz になるまで待ち、過電流しきい値を 15 A に戻す指令を送る
#   4. 軸を固定し、FAULT になるまで待つ
# - **期待値**:
#   - 手順 1: ディジタル信号・アナログ信号・変数の 19（選べるのは 4 個まで）と 5 つの設定値
#   - 手順 2: どちらも受け付けられ、変更の記録が 2 つ残る
#   - 手順 3: 加速の傾きは 100 Hz/s。しきい値は STOP のときだけという理由で断られ、12 A のまま
#   - 手順 4: 過電流の判定が続いた回数が増える（ASP3 を使う版は、10 ms の間に遮断まで進むので調べない）。波形の行は 0.01 s ごとに抜けなく届き、捨てた行はない
# - **Verifies**: SPEC-TOOL-022
def test_tunes_on_board(board):
    acq = board.connect()
    params, store = acq.parameters, acq.variables
    names = ("current_a", "target_hz", "run_cmd", "oc_count")
    try:
        wait_until(acq, "最初の行", lambda _: acq.can_query, 30.0)
        acq.request_variables()
        acq.request_parameters()
        wait_until(acq, "一覧の受信", lambda _: bool(store.variables and params.parameters), 30.0)
        assert len(store.variables) == 19 and store.limit == 4
        assert {v.kind for v in store.variables} == set(Kind)
        assert len(params.parameters) == 5
        acq.send(commands.watch(names))
        acq.send(commands.set_param("oc_threshold_a", 12.0))
        acq.send(commands.set_param("accel_rate_hz_s", 100.0))
        wait_until(acq, "設定値の返事", lambda _: len(params.changes) == 2, 30.0)
        assert store.selected == names
        acq.send(commands.run(50))
        wait_until(acq, "50 Hz", lambda s: s.freq_hz == 50.0, 30.0)
        acq.send(commands.set_param("oc_threshold_a", 15.0))
        wait_until(acq, "拒否", lambda _: not params.result("oc_threshold_a").ok, 30.0)
        assert "STOP のときだけ" in params.result("oc_threshold_a").text
        assert params.get("oc_threshold_a").value == 12.0
        board.monitor("sysbus.tim1.motor Locked true")
        wait_state(acq, "FAULT", 30.0)
    finally:
        acq.stop()
    samples = acq.buffer.snapshot()
    times = [s.time_s for s in samples]
    assert all(b - a == pytest.approx(0.01, abs=1e-6) for a, b in itertools.pairwise(times))
    ramp = [s.freq_hz for s in samples if s.state == "RUN" and 0.0 < s.freq_hz < 50.0]
    assert all(b - a == pytest.approx(1.0, abs=0.011) for a, b in itertools.pairwise(ramp))
    traces = store.traces(0.0, 1e6)
    assert traces.column("target_hz").max() == 50.0
    if "asp3" not in os.environ.get("SIT_BOARD", ""):
        assert traces.column("oc_count").max() >= 1.0
    assert acq.stats().rejected <= 1  # 止めた瞬間に切れた行だけ


# SIT-TOOL-10 FAULT の前後の電流を、評価ボードから 1 ms ごとに受け取る
#
# - **目的**: 実機と同じ接続（UART）で、波形を受け取りながら、1 ms ごとの記録も最後まで受け取れることを確認する。
# - **技法**: システム統合テスト（仮想評価ボードの UART を TCP でつなぐ）
# - **前提**: ASP3 を使う調整用のファームウェア（nucleo_g474re_asp3_tune）が実時間で動いている。ほかの版では飛ばす
# - **手順**:
#   1. 変数の一覧を頼み、記録ができる接続先と分かったら、記録を始める
#   2. run 50 で 50 Hz になったら、負荷トルクを 20 N·m にして、FAULT の記録が届くまで待つ
# - **期待値**:
#   - 記録は 500 行で、1 ms ごとに並び、0.01 s ごとの電流は波形の行と同じ
#   - FAULT の前の 4 行は、しきい値 15 A を超え、判定の回数が 1〜4
#   - 波形の行は 0.01 s ごとに抜けなく届き、捨てた行はない
# - **Verifies**: SPEC-TOOL-023
def test_receives_capture_on_board(board):
    if "asp3" not in os.environ.get("SIT_BOARD", ""):
        pytest.skip("1 ms ごとの記録は ASP3 を使う版だけ")
    acq = board.connect()
    store = acq.captures
    try:
        wait_until(acq, "最初の行", lambda _: acq.can_query, 30.0)
        acq.request_variables()
        wait_until(acq, "記録への対応", lambda _: store.supported, 30.0)
        acq.send(commands.capture("on"))
        wait_until(acq, "記録の開始", lambda _: store.enabled, 30.0)
        acq.send(commands.run(50))
        wait_until(acq, "50 Hz", lambda s: s.freq_hz == 50.0, 30.0)
        board.monitor("sysbus.tim1.motor LoadTorque 20")
        wait_state(acq, "FAULT", 30.0)
        wait_until(acq, "記録の受信", lambda _: store.latest is not None, 60.0)
    finally:
        acq.stop()
    capture = store.latest
    ms = [round(t * 1000) for t in capture.time_s]
    assert ms == list(range(ms[0], ms[0] + 500)) and capture.by_fault
    assert ms[400] == round(capture.trigger_s * 1000)
    assert list(capture.oc_count[396:401]) == [1, 2, 3, 4, 0]
    assert all(abs(a) > 14.99 for a in capture.current_a[396:400])
    samples = acq.buffer.snapshot()
    assert all(
        b.time_s - a.time_s == pytest.approx(0.01, abs=1e-6) for a, b in itertools.pairwise(samples)
    )
    current = {round(s.time_s * 1000): s.current_a for s in samples}
    common = [(a, current[k]) for k, a in zip(ms, capture.current_a, strict=True) if k in current]
    assert len(common) == 50 and all(a == pytest.approx(b, abs=0.0056) for a, b in common)
    assert acq.stats().rejected <= 1  # 止めた瞬間に切れた行だけ


# SIT-TOOL-11 仮想モータの負荷トルクを変え、波形で確かめる
#
# - **目的**: 波形を見ながら負荷を変えられ、誤った値では変わらず、保護が今までどおり働くことを確認する。
# - **技法**: システム統合テスト（仮想評価ボードの UART と、仮想モータの窓口を TCP でつなぐ）、境界値分析
# - **前提**: 仮想評価ボードが実時間で動いている（どのファームウェアでもよい）
# - **手順**:
#   1. 負荷トルクの値を頼む。run 50 で 50 Hz になるまで待つ
#   2. 負荷トルクを 5 N·m にする
#   3. 範囲の外（-0.1・30.1）、数でない値（NaN・5x）、知らない名前、知らない指令、長すぎる行を送る
#   4. 30 N·m にして、FAULT になるまで待つ
#   5. 評価ボードをリセットし、負荷トルクの値を頼む
# - **期待値**:
#   - 手順 1: 0 N·m、範囲は 0〜30 N·m
#   - 手順 2: 受け付けた時刻は波形の時刻と 0.1 s 以内で合い、電流の最大が 1 A より大きく増える。RUN のまま
#   - 手順 3: すべて断り、5 N·m のまま
#   - 手順 4: 過電流の保護が働いて FAULT になる
#   - 手順 5: 0 N·m に戻る
# - **Verifies**: SPEC-TOOL-025 SPEC-TOOL-026
def test_changes_load_with_firmware_on_board(board):
    acq = board.connect()
    motor = acq.motor
    params = motor.parameters

    def load(value: float) -> bool:
        """負荷トルクを頼み直し、決めた値かを返す."""
        motor.request_parameters()
        time.sleep(0.1)
        param = params.get("load_nm")
        return param is not None and param.value == value

    def peak_after(time_s: float) -> float:
        """指定した時刻の後の電流の最大."""
        return max(abs(s.current_a) for s in acq.buffer.snapshot() if s.time_s >= time_s)

    try:
        assert motor.error is None
        wait_until(acq, "負荷トルク", lambda _: load(0.0), 30.0)
        param = params.get("load_nm")
        assert (param.minimum, param.maximum, param.unit) == (0.0, 30.0, "N·m")
        acq.send(commands.run(50))
        wait_until(acq, "50 Hz", lambda s: s.freq_hz == 50.0, 30.0)
        settled = acq.buffer.snapshot(1)[0].time_s + 0.3
        wait_until(acq, "安定", lambda s: s.time_s > settled + 0.3, 30.0)
        before = peak_after(settled)

        motor.send(commands.set_param("load_nm", 5.0))
        wait_until(acq, "負荷の返事", lambda _: len(params.changes) == 1, 30.0)
        changed = params.changes[0].time_s
        assert abs(acq.buffer.snapshot(1)[0].time_s - changed) < 0.1
        wait_until(acq, "負荷の反映", lambda s: s.time_s > changed + 1.0, 30.0)
        assert acq.buffer.snapshot(1)[0].state == "RUN"
        assert peak_after(changed + 0.5) > before + 1.0

        for text in ("-0.1", "30.1", "NaN", "5x"):
            motor.send(f"set load_nm {text}")
            wait_until(acq, text, lambda _, t=text: text_of(params).endswith(t), 30.0)
            assert not params.result("load_nm").ok
        for line in ("set speed 1", "quit", "set load_nm " + "1" * 100):
            motor.send(line)
        wait_until(acq, "変わらない", lambda _: load(5.0), 30.0)
        assert len(params.changes) == 1

        motor.send(commands.set_param("load_nm", 30.0))
        wait_state(acq, "FAULT", 30.0)
        board.monitor("machine Reset")
        wait_until(acq, "リセット", lambda _: load(0.0), 30.0)
    finally:
        acq.stop()


def text_of(params: ParameterStore, name: str = "load_nm") -> str:
    """仮想モータの条件の、最後の結果の文."""
    result = params.result(name)
    return "" if result is None else result.text


# SIT-TOOL-12 ノイズ・センサのずれ・直流電圧を、決めた時間だけ変える
#
# - **目的**: 外乱が電流の波形に現れ、決めた時間で元に戻り、保護が今までどおり働くことを確認する。
# - **技法**: システム統合テスト（仮想評価ボードの UART と、仮想モータの窓口を TCP でつなぐ）、境界値分析
# - **前提**: 仮想評価ボードが実時間で動いている（どのファームウェアでもよい）
# - **手順**:
#   1. 停止中に、ノイズ 3 A を 0.5 s、センサのずれ -4 A を 0.5 s の順に起こす
#   2. 範囲の外の値（20.1 A・-20.1 A・401 V・故障の 0.5 と 2）と時間（0・61・x）を送る
#   3. 50 Hz で運転し、直流電圧を 160 V に 1 s だけ下げる
#   4. 停止し、直流電圧を 300 V に変えてから、センサのずれ 16 A を 0.5 s 起こし、評価ボードをリセットする
# - **期待値**:
#   - 手順 1: ノイズの間の電流は毎回変わり、6 A 以下（W 相は U 相と V 相から計算するので、最大 2 倍）。ずれの間は 4 A。どちらも 0.5 s（1 ms 以内）で元に戻り、電流は 0 A になる
#   - 手順 2: すべて断り、値は変わらない
#   - 手順 3: 運転を続けたまま、1 s で 320 V に戻る
#   - 手順 4: FAULT になる。リセットすると直流電圧は 320 V、ずれは 0 A に戻る
# - **Verifies**: SPEC-TOOL-026 SPEC-TOOL-027 SPEC-TOOL-028 SPEC-TOOL-035
def test_disturbs_motor_with_firmware_on_board(board):
    acq = board.connect()
    motor = acq.motor
    params = motor.parameters

    def pulse(name: str, value: float, seconds: float) -> tuple[float, float]:
        """決めた時間だけ変えて戻るまで待ち、変えた時刻と戻った時刻を返す."""
        count = len(params.changes)
        motor.send(commands.set_param(name, value, seconds))
        wait_until(acq, f"{name} の戻り", lambda _: len(params.changes) == count + 2, 30.0)
        start, end = params.changes[-2:]
        assert start.after == value and end.after == start.before
        assert end.time_s - start.time_s == pytest.approx(seconds, abs=0.0021)
        wait_until(acq, "戻った後の行", lambda s: s.time_s > end.time_s + 0.2, 30.0)
        return start.time_s, end.time_s

    def currents(low: float, high: float) -> list[float]:
        """時刻の範囲の電流（時刻の数え始めの違いの分、両端を 0.05 s 除く）."""
        rows = acq.buffer.snapshot()
        return [s.current_a for s in rows if low + 0.05 < s.time_s < high - 0.05]

    try:
        motor.request_parameters()
        wait_until(acq, "条件の一覧", lambda _: params.get("dc_v") is not None, 30.0)
        wait_until(acq, "停止", lambda s: s.state == "STOP", 30.0)
        values = {p.name: p.value for p in params.parameters}
        faults = dict.fromkeys(("locked", "shorted", "trip_wire_off", "adc_stuck"), 0.0)
        assert values == {
            "load_nm": 0.0,
            "noise_a": 0.0,
            "offset_a": 0.0,
            "dc_v": 320.0,
            **faults,
        }

        start, end = pulse("noise_a", 3.0, 0.5)
        noise = currents(start, end)
        assert len(set(noise)) > 20 and 1.5 < max(map(abs, noise)) <= 6.05
        start, end = pulse("offset_a", -4.0, 0.5)
        assert all(abs(a) == pytest.approx(4.0, abs=0.05) for a in currents(start, end))
        assert all(abs(a) < 0.05 for a in currents(end, end + 0.2))

        count = len(params.changes)
        for name, text in (
            ("noise_a", "20.1"),
            ("offset_a", "-20.1"),
            ("dc_v", "401"),
            ("locked", "0.5"),
            ("adc_stuck", "2"),
            ("dc_v", "100 for 0"),
            ("dc_v", "100 for 61"),
            ("dc_v", "100 for x"),
        ):
            motor.send(f"set {name} {text}")
            end_of = text.split()[-1]
            wait_until(
                acq, text, lambda _, n=name, t=end_of: text_of(params, n).endswith(f": {t}"), 30.0
            )
        assert len(params.changes) == count

        acq.send(commands.run(50))
        wait_until(acq, "50 Hz", lambda s: s.freq_hz == 50.0, 30.0)
        start, end = pulse("dc_v", 160.0, 1.0)
        assert all(s.state == "RUN" for s in acq.buffer.snapshot() if s.time_s > start)

        acq.send(commands.stop())
        wait_state(acq, "STOP", 30.0)
        motor.send(commands.set_param("dc_v", 300.0))
        motor.send(commands.set_param("offset_a", 16.0, 0.5))
        wait_state(acq, "FAULT", 30.0)
        board.monitor("machine Reset")

        def is_reset(_: Sample) -> bool:
            motor.request_parameters()
            time.sleep(0.1)
            return params.get("dc_v").value == 320.0 and params.get("offset_a").value == 0.0

        wait_until(acq, "リセット", is_reset, 30.0)
    finally:
        acq.stop()


# SIT-TOOL-13 例のシナリオを、仮想評価ボードで実行する
#
# - **目的**: 図に描いたとおりに負荷と外乱が起き、合否が正しく決まることを確認する。
# - **技法**: システム統合テスト（仮想評価ボードの UART と、仮想モータの窓口を TCP でつなぐ）、状態遷移テスト
# - **前提**: 仮想評価ボードが実時間で動いている（どのファームウェアでもよい）
# - **手順**:
#   1. 外乱の例（disturbance.mmd）を実行する
#   2. 過負荷の例（overload.mmd）の、負荷 20 N·m を 6 N·m に書き換えて実行する
#   3. 停止したら、過負荷の例をそのまま実行する
#   4. 異常リセットし、起動して止めるテンプレート（start_stop.mmd）と、負荷トルクを段階的に上げるテンプレート（board_load_ramp_trip.mmd）を実行する
# - **期待値**:
#   - 手順 1: 合格。ノイズ・センサのずれ・電圧の低下が 1 回ずつ起き、元に戻る
#   - 手順 2: 止まらないので不合格
#   - 手順 3: 合格。負荷を変えた時刻と段階に入った時刻の差は 0.1 s 以内
#   - 手順 4: 合格
#   - どれも、終わった後の条件は起動したときの値に戻る
# - **Verifies**: SPEC-TOOL-030 SPEC-TOOL-031 SPEC-TOOL-051
def test_runs_scenarios_with_firmware_on_board(board):
    folder = Path(__file__).resolve().parents[1] / "scenarios"
    acq = board.connect()
    params = acq.motor.parameters

    def execute(scenario) -> scenario_run.Progress:
        """停止してから実行し、条件が元に戻ったことを確かめる."""
        wait_until(acq, "停止", lambda s: s.state == "STOP", 30.0)
        progress = ScenarioRunner(scenario, acq).run()

        def is_restored(_: Sample) -> bool:
            acq.motor.request_parameters()
            time.sleep(0.1)
            return all(p.value == params.default(p.name) for p in params.parameters)

        wait_until(acq, "条件の戻り", is_restored, 30.0)
        return progress

    try:
        progress = execute(load(folder / "disturbance.mmd"))
        assert progress.outcome is Outcome.PASSED, progress
        for name, value in (("noise_a", 2.0), ("offset_a", 3.0), ("dc_v", 280.0)):
            first = [c for c in params.changes if c.name == name][:2]
            assert first[0].after == value and first[1].after == params.default(name)

        text = (folder / "overload.mmd").read_text(encoding="utf-8")
        progress = execute(parse(text.replace("load_nm = 20", "load_nm = 6")))
        assert progress.outcome is Outcome.FAILED and progress.steps[-2].stage == "過負荷", progress

        progress = execute(load(folder / "overload.mmd"))
        assert progress.outcome is Outcome.PASSED, progress
        changed = next(c.time_s for c in params.changes if c.after == 20.0)
        entered = next(s.time_s for s in progress.steps if s.stage == "過負荷")
        assert abs(changed - entered) < 0.1

        time.sleep(1.0)  # モータが止まってから始める
        acq.send(commands.reset())
        for name in ("start_stop", "board_load_ramp_trip"):
            progress = execute(load(folder / f"{name}.mmd"))
            assert progress.outcome is Outcome.PASSED, (name, progress)
    finally:
        acq.stop()


# SIT-TOOL-14 故障の例のシナリオを、仮想評価ボードで実行する
#
# - **目的**: 故障をシナリオから起こして、保護と復帰を確かめられることを確認する。
# - **技法**: システム統合テスト（仮想評価ボードの UART と、仮想モータの窓口を TCP でつなぐ）、状態遷移テスト
# - **前提**: 仮想評価ボードが実時間で動いている（どのファームウェアでもよい）
# - **手順**:
#   1. 短絡の例（short_circuit.mmd）を実行する
#   2. 停止したら、電流を測れない故障の例（sensor_failure.mmd）を実行する
#   3. 異常リセットし、遮断信号の配線を外す
# - **期待値**:
#   - 手順 1・2: 合格。故障は 1 回ずつ起き、0 に戻る
#   - 手順 3: FAULT になる。配線を戻して異常リセットすると STOP になる
# - **Verifies**: SPEC-TOOL-030 SPEC-TOOL-035
def test_injects_faults_with_firmware_on_board(board):
    folder = Path(__file__).resolve().parents[1] / "scenarios"
    acq = board.connect()
    params = acq.motor.parameters
    try:
        for name, faults in (
            ("short_circuit", ("shorted", "locked")),
            ("sensor_failure", ("adc_stuck",)),
        ):
            wait_until(acq, "停止", lambda s: s.state == "STOP", 30.0)
            progress = ScenarioRunner(load(folder / f"{name}.mmd"), acq).run()
            assert progress.outcome is Outcome.PASSED, progress
            for fault in faults:
                assert [c.after for c in params.changes if c.name == fault][:2] == [1.0, 0.0]
        acq.send(commands.reset())
        wait_state(acq, "STOP", 30.0)
        acq.motor.send(commands.set_param("trip_wire_off", 1.0))
        wait_state(acq, "FAULT", 30.0)
        acq.motor.send(commands.set_param("trip_wire_off", 0.0))
        wait_until(acq, "配線の戻り", lambda _: params.get("trip_wire_off").value == 0.0, 30.0)
        acq.send(commands.reset())
        wait_state(acq, "STOP", 30.0)
    finally:
        acq.stop()
