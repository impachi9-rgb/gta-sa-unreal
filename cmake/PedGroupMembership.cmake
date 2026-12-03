target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedGroupMembership.cpp)
add_executable(ped_group_membership_comparison tests/ped_group_membership_comparison.cpp)
target_link_libraries(ped_group_membership_comparison PRIVATE SaGameCore)
set(SA_PED_GROUP_MEMBERSHIP_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for membership comparison")
if(SA_PED_GROUP_MEMBERSHIP_EXE)
    set(membership_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_group_membership_oracle/fixture.txt")
    sa_add_oracle(ped_group_membership SCRIPT tools/prepare_ped_group_membership_oracle.py OUTPUT "${membership_fixture}"
        ARGS "${SA_PED_GROUP_MEMBERSHIP_EXE}" "${membership_fixture}"
        DEPENDS "${SA_PED_GROUP_MEMBERSHIP_EXE}" FOR ped_group_membership_comparison)
    add_test(NAME ped_group_membership_executable_comparison COMMAND ped_group_membership_comparison "${membership_fixture}")
else()
    add_test(NAME ped_group_membership_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_GROUP_MEMBERSHIP_EXE is empty")
    set_tests_properties(ped_group_membership_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
