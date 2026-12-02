target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/DummyLifecycle.cpp)
set(SA_DUMMY_LIFECYCLE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for dummy lifecycle")
if(SA_DUMMY_LIFECYCLE_EXE)
    add_executable(dummy_lifecycle_comparison tests/dummy_lifecycle_comparison.cpp)
    target_link_libraries(dummy_lifecycle_comparison PRIVATE SaGameCore)
    set(dummy_lifecycle_fixture "${CMAKE_CURRENT_BINARY_DIR}/dummy_lifecycle.txt")
    sa_add_oracle(dummy_lifecycle SCRIPT tools/prepare_dummy_lifecycle_oracle.py
        OUTPUT "${dummy_lifecycle_fixture}" ARGS "${SA_DUMMY_LIFECYCLE_EXE}" "${dummy_lifecycle_fixture}"
        DEPENDS "${SA_DUMMY_LIFECYCLE_EXE}" FOR dummy_lifecycle_comparison)
    add_test(NAME dummy_lifecycle_comparison COMMAND dummy_lifecycle_comparison "${dummy_lifecycle_fixture}")
else()
    add_test(NAME dummy_lifecycle_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_DUMMY_LIFECYCLE_EXE is empty")
    set_tests_properties(dummy_lifecycle_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
