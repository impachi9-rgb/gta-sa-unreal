# Saved games (CGenericGameStorage and the block writers): SaveGame.h, docs/notes/savegame.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/SaveGame.cpp Source/SaGameCore/Private/Gangs.cpp
    Source/SaGameCore/Private/CarGenerators.cpp
    Source/SaGameCore/Private/SaveSystems.cpp)
add_executable(save_game_comparison tests/save_game_comparison.cpp)
target_link_libraries(save_game_comparison PRIVATE SaGameCore)
add_test(NAME save_game_behavior COMMAND save_game_comparison)
set(SA_SAVE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the saved-game comparison")
set(SA_SAVE_FILE "" CACHE FILEPATH "Optional copy of a real GTASAsf*.b for the saved-game comparison (only read)")
if(SA_SAVE_EXE)
    set(save_fixture "${CMAKE_CURRENT_BINARY_DIR}/save_oracle/fixture.txt")
    set(save_oracle_arguments "${SA_SAVE_EXE}" "${save_fixture}")
    set(save_oracle_inputs "${SA_SAVE_EXE}")
    if(SA_SAVE_FILE)
        list(APPEND save_oracle_arguments --save "${SA_SAVE_FILE}")
        list(APPEND save_oracle_inputs "${SA_SAVE_FILE}")
    endif()
    sa_add_oracle(save SCRIPT tools/prepare_save_oracle.py OUTPUT "${save_fixture}"
        ARGS ${save_oracle_arguments} DEPENDS ${save_oracle_inputs} FOR save_game_comparison)
    add_test(NAME save_game_executable_comparison COMMAND save_game_comparison "${save_fixture}")
endif()
