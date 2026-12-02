target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/MatrixLinkLists.cpp)
set(SA_MATRIX_LINK_LISTS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for matrix link lists")
if(SA_MATRIX_LINK_LISTS_EXE)
    add_executable(matrix_link_lists_comparison tests/matrix_link_lists_comparison.cpp)
    target_link_libraries(matrix_link_lists_comparison PRIVATE SaGameCore)
    set(matrix_link_lists_fixture "${CMAKE_CURRENT_BINARY_DIR}/matrix_link_lists.txt")
    sa_add_oracle(matrix_link_lists SCRIPT tools/prepare_matrix_link_lists_oracle.py
        OUTPUT "${matrix_link_lists_fixture}"
        ARGS "${SA_MATRIX_LINK_LISTS_EXE}" "${matrix_link_lists_fixture}"
        DEPENDS "${SA_MATRIX_LINK_LISTS_EXE}" FOR matrix_link_lists_comparison)
    add_test(NAME matrix_link_lists_comparison COMMAND matrix_link_lists_comparison "${matrix_link_lists_fixture}")
else()
    add_test(NAME matrix_link_lists_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_MATRIX_LINK_LISTS_EXE is empty")
    set_tests_properties(matrix_link_lists_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
