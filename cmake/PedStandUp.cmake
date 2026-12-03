target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedStandUp.cpp)
add_executable(ped_stand_up_comparison tests/ped_stand_up_comparison.cpp)
target_link_libraries(ped_stand_up_comparison PRIVATE SaGameCore)
set(SA_PED_STAND_UP_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for CTaskSimpleStandUp")
if(SA_PED_STAND_UP_EXE)
    set(fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_stand_up_oracle/fixture.txt")
    sa_add_oracle(ped_stand_up SCRIPT tools/prepare_ped_stand_up_oracle.py OUTPUT "${fixture}"
        ARGS "${SA_PED_STAND_UP_EXE}" "${fixture}"
        DEPENDS "${SA_PED_STAND_UP_EXE}" FOR ped_stand_up_comparison)
    add_test(NAME ped_stand_up_executable_comparison COMMAND ped_stand_up_comparison "${fixture}")
else()
    add_test(NAME ped_stand_up_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_STAND_UP_EXE is empty")
    set_tests_properties(ped_stand_up_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
