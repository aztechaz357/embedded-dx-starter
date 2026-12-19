"""全シーンで共通の見た目と部品（色・文字・見出し・説明文・グラフ・モータの絵）."""

from __future__ import annotations

import math
from collections.abc import Callable, Sequence
from functools import cache

import manimpango
import numpy as np
from manim import (
    DOWN,
    LEFT,
    UP,
    Arrow,
    Axes,
    Circle,
    Dot,
    FadeIn,
    FadeOut,
    Line,
    RoundedRectangle,
    Scene,
    Text,
    ValueTracker,
    VGroup,
    VMobject,
    always_redraw,
    linear,
)

BG = "#12151b"
PANEL = "#1b2029"
EDGE = "#3a4356"
TEXT = "#e6e9ef"
MUTED = "#9aa3b2"
FREQ = "#5b8cff"
VOLT = "#f2c14e"
CURR = "#4cc9a4"
DANGER = "#ff6b6b"
#: U・V・W 相の色
PHASES = ("#ff8fa3", "#8fd694", "#7cc4ff")
D_AXIS = "#c792ea"
Q_AXIS = "#ffa657"
STATE_COLORS = {"STOP": MUTED, "RUN": CURR, "FAULT": DANGER}

#: 使う日本語フォント（先にあるものを使う。Linux は fonts-noto-cjk、Windows は標準のフォント）
FONTS = ("Noto Sans CJK JP", "BIZ UDPGothic", "Noto Sans JP", "Yu Gothic", "Meiryo")


@cache
def font() -> str:
    """このパソコンにある日本語フォントの名前."""
    installed = set(manimpango.list_fonts())
    for name in FONTS:
        if name in installed:
            return name
    raise RuntimeError(f"日本語フォントがない。どれかを入れる: {', '.join(FONTS)}")


def label(text: str, size: float = 22, color: str = TEXT, bold: bool = False) -> Text:
    """日本語の文字（LaTeX は使わない）."""
    weight = "BOLD" if bold else "NORMAL"
    return Text(text, font=font(), font_size=size, color=color, weight=weight)


def panel(width: float, height: float, color: str = EDGE) -> RoundedRectangle:
    """角の丸い枠."""
    return RoundedRectangle(
        corner_radius=0.12, width=width, height=height, color=color, stroke_width=2
    ).set_fill(PANEL, 1)


def badge(text: str, color: str, width: float = 2.0) -> VGroup:
    """塗りつぶした札（状態の表示に使う）."""
    box = RoundedRectangle(corner_radius=0.14, width=width, height=0.56, stroke_width=0)
    box.set_fill(color, 1)
    return VGroup(box, label(text, 24, BG, bold=True).move_to(box))


class Explainer(Scene):
    """見出し（上）と説明文（下）を持つシーン."""

    def setup(self) -> None:
        """背景の色と、説明文の初期値."""
        self.camera.background_color = BG
        self._caption: VGroup | None = None

    def heading(self, title: str, subtitle: str) -> None:
        """画面の上に見出しを出す."""
        head = label(title, 32, bold=True).to_corner(UP + LEFT, buff=0.3)
        sub = label(subtitle, 18, MUTED).next_to(head, DOWN, buff=0.12, aligned_edge=LEFT)
        self.play(FadeIn(head), FadeIn(sub), run_time=0.6)

    def say(self, *lines: str, hold: float = 0.0) -> None:
        """画面の下の説明文を入れ替える（1〜2 行）. hold [s] だけ止めて読む時間を取る."""
        new = VGroup(*(label(line, 25) for line in lines)).arrange(DOWN, buff=0.14)
        new.move_to(DOWN * 3.4)
        if new.width > 13.4:
            raise ValueError(f"説明文が画面からはみ出す: {lines}")
        if self._caption is not None:
            self.play(FadeOut(self._caption), run_time=0.2)
        self.play(FadeIn(new), run_time=0.3)
        self._caption = new
        if hold:
            self.wait(hold)

    def advance(self, clock: ValueTracker, t: float, seconds: float) -> None:
        """シミュレーションの時刻を t まで、seconds [s] かけて一定の速さで進める."""
        self.play(clock.animate.set_value(t), run_time=seconds, rate_func=linear)


class Plot(VGroup):
    """目盛りつきの小さなグラフ. 線は clock の時刻まで描かれ、時刻とともに伸びる."""

    def __init__(
        self,
        title: str,
        x_range: tuple[float, float],
        y_range: tuple[float, float],
        size: tuple[float, float],
        x_ticks: Sequence[tuple[float, str]] = (),
        y_ticks: Sequence[tuple[float, str]] = (),
    ) -> None:
        """枠・目盛り・題名を作る."""
        super().__init__()
        self.x_range, self.y_range = x_range, y_range
        self.axes = Axes(
            x_range=[*x_range, x_range[1] - x_range[0]],
            y_range=[*y_range, y_range[1] - y_range[0]],
            x_length=size[0],
            y_length=size[1],
            tips=False,
            axis_config={"color": EDGE, "include_ticks": False, "stroke_width": 2},
        )
        self.add(self.axes)
        for x, text in x_ticks:
            below = self.axes.c2p(x, y_range[0])
            self.add(label(text, 15, MUTED).next_to(below, DOWN, buff=0.17))
        for y, text in y_ticks:
            beside = self.axes.c2p(x_range[0], y)
            self.add(label(text, 15, MUTED).next_to(beside, LEFT, buff=0.1))
            if y != y_range[0]:
                self.add(self.level(y, EDGE, width=1))
        name = label(title, 18, MUTED).next_to(self.axes, UP, buff=0.1)
        self.add(name.align_to(self.axes, LEFT))

    def center_at(self, x: float, y: float) -> Plot:
        """軸の中心が (x, y) に来るように動かす."""
        return self.shift(np.array([x, y, 0]) - self.axes.get_center())

    def level(self, y: float, color: str, width: float = 2) -> Line:
        """横線（目盛り・しきい値）."""
        start, end = (self.axes.c2p(x, y) for x in self.x_range)
        return Line(start, end, color=color, stroke_width=width)

    def trace(
        self, f: Callable[[float], float], xs: np.ndarray, clock: ValueTracker, color: str
    ) -> VMobject:
        """F(x) の線. xs の点のうち、clock の時刻までを描く."""

        def draw() -> VMobject:
            now = float(np.clip(clock.get_value(), *self.x_range))
            shown = [x for x in xs if self.x_range[0] <= x < now] + [now]
            points = [self.axes.c2p(x, f(x)) for x in shown]
            line = VMobject(color=color, stroke_width=4)
            line.set_points_as_corners(points if len(points) > 1 else points * 2)
            return VGroup(line, Dot(points[-1], radius=0.06, color=color))

        return always_redraw(draw)


def motor(x: float, y: float, radius: float, angle: Callable[[], float]) -> VGroup:
    """回るモータの絵. angle() は回転角 [rad]."""
    center = np.array([x, y, 0.0])
    case = Circle(radius=radius, color=EDGE, stroke_width=6).set_fill(PANEL, 1).move_to(center)
    coils = VGroup(
        *(
            Dot(center + 0.84 * radius * np.array([math.cos(a), math.sin(a), 0]), color=color)
            for a, color in zip((0, 2 * math.pi / 3, 4 * math.pi / 3), PHASES, strict=True)
        )
    )

    def rotor() -> VGroup:
        tip = 0.6 * radius * np.array([math.cos(angle()), math.sin(angle()), 0])
        body = Circle(radius=0.68 * radius, color=MUTED, stroke_width=3).move_to(center)
        arrow = Arrow(center - tip, center + tip, buff=0, color=Q_AXIS, stroke_width=7)
        return VGroup(body, arrow)

    return VGroup(case, coils, always_redraw(rotor))
