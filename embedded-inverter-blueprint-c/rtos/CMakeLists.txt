# TOPPERS/ASP3 のタスクでモータを制御するファームウェア（just asp3 でビルドする）
#   ASP3 のカーネルは asp3_core（TOPPERS ライセンス）をそのまま使い、ボードごとの設定だけをこのフォルダに置く
FetchContent_Declare(
    asp3_core
    GIT_REPOSITORY https://github.com/toppers/asp3_core.git
    GIT_TAG        bcf9a04ff9d1970b1f25967c8caf4e7388f18aad
    GIT_PROGRESS   FALSE)

set(ASP3_TARGET nucleo_g474re_gcc)
set(ASP3_TARGET_DIR ${CMAKE_CURRENT_SOURCE_DIR}/target/nucleo_g474re_gcc)
set(ASP3_APPLDIR ${CMAKE_CURRENT_SOURCE_DIR}/app)
set(ASP3_APPLNAME periodic_tasks)

# システムログだけを組み込む（シリアルドライバは使わず、UART は HAL 層のボードの関数で使う）
set(ASP3_OMIT_DEFAULT_SYSSVC ON)
set(ASP3_EXTRA_APP_C_FILES syssvc/syslog.c library/log_output.c library/vasyslog.c
    library/strerror.c library/t_perror.c)

FetchContent_MakeAvailable(asp3_core)

# cfg1_out は、ASP3 の設定ツールが値を読み出すためだけの実行ファイル。どこからも使われない変数を
# 読むので、ツールチェーンの設定（--gc-sections）で消えないようにする
target_link_options(cfg1_out PRIVATE -Wl,--no-gc-sections)

# カーネル（クロックなどの初期化）とタスクから、HAL 層のボードを使う
target_link_libraries(asp3 PRIVATE layer_hal_board)
target_link_libraries(asp PRIVATE layer_app layer_hal_board layer_hal_sim m)
# 制御・指令・記録の中身は、ASP3 を使わないファームウェアと同じソースを使う
target_sources(asp PRIVATE ${PROJECT_SOURCE_DIR}/firmware/inverter_app.c ${PROJECT_SOURCE_DIR}/app_main/sim_command.c)
target_include_directories(asp PRIVATE ${PROJECT_SOURCE_DIR}/firmware ${PROJECT_SOURCE_DIR}/app_main)
set_source_files_properties(app/periodic_tasks.c ${PROJECT_SOURCE_DIR}/firmware/inverter_app.c
    TARGET_DIRECTORY asp PROPERTIES COMPILE_OPTIONS "${LAYER_WARNINGS}")

set(ASP3_FIRMWARE nucleo_g474re_asp3)
# 設定値を動作中に変える指令を足した調整用。仮想評価ボードだけで使う（just asp3-tune）
option(ENABLE_TUNE "Accept tuning commands in the TOPPERS/ASP3 firmware" OFF)
if(ENABLE_TUNE)
    set(ASP3_FIRMWARE nucleo_g474re_asp3_tune)
    # 1 ms ごとに電流を測るのは ASP3 を使う版だけなので、その記録（INVERTER_CAPTURE）もここだけに入れる
    set(TUNE_SOURCES ${PROJECT_SOURCE_DIR}/firmware/inverter_tune.c ${PROJECT_SOURCE_DIR}/firmware/inverter_capture.c)
    target_sources(asp PRIVATE ${TUNE_SOURCES})
    target_compile_definitions(asp PRIVATE INVERTER_TUNE INVERTER_CAPTURE)
    set_source_files_properties(${TUNE_SOURCES}
        TARGET_DIRECTORY asp PROPERTIES COMPILE_OPTIONS "${LAYER_WARNINGS}")
endif()
set_target_properties(asp PROPERTIES OUTPUT_NAME ${ASP3_FIRMWARE} SUFFIX .elf)
if(NOT ENABLE_TUNE)
    # 書き込み用の .bin。調整用は実機に書き込まないので作らない
    # asp は asp3_core のフォルダで作られるので、POST_BUILD でなく別のターゲットで変換する
    add_custom_target(asp3_firmware
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:asp> ${CMAKE_BINARY_DIR}/bin/nucleo_g474re_asp3.bin
        DEPENDS asp VERBATIM)
endif()
