# The sniper rifle's shot (CWeapon::FireSniper, CBulletInfo), the mouse target and its
# triangle (CPlayerPed::Compute3rdPersonMouseTarget, DrawTriangleForMouseRecruitPed) and the
# speed blur (CPostEffects::SpeedFX): docs/notes/sniper-shot.ru.md, mouse-target.ru.md and
# speed-fx.ru.md.
#
# -DSA_SNIPER_HUD_EXE=<gta_sa.exe>: tools/prepare_sniper_hud_oracle.py runs the executable's
# functions in Unicorn and sniper_hud_executable_comparison replays its results.
set(SA_SNIPER_HUD_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the sniper shot, mouse target and SpeedFX comparison")

target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/BulletInfo.cpp
    Source/SaGameCore/Private/MouseTarget.cpp
    Source/SaGameCore/Private/SpeedFx.cpp)
add_executable(sniper_hud_behavior tests/sniper_hud_behavior.cpp)
target_link_libraries(sniper_hud_behavior PRIVATE SaGameCore)
add_test(NAME sniper_hud_behavior COMMAND sniper_hud_behavior)
if(SA_SNIPER_HUD_EXE)
    set(sniper_hud_fixture "${CMAKE_CURRENT_BINARY_DIR}/sniper_hud_oracle/fixture.txt")
    sa_add_oracle(sniper_hud SCRIPT tools/prepare_sniper_hud_oracle.py OUTPUT "${sniper_hud_fixture}"
        ARGS "${SA_SNIPER_HUD_EXE}" "${sniper_hud_fixture}"
        DEPENDS "${SA_SNIPER_HUD_EXE}" FOR sniper_hud_behavior)
    add_test(NAME sniper_hud_executable_comparison COMMAND sniper_hud_behavior "${sniper_hud_fixture}")
endif()
