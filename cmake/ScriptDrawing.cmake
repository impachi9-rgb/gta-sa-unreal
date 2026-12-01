# The scripts' own text and sprites (CTheScripts::IntroTextLines / IntroRectangles /
# ScriptSprites, CHud::DrawScriptText): bug 306, the arcade games. docs/notes/script-drawing.ru.md.
# SA_SCRIPT_DRAWING_EXE (gta_sa.exe 1.0 US) runs tools/prepare_script_drawing_oracle.py; without
# it only the behaviour runs.
set(SA_SCRIPT_DRAWING_EXE "" CACHE FILEPATH "gta_sa.exe 1.0 US for the script drawing oracle")
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/ScriptDrawing.cpp
    Source/SaGameCore/Private/ScriptCommandsDrawing.cpp)
add_executable(script_drawing_behavior tests/script_drawing_behavior.cpp)
target_link_libraries(script_drawing_behavior PRIVATE SaGameCore)
add_test(NAME script_drawing_behavior COMMAND script_drawing_behavior)
add_executable(script_drawing_comparison tests/script_drawing_comparison.cpp)
target_link_libraries(script_drawing_comparison PRIVATE SaGameCore)
if(SA_SCRIPT_DRAWING_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(script_drawing_fixture "${CMAKE_CURRENT_BINARY_DIR}/script_drawing_oracle/fixture.txt")
    sa_add_oracle(script_drawing SCRIPT tools/prepare_script_drawing_oracle.py OUTPUT "${script_drawing_fixture}"
        ARGS "${SA_SCRIPT_DRAWING_EXE}" "${script_drawing_fixture}"
        DEPENDS "${SA_SCRIPT_DRAWING_EXE}" FOR script_drawing_comparison)
    add_test(NAME script_drawing_executable_comparison COMMAND script_drawing_comparison "${script_drawing_fixture}")
endif()
# Bug 305: the vending machines' task clips and the sequence record (SaScriptPlayerTasks.cpp).
add_executable(vending_tasks_behavior tests/vending_tasks_behavior.cpp)
target_link_libraries(vending_tasks_behavior PRIVATE SaGameCore)
add_test(NAME vending_tasks_behavior COMMAND vending_tasks_behavior)
