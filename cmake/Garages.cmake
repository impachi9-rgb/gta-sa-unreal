# Garages: CGarages / CGarage (doors, Pay'n'Spray, bomb shops, mod shop doors, safehouses and
# impounds with their stored cars, the save block). docs/notes/garages.ru.md. SA_GARAGES_EXE
# (gta_sa.exe 1.0 US) runs tools/prepare_garages_oracle.py; without it only the behaviour runs.
set(SA_GARAGES_EXE "" CACHE FILEPATH "gta_sa.exe 1.0 US for the garages oracle")
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Garages.cpp
    Source/SaGameCore/Private/GarageCamera.cpp
    Source/SaGameCore/Private/HudGarageMessage.cpp
    Source/SaGameCore/Private/VehicleUpgrades.cpp)
add_executable(garages_behavior tests/garages_behavior.cpp)
target_link_libraries(garages_behavior PRIVATE SaGameCore)
add_test(NAME garages_behavior COMMAND garages_behavior)
add_executable(garages_comparison tests/garages_comparison.cpp)
target_link_libraries(garages_comparison PRIVATE SaGameCore)
if(SA_GARAGES_EXE)
    set(garages_fixture "${CMAKE_CURRENT_BINARY_DIR}/garages_oracle/fixture.txt")
    sa_add_oracle(garages SCRIPT tools/prepare_garages_oracle.py OUTPUT "${garages_fixture}"
        ARGS "${SA_GARAGES_EXE}" "${garages_fixture}"
        DEPENDS "${SA_GARAGES_EXE}" FOR garages_comparison)
    add_test(NAME garages_executable_comparison COMMAND garages_comparison "${garages_fixture}")
else()
    add_test(NAME garages_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_GARAGES_EXE is empty")
    set_tests_properties(garages_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
