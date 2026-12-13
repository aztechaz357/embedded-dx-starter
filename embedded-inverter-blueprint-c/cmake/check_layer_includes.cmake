# 01_app / 02_middleware / 03_hal が標準ライブラリに依存していないことを検査する。
# 許可される山括弧 include は <stdbool.h> のみ。
# @verifies SPEC-ARCH-003
#   cmake -DLAYER_ROOT=<repo>/layers -P cmake/check_layer_includes.cmake
if(NOT LAYER_ROOT)
    message(FATAL_ERROR "LAYER_ROOT is not set")
endif()

set(violations "")
foreach(layer 01_app 02_middleware 03_hal)
    file(GLOB_RECURSE files "${LAYER_ROOT}/${layer}/*.h" "${LAYER_ROOT}/${layer}/*.c")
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
