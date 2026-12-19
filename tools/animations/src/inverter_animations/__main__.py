"""アニメーションを MP4 に書き出すコマンド（render-animations）."""

from __future__ import annotations

import argparse
import html
import os
import shutil
from collections.abc import Sequence
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from inverter_animations.catalog import CATALOG
from inverter_animations.waveform import TOOL_ROOT

#: 画質の名前と、Manim の設定名（480p15・720p30・1080p60）
QUALITIES = {"low": "low_quality", "medium": "medium_quality", "high": "high_quality"}


def render(name: str, quality: str, out: Path) -> Path:
    """1 本を書き出し、MP4 のパスを返す."""
    from manim import tempconfig

    settings = {
        "quality": QUALITIES[quality],
        "media_dir": str(out / ".work" / name),
        "progress_bar": "none",
        "verbosity": "WARNING",
    }
    with tempconfig(settings):
        scene = CATALOG[name].load()()
        scene.render()
        movie = Path(scene.renderer.file_writer.movie_file_path)
    target = out / f"{name}.mp4"
    shutil.copyfile(movie, target)
    return target


def build_page() -> str:
    """全アニメーションを並べたページの HTML."""
    template = (TOOL_ROOT / "site" / "index.html").read_text(encoding="utf-8")
    cards = [
        f'  <section class="card" id="{name}">\n'
        f"    <h2>{html.escape(entry.title)}</h2>\n"
        f"    <p>{html.escape(entry.summary)}</p>\n"
        f'    <video controls muted playsinline preload="metadata" src="{name}.mp4#t=3"></video>\n'
        f"  </section>"
        for name, entry in CATALOG.items()
    ]
    return template.replace("<!-- animations -->", "\n".join(cards))


def parse_args(argv: Sequence[str] | None = None) -> argparse.Namespace:
    """引数を読む."""
    parser = argparse.ArgumentParser(prog="render-animations", description=__doc__)
    parser.add_argument(
        "names", nargs="*", metavar="名前", help=f"書き出すもの（省略で全部）: {', '.join(CATALOG)}"
    )
    parser.add_argument("--quality", choices=QUALITIES, default="medium", help="画質")
    parser.add_argument("--out", type=Path, default=TOOL_ROOT / "build", help="出力先のフォルダ")
    jobs = min(4, max(1, (os.cpu_count() or 2) // 2))
    parser.add_argument("--jobs", type=int, default=jobs, help="同時に書き出す本数")
    args = parser.parse_args(argv)
    unknown = [name for name in args.names if name not in CATALOG]
    if unknown:
        parser.error(f"知らない名前: {', '.join(unknown)}（使えるもの: {', '.join(CATALOG)}）")
    return args


def main(argv: Sequence[str] | None = None) -> None:
    """指定されたアニメーションと、一覧のページを書き出す."""
    args = parse_args(argv)
    args.out.mkdir(parents=True, exist_ok=True)
    with ProcessPoolExecutor(max_workers=args.jobs) as pool:
        names = args.names or list(CATALOG)
        tasks = [pool.submit(render, name, args.quality, args.out) for name in names]
        for task in tasks:
            print(task.result(), flush=True)
    page = args.out / "index.html"
    page.write_text(build_page(), encoding="utf-8")
    print(page)


if __name__ == "__main__":
    main()
