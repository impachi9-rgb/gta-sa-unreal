target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/MemoryManager.cpp)
add_executable(memory_manager_comparison tests/memory_manager_comparison.cpp)
target_link_libraries(memory_manager_comparison PRIVATE SaGameCore)
set(SA_MEMORY_MANAGER_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for memory manager wrappers/tracking")
if(SA_MEMORY_MANAGER_EXE)
    set(memory_fixture "${CMAKE_CURRENT_BINARY_DIR}/memory_manager_oracle/fixture.txt")
    sa_add_oracle(memory_manager SCRIPT tools/prepare_memory_manager_oracle.py OUTPUT "${memory_fixture}"
        ARGS "${SA_MEMORY_MANAGER_EXE}" "${memory_fixture}"
        DEPENDS "${SA_MEMORY_MANAGER_EXE}" FOR memory_manager_comparison)
    add_test(NAME memory_manager_executable_comparison COMMAND memory_manager_comparison "${memory_fixture}")
else()
    add_test(NAME memory_manager_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_MEMORY_MANAGER_EXE is empty")
    set_tests_properties(memory_manager_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
