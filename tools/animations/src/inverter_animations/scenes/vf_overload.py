"""加速 → 定速 → 過負荷 → 遮断 を、実際のシミュレーション結果で見せるシーン."""

from __future__ import annotations

import numpy as np
from manim import DOWN, LEFT, RIGHT, UP, FadeIn, ValueTracker, VGroup, always_redraw

from inverter_animations import model
from inverter_animations.theme import (
    CURR,
    DANGER,
    FREQ,
    MUTED,
    STATE_COLORS,
    TEXT,
    VOLT,
    Explainer,
    Plot,
    badge,
    label,
    motor,
)
from inverter_animations.waveform import load_recording

#: 標準シナリオで、運転指令と負荷の急変が入る時刻 [s]
START_S, LOAD_S = 0.1, 1.5
STATE_TEXT = {"STOP": "STOP 停止", "RUN": "RUN 運転", "FAULT": "FAULT 異常"}
LEFT_X = -4.3


class VfOverload(Explainer):
    """左にモータと状態、右に周波数・電圧・電流の波形."""

    def construct(self) -> None:
        """時刻を進めながら、区間ごとに説明する."""
        wave = load_recording("vf-overload")
        clock = ValueTracker(0.0)
        self.heading(
            "運転から異常停止まで（V/f 制御）", "sim_inv の標準シナリオの結果を、ゆっくり再生"
        )

        size, span = (6.0, 1.2), (0.0, wave.end_s)
        ticks = [(t, f"{t:g} s") for t in (0, 0.5, 1.0, 1.5, 2.0, 2.5)]
        plots = VGroup(
            Plot("出力周波数 [Hz]", span, (0, 60), size, (), [(0, "0"), (50, "50")]),
            Plot("出力電圧 [V]", span, (0, 240), size, (), [(0, "0"), (200, "200")]),
            Plot("電流 [A]", span, (0, 24), size, ticks, [(0, "0"), (15, "15")]),
        )
        for plot, y in zip(plots, (1.85, 0.05, -1.75), strict=True):
            plot.center_at(3.3, y)
        limit = plots[2].level(model.OC_THRESHOLD_A, DANGER)
        limit_text = label("過電流のしきい値", 15, DANGER).next_to(limit, UP, buff=0.06)
        limit_text.align_to(limit, LEFT).shift(RIGHT * 0.15)
        traces = [
            plot.trace(lambda t, c=column: wave.at(c, t), wave.times, clock, color)
            for plot, column, color in zip(
                plots, ("freq_hz", "voltage_v", "current_a"), (FREQ, VOLT, CURR), strict=True
            )
        ]

        turns = model.integrate_angle(wave.times, wave.column("freq_hz")) * 0.08
        picture = motor(
            LEFT_X, 0.4, 1.3, lambda: float(np.interp(clock.get_value(), wave.times, turns))
        )

        def status() -> VGroup:
            state = wave.state_at(clock.get_value())
            return badge(STATE_TEXT[state], STATE_COLORS[state], 2.6).move_to([LEFT_X, 2.15, 0])

        def load() -> VGroup:
            heavy = clock.get_value() >= LOAD_S
            text = "負荷：重い（5 Ω）" if heavy else "負荷：ふつう（20 Ω）"
            return label(text, 22, DANGER if heavy else TEXT).move_to([LEFT_X, -1.3, 0])

        note = VGroup(
            label("矢印の速さは出力周波数のイメージ", 15, MUTED),
            label("（実際よりずっと遅くしてある）", 15, MUTED),
        ).arrange(DOWN, buff=0.08)
        note.move_to([LEFT_X, -1.95, 0])
        self.play(
            FadeIn(plots, limit, limit_text, picture, note),
            FadeIn(always_redraw(status), always_redraw(load)),
        )
        self.add(*traces)

        self.say("停止中は、周波数も電圧も 0", hold=1.0)
        self.advance(clock, START_S, 0.8)
        self.say("50 Hz の運転指令。すぐ 50 Hz にはせず、1 秒に 50 Hz の速さで上げていく")
        self.advance(clock, 0.6, 3.5)
        self.say("電圧は周波数に比例させる（1 Hz あたり 4 V）。これが「V/f 一定制御」")
        self.advance(clock, 1.1, 3.5)
        self.say("50 Hz に着いたら、そのまま一定の速さで運転を続ける")
        self.advance(clock, LOAD_S, 2.4)
        self.say("ここで負荷が急に重くなる。電圧は同じなのに、電流が一気に増える", hold=1.2)
        self.advance(clock, wave.first_time("FAULT"), 3.0)
        self.say(
            f"{model.OC_THRESHOLD_A:.0f} A 超えが {model.OC_TRIP} 周期続いたので、"
            "異常と判断して出力を遮断する",
            hold=2.5,
        )
        self.say("電圧が 0 V になり、電流も下がっていく。リセットするまで運転は再開しない")
        self.advance(clock, wave.end_s, 4.0)
        self.wait(1.5)
