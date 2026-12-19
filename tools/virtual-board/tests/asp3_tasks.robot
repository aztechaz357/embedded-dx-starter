*** Comments ***
TOPPERS/ASP3 で動かす 1 ms・5 ms・10 ms のタスクの周期と、処理が間に合わないときの動作を、仮想評価ボードで
確かめる（just test-asp3-tasks）。モータの制御は、ASP3 を使わない版と同じテスト（nucleo_g474re.robot）で確かめる。
CPU の速さは近似なので、許容範囲（20 us）は、実機のジッタの合格基準ではない。

*** Settings ***
Library           ${CURDIR}/Asp3Log.py
Suite Setup       Renode Suite Setup
Suite Teardown    Renode Suite Teardown
Test Setup        Create Board
Test Teardown     Renode Test Teardown
Resource          ${RENODEKEYWORDS}

*** Variables ***
${BOARD}           ${CURDIR}/../nucleo_g474re_asp3.resc
${FIRMWARE}        ${CURDIR}/../../../embedded-inverter-blueprint-c/build-asp3/bin/nucleo_g474re_asp3.elf
${TOLERANCE_US}    20

*** Keywords ***
Create Board
    Reset Emulation
    Execute Command    logLevel 3
    Execute Command    $bin=@${FIRMWARE}
    Execute Command    include @${BOARD}
    ${name}=    Evaluate    $TEST_NAME.split()[0]
    ${log}=    Set Variable    ${OUTPUT_DIR}/${name}.txt
    Remove File    ${log}
    Execute Command    lpuart1 CreateFileBackend @${log} true
    Open Asp3 Log    ${log}
    Run For    0.05

Run For
    [Arguments]    ${seconds}
    Execute Command    emulation RunFor "${seconds}"

Send
    [Documentation]    1 行を送り、受け付けられるまで待つ
    [Arguments]    ${line}
    Execute Command    lpuart1 WriteLine "${line}"
    Run For    0.15

Set Load
    [Documentation]    10 ms のタスクの処理を、指定した回数だけ長くする（ファームウェアの変数に直接書く）
    [Arguments]    ${ms}    ${runs}
    ${us}=    Evaluate    int(${ms}) * 1000
    Execute Command    sysbus WriteDoubleWord `sysbus GetSymbolAddress "g_test_load_us"` ${us}
    Execute Command    sysbus WriteDoubleWord `sysbus GetSymbolAddress "g_test_load_runs"` ${runs}

Load Should Continue
    [Documentation]    長くする回数が残っている（＝処理が間に合っていない間に確かめた）
    ${runs}=    Execute Command    sysbus ReadDoubleWord `sysbus GetSymbolAddress "g_test_load_runs"`
    Should Be True    int($runs.strip(), 16) > 0

Output Should Be
    [Arguments]    ${enabled}
    ${moe}=    Execute Command    tim1 MainOutputEnabled
    Should Contain    ${moe}    ${enabled}

No Error Should Be Logged
    Log Should Contain    time_s,state
    Log Should Not Contain    Unregistered
    Log Should Not Contain    command error

*** Test Cases ***
RT-01 運転中も、1・5・10 ms のタスクが決めた周期で動く
    Send    run 50
    Run For    1.2
    Send    timing reset
    Run For    0.5
    Send    timing tasks
    Output Should Be    True
    Period Should Be    1ms    1000    ${TOLERANCE_US}    400
    Period Should Be    5ms    5000    ${TOLERANCE_US}    80
    Period Should Be    10ms    10000    ${TOLERANCE_US}    40
    No Error Should Be Logged

RT-02 10 ms のタスクの処理が長くても、1 ms と 5 ms の周期は守られる
    Set Load    8    100
    Send    timing reset
    Run For    0.2
    Send    timing tasks
    Load Should Continue
    Period Should Be    1ms    1000    ${TOLERANCE_US}    200
    Period Should Be    5ms    5000    ${TOLERANCE_US}    40
    Period Should Be    10ms    10000    ${TOLERANCE_US}    20
    Execution Should Be At Least    10ms    8000
    No Error Should Be Logged

RT-03 処理が周期に間に合わないと、起動できなかった回数を数え、短い周期のタスクは守られる
    Set Load    15    10
    Run For    0.2
    Send    timing tasks
    Task Should Lose Activations    10ms
    Period Should Be    1ms    1000    ${TOLERANCE_US}    200
    Period Should Be    5ms    5000    ${TOLERANCE_US}    40
    No Error Should Be Logged

RT-04 停止している間は、PWM の出力が止まったままである
    Run For    0.2
    Output Should Be    False

RT-05 ASP3 にない指令は、エラーを返して無視する
    Send    load 8 100
    Log Should Contain    command error
    Send    timing tasks
    Period Should Be    10ms    10000    ${TOLERANCE_US}    10

RT-06 10 ms の処理が間に合わないときも、運転と停止の指令を受け付ける
    Set Load    15    200
    Send    run 5
    Run For    0.3
    Output Should Be    True
    Send    stop
    Run For    0.4
    Load Should Continue
    Output Should Be    False

RT-07 PWM の更新割り込みは、制御とタスクの切り替えに長く待たされない
    Set Load    8    200
    Send    run 50
    Run For    1.2
    Send    timing reset
    Run For    0.2
    Send    timing tasks
    Period Should Be    pwm    100    ${TOLERANCE_US}    1500
