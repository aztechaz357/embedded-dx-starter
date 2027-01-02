# waveform-viewer — リアルタイム波形表示ツール（Python）

インバータ制御ソフトの出力周波数・出力電圧・出力電流・状態を、オシロスコープのように実時間で表示するツールです（親 Issue [#44](https://github.com/aztechaz357/embedded-dx-starter/issues/44)）。
接続先は、シミュレータ（C 版・Rust 版の `sim_inv`）の標準出力・実機の UART・UDP から選べます。保存した記録（CSV）も同じ画面で再生できます。

要求・仕様は [spec/usdm/60_tool.yaml](../../spec/usdm/60_tool.yaml)（REQ-TOOL-01〜11、20）にあります。

## 進み具合

| Issue | 内容 | 状態 |
|---|---|---|
| [#47](https://github.com/aztechaz357/embedded-dx-starter/issues/47) | データ取得層（標準出力・UART・UDP、変換、リングバッファ、取得スレッド） | ✅ |
| [#48](https://github.com/aztechaz357/embedded-dx-starter/issues/48) | リアルタイム描画（3 段グラフ・状態の帯・表示幅・一時停止・FAULT トリガ） | ✅ |
| [#49](https://github.com/aztechaz357/embedded-dx-starter/issues/49) | 操作パネル（運転・停止・異常リセット・負荷抵抗） | ✅ |
| [#50](https://github.com/aztechaz357/embedded-dx-starter/issues/50) | 記録と再生（CSV の保存・読み込み・再生、PNG の保存） | ✅ |
| [#51](https://github.com/aztechaz357/embedded-dx-starter/issues/51) | テスト・CI・配布（CI の ruff・pytest、Linux・Windows、uv build） | ✅ |

![FAULT トリガで止めた画面](docs/screenshot-trigger.png)

*標準シナリオ（C 版 sim_inv）の出力を「CSV 読込」で一括で読み込み、1.54 s の過電流トリップを FAULT トリガで止めた画面。背景の色が状態（灰: STOP、緑: RUN、赤: FAULT）、赤の縦線がトリガ時刻、電流の破線が過電流しきい値 ±15 A。1 段目の右側が記録と再生、2 段目が操作パネル（記録の再生中は無効）。*

## 使い方

このフォルダで実行します。必要なのは [uv](https://docs.astral.sh/uv/) だけで、Python 3.12 と依存（`uv.lock` に固定）は最初の `uv run` が自動で入れます。Windows と Linux（WSL を含む）で動きます。

```sh
# シミュレータ（先に C 版で just build、または Rust 版で cargo build しておく）
uv run waveform-viewer --sim ../../embedded-inverter-blueprint-c/build/bin/sim_inv
uv run waveform-viewer --sim ../../embedded-inverter-blueprint-c/build/bin/sim_inv --duration 2.5

# ベクトル制御のシミュレータ（標準シナリオなしで、操作パネルから動かす）
uv run waveform-viewer --sim ../../embedded-inverter-blueprint-c/build/bin/sim_inv --control vector --manual

# 実機（UART）
uv run waveform-viewer --serial COM3 --baud 115200
# 仮想評価ボード（tools/virtual-board の just run。設定値も変えるなら just run-tune）
uv run waveform-viewer --virtual-board

# UDP（既定ポート 50000）
uv run waveform-viewer --udp

# 記録の再生（保存した CSV、または sim_inv の出力）
uv run waveform-viewer --file waveform.csv
uv run waveform-viewer --file waveform.csv --speed 0
```

`--sim` はシミュレータを `--realtime --duration <秒>` で起動します（既定 0 = 止めるまで）。ウィンドウを閉じると、シミュレータも終了します。

| オプション | 意味 |
|---|---|
| `--virtual-board [場所]` | 仮想評価ボードの UART（3456 番）と、負荷トルクや外乱を変える窓口（3457 番）につなぐ。場所を省くと、この PC |
| `--window 秒` | 表示する時間幅（1〜60、既定 5）。画面の「表示幅」でも変えられる |
| `--no-trigger` | FAULT への遷移で止めない（画面の「FAULT でトリガ」でも切り替えられる） |
| `--speed 倍率` | 記録の再生の速さ（実時間の倍率、既定 1。0 は待たずに一度に読み込む）。`--file` と画面の「CSV 読込」で使う |
| `--manual` | シミュレータを標準シナリオなしで起動し、操作パネルの指令だけで動かす（`--sim` のとき） |
| `--control vf\|vector` | シミュレータの制御方式（既定 vf。`--sim` のとき） |
| `--scenario 名前` | テンプレートの名前か、テストシナリオのファイルを開く（`--sim`・`--virtual-board` のとき。シミュレータは `--manual` で起動する）。`--headless` と一緒なら、1 回実行して合否を返す |
| `--headless` | 画面を開かず、受信した件数と最新のサンプルを 1 秒ごとに表示する（Ctrl+C で終了） |

### 画面の操作

- **流れる表示**: 最新の時刻から表示幅の分をさかのぼって描きます（20 fps 以上）。3 段のグラフの時間軸は連動します。
- **一時停止 / 再開**: 一時停止中も受信は続けます。止めている間は、マウスのホイールで拡大、ドラッグで移動、右クリックで全体表示ができます。
- **FAULT トリガ**: 状態が FAULT に変わると、その前 1 s・後 1 s を待ってから止めます。取得元が先に終わったときは、届いた分で止めます。「再開」で次のトリガを待ちます。
- **全体**: 受信・読み込みしたデータ全体（最大 600 s 分）を止めて表示します。「再開」で流れる表示に戻ります。

### 記録と再生

1 段目の右側のボタンで、波形を残したり見直したりします。

- **CSV 保存**: 表示中の波形（流れる表示なら表示幅の分、止めているならその内容）を、`sim_inv` と同じ CSV 形式（`time_s,state,freq_hz,voltage_v,current_a`）で保存します。全部を残すときは、先に「全体」を押します。
- **PNG 保存**: 表示中の 3 段のグラフを画像で保存します。
- **CSV 読込**: 保存した CSV や `sim_inv` の出力を読み込み、隣で選んだ速さ（一括・×1・×2・×5・×10）で再生します。今の接続は止まり、操作パネルは無効になります。FAULT トリガも受信のときと同じように働くので、一括で読み込むと過電流トリップの前後で止まります。
- `sim_inv` の出力を読み込んで全体を保存すると、元のファイルと 1 バイトも変わりません。ベクトル制御の出力は 8 列のうち始めの 5 列だけを読むので、保存すると 5 列になります。

```sh
# シミュレーションの結果を、後から画面で見る
../../embedded-inverter-blueprint-c/build/bin/sim_inv > result.csv
uv run waveform-viewer --file result.csv --speed 0
```

### 操作パネル

2 段目のボタンで、接続先に指令（`sim_inv` と同じ形式: `run <Hz>` / `stop` / `reset` / `load <Ω>`）を送ります。

- **運転**: 「目標周波数」の値で運転します。**停止**は減速して止め、**異常リセット**は FAULT を STOP に戻します。
- **負荷抵抗の変更**: シミュレーションの条件なので、シミュレータにつないでいるときだけ使えます（UART・UDP では無効、仮想評価ボードでは隠れる）。ベクトル制御では、代わりに設定値の表の「負荷トルク」を使います。
- 送り先は、シミュレータなら標準入力、UART ならそのポート、UDP なら最後にデータを送ってきた相手です。
- 過電流で止まった直後は電流が大きく、すぐに異常リセットすると再び FAULT になります。負荷抵抗を戻し、電流が下がってからリセットします。

### 変数の選択

`sim_inv`（C 版・Rust 版）につなぐと、グラフの左に信号の一覧が、**ディジタル信号・アナログ信号・変数**に分かれて出ます。チェックを付けた信号が波形に出ます。選べる数は接続先が決め、シミュレータでは 32 個（一覧のすべて）、調整用のファームウェアでは 4 個までです。「すべて選ぶ」「すべて外す」で、まとめて変えられます。

![変数を選んだ画面](docs/screenshot-variables.png)

*目標周波数・運転指令・過電流の判定が続いた回数を選び、負荷抵抗を 5 Ω に下げて FAULT で止めた画面。判定が 2 回続き、3 回目で止まったことが分かる。*

- 単位が同じグラフがあれば重ねて描き（例: 目標周波数は出力周波数のグラフ）、なければ下にグラフを足します。
- ディジタル信号（ゲート・運転指令・異常停止など）は、1 つのグラフの中で段を分けて描きます。

  ![ディジタル信号とアナログ信号を選んだ画面](docs/screenshot-signals.png)

  *ベクトル制御で、運転指令・ゲート・異常停止と、三相の電流・発生トルクを 1 ms ごとに観測した画面。途中で負荷トルクを 2 N·m にした。*
- 出力周波数・出力電圧・電流は、いつも 3 段のグラフに出ているので、外せません。
- 選んだ時刻からの波形が出ます。後から別の変数を足しても、それまでの波形は残ります。
- ベクトル制御では、d 軸・q 軸の電流や積分項、三相の電流と電圧、モータの機械角・発生トルクなども選べます。一覧の下の欄で、計測の間隔を 10 ms から 1 ms に変えられます（3 段のグラフの値は、いつも 10 ms ごと）。1 ms では、残しておける時間は 60 s 分です。
- 「変数を CSV 保存」は、選んだ変数の表示中の範囲を、今までの CSV とは別のファイルに保存します（1 行目は `time_s` と変数の名前）。

![ベクトル制御を調整する画面](docs/screenshot-vector.png)

*ベクトル制御で、q 軸電流とその目標・回転速度を 1 ms ごとに計測した画面。負荷トルク 2 N·m をかけて回転が落ち、速度制御の積分ゲインを 5 → 30 に上げると、速く目標に戻る。*

### 設定値の表

![設定値の表と変更の縦線](docs/screenshot-parameters.png)

*加速の途中で加減速レートを 20 → 100 Hz/s に、50 Hz に達した後で V/f 比を 4 → 3 V/Hz に変えた画面。抵抗の 51 Ω は、範囲の外なので断られている。*

`sim_inv`（C 版・Rust 版）につなぐと、グラフの右に設定値の表が出ます。シミュレーションを止めずに値を変え、結果を波形で確かめられます。

- 入力欄に新しい値を入れて「変更」（または Enter）を押すと、次の制御周期から反映されます。「標準」は、つないだときの値に戻します。
- 変えた時刻に青い縦線が引かれ、1 段目に名前と変更前後の値が出ます。
- 範囲の外の値や、接続先が断った値は、赤い文字で理由が出ます。値は変わりません。
- 過電流しきい値・判定回数・電圧の上限・q 軸電流の上限は、STOP のときだけ、起動したときの値より安全な側にだけ変えられます。
- 変えた値は保存されません。調整用でないファームウェア・UDP・記録の再生では、表は出ません。

例（加速の変化を見る）: `--manual` で起動 → 「加減速レート」を 20 に変更 → 「運転」→ 途中で 100 に変更すると、周波数の傾きが変わります。

例（標準シナリオの後に復帰を試す）: 1.54 s で FAULT → 負荷抵抗を 20 にして「変更」→ 電流が下がったら「異常リセット」→「運転」。

### 評価ボードの設定値を変える

仮想評価ボードで調整用のファームウェア（[tools/virtual-board](../virtual-board/README.md) の `just run-tune`）を動かしてつなぐと、シミュレータと同じように、信号を選び、設定値を変えられます。信号は、三相の電流・電圧・デューティ比、ゲートの状態など 19 あります。通信の速さに限りがあるので、同時に選べるのは 4 個までです。値は 10 ms ごとなので、三相の波形を見るときは、目標周波数を 10 Hz 以下にします。負荷と外乱は、次の節の「仮想モータ」で変えます。モータの定数は、Renode の画面で変えます。

![仮想評価ボードにつないで調整した画面](docs/screenshot-board.png)

*過電流しきい値を 6 A に下げて 40 Hz で運転し、V/f 比を 3 V/Hz にした後、負荷トルク 5 N·m を掛けた画面。電流が増え、過電流の判定が 3 回続いたところで FAULT になって止まった。*

### 仮想評価ボードの負荷と外乱を変える

`--virtual-board` でつなぐと、設定値の表の下の「仮想モータ」に次の条件が出ます。波形を見ながら、運転中も FAULT の後も変えられます。

| 条件 | 範囲 | 内容 |
|---|---|---|
| 負荷トルク | 0〜30 N·m | 定格の目安は約 5 N·m。20 N·m では回れずに止まる |
| 電流センサのノイズ | 0〜20 A | U 相と V 相の測定値に、±この値の範囲で、測るたびに違う値を足す。W 相は 2 つから計算するので、最大 2 倍になる |
| 電流センサのずれ | -20〜20 A | U 相の測定値に足す |
| 直流電圧 | 0〜400 V | 起動したときは 320 V |
| 軸の固定 | 0・1 | 1 で、モータの軸が回らなくなる |
| 端子の短絡 | 0・1 | 1 で、モータの U 相と V 相の端子がつながる。ハードウェアの遮断が働く |
| 遮断信号の外れ | 0・1 | 1 で、過電流の遮断信号の配線が外れる |
| 電流の測定不能 | 0・1 | 1 で、AD 変換が終わらなくなり、電流を測れない |

「戻さない」の欄に時間を入れて「変更」を押すと、その時間だけ変えて元に戻します（0.001〜60 秒）。

![負荷トルクを変えた画面](docs/screenshot-load.png)

*50 Hz・負荷トルク 5 N·m の運転中に、負荷トルクを 20 N·m に変えた画面。点線が変えた時刻で、約 0.07 秒後に過電流の保護で FAULT になった。*

![ノイズと電圧の低下を起こした画面](docs/screenshot-disturb.png)

*負荷トルクを 5 N·m にした後、電流センサのノイズ 3 A を 0.3 秒、直流電圧の低下（320 → 200 V）を 0.5 秒だけ起こした画面。元に戻った時刻にも縦線が出る。電圧が戻る瞬間に、電流が大きく揺れている。*

- 変えた時刻の縦線は、波形と 20 ms ほどずれることがあります（仮想モータとファームウェアで、時刻の数え始めが違うため）。
- FAULT から戻すときは、負荷トルクを 0 にして、モータが止まってから「異常リセット」と「運転」を押します。
- 窓口につながらないときは、表の場所に理由が出ます。波形はそのまま見られます。
- 実機（`--serial`）につないだときは、出ません。

### テンプレートで動かす

よくある動かし方を、選ぶだけで実行できます。シミュレータなら、評価ボードの準備は要りません。

1. `--manual` を付けてシミュレータにつなぐ（ステップ応答は `--control vector`）
2. 右下の「テンプレートを選ぶ」から選ぶ。説明と状態遷移図が出る
3. 「実行」を押す。見るための信号が自動で波形に加わり、終わると合否が出る

```sh
uv run waveform-viewer --sim ../../embedded-inverter-blueprint-c/build/bin/sim_inv --manual --control vector
uv run waveform-viewer --sim ../../embedded-inverter-blueprint-c/build/bin/sim_inv --scenario load_ramp_trip             # 始めから開いておく
uv run waveform-viewer --sim ../../embedded-inverter-blueprint-c/build/bin/sim_inv --headless --scenario load_ramp_trip  # 画面なしで 1 回実行する
```

![ステップ応答のテンプレートを実行した画面](docs/screenshot-template-step.png)

*「単位ステップ応答（揺れながら収まる）」を実行した画面。回転速度（緑）が目標の 1 Hz を行き過ぎ、倒立振子のように揺れながら収まる。*

![負荷を段階的に上げるテンプレートを実行した画面](docs/screenshot-template-trip.png)

*「負荷を段階的に上げてトリップ」を実行した画面。負荷を 1 秒ごとに重くし、電流が 15 A を超えたところで FAULT になって止まった。「全体」を押して、始めから表示している。*

| 名前 | 内容 | V/f 制御 | ベクトル制御 | 仮想評価ボード |
|---|---|---|---|---|
| `start_stop` | 起動 → 一定の速度 → 停止 | ✅ | ✅ | ✅ |
| `load_ramp_trip` | 負荷を段階的に上げてトリップ | ✅ | | |
| `trip_recovery` | トリップ → 異常リセット → 再運転 | ✅ | | |
| `step_response` | 単位ステップ応答（標準のゲイン） | | ✅ | |
| `step_response_oscillating` | 単位ステップ応答（揺れながら収まる） | | ✅ | |
| `load_step` | 負荷トルクの急変と速度の回復 | | ✅ | |
| `board_load_ramp_trip` | 負荷トルクを段階的に上げてトリップ | | | ✅ |
| `overload` | 急な過負荷でトリップ | | | ✅ |
| `disturbance` | 短い外乱に耐える | | | ✅ |
| `short_circuit` | 端子の短絡と復帰 | | | ✅ |
| `sensor_failure` | 電流を測れない故障 | | | ✅ |

- **自分のテストケースを作る**: 「複製して編集」で別のファイルに写し、エディタで数値や段階を直します。保存すると、画面が自動で読み直します。書き方は次の節にあります。
- **一覧に足す**: [scenarios/](scenarios/) にファイルを置いて起動し直すと、`接続先` に書いた接続先の一覧に出ます。
- 終わると停止し、変えた設定値は始める前の値に戻ります。
- トリップで終わった後は、「異常リセット」を押してから次を実行します。
- 「FAULT でトリガ」が有効だと、トリップの 1 秒後に波形が止まります。`trip_recovery` の続きを見るときは、チェックを外しておきます。

### テストシナリオを実行する

負荷の変動や外乱の順序と、正しい動きを、UML の状態遷移図（Mermaid の文字）で描き、仮想評価ボードかシミュレータで実行します。次の文字が、GitHub でも波形表示ツールでも図で見えます（[scenarios/overload.mmd](scenarios/overload.mmd)）。

```mermaid
stateDiagram-v2
    %% 定格の負荷では運転を続け、過負荷では過電流の保護で止まることを確かめる
    [*] --> 加速 : run 50
    加速 --> 無負荷 : when freq_hz >= 50
    加速 --> 不合格 : after 3 s
    無負荷 --> 定格負荷 : after 0.5 s / load_nm = 5
    定格負荷 --> 不合格 : when state == FAULT
    定格負荷 --> 過負荷 : after 1.0 s / load_nm = 20
    過負荷 --> 合格 : when state == FAULT
    過負荷 --> 不合格 : after 0.5 s
    合格 --> [*]
    不合格 --> [*]
```

```sh
uv run waveform-viewer --virtual-board --scenario scenarios/overload.mmd             # 画面で開く
uv run waveform-viewer --virtual-board --headless --scenario scenarios/overload.mmd  # 画面なしで 1 回実行する
```

![テストシナリオを実行した画面](docs/screenshot-scenario.png)

*過負荷の例を実行した画面。右下の図で、緑が今の段階、青が通った段階。波形の黄色の縦線が、段階に入った時刻。*

- `--virtual-board` か `--sim` でつなぐと、設定値の表の下に「シナリオを開く」「実行」「中止」「結果を保存」が出ます。
- 赤い「✕ 不合格」は、その段階から不合格に移るきっかけです。不合格になると、その段階の箱が赤くなります。
- エディタでファイルを書き直すと、画面が自動で読み直します（実行中を除く）。書き方の誤りは、行の番号と理由が出ます。
- 「結果を保存」は、段階に入った時刻ときっかけを CSV に保存します。波形は、今までの「CSV 保存」で保存します。

1 つの状態が 1 段階です。矢印には「きっかけ / すること」を書きます。矢印が複数あるときは、先に書いたものから調べます。

| 書き方 | 意味 |
|---|---|
| `after 1.0 s` | その段階に入ってから 1.0 秒後（0〜600 秒） |
| `when freq_hz >= 50` | 波形の値が条件に合ったとき。`freq_hz`・`voltage_v`・`current_a` と、調整用のファームウェアでは変数の一覧の名前を使える。比べ方は `>=` `<=` `>` `<` `==` `!=` |
| `when state == FAULT` | 状態が STOP・RUN・FAULT になったとき |
| `run 50`・`stop`・`reset` | 運転・停止・異常リセット |
| `load_nm = 5` | 仮想モータの条件を変える（`load_nm`・`noise_a`・`offset_a`・`dc_v`）。故障（`locked`・`shorted`・`trip_wire_off`・`adc_stuck`）は、1 で起こし、0 で直す |
| `speed_kp = 0.1` | シミュレータの設定値を変える（設定値の表の名前。「STOP のときだけ」の値は変えられない） |
| `noise_a = 3 for 0.2 s` | 0.2 秒だけ変えて、元に戻す（仮想評価ボードだけ） |
| `run 50, load_nm = 2` | することを並べる |
| `合格 --> [*]`・`不合格 --> [*]` | 終わりの段階。着いたほうが結果になる |
| `%% 題名: 応答を見る` | テンプレートの一覧に出す名前 |
| `%% 接続先: vf, vector, board` | 実行できる接続先（V/f 制御・ベクトル制御・仮想評価ボード）。書かなければ、どこでも試せる |
| `%% 表示: speed_hz, iq_ref_a` | 実行するときに波形に出す変数 |

- STOP のときだけ始められます。書き方・名前・範囲を先に調べ、誤りがあれば、何も変えずに理由を出します。
- 終わったとき・中止したとき（Ctrl+C）は、停止指令を送り、条件を始める前の値に戻します。接続が切れたときは戻せないので、そのことを表示します。
- 例は、前の節のテンプレートです（[scenarios/](scenarios/)）。
- 終了コードは、合格が 0、不合格・中止・異常が 1、書き方の誤りが 2 です。自動テストに使えます。
- 波形を見てから指令を送るので、起こる時刻は数十 ms 遅れ、実行のたびに少し変わります。`for` の長さは変わりません。
- 実機（`--serial`）では実行できません。

### 1 ms ごとの記録

ASP3 を使う調整用のファームウェア（`just run-asp3-tune`）は、過電流を 1 ms ごとに判定し、約 5 ms で止めます。10 ms ごとの波形では見えないので、1 ms ごとの電流を 0.5 秒分ためて、後から送ります。つなぐと、変数の一覧の下に操作が出ます。

![FAULT の前後を 1 ms ごとに見た画面](docs/screenshot-capture.png)

*加速の途中で負荷トルクを 20 N·m にして、FAULT になった前後を拡大した画面。白い点が 1 ms ごとの値で、電流がしきい値（破線）の近くで揺れ、判定が 4 回で戻ることを繰り返した後、5 回続いて止まったことが分かる。*

- 「1 ms の記録」にチェックを付けておくと、FAULT の前 400 ms と後 100 ms が自動で届き、白い線で重なります。一時停止か「FAULT でトリガ」で止めて、マウスのホイールで拡大します。
- 「今を記録」は、押した時刻の前後を送らせます。
- 届き終わるまで約 1.7 秒（変数を選んでいるときは約 5 秒）掛かります。その間に起きた FAULT は、1 ms ごとの記録に残りません。
- 「記録を CSV 保存」は、届いた記録を別のファイルに保存します（1 行目は `time_s,current_a,oc_count`）。画面に残るのは、いちばん新しい記録だけです。

## 構成

```mermaid
flowchart LR
    subgraph SRC["取得元（sources.py）: 共通インタフェース Source"]
        P["ProcessSource<br/>sim_inv の標準出力"]
        S["SerialSource<br/>UART（pyserial）<br/>MotorSource<br/>仮想モータの窓口"]
        U["UdpSource<br/>UDP"]
        F["FileSource<br/>記録の再生（recording.py）"]
    end
    ACQ["Acquisition<br/>取得スレッド（acquisition.py）"]
    PARSE["parse_line / LineSplitter<br/>行 → Sample（samples.py）"]
    BUF["SampleBuffer<br/>リングバッファ 600 s 分（buffer.py）"]
    CTL["DisplayController<br/>表示範囲・状態の帯・一時停止・トリガ（display.py）"]
    VIEW["WaveformWindow<br/>pyqtgraph の画面（gui.py）"]
    PANEL["ControlPanel<br/>操作パネル（gui.py）"]
    CMD["commands.py<br/>指令の文字列"]
    P & S & U & F -->|行| ACQ
    PANEL --> CMD -->|send| ACQ -->|"標準入力 / UART / UDP"| SRC
    ACQ --> PARSE --> BUF
    BUF -->|snapshot| CTL -->|Frame| VIEW
    VIEW -->|"save_csv（表示中の Frame）"| CSV[("CSV / PNG")]
```

| モジュール | 役割 | 仕様 |
|---|---|---|
| `sources.py` | 取得元の共通インタフェース `Source`（start / lines / stop / send）と、標準出力・UART・UDP の実装（記録の再生は `recording.py`）。仮想モータの窓口 `MotorSource` | SPEC-TOOL-006、009、025 |
| `samples.py` | 1 行を `Sample` に変換。ヘッダ・壊れた行・途中で切れた行は捨てる。断片を行に組み立てる | SPEC-TOOL-007 |
| `buffer.py` | スレッドから安全に使えるリングバッファ。一杯のときだけ古い順に捨てて数える | SPEC-TOOL-008 |
| `acquisition.py` | 描画と別のスレッドで取得し、件数（受信・変換・破棄）を数える。仮想モータとの接続も持つ | SPEC-TOOL-007、008、022、026 |
| `parameters.py` | 設定値の一覧・変更の記録・結果を、接続先の返事（`#` で始まる行）から作る | SPEC-TOOL-015〜017 |
| `variables.py` | 変数の一覧と、選んだ変数の波形（`@` で始まる行）。CSV の保存 | SPEC-TOOL-018〜020、022 |
| `captures.py` | 1 ms ごとの記録（`^` で始まる行）。CSV の保存 | SPEC-TOOL-023、024 |
| `commands.py` | 指令（run / stop / reset / load / params / set / vars / watch / capture / quit）の文字列を作り、範囲の外の値を送る前に止める | SPEC-TOOL-009、010 |
| `scenario.py` | テストシナリオ（Mermaid の状態遷移図）を読み、検査する | SPEC-TOOL-029、051 |
| `templates.py` | `scenarios/` のテンプレートを並べ、名前で探す | SPEC-TOOL-051 |
| `scenario_run.py` | シナリオを専用のスレッドで実行し、終わったら条件を元に戻す。結果の保存 | SPEC-TOOL-030〜032、034、050 |
| `scenario_view.py` | テンプレートの一覧とシナリオの操作 `ScenarioPanel`、状態遷移図 `DiagramView` | SPEC-TOOL-033、034、052 |
| `recording.py` | CSV の保存（`save_csv`）と、記録を時刻に合わせて再生する取得元 `FileSource` | SPEC-TOOL-011 |
| `display.py` | 表示の判断（GUI に依存しない）: 表示範囲・状態の区間・一時停止・FAULT トリガ・全体表示。画面なしでテストできる | SPEC-TOOL-001、003〜005、011 |
| `gui.py` | pyqtgraph（Qt）の画面。`display.py` が決めた内容を 50 ms ごとに描くだけ。操作パネル `ControlPanel`、記録の保存・読み込み | SPEC-TOOL-001〜005、009〜012 |
| `__main__.py` | 起動オプションで接続先（または再生する記録）を選び、画面を開く | SPEC-TOOL-006、011 |

WSL で画面を出すには WSLg（Windows 11 の WSL 2 に標準で入っています）が必要です。画面を出せない環境では `--headless` を使います。

### 配布

```sh
uv build                                  # dist/ に wheel と sdist を作る
uv tool install dist/waveform_viewer-*.whl  # waveform-viewer コマンドとして入れる（uv run なしで起動できる）
```

## 開発

```sh
uv run pytest --cov        # テスト＋カバレッジ（GUI 以外で 80 % 未満なら失敗）
uv run ruff check .        # 静的検査
uv run ruff format .       # 整形（CI は --check で検査）
```

- テストは、C 版・Rust 版と同じテストレベル（JSTQB）に分けています。

<!-- usdm:test-levels:tool:start -->
| テストレベル | ID | 件数 | 内訳 |
|---|---|---|---|
| コンポーネントテスト | `UT-` | 108 | UT-ACQ 4、UT-BUF 5、UT-CLI 2、UT-CPT 3、UT-DSP 11、UT-GUI 11、UT-PNL 13、UT-PRM 6、UT-REC 5、UT-SCN 13、UT-SCV 6、UT-SMP 8、UT-SND 3、UT-SRC 8、UT-TCMD 3、UT-VAR 7 |
| コンポーネント統合テスト | `IT-` | 4 | IT-ACQ 2、IT-GUI 2 |
| システムテスト | `ST-`・`VB-`・`TN-`・`RT-` | 3 | ST-CLI 3 |
| システム統合テスト | `SIT-` | 16 | SIT-TOOL 16 |
| 受け入れテスト | `AT-` | 1 | AT-TOOL 1 |
| 静的な検査（テストレベルではない） | `SA-` | 0 | — |

この表はテストコードの ID から `spec/tools/trace.py` が数えている。どのレベルにも属さない ID や、置き場所とレベルが違うテストがあると、生成と CI が失敗する。
<!-- usdm:test-levels:tool:end -->

- システム統合テスト（`tests/test_system_integration.py`）と受け入れテスト（`tests/test_acceptance.py`）は、本物の相手につなぎます。`sim_inv` は C 版（`just build`）と Rust 版（`cargo build`）のビルド済みのものを使い、なければ飛ばします。
- ファームウェアとつなぐテスト（SIT-TOOL-04・05・09〜14）は、[tools/virtual-board](../virtual-board/README.md) の `just test-integration`・`just test-integration-rs`・`just test-integration-tune`・`just test-integration-asp3-tune`・`just test-integration-rs-tune` で動かします。
- 環境変数 `SIT_REQUIRED`（例: `c,rs,board`）を設定すると、相手がないときに飛ばさずに失敗します（CI で使います）。
- 画面のテストは、画面を出さない Qt（`QT_QPA_PLATFORM=offscreen`）で動きます。
- カバレッジの対象と下限は `pyproject.toml` の `[tool.coverage]` にあります。画面（`gui.py`）は対象外で、スモークテストで確かめます。

### CI

`.github/workflows/ci.yml` の `tool` ジョブが、push と PR のたびに Linux（ubuntu-24.04）と Windows で次を実行します。

| 手順 | 内容 |
|---|---|
| `uv sync --frozen` | `uv.lock` のとおりに依存を入れる（ロックが古ければ失敗） |
| `ruff format --check` / `ruff check` | 整形と静的検査 |
| `pytest --cov` | テストとカバレッジ（GUI 以外 80 % 以上）。Linux では C 版と Rust 版の `sim_inv` をビルドして、システム統合テストと受け入れテストも動かす |
| `waveform-viewer --help` ほか | `uv run` で起動できること（記録の再生、Linux では実物の `sim_inv` を `--headless` で 1 s 受信） |
| `uv build` | 配布物（wheel・sdist）を作れること |

テストの各関数の上には、C 版・Rust 版と同じ形式（目的・技法・手順・期待値・Verifies）でコメントを書いています。
`spec/tools/trace.py` がこのコメントを読み、トレーサビリティマトリクスに載せます。
