# Script brains (CScriptsForBrains) and the commands of the shop, gym, tattoo and vending scripts.
# docs/notes/script-brains.ru.md. SA_BRAINS_EXE (gta_sa.exe 1.0 US) runs
# tools/prepare_brains_oracle.py; without it only the behaviour runs.
set(SA_BRAINS_EXE "" CACHE FILEPATH "gta_sa.exe 1.0 US for the script brains oracle")
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/ScriptBrains.cpp
    Source/SaGameCore/Private/ScriptCommandsShopScripts.cpp Source/SaGameCore/Private/ScriptWorldShopScripts.cpp)
add_executable(script_brains_behavior tests/script_brains_behavior.cpp)
target_link_libraries(script_brains_behavior PRIVATE SaGameCore)
add_test(NAME script_brains_behavior COMMAND script_brains_behavior)
add_executable(script_brains_comparison tests/script_brains_comparison.cpp)
target_link_libraries(script_brains_comparison PRIVATE SaGameCore)
if(SA_BRAINS_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(brains_fixture "${CMAKE_CURRENT_BINARY_DIR}/brains_oracle/fixture.txt")
    sa_add_oracle(brains SCRIPT tools/prepare_brains_oracle.py OUTPUT "${brains_fixture}"
        ARGS "${SA_BRAINS_EXE}" "${brains_fixture}"
        DEPENDS "${SA_BRAINS_EXE}" FOR script_brains_comparison)
    add_test(NAME script_brains_executable_comparison COMMAND script_brains_comparison "${brains_fixture}")
endif()
