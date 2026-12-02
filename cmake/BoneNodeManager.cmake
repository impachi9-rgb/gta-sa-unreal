target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/BoneNodeManager.cpp)
set(SA_BONE_NODE_MANAGER_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the bone node manager")
if(SA_BONE_NODE_MANAGER_EXE)
    add_executable(bone_node_manager_comparison tests/bone_node_manager_comparison.cpp)
    target_link_libraries(bone_node_manager_comparison PRIVATE SaGameCore)
    set(bone_node_manager_fixture "${CMAKE_CURRENT_BINARY_DIR}/bone_node_manager.txt")
    sa_add_oracle(bone_node_manager SCRIPT tools/prepare_bone_node_manager_oracle.py
        OUTPUT "${bone_node_manager_fixture}"
        ARGS "${SA_BONE_NODE_MANAGER_EXE}" "${bone_node_manager_fixture}"
        DEPENDS "${SA_BONE_NODE_MANAGER_EXE}" FOR bone_node_manager_comparison)
    add_test(NAME bone_node_manager_comparison COMMAND bone_node_manager_comparison "${bone_node_manager_fixture}")
else()
    add_test(NAME bone_node_manager_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_BONE_NODE_MANAGER_EXE is empty")
    set_tests_properties(bone_node_manager_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
