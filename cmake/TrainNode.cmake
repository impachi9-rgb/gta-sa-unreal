target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/TrainNode.cpp)
set(SA_TRAIN_NODE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for train nodes")
if(SA_TRAIN_NODE_EXE)
    add_executable(train_node_comparison tests/train_node_comparison.cpp)
    target_link_libraries(train_node_comparison PRIVATE SaGameCore)
    set(train_node_fixture "${CMAKE_CURRENT_BINARY_DIR}/train_node.txt")
    sa_add_oracle(train_node SCRIPT tools/prepare_train_node_oracle.py
        OUTPUT "${train_node_fixture}" ARGS "${SA_TRAIN_NODE_EXE}" "${train_node_fixture}"
        DEPENDS "${SA_TRAIN_NODE_EXE}" FOR train_node_comparison)
    add_test(NAME train_node_comparison COMMAND train_node_comparison "${train_node_fixture}")
else()
    add_test(NAME train_node_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_TRAIN_NODE_EXE is empty")
    set_tests_properties(train_node_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
