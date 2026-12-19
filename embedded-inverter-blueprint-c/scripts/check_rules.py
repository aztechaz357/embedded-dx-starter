# /// script
# requires-python = ">=3.10"
# dependencies = []
# ///
"""MISRA C:2012（cppcheck の MISRA アドオン）か SEI CERT C（clang-tidy の cert-*）で検査し、逸脱一覧にない指摘があれば失敗する。

Usage:
    uv run scripts/check_rules.py --standard misra --cmsis build/_deps --report build/misra-report.txt
    uv run scripts/check_rules.py --standard cert --cmsis build/_deps --report build/cert-report.txt

- 許す指摘は逸脱一覧の文書（docs/design/misra-deviations.md・cert-deviations.md）の表だけで決める（ここには書かない）
- 一覧にあるのに 1 件も当てはまらない逸脱も失敗にする（直した後の消し忘れと、検査が動いていないことに気付くため）
- MISRA が逸脱を認めない必須（Mandatory）ルールは、一覧に書いても失敗にする
- ソースに書いた cppcheck-suppress は効かない。clang-tidy の NOLINT は、書いてあれば失敗にする
  （逸脱を一覧の外に作らせないため）
- cppcheck が出すのはルールの番号だけ（MISRA のルールの本文は著作物なので、配布されていない）
- CERT C では、clang-tidy が調べられるルールの一覧を報告に書く（調べていないルールを「指摘 0 件」と取り違えないため）
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from collections import Counter
from dataclasses import dataclass
from fnmatch import fnmatch
from pathlib import Path
from typing import NamedTuple

# ファームウェアに入るコード（PC だけで動く部品は対象外。理由は逸脱一覧の文書の「対象」）
TARGETS = ["layers", "library", "firmware", "rtos/app", "app_main/sim_command.c"]
INCLUDES = [
    "layers/01_app/include",
    "layers/02_middleware/include",
    "layers/03_hal/include",
    "layers/03_hal/sim/include",
    "layers/03_hal/stm32/include",
    "layers/03_hal/nucleo_g474re/include",
    "layers/04_hardware/sim/include",
    "layers/04_hardware/stm32/include",
    "library/include",
    "app_main",
    "firmware",
    "rtos/app",
    "rtos/check",  # ASP3 の宣言の抜き書き
]
CMSIS_INCLUDES = ["cmsis_core-src/Include", "cmsis_device_g4-src/Include"]
# arm-none-eabi-gcc で Cortex-M4F 向けにビルドするときと同じ分岐を CMSIS に選ばせる（cppcheck）
DEFINES = [
    "STM32G474xx",
    "__GNUC__=13",
    "__ARM_ARCH_7EM__=1",
    "__ARM_FP=4",
]
# MISRA C:2012（Amendment を含む）の必須（Mandatory）ルール
MISRA_MANDATORY = {
    *("9.1", "9.7", "12.5", "13.6", "17.3", "17.4", "17.6", "17.9", "18.10", "19.1"),
    *("21.13", "21.17", "21.18", "21.19", "21.20", "21.22"),
    *("22.2", "22.4", "22.5", "22.6", "22.20"),
}
# CERT C のルール ID（例: ERR33-C）
CERT_RULE = r"[A-Z]{3}\d{2}-C"
# clang-tidy の検査名（例: cert-err33-c → ERR33-C。-cpp で終わるものは C++ のルール）
CERT_CHECK = re.compile(r"cert-([a-z]{3}\d{2})-c")
# clang-tidy の指摘の行（note は指摘の補足なので読まない）
TIDY_LINE = re.compile(r"^(.+?):(\d+):(\d+): (warning|error): (.*) \[([\w.,-]+)\]$")


@dataclass(frozen=True)
class Standard:
    """検査する規則集ごとの違い"""

    title: str  # 報告の見出し
    deviation_rule: str  # 逸脱一覧の「ルール」の欄の形
    deviations: str  # 逸脱一覧の文書（C 版のフォルダから）
    mandatory: frozenset[str]  # 逸脱できないルール


STANDARDS = {
    "misra": Standard(
        title="MISRA C:2012 の検査結果（cppcheck の MISRA アドオン）",
        deviation_rule=r"\d+\.\d+",
        deviations="docs/design/misra-deviations.md",
        mandatory=frozenset(MISRA_MANDATORY),
    ),
    "cert": Standard(
        title="SEI CERT C の検査結果（clang-tidy の cert-* チェック）",
        deviation_rule=CERT_RULE,
        deviations="docs/design/cert-deviations.md",
        mandatory=frozenset(),
    ),
}


class Finding(NamedTuple):
    """指摘 1 件（rule は規則集の指摘でなければ空）"""

    path: str
    line: int
    column: int
    id: str
    message: str
    rule: str


class Deviation(NamedTuple):
    """逸脱一覧の 1 行"""

    id: str
    rule: str
    patterns: list[str]

    def covers(self, finding: Finding) -> bool:
        return finding.rule == self.rule and any(
            fnmatch(finding.path, p) for p in self.patterns
        )


def read_deviations(path: Path, std: Standard) -> list[Deviation]:
    row = re.compile(
        rf"^\|\s*(D-\d+)\s*\|\s*({std.deviation_rule})\s*\|[^|]*\|([^|]*)\|"
    )
    rows = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if m := row.match(line):
            patterns = re.findall(r"`([^`]+)`", m.group(3))
            if not patterns:
                sys.exit(f"{path}: {m.group(1)} に対象のファイルがありません")
            rows.append(Deviation(m.group(1), m.group(2), patterns))
        elif re.match(r"^\|\s*D-", line):
            sys.exit(f"{path}: 逸脱一覧の行の形式が違います: {line}")
    return rows


def header_dirs(cmsis: Path) -> list[str]:
    dirs = [*INCLUDES, *(str(cmsis / d) for d in CMSIS_INCLUDES)]
    missing = [d for d in dirs if not Path(d).is_dir()]
    if missing:
        sys.exit(
            f"ヘッダの場所がありません（先に cmake -S . -B build を実行する）: {missing}"
        )
    return dirs


def run_cppcheck(cppcheck: str, cmsis: Path) -> list[Finding]:
    """MISRA C:2012 の検査（cppcheck の MISRA アドオン）"""
    command = [
        cppcheck,
        "--addon=misra",
        "--enable=style",
        "--std=c11",
        "--quiet",
        "--template={file}\t{line}\t{column}\t{severity}\t{id}\t{message}",
        f"--suppress=*:{cmsis.as_posix()}/*",  # 他社のヘッダの中は対象にしない
        *(f"-D{d}" for d in DEFINES),
        *(f"-I{d}" for d in header_dirs(cmsis)),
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
        m = re.fullmatch(r"misra-c2012-(\d+\.\d+)", id_)
        # MISRA 以外の指摘は just lint で調べるので、解析の失敗などの error だけを見る
        if not m and severity != "error":
            continue
        rule = m.group(1) if m else ""
        findings.add(
            Finding(path.replace("\\", "/"), int(row), int(column), id_, message, rule)
        )
    return sorted(findings)


def target_files(suffix: str) -> list[Path]:
    files: list[Path] = []
    for t in TARGETS:
        p = Path(t)
        if p.is_file():
            files += [p] if p.suffix == suffix else []
        else:
            files += sorted(p.rglob(f"*{suffix}"))
    return files


def cert_rule(checks: str) -> str:
    """clang-tidy の検査名（別名があればカンマ区切り）から CERT C のルール ID を取り出す"""
    for name in checks.split(","):
        if m := CERT_CHECK.fullmatch(name):
            return m.group(1).upper() + "-C"
    return ""


def run_clang_tidy(clang_tidy: str, cmsis: Path) -> list[Finding]:
    """SEI CERT C の検査（clang-tidy の cert-*）

    PC 向けのビルド（PC のテストで実機の HAL もビルドする）と同じ定義で解析する。
    """
    header_dirs(cmsis)
    sources = target_files(".c")
    # NOLINT は clang-tidy の指摘を消せてしまうので、逸脱一覧の外で使わせない
    nolint = [
        f"{f.as_posix()}:{i}"
        for f in sources + target_files(".h")
        for i, line in enumerate(f.read_text(encoding="utf-8").splitlines(), 1)
        if "NOLINT" in line
    ]
    if nolint:
        sys.exit(f"NOLINT は使えません（逸脱は逸脱一覧に書く）: {nolint}")
    command = [
        clang_tidy,
        "--checks=-*,cert-*",
        "--quiet",
        # 自分のヘッダの指摘も出す（CMSIS は -isystem で読むので出ない）
        "--header-filter=(layers|library|firmware|rtos/app|app_main)/",
        *(f.as_posix() for f in sources),
        "--",
        "-std=c11",
        "-DSTM32G474xx",
        *(f"-I{d}" for d in INCLUDES),
        *(f"-isystem{(cmsis / d).as_posix()}" for d in CMSIS_INCLUDES),
    ]
    result = subprocess.run(
        command, capture_output=True, text=True, encoding="utf-8", check=False
    )
    cwd = Path.cwd().resolve()
    findings = set()
    for line in result.stdout.splitlines():
        m = TIDY_LINE.match(line)
        if not m:
            continue
        path, row, column, severity, message, checks = m.groups()
        rule = cert_rule(checks)
        # CERT 以外は解析の失敗（コンパイルできない）などの error だけを見る
        if not rule and severity != "error":
            continue
        p = Path(path)
        if p.is_absolute() and p.resolve().is_relative_to(cwd):
            p = p.resolve().relative_to(cwd)
        findings.add(
            Finding(p.as_posix(), int(row), int(column), checks, message, rule)
        )
    if result.returncode != 0 and not findings:
        sys.exit(f"clang-tidy が失敗しました:\n{result.stdout}{result.stderr}")
    return sorted(findings)


def tidy_rules(clang_tidy: str) -> list[str] | None:
    """clang-tidy が調べられる CERT C のルール（C++ のルールは除く。分からなければ None）"""
    result = subprocess.run(
        [clang_tidy, "--checks=-*,cert-*", "--list-checks"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    if result.returncode != 0:
        return None
    return sorted({r for r in map(cert_rule, result.stdout.split()) if r})


def tool_version(command: str) -> str:
    result = subprocess.run(
        [command, "--version"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    lines = [line.strip() for line in result.stdout.splitlines() if line.strip()]
    return next((line for line in lines if "version" in line.lower()), "不明")


def make_report(
    findings: list[Finding],
    deviations: list[Deviation],
    std: Standard,
    rules: list[str] | None = None,
    tool: str = "",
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
            what = f"ルール {f.rule}" if f.rule else f.id
            kind = "（必須）" if f.rule in std.mandatory else ""
            open_lines.append(f"  {place}: {what}{kind}: {f.message}")

    errors = []
    if open_lines:
        errors.append(
            "逸脱一覧にない指摘があります。直すか、理由を付けて一覧に加えてください"
        )
    for d in deviations:
        if d.rule in std.mandatory:
            errors.append(f"{d.id}: ルール {d.rule} は必須なので、逸脱できません")
        if not used[d.id]:
            errors.append(
                f"{d.id}: ルール {d.rule} の指摘がもうありません。一覧から消してください"
            )

    lines = [std.title]
    if tool:
        lines.append(f"検査に使ったもの: {tool}")
    lines += [
        f"対象: {' '.join(TARGETS)}",
        "",
        f"逸脱一覧にない指摘: {len(open_lines)} 件",
        *open_lines,
        "",
        f"逸脱とした指摘: {len(deviated_lines)} 件",
        *(f"  {d.id} ルール {d.rule}: {used[d.id]} 件" for d in deviations),
        "",
    ]
    if std.mandatory:
        mandatory = sum(f.rule in std.mandatory for f in findings)
        lines += [f"必須（Mandatory）ルールの指摘: {mandatory} 件", ""]
    if rules is not None:
        lines += [f"調べられるルール（{len(rules)} 件）: {' '.join(rules)}", ""]
    lines += [
        "逸脱とした指摘の場所:",
        *deviated_lines,
        "",
        *(f"エラー: {e}" for e in errors),
        "結果: " + ("不合格" if errors else "合格"),
    ]
    return "\n".join(lines) + "\n", not errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--standard", choices=sorted(STANDARDS), required=True)
    parser.add_argument("--cppcheck", default=os.environ.get("CPPCHECK", "cppcheck"))
    parser.add_argument(
        "--clang-tidy", default=os.environ.get("CLANG_TIDY", "clang-tidy")
    )
    parser.add_argument(
        "--cmsis", type=Path, required=True, help="CMSIS を取得した場所"
    )
    parser.add_argument(
        "--deviations", type=Path, help="逸脱一覧の文書（省略時は規則集ごとの既定）"
    )
    parser.add_argument("--report", type=Path, required=True, help="報告の出力先")
    args = parser.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")

    std = STANDARDS[args.standard]
    deviations = read_deviations(args.deviations or Path(std.deviations), std)
    if args.standard == "misra":
        report, passed = make_report(
            run_cppcheck(args.cppcheck, args.cmsis), deviations, std
        )
    else:
        report, passed = make_report(
            run_clang_tidy(args.clang_tidy, args.cmsis),
            deviations,
            std,
            rules=tidy_rules(args.clang_tidy),
            tool=tool_version(args.clang_tidy),
        )
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(report, encoding="utf-8")
    print(report, end="")
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
