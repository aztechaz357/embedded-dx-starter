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

    add_executable(nucleo_g474re firmware/main.c app_main/sim_command.c
                   ${CMSIS_TEMPLATES}/system_stm32g4xx.c ${CMSIS_TEMPLATES}/gcc/startup_stm32g474xx.s)
    set_target_properties(nucleo_g474re PROPERTIES SUFFIX .elf LINK_DEPENDS ${FIRMWARE_LD})
    target_include_directories(nucleo_g474re PRIVATE app_main)
    target_link_libraries(nucleo_g474re PRIVATE layer_app layer_hal_board layer_hal_sim m)
    set_source_files_properties(firmware/main.c PROPERTIES COMPILE_OPTIONS "${LAYER_WARNINGS}")
    target_link_options(nucleo_g474re PRIVATE -T${FIRMWARE_LD} --specs=nosys.specs
                        -Wl,-Map=${CMAKE_BINARY_DIR}/bin/nucleo_g474re.map)
    add_custom_command(TARGET nucleo_g474re POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:nucleo_g474re> ${CMAKE_BINARY_DIR}/bin/nucleo_g474re.bin)
    return()
endif()

# ---- 実行ファイル：DI とシミュレーション実行のみ ----------------------------
# 起動オプションと指令の解析（テストからも使うのでライブラリにする）
add_library(sim_options STATIC app_main/sim_options.c app_main/sim_command.c
            app_main/sim_command_vec.c)
target_include_directories(sim_options PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/app_main)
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

    # 共通ライブラリのテストは library だけをリンク（どの層にも依存しないことも保証）
    add_executable(test_library_math tests/test_library_math.cpp)
    target_link_libraries(test_library_math PRIVATE layer_library GTest::gtest_main)
    gtest_discover_tests(test_library_math DISCOVERY_MODE PRE_TEST)

    # Middleware 層のテストは middleware だけをリンク（他層が見えないことも保証）
    add_executable(test_middleware_vf tests/test_middleware_vf.cpp)
    target_link_libraries(test_middleware_vf PRIVATE layer_middleware GTest::gtest_main)
    gtest_discover_tests(test_middleware_vf DISCOVERY_MODE PRE_TEST)
    add_executable(test_middleware_vec tests/test_middleware_vec.cpp)
    target_link_libraries(test_middleware_vec PRIVATE layer_middleware GTest::gtest_main)
    gtest_discover_tests(test_middleware_vec DISCOVERY_MODE PRE_TEST)

    # Middleware 層の入出力（HAL を呼ぶ部品）のテストは Fake HAL を注入
    add_executable(test_inverter_io tests/test_inverter_io.cpp)
    target_link_libraries(test_inverter_io PRIVATE layer_middleware layer_hal GTest::gtest_main)
    gtest_discover_tests(test_inverter_io DISCOVERY_MODE PRE_TEST)

    # Hardware 層（仮想 PMSM）のテストは hardware だけをリンク
    add_executable(test_hardware_sim_pmsm tests/test_hardware_sim_pmsm.cpp)
    target_link_libraries(test_hardware_sim_pmsm PRIVATE layer_hardware_sim GTest::gtest_main)
    gtest_discover_tests(test_hardware_sim_pmsm DISCOVERY_MODE PRE_TEST)

    # HAL 層の模擬インバータのテスト
    add_executable(test_hal_sim tests/test_hal_sim.cpp)
    target_link_libraries(test_hal_sim PRIVATE layer_hal_sim GTest::gtest_main)
    gtest_discover_tests(test_hal_sim DISCOVERY_MODE PRE_TEST)

    # Application 層のテストは Fake HAL を注入（HAL の実装はリンクしない）
    add_executable(test_app_state tests/test_app_state.cpp)
    target_link_libraries(test_app_state PRIVATE layer_app layer_hal GTest::gtest_main)
    gtest_discover_tests(test_app_state DISCOVERY_MODE PRE_TEST)
    add_executable(test_app_vec tests/test_app_vec.cpp)
    target_link_libraries(test_app_vec PRIVATE layer_app layer_hal GTest::gtest_main)
    gtest_discover_tests(test_app_vec DISCOVERY_MODE PRE_TEST)

    # 制御周期の割り込み処理と共有データの保護（割り込みをスレッドで代用するテストを含む）
    add_executable(test_control_task tests/test_control_task.cpp)
    target_link_libraries(test_control_task PRIVATE layer_app layer_hal GTest::gtest_main)
    gtest_discover_tests(test_control_task DISCOVERY_MODE PRE_TEST)

    # sim_inv の起動オプションの単体テスト
    add_executable(test_sim_options tests/test_sim_options.cpp)
    target_link_libraries(test_sim_options PRIVATE sim_options GTest::gtest_main)
    gtest_discover_tests(test_sim_options DISCOVERY_MODE PRE_TEST)

    # sim_inv への指令（解析・反映・指令ファイル）の単体テスト
    add_executable(test_sim_command tests/test_sim_command.cpp)
    target_link_libraries(test_sim_command PRIVATE sim_options GTest::gtest_main)
    gtest_discover_tests(test_sim_command DISCOVERY_MODE PRE_TEST)

    # 標準シナリオのシミュレーションテスト（sim_inv の CSV を、Rust 版と共通の期待値 CSV と比べる）
    add_executable(test_sim_scenario tests/test_sim_scenario.cpp)
    target_link_libraries(test_sim_scenario PRIVATE GTest::gtest_main)
    target_compile_definitions(test_sim_scenario PRIVATE SIM_INV_PATH="$<TARGET_FILE:sim_inv>"
                               SIM_EXPECTED_CSV="${CMAKE_CURRENT_SOURCE_DIR}/../spec/expected/standard-scenario.csv")
    add_dependencies(test_sim_scenario sim_inv)
    gtest_discover_tests(test_sim_scenario DISCOVERY_MODE PRE_TEST)

    # ベクトル制御のシミュレーションテスト：sim_inv --control vector の CSV をモータの式と比べる
    add_executable(test_sim_vector tests/test_sim_vector.cpp)
    target_link_libraries(test_sim_vector PRIVATE GTest::gtest_main)
    target_compile_definitions(test_sim_vector PRIVATE SIM_INV_PATH="$<TARGET_FILE:sim_inv>"
                               SIM_SCENARIO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/scenarios")
    add_dependencies(test_sim_vector sim_inv)
    gtest_discover_tests(test_sim_vector DISCOVERY_MODE PRE_TEST)

    # 実時間モードと指令のシステムテスト（ビルドした sim_inv を別プロセスで起動する）
    add_executable(test_sim_realtime tests/test_sim_realtime.cpp)
    target_link_libraries(test_sim_realtime PRIVATE GTest::gtest_main)
    target_compile_definitions(test_sim_realtime PRIVATE SIM_INV_PATH="$<TARGET_FILE:sim_inv>"
                               SIM_SCENARIO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/scenarios")
    add_dependencies(test_sim_realtime sim_inv)
    gtest_discover_tests(test_sim_realtime DISCOVERY_MODE PRE_TEST PROPERTIES RUN_SERIAL TRUE)

    # HAL 層の実機の実装（STM32）の単体テスト（レジスタはメモリ上の構造体に差し替える）
    add_executable(test_stm32_inverter tests/test_stm32_inverter.cpp)
    target_link_libraries(test_stm32_inverter PRIVATE layer_app layer_hal_stm32 GTest::gtest_main)
    gtest_discover_tests(test_stm32_inverter DISCOVERY_MODE PRE_TEST)

    # アーキテクチャ検査：library と 01_app〜03_hal のインタフェースが stdbool.h 以外の標準ヘッダを使っていないこと
    add_test(NAME arch.no_stdlib_in_upper_layers
        COMMAND ${CMAKE_COMMAND}
            -DROOT=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_layer_includes.cmake)

    # アーキテクチャ検査：#include がコンポーネント図の矢印だけであること
    add_test(NAME arch.layer_dependencies
        COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_layer_dependencies.cmake)

    # アーキテクチャ検査：Application 層から HAL を使うコードは、コンパイルエラーになること（AT-02）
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
endif()
