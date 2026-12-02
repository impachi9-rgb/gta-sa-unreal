set(SA_TIMER_CONTROL_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for timer control methods")
if(SA_TIMER_CONTROL_EXE)
    add_executable(timer_control_comparison tests/timer_control_comparison.cpp)
    target_link_libraries(timer_control_comparison PRIVATE SaGameCore)
    set(timer_control_fixture "${CMAKE_CURRENT_BINARY_DIR}/timer_control.txt")
    sa_add_oracle(timer_control SCRIPT tools/prepare_timer_control_oracle.py
        OUTPUT "${timer_control_fixture}" ARGS "${SA_TIMER_CONTROL_EXE}" "${timer_control_fixture}"
        DEPENDS "${SA_TIMER_CONTROL_EXE}" FOR timer_control_comparison)
    add_test(NAME timer_control_comparison COMMAND timer_control_comparison "${timer_control_fixture}")
else()
    add_test(NAME timer_control_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_TIMER_CONTROL_EXE is empty")
    set_tests_properties(timer_control_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
