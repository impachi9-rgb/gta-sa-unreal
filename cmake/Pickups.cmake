# Pickups (CPickups, CPickup): the pool, collecting by the player and its effects.
# docs/notes/pickups.ru.md. Uses the weapon comparison's SA_WEAPON_EXE and SA_WEAPON_DATA.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Pickups.cpp
    Source/SaGameCore/Private/ScriptCommandsPickups.cpp)
add_executable(pickups_behavior tests/pickups_behavior.cpp)
target_link_libraries(pickups_behavior PRIVATE SaGameCore)
if(SA_WEAPON_DATA)
    add_test(NAME pickups_behavior COMMAND pickups_behavior "${SA_WEAPON_DATA}/weapon.dat")
else()
    add_test(NAME pickups_behavior COMMAND pickups_behavior)
endif()
if(SA_WEAPON_EXE AND SA_WEAPON_DATA)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(pickups_fixture "${CMAKE_CURRENT_BINARY_DIR}/pickups_oracle/fixture.txt")
    sa_add_oracle(pickups SCRIPT tools/prepare_pickups_oracle.py OUTPUT "${pickups_fixture}"
        ARGS "${SA_WEAPON_EXE}" "${SA_WEAPON_DATA}/weapon.dat" "${SA_WEAPON_DATA}/melee.dat" "${pickups_fixture}"
        DEPENDS "${SA_WEAPON_EXE}" "${SA_WEAPON_DATA}/weapon.dat" "${SA_WEAPON_DATA}/melee.dat" FOR pickups_behavior)
    add_test(NAME pickups_executable_comparison COMMAND pickups_behavior "${SA_WEAPON_DATA}/weapon.dat"
        "${pickups_fixture}")
endif()
# Snapshot pickups: DoPickUpEffects' camera-only drawing and PictureTaken (docs/notes/snapshots.ru.md).
add_executable(snapshots_behavior tests/snapshots_behavior.cpp)
target_link_libraries(snapshots_behavior PRIVATE SaGameCore)
add_test(NAME snapshots_behavior COMMAND snapshots_behavior)
