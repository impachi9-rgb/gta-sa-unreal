# Interiors and mission audio: CEntryExitManager / CEntryExit transitions (EntryExits.cpp, listed
# with the world streaming sources) and CAEScriptAudioEntity's mission audio slots (AudioScript.cpp):
# docs/notes/interiors.ru.md. The bank lookup is compared with the executable in Unicorn.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/AudioScript.cpp
    Source/SaGameCore/Private/ModelIndices.cpp
    Source/SaGameCore/Private/ScriptCommandsInteriors.cpp)
add_executable(entry_exit_behavior tests/entry_exit_behavior.cpp)
target_link_libraries(entry_exit_behavior PRIVATE SaGameCore)
add_test(NAME entry_exit_behavior COMMAND entry_exit_behavior)
set(SA_ENTRY_EXIT_VISIBLE_AREAS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for visible entity area restoration")
if(SA_ENTRY_EXIT_VISIBLE_AREAS_EXE)
    set(visible_areas_fixture "${CMAKE_CURRENT_BINARY_DIR}/entry_exit_visible_areas.txt")
    sa_add_oracle(entry_exit_visible_areas SCRIPT tools/prepare_entry_exit_visible_areas_oracle.py
        OUTPUT "${visible_areas_fixture}"
        ARGS "${SA_ENTRY_EXIT_VISIBLE_AREAS_EXE}" "${visible_areas_fixture}"
        DEPENDS "${SA_ENTRY_EXIT_VISIBLE_AREAS_EXE}" FOR entry_exit_behavior)
    add_test(NAME entry_exit_visible_areas_comparison
        COMMAND entry_exit_behavior --visible-areas "${visible_areas_fixture}")
endif()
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

set(SA_ENTRY_EXIT_BURGLARY_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for burglary access")
if(SA_ENTRY_EXIT_BURGLARY_EXE)
    set(burglary_fixture "${CMAKE_CURRENT_BINARY_DIR}/burglary_oracle.txt")
    sa_add_oracle(entry_exit_burglary SCRIPT tools/prepare_entry_exit_burglary_oracle.py
        OUTPUT "${burglary_fixture}"
        ARGS "${SA_ENTRY_EXIT_BURGLARY_EXE}" "${burglary_fixture}"
        DEPENDS "${SA_ENTRY_EXIT_BURGLARY_EXE}" FOR entry_exit_behavior)
    add_test(NAME entry_exit_burglary_comparison
        COMMAND entry_exit_behavior --burglary "${burglary_fixture}")
endif()

set(SA_ENTRY_EXIT_RELATIVE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for relative interior coordinates")
if(SA_ENTRY_EXIT_RELATIVE_EXE)
    set(relative_fixture "${CMAKE_CURRENT_BINARY_DIR}/entry_exit_relative.txt")
    sa_add_oracle(entry_exit_relative SCRIPT tools/prepare_entry_exit_relative_oracle.py
        OUTPUT "${relative_fixture}"
        ARGS "${SA_ENTRY_EXIT_RELATIVE_EXE}" "${relative_fixture}"
        DEPENDS "${SA_ENTRY_EXIT_RELATIVE_EXE}" FOR entry_exit_behavior)
    add_test(NAME entry_exit_relative_comparison
        COMMAND entry_exit_behavior --relative "${relative_fixture}")
endif()

set(SA_ENTRY_EXIT_STACK_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for nested interior coordinates")
if(SA_ENTRY_EXIT_STACK_EXE)
    set(stack_relative_fixture "${CMAKE_CURRENT_BINARY_DIR}/entry_exit_stack.txt")
    sa_add_oracle(entry_exit_stack SCRIPT tools/prepare_entry_exit_stack_oracle.py
        OUTPUT "${stack_relative_fixture}"
        ARGS "${SA_ENTRY_EXIT_STACK_EXE}" "${stack_relative_fixture}"
        DEPENDS "${SA_ENTRY_EXIT_STACK_EXE}" FOR entry_exit_behavior)
    add_test(NAME entry_exit_stack_comparison
        COMMAND entry_exit_behavior --stack-relative "${stack_relative_fixture}")
endif()

set(SA_ENTRY_EXIT_RESTART_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for entry-exit restart cleanup")
if(SA_ENTRY_EXIT_RESTART_EXE)
    set(restart_fixture "${CMAKE_CURRENT_BINARY_DIR}/entry_exit_restart.txt")
    sa_add_oracle(entry_exit_restart SCRIPT tools/prepare_entry_exit_restart_oracle.py
        OUTPUT "${restart_fixture}"
        ARGS "${SA_ENTRY_EXIT_RESTART_EXE}" "${restart_fixture}"
        DEPENDS "${SA_ENTRY_EXIT_RESTART_EXE}" FOR entry_exit_behavior)
    add_test(NAME entry_exit_restart_comparison
        COMMAND entry_exit_behavior --restart "${restart_fixture}")
endif()

set(SA_ENTRY_EXIT_NEAREST_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for nearest entry-exit selection")
if(SA_ENTRY_EXIT_NEAREST_EXE)
    set(nearest_fixture "${CMAKE_CURRENT_BINARY_DIR}/entry_exit_nearest.txt")
    sa_add_oracle(entry_exit_nearest SCRIPT tools/prepare_entry_exit_nearest_oracle.py
        OUTPUT "${nearest_fixture}"
        ARGS "${SA_ENTRY_EXIT_NEAREST_EXE}" "${nearest_fixture}"
        DEPENDS "${SA_ENTRY_EXIT_NEAREST_EXE}" FOR entry_exit_behavior)
    add_test(NAME entry_exit_nearest_comparison
        COMMAND entry_exit_behavior --nearest "${nearest_fixture}")
endif()

set(SA_ENTRY_EXIT_REQUESTS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for object and population requests")
if(SA_ENTRY_EXIT_REQUESTS_EXE)
    set(requests_fixture "${CMAKE_CURRENT_BINARY_DIR}/entry_exit_requests.txt")
    sa_add_oracle(entry_exit_requests SCRIPT tools/prepare_entry_exit_requests_oracle.py
        OUTPUT "${requests_fixture}"
        ARGS "${SA_ENTRY_EXIT_REQUESTS_EXE}" "${requests_fixture}"
        DEPENDS "${SA_ENTRY_EXIT_REQUESTS_EXE}" FOR entry_exit_behavior)
    add_test(NAME entry_exit_requests_comparison
        COMMAND entry_exit_behavior --requests "${requests_fixture}")
endif()

set(SA_ENTRY_EXIT_SHUTDOWN_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for entry-exit manager shutdown")
if(SA_ENTRY_EXIT_SHUTDOWN_EXE)
    set(shutdown_fixture "${CMAKE_CURRENT_BINARY_DIR}/entry_exit_shutdown.txt")
    sa_add_oracle(entry_exit_shutdown SCRIPT tools/prepare_entry_exit_shutdown_oracle.py
        OUTPUT "${shutdown_fixture}"
        ARGS "${SA_ENTRY_EXIT_SHUTDOWN_EXE}" "${shutdown_fixture}"
        DEPENDS "${SA_ENTRY_EXIT_SHUTDOWN_EXE}" FOR entry_exit_behavior)
    add_test(NAME entry_exit_shutdown_comparison
        COMMAND entry_exit_behavior --shutdown "${shutdown_fixture}")
endif()

add_executable(model_indices_comparison tests/model_indices_comparison.cpp)
target_link_libraries(model_indices_comparison PRIVATE SaGameCore)
set(SA_MODEL_INDICES_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for named model-index initialization")
if(SA_MODEL_INDICES_EXE)
    set(model_indices_fixture "${CMAKE_CURRENT_BINARY_DIR}/model_indices.txt")
    sa_add_oracle(model_indices SCRIPT tools/prepare_model_indices_oracle.py
        OUTPUT "${model_indices_fixture}"
        ARGS "${SA_MODEL_INDICES_EXE}" "${model_indices_fixture}"
        DEPENDS "${SA_MODEL_INDICES_EXE}" FOR model_indices_comparison)
    add_test(NAME model_indices_comparison COMMAND model_indices_comparison "${model_indices_fixture}")
else()
    add_test(NAME model_indices_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_MODEL_INDICES_EXE is empty")
    set_tests_properties(model_indices_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

add_executable(entry_exit_gang_comparison tests/entry_exit_gang_comparison.cpp)
target_link_libraries(entry_exit_gang_comparison PRIVATE SaGameCore)
set(SA_ENTRY_EXIT_GANG_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for gang warp and empty curve hook")
if(SA_ENTRY_EXIT_GANG_EXE)
    set(gang_fixture "${CMAKE_CURRENT_BINARY_DIR}/entry_exit_gang.txt")
    sa_add_oracle(entry_exit_gang SCRIPT tools/prepare_entry_exit_gang_oracle.py
        OUTPUT "${gang_fixture}"
        ARGS "${SA_ENTRY_EXIT_GANG_EXE}" "${gang_fixture}"
        DEPENDS "${SA_ENTRY_EXIT_GANG_EXE}" FOR entry_exit_gang_comparison)
    add_test(NAME entry_exit_gang_comparison COMMAND entry_exit_gang_comparison "${gang_fixture}")
else()
    add_test(NAME entry_exit_gang_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_ENTRY_EXIT_GANG_EXE is empty")
    set_tests_properties(entry_exit_gang_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
