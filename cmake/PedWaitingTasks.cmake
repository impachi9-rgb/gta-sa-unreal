target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedWaitingTasks.cpp)
set(SA_PED_WAITING_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for bus and dry-weather waiting tasks")
if(SA_PED_WAITING_EXE)
    add_executable(ped_waiting_comparison tests/ped_waiting_comparison.cpp)
    target_link_libraries(ped_waiting_comparison PRIVATE SaGameCore)
    set(ped_waiting_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_waiting_oracle.txt")
    sa_add_oracle(ped_waiting SCRIPT tools/prepare_ped_waiting_oracle.py OUTPUT "${ped_waiting_fixture}"
        ARGS "${SA_PED_WAITING_EXE}" "${ped_waiting_fixture}"
        DEPENDS "${SA_PED_WAITING_EXE}" FOR ped_waiting_comparison)
    add_test(NAME ped_waiting_executable_comparison COMMAND ped_waiting_comparison "${ped_waiting_fixture}")
else()
    add_test(NAME ped_waiting_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_WAITING_EXE is empty")
    set_tests_properties(ped_waiting_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
