# 前回のカバレッジの実行記録（*.gcda）を消す。残っていると今回の結果に足され、テストを減らしても 100% のままになる
#   cmake -DDIR=build-cov -P cmake/clean_coverage_data.cmake
file(GLOB_RECURSE gcda_files "${DIR}/*.gcda")
if(gcda_files)
    file(REMOVE ${gcda_files})
endif()
