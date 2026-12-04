add_executable(stats_queries_behavior tests/stats_queries_behavior.cpp)
target_link_libraries(stats_queries_behavior PRIVATE SaGameCore)
add_test(NAME stats_queries_behavior COMMAND stats_queries_behavior)
add_executable(stats_queries_comparison tests/stats_queries_comparison.cpp)
target_link_libraries(stats_queries_comparison PRIVATE SaGameCore)
set(SA_STATS_QUERIES_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for direct CStats queries")
if(SA_STATS_QUERIES_EXE)
    set(stats_queries_fixture "${CMAKE_CURRENT_BINARY_DIR}/stats_queries_oracle/fixture.txt")
    sa_add_oracle(stats_queries SCRIPT tools/prepare_stats_queries_oracle.py
        OUTPUT "${stats_queries_fixture}"
        ARGS "${SA_STATS_QUERIES_EXE}" "${stats_queries_fixture}"
        DEPENDS "${SA_STATS_QUERIES_EXE}" FOR stats_queries_comparison)
    add_test(NAME stats_queries_executable_comparison COMMAND stats_queries_comparison "${stats_queries_fixture}")
else()
    add_test(NAME stats_queries_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_STATS_QUERIES_EXE is empty")
    set_tests_properties(stats_queries_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
