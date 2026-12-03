target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/IkLookAt.cpp)
add_executable(ik_look_at_comparison tests/ik_look_at_comparison.cpp)
target_link_libraries(ik_look_at_comparison PRIVATE SaGameCore)
set(SA_IK_LOOK_AT_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for CTaskSimpleIKLookAt")
if(SA_IK_LOOK_AT_EXE)
    set(ik_look_at_fixture "${CMAKE_CURRENT_BINARY_DIR}/ik_look_at_oracle/fixture.txt")
    sa_add_oracle(ik_look_at SCRIPT tools/prepare_ik_look_at_oracle.py OUTPUT "${ik_look_at_fixture}"
        ARGS "${SA_IK_LOOK_AT_EXE}" "${ik_look_at_fixture}"
        DEPENDS "${SA_IK_LOOK_AT_EXE}" FOR ik_look_at_comparison)
    add_test(NAME ik_look_at_executable_comparison COMMAND ik_look_at_comparison "${ik_look_at_fixture}")
else()
    add_test(NAME ik_look_at_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_IK_LOOK_AT_EXE is empty")
    set_tests_properties(ik_look_at_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
