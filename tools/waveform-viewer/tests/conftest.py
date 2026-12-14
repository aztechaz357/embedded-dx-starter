"""テスト共通の部品: 擬似シミュレータのコマンドと、ビルド済み sim_inv の場所."""

from __future__ import annotations

import os
import sys
from pathlib import Path

import pytest

#: リポジトリのルート
REPO_ROOT = Path(__file__).resolve().parents[3]


def fake_sim(lines: list[str], period_s: float = 0.0, forever: bool = False) -> list[str]:
    """行を出力する擬似シミュレータのコマンドを作る（Python の 1 行スクリプト）.

    Args:
        lines: 出力する行
        period_s: 行と行の間隔 [s]
        forever: True なら出力し終えた後も終了しない（停止のテスト用）

    Returns:
        ProcessSource に渡すコマンド

    """
    code = (
        "import sys, time\n"
        f"for l in {lines!r}:\n"
        "    print(l, flush=True)\n"
        f"    time.sleep({period_s})\n"
        f"while {forever}:\n"
        "    time.sleep(0.05)\n"
    )
    return [sys.executable, "-c", code]


def built_sim_inv() -> Path | None:
    """ビルド済みの sim_inv（C 版 → Rust 版の順に探す）. なければ None."""
    exe = ".exe" if os.name == "nt" else ""
    candidates = [
        REPO_ROOT / "embedded-inverter-blueprint-c" / "build" / "bin" / f"sim_inv{exe}",
        REPO_ROOT / "embedded-inverter-blueprint-rs" / "target" / "debug" / f"sim_inv{exe}",
        REPO_ROOT / "embedded-inverter-blueprint-rs" / "target" / "release" / f"sim_inv{exe}",
    ]
    return next((p for p in candidates if p.is_file()), None)


@pytest.fixture
def sim_inv() -> Path:
    """ビルド済みの sim_inv のパス. なければテストを飛ばす."""
    path = built_sim_inv()
    if path is None:
        pytest.skip("sim_inv がビルドされていない（C 版の just build か Rust 版の cargo build）")
    return path
