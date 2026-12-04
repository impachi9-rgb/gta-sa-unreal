# sa-feature
# Vehicle mods: what the host calls of sa::upgrades (GetUpgrade, SetupUpgradesAfterLoad, the
# stored mod state of the mod shops) and the mod commands of the script VM (ADD_VEHICLE_MOD and
# the others). docs/notes/garages.ru.md. The upgrade core itself is Garages.cmake's.
add_executable(vehicle_mods_behavior tests/vehicle_mods_behavior.cpp)
target_link_libraries(vehicle_mods_behavior PRIVATE SaGameCore)
target_include_directories(vehicle_mods_behavior PRIVATE tests)
add_test(NAME vehicle_mods_behavior COMMAND vehicle_mods_behavior)
