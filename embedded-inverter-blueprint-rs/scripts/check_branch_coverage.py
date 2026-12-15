# /// script
# requires-python = ">=3.10"
# dependencies = []
# ///
"""cargo llvm-cov --branch --json の出力を読み、分岐カバレッジが 100% か確かめる.

使い方:
    uv run scripts/check_branch_coverage.py target/branch.json

1 つの分岐を true 側・false 側の 2 通りと数え、通っていない側があれば場所を表示して終了コード 1 で終わる。
計測した分岐が 0 件のとき（--branch の付け忘れなど）も失敗にする。

JSON の集計値（summary / totals）は使わない。一度も呼ばれない関数の分岐が分母から除かれ、
テストが丸ごと欠けていても 100% になるため、分岐の一覧から数え直す。
"""

from __future__ import annotations

import json
import sys
from collections import defaultdict
from pathlib import Path


def merge_branches(file: dict) -> dict[tuple[int, int], list[int]]:
    """分岐の位置（行, 列）ごとに、true 側・false 側を通った回数を返す.

    同じ分岐がテストの実行ファイルごとに別の要素として入っているので、回数を足し合わせる。
    """
    counts: dict[tuple[int, int], list[int]] = defaultdict(lambda: [0, 0])
    for line, col, _end_line, _end_col, true_count, false_count, *_ in file["branches"]:
        counts[(line, col)][0] += true_count
        counts[(line, col)][1] += false_count
    return counts


def main() -> int:
    """ファイルごとの分岐カバレッジを表示し、すべて 100% なら 0、そうでなければ 1 を返す."""
    if len(sys.argv) != 2:
        print("usage: check_branch_coverage.py <json>", file=sys.stderr)
        return 2
    data = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))["data"][0]
    total = missed = 0
    for file in data["files"]:
        branches = merge_branches(file)
        uncovered = [
            f"{line}:{col} が {side} になるテストがない"
            for (line, col), pair in sorted(branches.items())
            for side, count in zip(("true", "false"), pair)
            if count == 0
        ]
        sides = 2 * len(branches)
        print(f"{file['filename']}: {sides - len(uncovered)}/{sides}")
        for where in uncovered:
            print(f"  {where}")
        total += sides
        missed += len(uncovered)
    print(f"branches: {total - missed}/{total}")
    if total == 0:
        print("error: 分岐が計測されていない（--branch を付けて計測したか）", file=sys.stderr)
        return 1
    if missed:
        print("error: 分岐カバレッジが 100% に届いていない", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
