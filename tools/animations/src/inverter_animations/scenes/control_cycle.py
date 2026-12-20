"""10 ms ごとの制御処理（app_tick）が、4 つの層をどう通るかを示すシーン."""

from __future__ import annotations

import numpy as np
from manim import (
    DOWN,
    LEFT,
    RIGHT,
    UP,
    Animation,
    Create,
    FadeIn,
    FadeOut,
    Line,
    ValueTracker,
    VGroup,
    always_redraw,
)

from inverter_animations import model
from inverter_animations.theme import (
    CURR,
    EDGE,
    FREQ,
    MUTED,
    TEXT,
    VOLT,
    Explainer,
    badge,
    label,
    motor,
    panel,
)
from inverter_animations.waveform import Waveform, load_recording

#: 層の名前・役割・箱の中心の高さ
LAYERS = {
    "app": ("Application 層", "状態を決める・順番を決める", 1.95),
    "mid": ("Middleware 層", "制御の計算・入出力のまとめ", 0.65),
    "hal": ("HAL 層", "ハードウェアの差を隠す窓口", -0.65),
    "hw": ("Hardware 層", "モータ・レジスタ", -1.95),
}
LANE_X = 0.55
#: 説明に使う制御周期（加速の途中）と、早回しの終わり [s]
SAMPLE_S, FAST_END_S = 0.50, 1.10


class ControlCycle(Explainer):
    """計測 → 保護 → 状態 → 周波数 → 電圧 → 出力 の順に、値が層を渡っていく."""

    def construct(self) -> None:
        """1 周期をゆっくり見せてから、早回しで繰り返す."""
        wave = load_recording("vf-overload")
        self.heading("10 ms ごとに何をしているか", "app_tick()：1 回の制御周期で、値が層を渡る順番")
        self.boxes = {key: self.layer_box(key) for key in LAYERS}
        lane = Line([LANE_X, 1.95, 0], [LANE_X, -1.95, 0], color=EDGE, stroke_width=4)
        self.play(FadeIn(VGroup(*self.boxes.values())), Create(lane), run_time=0.8)
        self.steps = VGroup()
        self.one_cycle(wave)
        self.fast_forward(wave)

    def one_cycle(self, wave: Waveform) -> None:
        """1 回の制御周期を、6 つの段階に分けて見せる."""
        i = wave.index_at(SAMPLE_S)
        current = wave.column("current_a")[i]
        before, freq = wave.column("freq_hz")[i - 1 : i + 1]
        volt = wave.column("voltage_v")[i]

        self.say("① 測る：モータの電流を、HAL 層を通して読む")
        chip = self.chip(f"{current:.2f} A", CURR, "hw")
        self.play(FadeIn(chip))
        self.carry(chip, [("hal", "read_current_a"), ("mid", "inverter_io_measure"), ("app", "")])
        self.note(f"① 電流は {current:.2f} A", CURR)

        self.say(f"② 守る：電流が {model.OC_THRESHOLD_A:.0f} A を超えていないか、最初に確かめる")
        self.carry(chip, [("mid", "oc_filter_update")])
        self.note(f"② {model.OC_THRESHOLD_A:.0f} A 以下なので正常", CURR)

        self.say("③ 決める：今の状態（停止・運転・異常）に合わせて、次の処理を選ぶ")
        self.carry(chip, [("app", "switch (state)")])
        self.play(FadeOut(chip), run_time=0.3)
        self.note("③ 状態は RUN（運転）", TEXT)

        self.say("④ 周波数：目標の 50 Hz へ、1 周期に 0.5 Hz だけ近づける")
        chip = self.chip(f"{freq:.1f} Hz", FREQ, "mid")
        self.call("mid", "vf_ramp_step", FadeIn(chip))
        self.note(f"④ {before:.1f} → {freq:.1f} Hz", FREQ)

        self.say(f"⑤ 電圧：周波数に比例した電圧を計算する（1 Hz あたり {model.V_PER_HZ:.0f} V）")
        self.play(FadeOut(chip), run_time=0.2)
        chip = self.chip(f"{volt:.0f} V", VOLT, "mid")
        self.call("mid", "vf_calc_voltage", FadeIn(chip))
        self.note(f"⑤ {model.V_PER_HZ:.0f} × {freq:.1f} = {volt:.0f} V", VOLT)

        self.say("⑥ 出す：HAL 層を通して、モータへの電圧を更新する")
        self.carry(chip, [("mid", "inverter_io_output"), ("hal", "set_pwm_voltage"), ("hw", "")])
        self.note("⑥ 出力する電圧を更新", VOLT)
        self.play(FadeOut(chip), run_time=0.3)
        self.wait(0.8)

    def fast_forward(self, wave: Waveform) -> None:
        """同じ処理の繰り返しで、モータが加速していく様子."""
        self.play(FadeOut(self.steps), run_time=0.4)
        clock = ValueTracker(SAMPLE_S)
        turns = model.integrate_angle(wave.times, wave.column("freq_hz")) * 0.1
        picture = motor(
            4.2, 0.95, 1.15, lambda: float(np.interp(clock.get_value(), wave.times, turns))
        )

        def readout() -> VGroup:
            k = wave.index_at(clock.get_value())
            rows = [
                (f"時刻　　{wave.times[k]:.2f} s", MUTED),
                (f"周波数　{wave.column('freq_hz')[k]:.1f} Hz", FREQ),
                (f"電圧　　{wave.column('voltage_v')[k]:.0f} V", VOLT),
                (f"電流　　{wave.column('current_a')[k]:.2f} A", CURR),
            ]
            group = VGroup(*(label(text, 23, color) for text, color in rows))
            group.arrange(DOWN, buff=0.17, aligned_edge=LEFT)
            return group.move_to([4.2, -1.45, 0]).align_to([3.0, 0, 0], LEFT)

        numbers = always_redraw(readout)
        self.play(FadeIn(picture), FadeIn(numbers))
        self.say("これを 1 秒に 100 回くり返すと、周波数と電圧が少しずつ上がり、モータが加速する")
        self.advance(clock, FAST_END_S, 6)
        self.say(
            "リアルタイム OS（ASP3）を使う版は、同じ処理を 3 つに分けて動かす",
            "①② を 1 ms ごと、③〜⑥ を 5 ms ごと、記録を 10 ms ごと",
            hold=4,
        )

    def layer_box(self, key: str) -> VGroup:
        """層の箱."""
        name, role, y = LAYERS[key]
        box = panel(6.2, 1.08).move_to([-3.55, y, 0])
        title = label(name, 23, bold=True).move_to([0, y + 0.2, 0])
        title.align_to(box, LEFT).shift(RIGHT * 0.25)
        sub = label(role, 16, MUTED).next_to(title, DOWN, buff=0.14, aligned_edge=LEFT)
        return VGroup(box, title, sub)

    def chip(self, text: str, color: str, layer: str) -> VGroup:
        """層の間を運ばれる値."""
        return badge(text, color, width=1.45).move_to([LANE_X, LAYERS[layer][2], 0])

    def call(self, layer: str, function: str, *animations: Animation) -> None:
        """層を光らせ、呼ばれる関数の名前を箱の右上に出す."""
        box = self.boxes[layer][0]
        shown = [box.animate.set_stroke(VOLT, 4), *animations]
        hidden = [box.animate.set_stroke(EDGE, 2)]
        if function:
            name = label(function, 17, VOLT).next_to(box.get_corner(UP + RIGHT), DOWN + LEFT, 0.17)
            shown.append(FadeIn(name))
            hidden.append(FadeOut(name))
        self.play(*shown, run_time=0.6)
        self.wait(0.6)
        self.play(*hidden, run_time=0.3)

    def carry(self, chip: VGroup, stops: list[tuple[str, str]]) -> None:
        """値を層から層へ運ぶ."""
        for layer, function in stops:
            self.call(layer, function, chip.animate.move_to([LANE_X, LAYERS[layer][2], 0]))

    def note(self, text: str, color: str) -> None:
        """右側に、終わった処理を積んでいく."""
        line = label(text, 23, color).move_to([0, 1.95 - 0.78 * len(self.steps), 0])
        line.align_to([1.75, 0, 0], LEFT)
        self.steps.add(line)
        self.play(FadeIn(line, shift=RIGHT * 0.2), run_time=0.4)
        self.wait(0.5)
