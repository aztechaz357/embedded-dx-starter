# library / 01_app / 02_middleware / 03_hal のインタフェースが標準ライブラリに依存していないことを検査する。
# HAL の実装（03_hal/sim・stm32・nucleo_g474re）は、math.h などを使ってよいので対象外。
# 許可される山括弧 include は <stdbool.h> のみ。
# @verifies SPEC-ARCH-003
#   cmake -DROOT=<embedded-inverter-blueprint-c> -P cmake/check_layer_includes.cmake
if(NOT ROOT)
    message(FATAL_ERROR "ROOT is not set")
endif()

set(violations "")
foreach(dir library layers/01_app layers/02_middleware layers/03_hal/include)
    file(GLOB_RECURSE files "${ROOT}/${dir}/*.h" "${ROOT}/${dir}/*.c")
    if(NOT files)
        string(APPEND violations "  ${dir}: ファイルがない\n")
    endif()
    foreach(f IN LISTS files)
        file(STRINGS "${f}" lines REGEX "^[ \t]*#[ \t]*include[ \t]*<")
        foreach(line IN LISTS lines)
            if(NOT line MATCHES "<stdbool\\.h>")
                string(APPEND violations "  ${f}: ${line}\n")
            endif()
        endforeach()
    endforeach()
endforeach()

if(violations)
    message(FATAL_ERROR "Forbidden standard-library includes in upper layers:\n${violations}")
endif()
message(STATUS "OK: upper layers depend only on <stdbool.h>")
