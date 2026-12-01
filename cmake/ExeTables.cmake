# The tables of gta_sa.exe that the core reads at start (ExeTables.h) are never checked in: a test
# whose systems use them loads them from the player's executable named by SA_GAME_EXE
# (tests/ExeTablesForTests.h) and skips when it is empty.

set(SA_GAME_EXE "" CACHE FILEPATH "The player's gta_sa.exe 1.0 US: the data tables the core reads at start")
if(SA_GAME_EXE AND NOT EXISTS "${SA_GAME_EXE}")
    message(FATAL_ERROR "SA_GAME_EXE does not exist: ${SA_GAME_EXE}")
endif()

# sa_exe_tables_tests(<test>...): the tests get SA_GAME_EXE in their environment and are reported
# as skipped when they print "SKIP:".
function(sa_exe_tables_tests)
    foreach(test IN LISTS ARGN)
        if(NOT TEST ${test})
            continue() # an executable comparison that is not configured
        endif()
        set_property(TEST ${test} APPEND PROPERTY ENVIRONMENT "SA_GAME_EXE=${SA_GAME_EXE}")
        get_property(skip TEST ${test} PROPERTY SKIP_REGULAR_EXPRESSION)
        if(NOT skip)
            set_tests_properties(${test} PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
        endif()
    endforeach()
endfunction()

# The tests whose executables call sa_test::LoadExeTablesOrSkip.
sa_exe_tables_tests(
    anim_manager_behavior anim_manager_executable_comparison audio_engine_behavior
    audio_engine_game_data audio_speech_behavior audio_speech_game_data car_hits_ped_behavior
    car_hits_ped_executable_comparison collision_audio_executable_comparison
    coronas_comparison_behavior coronas_executable_comparison script_vm_behavior script_vm_executable_comparison
    script_vm_executable_layouts
    cutscene_audio_executable_comparison cutscene_behavior cutscene_content
    cutscene_executable_comparison drive_by_behavior drive_by_executable_comparison
    duck_executable_comparison fight_executable_comparison frontend_menu_behavior
    frontend_menu_executable_comparison interface_behavior
    jack_explosion_audio_executable_comparison mission_audio_behavior
    mission_audio_executable_comparison ped_climb_behavior ped_climb_executable_comparison
    ped_combat_behavior ped_combat_executable_comparison ped_events_executable_comparison
    ped_fall_behavior ped_fall_executable_comparison ped_jump_behavior
    ped_jump_executable_comparison ped_reactions_behavior ped_speech_behavior
    ped_speech_executable_comparison ped_water_behavior photo_phone_behavior
    player_anim_groups_behavior player_anim_groups_executable_comparison radio_executable_comparison
    traffic_audio_executable_comparison use_gun_behavior use_gun_executable_comparison
    weapon_behavior weapon_effects_behavior weapon_executable_comparison weapon_info_behavior
    weapon_info_executable_comparison
    cheat_behavior cheat_executable_comparison sky_behavior sky_executable_comparison
    stats_display_behavior stats_display_executable_comparison population_groups_behavior
    population_executable_comparison popcycle_behavior popcycle_executable_comparison
    traffic_occupants_behavior traffic_drivers_executable_comparison
    frontend_input_executable_comparison)
