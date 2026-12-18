# /// script
# requires-python = ">=3.10"
# dependencies = ["pyyaml>=6", "openpyxl>=3.1"]
# ///
"""USDM（要求仕様）からトレーサビリティ文書を自動生成・検証するツール.

入力:
  spec/trace.yaml        設定（トレース対象の実装・制御方式・差し込み先の文書）
  spec/usdm/*.yaml       USDM 形式の要求と仕様（ファイル名が "_" で始まるものは雛形として無視）
  各実装のソース          @trace / @verifies（Rust は Trace: / Verifies:）タグ

出力:
  spec/generated/requirements-spec.md   要求仕様書（USDM の表形式）
  spec/generated/specification.md       仕様書（仕様ごとのパラメータ・検証方法）
  spec/generated/traceability-matrix.md トレーサビリティマトリクス（縦のトレース・XDDP マトリクス・逆引き）
  設計書の生成ブロック                    <!-- usdm:NAME:start --> 〜 <!-- usdm:NAME:end -->
  --xlsx で指定した Excel ファイル        USDM・トレーサビリティマトリクスのシート

使い方:
  uv run --script spec/tools/trace.py             生成（問題があれば終了コード 1）
  uv run --script spec/tools/trace.py --check     生成物が最新か・トレース漏れがないかだけを検査（CI 用）
  uv run --script spec/tools/trace.py --xlsx build/spec/usdm.xlsx
"""

from __future__ import annotations

import argparse
import os
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

import yaml

# ---------------------------------------------------------------------------
# モデル
# ---------------------------------------------------------------------------

STATUS_LABEL = {"implemented": "実装済", "planned": "計画", "deprecated": "廃止"}
METHOD_LABEL = {"test": "テスト", "inspection": "レビュー・確認", "analysis": "解析", "demo": "デモ"}
SPEC_ID_RE = re.compile(r"\bSPEC-[A-Z]+-\d{3}\b")
ANY_ID_RE = re.compile(r"\b(?:SPEC|REQ)-[A-Z]+-\d+(?:-\d+)*\b")


@dataclass
class Spec:
    id: str
    text: str
    requirement: "Requirement"
    params: list[str] = field(default_factory=list)
    targets: list[str] | None = None  # None = 全実装
    kind: str = "function"  # function: 実装トレース必須 / constraint: 検証のみ必須
    verification: list[dict] = field(default_factory=list)
    note: str = ""

    @property
    def group(self) -> "Group":
        return self.requirement.group

    @property
    def status(self) -> str:
        return self.requirement.root.status

    @property
    def since(self) -> str:
        return self.requirement.root.since


@dataclass
class Requirement:
    id: str
    text: str
    group: "Group"
    parent: "Requirement | None" = None
    reason: str = ""
    description: str = ""
    status: str = "implemented"
    since: str = ""
    specs: list[Spec] = field(default_factory=list)
    children: list["Requirement"] = field(default_factory=list)

    @property
    def root(self) -> "Requirement":
        r = self
        while r.parent:
            r = r.parent
        return r

    @property
    def depth(self) -> int:
        return 0 if self.parent is None else self.parent.depth + 1

    def walk(self):
        yield self
        for c in self.children:
            yield from c.walk()

    def all_specs(self):
        for r in self.walk():
            yield from r.specs


@dataclass
class Group:
    id: str
    title: str
    file: str
    control_modes: list[str]
    summary: str = ""
    parameters: list[dict] = field(default_factory=list)
    requirements: list[Requirement] = field(default_factory=list)

    def all_requirements(self):
        for r in self.requirements:
            yield from r.walk()

    def all_specs(self):
        for r in self.requirements:
            yield from r.all_specs()


@dataclass
class Trace:
    """ソース中の 1 つのタグ（ある記号がある仕様を実装 / 検証する）."""

    target: str
    kind: str  # impl / verify
    spec_id: str
    file: str  # 実装ルートからの相対パス
    line: int
    symbol: str
    component: str
    case_id: str = ""  # テストケース ID（UT-APP-08 など）
    test: dict | None = None  # テストコメントから抽出した目的・手順・期待値

    @property
    def label(self) -> str:
        return self.case_id or self.symbol


@dataclass
class Model:
    config: dict
    root: Path
    groups: list[Group]
    specs: dict[str, Spec]
    requirements: dict[str, Requirement]
    params: dict[str, dict]
    traces: list[Trace] = field(default_factory=list)
    tests: dict[tuple[str, str], dict] = field(default_factory=dict)  # (target, "ファイル:symbol") -> test info
    errors: list[str] = field(default_factory=list)
    warnings: list[str] = field(default_factory=list)

    @property
    def targets(self) -> list[dict]:
        return self.config["targets"]

    def target_name(self, tid: str) -> str:
        return next(t["name"] for t in self.targets if t["id"] == tid)

    def spec_targets(self, spec: Spec) -> list[str]:
        # targets を省略した仕様は、default: false の実装（専用ツールなど）を除く全実装が対象
        return spec.targets or [t["id"] for t in self.targets if t.get("default", True)]

    def traces_of(self, spec_id: str, target: str, kind: str) -> list[Trace]:
        return [t for t in self.traces if t.spec_id == spec_id and t.target == target and t.kind == kind]

    def yaml_verifications(self, spec: Spec, target: str) -> list[dict]:
        return [v for v in spec.verification if target in v.get("targets", self.spec_targets(spec))]

    def mode_names(self, modes: list[str]) -> str:
        names = {m["id"]: m["name"] for m in self.config["control_modes"]}
        return "・".join(names.get(m, m) for m in modes)


# ---------------------------------------------------------------------------
# USDM の読み込みと検証
# ---------------------------------------------------------------------------


def load_model(root: Path) -> Model:
    config = yaml.safe_load((root / "spec/trace.yaml").read_text(encoding="utf-8"))
    groups: list[Group] = []
    specs: dict[str, Spec] = {}
    reqs: dict[str, Requirement] = {}
    params: dict[str, dict] = {}
    errors: list[str] = []
    mode_ids = {m["id"] for m in config["control_modes"]}
    target_ids = {t["id"] for t in config["targets"]}

    for path in sorted((root / "spec/usdm").glob("*.yaml")):
        if path.name.startswith("_"):
            continue
        rel = path.relative_to(root).as_posix()
        data = yaml.safe_load(path.read_text(encoding="utf-8")) or {}
        gid = data.get("group", "")
        if not re.fullmatch(r"[A-Z]+", gid):
            errors.append(f"{rel}: group は英大文字で書く（例: VF）: {gid!r}")
            continue
        g = Group(gid, data.get("title", gid), rel, data.get("control_modes", ["common"]),
                  data.get("summary", ""), data.get("parameters", []) or [])
        for m in g.control_modes:
            if m not in mode_ids:
                errors.append(f"{rel}: control_modes の {m!r} が spec/trace.yaml にない")
        for p in g.parameters:
            if p["name"] in params:
                errors.append(f"{rel}: パラメータ {p['name']} が重複している")
            params[p["name"]] = {**p, "group": gid}

        def build(node: dict, parent: Requirement | None) -> Requirement:
            rid = str(node.get("id", ""))
            if not re.fullmatch(rf"REQ-{gid}-\d\d(?:-\d\d)*", rid):
                errors.append(f"{rel}: 要求 ID の形式が違う（REQ-{gid}-01 / REQ-{gid}-01-01）: {rid!r}")
            elif parent and not rid.startswith(parent.id + "-"):
                errors.append(f"{rel}: 下位要求 {rid} の ID が上位 {parent.id} から始まっていない")
            if rid in reqs:
                errors.append(f"{rel}: 要求 ID {rid} が重複している")
            status = node.get("status", parent.status if parent else "implemented")
            if status not in STATUS_LABEL:
                errors.append(f"{rel}: {rid} の status は {list(STATUS_LABEL)} のいずれか: {status!r}")
            r = Requirement(rid, node.get("text", ""), g, parent, node.get("reason", ""),
                            node.get("description", ""), status,
                            str(node.get("since", parent.since if parent else "")))
            reqs[rid] = r
            for s in node.get("specs", []) or []:
                sid = str(s.get("id", ""))
                if not re.fullmatch(rf"SPEC-{gid}-\d{{3}}", sid):
                    errors.append(f"{rel}: 仕様 ID の形式が違う（SPEC-{gid}-001）: {sid!r}")
                if sid in specs:
                    errors.append(f"{rel}: 仕様 ID {sid} が重複している")
                for t in s.get("targets", []) or []:
                    if t not in target_ids:
                        errors.append(f"{rel}: {sid} の targets の {t!r} が spec/trace.yaml にない")
                for v in s.get("verification", []) or []:
                    if v.get("method") not in METHOD_LABEL:
                        errors.append(f"{rel}: {sid} の verification.method は {list(METHOD_LABEL)} のいずれか")
                spec = Spec(sid, s.get("text", ""), r, s.get("params", []) or [], s.get("targets"),
                            s.get("kind", "function"), s.get("verification", []) or [], s.get("note", ""))
                r.specs.append(spec)
                specs[sid] = spec
            for c in node.get("children", []) or []:
                r.children.append(build(c, r))
            return r

        for node in data.get("requirements", []) or []:
            g.requirements.append(build(node, None))
        groups.append(g)

    for spec in specs.values():
        for p in spec.params:
            if p not in params:
                errors.append(f"{spec.group.file}: {spec.id} のパラメータ {p} が parameters に定義されていない")
    return Model(config, root, groups, specs, reqs, params, errors=errors)


# ---------------------------------------------------------------------------
# ソースのタグ収集
# ---------------------------------------------------------------------------

TAG_RE = re.compile(r"(?:@(trace|verifies)\b|\b(Trace|Verifies)\**\s*:)\**\s*(.*)")
COMMENT_PREFIX = ("*", "/*", "//", "#")
SYMBOL_RULES: list[tuple[re.Pattern, callable]] = [
    (re.compile(r"TEST(?:_F)?\(\s*(\w+)\s*,\s*(\w+)\s*\)"), lambda m: f"{m[1]}.{m[2]}"),
    (re.compile(r"\bimpl(?:<[^>]*>)?\s+(\w+)(?:<[^>]*>)?\s+for\s+(\w+)"), lambda m: f"impl {m[1]} for {m[2]}"),
    (re.compile(r"\bfn\s+(\w+)"), lambda m: m[1]),
    (re.compile(r"\b(?:trait|struct|enum)\s+(\w+)"), lambda m: m[1]),
    (re.compile(r"\(\s*\*\s*(\w+)\s*\)\s*\("), lambda m: m[1]),
    (re.compile(r"typedef\s+(?:struct|enum)\s+(\w+)"), lambda m: m[1]),
    (re.compile(r"\b(?!(?:if|for|while|switch|return|sizeof)\b)(\w+)\s*\("), lambda m: m[1]),  # C 関数の宣言・定義
]
JUST_RECIPE_RE = re.compile(r"^([\w-]+)(?:\s+[^:=]*)?:(?!=)")
PY_DEF_RE = re.compile(r"^(\s*)(?:async\s+)?(?:def|class)\s+(\w+)")
C_KEYWORDS = {"if", "for", "while", "switch", "return", "sizeof"}


def is_comment(line: str) -> bool:
    s = line.strip()
    return not s or s.startswith(COMMENT_PREFIX) or s.startswith("#[")


def find_symbol(lines: list[str], idx: int, path: str) -> tuple[str, int]:
    """タグ行 idx の直後にある宣言の名前と、その行番号（0 始まり）を返す."""
    name = Path(path).name
    if lines[idx].lstrip().startswith("//!"):
        return f"{Path(path).parent.parent.name or name} (crate)", idx
    if name == "CMakeLists.txt" or name.endswith((".cmake", ".toml")):
        return name, idx  # ビルド設定はファイル単位でトレースする
    if name.endswith(".py"):
        return python_symbol(lines, idx)
    for j in range(idx + 1, min(idx + 60, len(lines))):
        if is_comment(lines[j]):
            continue
        code = lines[j]
        if name == "justfile":
            m = JUST_RECIPE_RE.match(code)
            return (f"just {m[1]}" if m else code.strip()[:40]), j
        for rule, fmt in SYMBOL_RULES:
            m = rule.search(code)
            if m and m[1] not in C_KEYWORDS:
                name = fmt(m)
                if path.endswith(".rs") and rule.pattern.startswith(r"\bfn"):
                    owner = rust_impl_owner(lines, j)
                    if owner:
                        name = f"{owner}::{name}"
                return name, j
        return code.strip()[:40], j
    return "(file)", idx


def python_symbol(lines: list[str], idx: int) -> tuple[str, int]:
    """Python: タグ行の後（デコレータは読み飛ばす）の def / class の名前. メソッドは Class.method."""
    for j in range(idx + 1, min(idx + 60, len(lines))):
        s = lines[j].strip()
        if not s or s.startswith(("#", "@")):
            continue
        m = PY_DEF_RE.match(lines[j])
        if not m:
            return s[:40], j
        indent, name = len(m[1]), m[2]
        if indent:
            for k in range(j - 1, -1, -1):
                o = PY_DEF_RE.match(lines[k])
                if o and len(o[1]) < indent and lines[k].lstrip().startswith("class"):
                    return f"{o[2]}.{name}", j
        return name, j
    return "(file)", idx


def rust_impl_owner(lines: list[str], j: int) -> str:
    indent = len(lines[j]) - len(lines[j].lstrip())
    for k in range(j - 1, -1, -1):
        s = lines[k]
        if is_comment(s):
            continue
        if len(s) - len(s.lstrip()) < indent:
            m = re.match(r"\s*impl(?:<[^>]*>)?\s+(?:\w+(?:<[^>]*>)?\s+for\s+)?(\w+)", s)
            return m[1] if m else ""
    return ""


def comment_block(lines: list[str], idx: int) -> list[str]:
    """タグ行を含むコメントブロック（/** ... */、連続した /// 行、Python の連続した # 行）を返す."""
    s = lines[idx].lstrip()
    if s.startswith("#") and not s.startswith("#["):
        a = b = idx
        while a > 0 and lines[a - 1].lstrip().startswith("#"):
            a -= 1
        while b + 1 < len(lines) and lines[b + 1].lstrip().startswith("#"):
            b += 1
        return [l.lstrip()[1:].removeprefix(" ").rstrip() for l in lines[a:b + 1]]
    if s.startswith("///"):
        a = b = idx
        while a > 0 and lines[a - 1].lstrip().startswith("///"):
            a -= 1
        while b + 1 < len(lines) and lines[b + 1].lstrip().startswith("///"):
            b += 1
        return [l.lstrip()[3:].removeprefix(" ").rstrip() for l in lines[a:b + 1]]
    a = idx
    while a > 0 and "/**" not in lines[a]:
        a -= 1
    b = idx
    while b + 1 < len(lines) and "*/" not in lines[b]:
        b += 1
    out = []
    for l in lines[a:b + 1]:
        t = l.strip().removeprefix("/**").removesuffix("*/").strip()
        out.append(t.removeprefix("*").removeprefix(" ").rstrip() if t.startswith("*") else t)
    return out


def parse_test_doc(block: list[str]) -> dict:
    """テストの doc コメントからケース ID・タイトル・目的・前提・手順・期待値・技法を取り出す.

    C（Doxygen）: @test ID タイトル / @par 目的 / @par 技法 / @pre / @par 手順（-#）/ @par 期待値（-）
    Rust（rustdoc）・Python（# コメント）: 1 行目 "ID タイトル" / - **目的**: / - **技法**: / - **前提**: /
    - **手順**:（1.）/ - **期待値**:（-）
    """
    info = {"id": "", "title": "", "purpose": "", "technique": "", "pre": "", "steps": [], "expected": [], "reqs": []}
    keymap = {"目的": "purpose", "技法": "technique", "前提": "pre", "手順": "steps", "期待値": "expected"}
    cur = None
    for raw in block:
        line = raw.strip()
        info["reqs"] += re.findall(r"REQ-[A-Z]+-\d+(?:-\d+)*", line)  # 受け入れテストが確かめる要求
        if not line:
            continue
        if m := re.match(r"@test\s+(\S+)\s*(.*)", line):
            info["id"], info["title"], cur = m[1], m[2], None
        elif not info["id"] and (m := re.match(r"([A-Z]{2,3}-(?:[A-Z]+-)?\d+)\s+(.*)", line)):
            info["id"], info["title"], cur = m[1], m[2], None
        elif m := re.match(r"@par\s+(\S+)", line):
            cur = keymap.get(m[1])
        elif m := re.match(r"@pre\s*(.*)", line):
            cur, info["pre"] = "pre", m[1]
        elif m := re.match(r"-\s+\*\*(.+?)\*\*\s*:\s*(.*)", line):
            cur = keymap.get(m[1])
            if cur in ("purpose", "technique", "pre"):
                info[cur] = m[2]
        elif line.startswith("@") or TAG_RE.search(line):
            cur = None
        elif cur in ("steps", "expected"):
            item = re.sub(r"^(?:-#|-|\d+\.)\s*", "", line)
            if re.match(r"^(?:-#|-|\d+\.)\s", line) or not info[cur]:
                info[cur].append(item)
            else:
                info[cur][-1] += item
        elif cur:
            info[cur] = (info[cur] + line) if info[cur] else line
    return info


TEST_DEF_RE = re.compile(r"^\s*TEST(?:_F)?\(\s*(\w+)\s*,\s*(\w+)\s*\)")
PY_TEST_DEF_RE = re.compile(r"^def\s+(test_\w+)\s*\(")  # pytest のテスト関数（モジュール直下）


def scan_sources(model: Model) -> None:
    for t in model.targets:
        troot = model.root / t["root"]
        files: set[Path] = set()
        for pattern in t["sources"]:
            files.update(p for p in troot.glob(pattern) if p.is_file())
        for path in sorted(files):
            rel = path.relative_to(troot).as_posix()
            component = next((re.sub(c["pattern"], c["name"], m[0]) if "\\" in c["name"] else c["name"]
                              for c in t["components"] if (m := re.search(c["pattern"], rel))), "other")
            lines = path.read_text(encoding="utf-8").splitlines()
            tagged_tests: set[str] = set()
            for i, line in enumerate(lines):
                m = TAG_RE.search(line)
                if not m:
                    continue
                kind = "impl" if (m[1] or m[2]).lower() == "trace" else "verify"
                ids = ANY_ID_RE.findall(m[3])
                if not ids:
                    continue
                symbol, _ = find_symbol(lines, i, rel)
                test = None
                case_id = ""
                if kind == "verify" and symbol not in ("(module)", "(file)"):
                    test = parse_test_doc(comment_block(lines, i))
                    case_id = test["id"]
                    tagged_tests.add(symbol)
                    model.tests[(t["id"], f"{rel}:{symbol}")] = {**test, "file": rel, "component": component,
                                                     "symbol": symbol, "specs": [x for x in ids if x.startswith("SPEC-")]}
                    for rid in test["reqs"]:
                        if rid not in model.requirements:
                            model.errors.append(f"{t['root']}/{rel}:{i + 1}: 存在しない要求 ID を参照している: {rid}")
                for sid in ids:
                    where = f"{t['root']}/{rel}:{i + 1}"
                    if sid.startswith("REQ-"):
                        model.errors.append(f"{where}: タグには要求 ID ではなく仕様 ID（SPEC-...）を書く: {sid}")
                        continue
                    if sid not in model.specs:
                        model.errors.append(f"{where}: 存在しない仕様 ID を参照している: {sid}")
                        continue
                    spec = model.specs[sid]
                    if t["id"] not in model.spec_targets(spec):
                        model.warnings.append(f"{where}: {sid} は {t['name']} を対象にしていない（targets）")
                    model.traces.append(Trace(t["id"], kind, sid, rel, i + 1, symbol, component, case_id, test))
            # 検証する仕様が書かれていないテストを検出する
            for i, line in enumerate(lines):
                name = None
                if m := TEST_DEF_RE.match(line):
                    name = f"{m[1]}.{m[2]}"
                elif line.strip() == "#[test]":
                    sym, _ = find_symbol(lines, i, rel)
                    name = sym
                elif rel.endswith(".py") and (m := PY_TEST_DEF_RE.match(line)):
                    name = m[1]
                if name and name not in tagged_tests:
                    model.errors.append(f"{t['root']}/{rel}:{i + 1}: テスト {name} に検証する仕様（@verifies / Verifies:）がない")
                elif name:
                    check_level(model, t, rel, i + 1, model.tests[(t["id"], f"{rel}:{name}")]["id"])
    for t in model.targets:
        seen: dict[str, str] = {}
        for (tid, _), v in model.tests.items():
            if tid != t["id"] or not v["id"]:
                continue
            if v["id"] in seen:
                model.errors.append(f"{t['root']}/{v['file']}: テストの ID {v['id']} が {seen[v['id']]} と重複している")
            seen[v["id"]] = v["file"]


# ---------------------------------------------------------------------------
# テストレベル（trace.yaml の test_levels）
# ---------------------------------------------------------------------------


def level_of(model: Model, case_id: str) -> dict | None:
    """テストケース ID の接頭辞からテストレベルを決める（UT-APP-08 → コンポーネントテスト）."""
    return next((lv for lv in model.config["test_levels"] if case_id.split("-")[0] in lv["prefixes"]), None)


def check_level(model: Model, target: dict, rel: str, line: int, case_id: str) -> None:
    """テストの ID がどれかのテストレベルに属し、置き場所（target の level_paths）と合っているかを検査する."""
    where = f"{target['root']}/{rel}:{line}"
    level = level_of(model, case_id)
    if level is None:
        model.errors.append(f"{where}: テストの ID「{case_id}」がどのテストレベルにも属さない（trace.yaml の test_levels）")
        return
    expected = next((p["level"] for p in target.get("level_paths", []) if re.search(p["pattern"], rel)), None)
    if expected and expected != level["id"]:
        model.errors.append(f"{where}: {case_id} は{level['name']}の ID だが、置き場所は {expected} になっている")


def level_cases(model: Model, target: str, level: dict) -> list[str]:
    """ある実装の、あるテストレベルのケース ID（コードのコメントと、test_lists のファイルから集める）."""
    ids = {v["id"] for (t, _), v in model.tests.items()
           if v["id"] and level_of(model, v["id"]) is level
           and (t == target or target in level.get("shared_from", {}).get(t, []))}
    for src in model.config.get("test_lists", []):
        if target in src["targets"]:
            text = (model.root / src["file"]).read_text(encoding="utf-8")
            ids |= {i for i in re.findall(src["pattern"], text, re.M) if level_of(model, i) is level}
    return sorted(ids, key=lambda x: [int(y) if y.isdigit() else y for y in re.split(r"(\d+)", x)])


def id_ranges(ids: list[str]) -> str:
    """ID を系列ごとにまとめる（UT-APP-01, UT-APP-02, … → UT-APP 22 件）."""
    counts: dict[str, int] = {}
    for i in ids:
        counts[i.rsplit("-", 1)[0]] = counts.get(i.rsplit("-", 1)[0], 0) + 1
    return "、".join(f"{k} {n}" for k, n in counts.items())


def check_coverage(model: Model) -> None:
    for spec in model.specs.values():
        if spec.status != "implemented":
            if any(tr.spec_id == spec.id for tr in model.traces):
                model.warnings.append(f"{spec.id}: 状態が {STATUS_LABEL[spec.status]} なのにトレースがある（status を見直す）")
            continue
        for tid in model.spec_targets(spec):
            name = model.target_name(tid)
            if spec.kind == "function" and not model.traces_of(spec.id, tid, "impl"):
                model.errors.append(f"{spec.id}: {name} に実装のトレース（@trace / Trace:）がない")
            if not model.traces_of(spec.id, tid, "verify") and not model.yaml_verifications(spec, tid):
                model.errors.append(f"{spec.id}: {name} に検証（@verifies / Verifies: または verification）がない")


# ---------------------------------------------------------------------------
# Markdown 生成
# ---------------------------------------------------------------------------


def esc(text: str) -> str:
    return " ".join(str(text).split()).replace("|", "\\|")


def rel_link(model: Model, from_dir: Path, target: str, file: str) -> str:
    troot = next(t["root"] for t in model.targets if t["id"] == target)
    return os.path.relpath(model.root / troot / file, from_dir).replace(os.sep, "/")


def status_cell(spec_or_req) -> str:
    st = spec_or_req.status
    mark = {"implemented": "✅", "planned": "📝", "deprecated": "🚫"}[st]
    since = f" {spec_or_req.since}" if spec_or_req.since else ""
    return f"{mark} {STATUS_LABEL[st]}{since}"


HEADER = "<!-- このファイルは spec/tools/trace.py が spec/usdm/*.yaml とソースのタグから生成する。直接編集しない。 -->\n\n"


def summary_table(model: Model) -> list[str]:
    out = ["| 要求グループ | 適用する制御方式 | 要求 | 仕様 | 状態 |", "|---|---|---:|---:|---|"]
    for g in model.groups:
        reqs = list(g.all_requirements())
        specs = list(g.all_specs())
        sts = sorted({STATUS_LABEL[s.status] for s in specs} or {"—"})
        out.append(f"| {g.id} {esc(g.title)} | {model.mode_names(g.control_modes)} | {len(reqs)} | {len(specs)} | {'・'.join(sts)} |")
    return out


def gen_requirements_spec(model: Model) -> str:
    c = model.config
    out = [HEADER + f"# 要求仕様書（USDM） — {c['title']}", "",
           f"| 項目 | 内容 |", "|---|---|",
           f"| 版 | {c['version']} |",
           "| 記述方式 | USDM（Universal Specification Describing Manner）。要求 → 理由 → 説明 → 仕様の階層で書く |",
           "| 原本 | `spec/usdm/*.yaml`（本書はそこから自動生成） |",
           "| 関連文書 | [仕様書](specification.md) / [トレーサビリティマトリクス](traceability-matrix.md) |", "",
           "## 要求グループの一覧", ""]
    out += summary_table(model)
    out += ["", "凡例: ✅ 実装済 / 📝 計画（未実装） / 🚫 廃止。各行の右端は、その要求が追加された版。", ""]
    for g in model.groups:
        out += [f"## {g.id} — {g.title}", "", f"- 適用する制御方式: {model.mode_names(g.control_modes)}",
                f"- 原本: `{g.file}`", "", esc(g.summary), ""]
        for top in g.requirements:
            out += [f"### {top.id} {esc(top.text)}", "", "| 区分 | ID | 内容 | 状態 |", "|---|---|---|---|"]
            for r in top.walk():
                pad = "　" * r.depth
                label = "要求" if r.depth == 0 else "下位要求"
                out.append(f"| {pad}**{label}** | **{r.id}** | **{esc(r.text)}** | {status_cell(r) if r.depth == 0 else ''} |")
                if r.reason:
                    out.append(f"| {pad}理由 | | {esc(r.reason)} | |")
                if r.description:
                    out.append(f"| {pad}説明 | | {esc(r.description)} | |")
                for s in r.specs:
                    tgt = "" if not s.targets else f"（対象: {'・'.join(model.target_name(x) for x in s.targets)}）"
                    out.append(f"| {pad}　仕様 | {s.id} | {esc(s.text)}{tgt} | |")
            out.append("")
    return "\n".join(out).rstrip() + "\n"


def verification_summary(model: Model, spec: Spec) -> str:
    parts = []
    for t in model.spec_targets(spec):
        n = len({tr.label for tr in model.traces_of(spec.id, t, "verify")})
        if n:
            parts.append(f"{model.target_name(t)}: テスト {n} 件")
    for v in spec.verification:
        tg = "・".join(model.target_name(x) for x in v.get("targets", model.spec_targets(spec)))
        parts.append(f"{METHOD_LABEL[v['method']]}（{tg}）: {esc(v['by'])}")
    return "<br>".join(parts) or "—"


def gen_specification(model: Model) -> str:
    c = model.config
    out = [HEADER + f"# 仕様書 — {c['title']}", "",
           "| 項目 | 内容 |", "|---|---|", f"| 版 | {c['version']} |",
           "| 原本 | `spec/usdm/*.yaml`（本書はそこから自動生成） |",
           "| 関連文書 | [要求仕様書（USDM）](requirements-spec.md) / [トレーサビリティマトリクス](traceability-matrix.md) |", "",
           "要求仕様書の各仕様について、上位の要求・パラメータ・種別・検証方法をまとめる。", "",
           "- **種別**: 機能 = 実装（コード）へのトレースが必須 / 制約 = 構造や性質の制約で、検証へのトレースだけが必須",
           "- **検証方法**: ソースの `@verifies` / `Verifies:` タグから数えたテスト件数と、USDM に書いた検証手段", "",
           "## パラメータ", "", "| 名前 | 値 | 単位 | 内容 | 定義グループ |", "|---|---|---|---|---|"]
    for name, p in model.params.items():
        out.append(f"| `{name}` | {p['value']} | {p['unit']} | {esc(p['text'])} | {p['group']} |")
    out.append("")
    for g in model.groups:
        out += [f"## {g.id} — {g.title}（{model.mode_names(g.control_modes)}）", "",
                "| 仕様 ID | 仕様 | 上位の要求 | パラメータ | 種別 | 対象 | 検証方法 | 状態 |",
                "|---|---|---|---|---|---|---|---|"]
        for s in g.all_specs():
            params = "<br>".join(f"`{p}`" for p in s.params) or "—"
            tgt = "・".join(model.target_name(t) for t in model.spec_targets(s))
            kind = "機能" if s.kind == "function" else "制約"
            text = esc(s.text) + (f"<br>※ {esc(s.note)}" if s.note else "")
            out.append(f"| **{s.id}** | {text} | {s.requirement.id} | {params} | {kind} | {tgt} | "
                       f"{verification_summary(model, s)} | {status_cell(s)} |")
        out.append("")
    return "\n".join(out).rstrip() + "\n"


def trace_cell(model: Model, from_dir: Path, spec: Spec, target: str, kind: str) -> str:
    if target not in model.spec_targets(spec):
        return "対象外"
    seen, items = set(), []
    for tr in sorted(model.traces_of(spec.id, target, kind), key=lambda x: (x.file, x.line)):
        if tr.label in seen:
            continue
        seen.add(tr.label)
        items.append(f"[{esc(tr.label)}]({rel_link(model, from_dir, target, tr.file)})")
    if kind == "verify":
        items += [f"{METHOD_LABEL[v['method']]}" for v in model.yaml_verifications(spec, target)]
    return "<br>".join(items) or ("—" if spec.kind == "constraint" and kind == "impl" else "❌")


def verdict(model: Model, spec: Spec) -> str:
    if spec.status != "implemented":
        return "📝"
    for t in model.spec_targets(spec):
        if spec.kind == "function" and not model.traces_of(spec.id, t, "impl"):
            return "❌"
        if not model.traces_of(spec.id, t, "verify") and not model.yaml_verifications(spec, t):
            return "❌"
    return "✅"


def gen_traceability(model: Model) -> str:
    c = model.config
    out_dir = model.root / c["output_dir"]
    tids = [t["id"] for t in model.targets]
    out = [HEADER + f"# トレーサビリティマトリクス — {c['title']}", "",
           "| 項目 | 内容 |", "|---|---|", f"| 版 | {c['version']} |",
           "| 原本 | `spec/usdm/*.yaml` とソースの `@trace` / `@verifies`（Rust は `Trace:` / `Verifies:`）タグ |",
           "| 関連文書 | [要求仕様書（USDM）](requirements-spec.md) / [仕様書](specification.md) |", "",
           "## 1. カバレッジ", "",
           "| 実装 | 対象の仕様（実装済） | 実装へのトレースあり | 検証ありの仕様 | 未トレース |", "|---|---:|---:|---:|---:|"]
    for t in model.targets:
        specs = [s for s in model.specs.values() if s.status == "implemented" and t["id"] in model.spec_targets(s)]
        need_impl = [s for s in specs if s.kind == "function"]
        impl = [s for s in need_impl if model.traces_of(s.id, t["id"], "impl")]
        ver = [s for s in specs if model.traces_of(s.id, t["id"], "verify") or model.yaml_verifications(s, t["id"])]
        missing = len(need_impl) - len(impl) + len(specs) - len(ver)
        out.append(f"| {t['name']} | {len(specs)} | {len(impl)} / {len(need_impl)} | {len(ver)} / {len(specs)} | "
                   f"{'✅ 0' if missing == 0 else f'❌ {missing}'} |")
    planned = [s for s in model.specs.values() if s.status == "planned"]
    out += ["", f"計画中（未実装）の仕様: {len(planned)} 件。", "",
            "## 2. 縦のトレース（要求 → 仕様 → 実装 → 検証）", "",
            "仕様ごとに、実装している関数と検証しているテストを示す。リンク先はソースファイル。",
            "❌ はトレースがないこと（CI で失敗する）、— は制約のため実装トレースが不要なことを示す。", ""]
    head = "| 要求 | 仕様 | " + " | ".join(f"{model.target_name(t)} 実装 | {model.target_name(t)} 検証" for t in tids) + " | 判定 |"
    sep = "|---|---|" + "---|---|" * len(tids) + "---|"
    for g in model.groups:
        out += [f"### {g.id} — {g.title}", "", head, sep]
        for s in g.all_specs():
            cells = " | ".join(f"{trace_cell(model, out_dir, s, t, 'impl')} | {trace_cell(model, out_dir, s, t, 'verify')}" for t in tids)
            out.append(f"| {s.requirement.id} | **{s.id}** {esc(s.text)} | {cells} | {verdict(model, s)} |")
        out.append("")
    out += ["## 3. XDDP トレーサビリティマトリクス（仕様 × モジュール）", "",
            "縦軸に仕様、横軸にモジュール（コンポーネント）を並べ、関係する箇所に印を付ける。",
            "仕様を変更するときは、行を横に見て影響するモジュールを洗い出す。",
            "モジュールを変更するときは、列を縦に見て確認すべき仕様を洗い出す。", "",
            "凡例: ● 実装 / ○ 検証（テスト）。数字は関数・テストの数。", ""]
    for t in model.targets:
        comps = sorted({tr.component for tr in model.traces if tr.target == t["id"]})
        out += [f"### {t['name']}", "", "| 仕様 | " + " | ".join(comps) + " |", "|---|" + "---|" * len(comps)]
        for s in model.specs.values():
            if t["id"] not in model.spec_targets(s):
                continue
            row = []
            for comp in comps:
                imp = {tr.symbol for tr in model.traces_of(s.id, t["id"], "impl") if tr.component == comp}
                ver = {tr.label for tr in model.traces_of(s.id, t["id"], "verify") if tr.component == comp}
                cell = (f"●{len(imp)}" if imp else "") + (f" ○{len(ver)}" if ver else "")
                row.append(cell.strip())
            out.append(f"| {s.id} | " + " | ".join(row) + " |")
        out.append("")
    out += ["## 4. 逆引き（モジュール → 仕様）", "",
            "関数・テストごとに、関係する仕様を示す。コードを変更するときの影響確認に使う。", ""]
    for t in model.targets:
        out += [f"### {t['name']}", "", "| モジュール | ファイル | 関数・テスト | 種別 | 仕様 |", "|---|---|---|---|---|"]
        rows: dict[tuple, list[str]] = {}
        for tr in sorted((x for x in model.traces if x.target == t["id"]), key=lambda x: (x.component, x.file, x.line)):
            key = (tr.component, tr.file, tr.label, tr.kind)
            rows.setdefault(key, [])
            if tr.spec_id not in rows[key]:
                rows[key].append(tr.spec_id)
        for (comp, file, label, kind), ids in rows.items():
            link = rel_link(model, out_dir, t["id"], file)
            out.append(f"| {comp} | [{file}]({link}) | {esc(label)} | {'実装' if kind == 'impl' else '検証'} | {', '.join(ids)} |")
        out.append("")
    if model.warnings:
        out += ["## 5. 注意事項", ""] + [f"- {esc(w)}" for w in model.warnings] + [""]
    return "\n".join(out).rstrip() + "\n"


# ---------------------------------------------------------------------------
# 設計書への差し込みブロック
# ---------------------------------------------------------------------------

BLOCK_RE = re.compile(r"(<!-- usdm:([\w:-]+):start -->\n)(.*?)(<!-- usdm:\2:end -->)", re.S)


def render_block(model: Model, name: str, doc_dir: Path) -> str:
    out_dir = model.root / model.config["output_dir"]
    link = lambda f: os.path.relpath(out_dir / f, doc_dir).replace(os.sep, "/")
    parts = name.split(":")
    if parts[0] == "requirements":
        lines = ["| ID | 要求 | 仕様 | 状態 |", "|---|---|---|---|"]
        for g in model.groups:
            for r in g.all_requirements():
                pad = "　" * r.depth
                specs = ", ".join(s.id for s in r.specs) or "—"
                lines.append(f"| {pad}{r.id} | {esc(r.text)} | {specs} | {status_cell(r.root)} |")
        lines += ["", f"要求・理由・説明・仕様の全文は [要求仕様書（USDM）]({link('requirements-spec.md')})、"
                  f"仕様ごとの実装・検証の対応は [トレーサビリティマトリクス]({link('traceability-matrix.md')}) を参照。"
                  f"この表は `spec/usdm/*.yaml` から自動生成している。"]
        return "\n".join(lines)
    if parts[0] == "test-cases":
        target, prefix = parts[1], parts[2]
        tests = sorted((v for (t, _), v in model.tests.items() if t == target and v["id"].startswith(prefix)),
                       key=lambda v: [int(x) if x.isdigit() else x for x in re.split(r"(\d+)", v["id"])])
        head = "確かめる要求・仕様" if any(v["reqs"] for v in tests) else "検証する仕様"
        lines = [f"| ID | テスト名 | 前提・手順 | 期待値 | {head} |", "|---|---|---|---|---|"]
        for v in tests:
            name_ = v["symbol"].split(".")[-1]
            steps = ([f"前提: {esc(v['pre'])}"] if v["pre"] else []) + [f"{i}. {esc(s)}" for i, s in enumerate(v["steps"], 1)]
            exp = "<br>".join(f"・{esc(e)}" for e in v["expected"])
            lines.append(f"| {v['id']} | `{name_}`<br>{esc(v['title'])} | {'<br>'.join(steps) or '—'} | {exp} | {'<br>'.join(v['reqs'] + v['specs'])} |")
        lines += ["", "この表はテストコードのコメント（目的・前提・手順・期待値・検証する仕様）から自動生成している。"]
        return "\n".join(lines)
    if parts[0] == "test-levels":
        lines = ["| テストレベル | ID | 件数 | 内訳 |", "|---|---|---|---|"]
        for lv in model.config["test_levels"]:
            ids = level_cases(model, parts[1], lv)
            prefixes = "・".join(f"`{p}-`" for p in lv["prefixes"])
            lines.append(f"| {lv['name']} | {prefixes} | {len(ids)} | {id_ranges(ids) or '—'} |")
        lines += ["", "この表はテストコードの ID から `spec/tools/trace.py` が数えている。どのレベルにも属さない ID や、"
                  "置き場所とレベルが違うテストがあると、生成と CI が失敗する。"]
        return "\n".join(lines)
    if parts[0] == "spec-trace":
        target = parts[1]
        lines = ["| 要求 | 仕様 | 実装 | 検証 | 判定 |", "|---|---|---|---|---|"]
        for s in model.specs.values():
            if target not in model.spec_targets(s):
                continue
            impl = sorted({tr.symbol for tr in model.traces_of(s.id, target, "impl")})
            ver = sorted({tr.label for tr in model.traces_of(s.id, target, "verify")},
                         key=lambda x: [int(y) if y.isdigit() else y for y in re.split(r"(\d+)", x)])
            ver += [METHOD_LABEL[v["method"]] for v in model.yaml_verifications(s, target)]
            impl_cell = ", ".join(f"`{x}`" for x in impl) or ("—" if s.kind == "constraint" else "❌")
            lines.append(f"| {s.requirement.id} | {s.id} {esc(s.text)} | {impl_cell} | {', '.join(ver) or '❌'} | {verdict(model, s)} |")
        lines += ["", f"全実装の対応と XDDP 形式のマトリクスは [トレーサビリティマトリクス]({link('traceability-matrix.md')}) を参照。"
                  "この表は `spec/usdm/*.yaml` とソースのタグから自動生成している。"]
        return "\n".join(lines)
    model.errors.append(f"不明な生成ブロック名: {name}")
    return ""


def inject(model: Model, text: str, doc: Path) -> str:
    def repl(m: re.Match) -> str:
        return m[1] + render_block(model, m[2], doc.parent) + "\n" + m[4]

    return BLOCK_RE.sub(repl, text)


# ---------------------------------------------------------------------------
# Excel 出力
# ---------------------------------------------------------------------------


def write_xlsx(model: Model, path: Path) -> None:
    from openpyxl import Workbook
    from openpyxl.styles import Alignment, Border, Font, PatternFill, Side
    from openpyxl.utils import get_column_letter

    wb = Workbook()
    thin = Side(style="thin", color="BBBBBB")
    border = Border(left=thin, right=thin, top=thin, bottom=thin)
    head_fill = PatternFill("solid", fgColor="1F4E79")
    fills = {"要求": PatternFill("solid", fgColor="DDEBF7"), "下位要求": PatternFill("solid", fgColor="EDF4FB"),
             "理由": None, "説明": None, "仕様": None}

    def sheet(ws, headers, rows, widths, kind_col=None):
        ws.append(headers)
        for cell in ws[1]:
            cell.font = Font(bold=True, color="FFFFFF")
            cell.fill = head_fill
            cell.alignment = Alignment(vertical="center", wrap_text=True)
        for r in rows:
            ws.append(r)
        for row in ws.iter_rows(min_row=2):
            kind = row[kind_col].value if kind_col is not None else None
            for cell in row:
                cell.alignment = Alignment(vertical="top", wrap_text=True)
                cell.border = border
                if kind in ("要求", "下位要求"):
                    cell.font = Font(bold=True)
                    if fills[kind]:
                        cell.fill = fills[kind]
        for i, w in enumerate(widths, 1):
            ws.column_dimensions[get_column_letter(i)].width = w
        ws.freeze_panes = "A2"

    tids = [t["id"] for t in model.targets]
    ws = wb.active
    ws.title = "USDM"
    rows = []
    for g in model.groups:
        for r in g.all_requirements():
            kind = "要求" if r.depth == 0 else "下位要求"
            rows.append([g.id, kind, r.id, r.text, STATUS_LABEL[r.root.status], r.root.since] + [""] * (2 * len(tids)))
            if r.reason:
                rows.append([g.id, "理由", "", r.reason, "", ""] + [""] * (2 * len(tids)))
            if r.description:
                rows.append([g.id, "説明", "", " ".join(r.description.split()), "", ""] + [""] * (2 * len(tids)))
            for s in r.specs:
                cells = []
                for t in tids:
                    if t not in model.spec_targets(s):
                        cells += ["対象外", "対象外"]
                        continue
                    cells.append("\n".join(sorted({tr.symbol for tr in model.traces_of(s.id, t, "impl")})))
                    ver = sorted({tr.label for tr in model.traces_of(s.id, t, "verify")})
                    ver += [METHOD_LABEL[v["method"]] for v in model.yaml_verifications(s, t)]
                    cells.append("\n".join(ver))
                rows.append([g.id, "仕様", s.id, s.text, STATUS_LABEL[s.status], s.since] + cells)
    heads = ["グループ", "区分", "ID", "内容", "状態", "版"]
    for t in tids:
        heads += [f"{model.target_name(t)} 実装", f"{model.target_name(t)} 検証"]
    sheet(ws, heads, rows, [9, 10, 18, 70, 9, 8] + [28] * (2 * len(tids)), kind_col=1)

    for t in model.targets:
        ws = wb.create_sheet(f"TM_{t['id']}")
        comps = sorted({tr.component for tr in model.traces if tr.target == t["id"]})
        rows = []
        for s in model.specs.values():
            if t["id"] not in model.spec_targets(s):
                continue
            row = [s.id, s.text]
            for comp in comps:
                imp = {tr.symbol for tr in model.traces_of(s.id, t["id"], "impl") if tr.component == comp}
                ver = {tr.label for tr in model.traces_of(s.id, t["id"], "verify") if tr.component == comp}
                row.append(("●" if imp else "") + ("○" if ver else ""))
            rows.append(row)
        sheet(ws, ["仕様 ID", "仕様"] + comps, rows, [16, 60] + [12] * len(comps))

    ws = wb.create_sheet("パラメータ")
    sheet(ws, ["名前", "値", "単位", "内容", "グループ"],
          [[n, str(p["value"]), p["unit"], p["text"], p["group"]] for n, p in model.params.items()], [20, 12, 8, 60, 10])
    path.parent.mkdir(parents=True, exist_ok=True)
    wb.save(path)


# ---------------------------------------------------------------------------
# メイン
# ---------------------------------------------------------------------------


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2], help="リポジトリのルート")
    ap.add_argument("--check", action="store_true", help="書き込まず、生成物が最新か・トレース漏れがないかを検査する")
    ap.add_argument("--xlsx", type=Path, help="Excel ファイルも出力する")
    args = ap.parse_args()

    model = load_model(args.root)
    scan_sources(model)
    check_coverage(model)

    out_dir = args.root / model.config["output_dir"]
    outputs: dict[Path, str] = {
        out_dir / "requirements-spec.md": gen_requirements_spec(model),
        out_dir / "specification.md": gen_specification(model),
        out_dir / "traceability-matrix.md": gen_traceability(model),
    }
    for doc in model.config.get("inject", []):
        p = args.root / doc
        outputs[p] = inject(model, p.read_text(encoding="utf-8"), p)

    stale = []
    for p, text in outputs.items():
        old = p.read_text(encoding="utf-8") if p.exists() else None
        if old != text:
            stale.append(p.relative_to(args.root).as_posix())
            if not args.check:
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text(text, encoding="utf-8", newline="\n")
    if args.xlsx:
        write_xlsx(model, args.xlsx)

    n_impl = sum(1 for s in model.specs.values() if s.status == "implemented")
    print(f"要求 {len(model.requirements)} 件 / 仕様 {len(model.specs)} 件（実装済 {n_impl}）/ タグ {len(model.traces)} 件 / テスト {len(model.tests)} 件")
    for w in model.warnings:
        print(f"warning: {w}")
    for e in model.errors:
        print(f"error: {e}")
    if args.check and stale:
        for s in stale:
            print(f"error: 生成物が古い: {s}（uv run --script spec/tools/trace.py を実行してコミットする）")
        return 1
    if not args.check:
        for s in stale:
            print(f"updated: {s}")
    return 1 if model.errors else 0


if __name__ == "__main__":
    sys.exit(main())
