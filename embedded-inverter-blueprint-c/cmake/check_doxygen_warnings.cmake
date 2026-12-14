# Doxygen の警告ログを検査し、コメントのない関数・引数・戻り値や、@param の重複・過剰があれば失敗する。
# 公開関数のコメントはヘッダの宣言だけに書く（定義にも書くと、Doxygen の版によって重複や不足の警告になる）。
# Doxyfile は EXTRACT_ALL = NO・WARN_IF_UNDOCUMENTED = YES で、警告を WARN_LOGFILE に出す。
# 言語設定などの他の警告は表示だけして、失敗にはしない（CI の Doxygen 1.9.8 は日本語出力について必ず警告する）。
#   cmake -DLOG=build-docs/doxygen-warnings.log -P cmake/check_doxygen_warnings.cmake
if(NOT LOG)
    message(FATAL_ERROR "LOG is not set")
endif()
if(NOT EXISTS "${LOG}")
    message(FATAL_ERROR "${LOG} がありません（先に doxygen Doxyfile を実行する）")
endif()

file(STRINGS "${LOG}" lines)
set(missing "")
foreach(line IN LISTS lines)
    if(line MATCHES "warning:")
        message(STATUS "${line}")
        if(line MATCHES "not documented|is not found in the argument list|multiple @param|too many @param")
            string(APPEND missing "  ${line}\n")
        endif()
    endif()
endforeach()

if(missing)
    message(FATAL_ERROR "Doxygen コメントのない関数・引数・戻り値があります:\n${missing}")
endif()
message(STATUS "doxygen: すべての関数・引数・戻り値にコメントがある")
