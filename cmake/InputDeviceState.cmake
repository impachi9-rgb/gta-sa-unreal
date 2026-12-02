target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/InputDeviceState.cpp)
set(SA_INPUT_DEVICE_STATE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for input device state")
if(SA_INPUT_DEVICE_STATE_EXE)
    add_executable(input_device_state_comparison tests/input_device_state_comparison.cpp)
    target_link_libraries(input_device_state_comparison PRIVATE SaGameCore)
    set(input_device_fixture "${CMAKE_CURRENT_BINARY_DIR}/input_device_state.txt")
    sa_add_oracle(input_device_state SCRIPT tools/prepare_input_device_state_oracle.py
        OUTPUT "${input_device_fixture}" ARGS "${SA_INPUT_DEVICE_STATE_EXE}" "${input_device_fixture}"
        DEPENDS "${SA_INPUT_DEVICE_STATE_EXE}" FOR input_device_state_comparison)
    add_test(NAME input_device_state_comparison COMMAND input_device_state_comparison "${input_device_fixture}")
else()
    add_test(NAME input_device_state_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_INPUT_DEVICE_STATE_EXE is empty")
    set_tests_properties(input_device_state_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
