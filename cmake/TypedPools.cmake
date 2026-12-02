target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/TypedPools.cpp)
set(SA_TYPED_POOLS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for typed pool operations")
if(SA_TYPED_POOLS_EXE)
    add_executable(typed_pools_comparison tests/typed_pools_comparison.cpp)
    target_link_libraries(typed_pools_comparison PRIVATE SaGameCore)
    set(typed_pools_fixture "${CMAKE_CURRENT_BINARY_DIR}/typed_pools.txt")
    sa_add_oracle(typed_pools SCRIPT tools/prepare_typed_pools_oracle.py
        OUTPUT "${typed_pools_fixture}" ARGS "${SA_TYPED_POOLS_EXE}" "${typed_pools_fixture}"
        DEPENDS "${SA_TYPED_POOLS_EXE}" FOR typed_pools_comparison)
    add_test(NAME typed_pools_comparison COMMAND typed_pools_comparison "${typed_pools_fixture}")
else()
    add_test(NAME typed_pools_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_TYPED_POOLS_EXE is empty")
    set_tests_properties(typed_pools_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
