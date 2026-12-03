target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedSitDown.cpp)
add_executable(ped_sit_down_comparison tests/ped_sit_down_comparison.cpp)
target_link_libraries(ped_sit_down_comparison PRIVATE SaGameCore)
set(SA_PED_SIT_DOWN_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for CTaskSimpleSitDown")
if(SA_PED_SIT_DOWN_EXE)
    set(fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_sit_down_oracle/fixture.txt")
    sa_add_oracle(ped_sit_down SCRIPT tools/prepare_ped_sit_down_oracle.py OUTPUT "${fixture}"
        ARGS "${SA_PED_SIT_DOWN_EXE}" "${fixture}"
        DEPENDS "${SA_PED_SIT_DOWN_EXE}" FOR ped_sit_down_comparison)
    add_test(NAME ped_sit_down_executable_comparison COMMAND ped_sit_down_comparison "${fixture}")
else()
    add_test(NAME ped_sit_down_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_SIT_DOWN_EXE is empty")
    set_tests_properties(ped_sit_down_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
