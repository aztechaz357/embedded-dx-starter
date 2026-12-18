# 層の依存関係が、コンポーネント図（docs/architecture.md）の矢印だけであることを検査する。
#
#   main ──▶ app ──▶ middleware ──▶ hal ◀── hal_impl ──▶ hardware
#   main ──▶ middleware・hal・hal_impl        app・middleware・hal_impl ──▶ library
#
# - プロジェクトのヘッダを、そのヘッダを持つ領域ごとに分け、許可した領域の #include だけを認める
# - レジスタの定義（stm32g4xx.h）は、hardware だけが #include できる
# - Middleware 層で HAL を使うのは inverter_io.c だけ（制御の計算は純粋ロジックのまま保つ）
# - main は、レジスタ・割り込みコントローラ・模擬モータを直接操作しない（HAL の関数を使う）
# @verifies SPEC-ARCH-002
#   cmake -DROOT=<embedded-inverter-blueprint-c> -P cmake/check_layer_dependencies.cmake
cmake_minimum_required(VERSION 3.20)  # if(... IN_LIST ...) を使う

if(NOT ROOT)
    message(FATAL_ERROR "ROOT is not set")
endif()

# 領域ごとのフォルダと、#include してよい領域（自分の領域は常によい）
set(DIRS_main app_main firmware)
set(DIRS_app layers/01_app)
set(DIRS_middleware layers/02_middleware)
set(DIRS_hal layers/03_hal/include)
set(DIRS_hal_impl layers/03_hal/sim layers/03_hal/stm32 layers/03_hal/nucleo_g474re)
set(DIRS_hardware layers/04_hardware)
set(DIRS_library library)

set(ALLOW_main app middleware hal hal_impl)
set(ALLOW_app middleware library)
set(ALLOW_middleware hal library)
set(ALLOW_hal "")
set(ALLOW_hal_impl hal hardware library)
set(ALLOW_hardware "")
set(ALLOW_library "")
set(AREAS main app middleware hal hal_impl hardware library)

set(violations "")
set(known_files "")

foreach(area IN LISTS AREAS)
    set(FILES_${area} "")
    foreach(dir IN LISTS DIRS_${area})
        if(NOT IS_DIRECTORY "${ROOT}/${dir}")
            string(APPEND violations "  ${dir}: フォルダがない\n")
        endif()
        file(GLOB_RECURSE found RELATIVE "${ROOT}" "${ROOT}/${dir}/*.h" "${ROOT}/${dir}/*.c")
        list(APPEND FILES_${area} ${found})
    endforeach()
    list(APPEND known_files ${FILES_${area}})
    foreach(f IN LISTS FILES_${area})
        if(f MATCHES "\\.h$")
            get_filename_component(name "${f}" NAME)
            set("OWNER_${name}" ${area})
        endif()
    endforeach()
endforeach()
set(OWNER_stm32g4xx.h registers)

# どの領域にも入らないファイルがあれば、検査から漏れるので失敗にする
file(GLOB_RECURSE all_files RELATIVE "${ROOT}" "${ROOT}/layers/*.h" "${ROOT}/layers/*.c")
foreach(f IN LISTS all_files)
    if(NOT f IN_LIST known_files)
        string(APPEND violations "  ${f}: どの層にも属さない\n")
    endif()
endforeach()

foreach(area IN LISTS AREAS)
    set(allowed ${area} ${ALLOW_${area}})
    if(area STREQUAL "hardware")
        list(APPEND allowed registers)
    endif()
    foreach(f IN LISTS FILES_${area})
        file(STRINGS "${ROOT}/${f}" lines REGEX "^[ \t]*#[ \t]*include[ \t]*\"")
        foreach(line IN LISTS lines)
            string(REGEX REPLACE "^[^\"]*\"([^\"]*)\".*$" "\\1" name "${line}")
            set(owner "${OWNER_${name}}")
            if(NOT owner)
                string(APPEND violations "  ${f}: ${name} の持ち主が分からない\n")
            elseif(NOT owner IN_LIST allowed)
                string(APPEND violations "  ${f}: ${area} から ${owner}（${name}）への依存\n")
            elseif(area STREQUAL "middleware" AND owner STREQUAL "hal"
                   AND NOT f MATCHES "/inverter_io\\.c$")
                string(APPEND violations "  ${f}: HAL を使ってよいのは inverter_io.c だけ（${name}）\n")
            endif()
        endforeach()
    endforeach()
endforeach()

# 間接的に見えているヘッダを使った、レジスタ（TIM1->BDTR・NVIC_EnableIRQ など）と模擬モータの直接操作
foreach(f IN LISTS FILES_main)
    file(STRINGS "${ROOT}/${f}" lines
         REGEX "(^|[^A-Za-z0-9_])([A-Z][A-Z0-9_]+->|NVIC_[A-Z]|SysTick_Config|__WFI|__[a-z]+_irq|SimMotor|SimPmsm|sim_motor_|sim_pmsm_)")
    foreach(line IN LISTS lines)
        string(STRIP "${line}" line)
        string(APPEND violations "  ${f}: main から Hardware 層の直接操作（${line}）\n")
    endforeach()
endforeach()

if(violations)
    message(FATAL_ERROR "Forbidden layer dependencies:\n${violations}")
endif()
message(STATUS "OK: layer dependencies follow the component diagram")
