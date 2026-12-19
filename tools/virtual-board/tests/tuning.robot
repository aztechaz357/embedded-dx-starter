*** Comments ***
調整用のファームウェア（nucleo_g474re_tune・nucleo_g474re_asp3_tune）で、設定値と変数の指令を確かめる
（just test-tune・just test-asp3-tune）。
運転と保護は、調整用でないファームウェアと同じテスト（nucleo_g474re.robot）でも確かめる。

*** Settings ***
Suite Setup       Renode Suite Setup
Suite Teardown    Renode Suite Teardown
Test Setup        Create Board
Test Teardown     Renode Test Teardown
Resource          ${RENODEKEYWORDS}
Resource          ${CURDIR}/board.resource

*** Test Cases ***
TN-01 設定値と変数の一覧を返す間も、記録の行が抜けない
    Run For    0.1
    Send And Wait    params
    Send And Wait    vars
    Log Should Contain    \# param v_per_hz 4 0.5 8 V/Hz any
    Log Should Contain    \# param oc_threshold_a ${OC_A} 1 ${OC_A} A stop
    Log Should Contain    \# param oc_trip_count ${OC_TRIP_COUNT} 1 ${OC_TRIP_COUNT} 回 stop
    Log Should Contain    \# end params
    Log Should Contain    \# max 4
    Log Should Contain    \# end vars
    Log Should Have No Gaps
    Last Row Should Be    STOP    0    0

TN-02 運転中に加減速レートと V/f 比を変えると、出力が変わる
    Run For    0.1
    Send    run 50
    Run For    0.2
    Send And Wait    set accel_rate_hz_s 100
    Log Should Contain    \# ok set accel_rate_hz_s 100
    Frequency Should Change By At Most    1
    Frequency Should Reach Step    1
    Run For    1
    Last Row Should Be    RUN    50    200
    Send And Wait    set v_per_hz 3
    Last Row Should Be    RUN    50    150
    Gate Should Be On
    Log Should Have No Gaps

TN-03 範囲の外の値と、運転中の保護の値の変更を断る
    Run For    0.1
    Send And Wait    set oc_threshold_a 16
    ${too_many}=    Evaluate    int(${OC_TRIP_COUNT}) + 1
    Send And Wait    set oc_trip_count ${too_many}
    Log Should Contain    \# error set oc_threshold_a 範囲は 1〜15 A です: 16
    Log Should Contain    \# error set oc_trip_count 範囲は 1〜${OC_TRIP_COUNT} 回 です: ${too_many}
    Send    run 50
    Run For    1.5
    Send And Wait    set oc_threshold_a 5
    Log Should Contain    \# error set oc_threshold_a STOP のときだけ変えられます（今は RUN）
    Log Should Not Contain    \# ok set
    Last Row Should Be    RUN    50    200
    # 断った値は使われず、標準のしきい値で遮断する
    Execute Command    tim1.motor LoadTorque 20
    Run For    0.3
    Last Row Should Be    FAULT    0    0
    Should Trip By Software

TN-04 下げた過電流しきい値で FAULT になり、ゲートを遮断する
    Run For    0.1
    Send And Wait    set oc_threshold_a 3
    Log Should Contain    \# ok set oc_threshold_a 3
    Send    run 50
    Run For    1.5
    Last Row Should Be    FAULT    0    0
    IF    ${TRIP_BY_ROWS}    Trip Row Should Follow Consecutive Above    3    ${OC_TRIP_COUNT}
    Gate Should Be Off
    Value Should Be Between    tim1.motor PeakCurrent    3    ${OC_A}

TN-05 変数を 4 個選んでも、記録の行が抜けず、送る量が UART の速さに収まる
    Run For    0.1
    Send And Wait    watch freq_hz,voltage_v,current_a,target_hz
    Log Should Contain    \# ok watch freq_hz,voltage_v,current_a,target_hz
    Send    run 50
    Run For    1.5
    Last Row Should Be    RUN    50    200
    Log Should Have No Gaps
    Watched Rows Should Match Csv    freq_hz    voltage_v    current_a
    # 画面は設定値の一覧を 1 s ごとに頼むので、それも足して確かめる
    Send And Wait    params
    Run For    0.5
    Log Should Have No Gaps
    Uart Load Should Be Below    115200
    Send And Wait    watch freq_hz,voltage_v,current_a,target_hz,run_cmd
    Log Should Contain    \# error watch 一度に選べるのは 4 個までです

TN-06 いちばん長い指令と返事でも、ASP3 のタスクのスタックに余裕がある
    [Documentation]    使っていない側に目印を書いておき、指令の後に残った大きさを調べる
    [Tags]    asp3_only
    Run For    0.1
    Mark Stack    TSK_COMMAND
    Mark Stack    TSK_REPORT
    Send And Wait    watch freq_hz,voltage_v,current_a,target_hz
    Send And Wait    set oc_threshold_a 999999999999999999999999
    Send And Wait    set oc_threshold_a 14.12345
    Send And Wait    watch freq_hz,freq_hz
    Send And Wait    params
    Send And Wait    vars
    Send And Wait    timing tasks
    Send And Wait    run 50
    Send And Wait    set oc_threshold_a 5
    Log Should Contain    \# ok set oc_threshold_a 14.1235
    Log Should Contain    \# error set oc_threshold_a STOP のときだけ変えられます（今は RUN）
    Free Stack Should Be At Least    TSK_COMMAND    512
    Free Stack Should Be At Least    TSK_REPORT    512

*** Keywords ***
Mark Stack
    [Documentation]    スタックの下側の 1536 byte（全体は 2048 byte）に目印を書く。タスクが待っている間に行う
    [Arguments]    ${task}
    ${text}=    Execute Command    sysbus GetSymbolAddress "_kernel_stack_${task}"
    ${base}=    Evaluate    int($text.strip(), 16)
    FOR    ${offset}    IN RANGE    0    1536    4
        ${address}=    Evaluate    hex(${base} + ${offset})
        Execute Command    sysbus WriteDoubleWord ${address} 0xA5A5A5A5
    END

Free Stack Should Be At Least
    [Arguments]    ${task}    ${bytes}
    ${text}=    Execute Command    sysbus GetSymbolAddress "_kernel_stack_${task}"
    ${base}=    Evaluate    int($text.strip(), 16)
    ${free}=    Set Variable    0
    FOR    ${offset}    IN RANGE    0    1536    4
        ${address}=    Evaluate    hex(${base} + ${offset})
        ${value}=    Execute Command    sysbus ReadDoubleWord ${address}
        IF    "A5A5A5A5" not in $value.upper()    BREAK
        ${free}=    Evaluate    ${offset} + 4
    END
    Log To Console    ${task}: スタックの残り ${free} byte
    Should Be True    ${free} >= ${bytes}    ${task} のスタックの残りは ${free} byte（${bytes} byte 以上のはず）
