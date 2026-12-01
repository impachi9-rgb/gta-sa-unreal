# The weapons' particles (WeaponFx.h): docs/notes/weapon-fx.ru.md. The comparison runs the
# executable's own Fx_c::AddBulletImpact, AddWood, AddSparks, TriggerGunshot, CreateMatFromVec and
# FireInstantHit's gunshot switch in Unicorn, with g_surfaceInfos loaded from the user's
# content/data beside the executable.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/WeaponFx.cpp)
add_executable(weapon_fx_comparison tests/weapon_fx_comparison.cpp)
target_link_libraries(weapon_fx_comparison PRIVATE SaGameCore)
add_test(NAME weapon_fx_behavior COMMAND weapon_fx_comparison)

set(SA_WEAPON_FX_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the weapon FX comparison")
if(SA_WEAPON_FX_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    get_filename_component(weapon_fx_reference_dir "${SA_WEAPON_FX_EXE}" DIRECTORY)
    set(weapon_fx_data "${weapon_fx_reference_dir}/content/data")
    set(weapon_fx_fixture "${CMAKE_CURRENT_BINARY_DIR}/weapon_fx_oracle/fixture.txt")
    sa_add_oracle(weapon_fx SCRIPT tools/prepare_weapon_fx_oracle.py OUTPUT "${weapon_fx_fixture}"
        ARGS "${SA_WEAPON_FX_EXE}" "${weapon_fx_data}" "${weapon_fx_fixture}"
        DEPENDS "${SA_WEAPON_FX_EXE}" FOR weapon_fx_comparison)
    add_test(NAME weapon_fx_executable_comparison
        COMMAND weapon_fx_comparison "${weapon_fx_fixture}" "${weapon_fx_data}")
else()
    add_test(NAME weapon_fx_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_WEAPON_FX_EXE is empty")
    set_tests_properties(weapon_fx_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
