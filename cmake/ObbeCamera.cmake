# The vehicle cinematic camera (ObbeCamera.h, car zoom 5). docs/notes/obbe-camera.ru.md.
add_executable(obbe_camera_comparison tests/obbe_camera_comparison.cpp)
target_link_libraries(obbe_camera_comparison PRIVATE SaGameCore)
add_test(NAME obbe_camera_behavior COMMAND obbe_camera_comparison)
set(SA_OBBE_CAMERA_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the cinematic camera comparison")
if(SA_OBBE_CAMERA_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(obbe_camera_fixture "${CMAKE_CURRENT_BINARY_DIR}/obbe_camera_oracle/fixture.txt")
    sa_add_oracle(obbe_camera SCRIPT tools/prepare_obbe_camera_oracle.py OUTPUT "${obbe_camera_fixture}"
        ARGS "${SA_OBBE_CAMERA_EXE}" "${obbe_camera_fixture}"
        DEPENDS "${SA_OBBE_CAMERA_EXE}" FOR obbe_camera_comparison)
    add_test(NAME obbe_camera_executable_comparison COMMAND obbe_camera_comparison "${obbe_camera_fixture}")
endif()
