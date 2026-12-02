# Interiors and mission audio: CEntryExitManager / CEntryExit transitions (EntryExits.cpp, listed
# with the world streaming sources) and CAEScriptAudioEntity's mission audio slots (AudioScript.cpp):
# docs/notes/interiors.ru.md. The bank lookup is compared with the executable in Unicorn.

target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/AudioScript.cpp
    Source/SaGameCore/Private/ScriptCommandsInteriors.cpp)
add_executable(entry_exit_behavior tests/entry_exit_behavior.cpp)
target_link_libraries(entry_exit_behavior PRIVATE SaGameCore)
add_test(NAME entry_exit_behavior COMMAND entry_exit_behavior)
set(SA_ENTRY_EXIT_INIT_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the entry-exit initialization comparison")
if(SA_ENTRY_EXIT_INIT_EXE)
    set(entry_exit_init_fixture "${CMAKE_CURRENT_BINARY_DIR}/entry_exit_init_oracle/fixture.txt")
    sa_add_oracle(entry_exit_init SCRIPT tools/prepare_entry_exit_init_oracle.py
        OUTPUT "${entry_exit_init_fixture}"
        ARGS "${SA_ENTRY_EXIT_INIT_EXE}" "${entry_exit_init_fixture}"
        DEPENDS "${SA_ENTRY_EXIT_INIT_EXE}" FOR entry_exit_behavior)
    add_test(NAME entry_exit_init_executable_comparison COMMAND entry_exit_behavior "${entry_exit_init_fixture}")
endif()
add_executable(mission_audio_behavior tests/mission_audio_behavior.cpp)
target_link_libraries(mission_audio_behavior PRIVATE SaGameCore)
add_test(NAME mission_audio_behavior COMMAND mission_audio_behavior)

add_executable(mission_audio_comparison tests/mission_audio_comparison.cpp)
target_link_libraries(mission_audio_comparison PRIVATE SaGameCore)
set(SA_MISSION_AUDIO_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the mission audio comparison")
if(SA_MISSION_AUDIO_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(mission_audio_fixture "${CMAKE_CURRENT_BINARY_DIR}/mission_audio_oracle/fixture.txt")
    sa_add_oracle(mission_audio SCRIPT tools/prepare_mission_audio_oracle.py OUTPUT "${mission_audio_fixture}"
        ARGS "${SA_MISSION_AUDIO_EXE}" "${mission_audio_fixture}"
        DEPENDS "${SA_MISSION_AUDIO_EXE}" FOR mission_audio_comparison)
    add_test(NAME mission_audio_executable_comparison COMMAND mission_audio_comparison "${mission_audio_fixture}")
else()
    add_test(NAME mission_audio_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_MISSION_AUDIO_EXE is empty")
    set_tests_properties(mission_audio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

set(SA_ENTRY_EXIT_CARRIED_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for carried object transitions")
if(SA_ENTRY_EXIT_CARRIED_EXE)
    set(carried_fixture "${CMAKE_CURRENT_BINARY_DIR}/entry_exit_carried.txt")
    sa_add_oracle(entry_exit_carried SCRIPT tools/prepare_entry_exit_carried_oracle.py
        OUTPUT "${carried_fixture}"
        ARGS "${SA_ENTRY_EXIT_CARRIED_EXE}" "${carried_fixture}"
        DEPENDS "${SA_ENTRY_EXIT_CARRIED_EXE}" FOR entry_exit_behavior)
    add_test(NAME entry_exit_carried_comparison
        COMMAND entry_exit_behavior --carried "${carried_fixture}")
endif()
