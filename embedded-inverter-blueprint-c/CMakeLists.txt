cmake_minimum_required(VERSION 3.20)
project(embedded_inverter_blueprint_c
    VERSION 0.1.0
    DESCRIPTION "Minimal general-purpose inverter simulator (4-layer architecture)"
    LANGUAGES C CXX)

# -----------------------------------------------------------------------------
# Options
# -----------------------------------------------------------------------------
option(ENABLE_COVERAGE "Instrument app / middleware / library / HAL implementations with gcov" OFF)
option(ENABLE_TSAN     "Instrument everything with ThreadSanitizer"          OFF)
option(BUILD_TESTING   "Build GoogleTest unit tests"                        ON)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

# 実行ファイルの出力先を固定（Linux / Windows 共通で build/bin/ に出す）
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# 共通警告（GCC / Clang）。グローバルな include_directories() は使わないこと：
# 依存方向は target_link_libraries による include パス伝播だけで制御する。
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    set(LAYER_WARNINGS -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror)
else()
    set(LAYER_WARNINGS /W4 /WX)
endif()

# データ競合の検査（just tsan）。一部だけに付けると見逃すので、全体に付ける
if(ENABLE_TSAN)
    if(ENABLE_COVERAGE OR NOT CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        message(FATAL_ERROR "ENABLE_TSAN requires GCC or Clang, without ENABLE_COVERAGE")
    endif()
    add_compile_options(-fsanitize=thread -g)
    add_link_options(-fsanitize=thread)
endif()

function(enable_coverage target)
    if(ENABLE_COVERAGE)
        if(NOT CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            message(FATAL_ERROR "ENABLE_COVERAGE requires GCC or Clang")
        endif()
        target_compile_options(${target} PRIVATE -O0 -g --coverage)
        # 静的ライブラリを最終リンクする実行ファイルへ --coverage を伝播する
        target_link_options(${target} INTERFACE --coverage)
    endif()
endfunction()

# =============================================================================
# Layers（依存方向は下記の target_link_libraries のみで許可される）
# @trace SPEC-ARCH-002
#
#   main ─▶ 01_app ─▶ 02_middleware ─▶ 03_hal（include）◀─ 03_hal（sim・stm32・nucleo_g474re）─▶ 04_hardware
#   main ─▶ 02_middleware・03_hal        01_app・02_middleware・03_hal ─▶ library
#
# include パスだけでは防げない依存（main → 04_hardware など）は、ctest の arch.layer_dependencies で検査する。
# 許可されていない #include は include パスが見えないためコンパイルエラーになる。
# =============================================================================

# ---- [Library] どの層からも使える純粋な計算（どの層にも依存しない） ----------
add_library(layer_library STATIC library/src/lib_math.c)
target_include_directories(layer_library PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/library/include)
target_compile_options(layer_library PRIVATE ${LAYER_WARNINGS})
enable_coverage(layer_library)

# ---- [HAL 層] ヘッダのみ（INTERFACE） ----------------------------------------
add_library(layer_hal INTERFACE)
target_include_directories(layer_hal INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/layers/03_hal/include)

# ---- [Middleware 層] 制御の純粋ロジック（control_*）と、HAL を呼ぶ入出力（inverter_io） --
add_library(layer_middleware STATIC
    layers/02_middleware/src/control_param.c
    layers/02_middleware/src/control_vf.c
    layers/02_middleware/src/control_vec.c
    layers/02_middleware/src/inverter_io.c)
target_include_directories(layer_middleware PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/layers/02_middleware/include)
target_link_libraries(layer_middleware PRIVATE layer_hal layer_library)  # PRIVATE: app から HAL を見えなくする
target_compile_options(layer_middleware PRIVATE ${LAYER_WARNINGS})
enable_coverage(layer_middleware)

# ---- [Application 層] middleware + library のみ参照可（hal・hardware は参照不可） --
add_library(layer_app STATIC
    layers/01_app/src/app_state.c
    layers/01_app/src/app_vec.c
    layers/01_app/src/inverter_core.c
    layers/01_app/src/control_task.c)
target_include_directories(layer_app PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/layers/01_app/include)
target_link_libraries(layer_app PUBLIC layer_middleware PRIVATE layer_library)
target_compile_options(layer_app PRIVATE ${LAYER_WARNINGS})
enable_coverage(layer_app)

# ---- [Hardware 層] PC 用の模擬モータ（どの層にも依存しない） --------------------
add_library(layer_hardware_sim STATIC
    layers/04_hardware/sim/src/sim_motor.c
    layers/04_hardware/sim/src/sim_pmsm.c)
target_include_directories(layer_hardware_sim PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/layers/04_hardware/sim/include)
target_compile_options(layer_hardware_sim PRIVATE ${LAYER_WARNINGS})
if(NOT WIN32)
    target_link_libraries(layer_hardware_sim PUBLIC m)  # sinf / cosf（仮想 PMSM）
endif()

# ---- [HAL 層] 模擬モータを使う HAL の実装 --------------------------------------
add_library(layer_hal_sim STATIC
    layers/03_hal/sim/src/sim_inverter.c
    layers/03_hal/sim/src/sim_vec_inverter.c)
target_include_directories(layer_hal_sim PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/layers/03_hal/sim/include)
target_link_libraries(layer_hal_sim PUBLIC layer_hal layer_hardware_sim)
target_compile_options(layer_hal_sim PRIVATE ${LAYER_WARNINGS})
enable_coverage(layer_hal_sim)

# ---- [Hardware 層] STM32G4 のレジスタ と [HAL 層] それを使う実機の実装 -------------
# PC のテストでもビルドする（レジスタをメモリ上の構造体に差し替えて確かめる）。
# レジスタの定義は ST 公式の CMSIS ヘッダ（Apache-2.0）を使う
if(BUILD_TESTING OR CMAKE_SYSTEM_NAME STREQUAL "Generic")
    include(FetchContent)
    FetchContent_Declare(
        cmsis_core
        GIT_REPOSITORY https://github.com/STMicroelectronics/cmsis-core.git
        GIT_TAG        v5.9.0_20250520
        GIT_SHALLOW    TRUE
        GIT_PROGRESS   FALSE)
    FetchContent_Declare(
        cmsis_device_g4
        GIT_REPOSITORY https://github.com/STMicroelectronics/cmsis-device-g4.git
        GIT_TAG        v1.2.6
        GIT_SHALLOW    TRUE
        GIT_PROGRESS   FALSE)
    FetchContent_MakeAvailable(cmsis_core cmsis_device_g4)

    add_library(layer_hardware_stm32 INTERFACE)
    target_include_directories(layer_hardware_stm32 INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/layers/04_hardware/stm32/include)
    target_include_directories(layer_hardware_stm32 SYSTEM INTERFACE
        ${cmsis_core_SOURCE_DIR}/Include
        ${cmsis_device_g4_SOURCE_DIR}/Include)
    target_compile_definitions(layer_hardware_stm32 INTERFACE STM32G474xx)

    add_library(layer_hal_stm32 STATIC
        layers/03_hal/stm32/src/stm32_inverter.c
        layers/03_hal/stm32/src/stm32_pwm_calc.c)
    target_include_directories(layer_hal_stm32 PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/layers/03_hal/stm32/include)
    target_link_libraries(layer_hal_stm32 PUBLIC layer_hal layer_hardware_stm32 PRIVATE layer_library)
    target_compile_options(layer_hal_stm32 PRIVATE ${LAYER_WARNINGS})
    if(NOT WIN32)
        target_link_libraries(layer_hal_stm32 PUBLIC m)  # sinf
    endif()
    enable_coverage(layer_hal_stm32)
endif()

# クロスビルドでは、リンクの確認とファームウェアだけを作って終わる（PC 用の sim_inv とテストは作らない）
# @trace SPEC-HW-001
if(CMAKE_SYSTEM_NAME STREQUAL "Generic")
    add_executable(stm32_link_check tests/stm32/link_check.c)
    target_link_libraries(stm32_link_check PRIVATE layer_app layer_hal_stm32)
    target_compile_options(stm32_link_check PRIVATE ${LAYER_WARNINGS})
    target_link_options(stm32_link_check PRIVATE -nostartfiles -Wl,--entry=main)  # スタートアップはボード側で用意する

    # NUCLEO-G474RE のファームウェア（仮想評価ボードと実機で同じものを使う）
    enable_language(ASM)
    set(CMSIS_TEMPLATES ${cmsis_device_g4_SOURCE_DIR}/Source/Templates)
    set(FIRMWARE_LD ${CMAKE_CURRENT_SOURCE_DIR}/firmware/stm32g474re.ld)
    add_library(layer_hal_board STATIC layers/03_hal/nucleo_g474re/src/board.c)  # [HAL 層] ボード
    target_include_directories(layer_hal_board PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/layers/03_hal/nucleo_g474re/include)
    target_link_libraries(layer_hal_board PUBLIC layer_hal_stm32)
    target_compile_options(layer_hal_board PRIVATE ${LAYER_WARNINGS})

    set_source_files_properties(firmware/main.c firmware/inverter_app.c firmware/inverter_tune.c
                                PROPERTIES COMPILE_OPTIONS "${LAYER_WARNINGS}")
    # nucleo_g474re_tune は、設定値を動作中に変える指令を足した調整用。仮想評価ボードだけで使う
    foreach(firmware nucleo_g474re nucleo_g474re_tune)
        add_executable(${firmware} firmware/main.c firmware/inverter_app.c app_main/sim_command.c
                       ${CMSIS_TEMPLATES}/system_stm32g4xx.c ${CMSIS_TEMPLATES}/gcc/startup_stm32g474xx.s)
        set_target_properties(${firmware} PROPERTIES SUFFIX .elf LINK_DEPENDS ${FIRMWARE_LD})
        target_include_directories(${firmware} PRIVATE app_main)
        target_link_libraries(${firmware} PRIVATE layer_app layer_hal_board layer_hal_sim m)
        target_link_options(${firmware} PRIVATE -T${FIRMWARE_LD} --specs=nosys.specs
                            -Wl,-Map=${CMAKE_BINARY_DIR}/bin/${firmware}.map)
    endforeach()
    target_sources(nucleo_g474re_tune PRIVATE firmware/inverter_tune.c)
    target_compile_definitions(nucleo_g474re_tune PRIVATE INVERTER_TUNE)
    # 実機に書き込む .bin は、調整用では作らない
    add_custom_command(TARGET nucleo_g474re POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:nucleo_g474re> ${CMAKE_BINARY_DIR}/bin/nucleo_g474re.bin)

    # TOPPERS/ASP3 を使うファームウェア（上のファームウェアは ASP3 を使わない）
    option(ENABLE_ASP3 "Build the TOPPERS/ASP3 firmware" OFF)
    if(ENABLE_ASP3)
        add_subdirectory(rtos)
    endif()
    return()
endif()

# ---- 実行ファイル：DI とシミュレーション実行のみ ----------------------------
# 起動オプションと指令の解析（テストからも使うのでライブラリにする）
add_library(sim_options STATIC app_main/sim_options.c app_main/sim_command.c
            app_main/sim_command_vec.c app_main/sim_debug.c app_main/sim_watch.c app_main/monitor.c)
target_include_directories(sim_options PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/app_main)
target_compile_definitions(sim_options PUBLIC SIM_CMD_WATCH_LINE=512)  # すべての信号を 1 行で選べる長さ
target_link_libraries(sim_options PUBLIC layer_app layer_hal_sim)  # 指令を App と HAL（模擬インバータ）に反映する
target_compile_options(sim_options PRIVATE ${LAYER_WARNINGS})
if(NOT WIN32)
    target_link_libraries(sim_options PUBLIC m)  # lround / isfinite
endif()

add_executable(sim_inv app_main/main.c app_main/sim_clock.c app_main/sim_input.c)
target_link_libraries(sim_inv PRIVATE layer_app layer_hal_sim sim_options)
target_compile_options(sim_inv PRIVATE ${LAYER_WARNINGS})
if(WIN32)
    target_link_libraries(sim_inv PRIVATE winmm)  # timeBeginPeriod（実時間モードの待機精度）
else()
    find_package(Threads REQUIRED)
    target_link_libraries(sim_inv PRIVATE Threads::Threads)  # 標準入力を読むスレッド（sim_input.c）
endif()

# =============================================================================
# Tests (GoogleTest via FetchContent)
# =============================================================================
if(BUILD_TESTING)
    enable_testing()
    include(FetchContent)
    # zip 展開→rename 方式は WSL から /mnt/c (NTFS) 上で ウイルス対策等のロックにより
    # 失敗することがあるため、その場に書き込む shallow clone を使う
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.15.2
        GIT_SHALLOW    TRUE
        GIT_PROGRESS   FALSE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
    include(GoogleTest)

    # テストレベル（JSTQB FL シラバス V4.0 の 2.2.1 節）ごとにフォルダと ctest のラベルを分ける
    #   component / integration / system / acceptance。システム統合テストは tools/waveform-viewer にある
    #   1 つのレベルだけ動かす例: ctest --test-dir build -L component
    # 使い方: add_level_test(<レベル> <名前> LIBS <リンクする層>... [DEFS <定義>...] [PROPS <ctest の属性>...])
    function(add_level_test level name)
        cmake_parse_arguments(ARG "" "" "LIBS;DEFS;PROPS" ${ARGN})
        add_executable(${name} tests/${level}/${name}.cpp)
        target_include_directories(${name} PRIVATE tests/support)
        target_link_libraries(${name} PRIVATE ${ARG_LIBS} GTest::gtest_main)
        target_compile_definitions(${name} PRIVATE ${ARG_DEFS})
        gtest_discover_tests(${name} DISCOVERY_MODE PRE_TEST PROPERTIES LABELS ${level} ${ARG_PROPS})
    endfunction()

    # ---- コンポーネントテスト ----
    # テスト対象の層だけをリンクする（ほかの層が見えないことも保証）。HAL を使う部品には Fake HAL を注入する
    add_level_test(component test_library_math LIBS layer_library)
    add_level_test(component test_middleware_vf LIBS layer_middleware)
    add_level_test(component test_middleware_vec LIBS layer_middleware)
    add_level_test(component test_inverter_io LIBS layer_middleware layer_hal)
    add_level_test(component test_hardware_sim_motor LIBS layer_hardware_sim)
    add_level_test(component test_hardware_sim_pmsm LIBS layer_hardware_sim)
    add_level_test(component test_inverter_core LIBS layer_app)
    add_level_test(component test_app_state LIBS layer_app layer_hal)
    add_level_test(component test_app_vec LIBS layer_app layer_hal)
    # 調整用のファームウェアの、1 ms ごとの記録（マイコンに依存しない部分）
    add_level_test(component test_inverter_capture LIBS layer_app)
    target_sources(test_inverter_capture PRIVATE firmware/inverter_capture.c)
    target_include_directories(test_inverter_capture PRIVATE firmware)
    # 割り込みをスレッドで代用するテストを含む（just tsan でも使う）
    add_level_test(component test_control_task LIBS layer_app layer_hal)
    add_level_test(component test_sim_options LIBS sim_options)
    add_level_test(component test_sim_command LIBS sim_options)
    add_level_test(component test_monitor LIBS sim_options)
    # 実機の HAL。レジスタはメモリ上の構造体に差し替える
    add_level_test(component test_stm32_inverter LIBS layer_hal_stm32)

    # ---- コンポーネント統合テスト ----
    # 製品のコンポーネントを下の層から順につなぎ、その間のインタフェースを確かめる
    add_level_test(integration test_hal_sim LIBS layer_hal_sim)
    add_level_test(integration test_control_sim LIBS layer_app layer_hal_sim)
    add_level_test(integration test_sim_command_apply LIBS sim_options)
    add_level_test(integration test_sim_debug LIBS sim_options)
    add_level_test(integration test_sim_watch LIBS sim_options)
    add_level_test(integration test_app_stm32 LIBS layer_app layer_hal_stm32)
    # 調整用のファームウェアの指令（マイコンに依存しない部分）を、シミュレータの返事と比べる
    add_level_test(integration test_inverter_tune LIBS sim_options)
    target_sources(test_inverter_tune PRIVATE firmware/inverter_tune.c)
    target_include_directories(test_inverter_tune PRIVATE firmware layers/03_hal/stm32/include)

    # ---- システムテスト・受け入れテスト ----
    # ビルドした sim_inv を別プロセスとして動かす
    set(SIM_TEST_DEFS SIM_INV_PATH="$<TARGET_FILE:sim_inv>"
        SIM_SCENARIO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/scenarios"
        SIM_EXPECTED_CSV="${CMAKE_CURRENT_SOURCE_DIR}/../spec/expected/standard-scenario.csv"
        SPEC_ACCEPTANCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../spec/acceptance")
    # 標準シナリオ（Rust 版と共通の期待値 CSV と比べる）
    add_level_test(system test_sim_scenario DEFS ${SIM_TEST_DEFS})
    # ベクトル制御（モータの式と比べる）
    add_level_test(system test_sim_vector DEFS ${SIM_TEST_DEFS})
    # 実時間モードと指令
    add_level_test(system test_sim_realtime DEFS ${SIM_TEST_DEFS} PROPS RUN_SERIAL TRUE)
    # 利用者の要求（操作の手順は Rust 版と共通の spec/acceptance/）
    add_level_test(acceptance test_acceptance DEFS ${SIM_TEST_DEFS})
    foreach(name test_sim_scenario test_sim_vector test_sim_realtime test_acceptance)
        add_dependencies(${name} sim_inv)
    endforeach()

    # ---- 静的な検査（ソフトウェアを動かさないので、テストレベルとは分ける） ----
    # アーキテクチャ検査：library と 01_app〜03_hal のインタフェースが stdbool.h 以外の標準ヘッダを使っていないこと
    add_test(NAME arch.no_stdlib_in_upper_layers
        COMMAND ${CMAKE_COMMAND}
            -DROOT=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_layer_includes.cmake)

    # アーキテクチャ検査：#include がコンポーネント図の矢印だけであること
    add_test(NAME arch.layer_dependencies
        COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_layer_dependencies.cmake)

    # アーキテクチャ検査：Application 層から HAL を使うコードは、コンパイルエラーになること（SA-02）
    # ほかの理由の失敗と取り違えないよう、エラーの文も確かめる（英語の文にするため LC_ALL=C）
    foreach(case "app_uses_hal:hal_inverter\\.h" "app_calls_hal:incomplete|undefined type")
        string(REGEX MATCH "^[^:]+" name "${case}")
        string(REGEX REPLACE "^[^:]+:" "" expected "${case}")
        add_library(arch_${name} OBJECT EXCLUDE_FROM_ALL tests/arch/${name}.c)
        target_link_libraries(arch_${name} PRIVATE layer_app)
        add_test(NAME arch.${name}_is_rejected
            COMMAND ${CMAKE_COMMAND} -E env LC_ALL=C
                ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target arch_${name})
        set_tests_properties(arch.${name}_is_rejected PROPERTIES
            PASS_REGULAR_EXPRESSION "${expected}" RESOURCE_LOCK arch_build)
    endforeach()
    set_tests_properties(arch.no_stdlib_in_upper_layers arch.layer_dependencies arch.app_uses_hal_is_rejected
        arch.app_calls_hal_is_rejected PROPERTIES LABELS static)
endif()
