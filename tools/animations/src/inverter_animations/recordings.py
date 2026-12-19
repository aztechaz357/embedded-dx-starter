"""アニメーションの元データ（data/*.csv）を sim_inv で作り直す.

使い方: ``uv run python -m inverter_animations.recordings``（sim_inv をビルドしてから）
"""

from __future__ import annotations

import os
import subprocess
from pathlib import Path

from inverter_animations.waveform import DATA_DIR, REPO_ROOT

#: 記録の名前と、sim_inv に渡すオプション
RECORDINGS: dict[str, list[str]] = {
    "vf-overload": [],
    "vf-momentary": ["--commands", str(DATA_DIR / "vf-momentary.txt")],
    "vector-load-step": ["--control", "vector"],
}


def find_sim_inv() -> Path | None:
    """ビルド済みの sim_inv（C 版を先に探す. 出力は Rust 版も同じ）. なければ None."""
    exe = "sim_inv.exe" if os.name == "nt" else "sim_inv"
    folders = [
        "embedded-inverter-blueprint-c/build/bin",
        "embedded-inverter-blueprint-rs/target/release",
        "embedded-inverter-blueprint-rs/target/debug",
    ]
    return next((p for f in folders if (p := REPO_ROOT / f / exe).is_file()), None)


def run_recording(exe: Path, name: str) -> str:
    """sim_inv を動かし、記録の CSV を返す."""
    result = subprocess.run(
        [str(exe), *RECORDINGS[name]], capture_output=True, text=True, encoding="utf-8", check=True
    )
    return result.stdout


def main() -> None:
    """すべての記録を作り直す."""
    exe = find_sim_inv()
    if exe is None:
        raise SystemExit("sim_inv がない。C 版の just build か Rust 版の cargo build を先に行う")
    for name in RECORDINGS:
        path = DATA_DIR / f"{name}.csv"
        path.write_text(run_recording(exe, name), encoding="utf-8", newline="\n")
        print(path)


if __name__ == "__main__":
    main()
