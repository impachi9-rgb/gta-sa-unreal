target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/ScriptedTaskRecords.cpp)
add_executable(scripted_task_records_comparison tests/scripted_task_records_comparison.cpp)
target_link_libraries(scripted_task_records_comparison PRIVATE SaGameCore)
set(SA_SCRIPTED_TASK_RECORDS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for scripted task records")
if(SA_SCRIPTED_TASK_RECORDS_EXE)
    set(record_fixture "${CMAKE_CURRENT_BINARY_DIR}/scripted_task_records_oracle/fixture.txt")
    sa_add_oracle(scripted_task_records SCRIPT tools/prepare_scripted_task_records_oracle.py OUTPUT "${record_fixture}"
        ARGS "${SA_SCRIPTED_TASK_RECORDS_EXE}" "${record_fixture}"
        DEPENDS "${SA_SCRIPTED_TASK_RECORDS_EXE}" FOR scripted_task_records_comparison)
    add_test(NAME scripted_task_records_executable_comparison COMMAND scripted_task_records_comparison "${record_fixture}")
else()
    add_test(NAME scripted_task_records_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_SCRIPTED_TASK_RECORDS_EXE is empty")
    set_tests_properties(scripted_task_records_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
