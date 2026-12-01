# The pieces of a broken object (BreakObject.h: BreakManager_c, BreakObject_c):
# docs/notes/break-objects.ru.md. The comparison runs the executable's own functions in Unicorn.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/BreakObject.cpp)
add_executable(break_objects_behavior tests/break_objects_behavior.cpp)
target_link_libraries(break_objects_behavior PRIVATE SaGameCore)
add_test(NAME break_objects_behavior COMMAND break_objects_behavior)

add_executable(break_objects_comparison tests/break_objects_comparison.cpp)
target_link_libraries(break_objects_comparison PRIVATE SaGameCore)
set(SA_BREAK_OBJECTS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the break objects comparison")
if(SA_BREAK_OBJECTS_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(break_objects_fixture "${CMAKE_CURRENT_BINARY_DIR}/break_objects_oracle/fixture.txt")
    sa_add_oracle(break_objects SCRIPT tools/prepare_break_objects_oracle.py OUTPUT "${break_objects_fixture}"
        ARGS "${SA_BREAK_OBJECTS_EXE}" "${break_objects_fixture}"
        DEPENDS "${SA_BREAK_OBJECTS_EXE}" FOR break_objects_comparison)
    add_test(NAME break_objects_executable_comparison COMMAND break_objects_comparison "${break_objects_fixture}")
else()
    add_test(NAME break_objects_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_BREAK_OBJECTS_EXE is empty")
    set_tests_properties(break_objects_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
