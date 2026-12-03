# Exe-only CPedType coverage, independent of the content-dependent pedstats oracle.
add_executable(ped_types_comparison tests/ped_types_comparison.cpp)
target_link_libraries(ped_types_comparison PRIVATE SaGameCore)
set(SA_PED_TYPES_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for CPedType comparison")
if(SA_PED_TYPES_EXE)
    set(ped_types_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_types_oracle/fixture.txt")
    sa_add_oracle(ped_types SCRIPT tools/prepare_ped_types_oracle.py OUTPUT "${ped_types_fixture}"
        ARGS "${SA_PED_TYPES_EXE}" "${ped_types_fixture}"
        DEPENDS "${SA_PED_TYPES_EXE}" FOR ped_types_comparison)
    add_test(NAME ped_types_executable_comparison COMMAND ped_types_comparison "${ped_types_fixture}")
else()
    add_test(NAME ped_types_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_TYPES_EXE is empty")
    set_tests_properties(ped_types_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
