# The visible weather (rain streaks, splashes, rain haze, sandstorm, rain grain, heat haze,
# moving fog, wet-road corona reflections) and the procedural plants (CPlantMgr, CGrassRenderer):
# docs/notes/weather-fx.ru.md and docs/notes/plants.ru.md.
#
# -DSA_WEATHER_FX_EXE=<gta_sa.exe>: tools/prepare_weather_fx_oracle.py runs the executable's
# functions in Unicorn and weather_fx_executable_comparison replays its results.
set(SA_WEATHER_FX_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the weather effects comparison")

target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/WeatherFx.cpp)
add_executable(weather_fx_comparison tests/weather_fx_comparison.cpp)
target_link_libraries(weather_fx_comparison PRIVATE SaGameCore)
add_test(NAME weather_fx_behavior COMMAND weather_fx_comparison)
if(SA_WEATHER_FX_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(weather_fx_fixture "${CMAKE_CURRENT_BINARY_DIR}/weather_fx_oracle/fixture.txt")
    sa_add_oracle(weather_fx SCRIPT tools/prepare_weather_fx_oracle.py OUTPUT "${weather_fx_fixture}"
        ARGS "${SA_WEATHER_FX_EXE}" "${weather_fx_fixture}"
        DEPENDS "${SA_WEATHER_FX_EXE}" FOR weather_fx_comparison)
    add_test(NAME weather_fx_executable_comparison COMMAND weather_fx_comparison "${weather_fx_fixture}")
endif()

# -DSA_PLANTS_EXE=<gta_sa.exe>: tools/prepare_plants_oracle.py runs CPlantMgr::Update and Render
# in Unicorn over generated worlds and plants_executable_comparison replays them.
set(SA_PLANTS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the procedural plants comparison")
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PlantMgr.cpp)
add_executable(plants_comparison tests/plants_comparison.cpp)
target_link_libraries(plants_comparison PRIVATE SaGameCore)
add_test(NAME plants_behavior COMMAND plants_comparison)
if(SA_PLANTS_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(plants_fixture "${CMAKE_CURRENT_BINARY_DIR}/plants_oracle/fixture.txt")
    sa_add_oracle(plants SCRIPT tools/prepare_plants_oracle.py OUTPUT "${plants_fixture}"
        ARGS "${SA_PLANTS_EXE}" "${plants_fixture}"
        DEPENDS "${SA_PLANTS_EXE}" FOR plants_comparison)
    add_test(NAME plants_executable_comparison COMMAND plants_comparison "${plants_fixture}")
endif()
