"""ベクトル制御: 座標変換で電流が一定の値に見えることと、負荷が増えたときの速度制御を示すシーン."""

from __future__ import annotations

import math

import numpy as np
from manim import (
    DOWN,
    RIGHT,
    UP,
    Arrow,
    Circle,
    DashedLine,
    FadeIn,
    FadeOut,
    Line,
    ValueTracker,
    VGroup,
    always_redraw,
)

from inverter_animations import model
from inverter_animations.theme import (
    D_AXIS,
    DANGER,
    EDGE,
    FREQ,
    MUTED,
    PHASES,
    Q_AXIS,
    TEXT,
    Explainer,
    Plot,
    label,
)
from inverter_animations.waveform import Waveform, load_recording

CENTER = np.array([-3.9, 0.0, 0.0])
RADIUS = 2.05
#: 1 A の矢印の長さ
AMP_UNIT = 0.85
#: 前半で使う、落ち着いたときの時刻 [s]・周波数 [Hz]・見せる長さ [ms]
STEADY_S, FREQ_HZ, SPAN_MS = 2.40, 50.0, 40.0
#: 後半で見せる範囲と、負荷トルクをかける時刻 [s]
FROM_S, LOAD_S, TO_S = 1.40, 1.50, 2.20


def direction(angle: float) -> np.ndarray:
    """角度の向きの単位ベクトル."""
    return np.array([math.cos(angle), math.sin(angle), 0.0])


def theta(ms: float) -> float:
    """時刻 [ms] の電気角 [rad]."""
    return 2 * math.pi * FREQ_HZ * ms / 1000


def arrow(tip: np.ndarray, color: str, width: float) -> VGroup:
    """中心からの矢印（短すぎるときは何も描かない）."""
    if np.linalg.norm(tip) < 0.05:
        return VGroup()
    shaft = Arrow(CENTER, CENTER + tip, buff=0, color=color, stroke_width=width)
    return VGroup(shaft)


class VectorControl(Explainer):
    """前半は座標変換、後半は負荷トルクへの応答."""

    def construct(self) -> None:
        """前半と後半を続けて見せる."""
        wave = load_recording("vector-load-step")
        self.heading("ベクトル制御：回る電流を、止めて見る", "三相の電流 → 座標変換 → 速度制御")
        self.coordinates(wave)
        self.load_response(wave)

    def coordinates(self, wave: Waveform) -> None:
        """三相の電流と、d・q 座標で見た電流を並べる."""
        d, q = wave.at("id_a", STEADY_S), wave.at("iq_a", STEADY_S)
        clock = ValueTracker(0.0)  # [ms]

        def phases(ms: float) -> tuple[float, float, float]:
            return model.dq_to_phases(d, q, theta(ms))

        def seen(ms: float) -> tuple[float, float]:
            return model.phases_to_dq(*phases(ms), theta(ms))

        fixed = VGroup(Circle(radius=RADIUS, color=EDGE, stroke_width=2).move_to(CENTER))
        phase_angles = [k * 2 * math.pi / 3 for k in range(3)]
        for name, color, a in zip("UVW", PHASES, phase_angles, strict=True):
            fixed.add(Line(CENTER, CENTER + RADIUS * direction(a), color=color, stroke_width=1.5))
            fixed.add(label(name, 20, color).move_to(CENTER + (RADIUS + 0.25) * direction(a)))

        def phase_arrows() -> VGroup:
            values = phases(clock.get_value())
            return VGroup(
                *(
                    arrow(value * AMP_UNIT * direction(a), color, 5)
                    for value, color, a in zip(values, PHASES, phase_angles, strict=True)
                )
            )

        def total() -> VGroup:
            a = theta(clock.get_value())
            return arrow(AMP_UNIT * (d * direction(a) + q * direction(a + math.pi / 2)), TEXT, 8)

        def rotating_axes() -> VGroup:
            angle = theta(clock.get_value())
            group = VGroup()
            for name, color, a in (("d", D_AXIS, angle), ("q", Q_AXIS, angle + math.pi / 2)):
                end = CENTER + 0.84 * RADIUS * direction(a)
                group.add(DashedLine(CENTER, end, color=color, stroke_width=3))
                group.add(label(name, 22, color, bold=True).move_to(end + 0.17 * direction(a)))
            return group

        size, span, height = (5.6, 1.75), (0.0, SPAN_MS), (-2.4, 2.4)
        ticks = [(ms, f"{ms:g} ms") for ms in (0, 10, 20, 30, 40)]
        levels = [(-2, "-2"), (0, "0"), (2, "2")]
        above = Plot("外から見た電流 U・V・W [A]", span, height, size, (), levels)
        below = Plot("ロータと一緒に回って見た電流 d・q [A]", span, height, size, ticks, levels)
        above.center_at(3.4, 1.35)
        below.center_at(3.4, -1.3)
        grid = np.linspace(0, SPAN_MS, 161)
        phase_lines = [
            above.trace(lambda ms, k=k: phases(ms)[k], grid, clock, PHASES[k]) for k in range(3)
        ]
        dq_lines = [
            below.trace(lambda ms, k=k: seen(ms)[k], grid, clock, color)
            for k, color in enumerate((D_AXIS, Q_AXIS))
        ]

        arrows, vector = always_redraw(phase_arrows), always_redraw(total)
        axes = always_redraw(rotating_axes)
        self.play(FadeIn(fixed, arrows, above))
        self.add(*phase_lines)
        self.say("モータには U・V・W の 3 本の電流が流れ、それぞれ波のように増減する")
        self.advance(clock, 12, 5)
        self.play(FadeIn(vector))
        self.say(
            "3 本を合わせると、長さが同じまま回り続ける 1 本の矢印になる（白）",
            "白い矢印の長さは、3 本の合計の 2/3 にしてある",
        )
        self.advance(clock, 24, 5)
        self.play(FadeIn(axes, below))
        self.add(*dq_lines)
        self.say(
            "ロータと一緒に回る d・q の軸から見ると、矢印は止まって見える",
            "波だった電流が一定の値になるので、目標と比べて制御しやすい",
        )
        self.advance(clock, SPAN_MS, 7)
        self.say("q 軸の電流は回す力（トルク）になる。d 軸の電流は 0 に保つ", hold=3)
        moving = [arrows, vector, axes, *phase_lines, *dq_lines]
        for mobject in moving:
            mobject.clear_updaters()
        self.play(FadeOut(fixed, above, below, *moving))

    def load_response(self, wave: Waveform) -> None:
        """負荷トルクが増えたときに、速度制御が q 軸の電流を増やす様子."""
        clock = ValueTracker(FROM_S)
        size, span = (8.6, 1.75), (FROM_S, TO_S)
        ticks = [(t, f"{t:.1f} s") for t in (1.4, 1.6, 1.8, 2.0, 2.2)]
        speed = Plot(
            "速度（電気角の周波数）[Hz]", span, (47, 51), size, (), [(48, "48"), (50, "50")]
        )
        iq = Plot("q 軸の電流 [A]", span, (0, 2.8), size, ticks, [(0, "0"), (1, "1"), (2, "2")])
        speed.center_at(2.3, 1.2)
        iq.center_at(2.3, -1.4)
        target = speed.level(FREQ_HZ, MUTED)
        target_text = label("目標 50 Hz", 15, MUTED).next_to(target, UP, buff=0.07)
        target_text.align_to(target, RIGHT)
        chain = VGroup(
            label("速度が下がる", 22, FREQ),
            label("↓", 22, MUTED),
            label("q 軸の電流を増やす", 22, Q_AXIS),
            label("↓", 22, MUTED),
            label("トルクが増える", 22, Q_AXIS),
            label("↓", 22, MUTED),
            label("速度が戻る", 22, FREQ),
        ).arrange(DOWN, buff=0.22)
        chain.move_to([-5.0, 0, 0])
        mark = VGroup(
            *(
                Line(
                    plot.axes.c2p(LOAD_S, plot.y_range[0]),
                    plot.axes.c2p(LOAD_S, plot.y_range[1]),
                    color=DANGER,
                    stroke_width=2,
                )
                for plot in (speed, iq)
            )
        )
        mark_text = label("負荷をかけた", 16, DANGER)
        mark_text.next_to(speed.axes.c2p(LOAD_S, 47.4), RIGHT, buff=0.12)

        self.play(FadeIn(speed, iq, target, target_text))
        self.add(
            speed.trace(lambda t: wave.at("speed_hz", t), wave.times, clock, FREQ),
            iq.trace(lambda t: wave.at("iq_a", t), wave.times, clock, Q_AXIS),
        )
        self.say("50 Hz で回っているモータに、急に重い負荷（1 N·m）をかけると…")
        self.advance(clock, LOAD_S, 1.5)
        self.play(FadeIn(mark, mark_text))
        self.play(FadeIn(chain[0]), run_time=0.4)
        after = np.where(wave.times >= LOAD_S, wave.column("speed_hz"), np.inf)
        self.advance(clock, float(wave.times[int(np.argmin(after))]), 2.5)
        self.say("速度が目標より下がると、その差に応じて q 軸の電流を増やし、回す力を強くする")
        self.play(FadeIn(chain[1:5]), run_time=0.6)
        self.advance(clock, 1.8, 4)
        self.play(FadeIn(chain[5:]), run_time=0.4)
        self.say("負荷が重いままでも、速度は 50 Hz に戻る。電流は増えたまま負荷を支える")
        self.advance(clock, TO_S, 4)
        self.wait(2)
