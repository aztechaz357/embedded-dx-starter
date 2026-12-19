*** Comments ***
仮想評価ボードのテスト（nucleo_g474re.robot・tuning.robot）で共通に使う変数とキーワード。

*** Settings ***
Library           ${CURDIR}/BoardLog.py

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

Send And Wait
    [Documentation]    1 行を送り、届いて実行されるまで待つ（仮想評価ボードの UART は、1 文字を渡すのに約 6 ms 掛かる）
    [Arguments]    ${line}
    Send    ${line}
    Run For    0.5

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
