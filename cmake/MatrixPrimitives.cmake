target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/MatrixPrimitives.cpp)
add_executable(matrix_primitives_behavior tests/matrix_primitives_behavior.cpp)
target_link_libraries(matrix_primitives_behavior PRIVATE SaGameCore)
add_test(NAME matrix_primitives_behavior COMMAND matrix_primitives_behavior)
add_executable(matrix_primitives_comparison tests/matrix_primitives_comparison.cpp)
target_link_libraries(matrix_primitives_comparison PRIVATE SaGameCore)
set(SA_MATRIX_PRIMITIVES_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for matrix primitives")
if(SA_MATRIX_PRIMITIVES_EXE)
    set(matrix_primitives_fixture "${CMAKE_CURRENT_BINARY_DIR}/matrix_primitives_oracle/fixture.txt")
    sa_add_oracle(matrix_primitives SCRIPT tools/prepare_matrix_primitives_oracle.py
        OUTPUT "${matrix_primitives_fixture}"
        ARGS "${SA_MATRIX_PRIMITIVES_EXE}" "${matrix_primitives_fixture}"
        DEPENDS "${SA_MATRIX_PRIMITIVES_EXE}" FOR matrix_primitives_comparison)
    add_test(NAME matrix_primitives_executable_comparison
        COMMAND matrix_primitives_comparison "${matrix_primitives_fixture}")
else()
    add_test(NAME matrix_primitives_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_MATRIX_PRIMITIVES_EXE is empty")
    set_tests_properties(matrix_primitives_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
