"""コマンドライン: 接続先（または再生する記録）を起動オプションで選び、波形の画面を開く（SPEC-TOOL-006、SPEC-TOOL-011）.

``--headless`` を付けると画面を開かず、受信した件数と最新のサンプルを 1 秒ごとに表示する。

例::

    uv run waveform-viewer --sim ../../embedded-inverter-blueprint-c/build/bin/sim_inv
    uv run waveform-viewer --serial COM3 --baud 115200
    uv run waveform-viewer --udp 50000
    uv run waveform-viewer --file waveform.csv --speed 0
    uv run waveform-viewer --sim ../../embedded-inverter-blueprint-c/build/bin/sim_inv --headless
"""

from __future__ import annotations

import argparse
import os
import sys
from collections.abc import Sequence

from waveform_viewer.acquisition import Acquisition
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.display import DEFAULT_WINDOW_S, DisplayController
from waveform_viewer.recording import DEFAULT_REPLAY_SPEED, FileSource
from waveform_viewer.scenario import Scenario, ScenarioError, load
from waveform_viewer.scenario_run import Outcome, ScenarioRunner
from waveform_viewer.sources import (
    BOARD_MOTOR_PORT,
    BOARD_UART_PORT,
    DEFAULT_BAUD,
    DEFAULT_UDP_PORT,
    MotorSource,
    ProcessSource,
    SerialSource,
    Source,
    UdpSource,
)
from waveform_viewer.templates import find, templates


def build_parser() -> argparse.ArgumentParser:
    """起動オプションの定義を作る.

    Returns:
        引数パーサ（接続先は ``--sim`` / ``--serial`` / ``--virtual-board`` / ``--udp`` / ``--file`` のどれか 1 つ）

    """
    p = argparse.ArgumentParser(
        prog="waveform-viewer", description="インバータの波形をリアルタイムに受信する"
    )
    g = p.add_mutually_exclusive_group(required=True)
    g.add_argument("--sim", metavar="SIM_INV", help="シミュレータを --realtime で起動して読む")
    g.add_argument("--serial", metavar="PORT", help="UART のポート（COM3、/dev/ttyACM0 など）")
    g.add_argument(
        "--virtual-board",
        metavar="HOST",
        nargs="?",
        const="localhost",
        help="仮想評価ボードにつなぐ（UART と、負荷トルクを変える窓口）",
    )
    g.add_argument(
        "--udp", metavar="PORT", type=int, nargs="?", const=DEFAULT_UDP_PORT, help="UDP で受ける"
    )
    g.add_argument(
        "--file", metavar="CSV", help="保存した記録や sim_inv の出力（CSV）を読み込んで再生する"
    )
    p.add_argument("--baud", type=int, default=DEFAULT_BAUD, help="UART の通信速度 [bps]")
    p.add_argument(
        "--duration",
        type=float,
        default=0.0,
        help="シミュレータの実行時間 [s]（0 は止めるまで。--sim のとき）",
    )
    p.add_argument(
        "--manual",
        action="store_true",
        help="シミュレータを標準シナリオなしで起動し、操作パネルの指令だけで動かす（--sim のとき）",
    )
    p.add_argument(
        "--control",
        choices=("vf", "vector"),
        default="vf",
        help="シミュレータの制御方式（vf: V/f 制御、vector: ベクトル制御。--sim のとき）",
    )
    p.add_argument(
        "--speed",
        type=_speed,
        default=DEFAULT_REPLAY_SPEED,
        help="記録の再生の速さ（実時間の倍率。0 は一度に読み込む。--file と画面の読み込みで使う）",
    )
    p.add_argument(
        "--window", type=float, default=DEFAULT_WINDOW_S, help="表示する時間幅 [s]（1〜60）"
    )
    p.add_argument("--no-trigger", action="store_true", help="FAULT への遷移で波形を止めない")
    p.add_argument(
        "--scenario",
        metavar="FILE",
        help="テストシナリオ（UML の状態遷移図）のファイルか、テンプレートの名前（"
        + "・".join(t.name for t in templates())
        + "）を開く（--virtual-board か --sim のとき。シミュレータは --manual で起動する。--headless なら 1 回実行して合否を返す）",
    )
    p.add_argument(
        "--headless", action="store_true", help="画面を開かず、件数を 1 秒ごとに表示する"
    )
    return p


def _speed(text: str) -> float:
    """--speed の値を読む（0 以上の数）.

    Args:
        text: 起動オプションの文字列

    Returns:
        再生の速さ

    Raises:
        argparse.ArgumentTypeError: 数でないか、負のとき

    """
    try:
        value = float(text)
    except ValueError:
        raise argparse.ArgumentTypeError(f"数ではありません: {text}") from None
    if not value >= 0:  # NaN も弾く
        raise argparse.ArgumentTypeError(f"0 以上にしてください: {text}")
    return value


# @trace SPEC-TOOL-006 SPEC-TOOL-011 SPEC-TOOL-021 SPEC-TOOL-050
def make_source(args: argparse.Namespace) -> Source:
    """起動オプションから取得元を作る.

    Args:
        args: :func:`build_parser` で解析した起動オプション

    Returns:
        取得元（まだ開いていない）

    """
    if args.sim:
        command = [args.sim, "--realtime", "--duration", str(args.duration)]
        if args.control != "vf":
            command += ["--control", args.control]
        manual = args.manual or args.scenario is not None
        if manual:
            command.append("--manual")
        source = ProcessSource(command)
        source.scripted = not manual
        return source
    if args.serial:
        return SerialSource(args.serial, args.baud)
    if args.virtual_board:
        return SerialSource(f"socket://{args.virtual_board}:{BOARD_UART_PORT}")
    if args.file:
        return FileSource(args.file, args.speed)
    return UdpSource(args.udp)


# @trace SPEC-TOOL-025 SPEC-TOOL-026
def make_motor(args: argparse.Namespace) -> Acquisition | None:
    """仮想モータとの接続を作る.

    Args:
        args: :func:`build_parser` で解析した起動オプション

    Returns:
        接続（まだ開いていない）。仮想評価ボードでなければ None

    """
    if not args.virtual_board:
        return None
    source = MotorSource(f"socket://{args.virtual_board}:{BOARD_MOTOR_PORT}")
    return Acquisition(source, SampleBuffer(capacity=1))


def _tolerate_console_encoding() -> None:
    """日本語を表せない文字コード（英語版 Windows の cp1252 など）の出力でも落ちないようにする.

    文字コードは変えずに、表せない文字だけを ``?`` に置き換える（日本語版 Windows の cp932 や UTF-8 ではそのまま出る）。
    """
    for stream in (sys.stdout, sys.stderr):
        reconfigure = getattr(stream, "reconfigure", None)
        if reconfigure is not None:
            reconfigure(errors="replace")


# @trace SPEC-TOOL-013
def main(argv: Sequence[str] | None = None) -> int:
    """接続先から受信し、波形の画面を開く（``--headless`` なら件数を表示する）.

    Args:
        argv: 起動オプション（``None`` ならコマンドラインから読む）

    Returns:
        終了コード（0: 正常か合格 / 1: 取得中の異常か不合格 / 2: 起動オプションかシナリオの誤り）

    """
    _tolerate_console_encoding()
    parser = build_parser()
    args = parser.parse_args(argv)
    if args.file and not os.path.isfile(args.file):
        parser.error(f"記録のファイルがありません: {args.file}")
    scenario = None
    if args.scenario:
        if not (args.virtual_board or args.sim):
            parser.error("--scenario は、--virtual-board か --sim と一緒に使います")
        args.scenario = str(find(args.scenario))
        try:
            scenario = load(args.scenario)
        except ScenarioError as e:
            parser.error(f"シナリオを読めません: {args.scenario}\n{e}")
    acq = Acquisition(make_source(args), SampleBuffer(), make_motor(args))
    if not args.headless:
        from waveform_viewer.gui import run_gui  # Qt は画面を開くときだけ読み込む

        controller = DisplayController(acq.buffer, window_s=args.window)
        controller.trigger_enabled = not args.no_trigger
        return run_gui(acq, controller, args.speed, args.scenario)
    if scenario is not None:
        return run_scenario(acq, scenario)
    return run_headless(acq)


# @trace SPEC-TOOL-032
def run_scenario(acq: Acquisition, scenario: Scenario) -> int:
    """画面を開かずにシナリオを 1 回実行し、段階と結果を表示する.

    Args:
        acq: 仮想評価ボードかシミュレータにつなぐ取得スレッド（まだ始めていないもの）
        scenario: 実行するシナリオ

    Returns:
        終了コード（0: 合格 / 1: 不合格か中止か実行できない）

    """
    try:
        acq.start()
    except OSError as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    runner = ScenarioRunner(scenario, acq)
    shown = 0
    try:
        runner.start()
        while True:
            running = runner.running
            progress = runner.progress
            for step in progress.steps[shown:]:
                print(f"{step.time_s:8.3f} s  {step.stage}（{step.label}）", flush=True)
            shown = len(progress.steps)
            if not running:
                break
            runner.join(0.1)
    except KeyboardInterrupt:
        runner.abort()
        progress = runner.progress
    finally:
        acq.stop()
    if progress.message:
        print(progress.message, file=sys.stderr)
    print(f"結果: {progress.outcome.value}")
    return 0 if progress.outcome is Outcome.PASSED else 1


def run_headless(acq: Acquisition) -> int:
    """画面を開かずに受信し、1 秒ごとに件数と最新のサンプルを表示する.

    Args:
        acq: 取得スレッド（まだ始めていないもの）

    Returns:
        終了コード（0: 正常 / 1: 取得中の異常）

    """
    print(f"connecting: {acq.source.describe()}  (Ctrl+C で終了)", file=sys.stderr)
    try:
        acq.start()
    except OSError as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    try:
        while acq.running:
            acq.join(1.0)
            st = acq.stats()
            last = acq.buffer.snapshot(1)
            latest = last[0].to_csv() if last else "-"
            print(
                f"received={st.received} accepted={st.accepted} rejected={st.rejected} "
                f"dropped={st.dropped} latest={latest}",
                file=sys.stderr,
            )
    except KeyboardInterrupt:
        pass
    finally:
        acq.stop()
    if acq.error is not None:
        print(f"error: {acq.error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
