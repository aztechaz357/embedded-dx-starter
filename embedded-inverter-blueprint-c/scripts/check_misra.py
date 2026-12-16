# /// script
# requires-python = ">=3.10"
# dependencies = []
# ///
"""cppcheck の MISRA アドオンで検査し、逸脱一覧にない指摘があれば失敗する。

Usage:
    uv run scripts/check_misra.py --cmsis build/_deps --report build/misra-report.txt

- 許す指摘は docs/design/misra-deviations.md の「逸脱一覧」の表だけで決める（ここには書かない）
- 一覧にあるのに 1 件も当てはまらない逸脱も失敗にする（直した後の消し忘れと、検査が動いていないことに気付くため）
- MISRA が逸脱を認めない必須（Mandatory）ルールは、一覧に書いても失敗にする
- ソースに書いた cppcheck-suppress は効かない（逸脱を一覧の外に作らせないため）
- cppcheck が出すのはルールの番号だけ（ルールの本文は MISRA の著作物なので、配布されていない）
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from collections import Counter
from fnmatch import fnmatch
from pathlib import Path
from typing import NamedTuple

# ファームウェアに入るコード（PC だけで動く部品は対象外。理由は逸脱一覧の文書の「対象」）
TARGETS = ["layers", "firmware", "app_main/sim_command.c"]
INCLUDES = [
    "layers/01_app/include",
    "layers/02_middleware/include",
    "layers/03_hal/include",
    "layers/04_driver/sim/include",
    "layers/04_driver/stm32/include",
    "app_main",
    "firmware",
]
CMSIS_INCLUDES = ["cmsis_core-src/Include", "cmsis_device_g4-src/Include"]
# arm-none-eabi-gcc で Cortex-M4F 向けにビルドするときと同じ分岐を CMSIS に選ばせる
DEFINES = [
    "STM32G474xx",
    "__GNUC__=13",
    "__ARM_ARCH_7EM__=1",
    "__ARM_FP=4",
]
# MISRA C:2012（Amendment を含む）の必須（Mandatory）ルール
MANDATORY = {
    *("9.1", "9.7", "12.5", "13.6", "17.3", "17.4", "17.6", "17.9", "18.10", "19.1"),
    *("21.13", "21.17", "21.18", "21.19", "21.20", "21.22"),
    *("22.2", "22.4", "22.5", "22.6", "22.20"),
}

RULE_ID = re.compile(r"misra-c2012-(\d+\.\d+)")
DEVIATION_ROW = re.compile(r"^\|\s*(D-\d+)\s*\|\s*(\d+\.\d+)\s*\|[^|]*\|([^|]*)\|")


class Finding(NamedTuple):
    """cppcheck の指摘 1 件（rule は MISRA 以外なら空）"""

    path: str
    line: int
    column: int
    id: str
    message: str

    @property
    def rule(self) -> str:
        m = RULE_ID.fullmatch(self.id)
        return m.group(1) if m else ""


class Deviation(NamedTuple):
    """逸脱一覧の 1 行"""

    id: str
    rule: str
    patterns: list[str]

    def covers(self, finding: Finding) -> bool:
        return finding.rule == self.rule and any(
            fnmatch(finding.path, p) for p in self.patterns
        )


def read_deviations(path: Path) -> list[Deviation]:
    rows = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if m := DEVIATION_ROW.match(line):
            patterns = re.findall(r"`([^`]+)`", m.group(3))
            if not patterns:
                sys.exit(f"{path}: {m.group(1)} に対象のファイルがありません")
            rows.append(Deviation(m.group(1), m.group(2), patterns))
        elif re.match(r"^\|\s*D-", line):
            sys.exit(f"{path}: 逸脱一覧の行の形式が違います: {line}")
    return rows


def run_cppcheck(cppcheck: str, cmsis: Path) -> list[Finding]:
    includes = [*INCLUDES, *(str(cmsis / d) for d in CMSIS_INCLUDES)]
    missing = [d for d in includes if not Path(d).is_dir()]
    if missing:
        sys.exit(
            f"ヘッダの場所がありません（先に cmake -S . -B build を実行する）: {missing}"
        )
    command = [
        cppcheck,
        "--addon=misra",
        "--enable=style",
        "--std=c11",
        "--quiet",
        "--template={file}\t{line}\t{column}\t{severity}\t{id}\t{message}",
        f"--suppress=*:{cmsis.as_posix()}/*",  # 他社のヘッダの中は対象にしない
        *(f"-D{d}" for d in DEFINES),
        *(f"-I{d}" for d in includes),
        *TARGETS,
    ]
    result = subprocess.run(
        command, capture_output=True, text=True, encoding="utf-8", check=False
    )
    if result.returncode != 0:
        sys.exit(f"cppcheck が失敗しました:\n{result.stdout}{result.stderr}")
    findings = set()
    for line in result.stderr.splitlines():
        fields = line.split("\t", 5)
        if len(fields) != 6:
            # 指摘の行でなければ、cppcheck かアドオンの異常
            sys.exit(f"cppcheck の出力を読めません:\n{result.stderr}")
        path, row, column, severity, id_, message = fields
        # MISRA 以外の指摘は just lint で調べるので、解析の失敗などの error だけを見る
        if not id_.startswith("misra") and severity != "error":
            continue
        findings.add(
            Finding(path.replace("\\", "/"), int(row), int(column), id_, message)
        )
    return sorted(findings)


def make_report(
    findings: list[Finding], deviations: list[Deviation]
) -> tuple[str, bool]:
    """報告の文章と、合格かどうかを返す"""
    used: Counter[str] = Counter()
    open_lines, deviated_lines = [], []
    for f in findings:
        place = f"{f.path}:{f.line}:{f.column}"
        hit = next((d for d in deviations if d.covers(f)), None)
        if hit:
            used[hit.id] += 1
            deviated_lines.append(f"  {place}: ルール {f.rule}（{hit.id}）")
        else:
            what = f"ルール {f.rule}" if f.rule else f"{f.id}: {f.message}"
            kind = "（必須）" if f.rule in MANDATORY else ""
            open_lines.append(f"  {place}: {what}{kind}")

    errors = []
    if open_lines:
        errors.append(
            "逸脱一覧にない指摘があります。直すか、理由を付けて一覧に加えてください"
        )
    for d in deviations:
        if d.rule in MANDATORY:
            errors.append(f"{d.id}: ルール {d.rule} は必須なので、逸脱できません")
        if not used[d.id]:
            errors.append(
                f"{d.id}: ルール {d.rule} の指摘がもうありません。一覧から消してください"
            )

    mandatory = sum(f.rule in MANDATORY for f in findings)
    lines = [
        "MISRA C:2012 の検査結果（cppcheck の MISRA アドオン）",
        f"対象: {' '.join(TARGETS)}",
        "",
        f"逸脱一覧にない指摘: {len(open_lines)} 件",
        *open_lines,
        "",
        f"逸脱とした指摘: {len(deviated_lines)} 件",
        *(f"  {d.id} ルール {d.rule}: {used[d.id]} 件" for d in deviations),
        "",
        f"必須（Mandatory）ルールの指摘: {mandatory} 件",
        "",
        "逸脱とした指摘の場所:",
        *deviated_lines,
        "",
        *(f"エラー: {e}" for e in errors),
        "結果: " + ("不合格" if errors else "合格"),
    ]
    return "\n".join(lines) + "\n", not errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--cppcheck", default=os.environ.get("CPPCHECK", "cppcheck"))
    parser.add_argument(
        "--cmsis", type=Path, required=True, help="CMSIS を取得した場所"
    )
    parser.add_argument(
        "--deviations", type=Path, default=Path("docs/design/misra-deviations.md")
    )
    parser.add_argument("--report", type=Path, required=True, help="報告の出力先")
    args = parser.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")

    deviations = read_deviations(args.deviations)
    report, passed = make_report(run_cppcheck(args.cppcheck, args.cmsis), deviations)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(report, encoding="utf-8")
    print(report, end="")
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
