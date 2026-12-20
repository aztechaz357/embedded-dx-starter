"""過電流が 3 周期続いたときだけ止める仕組み（oc_filter_update）を、2 つの場合で比べるシーン."""

from __future__ import annotations

from manim import DOWN, LEFT, RIGHT, UP, Circle, FadeIn, GrowFromEdge, Line, Rectangle, VGroup

from inverter_animations import model
from inverter_animations.theme import BG, CURR, DANGER, EDGE, MUTED, Explainer, badge, label
from inverter_animations.waveform import load_recording

#: 最初に見せる行の時刻 [s] と、見せる行の数
FIRST_S, ROWS = 1.50, 7
#: 1 A の棒の高さと、棒の下端の位置
AMP_UNIT, BASE_Y = 0.125, -2.15


class OvercurrentFilter(Explainer):
    """左は負荷がすぐ戻る場合、右は重いままの場合."""

    def construct(self) -> None:
        """2 つの場合を、10 ms ずつ順に見せる."""
        self.heading(
            "一瞬の過電流では止めない",
            f"oc_filter_update()：{model.OC_THRESHOLD_A:.0f} A 超えが"
            f" {model.OC_TRIP} 周期続いたときだけ遮断",
        )
        self.say("電流は 10 ms ごとに 1 回測る。棒 1 本が 1 回分の電流", hold=1.5)
        self.case("負荷が 30 ms で元に戻る", "vf-momentary", -3.5)
        self.case("負荷が重いまま", "vf-overload", 3.5)
        self.say("一瞬の負荷やノイズでは止まらず、本当に続く過電流だけで止まる", hold=4)
        self.say(
            f"これは 10 ms ごとに判定する版。{model.OC_TRIP} 回続くまで待つ",
            f"リアルタイム OS（ASP3）を使う版は 1 ms ごとに判定し、{model.OC_TRIP_ASP3} 回続いたら止める",
            hold=4,
        )

    def case(self, title: str, recording: str, x: float) -> None:
        """1 つの場合を見せる."""
        wave = load_recording(recording)
        counts = model.overcurrent_counts(
            wave.column("current_a"), model.OC_THRESHOLD_A, model.OC_TRIP
        )
        limit_y = BASE_Y + model.OC_THRESHOLD_A * AMP_UNIT
        base = Line([x - 3.0, BASE_Y, 0], [x + 3.0, BASE_Y, 0], color=EDGE, stroke_width=3)
        limit = Line([x - 3.0, limit_y, 0], [x + 3.0, limit_y, 0], color=DANGER, stroke_width=2)
        limit_text = label(f"{model.OC_THRESHOLD_A:.0f} A", 16, DANGER)
        limit_text.next_to(limit, UP, buff=0.07).align_to(limit, LEFT)
        name = label(title, 24, bold=True).move_to([x, 2.35, 0])
        lamps = VGroup(*(Circle(radius=0.2, color=MUTED) for _ in range(model.OC_TRIP)))
        lamps.arrange(RIGHT, buff=0.2).move_to([x + 0.8, 1.75, 0])
        lamps_text = label("続いた回数", 18, MUTED).next_to(lamps, LEFT, buff=0.3)
        self.play(FadeIn(base, limit, limit_text, name, lamps, lamps_text))

        first = wave.index_at(FIRST_S)
        tripped = False
        for k in range(first, first + ROWS):
            amp = float(wave.column("current_a")[k])
            color = MUTED if tripped else DANGER if amp > model.OC_THRESHOLD_A else CURR
            bar = Rectangle(width=0.6, height=amp * AMP_UNIT, stroke_width=0).set_fill(color, 0.9)
            bar.move_to([x - 2.2 + 0.8 * (k - first), BASE_Y, 0], aligned_edge=DOWN)
            value = label(f"{amp:.1f}", 14, BG, bold=True).next_to(bar.get_top(), DOWN, buff=0.1)
            when = label(f"{wave.times[k]:.2f} s", 13, MUTED).next_to(bar, DOWN, buff=0.12)
            moves = [GrowFromEdge(bar, DOWN), FadeIn(value, when)]
            if not tripped:
                moves += [
                    lamp.animate.set_fill(DANGER, 1 if j < counts[k] else 0)
                    for j, lamp in enumerate(lamps)
                ]
            self.play(*moves, run_time=0.5)
            if wave.states[k] == "FAULT" and not tripped:
                tripped = True
                self.result("出力を遮断", DANGER, x)
                self.say(f"{model.OC_TRIP} 回続いたので遮断。電圧を止めたので、電流は下がっていく")
                self.wait(1.5)
            elif not tripped and counts[k] > 0:
                self.say(f"15 A を超えた。続いた回数は {counts[k]} 回。まだ止めない", hold=0.8)
            elif not tripped and counts[k - 1] > 0:
                self.say("15 A 以下に戻ったので、回数を 0 に戻す", hold=1.2)
        if not tripped:
            self.result("運転を続ける", CURR, x)
            self.wait(1)

    def result(self, text: str, color: str, x: float) -> None:
        """結果の札."""
        self.play(FadeIn(badge(text, color, 2.6).move_to([x, 1.08, 0]), scale=1.2), run_time=0.4)
