# 動作の説明アニメーション

制御ソフトが何をしているかを、[Manim](https://www.manim.community/) で動画にするツールです。
波形と数値は、シミュレータ（`sim_inv`）が実際に出した結果（[data/](data/)）を使います。

できあがった動画は [公開ページ](https://aztechaz357.github.io/embedded-dx-starter/animations/) で見られます（`main` への push ごとに作り直します）。

| 名前 | 内容 |
|---|---|
| `control-cycle` | 1 回の制御周期（10 ms）で、電流の計測から電圧の出力まで、値が 4 つの層を渡る順番 |
| `vf-overload` | V/f 制御の加速 → 定速 → 負荷の急変 → 過電流による遮断 |
| `overcurrent-filter` | 15 A 超えが 2 周期で終わる場合（続行）と、3 周期続く場合（遮断）の比較 |
| `vector-control` | 三相の電流を回転する d・q 軸で見ると一定になることと、負荷が増えたときの速度制御 |

`control-cycle`・`vf-overload`・`overcurrent-filter` は、処理を 10 ms ごとにまとめて行う版（シミュレータと、ASP3 を使わないファームウェア）の動作です。ASP3 を使うファームウェアは、過電流を 1 ms ごとに判定し、5 回続いたら止めます（[分け方の設計](../../embedded-inverter-blueprint-c/docs/design/rtos-task-split.md)）。

## 動画を作る

[uv](https://docs.astral.sh/uv/) が必要です。LaTeX と ffmpeg は要りません。リポジトリのルートで実行します。

```powershell
just animations
```

`tools/animations/build/` に MP4 と、全部を並べた `index.html` ができます。1 本だけ・画質を変えるときは、次のように指定します。

```powershell
just animations vf-overload --quality high
```

| 画質 | 大きさ | 用途 |
|---|---|---|
| `low` | 480p・15 fps | 作りながらの確認 |
| `medium`（既定） | 720p・30 fps | 公開ページ |
| `high` | 1080p・60 fps | 発表資料 |

Linux（WSL）では、先に次のパッケージを入れます。

```sh
sudo apt-get install build-essential pkg-config libcairo2-dev libpango1.0-dev fonts-noto-cjk
```

## 新しいアニメーションを足す

1. 元になる波形が必要なら、[recordings.py](src/inverter_animations/recordings.py) の `RECORDINGS` に名前と `sim_inv` のオプションを足し、CSV を作る（先に C 版の `just build` か Rust 版の `cargo build` が必要）

   ```sh
   uv run python -m inverter_animations.recordings
   ```

2. [scenes/](src/inverter_animations/scenes/) に、`Explainer` を継承したクラスを書く。部品は [theme.py](src/inverter_animations/theme.py) にある

   ```python
   class Example(Explainer):
       def construct(self) -> None:
           wave = load_recording("vf-overload")
           clock = ValueTracker(0.0)  # シミュレーションの時刻 [s]
           plot = Plot("電流 [A]", (0, 2.5), (0, 24), (6, 2), [(0, "0 s")], [(15, "15")])
           self.heading("見出し", "補足")
           self.play(FadeIn(plot))
           self.add(plot.trace(lambda t: wave.at("current_a", t), wave.times, clock, CURR))
           self.say("画面の下に出す説明文")
           self.advance(clock, 1.5, 4)  # 1.5 s まで、4 秒かけて進める
   ```

3. [catalog.py](src/inverter_animations/catalog.py) の `CATALOG` に足す。書き出し・公開ページ・テストの対象になる

文字は `label()` で出します。Manim の `Tex`・`MathTex`・`DecimalNumber` は LaTeX が必要なので使いません。

## テスト

```powershell
uv run pytest
```

- 説明に使う定数（過電流のしきい値・周期の数・加速の速さなど）が C 版のソースと同じこと
- `data/` の CSV が、今の `sim_inv` の出力と同じこと（ビルド済みの `sim_inv` がなければ飛ばす。CI では必ず行う）
- 全部のアニメーションが最後まで動き、説明文が画面からはみ出さないこと

制御の定数や動作を変えてこのテストが失敗したら、CSV を作り直し、説明文が今の動作に合っているかを見直してください。
