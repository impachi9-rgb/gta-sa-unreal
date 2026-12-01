# The helicopter searchlight and the police gunner (CHeli::ProcessControl 0x6C7050).
# docs/notes/aircraft.ru.md.
add_executable(heli_searchlight_comparison tests/heli_searchlight_comparison.cpp)
target_link_libraries(heli_searchlight_comparison PRIVATE SaGameCore)
add_test(NAME heli_searchlight_behavior COMMAND heli_searchlight_comparison)
set(SA_HELI_SEARCHLIGHT_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the heli searchlight comparison")
if(SA_HELI_SEARCHLIGHT_EXE)
    set(heli_searchlight_fixture "${CMAKE_CURRENT_BINARY_DIR}/heli_searchlight_oracle/fixture.txt")
    sa_add_oracle(heli_searchlight SCRIPT tools/prepare_heli_searchlight_oracle.py OUTPUT "${heli_searchlight_fixture}"
        ARGS "${SA_HELI_SEARCHLIGHT_EXE}" "${heli_searchlight_fixture}"
        DEPENDS "${SA_HELI_SEARCHLIGHT_EXE}" FOR heli_searchlight_comparison)
    add_test(NAME heli_searchlight_executable_comparison COMMAND heli_searchlight_comparison "${heli_searchlight_fixture}")
endif()
