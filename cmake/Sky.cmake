# The sky beyond the gradient (CClouds::Render, RenderBottomFromHeight, the volumetric clouds)
# and the birds (CBirds): docs/notes/sky.ru.md.
#
# -DSA_SKY_EXE=<gta_sa.exe>: tools/prepare_sky_oracle.py runs the executable's functions in
# Unicorn and sky_executable_comparison replays its results.
set(SA_SKY_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the sky comparison")

target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Sky.cpp)
add_executable(sky_comparison tests/sky_comparison.cpp)
target_link_libraries(sky_comparison PRIVATE SaGameCore)
add_test(NAME sky_behavior COMMAND sky_comparison)
if(SA_SKY_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(sky_fixture "${CMAKE_CURRENT_BINARY_DIR}/sky_oracle/fixture.txt")
    sa_add_oracle(sky SCRIPT tools/prepare_sky_oracle.py OUTPUT "${sky_fixture}"
        ARGS "${SA_SKY_EXE}" "${sky_fixture}"
        DEPENDS "${SA_SKY_EXE}" FOR sky_comparison)
    add_test(NAME sky_executable_comparison COMMAND sky_comparison "${sky_fixture}")
endif()
