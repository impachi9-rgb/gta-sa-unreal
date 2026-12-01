# Thrown, area-effect and first-person weapons (bug 31): CShotInfo and CWeapon::FireAreaEffect
# (ShotInfo.h), CTaskSimpleThrowProjectile and the thrown CWeapon::FireProjectile
# (ThrowProjectile.h), the first-person cameras (FirstPersonCamera.h) and the first-person
# crosshairs of CHud (HudFirstPerson.cpp). docs/notes/area-effect.ru.md, projectiles.ru.md,
# sniper-camera.ru.md.
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/ShotInfo.cpp
    Source/SaGameCore/Private/ThrowProjectile.cpp
    Source/SaGameCore/Private/FirstPersonCamera.cpp
    Source/SaGameCore/Private/HudFirstPerson.cpp)

add_executable(weapon_effects_behavior tests/weapon_effects_behavior.cpp)
target_link_libraries(weapon_effects_behavior PRIVATE SaGameCore)
add_test(NAME weapon_effects_behavior COMMAND weapon_effects_behavior)

# Executable comparisons: tools/prepare_area_effect_oracle.py (CShotInfo, FireAreaEffect's line,
# ExtinguishPointWithWater, the thrown FireProjectile) and tools/prepare_sniper_camera_oracle.py
# (Process_M16_1stPerson, Process_Rocket, WellBufferMe). Only the reviewed executable is needed.
add_executable(area_effect_comparison tests/area_effect_comparison.cpp)
target_link_libraries(area_effect_comparison PRIVATE SaGameCore)
add_executable(sniper_camera_comparison tests/sniper_camera_comparison.cpp)
target_link_libraries(sniper_camera_comparison PRIVATE SaGameCore)
set(SA_WEAPON_EFFECTS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the area-effect and sniper camera comparisons")
if(SA_WEAPON_EFFECTS_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(area_effect_fixture "${CMAKE_CURRENT_BINARY_DIR}/area_effect_oracle/fixture.txt")
    set(sniper_camera_fixture "${CMAKE_CURRENT_BINARY_DIR}/sniper_camera_oracle/fixture.txt")
    sa_add_oracle(area_effect SCRIPT tools/prepare_area_effect_oracle.py OUTPUT "${area_effect_fixture}"
        ARGS "${SA_WEAPON_EFFECTS_EXE}" "${area_effect_fixture}"
        DEPENDS "${SA_WEAPON_EFFECTS_EXE}" FOR area_effect_comparison)
    sa_add_oracle(sniper_camera SCRIPT tools/prepare_sniper_camera_oracle.py OUTPUT "${sniper_camera_fixture}"
        ARGS "${SA_WEAPON_EFFECTS_EXE}" "${sniper_camera_fixture}"
        DEPENDS "${SA_WEAPON_EFFECTS_EXE}" FOR sniper_camera_comparison)
    add_test(NAME area_effect_executable_comparison COMMAND area_effect_comparison "${area_effect_fixture}")
    add_test(NAME sniper_camera_executable_comparison COMMAND sniper_camera_comparison "${sniper_camera_fixture}")
else()
    foreach(skipped area_effect_executable_comparison sniper_camera_executable_comparison)
        add_test(NAME ${skipped} COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_WEAPON_EFFECTS_EXE is empty")
        set_tests_properties(${skipped} PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
    endforeach()
endif()
