# layers/・library/・app_main/・firmware/・rtos/app/ 配下の .c/.h に clang-format を適用する（OS 非依存）
#   整形 : cmake -DMODE=fix   -P cmake/run_clang_format.cmake
#   検査 : cmake -DMODE=check -P cmake/run_clang_format.cmake
#   実行ファイルは -DCLANG_FORMAT=<path> で差し替え可（既定: clang-format）
if(NOT MODE)
    set(MODE check)
endif()
if(NOT CLANG_FORMAT)
    set(CLANG_FORMAT clang-format)
endif()

get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
file(GLOB_RECURSE files
    "${ROOT}/layers/*.c" "${ROOT}/layers/*.h"
    "${ROOT}/library/*.c" "${ROOT}/library/*.h"
    "${ROOT}/app_main/*.c" "${ROOT}/app_main/*.h"
    "${ROOT}/firmware/*.c" "${ROOT}/firmware/*.h"
    "${ROOT}/rtos/app/*.c" "${ROOT}/rtos/app/*.h")
list(SORT files)

if(MODE STREQUAL "fix")
    set(args -i)
elseif(MODE STREQUAL "check")
    set(args --dry-run --Werror)
else()
    message(FATAL_ERROR "MODE must be 'fix' or 'check' (got '${MODE}')")
endif()

execute_process(
    COMMAND ${CLANG_FORMAT} --style=file ${args} ${files}
    WORKING_DIRECTORY "${ROOT}"
    RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "clang-format (${MODE}) failed: format violations or tool error (rc=${rc})")
endif()
list(LENGTH files n)
message(STATUS "clang-format ${MODE}: OK (${n} files)")
