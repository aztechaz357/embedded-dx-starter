# waveform-viewer — リアルタイム波形表示ツール（Python）

インバータ制御ソフトの出力周波数・出力電圧・出力電流・状態を、オシロスコープのように実時間で表示するツールです（親 Issue [#44](https://github.com/aztechaz357/embedded-dx-starter/issues/44)）。
接続先は、シミュレータ（C 版・Rust 版の `sim_inv`）の標準出力・実機の UART・UDP から選べます。

要求・仕様は [spec/usdm/60_tool.yaml](../../spec/usdm/60_tool.yaml)（REQ-TOOL-01〜05）にあります。

## 進み具合

| Issue | 内容 | 状態 |
|---|---|---|
| [#47](https://github.com/aztechaz357/embedded-dx-starter/issues/47) | データ取得層（標準出力・UART・UDP、変換、リングバッファ、取得スレッド） | ✅ |
| [#48](https://github.com/aztechaz357/embedded-dx-starter/issues/48) | リアルタイム描画 | 未着手 |
| [#49](https://github.com/aztechaz357/embedded-dx-starter/issues/49) | 操作パネル | 未着手 |
| [#50](https://github.com/aztechaz357/embedded-dx-starter/issues/50) | 記録と再生 | 未着手 |
| [#51](https://github.com/aztechaz357/embedded-dx-starter/issues/51) | テスト・CI・配布 | 未着手 |

描画ができるまでは、受信した件数と最新のサンプルを 1 秒ごとに表示します。

## 使い方

このフォルダで実行します（[uv](https://docs.astral.sh/uv/) が依存を自動で入れます）。

```sh
# シミュレータ（先に C 版で just build、または Rust 版で cargo build しておく）
uv run waveform-viewer --sim ../../embedded-inverter-blueprint-c/build/bin/sim_inv
uv run waveform-viewer --sim ../../embedded-inverter-blueprint-c/build/bin/sim_inv --duration 2.5

# 実機（UART）
uv run waveform-viewer --serial COM3 --baud 115200

# UDP（既定ポート 50000）
uv run waveform-viewer --udp
```

`--sim` はシミュレータを `--realtime --duration <秒>` で起動します（既定 0 = 止めるまで）。Ctrl+C で終了します。

## 構成

```mermaid
flowchart LR
    subgraph SRC["取得元（sources.py）: 共通インタフェース Source"]
        P["ProcessSource<br/>sim_inv の標準出力"]
        S["SerialSource<br/>UART（pyserial）"]
        U["UdpSource<br/>UDP"]
    end
    ACQ["Acquisition<br/>取得スレッド（acquisition.py）"]
    PARSE["parse_line / LineSplitter<br/>行 → Sample（samples.py）"]
    BUF["SampleBuffer<br/>リングバッファ 600 s 分（buffer.py）"]
    VIEW["描画（#48）"]
    P & S & U -->|行| ACQ
    ACQ --> PARSE --> BUF
    BUF -->|snapshot| VIEW
```

| モジュール | 役割 | 仕様 |
|---|---|---|
| `sources.py` | 取得元の共通インタフェース `Source`（start / lines / stop）と 3 種類の実装 | SPEC-TOOL-006 |
| `samples.py` | 1 行を `Sample` に変換。ヘッダ・壊れた行・途中で切れた行は捨てる。断片を行に組み立てる | SPEC-TOOL-007 |
| `buffer.py` | スレッドから安全に使えるリングバッファ。一杯のときだけ古い順に捨てて数える | SPEC-TOOL-008 |
| `acquisition.py` | 描画と別のスレッドで取得し、件数（受信・変換・破棄）を数える | SPEC-TOOL-007、008 |
| `__main__.py` | 起動オプションで接続先を選ぶ | SPEC-TOOL-006 |

## 開発

```sh
uv run pytest --cov      # テスト（sim_inv がビルド済みなら、実物との結合テストも動く）
uv run ruff check .      # 静的検査
uv run ruff format .     # 整形
```

テストの各関数の上には、C 版・Rust 版と同じ形式（目的・技法・手順・期待値・Verifies）でコメントを書いています。
`spec/tools/trace.py` がこのコメントを読み、トレーサビリティマトリクスに載せます。
