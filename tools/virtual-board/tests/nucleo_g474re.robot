*** Comments ***
仮想評価ボード（NUCLEO-G474RE ＋ インバータ ＋ 誘導電動機）で、実機に書き込むのと同じファームウェアを動かす。
ファームウェアは変数 FIRMWARE で選ぶ（C 版が既定。Rust 版は just test-rs）。
ケース ID は C 版のテスト設計書 5.3.3 節に対応する。実機テスト（同 10 章）も同じ操作と合格基準を使う。

*** Settings ***
Library           ${CURDIR}/BoardLog.py
Suite Setup       Renode Suite Setup
Suite Teardown    Renode Suite Teardown
Test Setup        Create Board
Test Teardown     Renode Test Teardown
Resource          ${RENODEKEYWORDS}

*** Variables ***
${BOARD}          ${CURDIR}/../nucleo_g474re.resc
${OC_A}           15
${OC_TRIP_COUNT}    3
${FIRMWARE}       ${CURDIR}/../../../embedded-inverter-blueprint-c/build-stm32/bin/nucleo_g474re.elf
${DC_V}           320
# 制御周期の間隔 [CPU のクロック]。リアルタイム OS の ASP3 を使うファームウェアは、出力の処理の間隔（5 ms）
${CONTROL_CYCLES}    1700000
# 過電流の判定が記録の行ごとか。ASP3 を使うファームウェアは 1 ms ごとに判定し、記録の行の間で遮断する
${TRIP_BY_ROWS}    True
# 計測値は振幅の 86.6% 以上なので、電流がこの値（15 ÷ 0.866）を超えたら、どの計測も過電流になる [A]
${OC_SURE_A}      17.33

*** Keywords ***
Create Board
    Reset Emulation
    Execute Command    logLevel 2
    Execute Command    $bin=@${FIRMWARE}
    Execute Command    include @${BOARD}
    IF    not ${TRIP_BY_ROWS}    Execute Command    tim1.motor OvercurrentLevel ${OC_SURE_A}
    ${name}=    Evaluate    $TEST_NAME.split()[0]
    ${log}=    Set Variable    ${OUTPUT_DIR}/${name}.csv
    Remove File    ${log}
    Execute Command    lpuart1 CreateFileBackend @${log} true
    Open Board Log    ${log}

Run For
    [Arguments]    ${seconds}
    Execute Command    emulation RunFor "${seconds}"

Send
    [Arguments]    ${line}
    Execute Command    lpuart1 WriteLine "${line}"

Start Motor
    [Documentation]    起動して 50 Hz で運転し、加速が終わって安定するまで待つ
    Run For    0.1
    Send    run 50
    Run For    1.5

Number Of
    [Arguments]    ${property}
    ${text}=    Execute Command    ${property}
    ${value}=    Evaluate    float($text.strip())
    RETURN    ${value}

Value Should Be Between
    [Arguments]    ${property}    ${low}    ${high}
    ${value}=    Number Of    ${property}
    Should Be True    ${low} <= ${value} <= ${high}    ${property} = ${value}（${low}〜${high} のはず）

Gate Should Be Off
    ${moe}=    Execute Command    tim1 MainOutputEnabled
    Should Contain    ${moe}    False
    Value Should Be Between    tim1.motor CurrentAmplitude    0    0.001

Gate Should Be On
    ${moe}=    Execute Command    tim1 MainOutputEnabled
    Should Contain    ${moe}    True
    ${problem}=    Execute Command    tim1 OutputProblem
    Should Contain    ${problem}    none

Led Should Be
    [Arguments]    ${state}
    ${led}=    Execute Command    gpioPortA.led State
    Should Contain    ${led}    ${state}

Should Trip By Software
    [Documentation]    過電流が続いてから遮断したことを、記録の行か、掛かった時間で確かめる
    ...    時間は、必ず過電流と判定される電流を超えてから、1 ms ごとの判定 5 回分と余裕の 6 ms まで。
    ...    その電流になる前に遮断したときは、時間は -1 になる
    IF    ${TRIP_BY_ROWS}
        Trip Row Should Follow Consecutive Above    ${OC_A}    ${OC_TRIP_COUNT}
    ELSE
        Value Should Be Between    tim1.motor PeakCurrent    ${OC_A}    20
        Value Should Be Between    tim1.motor OvercurrentToShutdownMs    -1    6
    END

*** Test Cases ***
VB-01 起動したら停止状態で待つ
    Run For    0.3
    Last Row Should Be    STOP    0    0
    States Should Be    STOP
    Log Should Have No Gaps
    Gate Should Be Off
    Led Should Be    False
    ${hz}=    Execute Command    rcc BusClockHz
    Should Be Equal As Integers    ${hz.strip()}    170000000
    Value Should Be Between    tim1 CarrierHz    9999    10001

VB-02 50 Hz まで加速してモータが回る
    Start Motor
    Last Row Should Be    RUN    50    200
    Gate Should Be On
    Led Should Be    True
    Frequency Should Change By At Most    0.5
    # 同期速度 1500 rpm、線間電圧 200 V のピークは 282.8 V
    Value Should Be Between    tim1.motor SpeedRpm    1480    1500
    Value Should Be Between    tim1.motor PeakLineVoltage    279    286
    Value Should Be Between    tim1.motor PeakCurrent    2    ${OC_A}

VB-03 負荷をかけても運転を続ける
    Start Motor
    Execute Command    tim1.motor LoadTorque 5
    Run For    1
    Last Row Should Be    RUN    50    200
    Value Should Be Between    tim1.motor SpeedRpm    1380    1460
    Value Should Be Between    tim1.motor CurrentAmplitude    4    6

VB-04 停止指令で減速してゲートを遮断する
    Start Motor
    Send    stop
    Run For    1.3
    Last Row Should Be    STOP    0    0
    States Should Be    STOP    RUN    STOP
    Frequency Should Change By At Most    0.5
    Gate Should Be Off
    Led Should Be    False
    # ブレーキはないので、遮断した後は惰性で回る。定格の 10% 以下まで減速していればよい
    Value Should Be Between    tim1.motor SpeedRpm    -150    150

VB-05 過負荷で過電流トリップし、ゲートを遮断する
    Start Motor
    Execute Command    tim1.motor LoadTorque 20
    Run For    0.3
    Last Row Should Be    FAULT    0    0
    States Should Be    STOP    RUN    FAULT
    Should Trip By Software
    Gate Should Be Off
    # 計測は 10 ms ごとで、計測値は振幅の 86.6% 以上なので、電流の増え方により 1 制御周期より長く掛かる。
    # さらに、過電流が 3 周期続くまで待つ（SPEC-PROT-011）ので、2 周期（20 ms）長くなる
    IF    ${TRIP_BY_ROWS}    Value Should Be Between    tim1.motor OvercurrentToShutdownMs    0    50

VB-06 異常リセットするまで再運転しない
    Start Motor
    Execute Command    tim1.motor LoadTorque 20
    Run For    0.3
    Execute Command    tim1.motor LoadTorque 0
    Send    run 30
    Run For    0.3
    Last Row Should Be    FAULT    0    0
    Gate Should Be Off
    Send    reset
    Run For    0.2
    Last Row Should Be    STOP    0    0
    Gate Should Be Off
    Send    run 30
    Run For    1
    Last Row Should Be    RUN    30    120
    Gate Should Be On
    Value Should Be Between    tim1.motor SpeedRpm    870    900

VB-07 軸が回らないまま加速するとトリップする
    Execute Command    tim1.motor Locked true
    Start Motor
    Last Row Should Be    FAULT    0    0
    Should Trip By Software
    Gate Should Be Off

VB-08 停止中の過電流でも FAULT になる
    Run For    0.1
    Execute Command    tim1.motor SensorOffsetU 16
    Run For    0.1
    Last Row Should Be    FAULT    0    0
    States Should Be    STOP    FAULT
    Gate Should Be Off

VB-09 電流を測れなければ運転できない
    Execute Command    adc1 Stuck true
    Run For    0.1
    Log Should Contain    \# init error: gate is kept off
    Send    run 50
    Run For    0.5
    Gate Should Be Off
    Value Should Be Between    tim1.motor SpeedRpm    0    0

VB-10 CPU の異常でゲートを遮断する
    Start Motor
    Gate Should Be On
    # RAM に未定義命令（UDF）を置いて実行させる
    Execute Command    sysbus WriteDoubleWord 0x20018000 0xDE00DE00
    Execute Command    cpu PC 0x20018000
    # 止まったままだと電流が急増し、ハードウェアの遮断も働く。その前に、ソフトウェアが遮断したことを確かめる
    Run For    0.0002
    ${moe}=    Execute Command    tim1 MainOutputEnabled
    Should Contain    ${moe}    False
    Run For    0.05
    Gate Should Be Off

VB-11 不正な指令を無視し、制御周期を計測できる
    Run For    0.1
    Send    run 500
    Send    load 5
    Run For    0.3
    Log Should Contain    \# command error: simulator only
    Last Row Should Be    STOP    0    0
    Send    timing reset
    Run For    0.5
    Send    timing
    Run For    0.2
    # 仮想時間の刻みによる誤差（1% 程度）を含む。実機のジッタではない
    ${tolerance}=    Evaluate    ${CONTROL_CYCLES} // 50
    Timing Interval Should Be Within    ${CONTROL_CYCLES}    ${tolerance}
    Log Should Have No Gaps

VB-12 短絡したら、ソフトウェアを待たずに遮断する
    Start Motor
    Execute Command    tim1.motor Shorted true
    Run For    0.05
    Last Row Should Be    FAULT    0    0
    States Should Be    STOP    RUN    FAULT
    Gate Should Be Off
    # 15 A を超えてから 0.02 ms 以内に遮断し、電流は検出レベル（25 A）から大きくは増えない
    Value Should Be Between    tim1.motor OvercurrentToShutdownMs    0    0.02
    Value Should Be Between    tim1.motor PeakCurrent    25    50
    Execute Command    tim1.motor Shorted false
    # 惰性で回っているモータを 0 Hz から運転し直すと過電流になるので、軸を止めてから再運転する
    Execute Command    tim1.motor Locked true
    Send    reset
    Run For    0.2
    Last Row Should Be    STOP    0    0
    Execute Command    tim1.motor Locked false
    Send    run 30
    Run For    1
    Last Row Should Be    RUN    30    120
    Gate Should Be On

VB-13 ソフトウェアの判定にかからない遮断でも FAULT になる
    Run For    0.1
    # 検出レベルを、ソフトウェアのしきい値より低い 2 A にして、加速中の電流で遮断させる
    Execute Command    tim1.motor TripLevel 2
    Send    run 50
    Run For    0.5
    Last Row Should Be    FAULT    0    0
    States Should Be    STOP    RUN    FAULT
    Gate Should Be Off
    Value Should Be Between    tim1.motor PeakCurrent    2    3

VB-14 遮断信号の配線が外れていたら運転できない
    Execute Command    tim1.motor TripWireConnected false
    Run For    0.2
    Last Row Should Be    FAULT    0    0
    Send    reset
    Run For    0.1
    Send    run 50
    Run For    0.3
    Last Row Should Be    FAULT    0    0
    Gate Should Be Off
    Value Should Be Between    tim1.motor SpeedRpm    0    0
    Execute Command    tim1.motor TripWireConnected true
    Send    reset
    Run For    0.1
    Send    run 50
    Run For    1.5
    Last Row Should Be    RUN    50    200
    Gate Should Be On

VB-15 運転中に電流を測れなくなったら遮断する
    Start Motor
    Execute Command    adc1 Stuck true
    Run For    0.05
    Last Row Should Be    FAULT    0    0
    States Should Be    STOP    RUN    FAULT
    Gate Should Be Off
    Execute Command    adc1 Stuck false
    # 惰性で回っているモータを 0 Hz から運転し直すと過電流になるので、軸を止めてから再運転する
    Execute Command    tim1.motor Locked true
    Run For    0.1
    Send    reset
    Run For    0.1
    Last Row Should Be    STOP    0    0
    Execute Command    tim1.motor Locked false
    Send    run 30
    Run For    1
    Last Row Should Be    RUN    30    120
    Gate Should Be On
