"""テスト共通の部品: 擬似シミュレータのコマンドと、ビルド済み sim_inv の場所."""

from __future__ import annotations

import os
import sys
from pathlib import Path
from typing import NoReturn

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


def built_sim_inv(version: str) -> Path | None:
    """ビルド済みの sim_inv（version は c か rs）. なければ None."""
    exe = ".exe" if os.name == "nt" else ""
    candidates = {
        "c": ["embedded-inverter-blueprint-c/build/bin"],
        "rs": [
            "embedded-inverter-blueprint-rs/target/debug",
            "embedded-inverter-blueprint-rs/target/release",
        ],
    }[version]
    paths = (REPO_ROOT / folder / f"sim_inv{exe}" for folder in candidates)
    return next((p for p in paths if p.is_file()), None)


def missing_peer(name: str, why: str) -> NoReturn:
    """つなぐ相手がないテストを飛ばす. 環境変数 SIT_REQUIRED に名前があれば失敗にする（CI での飛ばし忘れを防ぐ）."""
    if name in os.environ.get("SIT_REQUIRED", "").split(","):
        pytest.fail(f"SIT_REQUIRED にあるのに用意されていない: {name}（{why}）")
    pytest.skip(why)


@pytest.fixture(params=["c", "rs"])
def sim_inv(request: pytest.FixtureRequest) -> Path:
    """ビルド済みの sim_inv のパス（C 版と Rust 版で 1 回ずつ）. なければテストを飛ばす."""
    path = built_sim_inv(request.param)
    if path is None:
        build = {"c": "C 版の just build", "rs": "Rust 版の cargo build"}[request.param]
        missing_peer(request.param, f"sim_inv がビルドされていない（{build}）")
    return path
