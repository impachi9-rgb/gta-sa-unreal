target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedList.cpp)
add_executable(ped_list_comparison tests/ped_list_comparison.cpp)
target_link_libraries(ped_list_comparison PRIVATE SaGameCore)
set(SA_PED_LIST_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for ped list comparison")
if(SA_PED_LIST_EXE)
    set(ped_list_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_list_oracle/fixture.txt")
    sa_add_oracle(ped_list SCRIPT tools/prepare_ped_list_oracle.py OUTPUT "${ped_list_fixture}"
        ARGS "${SA_PED_LIST_EXE}" "${ped_list_fixture}"
        DEPENDS "${SA_PED_LIST_EXE}" FOR ped_list_comparison)
    add_test(NAME ped_list_executable_comparison COMMAND ped_list_comparison "${ped_list_fixture}")
else()
    add_test(NAME ped_list_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_LIST_EXE is empty")
    set_tests_properties(ped_list_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
