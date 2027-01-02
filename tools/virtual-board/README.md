# virtual-board — 仮想評価ボードと仮想モータ

評価ボード（NUCLEO-G474RE）・三相インバータ・誘導電動機をソフトウェアで作り、**実機に書き込むのと同じファームウェア**を PC で動かします（[#43](https://github.com/aztechaz357/embedded-dx-starter/issues/43)）。
マイコンのシミュレータ [Renode](https://renode.io/)（MIT ライセンス）に、TIM1・ADC・モータのモデルを足しています。

## 使い方（Linux / WSL2）

必要なもの: [uv](https://docs.astral.sh/uv/)、[just](https://just.systems/)、ファームウェアのビルドに gcc-arm-none-eabi（[C 版の README](../../embedded-inverter-blueprint-c/README.md)）または Rust（[Rust 版の README](../../embedded-inverter-blueprint-rs/README.md)）。

```sh
(cd ../../embedded-inverter-blueprint-c && just stm32)   # C 版のファームウェアをビルド
(cd ../../embedded-inverter-blueprint-rs && just stm32)  # Rust 版のファームウェアをビルド
just install   # Renode 1.17.1 を ~/.local/opt に入れる（約 70 MB。RENODE_HOME で場所を変えられる）
just test      # C 版の自動テスト 16 件（約 50 秒）。結果は build/report.html、UART の記録は build/VB-*.csv
just test-tune # 設定値を動作中に変えられる、調整用のファームウェアの自動テスト（20 件。結果は build-tune/ と build-tune-control/）
just test-rs-tune # Rust 版の、調整用のファームウェアの自動テスト（同じ 20 件）
just test-integration-rs-tune # 波形表示ツールから、その設定値を変えるテスト（5 件）
just test-rs   # Rust 版の自動テスト（同じ 16 件）。結果は build-rs/ に出る
just test-integration      # 波形表示ツールと C 版のファームウェアをつなぐシステム統合テスト（6 件）
just test-integration-tune # 波形表示ツールから、調整用のファームウェアの設定値と、負荷トルク・外乱を変えるテストと、シナリオの実行（5 件）
just test-integration-rs   # 同じテストを Rust 版のファームウェアで行う
just test-asp3 # リアルタイム OS（ASP3）を使う C 版の自動テスト。同じ 16 件とタスクの 10 件（先に C 版のフォルダで just asp3。結果は build-asp3/ と build-asp3-tasks/）
just test-asp3-tune # ASP3 を使う、調整用のファームウェアの自動テスト（24 件。先に C 版のフォルダで just asp3-tune）
just test-integration-asp3-tune # 波形表示ツールから、その設定値と負荷トルク・外乱を変えるテストと、1 ms ごとの記録を受け取るテストと、シナリオの実行（6 件）
just run       # C 版を実時間で動かす（Rust 版は just run-rs）
```

### 波形を見ながら動かす

`just run` の間、ボードの UART は TCP のポート 3456 に、仮想モータの負荷トルクや外乱を変える窓口は 3457 につながります。別の端末（Windows 側でもよい）で波形表示ツールを起動し、画面の操作パネルから運転・停止・リセットします。

```sh
cd tools/waveform-viewer
uv run waveform-viewer --virtual-board
```

### 波形を見ながら設定値を変える

`just run` の代わりに `just run-tune` で、調整用のファームウェア（C 版）を動かします（ASP3 を使う版は `just run-asp3-tune`、Rust 版は `just run-rs-tune`）。波形表示ツールを同じようにつなぐと、左に信号の一覧（三相の電流・電圧・デューティ比やゲートの状態など 19 から、4 個まで選べます）、右に設定値の表が出ます。

- 変えられる値: V/f 比・加減速レート・電圧の上限・過電流しきい値・過電流の判定回数
- 過電流しきい値・判定回数・電圧の上限は、STOP のときだけ、起動したときの値より小さくできます
- 変えた値は保存されません。起動し直すと標準の値に戻ります
- 調整用のファームウェアは、仮想評価ボードだけで使います。**実機には書き込まないでください**

### モータの条件を変える

負荷トルク・電流センサのノイズ・電流センサのずれ・直流電圧と、4 種類の故障（軸の固定・端子の短絡・遮断信号の外れ・電流の測定不能）は、波形表示ツールの設定値の表から変えられます（運転中も変えられる。決めた時間だけ変えることもできる）。どのファームウェアでも使えます。

同じ条件とほかの条件は、`just run`・`just run-tune` の画面（Renode のモニタ）で変えます。`quit` で終わります。

| 入力 | 意味 |
|---|---|
| `sysbus.tim1.motor LoadTorque 20` | 負荷トルクを 20 N·m にする（過負荷でトリップする） |
| `sysbus.tim1.motor Locked true` | 軸を固定する |
| `sysbus.tim1.motor Shorted true` | モータの端子で U 相と V 相を短絡させる（ハードウェアの遮断が働く） |
| `sysbus.tim1.motor TripWireConnected false` | 遮断信号（PB12）の配線を外す |
| `sysbus.tim1.motor SensorOffsetU 16` | U 相の電流センサを 16 A ずらす |
| `sysbus.adc1 Stuck true` | ADC が応答しない故障にする（起動前なら初期化の失敗、運転中なら FAULT になる） |
| `sysbus.tim1.motor SpeedRpm` | 回転速度 [rpm] を表示する |
| `sysbus.tim1.motor` | 使える項目の一覧を表示する |

## 構成

| ファイル | 内容 |
|---|---|
| `nucleo_g474re.repl` | 基板の構成（番地・割り込み番号・配線） |
| `nucleo_g474re.resc` | 起動スクリプト |
| `nucleo_g474re_asp3.resc` | ASP3 を使うファームウェア用の起動スクリプト。割り込みに入ったときの CPU の状態を、実機に合わせて補う |
| `peripherals/Stm32G4Tim1.cs` | TIM1。デューティ比・MOE・ピンの設定からモータの電圧を決め、ADC の変換と更新割り込みを起こす。ブレーキ入力（PB12）でその場で遮断する |
| `peripherals/Stm32G4Adc.cs` | ADC1 の注入変換。起動の順序を守らないと応答しない |
| `peripherals/Stm32G4Rcc.cs` | クロック。設定から 170 MHz を計算し、供給していない周辺回路は動かさない |
| `peripherals/MotorConsole.cs` | 仮想モータの条件（負荷トルク・外乱・故障）を外から変える窓口。`params` と `set <名前> <値>`（`for <秒>` を付けると元に戻す）だけを受け付ける |
| `peripherals/InductionMotor.cs` | インバータの主回路・電流センサ・過電流検出回路（25 A）と、誘導電動機（T 形等価回路、4 極、0.75 kW 程度を想定） |
| `tests/` | Robot Framework のテスト。内容は [C 版のテスト設計書](../../embedded-inverter-blueprint-c/docs/design/test-design.md) 5.3.3 節（システムテスト） |

## 仮想評価ボードで分からないこと

- **実際のジッタと計算時間**: CPU の速さは近似で、`timing` の値は実機の値ではありません。
- **1 パルスごとの波形**: 電圧はキャリア 1 周期の平均で計算します。デッドタイムは 0 でないことだけを確かめ、電圧のひずみや電流のリップルは計算しません。短絡の電流も平均電圧で計算するので、遮断の速さ（計算の刻みは 5 µs）と電流の大きさは目安です。
- **電気的なこと**: 配線の誤りと発熱。電流センサのノイズと直流電圧の変動は、決めた大きさで起こせるが、実機でどれだけ起きるかは分からない。
- **モデルの誤り**: TIM1 と ADC のモデルは、リファレンスマニュアルを読んで作ったもので、実機と比べていません。モータの定数も特定の製品のものではありません。

そのため、実機でも同じ項目を確かめます。手順はテスト設計書の 10 章にあります。
