# The camera view cycling of CCamera::CamControl (CameraZoom.h, the V key) and the zoom tables.
# docs/notes/follow-camera.ru.md.
add_executable(camera_zoom_comparison tests/camera_zoom_comparison.cpp)
target_link_libraries(camera_zoom_comparison PRIVATE SaGameCore)
add_test(NAME camera_zoom_behavior COMMAND camera_zoom_comparison)
set(SA_CAMERA_ZOOM_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the camera zoom comparison")
if(SA_CAMERA_ZOOM_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(camera_zoom_fixture "${CMAKE_CURRENT_BINARY_DIR}/camera_zoom_oracle/fixture.txt")
    sa_add_oracle(camera_zoom SCRIPT tools/prepare_camera_zoom_oracle.py OUTPUT "${camera_zoom_fixture}"
        ARGS "${SA_CAMERA_ZOOM_EXE}" "${camera_zoom_fixture}"
        DEPENDS "${SA_CAMERA_ZOOM_EXE}" FOR camera_zoom_comparison)
    add_test(NAME camera_zoom_executable_comparison COMMAND camera_zoom_comparison "${camera_zoom_fixture}")
endif()
