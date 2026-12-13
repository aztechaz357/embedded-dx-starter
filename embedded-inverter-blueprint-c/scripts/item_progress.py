"""アイテム（親 Issue）別の進捗表: 累計・日次・週次の計画 / 実績 / 次に必要な伸び。

generate_charts.py から使う（標準ライブラリのみ）。計算は projects-insights-kit の
「アイテム別の進捗表」と同じ定義:

- アイテム = この Project に入っている Issue のうち、サブ Issue（この Project にあるもの）を持つもの
- 実績 = 末端のサブ Issue（さらにサブ Issue を持たないもの）の 完了した見積 / 全体の見積 [%]
         見積が 1 件も無ければ件数で計算。親 Issue 自身が完了していれば 100%
- 計画 = 開始日〜完了予定日の営業日に直線で引いた計画で、今日の朝に到達しているべき進捗率
- 日次 / 週次 = 1 / 5 営業日分の計画の伸び・実績の伸び・次に必要な伸び
- 営業日 = 土日・日本の祝日・設定した休日を除く日
"""

from __future__ import annotations

import csv
import datetime as dt
import html
import json
import math
from pathlib import Path

ITEM_HISTORY_DAYS = 15  # アイテム別の実績は直近 15 日分だけ保存（週次の比較に 5 営業日前が要る）
README_START = "<!-- item-progress:start -->"
README_END = "<!-- item-progress:end -->"


# =========================================================================== calendar


def _nth_monday(year: int, month: int, n: int) -> dt.date:
    first = dt.date(year, month, 1)
    return first + dt.timedelta(days=(7 - first.weekday()) % 7 + 7 * (n - 1))


def japan_holidays(year: int) -> set[dt.date]:
    """日本の祝日（2020 年以降の規定）。外部 API を使わずに計算する。春分・秋分は 1980〜2099 年の近似式。"""
    if year < 1980 or year > 2099:
        return set()
    D = lambda m, d: dt.date(year, m, d)  # noqa: E731
    y = year - 1980
    spring = int(20.8431 + 0.242194 * y - y // 4)
    autumn = int(23.2488 + 0.242194 * y - y // 4)
    hs = {D(1, 1), _nth_monday(year, 1, 2), D(2, 11), D(3, spring), D(4, 29), D(5, 3), D(5, 4),
          D(5, 5), _nth_monday(year, 9, 3), D(9, autumn), D(11, 3), D(11, 23)}
    if year >= 2020:
        hs.add(D(2, 23))  # 天皇誕生日
    special = {2020: [D(7, 23), D(7, 24), D(8, 10)], 2021: [D(7, 22), D(7, 23), D(8, 8)]}
    hs.update(special.get(year) or [_nth_monday(year, 7, 3), D(8, 11), _nth_monday(year, 10, 2)])
    for h in sorted(hs):  # 振替休日
        if h.weekday() == 6:
            d = h + dt.timedelta(days=1)
            while d in hs:
                d += dt.timedelta(days=1)
            hs.add(d)
    for h in sorted(hs):  # 国民の休日（祝日に挟まれた平日）
        d = h + dt.timedelta(days=1)
        if d not in hs and d + dt.timedelta(days=1) in hs and d.weekday() != 6:
            hs.add(d)
    return hs


class Calendar:
    def __init__(self, use_japan_holidays: bool = True, extra_holidays: list | None = None):
        self.japan = use_japan_holidays
        self.holidays = {dt.date.fromisoformat(str(d)) for d in (extra_holidays or [])}
        self._years: set[int] = set()

    def is_bday(self, d: dt.date) -> bool:
        if self.japan and d.year not in self._years:
            self._years.add(d.year)
            self.holidays |= japan_holidays(d.year)
        return d.weekday() < 5 and d not in self.holidays

    def count(self, start: dt.date, end: dt.date) -> int:
        """start..end（両端含む）の営業日数。"""
        n, d = 0, start
        while d <= end:
            n += self.is_bday(d)
            d += dt.timedelta(days=1)
        return n

    def elapsed(self, start: dt.date, today: dt.date) -> int:
        """start から today の前日までの営業日数（= 今朝の時点で消化した日数）。"""
        return self.count(start, today - dt.timedelta(days=1)) if today > start else 0

    def add(self, start: dt.date, bdays: int) -> dt.date:
        """start から bdays 営業日後の日。"""
        d, left = start, math.ceil(bdays)
        while left > 0:
            d += dt.timedelta(days=1)
            left -= self.is_bday(d)
        return d

    def back(self, start: dt.date, bdays: int) -> dt.date:
        """start から bdays 営業日前の日。"""
        d, left = start, bdays
        while left > 0:
            d -= dt.timedelta(days=1)
            left -= self.is_bday(d)
        return d


# =========================================================================== Project items → アイテム


def issue_ref(content: dict) -> str | None:
    repo = (content.get("repository") or {}).get("nameWithOwner")
    return f"{repo}#{content['number']}" if repo and content.get("number") else None


def _is_under(ref: str, root: str, parent_of: dict) -> bool:
    seen = set()
    while ref in parent_of and ref not in seen:
        seen.add(ref)
        ref = parent_of[ref]
        if ref == root:
            return True
    return False


def build_items(items: list[dict], fields: dict, done_names: list[str]) -> list[dict]:
    """Project のアイテム（GraphQL の結果を整形したもの）から、親 Issue ごとのスナップショットを作る。

    items の各要素: {"type", "content": {number,title,url,state,repository,assignees,parent}, "values": {field: value}}
    戻り値の各要素: {ref,title,url,assignees,start,due,action,actual}（Project の並び順）
    """
    done_set = {s.casefold() for s in done_names}
    status_field, est_field = fields["status"], fields["estimate"]

    def est(it):
        v = it["values"].get(est_field)
        return v if isinstance(v, (int, float)) and v > 0 else None

    def is_done(it):
        s = it["values"].get(status_field)
        return (isinstance(s, str) and s.casefold() in done_set) or it["content"].get("state") == "CLOSED"

    by_ref, parent_of = {}, {}
    for it in items:
        if it.get("type") != "ISSUE":
            continue
        c = it["content"]
        ref = issue_ref(c)
        if not ref:
            continue
        by_ref[ref.lower()] = it
        if c.get("parent"):
            p = issue_ref(c["parent"])
            if p:
                parent_of[ref.lower()] = p.lower()
    parents = {p for p in parent_of.values() if p in by_ref}

    out = []
    for key, it in by_ref.items():
        if key not in parents:
            continue
        c, v = it["content"], it["values"]
        if is_done(it):
            actual = 100.0
        else:
            leaves = [by_ref[r] for r in by_ref if r not in parents and _is_under(r, key, parent_of)]
            with_est = [i for i in leaves if est(i)]
            if with_est:
                actual = sum(est(i) for i in with_est if is_done(i)) / sum(est(i) for i in with_est) * 100
            else:
                actual = sum(1 for i in leaves if is_done(i)) / len(leaves) * 100 if leaves else 0.0
        out.append({
            "ref": issue_ref(c), "title": c.get("title", ""), "url": c.get("url", ""),
            "assignees": [a["login"] for a in ((c.get("assignees") or {}).get("nodes") or [])],
            "start": v.get(fields["start_date"]), "due": v.get(fields["due_date"]),
            "action": v.get(fields["action"]) or "", "actual": round(actual, 1),
        })
    return out


# =========================================================================== 保存（スナップショット・履歴）


def load_items(path: Path) -> list[dict]:
    return json.loads(path.read_text(encoding="utf-8")) if path.exists() else []


def save_items(path: Path, items: list[dict]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(items, ensure_ascii=False, indent=2) + "\n", encoding="utf-8",
                    newline="\n")


def load_item_history(path: Path) -> dict[str, dict[str, float]]:
    """{date_iso: {ref: actual}}"""
    hist: dict[str, dict[str, float]] = {}
    if path.exists():
        with path.open(encoding="utf-8", newline="") as f:
            for r in csv.DictReader(f):
                hist.setdefault(r["date"], {})[r["ref"]] = float(r["actual"])
    return hist


def save_item_history(path: Path, hist: dict[str, dict[str, float]], today: dt.date,
                      items: list[dict]) -> dict[str, dict[str, float]]:
    """今日の実績で上書きし、直近 ITEM_HISTORY_DAYS 日分だけ残して保存する。"""
    hist = dict(hist)
    hist[today.isoformat()] = {it["ref"]: it["actual"] for it in items}
    keep = sorted(hist)[-ITEM_HISTORY_DAYS:]
    hist = {d: hist[d] for d in keep}
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="\n") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(["date", "ref", "actual"])
        for d in keep:
            for ref, actual in hist[d].items():
                w.writerow([d, ref, actual])
    return hist


# =========================================================================== 計算


def linear_plan(cal: Calendar, start: dt.date, due: dt.date, day: dt.date) -> float:
    """開始日〜完了予定日を営業日で直線に引いた計画で、day の朝に到達しているべき進捗率 [%]。"""
    n = cal.count(start, due)
    if n <= 0:
        return 100.0
    return min(100.0, cal.elapsed(start, day) / n * 100)


def past_actual(hist: dict[str, dict[str, float]], ref: str, on_or_before: dt.date) -> float | None:
    """on_or_before 以前で最も新しい、そのアイテムの実績 [%]。"""
    for d in sorted(hist, reverse=True):
        if d <= on_or_before.isoformat() and ref in hist[d]:
            return hist[d][ref]
    return None


def _date(s) -> dt.date | None:
    try:
        return dt.date.fromisoformat(str(s)) if s else None
    except ValueError:
        return None


def compute_rows(items: list[dict], hist: dict[str, dict[str, float]], cal: Calendar,
                 today: dt.date) -> list[dict]:
    prev1, prev5 = cal.back(today, 1), cal.back(today, 5)
    next1, next5 = cal.add(today, 1), cal.add(today, 5)
    rows = []
    for no, it in enumerate(items, 1):
        actual = float(it["actual"])
        row = {**it, "no": no, "actual": actual}
        a1, a5 = past_actual(hist, it["ref"], prev1), past_actual(hist, it["ref"], prev5)
        row["d_actual"] = None if a1 is None else round(actual - a1, 1)
        row["w_actual"] = None if a5 is None else round(actual - a5, 1)
        start, due = _date(it.get("start")), _date(it.get("due"))
        if start and due:
            plan = linear_plan(cal, start, due, today)
            row.update(
                plan=round(plan, 1), diff=round(actual - plan, 1),
                d_plan=round(plan - linear_plan(cal, start, due, prev1), 1),
                d_need=round(max(0.0, linear_plan(cal, start, due, next1) - actual), 1),
                w_plan=round(plan - linear_plan(cal, start, due, prev5), 1),
                w_need=round(max(0.0, linear_plan(cal, start, due, next5) - actual), 1),
            )
        rows.append(row)
    return rows


def mark(diff: float) -> str:
    return "🟢" if diff >= 0 else ("🟡" if diff > -10 else "🔴")


# =========================================================================== 表示


def _pct(x):
    return "-" if x is None else f"{x:.1f}%"


def _plus(x):
    return "-" if x is None else (f"+{x:.1f}" if x >= 0 else f"{x:.1f}")


def _cells(r: dict) -> list[str]:
    if "plan" in r:
        return [_pct(r["plan"]), _pct(r["actual"]), f"{mark(r['diff'])} {_plus(r['diff'])}",
                _plus(r["d_plan"]), _plus(r["d_actual"]), _plus(r["d_need"]),
                _plus(r["w_plan"]), _plus(r["w_actual"]), _plus(r["w_need"])]
    return ["-", _pct(r["actual"]), "日付が未入力", "-", _plus(r["d_actual"]), "-",
            "-", _plus(r["w_actual"]), "-"]


def _short_ref(r: dict, one_repo: bool) -> str:
    return "#" + r["ref"].split("#")[1] if one_repo else r["ref"]


HEADERS = ["No.", "アイテム", "担当者", "開始日", "完了予定日", "累計 計画", "累計 実績", "差",
           "日次 計画", "日次 実績", "次の1日で必要", "週次 計画", "週次 実績", "次の1週で必要",
           "Action"]
LEGEND = ("差: 🟢 計画どおりか先行 / 🟡 10 ポイント未満の遅れ / 🔴 10 ポイント以上の遅れ。"
          "計画は営業日（土日・祝日・設定した休日を除く）で計算。"
          "日次・週次の実績は前の営業日（5 営業日前）の記録があるときに出ます。")


def render_markdown(rows: list[dict], today: dt.date, demo: bool = False) -> str:
    lines = [f"**基準日: {today.isoformat()}（朝の時点）**" + ("　※ デモデータ" if demo else ""), ""]
    if not rows:
        lines.append("（サブ Issue を持つ Issue がこの Project にありません。"
                     "親 Issue とサブ Issue を Project に入れると表示されます）")
        return "\n".join(lines)

    def cell(s):
        return str(s).replace("|", "\\|").replace("\r", "").replace("\n", " ")

    one_repo = len({r["ref"].split("#")[0] for r in rows}) == 1
    lines += ["| " + " | ".join(HEADERS) + " |",
              "|---:|---|---|---|---|---:|---:|---|---:|---:|---:|---:|---:|---:|---|"]
    for r in rows:
        ref = _short_ref(r, one_repo)
        item = f"[{cell(ref)}]({r['url']}) {cell(r['title'])}" if r.get("url") else \
            f"{cell(ref)} {cell(r['title'])}"
        who = ", ".join(f"@{a}" for a in r["assignees"]) or "-"
        lines.append(f"| {r['no']} | {item} | {who} | {r.get('start') or '-'} | "
                     f"{r.get('due') or '-'} | " + " | ".join(_cells(r))
                     + f" | {cell(r.get('action') or '') or '-'} |")
    lines += ["", LEGEND]
    return "\n".join(lines)


def render_html(rows: list[dict], today: dt.date, demo: bool = False) -> str:
    e = html.escape
    out = [f'<p class="asof">基準日: {today.isoformat()}（朝の時点）'
           + ("　<span class=\"demo\">デモデータ</span>" if demo else "") + "</p>"]
    if not rows:
        out.append("<p>サブ Issue を持つ Issue がこの Project にありません。</p>")
        return "\n".join(out) + "\n"
    one_repo = len({r["ref"].split("#")[0] for r in rows}) == 1
    out += ['<div class="table-wrap"><table class="items">', "<thead>",
            '<tr><th rowspan="2">No.</th><th rowspan="2">アイテム</th><th rowspan="2">担当者</th>'
            '<th rowspan="2">開始日</th><th rowspan="2">完了予定日</th>'
            '<th colspan="3">累計</th><th colspan="3">日次</th><th colspan="3">週次</th>'
            '<th rowspan="2">Action</th></tr>',
            "<tr><th>計画</th><th>実績</th><th>差</th><th>計画</th><th>実績</th><th>次の1日で必要</th>"
            "<th>計画</th><th>実績</th><th>次の1週で必要</th></tr>", "</thead>", "<tbody>"]
    for r in rows:
        ref = e(_short_ref(r, one_repo))
        item = (f'<a href="{e(r["url"])}">{ref}</a> {e(r["title"])}' if r.get("url")
                else f"{ref} {e(r['title'])}")
        who = e(", ".join(f"@{a}" for a in r["assignees"]) or "-")
        cells = "".join(f'<td class="num">{e(c)}</td>' for c in _cells(r))
        out.append(f'<tr><td class="num">{r["no"]}</td><td>{item}</td><td>{who}</td>'
                   f'<td>{e(r.get("start") or "-")}</td><td>{e(r.get("due") or "-")}</td>'
                   f'{cells}<td>{e(r.get("action") or "-")}</td></tr>')
    out += ["</tbody>", "</table></div>", f'<p class="legend">{e(LEGEND)}</p>']
    return "\n".join(out) + "\n"


def inject_readme(path: Path, markdown: str) -> bool:
    """README の <!-- item-progress:start --> 〜 <!-- item-progress:end --> の間を置き換える。"""
    if not path.exists():
        return False
    text = path.read_text(encoding="utf-8")
    s, t = text.find(README_START), text.find(README_END)
    if s < 0 or t < s:
        return False
    new = text[: s + len(README_START)] + "\n" + markdown.rstrip() + "\n" + text[t:]
    if new != text:
        path.write_text(new, encoding="utf-8", newline="\n")
    return True
