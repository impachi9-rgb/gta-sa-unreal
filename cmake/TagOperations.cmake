target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/TagManagerOperations.cpp)
add_executable(tag_operations_comparison tests/tag_operations_comparison.cpp)
target_link_libraries(tag_operations_comparison PRIVATE SaGameCore)
set(SA_TAG_OPERATIONS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for remaining tag operations")
if(SA_TAG_OPERATIONS_EXE)
    set(tag_operations_fixture "${CMAKE_CURRENT_BINARY_DIR}/tag_operations_oracle/fixture.txt")
    sa_add_oracle(tag_operations SCRIPT tools/prepare_tag_operations_oracle.py OUTPUT "${tag_operations_fixture}"
        ARGS "${SA_TAG_OPERATIONS_EXE}" "${tag_operations_fixture}"
        DEPENDS "${SA_TAG_OPERATIONS_EXE}" FOR tag_operations_comparison)
    add_test(NAME tag_operations_executable_comparison COMMAND tag_operations_comparison "${tag_operations_fixture}")
else()
    add_test(NAME tag_operations_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_TAG_OPERATIONS_EXE is empty")
    set_tests_properties(tag_operations_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
