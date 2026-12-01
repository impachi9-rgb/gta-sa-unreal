# The camera's flight between modes (CCamera::StartTransition and the blend of
# CCamera::Process): CameraTransition.h, docs/notes/camera-transition.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CameraTransition.cpp)
add_executable(camera_transition_comparison tests/camera_transition_comparison.cpp)
target_link_libraries(camera_transition_comparison PRIVATE SaGameCore)
add_test(NAME camera_transition_behavior COMMAND camera_transition_comparison)

# The transition runs no game data, so only the reviewed executable is needed.
set(SA_CAMERA_TRANSITION_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for camera transition comparisons")
if(SA_CAMERA_TRANSITION_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(camera_transition_fixture "${CMAKE_CURRENT_BINARY_DIR}/camera_transition_oracle/fixture.txt")
    sa_add_oracle(camera_transition SCRIPT tools/prepare_camera_transition_oracle.py OUTPUT "${camera_transition_fixture}"
        ARGS "${SA_CAMERA_TRANSITION_EXE}" "${camera_transition_fixture}"
        DEPENDS "${SA_CAMERA_TRANSITION_EXE}" FOR camera_transition_comparison)
    add_test(NAME camera_transition_executable_comparison COMMAND camera_transition_comparison
        "${camera_transition_fixture}")
else()
    add_test(NAME camera_transition_executable_comparison
        COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_CAMERA_TRANSITION_EXE is empty")
    set_tests_properties(camera_transition_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
