# The clothes shops, barbers, tattoo parlours and wardrobes: the named clip of TASK_PLAY_ANIM
# that their scripts play on CJ (docs/notes/clothes-shops.ru.md), and the objects they make with
# CREATE_OBJECT and animate with PLAY_OBJECT_ANIM (docs/notes/script-objects.ru.md).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/ScriptNamedAnim.cpp
    Source/SaGameCore/Private/ScriptObjects.cpp)
add_executable(script_anim_comparison tests/script_anim_comparison.cpp)
target_link_libraries(script_anim_comparison PRIVATE SaGameCore)
add_test(NAME script_anim_behavior COMMAND script_anim_comparison)
set(SA_SCRIPT_ANIM_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the TASK_PLAY_ANIM flag comparison")
if(SA_SCRIPT_ANIM_EXE)
    set(script_anim_fixture "${CMAKE_CURRENT_BINARY_DIR}/script_anim_oracle/fixture.txt")
    sa_add_oracle(script_anim SCRIPT tools/prepare_script_anim_oracle.py OUTPUT "${script_anim_fixture}"
        ARGS "${SA_SCRIPT_ANIM_EXE}" "${script_anim_fixture}"
        DEPENDS "${SA_SCRIPT_ANIM_EXE}" FOR script_anim_comparison)
    add_test(NAME script_anim_executable_comparison COMMAND script_anim_comparison "${script_anim_fixture}")
else()
    add_test(NAME script_anim_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_SCRIPT_ANIM_EXE is empty")
    set_tests_properties(script_anim_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
