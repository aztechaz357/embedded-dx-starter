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
    # 1 ms ごとの記録ができるのは、ASP3 を使う版だけ
    IF    ${TRIP_BY_ROWS}
        Log Should Not Contain    \# capture
        Send And Wait    capture on
        Command Errors Should Be    1
    ELSE
        Log Should Contain    \# capture 1
    END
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
    Send And Wait    capture start
    Send And Wait    capture on
    Send And Wait    capture now
    Run For    5
    Captures Should Be    now
    Send And Wait    run 50
    Send And Wait    set oc_threshold_a 5
    Log Should Contain    \# ok set oc_threshold_a 14.1235
    Log Should Contain    \# error set oc_threshold_a STOP のときだけ変えられます（今は RUN）
    Free Stack Should Be At Least    TSK_COMMAND    512
    Free Stack Should Be At Least    TSK_REPORT    512

TN-07 FAULT の前後の電流を、1 ms ごとに残して送る
    [Tags]    asp3_only
    Run For    0.1
    Send And Wait    capture on
    Log Should Contain    \# ok capture on
    Send    run 50
    Run For    1.5
    Execute Command    tim1.motor LoadTorque 20
    Run For    0.5
    # 送り終わる前から、画面が設定値の一覧を頼む
    Send And Wait    params
    Run For    2
    Last Row Should Be    FAULT    0    0
    Captures Should Be    fault
    Captures Should Match Csv
    Capture Should Show Trip    ${OC_A}    ${OC_TRIP_COUNT}
    Log Should Have No Gaps
    Uart Load Should Be Below    115200

TN-08 運転を続けたまま、指令した時刻の前後の電流を見られる
    [Documentation]    変数を 4 個選んでいても、記録の行が抜けず、送る量が UART の速さに収まる
    [Tags]    asp3_only
    Run For    0.1
    Send And Wait    capture now
    Log Should Contain    \# error capture 先に capture on を送ってください
    Send And Wait    watch freq_hz,voltage_v,current_a,target_hz
    Send And Wait    capture on
    Send    run 50
    Run For    1.5
    Send And Wait    capture now
    Send And Wait    capture now
    Log Should Contain    \# error capture 前の記録を送り終わるまで待ってください
    Send And Wait    params
    Run For    4.5
    Last Row Should Be    RUN    50    200
    Captures Should Be    now
    Captures Should Match Csv
    Log Should Have No Gaps
    Watched Rows Should Match Csv    freq_hz    voltage_v    current_a
    Uart Load Should Be Below    115200

TN-09 1 ms ごとの記録の有無で、FAULT になる時刻が変わらない
    [Tags]    asp3_only
    ${off_s}    ${off_a}=    Trip After Command    capture off
    ${on_s}    ${on_a}=    Trip After Command    capture on
    Log To Console    FAULT: off ${off_s} s / ${off_a} A, on ${on_s} s / ${on_a} A
    Should Be Equal    ${off_s}    ${on_s}
    # 電流は増え続けるので、遮断が 1 ms 遅れると、ピークも大きくなる
    Should Be True    abs(${off_a} - ${on_a}) < 0.02

TN-10 三相の電流・電圧・デューティ比と、状態の信号が、運転と遮断に合う
    [Documentation]    10 ms ごとの記録で波形が分かるように、5 Hz（線間 20 V）で運転する
    Run For    0.1
    Send    run 5
    Run For    1
    Send And Wait    watch iu_a,iv_a,iw_a,current_a
    Run For    0.5
    Send And Wait    watch vu_v,vv_v,vw_v,phase_rad
    Run For    0.5
    Send And Wait    watch duty_u,duty_v,duty_w,gate_on
    Run For    0.5
    Send And Wait    watch gate_on,state,fault,run_cmd
    Phase Currents Should Match Measured
    Phase Voltages Should Follow Phase    20
    Duties Should Make Line Voltage    20    ${DC_V}
    Last Row Should Be    RUN    5    20
    # 5 Hz では電圧が低く、過負荷でも過電流にならないので、50 Hz にしてから止める
    Send    run 50
    Run For    1.5
    Execute Command    tim1.motor LoadTorque 20
    Run For    1
    Last Row Should Be    FAULT    0    0
    Digital Signals Should Show Trip
    Log Should Have No Gaps
    Uart Load Should Be Below    115200

*** Keywords ***
Trip After Command
    [Documentation]    指令を 1 つ送ってから過負荷にし、FAULT の行の時刻と、電流のピークを返す
    [Arguments]    ${line}
    Create Board
    Run For    0.1
    Send And Wait    ${line}
    Log Should Contain    \# ok ${line}
    Send    run 50
    Run For    1.5
    Execute Command    tim1.motor LoadTorque 20
    Run For    0.3
    ${s}=    Fault Time
    ${peak}=    Number Of    tim1.motor PeakCurrent
    RETURN    ${s}    ${peak}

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
