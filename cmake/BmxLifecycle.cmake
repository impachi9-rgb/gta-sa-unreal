# sa-feature
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/BmxLifecycle.cpp)
add_executable(bmx_lifecycle_comparison tests/bmx_lifecycle_comparison.cpp)
target_link_libraries(bmx_lifecycle_comparison PRIVATE SaGameCore)
add_test(NAME bmx_lifecycle_behavior COMMAND bmx_lifecycle_comparison)
set(SA_BMX_LIFECYCLE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the BMX virtual overrides")
if(SA_BMX_LIFECYCLE_EXE)
    set(bmx_lifecycle_fixture "${CMAKE_CURRENT_BINARY_DIR}/bmx_lifecycle_oracle/fixture.txt")
    sa_add_oracle(bmx_lifecycle SCRIPT tools/prepare_bmx_lifecycle_oracle.py
        OUTPUT "${bmx_lifecycle_fixture}"
        ARGS "${SA_BMX_LIFECYCLE_EXE}" "${bmx_lifecycle_fixture}"
        DEPENDS "${SA_BMX_LIFECYCLE_EXE}" FOR bmx_lifecycle_comparison)
    add_test(NAME bmx_lifecycle_executable_comparison
        COMMAND bmx_lifecycle_comparison "${bmx_lifecycle_fixture}")
else()
    add_test(NAME bmx_lifecycle_executable_comparison
        COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_BMX_LIFECYCLE_EXE is empty")
    set_tests_properties(bmx_lifecycle_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
