target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/IkBoneLifecycle.cpp)
add_executable(ik_bone_lifecycle_comparison tests/ik_bone_lifecycle_comparison.cpp)
target_link_libraries(ik_bone_lifecycle_comparison PRIVATE SaGameCore)
set(SA_IK_BONE_LIFECYCLE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for BoneNode lifecycle")
if(SA_IK_BONE_LIFECYCLE_EXE)
    set(bone_fixture "${CMAKE_CURRENT_BINARY_DIR}/ik_bone_lifecycle_oracle/fixture.txt")
    sa_add_oracle(ik_bone_lifecycle SCRIPT tools/prepare_ik_bone_lifecycle_oracle.py OUTPUT "${bone_fixture}"
        ARGS "${SA_IK_BONE_LIFECYCLE_EXE}" "${bone_fixture}"
        DEPENDS "${SA_IK_BONE_LIFECYCLE_EXE}" FOR ik_bone_lifecycle_comparison)
    add_test(NAME ik_bone_lifecycle_executable_comparison COMMAND ik_bone_lifecycle_comparison "${bone_fixture}")
else()
    add_test(NAME ik_bone_lifecycle_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_IK_BONE_LIFECYCLE_EXE is empty")
    set_tests_properties(ik_bone_lifecycle_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
