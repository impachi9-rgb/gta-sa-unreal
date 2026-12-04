# Weapons (P8): CWeaponInfo (weapon.dat) and CTaskSimpleFight's combo table (melee.dat).
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/DataScan.cpp
    Source/SaGameCore/Private/WeaponInfo.cpp
    Source/SaGameCore/Private/MeleeData.cpp)
add_executable(weapon_info_behavior tests/weapon_info_behavior.cpp)
target_link_libraries(weapon_info_behavior PRIVATE SaGameCore)
add_test(NAME weapon_info_behavior COMMAND weapon_info_behavior)

# -DSA_WEAPON_EXE=<gta_sa.exe> -DSA_WEAPON_DATA=<content/data>: the executable's loaders on the
# user's weapon.dat and melee.dat and seeded mutations of them (tools/prepare_weapon_info_oracle.py).
set(SA_WEAPON_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the weapon comparisons")
set(SA_WEAPON_DATA "" CACHE PATH "The user's content/data directory with weapon.dat and melee.dat")
if(SA_WEAPON_EXE AND SA_WEAPON_DATA)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(weapon_info_oracle "${CMAKE_CURRENT_BINARY_DIR}/weapon_info_oracle")
    sa_add_oracle(weapon_info SCRIPT tools/prepare_weapon_info_oracle.py OUTPUT "${weapon_info_oracle}/cases.txt"
        ARGS "${SA_WEAPON_EXE}" "${SA_WEAPON_DATA}/weapon.dat" "${SA_WEAPON_DATA}/melee.dat" "${weapon_info_oracle}"
        DEPENDS "${SA_WEAPON_EXE}" "${SA_WEAPON_DATA}/weapon.dat" "${SA_WEAPON_DATA}/melee.dat" FOR weapon_info_behavior)
    add_test(NAME weapon_info_executable_comparison COMMAND weapon_info_behavior "${weapon_info_oracle}")
elseif(SA_WEAPON_EXE OR SA_WEAPON_DATA)
    message(FATAL_ERROR "The weapon comparisons need both SA_WEAPON_EXE and SA_WEAPON_DATA")
endif()

# CWeapon and a ped's weapon slots (Weapon, PedWeapons).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Weapon.cpp Source/SaGameCore/Private/PedWeapons.cpp)
add_executable(weapon_behavior tests/weapon_behavior.cpp)
target_link_libraries(weapon_behavior PRIVATE SaGameCore)
if(SA_WEAPON_DATA)
    add_test(NAME weapon_behavior COMMAND weapon_behavior "${SA_WEAPON_DATA}/weapon.dat")
else()
    add_test(NAME weapon_behavior COMMAND weapon_behavior)
endif()
if(SA_WEAPON_EXE AND SA_WEAPON_DATA)
    set(weapon_fixture "${CMAKE_CURRENT_BINARY_DIR}/weapon_oracle/fixture.txt")
    sa_add_oracle(weapon SCRIPT tools/prepare_weapon_oracle.py OUTPUT "${weapon_fixture}"
        ARGS "${SA_WEAPON_EXE}" "${SA_WEAPON_DATA}/weapon.dat" "${SA_WEAPON_DATA}/melee.dat" "${weapon_fixture}"
        DEPENDS "${SA_WEAPON_EXE}" "${SA_WEAPON_DATA}/weapon.dat" "${SA_WEAPON_DATA}/melee.dat" FOR weapon_behavior)
    add_test(NAME weapon_executable_comparison COMMAND weapon_behavior "${SA_WEAPON_DATA}/weapon.dat" "${weapon_fixture}")
endif()

# CWeapon::FireInstantHit for a ped shooter (WeaponFire).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/WeaponFire.cpp)
add_executable(weapon_fire_behavior tests/weapon_fire_behavior.cpp)
target_link_libraries(weapon_fire_behavior PRIVATE SaGameCore)
if(SA_WEAPON_DATA)
    add_test(NAME weapon_fire_behavior COMMAND weapon_fire_behavior "${SA_WEAPON_DATA}/weapon.dat")
endif()
if(SA_WEAPON_EXE AND SA_WEAPON_DATA)
    set(weapon_fire_fixture "${CMAKE_CURRENT_BINARY_DIR}/weapon_fire_oracle/fixture.txt")
    sa_add_oracle(weapon_fire SCRIPT tools/prepare_weapon_fire_oracle.py OUTPUT "${weapon_fire_fixture}"
        ARGS "${SA_WEAPON_EXE}" "${SA_WEAPON_DATA}/weapon.dat" "${SA_WEAPON_DATA}/melee.dat" "${weapon_fire_fixture}"
        DEPENDS "${SA_WEAPON_EXE}" "${SA_WEAPON_DATA}/weapon.dat" "${SA_WEAPON_DATA}/melee.dat"
        FOR weapon_fire_behavior)
    add_test(NAME weapon_fire_executable_comparison COMMAND weapon_fire_behavior "${SA_WEAPON_DATA}/weapon.dat"
        "${weapon_fire_fixture}")
endif()

# The aim camera (CCam::Process_AimWeapon) in follow_camera_behavior: the executable's frames in
# MODE_AIMWEAPON (tools/prepare_aim_camera_oracle.py).
if(SA_WEAPON_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(aim_camera_fixture "${CMAKE_CURRENT_BINARY_DIR}/aim_camera_oracle/fixture.txt")
    sa_add_oracle(aim_camera SCRIPT tools/prepare_aim_camera_oracle.py OUTPUT "${aim_camera_fixture}"
        ARGS "${SA_WEAPON_EXE}" "${aim_camera_fixture}"
        DEPENDS "${SA_WEAPON_EXE}" FOR follow_camera_behavior)
    add_test(NAME aim_camera_executable_comparison COMMAND follow_camera_behavior "${aim_camera_fixture}")
endif()

# Weapon damage to vehicles (CVehicle::InflictDamage).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/VehicleDamage.cpp)
add_executable(vehicle_damage_behavior tests/vehicle_damage_behavior.cpp)
target_link_libraries(vehicle_damage_behavior PRIVATE SaGameCore)
add_test(NAME vehicle_damage_behavior COMMAND vehicle_damage_behavior)
if(SA_WEAPON_EXE)
    set(vehicle_damage_fixture "${CMAKE_CURRENT_BINARY_DIR}/vehicle_damage_oracle/fixture.txt")
    sa_add_oracle(vehicle_damage SCRIPT tools/prepare_vehicle_damage_oracle.py OUTPUT "${vehicle_damage_fixture}"
        ARGS "${SA_WEAPON_EXE}" "${vehicle_damage_fixture}"
        DEPENDS "${SA_WEAPON_EXE}" FOR vehicle_damage_behavior)
    add_test(NAME vehicle_damage_executable_comparison COMMAND vehicle_damage_behavior "${vehicle_damage_fixture}")
endif()

# Where a bullet lands (CWeapon::DoBulletImpact).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/BulletImpact.cpp)
add_executable(bullet_impact_behavior tests/bullet_impact_behavior.cpp)
target_link_libraries(bullet_impact_behavior PRIVATE SaGameCore)
add_test(NAME bullet_impact_behavior COMMAND bullet_impact_behavior)
if(SA_WEAPON_EXE)
    set(bullet_impact_fixture "${CMAKE_CURRENT_BINARY_DIR}/bullet_impact_oracle/fixture.txt")
    sa_add_oracle(bullet_impact SCRIPT tools/prepare_bullet_impact_oracle.py OUTPUT "${bullet_impact_fixture}"
        ARGS "${SA_WEAPON_EXE}" "${bullet_impact_fixture}"
        DEPENDS "${SA_WEAPON_EXE}" FOR bullet_impact_behavior)
    add_test(NAME bullet_impact_executable_comparison COMMAND bullet_impact_behavior "${bullet_impact_fixture}")
endif()

# The damage a weapon or a blow does to a ped (CWeapon::GenerateDamageEvent).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/DamageEvent.cpp)
add_executable(damage_event_behavior tests/damage_event_behavior.cpp)
target_link_libraries(damage_event_behavior PRIVATE SaGameCore)
add_test(NAME damage_event_behavior COMMAND damage_event_behavior)
if(SA_WEAPON_EXE)
    set(damage_event_fixture "${CMAKE_CURRENT_BINARY_DIR}/damage_event_oracle/fixture.txt")
    sa_add_oracle(damage_event SCRIPT tools/prepare_damage_event_oracle.py OUTPUT "${damage_event_fixture}"
        ARGS "${SA_WEAPON_EXE}" "${damage_event_fixture}"
        DEPENDS "${SA_WEAPON_EXE}" FOR damage_event_behavior)
    add_test(NAME damage_event_executable_comparison COMMAND damage_event_behavior "${damage_event_fixture}")
endif()

# The animation a damaged ped plays (CEventDamage::ComputeDeathAnim / ComputeDamageAnim).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/DamageAnim.cpp Source/SaGameCore/Private/RemoveBodyPart.cpp)
add_executable(damage_anim_behavior tests/damage_anim_behavior.cpp)
target_link_libraries(damage_anim_behavior PRIVATE SaGameCore)
add_test(NAME damage_anim_behavior COMMAND damage_anim_behavior)
if(SA_WEAPON_EXE)
    set(damage_anim_fixture "${CMAKE_CURRENT_BINARY_DIR}/damage_anim_oracle/fixture.txt")
    sa_add_oracle(damage_anim SCRIPT tools/prepare_damage_anim_oracle.py OUTPUT "${damage_anim_fixture}"
        ARGS "${SA_WEAPON_EXE}" "${damage_anim_fixture}"
        DEPENDS "${SA_WEAPON_EXE}" FOR damage_anim_behavior)
    add_test(NAME damage_anim_executable_comparison COMMAND damage_anim_behavior "${damage_anim_fixture}")
endif()

# The gun task (CTaskSimpleUseGun), the torso IK it drives and the player's gun control.
# -DSA_USE_GUN_EXE=<gta_sa.exe>: the executable's task, frame by frame (tools/prepare_use_gun_oracle.py).
# The weapon tick rate (WeaponTickRate.cpp, docs/notes/weapon-tick-rate.ru.md): its clock and the
# aim walk's own rate are tested in use_gun_behavior; tools/prepare_weapon_tick_oracle.py runs the
# task at 100, 500 and 1000 FPS (and with SA-MP's ControlGunMove step) for the same comparison.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/UseGun.cpp Source/SaGameCore/Private/IkChain.cpp
    Source/SaGameCore/Private/WeaponTickRate.cpp)
add_executable(use_gun_behavior tests/use_gun_behavior.cpp)
target_link_libraries(use_gun_behavior PRIVATE SaGameCore)
add_test(NAME use_gun_behavior COMMAND use_gun_behavior)
set(SA_USE_GUN_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the gun task comparison")
if(SA_USE_GUN_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(use_gun_fixture "${CMAKE_CURRENT_BINARY_DIR}/use_gun_oracle/fixture.txt")
    sa_add_oracle(use_gun SCRIPT tools/prepare_use_gun_oracle.py OUTPUT "${use_gun_fixture}"
        ARGS "${SA_USE_GUN_EXE}" "${use_gun_fixture}"
        DEPENDS "${SA_USE_GUN_EXE}" FOR use_gun_behavior)
    add_test(NAME use_gun_executable_comparison COMMAND use_gun_behavior "${use_gun_fixture}")
    set(weapon_tick_fixture "${CMAKE_CURRENT_BINARY_DIR}/weapon_tick_oracle/fixture.txt")
    sa_add_oracle(weapon_tick SCRIPT tools/prepare_weapon_tick_oracle.py OUTPUT "${weapon_tick_fixture}"
        ARGS "${SA_USE_GUN_EXE}" "${weapon_tick_fixture}"
        DEPENDS "${SA_USE_GUN_EXE}" FOR use_gun_behavior)
    add_test(NAME weapon_tick_executable_comparison COMMAND use_gun_behavior "${weapon_tick_fixture}")
else()
    add_test(NAME weapon_tick_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_USE_GUN_EXE is empty")
    set_tests_properties(weapon_tick_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The player's walk stick while a two-handed gun aims (CTaskSimplePlayerOnFoot::PlayerControlZeldaWeapon).
# With SA_USE_GUN_EXE: the executable's function on generated pads (tools/prepare_zelda_weapon_oracle.py).
add_executable(zelda_weapon_behavior tests/zelda_weapon_behavior.cpp)
target_link_libraries(zelda_weapon_behavior PRIVATE SaGameCore)
add_test(NAME zelda_weapon_behavior COMMAND zelda_weapon_behavior)
if(SA_USE_GUN_EXE)
    set(zelda_weapon_fixture "${CMAKE_CURRENT_BINARY_DIR}/zelda_weapon_oracle/fixture.txt")
    sa_add_oracle(zelda_weapon SCRIPT tools/prepare_zelda_weapon_oracle.py OUTPUT "${zelda_weapon_fixture}"
        ARGS "${SA_USE_GUN_EXE}" "${zelda_weapon_fixture}"
        DEPENDS "${SA_USE_GUN_EXE}" FOR zelda_weapon_behavior)
    add_test(NAME zelda_weapon_executable_comparison COMMAND zelda_weapon_behavior "${zelda_weapon_fixture}")
endif()

# The player's motion group from the weapon in the hand (CPlayerPed::ProcessAnimGroups,
# ReApplyMoveAnims). -DSA_PLAYER_ANIM_GROUPS_EXE=<gta_sa.exe>: the executable's choices
# (tools/prepare_player_anim_groups_oracle.py).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PlayerAnimGroups.cpp)
add_executable(player_anim_groups_comparison tests/player_anim_groups_comparison.cpp)
target_link_libraries(player_anim_groups_comparison PRIVATE SaGameCore)
add_test(NAME player_anim_groups_behavior COMMAND player_anim_groups_comparison)
set(SA_PLAYER_ANIM_GROUPS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the player motion group comparison")
if(SA_PLAYER_ANIM_GROUPS_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(player_anim_groups_fixture "${CMAKE_CURRENT_BINARY_DIR}/player_anim_groups_oracle/fixture.txt")
    sa_add_oracle(player_anim_groups SCRIPT tools/prepare_player_anim_groups_oracle.py OUTPUT "${player_anim_groups_fixture}"
        ARGS "${SA_PLAYER_ANIM_GROUPS_EXE}" "${player_anim_groups_fixture}"
        DEPENDS "${SA_PLAYER_ANIM_GROUPS_EXE}" FOR player_anim_groups_comparison)
    add_test(NAME player_anim_groups_executable_comparison
        COMMAND player_anim_groups_comparison "${player_anim_groups_fixture}")
else()
    add_test(NAME player_anim_groups_executable_comparison
        COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PLAYER_ANIM_GROUPS_EXE is empty")
    set_tests_properties(player_anim_groups_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The driver's drive-by (CVehicle::DoDriveByShootings, CWeapon::FireFromCar, the shot line of
# FireInstantHitFromCar and DoDriveByAutoAiming). docs/notes/drive-by.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/DriveBy.cpp)
add_executable(drive_by_behavior tests/drive_by_behavior.cpp)
target_link_libraries(drive_by_behavior PRIVATE SaGameCore)
if(SA_WEAPON_DATA)
    add_test(NAME drive_by_behavior COMMAND drive_by_behavior "${SA_WEAPON_DATA}/weapon.dat")
endif()
set(SA_DRIVE_BY_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the drive-by comparison")
if(SA_DRIVE_BY_EXE AND SA_WEAPON_DATA)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(drive_by_fixture "${CMAKE_CURRENT_BINARY_DIR}/drive_by_oracle/fixture.txt")
    sa_add_oracle(drive_by SCRIPT tools/prepare_drive_by_oracle.py OUTPUT "${drive_by_fixture}"
        ARGS "${SA_DRIVE_BY_EXE}" "${SA_WEAPON_DATA}/weapon.dat" "${SA_WEAPON_DATA}/melee.dat" "${drive_by_fixture}"
        DEPENDS "${SA_DRIVE_BY_EXE}" "${SA_WEAPON_DATA}/weapon.dat" "${SA_WEAPON_DATA}/melee.dat"
        FOR drive_by_behavior)
    add_test(NAME drive_by_executable_comparison COMMAND drive_by_behavior "${SA_WEAPON_DATA}/weapon.dat"
        "${drive_by_fixture}")
endif()

# CTaskSimpleGangDriveBy: passengers, AI and script peds, the player with the Driveby cheat.
# docs/notes/drive-by.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/GangDriveBy.cpp)
add_executable(gang_drive_by_behavior tests/gang_drive_by_behavior.cpp)
target_link_libraries(gang_drive_by_behavior PRIVATE SaGameCore)
if(SA_WEAPON_DATA)
    add_test(NAME gang_drive_by_behavior COMMAND gang_drive_by_behavior "${SA_WEAPON_DATA}/weapon.dat")
endif()
set(SA_GANG_DRIVE_BY_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the gang drive-by comparison")
if(SA_GANG_DRIVE_BY_EXE AND SA_WEAPON_DATA)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(gang_drive_by_fixture "${CMAKE_CURRENT_BINARY_DIR}/gang_drive_by_oracle/fixture.txt")
    sa_add_oracle(gang_drive_by SCRIPT tools/prepare_gang_drive_by_oracle.py OUTPUT "${gang_drive_by_fixture}"
        ARGS "${SA_GANG_DRIVE_BY_EXE}" "${SA_WEAPON_DATA}/weapon.dat" "${SA_WEAPON_DATA}/melee.dat"
            "${gang_drive_by_fixture}"
        DEPENDS "${SA_GANG_DRIVE_BY_EXE}" "${SA_WEAPON_DATA}/weapon.dat" "${SA_WEAPON_DATA}/melee.dat"
        FOR gang_drive_by_behavior)
    add_test(NAME gang_drive_by_executable_comparison COMMAND gang_drive_by_behavior
        "${SA_WEAPON_DATA}/weapon.dat" "${gang_drive_by_fixture}")
endif()

# The camera weapon's photograph (CPostEffects::Render, CSpecialFX::Render2DFXs) and the mobile
# phone task (CTaskComplexUseMobilePhone), with the camera branch of ProcessPlayerWeapon.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Photograph.cpp Source/SaGameCore/Private/MobilePhone.cpp)
add_executable(photo_phone_behavior tests/photo_phone_behavior.cpp)
target_link_libraries(photo_phone_behavior PRIVATE SaGameCore)
add_test(NAME photo_phone_behavior COMMAND photo_phone_behavior)
