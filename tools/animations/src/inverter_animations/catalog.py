"""アニメーションの一覧. ここに足すと、書き出し・公開ページ・テストの対象になる."""

from __future__ import annotations

import importlib
from dataclasses import dataclass


@dataclass(frozen=True)
class Entry:
    """1 本のアニメーション."""

    module: str
    scene: str
    title: str
    summary: str

    def load(self) -> type:
        """シーンのクラスを読み込む（Manim の読み込みは遅いので、使うときまで待つ）."""
        module = importlib.import_module(f"inverter_animations.scenes.{self.module}")
        return getattr(module, self.scene)


CATALOG: dict[str, Entry] = {
    "control-cycle": Entry(
        "control_cycle",
        "ControlCycle",
        "10 ms ごとに何をしているか",
        "1 回の制御周期（app_tick）で、電流の計測から電圧の出力まで、値が 4 つの層を渡る順番。"
        "リアルタイム OS（ASP3）を使う版は、同じ処理を 1 ms・5 ms・10 ms に分ける",
    ),
    "vf-overload": Entry(
        "vf_overload",
        "VfOverload",
        "運転から異常停止まで（V/f 制御）",
        "加速・定速・負荷の急変・過電流による遮断を、モータの絵と波形で",
    ),
    "overcurrent-filter": Entry(
        "overcurrent_filter",
        "OvercurrentFilter",
        "一瞬の過電流では止めない",
        "15 A 超えが 2 周期で終わる場合と、3 周期続く場合の比較。"
        "リアルタイム OS（ASP3）を使う版は、1 ms ごとに判定し、5 回続いたら止める",
    ),
    "vector-control": Entry(
        "vector_control",
        "VectorControl",
        "ベクトル制御：回る電流を、止めて見る",
        "三相の電流を回転する座標で見ると一定になることと、負荷が増えたときの速度制御",
    ),
}
