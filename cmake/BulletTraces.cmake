# CBulletTraces (BulletTraces.h): the shot traces and the bullet-pass sound, bug 319.
# docs/notes/bullet-traces.ru.md. The comparison runs the executable's instructions in Unicorn.

target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/BulletTraces.cpp)
add_executable(bullet_traces_behavior tests/bullet_traces_behavior.cpp)
target_link_libraries(bullet_traces_behavior PRIVATE SaGameCore)
add_test(NAME bullet_traces_behavior COMMAND bullet_traces_behavior)
set(SA_BULLET_TRACES_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the bullet traces comparison")
if(SA_BULLET_TRACES_EXE)
    set(bullet_traces_fixture "${CMAKE_CURRENT_BINARY_DIR}/bullet_traces_oracle/fixture.txt")
    sa_add_oracle(bullet_traces SCRIPT tools/prepare_bullet_traces_oracle.py OUTPUT "${bullet_traces_fixture}"
        ARGS "${SA_BULLET_TRACES_EXE}" "${bullet_traces_fixture}"
        DEPENDS "${SA_BULLET_TRACES_EXE}" FOR bullet_traces_behavior)
    add_test(NAME bullet_traces_executable_comparison COMMAND bullet_traces_behavior "${bullet_traces_fixture}")
else()
    add_test(NAME bullet_traces_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_BULLET_TRACES_EXE is empty")
    set_tests_properties(bullet_traces_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
