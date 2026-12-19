*** Comments ***
TOPPERS/ASP3 で動かす 1 ms・5 ms・10 ms のタスクの周期を、仮想評価ボードで確かめる（just test-asp3）。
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

No Error Should Be Logged
    Log Should Contain    ASP3 periodic tasks
    Log Should Not Contain    Unregistered
    Log Should Not Contain    command error

*** Test Cases ***
RT-01 1・5・10 ms のタスクが、決めた周期で動く
    Send    timing reset
    Run For    0.5
    Send    timing
    Period Should Be    1ms    1000    ${TOLERANCE_US}    400
    Period Should Be    5ms    5000    ${TOLERANCE_US}    80
    Period Should Be    10ms    10000    ${TOLERANCE_US}    40
    No Error Should Be Logged

RT-02 10 ms のタスクの処理が長くても、1 ms と 5 ms の周期は守られる
    Send    load 8 100
    Send    timing reset
    Run For    0.2
    Send    timing
    Period Should Be    1ms    1000    ${TOLERANCE_US}    200
    Period Should Be    5ms    5000    ${TOLERANCE_US}    40
    Period Should Be    10ms    10000    ${TOLERANCE_US}    20
    Execution Should Be At Least    10ms    8000
    No Error Should Be Logged

RT-03 処理が周期に間に合わないと、起動できなかった回数を数え、短い周期のタスクは守られる
    Send    load 15 10
    Run For    0.2
    Send    timing
    Task Should Lose Activations    10ms
    Period Should Be    1ms    1000    ${TOLERANCE_US}    200
    Period Should Be    5ms    5000    ${TOLERANCE_US}    40
    No Error Should Be Logged

RT-04 PWM の出力は止まったままである
    Run For    0.2
    ${moe}=    Execute Command    tim1 MainOutputEnabled
    Should Contain    ${moe}    False

RT-05 間違った指令は、エラーを返して無視する
    Send    load 99 1
    Log Should Contain    command error
    Send    timing
    Period Should Be    10ms    10000    ${TOLERANCE_US}    10
