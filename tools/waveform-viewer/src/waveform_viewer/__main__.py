"""コマンドライン: 接続先を起動オプションで選んで取得する（SPEC-TOOL-006）.

波形の描画（#48）ができるまでは、受信した件数と最新のサンプルを 1 秒ごとに表示する。

例::

    uv run waveform-viewer --sim ../../embedded-inverter-blueprint-c/build/bin/sim_inv
    uv run waveform-viewer --serial COM3 --baud 115200
    uv run waveform-viewer --udp 50000
"""

from __future__ import annotations

import argparse
import sys
from collections.abc import Sequence

from waveform_viewer.acquisition import Acquisition
from waveform_viewer.buffer import SampleBuffer
from waveform_viewer.sources import (
    DEFAULT_BAUD,
    DEFAULT_UDP_PORT,
    ProcessSource,
    SerialSource,
    Source,
    UdpSource,
)


def build_parser() -> argparse.ArgumentParser:
    """起動オプションの定義を作る.

    Returns:
        引数パーサ（接続先は ``--sim`` / ``--serial`` / ``--udp`` のどれか 1 つ）

    """
    p = argparse.ArgumentParser(
        prog="waveform-viewer", description="インバータの波形をリアルタイムに受信する"
    )
    g = p.add_mutually_exclusive_group(required=True)
    g.add_argument("--sim", metavar="SIM_INV", help="シミュレータを --realtime で起動して読む")
    g.add_argument("--serial", metavar="PORT", help="UART のポート（COM3、/dev/ttyACM0 など）")
    g.add_argument(
        "--udp", metavar="PORT", type=int, nargs="?", const=DEFAULT_UDP_PORT, help="UDP で受ける"
    )
    p.add_argument("--baud", type=int, default=DEFAULT_BAUD, help="UART の通信速度 [bps]")
    p.add_argument(
        "--duration",
        type=float,
        default=0.0,
        help="シミュレータの実行時間 [s]（0 は止めるまで。--sim のとき）",
    )
    return p


# @trace SPEC-TOOL-006
def make_source(args: argparse.Namespace) -> Source:
    """起動オプションから取得元を作る.

    Args:
        args: :func:`build_parser` で解析した起動オプション

    Returns:
        取得元（まだ開いていない）

    """
    if args.sim:
        return ProcessSource([args.sim, "--realtime", "--duration", str(args.duration)])
    if args.serial:
        return SerialSource(args.serial, args.baud)
    return UdpSource(args.udp)


def main(argv: Sequence[str] | None = None) -> int:
    """接続先から受信し、1 秒ごとに件数と最新のサンプルを表示する.

    Args:
        argv: 起動オプション（``None`` ならコマンドラインから読む）

    Returns:
        終了コード（0: 正常 / 1: 取得中の異常）

    """
    args = build_parser().parse_args(argv)
    acq = Acquisition(make_source(args), SampleBuffer())
    print(f"connecting: {acq.source.describe()}  (Ctrl+C で終了)", file=sys.stderr)
    acq.start()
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
