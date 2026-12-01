# CPointLights (AddLight, GenerateLightsAffectingObject) and Light's extra directional lights:
# PointLights.h, docs/notes/point-lights.ru.md, with the executable comparison of
# tools/prepare_point_lights_oracle.py.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PointLights.cpp)
add_executable(point_lights_comparison tests/point_lights_comparison.cpp)
target_link_libraries(point_lights_comparison PRIVATE SaGameCore)
add_test(NAME point_lights_behavior COMMAND point_lights_comparison)
set(SA_POINT_LIGHTS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the point lights comparison")
if(SA_POINT_LIGHTS_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(point_lights_fixture "${CMAKE_CURRENT_BINARY_DIR}/point_lights_oracle/fixture.txt")
    sa_add_oracle(point_lights SCRIPT tools/prepare_point_lights_oracle.py OUTPUT "${point_lights_fixture}"
        ARGS "${SA_POINT_LIGHTS_EXE}" "${point_lights_fixture}"
        DEPENDS "${SA_POINT_LIGHTS_EXE}" FOR point_lights_comparison)
    add_test(NAME point_lights_executable_comparison COMMAND point_lights_comparison "${point_lights_fixture}")
endif()

# The vehicles' dirt textures (CCarFXRenderer::InitialiseDirtTexture, CVehicle::Render): CarDirt.h.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarDirt.cpp)
add_executable(car_dirt_behavior tests/car_dirt_behavior.cpp)
target_link_libraries(car_dirt_behavior PRIVATE SaGameCore)
add_test(NAME car_dirt_behavior COMMAND car_dirt_behavior)
