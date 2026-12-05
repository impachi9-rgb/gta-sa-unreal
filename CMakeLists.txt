cmake_minimum_required(VERSION 3.24)
project(SaGameCore LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The standalone core requires a 64-bit toolchain")
endif()

add_library(SaGameCore STATIC Source/SaGameCore/Private/GameClock.cpp
    Source/SaGameCore/Private/ExeImage.cpp
    Source/SaGameCore/Private/ExeTables.cpp
    Source/SaGameCore/Private/GameTimer.cpp
    Source/SaGameCore/Private/ScriptPedTasks.cpp
    Source/SaGameCore/Private/TimeCycle.cpp
    Source/SaGameCore/Private/Weather.cpp
    Source/SaGameCore/Private/WorldRenderer.cpp
    Source/SaGameCore/Private/CullZones.cpp
    Source/SaGameCore/Private/Occlusion.cpp
    Source/SaGameCore/Private/ColModel.cpp
    Source/SaGameCore/Private/Collision.cpp
    Source/SaGameCore/Private/CollisionWorld.cpp
    Source/SaGameCore/Private/CollisionModels.cpp
    Source/SaGameCore/Private/AnimClip.cpp
    Source/SaGameCore/Private/EntityLighting.cpp
    Source/SaGameCore/Private/ObjectData.cpp
    Source/SaGameCore/Private/MenuSettings.cpp
    Source/SaGameCore/Private/Gamma.cpp
    Source/SaGameCore/Private/TextureDeband.cpp
    Source/SaGameCore/Private/WaterLevel.cpp
    Source/SaGameCore/Private/WaterRender.cpp
    Source/SaGameCore/Private/WorldScan.cpp
    Source/SaGameCore/Private/LodSwapMeter.cpp
    Source/SaGameCore/Private/WorldHlod.cpp
    Source/SaGameCore/Private/WorldSlod.cpp
    Source/SaGameCore/Private/PathFind.cpp
    Source/SaGameCore/Private/PathFindQueries.cpp
    Source/SaGameCore/Private/PathFindSearch.cpp
    Source/SaGameCore/Private/Placement.cpp
    Source/SaGameCore/Private/GraphicsSettings.cpp
    Source/SaGameCore/Private/GraphicsSettingsCatalog.cpp
    Source/SaGameCore/Private/GraphicsScreenModel.cpp)
# The port's graphics settings: registry, profiles, the modern screen (docs/notes/graphics-settings.ru.md).
add_executable(graphics_settings_behavior tests/graphics_settings_behavior.cpp)
target_link_libraries(graphics_settings_behavior PRIVATE SaGameCore)
add_test(NAME graphics_settings_behavior COMMAND graphics_settings_behavior)
add_executable(placement_behavior tests/placement_behavior.cpp)
target_link_libraries(placement_behavior PRIVATE SaGameCore)
add_test(NAME placement_behavior COMMAND placement_behavior)
add_executable(anim_clip_behavior tests/anim_clip_behavior.cpp)
target_link_libraries(anim_clip_behavior PRIVATE SaGameCore)
add_test(NAME anim_clip_behavior COMMAND anim_clip_behavior)
add_executable(entity_lighting_behavior tests/entity_lighting_behavior.cpp)
target_link_libraries(entity_lighting_behavior PRIVATE SaGameCore)
add_test(NAME entity_lighting_behavior COMMAND entity_lighting_behavior)
add_executable(object_data_behavior tests/object_data_behavior.cpp)
target_link_libraries(object_data_behavior PRIVATE SaGameCore)
add_test(NAME object_data_behavior COMMAND object_data_behavior)
add_executable(menu_settings_behavior tests/menu_settings_behavior.cpp)
target_link_libraries(menu_settings_behavior PRIVATE SaGameCore)
add_test(NAME menu_settings_behavior COMMAND menu_settings_behavior)
add_executable(gamma_behavior tests/gamma_behavior.cpp)
target_link_libraries(gamma_behavior PRIVATE SaGameCore)
add_test(NAME gamma_behavior COMMAND gamma_behavior)
add_executable(texture_deband_behavior tests/texture_deband_behavior.cpp)
target_link_libraries(texture_deband_behavior PRIVATE SaGameCore)
add_test(NAME texture_deband_behavior COMMAND texture_deband_behavior)
target_include_directories(SaGameCore PUBLIC Source/SaGameCore/Public)
target_compile_features(SaGameCore PUBLIC cxx_std_20)
set_target_properties(SaGameCore PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
    target_compile_options(SaGameCore PRIVATE /W4 /WX /permissive- /fp:precise)
else()
    target_compile_options(SaGameCore PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
include(cmake/CoreDllInterface.cmake)

enable_testing()
add_executable(clock_behavior tests/clock_behavior.cpp)
target_link_libraries(clock_behavior PRIVATE SaGameCore)
add_test(NAME clock_behavior COMMAND clock_behavior)
# CClock against the executable (tools/prepare_clock_exe_oracle.py).
add_executable(clock_exe_comparison tests/clock_exe_comparison.cpp)
target_link_libraries(clock_exe_comparison PRIVATE SaGameCore)
add_executable(timecycle_behavior tests/timecycle_behavior.cpp)
target_link_libraries(timecycle_behavior PRIVATE SaGameCore)
add_test(NAME timecycle_behavior COMMAND timecycle_behavior)
# The original's own timecycle colours on its frames (tools/frame-capture, FrameCapture.log) against
# sa::TimeCycle with the same clock, weather and camera (docs/notes/dawn-colours.ru.md).
set(SA_TIMECYCLE_FRAMES_LOG "" CACHE FILEPATH "FrameCapture.log of the clean original with timecycle lines")
set(SA_TIMECYCLE_DAT "" CACHE FILEPATH "timecyc.dat the original read for those frames")
set(SA_TIMECYCLE_CONTENT "" CACHE PATH "Converted content root (maps/*.dat, IPLs) for the timecycle zones")
add_executable(timecycle_frames_comparison tests/timecycle_frames_comparison.cpp)
target_link_libraries(timecycle_frames_comparison PRIVATE SaGameCore)
if(SA_TIMECYCLE_FRAMES_LOG AND SA_TIMECYCLE_DAT)
    add_test(NAME timecycle_frames_comparison COMMAND timecycle_frames_comparison "${SA_TIMECYCLE_DAT}"
        "${SA_TIMECYCLE_FRAMES_LOG}" ${SA_TIMECYCLE_CONTENT})
endif()
add_executable(timer_behavior tests/timer_behavior.cpp)
target_link_libraries(timer_behavior PRIVATE SaGameCore)
add_test(NAME timer_behavior COMMAND timer_behavior)
add_executable(frame_loop_behavior tests/frame_loop_behavior.cpp)
target_link_libraries(frame_loop_behavior PRIVATE SaGameCore)
add_test(NAME frame_loop_behavior COMMAND frame_loop_behavior)
add_executable(weather_behavior tests/weather_behavior.cpp)
target_link_libraries(weather_behavior PRIVATE SaGameCore)
add_test(NAME weather_behavior COMMAND weather_behavior)
add_executable(renderer_behavior tests/renderer_behavior.cpp)
target_link_libraries(renderer_behavior PRIVATE SaGameCore)
add_test(NAME renderer_behavior COMMAND renderer_behavior)
add_executable(colmodel_behavior tests/colmodel_behavior.cpp)
target_link_libraries(colmodel_behavior PRIVATE SaGameCore)
add_test(NAME colmodel_behavior COMMAND colmodel_behavior)
add_executable(cullzones_behavior tests/cullzones_behavior.cpp)
target_link_libraries(cullzones_behavior PRIVATE SaGameCore)
add_test(NAME cullzones_behavior COMMAND cullzones_behavior)
add_executable(waterlevel_behavior tests/waterlevel_behavior.cpp)
target_link_libraries(waterlevel_behavior PRIVATE SaGameCore)
add_test(NAME waterlevel_behavior COMMAND waterlevel_behavior)
add_executable(water_render_behavior tests/water_render_behavior.cpp)
target_link_libraries(water_render_behavior PRIVATE SaGameCore)
add_test(NAME water_render_behavior COMMAND water_render_behavior)
add_executable(pathfind_behavior tests/pathfind_behavior.cpp)
target_link_libraries(pathfind_behavior PRIVATE SaGameCore)
add_test(NAME pathfind_behavior COMMAND pathfind_behavior)

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME probe_manifest_behavior COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/probe_manifest_behavior.py")
    add_test(NAME world_pipeline_behavior COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/world_pipeline_behavior.py")
    add_test(NAME backlog_sync_behavior COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/backlog_sync_behavior.py")
    add_test(NAME select_scenarios_behavior COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/select_scenarios_behavior.py")
    add_test(NAME content_diff_behavior COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/content_diff_behavior.py")
    add_test(NAME story_run_report_behavior COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/story_run_report_behavior.py")
    add_test(NAME wire_aa_behavior COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/wire_aa_behavior.py")
endif()

include(cmake/Oracles.cmake)
include(cmake/IkLookAt.cmake)
include(cmake/TimerControl.cmake)

# The CClock comparison's fixture (clock_exe_comparison is declared with clock_behavior).
set(SA_CLOCK_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the clock comparison")
if(SA_CLOCK_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(clock_exe_fixture "${CMAKE_CURRENT_BINARY_DIR}/clock_exe_oracle/fixture.txt")
    sa_add_oracle(clock_exe SCRIPT tools/prepare_clock_exe_oracle.py OUTPUT "${clock_exe_fixture}"
        ARGS "${SA_CLOCK_EXE}" "${clock_exe_fixture}"
        DEPENDS "${SA_CLOCK_EXE}" FOR clock_exe_comparison)
    add_test(NAME clock_executable_comparison COMMAND clock_exe_comparison "${clock_exe_fixture}")
else()
    add_test(NAME clock_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_CLOCK_EXE is empty")
    set_tests_properties(clock_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
# CAEAudioHardware's channel table and CAEAudioUtility's conversions against the executable
# (tools/prepare_audio_hardware_oracle.py).
add_executable(audio_hardware_comparison tests/audio_hardware_comparison.cpp)
target_link_libraries(audio_hardware_comparison PRIVATE SaGameCore)
set(SA_AUDIO_HARDWARE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the audio hardware comparison")
if(SA_AUDIO_HARDWARE_EXE)
    set(audio_hardware_fixture "${CMAKE_CURRENT_BINARY_DIR}/audio_hardware_oracle/fixture.txt")
    sa_add_oracle(audio_hardware SCRIPT tools/prepare_audio_hardware_oracle.py OUTPUT "${audio_hardware_fixture}"
        ARGS "${SA_AUDIO_HARDWARE_EXE}" "${audio_hardware_fixture}"
        DEPENDS "${SA_AUDIO_HARDWARE_EXE}" FOR audio_hardware_comparison)
    add_test(NAME audio_hardware_executable_comparison COMMAND audio_hardware_comparison "${audio_hardware_fixture}")
else()
    add_test(NAME audio_hardware_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_AUDIO_HARDWARE_EXE is empty")
    set_tests_properties(audio_hardware_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
# CTimeCycle against the executable (tools/prepare_timecycle_exe_oracle.py).
add_executable(timecycle_exe_comparison tests/timecycle_exe_comparison.cpp)
target_link_libraries(timecycle_exe_comparison PRIVATE SaGameCore)
set(SA_TIMECYCLE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the timecycle comparison")
if(SA_TIMECYCLE_EXE)
    set(timecycle_exe_fixture "${CMAKE_CURRENT_BINARY_DIR}/timecycle_exe_oracle/fixture.txt")
    sa_add_oracle(timecycle_exe SCRIPT tools/prepare_timecycle_exe_oracle.py OUTPUT "${timecycle_exe_fixture}"
        ARGS "${SA_TIMECYCLE_EXE}" "${timecycle_exe_fixture}"
        DEPENDS "${SA_TIMECYCLE_EXE}" FOR timecycle_exe_comparison)
    add_test(NAME timecycle_executable_comparison COMMAND timecycle_exe_comparison "${timecycle_exe_fixture}")
else()
    add_test(NAME timecycle_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_TIMECYCLE_EXE is empty")
    set_tests_properties(timecycle_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# CCullZones against the executable (tools/prepare_cullzones_exe_oracle.py).
add_executable(cullzones_exe_comparison tests/cullzones_exe_comparison.cpp)
target_link_libraries(cullzones_exe_comparison PRIVATE SaGameCore)
set(SA_CULLZONES_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the cull zone comparison")
if(SA_CULLZONES_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(cullzones_exe_fixture "${CMAKE_CURRENT_BINARY_DIR}/cullzones_exe_oracle/fixture.txt")
    sa_add_oracle(cullzones_exe SCRIPT tools/prepare_cullzones_exe_oracle.py OUTPUT "${cullzones_exe_fixture}"
        ARGS "${SA_CULLZONES_EXE}" "${cullzones_exe_fixture}"
        DEPENDS "${SA_CULLZONES_EXE}" FOR cullzones_exe_comparison)
    add_test(NAME cullzones_executable_comparison COMMAND cullzones_exe_comparison "${cullzones_exe_fixture}")
else()
    add_test(NAME cullzones_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_CULLZONES_EXE is empty")
    set_tests_properties(cullzones_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# CPed::ShoulderBoneRotation against the executable (tools/prepare_shoulder_bone_oracle.py).
add_executable(shoulder_bone_comparison tests/shoulder_bone_comparison.cpp)
target_link_libraries(shoulder_bone_comparison PRIVATE SaGameCore)
set(SA_SHOULDER_BONE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the shoulder bone comparison")
if(SA_SHOULDER_BONE_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(shoulder_bone_fixture "${CMAKE_CURRENT_BINARY_DIR}/shoulder_bone_oracle/fixture.txt")
    sa_add_oracle(shoulder_bone SCRIPT tools/prepare_shoulder_bone_oracle.py OUTPUT "${shoulder_bone_fixture}"
        ARGS "${SA_SHOULDER_BONE_EXE}" "${shoulder_bone_fixture}"
        DEPENDS "${SA_SHOULDER_BONE_EXE}" FOR shoulder_bone_comparison)
    add_test(NAME shoulder_bone_executable_comparison COMMAND shoulder_bone_comparison "${shoulder_bone_fixture}")
else()
    add_test(NAME shoulder_bone_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_SHOULDER_BONE_EXE is empty")
    set_tests_properties(shoulder_bone_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# CStreaming::DeleteRwObjectsBehindCamera's walk against the executable
# (tools/prepare_behind_camera_oracle.py).
add_executable(behind_camera_comparison tests/behind_camera_comparison.cpp)
target_link_libraries(behind_camera_comparison PRIVATE SaGameCore)
set(SA_BEHIND_CAMERA_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the behind-camera walk comparison")
if(SA_BEHIND_CAMERA_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(behind_camera_fixture "${CMAKE_CURRENT_BINARY_DIR}/behind_camera_oracle/fixture.txt")
    sa_add_oracle(behind_camera SCRIPT tools/prepare_behind_camera_oracle.py OUTPUT "${behind_camera_fixture}"
        ARGS "${SA_BEHIND_CAMERA_EXE}" "${behind_camera_fixture}"
        DEPENDS "${SA_BEHIND_CAMERA_EXE}" FOR behind_camera_comparison)
    add_test(NAME behind_camera_executable_comparison COMMAND behind_camera_comparison "${behind_camera_fixture}")
else()
    add_test(NAME behind_camera_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_BEHIND_CAMERA_EXE is empty")
    set_tests_properties(behind_camera_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# CTaskSimpleSwim::ProcessControlInput against the executable (tools/prepare_swim_control_oracle.py).
add_executable(swim_control_comparison tests/swim_control_comparison.cpp)
target_link_libraries(swim_control_comparison PRIVATE SaGameCore)
set(SA_SWIM_CONTROL_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the swim control comparison")
if(SA_SWIM_CONTROL_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(swim_control_fixture "${CMAKE_CURRENT_BINARY_DIR}/swim_control_oracle/fixture.txt")
    sa_add_oracle(swim_control SCRIPT tools/prepare_swim_control_oracle.py OUTPUT "${swim_control_fixture}"
        ARGS "${SA_SWIM_CONTROL_EXE}" "${swim_control_fixture}"
        DEPENDS "${SA_SWIM_CONTROL_EXE}" FOR swim_control_comparison)
    add_test(NAME swim_control_executable_comparison COMMAND swim_control_comparison "${swim_control_fixture}")
else()
    add_test(NAME swim_control_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_SWIM_CONTROL_EXE is empty")
    set_tests_properties(swim_control_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# CMenuManager::DisplayHelperText against the executable (tools/prepare_menu_helper_oracle.py).
add_executable(menu_helper_comparison tests/menu_helper_comparison.cpp)
target_link_libraries(menu_helper_comparison PRIVATE SaGameCore)
set(SA_MENU_HELPER_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the menu helper text comparison")
if(SA_MENU_HELPER_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(menu_helper_fixture "${CMAKE_CURRENT_BINARY_DIR}/menu_helper_oracle/fixture.txt")
    sa_add_oracle(menu_helper SCRIPT tools/prepare_menu_helper_oracle.py OUTPUT "${menu_helper_fixture}"
        ARGS "${SA_MENU_HELPER_EXE}" "${menu_helper_fixture}"
        DEPENDS "${SA_MENU_HELPER_EXE}" FOR menu_helper_comparison)
    add_test(NAME menu_helper_executable_comparison COMMAND menu_helper_comparison "${menu_helper_fixture}")
else()
    add_test(NAME menu_helper_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_MENU_HELPER_EXE is empty")
    set_tests_properties(menu_helper_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

set(SA_GTA_REVERSED_ROOT "" CACHE PATH "Local gta-reversed checkout for differential tests")
if(SA_GTA_REVERSED_ROOT)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    # The upstream sources adapted at build time; each script checks the pinned revision.
    foreach(upstream_oracle IN ITEMS
            "weather|Weather.cpp")
        string(REPLACE "|" ";" upstream_parts "${upstream_oracle}")
        list(POP_FRONT upstream_parts upstream_name)
        set(upstream_directory "${CMAKE_CURRENT_BINARY_DIR}/${upstream_name}_oracle")
        list(TRANSFORM upstream_parts PREPEND "${upstream_directory}/" OUTPUT_VARIABLE upstream_sources)
        add_custom_command(OUTPUT ${upstream_sources}
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/prepare_${upstream_name}_oracle.py"
                "${SA_GTA_REVERSED_ROOT}" "${upstream_directory}"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/prepare_${upstream_name}_oracle.py"
            VERBATIM)
        add_executable(${upstream_name}_upstream_comparison tests/${upstream_name}_upstream_comparison.cpp
            ${upstream_sources})
        target_include_directories(${upstream_name}_upstream_comparison PRIVATE "${upstream_directory}")
        target_link_libraries(${upstream_name}_upstream_comparison PRIVATE SaGameCore)
        add_test(NAME ${upstream_name}_upstream_comparison COMMAND ${upstream_name}_upstream_comparison)
    endforeach()
endif()


set(SA_WATER_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for water executable comparisons")
set(SA_WATER_DATA "" CACHE PATH "Local water.dat/water1.dat directory for water comparisons")
if(SA_WATER_EXE AND SA_WATER_DATA)
    set(WATERLEVEL_ORACLE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/waterlevel_oracle")
    foreach(waterlevel_name water water1)
        sa_add_oracle(waterlevel_${waterlevel_name} SCRIPT tools/prepare_waterlevel_oracle.py
            OUTPUT "${WATERLEVEL_ORACLE_DIRECTORY}/${waterlevel_name}.txt"
            ARGS "${SA_WATER_EXE}" "${SA_WATER_DATA}/${waterlevel_name}.dat"
                "${WATERLEVEL_ORACLE_DIRECTORY}/${waterlevel_name}.txt"
            DEPENDS "${SA_WATER_EXE}" "${SA_WATER_DATA}/${waterlevel_name}.dat" UPSTREAM FOR waterlevel_behavior)
        add_test(NAME waterlevel_executable_${waterlevel_name} COMMAND waterlevel_behavior
            "${WATERLEVEL_ORACLE_DIRECTORY}/${waterlevel_name}.txt" "${SA_WATER_DATA}/${waterlevel_name}.dat")
    endforeach()
    # CWaterLevel's drawing and CWorldScan::ScanWorld (docs/notes/water.ru.md).
    add_executable(water_render_comparison tests/water_render_comparison.cpp)
    target_link_libraries(water_render_comparison PRIVATE SaGameCore)
    sa_add_oracle(water_render SCRIPT tools/prepare_water_render_oracle.py
        OUTPUT "${WATERLEVEL_ORACLE_DIRECTORY}/render.txt"
        ARGS "${SA_WATER_EXE}" "${SA_WATER_DATA}/water.dat" "${WATERLEVEL_ORACLE_DIRECTORY}/render.txt"
        DEPENDS "${SA_WATER_EXE}" "${SA_WATER_DATA}/water.dat" FOR water_render_comparison)
    add_test(NAME water_render_comparison COMMAND water_render_comparison
        "${WATERLEVEL_ORACLE_DIRECTORY}/render.txt" "${SA_WATER_DATA}/water.dat")
    # The same drawing over a generated water.dat with varied heights, waves and triangles.
    sa_add_oracle(water_render_synthetic SCRIPT tools/prepare_water_render_oracle.py
        OUTPUT "${WATERLEVEL_ORACLE_DIRECTORY}/render_synthetic.txt" "${WATERLEVEL_ORACLE_DIRECTORY}/synthetic.dat"
        ARGS "${SA_WATER_EXE}" "${WATERLEVEL_ORACLE_DIRECTORY}/synthetic.dat"
            "${WATERLEVEL_ORACLE_DIRECTORY}/render_synthetic.txt" --synthetic
        DEPENDS "${SA_WATER_EXE}" FOR water_render_comparison)
    add_test(NAME water_render_comparison_synthetic COMMAND water_render_comparison
        "${WATERLEVEL_ORACLE_DIRECTORY}/render_synthetic.txt" "${WATERLEVEL_ORACLE_DIRECTORY}/synthetic.dat")
elseif(SA_WATER_EXE OR SA_WATER_DATA)
    message(FATAL_ERROR "Water executable comparisons require both SA_WATER_EXE and SA_WATER_DATA")
endif()

set(SA_COLLISION_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for collision executable comparisons")
set(SA_COLLISION_DIR "" CACHE PATH "Local converted content/collision directory for collision comparisons")
if(SA_COLLISION_EXE AND SA_COLLISION_DIR)
    set(COLLISION_ORACLE "${CMAKE_CURRENT_BINARY_DIR}/collision_oracle/lines.txt")
    add_executable(collision_upstream_comparison tests/collision_upstream_comparison.cpp)
    target_link_libraries(collision_upstream_comparison PRIVATE SaGameCore)
    add_test(NAME collision_executable_lines COMMAND collision_upstream_comparison
        "${COLLISION_ORACLE}" "${SA_COLLISION_DIR}")
    add_executable(collision_primitives_comparison tests/collision_primitives_comparison.cpp)
    target_link_libraries(collision_primitives_comparison PRIVATE SaGameCore)
    sa_add_oracle(collision SCRIPT tools/prepare_collision_oracle.py OUTPUT "${COLLISION_ORACLE}"
        ARGS "${SA_COLLISION_EXE}" "${SA_COLLISION_DIR}" "${COLLISION_ORACLE}"
        DEPENDS "${SA_COLLISION_EXE}" FOR collision_upstream_comparison collision_primitives_comparison)
    add_test(NAME collision_executable_primitives COMMAND collision_primitives_comparison "${COLLISION_ORACLE}"
        "${SA_COLLISION_DIR}")
    add_test(NAME colmodel_content COMMAND colmodel_behavior)
    set_tests_properties(colmodel_content PROPERTIES ENVIRONMENT "SA_COLLISION_DIR=${SA_COLLISION_DIR}")
elseif(SA_COLLISION_EXE OR SA_COLLISION_DIR)
    message(FATAL_ERROR "Collision executable comparisons require both SA_COLLISION_EXE and SA_COLLISION_DIR")
endif()

set(SA_PATHFIND_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for path comparisons")
set(SA_PATHFIND_DATA "" CACHE PATH "Local nodes0..63.dat directory for path comparisons")
if(SA_PATHFIND_EXE AND SA_PATHFIND_DATA)
    set(pathfind_nodes)
    foreach(pathfind_area RANGE 0 63)
        list(APPEND pathfind_nodes "${SA_PATHFIND_DATA}/nodes${pathfind_area}.dat")
    endforeach()
    set(PATHFIND_ORACLE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/pathfind_oracle")
    sa_add_oracle(pathfind SCRIPT tools/prepare_pathfind_oracle.py OUTPUT "${PATHFIND_ORACLE_DIRECTORY}/paths.txt"
        ARGS "${SA_PATHFIND_EXE}" "${SA_PATHFIND_DATA}" "${PATHFIND_ORACLE_DIRECTORY}/paths.txt"
        DEPENDS "${SA_PATHFIND_EXE}" ${pathfind_nodes} UPSTREAM FOR pathfind_behavior)
    add_test(NAME pathfind_executable_comparison COMMAND pathfind_behavior
        "${PATHFIND_ORACLE_DIRECTORY}/paths.txt" "${SA_PATHFIND_DATA}")
elseif(SA_PATHFIND_EXE OR SA_PATHFIND_DATA)
    message(FATAL_ERROR "Path executable comparisons require both SA_PATHFIND_EXE and SA_PATHFIND_DATA")
endif()

target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/SurfaceHandlingText.cpp
    Source/SaGameCore/Private/SurfaceInfos.cpp
    Source/SaGameCore/Private/SurfaceInfosQueries.cpp
    Source/SaGameCore/Private/HandlingData.cpp
    Source/SaGameCore/Private/HandlingNames.cpp
    Source/SaGameCore/Private/HandlingConversions.cpp)
add_executable(surfaces_behavior tests/surfaces_behavior.cpp)
target_link_libraries(surfaces_behavior PRIVATE SaGameCore)
add_test(NAME surfaces_behavior COMMAND surfaces_behavior)
add_executable(handling_behavior tests/handling_behavior.cpp)
target_link_libraries(handling_behavior PRIVATE SaGameCore)
add_test(NAME handling_behavior COMMAND handling_behavior)

foreach(subject SURFACES HANDLING)
    string(TOLOWER "${subject}" subject_lower)
    set(SA_${subject}_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for ${subject_lower} comparisons")
    set(SA_${subject}_DATA "" CACHE PATH "Local data directory for ${subject_lower} comparisons")
    if(SA_${subject}_EXE AND SA_${subject}_DATA)
        if(subject STREQUAL "SURFACES")
            set(subject_inputs surface.dat surfinfo.dat surfaud.dat)
        else()
            set(subject_inputs handling.cfg)
        endif()
        list(TRANSFORM subject_inputs PREPEND "${SA_${subject}_DATA}/")
        set(subject_fixture "${CMAKE_CURRENT_BINARY_DIR}/${subject_lower}_oracle/fixture.txt")
        sa_add_oracle(${subject_lower} SCRIPT tools/prepare_${subject_lower}_oracle.py OUTPUT "${subject_fixture}"
            ARGS "${SA_${subject}_EXE}" "${SA_${subject}_DATA}" "${subject_fixture}"
            DEPENDS "${SA_${subject}_EXE}" ${subject_inputs} UPSTREAM FOR ${subject_lower}_behavior)
        add_test(NAME ${subject_lower}_executable_comparison COMMAND ${subject_lower}_behavior
            "${subject_fixture}" "${SA_${subject}_DATA}")
    elseif(SA_${subject}_EXE OR SA_${subject}_DATA)
        message(FATAL_ERROR "${subject} comparisons require both executable and data inputs")
    endif()
endforeach()

target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/TheZones.cpp
    Source/SaGameCore/Private/TheZonesQueries.cpp
    Source/SaGameCore/Private/TheZonesState.cpp
    Source/SaGameCore/Private/PedStats.cpp
    Source/SaGameCore/Private/PedStatsTypes.cpp)
add_executable(zones_behavior tests/zones_behavior.cpp)
target_link_libraries(zones_behavior PRIVATE SaGameCore)
add_test(NAME zones_behavior COMMAND zones_behavior)
add_executable(pedstats_behavior tests/pedstats_behavior.cpp)
target_link_libraries(pedstats_behavior PRIVATE SaGameCore)
add_test(NAME pedstats_behavior COMMAND pedstats_behavior)
include(cmake/PedTypes.cmake)

foreach(zone_ped_subject ZONES PEDSTATS)
    string(TOLOWER "${zone_ped_subject}" zone_ped_lower)
    set(SA_${zone_ped_subject}_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for ${zone_ped_lower} comparisons")
    set(SA_${zone_ped_subject}_DATA "" CACHE PATH "Local data directory for ${zone_ped_lower} comparisons")
    if(SA_${zone_ped_subject}_EXE AND SA_${zone_ped_subject}_DATA)
        if(zone_ped_subject STREQUAL "ZONES")
            set(zone_ped_inputs map.zon info.zon)
        else()
            set(zone_ped_inputs pedstats.dat ped.dat)
        endif()
        list(TRANSFORM zone_ped_inputs PREPEND "${SA_${zone_ped_subject}_DATA}/")
        set(zone_ped_fixture "${CMAKE_CURRENT_BINARY_DIR}/${zone_ped_lower}_oracle/fixture.txt")
        sa_add_oracle(${zone_ped_lower} SCRIPT tools/prepare_${zone_ped_lower}_oracle.py OUTPUT "${zone_ped_fixture}"
            ARGS "${SA_${zone_ped_subject}_EXE}" "${SA_${zone_ped_subject}_DATA}" "${zone_ped_fixture}"
            DEPENDS "${SA_${zone_ped_subject}_EXE}" ${zone_ped_inputs} UPSTREAM FOR ${zone_ped_lower}_behavior)
        add_test(NAME ${zone_ped_lower}_executable_comparison COMMAND ${zone_ped_lower}_behavior
            "${zone_ped_fixture}" "${SA_${zone_ped_subject}_DATA}")
    elseif(SA_${zone_ped_subject}_EXE OR SA_${zone_ped_subject}_DATA)
        message(FATAL_ERROR "${zone_ped_subject} comparisons require both executable and data inputs")
    endif()
endforeach()

# CGangWars: territories, offensive wars and attacks on Grove zones (docs/notes/gang-wars.ru.md).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/GangWars.cpp)
add_executable(gang_wars_behavior tests/gang_wars_behavior.cpp)
target_link_libraries(gang_wars_behavior PRIVATE SaGameCore)
add_test(NAME gang_wars_behavior COMMAND gang_wars_behavior)
set(SA_GANG_WARS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for CGangWars comparisons")
set(SA_GANG_WARS_DATA "" CACHE PATH "Local data directory with map.zon and info.zon for CGangWars comparisons")
if(SA_GANG_WARS_EXE AND SA_GANG_WARS_DATA)
    set(gang_wars_fixture "${CMAKE_CURRENT_BINARY_DIR}/gang_wars_oracle/fixture.txt")
    sa_add_oracle(gang_wars SCRIPT tools/prepare_gang_wars_oracle.py OUTPUT "${gang_wars_fixture}"
        ARGS "${SA_GANG_WARS_EXE}" "${SA_GANG_WARS_DATA}" "${gang_wars_fixture}"
        DEPENDS "${SA_GANG_WARS_EXE}" "${SA_GANG_WARS_DATA}/map.zon" "${SA_GANG_WARS_DATA}/info.zon"
        FOR gang_wars_behavior)
    add_test(NAME gang_wars_executable_comparison COMMAND gang_wars_behavior "${gang_wars_fixture}" "${SA_GANG_WARS_DATA}")
elseif(SA_GANG_WARS_EXE OR SA_GANG_WARS_DATA)
    message(FATAL_ERROR "CGangWars comparisons require both executable and data inputs")
endif()


target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/PopulationGroups.cpp
    Source/SaGameCore/Private/PopulationGroupsPeds.cpp
    Source/SaGameCore/Private/PopulationGroupsCars.cpp
    Source/SaGameCore/Private/PopCycle.cpp
    Source/SaGameCore/Private/PopCycleSelection.cpp
    Source/SaGameCore/Private/PopCycleCars.cpp)
add_executable(popcycle_behavior tests/popcycle_behavior.cpp tests/popcycle_comparison.cpp)
target_link_libraries(popcycle_behavior PRIVATE SaGameCore)
add_test(NAME popcycle_behavior COMMAND popcycle_behavior)
add_executable(population_groups_behavior tests/population_groups_behavior.cpp tests/population_comparison.cpp)
target_link_libraries(population_groups_behavior PRIVATE SaGameCore)
add_test(NAME population_groups_behavior COMMAND population_groups_behavior)


foreach(population_subject POPCYCLE POPULATION)
    string(TOLOWER "${population_subject}" population_lower)
    set(SA_${population_subject}_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for ${population_lower} comparisons")
    set(SA_${population_subject}_DATA "" CACHE PATH "Local data directory for ${population_lower} comparisons")
    if(SA_${population_subject}_EXE AND SA_${population_subject}_DATA)
        set(population_inputs pedgrp.dat cargrp.dat)
        if(population_subject STREQUAL "POPCYCLE")
            list(APPEND population_inputs popcycle.dat)
        endif()
        list(TRANSFORM population_inputs PREPEND "${SA_${population_subject}_DATA}/")
        set(population_fixture "${CMAKE_CURRENT_BINARY_DIR}/${population_lower}_oracle/fixture.txt")
        if(population_subject STREQUAL "POPCYCLE")
            set(population_test_target popcycle_behavior)
        else()
            set(population_test_target population_groups_behavior)
        endif()
        sa_add_oracle(${population_lower} SCRIPT tools/prepare_${population_lower}_oracle.py
            OUTPUT "${population_fixture}"
            ARGS "${SA_${population_subject}_EXE}" "${SA_${population_subject}_DATA}" "${population_fixture}"
            DEPENDS "${SA_${population_subject}_EXE}" ${population_inputs} UPSTREAM FOR ${population_test_target})
        add_test(NAME ${population_lower}_executable_comparison COMMAND ${population_test_target}
            "${population_fixture}" "${SA_${population_subject}_DATA}")
    elseif(SA_${population_subject}_EXE OR SA_${population_subject}_DATA)
        message(FATAL_ERROR "${population_subject} comparisons require both executable and data inputs")
    endif()
endforeach()

target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/PlayerControl.cpp
    Source/SaGameCore/Private/PlayerControlMoveAnim.cpp
    Source/SaGameCore/Private/PlayerGoToPoint.cpp)
add_executable(player_control_behavior tests/player_control_behavior.cpp)
target_link_libraries(player_control_behavior PRIVATE SaGameCore)
add_test(NAME player_control_behavior COMMAND player_control_behavior)

# Player control runs no game data, so only the reviewed executable is needed.
set(SA_PLAYER_CONTROL_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for player control comparisons")
if(SA_PLAYER_CONTROL_EXE)
    set(player_control_fixture "${CMAKE_CURRENT_BINARY_DIR}/player_control_oracle/fixture.txt")
    sa_add_oracle(player_control SCRIPT tools/prepare_player_control_oracle.py OUTPUT "${player_control_fixture}"
        ARGS "${SA_PLAYER_CONTROL_EXE}" "${player_control_fixture}"
        DEPENDS "${SA_PLAYER_CONTROL_EXE}" FOR player_control_behavior)
    add_test(NAME player_control_executable_comparison COMMAND player_control_behavior "${player_control_fixture}")
endif()

target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/AnimBlendHierarchy.cpp
    Source/SaGameCore/Private/AnimBlendNode.cpp
    Source/SaGameCore/Private/AnimBlendAssociation.cpp
    Source/SaGameCore/Private/AnimBlendClump.cpp)
add_executable(anim_blend_behavior tests/anim_blend_behavior.cpp tests/anim_blend_comparison.cpp)
target_link_libraries(anim_blend_behavior PRIVATE SaGameCore)
add_test(NAME anim_blend_behavior COMMAND anim_blend_behavior)

set(SA_ANIM_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for ped animation comparisons")
set(SA_ANIM_DATA "" CACHE PATH "Local content directory (anims/ped.glb, peds/fam1.glb) for ped animation comparisons")
if(SA_ANIM_EXE AND SA_ANIM_DATA)
    set(anim_fixture "${CMAKE_CURRENT_BINARY_DIR}/anim_oracle/fixture.txt")
    sa_add_oracle(anim SCRIPT tools/prepare_anim_oracle.py OUTPUT "${anim_fixture}"
        ARGS "${SA_ANIM_EXE}" "${SA_ANIM_DATA}" "${anim_fixture}"
        DEPENDS "${SA_ANIM_EXE}" "${SA_ANIM_DATA}/anims/ped.glb" "${SA_ANIM_DATA}/peds/fam1.glb"
        UPSTREAM FOR anim_blend_behavior)
    add_test(NAME anim_blend_executable_comparison COMMAND anim_blend_behavior "${anim_fixture}")
elseif(SA_ANIM_EXE OR SA_ANIM_DATA)
    message(FATAL_ERROR "Ped animation comparisons require both executable and content inputs")
endif()

# CWorld line, vertical-line and sphere queries (CollisionTests, CollisionWorldQueries).
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/CollisionTests.cpp
    Source/SaGameCore/Private/CollisionWorldQueries.cpp)
add_executable(collision_world_behavior tests/collision_world_behavior.cpp)
target_link_libraries(collision_world_behavior PRIVATE SaGameCore)
add_test(NAME collision_world_behavior COMMAND collision_world_behavior)

set(SA_LINES_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for CWorld line query comparisons")
set(SA_LINES_CONTENT "" CACHE PATH "Local converted content directory (collision, maps, data) for line queries")
if(SA_LINES_EXE AND SA_LINES_CONTENT)
    set(lines_fixture "${CMAKE_CURRENT_BINARY_DIR}/lines_oracle/world-lines.txt")
    add_executable(collision_world_comparison tests/collision_world_comparison.cpp)
    target_link_libraries(collision_world_comparison PRIVATE SaGameCore)
    sa_add_oracle(lines SCRIPT tools/prepare_world_lines_oracle.py OUTPUT "${lines_fixture}"
        ARGS "${SA_LINES_EXE}" "${SA_LINES_CONTENT}" "${lines_fixture}"
        DEPENDS "${SA_LINES_EXE}" FOR collision_world_comparison)
    add_test(NAME collision_world_executable_comparison COMMAND collision_world_comparison
        "${lines_fixture}" "${SA_LINES_CONTENT}")
elseif(SA_LINES_EXE OR SA_LINES_CONTENT)
    message(FATAL_ERROR "Line query comparisons require both SA_LINES_EXE and SA_LINES_CONTENT")
endif()

target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/FollowCamera.cpp
    Source/SaGameCore/Private/FollowCameraFollowPed.cpp
    Source/SaGameCore/Private/FollowCameraAimWeapon.cpp)
add_executable(follow_camera_behavior tests/follow_camera_behavior.cpp)
target_link_libraries(follow_camera_behavior PRIVATE SaGameCore)
add_test(NAME follow_camera_behavior COMMAND follow_camera_behavior)
# A tool, not a test: the follow camera of a step trace replayed through the core.
add_executable(follow_car_frame_rate tests/follow_car_frame_rate.cpp)
target_link_libraries(follow_car_frame_rate PRIVATE SaGameCore)
add_test(NAME follow_car_frame_rate COMMAND follow_car_frame_rate --quiet)

add_executable(trace_follow_camera tests/trace_follow_camera.cpp)
target_link_libraries(trace_follow_camera PRIVATE SaGameCore)
# A tool, not a test: what the camera collision sees around a train (bug 12).
add_executable(train_tunnel_probe tests/train_tunnel_probe.cpp)
target_link_libraries(train_tunnel_probe PRIVATE SaGameCore)

# A tool: the world streamer and renderer while the camera turns or the player drives (bugs 83, 91).
add_executable(streaming_turn_probe tests/streaming_turn_probe.cpp)
target_link_libraries(streaming_turn_probe PRIVATE SaGameCore)

# The follow camera runs no game data, so only the reviewed executable is needed.
set(SA_FOLLOW_CAMERA_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for follow camera comparisons")
if(SA_FOLLOW_CAMERA_EXE)
    set(follow_camera_fixture "${CMAKE_CURRENT_BINARY_DIR}/follow_camera_oracle/fixture.txt")
    sa_add_oracle(follow_camera SCRIPT tools/prepare_follow_camera_oracle.py OUTPUT "${follow_camera_fixture}"
        ARGS "${SA_FOLLOW_CAMERA_EXE}" "${follow_camera_fixture}"
        DEPENDS "${SA_FOLLOW_CAMERA_EXE}" FOR follow_camera_behavior)
    add_test(NAME follow_camera_executable_comparison COMMAND follow_camera_behavior "${follow_camera_fixture}")
endif()

target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/PedPhysicsControl.cpp
    Source/SaGameCore/Private/PedPhysicsCollision.cpp
    Source/SaGameCore/Private/PedPhysicsWorld.cpp)
add_executable(ped_physics_behavior tests/ped_physics_behavior.cpp)
target_link_libraries(ped_physics_behavior PRIVATE SaGameCore)
add_test(NAME ped_physics_behavior COMMAND ped_physics_behavior)

set(SA_PED_PHYSICS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for ped physics comparisons")
set(SA_PED_PHYSICS_CONTENT "" CACHE PATH "Local converted content directory (collision, data) for ped physics comparisons")
if(SA_PED_PHYSICS_EXE AND SA_PED_PHYSICS_CONTENT)
    set(PED_PHYSICS_ORACLE "${CMAKE_CURRENT_BINARY_DIR}/ped_physics_oracle/steps.txt")
    sa_add_oracle(ped_physics SCRIPT tools/prepare_ped_physics_oracle.py OUTPUT "${PED_PHYSICS_ORACLE}"
        ARGS "${SA_PED_PHYSICS_EXE}" "${SA_PED_PHYSICS_CONTENT}" "${PED_PHYSICS_ORACLE}"
        DEPENDS "${SA_PED_PHYSICS_EXE}" FOR ped_physics_behavior)
    add_test(NAME ped_physics_executable_comparison COMMAND ped_physics_behavior
        "${PED_PHYSICS_ORACLE}" "${SA_PED_PHYSICS_CONTENT}")
elseif(SA_PED_PHYSICS_EXE OR SA_PED_PHYSICS_CONTENT)
    message(FATAL_ERROR "Ped physics comparisons require both SA_PED_PHYSICS_EXE and SA_PED_PHYSICS_CONTENT")
endif()

target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/AnimManager.cpp
    Source/SaGameCore/Private/AnimManagerClump.cpp
    Source/SaGameCore/Private/AnimManagerMoveAnims.cpp
    Source/SaGameCore/Private/AnimManagerTables.cpp)
add_executable(anim_manager_behavior tests/anim_manager_behavior.cpp tests/anim_manager_comparison.cpp)
target_link_libraries(anim_manager_behavior PRIVATE SaGameCore)
add_test(NAME anim_manager_behavior COMMAND anim_manager_behavior)

set(SA_ANIM_MANAGER_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for animation manager comparisons")
set(SA_ANIM_MANAGER_DATA "" CACHE PATH "Local content directory (data/animgrp.dat, anims/*.glb) for animation manager comparisons")
if(SA_ANIM_MANAGER_EXE AND SA_ANIM_MANAGER_DATA)
    set(anim_manager_fixture "${CMAKE_CURRENT_BINARY_DIR}/anim_manager_oracle/fixture.txt")
    sa_add_oracle(anim_manager SCRIPT tools/prepare_anim_manager_oracle.py OUTPUT "${anim_manager_fixture}"
        ARGS "${SA_ANIM_MANAGER_EXE}" "${SA_ANIM_MANAGER_DATA}" "${anim_manager_fixture}"
        DEPENDS "${SA_ANIM_MANAGER_EXE}" "${SA_ANIM_MANAGER_DATA}/data/animgrp.dat"
            "${SA_ANIM_MANAGER_DATA}/anims/ped.glb" "${SA_ANIM_MANAGER_DATA}/peds/fam1.glb"
        UPSTREAM FOR anim_manager_behavior)
    add_test(NAME anim_manager_executable_comparison COMMAND anim_manager_behavior "${anim_manager_fixture}")
elseif(SA_ANIM_MANAGER_EXE OR SA_ANIM_MANAGER_DATA)
    message(FATAL_ERROR "Animation manager comparisons require both executable and content inputs")
endif()

# The camera cone cast over the collision world (CameraCollision).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CameraCollision.cpp)
# CCamera::ImproveNearClip and CalculateGroundHeight (CameraNearClip.h).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CameraNearClip.cpp)
add_executable(camera_near_clip_behavior tests/camera_near_clip_behavior.cpp)
target_link_libraries(camera_near_clip_behavior PRIVATE SaGameCore)
add_test(NAME camera_near_clip_behavior COMMAND camera_near_clip_behavior)
set(SA_CAMERA_NEAR_CLIP_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the camera near clip comparison")
if(SA_CAMERA_NEAR_CLIP_EXE)
    set(camera_near_clip_fixture "${CMAKE_CURRENT_BINARY_DIR}/camera_near_clip_oracle/fixture.txt")
    add_executable(camera_near_clip_comparison tests/camera_near_clip_comparison.cpp)
    target_link_libraries(camera_near_clip_comparison PRIVATE SaGameCore)
    sa_add_oracle(camera_near_clip SCRIPT tools/prepare_camera_near_clip_oracle.py OUTPUT "${camera_near_clip_fixture}"
        ARGS "${SA_CAMERA_NEAR_CLIP_EXE}" "${camera_near_clip_fixture}"
        DEPENDS "${SA_CAMERA_NEAR_CLIP_EXE}" FOR camera_near_clip_comparison)
    add_test(NAME camera_near_clip_executable_comparison COMMAND camera_near_clip_comparison "${camera_near_clip_fixture}")
endif()
add_executable(camera_collision_behavior tests/camera_collision_behavior.cpp)
target_link_libraries(camera_collision_behavior PRIVATE SaGameCore)
add_test(NAME camera_collision_behavior COMMAND camera_collision_behavior)

set(SA_CAMERA_COLLISION_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for camera cone cast comparisons")
set(SA_CAMERA_COLLISION_CONTENT "" CACHE PATH "Local converted content directory (collision, maps, data) for the camera cone cast")
if(SA_CAMERA_COLLISION_EXE AND SA_CAMERA_COLLISION_CONTENT)
    set(camera_collision_fixture "${CMAKE_CURRENT_BINARY_DIR}/camera_collision_oracle/fixture.txt")
    add_executable(camera_collision_comparison tests/camera_collision_comparison.cpp)
    target_link_libraries(camera_collision_comparison PRIVATE SaGameCore)
    sa_add_oracle(camera_collision SCRIPT tools/prepare_camera_collision_oracle.py OUTPUT "${camera_collision_fixture}"
        ARGS "${SA_CAMERA_COLLISION_EXE}" "${SA_CAMERA_COLLISION_CONTENT}" "${camera_collision_fixture}"
        DEPENDS "${SA_CAMERA_COLLISION_EXE}" FOR camera_collision_comparison)
    add_test(NAME camera_collision_executable_comparison COMMAND camera_collision_comparison
        "${camera_collision_fixture}" "${SA_CAMERA_COLLISION_CONTENT}")
elseif(SA_CAMERA_COLLISION_EXE OR SA_CAMERA_COLLISION_CONTENT)
    message(FATAL_ERROR "Camera cone cast comparisons require both SA_CAMERA_COLLISION_EXE and SA_CAMERA_COLLISION_CONTENT")
endif()

# The on-foot jump: CTaskComplexJump and its subtasks (PedJump).
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/PedJumpSimple.cpp
    Source/SaGameCore/Private/PedJumpTasks.cpp)
add_executable(ped_jump_behavior tests/ped_jump_behavior.cpp tests/ped_jump_comparison.cpp)
target_link_libraries(ped_jump_behavior PRIVATE SaGameCore)
add_test(NAME ped_jump_behavior COMMAND ped_jump_behavior)

set(SA_JUMP_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for jump comparisons")
set(SA_JUMP_DATA "" CACHE PATH "Local converted content directory (data, anims, peds, collision) for jump comparisons")
if(SA_JUMP_EXE AND SA_JUMP_DATA)
    set(ped_jump_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_jump_oracle/fixture.txt")
    sa_add_oracle(ped_jump SCRIPT tools/prepare_ped_jump_oracle.py OUTPUT "${ped_jump_fixture}"
        ARGS "${SA_JUMP_EXE}" "${SA_JUMP_DATA}" "${ped_jump_fixture}"
        DEPENDS "${SA_JUMP_EXE}" UPSTREAM FOR ped_jump_behavior)
    add_test(NAME ped_jump_executable_comparison COMMAND ped_jump_behavior "${ped_jump_fixture}" "${SA_JUMP_DATA}")
elseif(SA_JUMP_EXE OR SA_JUMP_DATA)
    message(FATAL_ERROR "Jump comparisons require both SA_JUMP_EXE and SA_JUMP_DATA")
endif()

# CJ's body from clothing items (Clothes, ClothesBuilder, ClothesTextures).
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/Clothes.cpp
    Source/SaGameCore/Private/ClothesBuilder.cpp
    Source/SaGameCore/Private/ClothesTextures.cpp)
add_executable(clothes_behavior tests/clothes_behavior.cpp)
target_link_libraries(clothes_behavior PRIVATE SaGameCore)
add_test(NAME clothes_behavior COMMAND clothes_behavior)

set(SA_CLOTHES_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for clothes builder comparisons")
set(SA_CLOTHES_CONTENT "" CACHE PATH "Local converted content directory (clothes, data/clothes.dat) for clothes builder comparisons")
if(SA_CLOTHES_EXE AND SA_CLOTHES_CONTENT)
    set(clothes_fixture "${CMAKE_CURRENT_BINARY_DIR}/clothes_oracle/fixture.txt")
    add_executable(clothes_comparison tests/clothes_comparison.cpp)
    target_link_libraries(clothes_comparison PRIVATE SaGameCore)
    sa_add_oracle(clothes SCRIPT tools/prepare_clothes_oracle.py OUTPUT "${clothes_fixture}"
        ARGS "${SA_CLOTHES_EXE}" "${SA_CLOTHES_CONTENT}" "${clothes_fixture}"
        DEPENDS "${SA_CLOTHES_EXE}" "${SA_CLOTHES_CONTENT}/data/clothes.dat" FOR clothes_comparison)
    add_test(NAME clothes_executable_comparison COMMAND clothes_comparison "${clothes_fixture}")
elseif(SA_CLOTHES_EXE OR SA_CLOTHES_CONTENT)
    message(FATAL_ERROR "Clothes builder comparisons require both SA_CLOTHES_EXE and SA_CLOTHES_CONTENT")
endif()

# The walking ped against CObjects (PedPhysicsObjects) and its executable comparison.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedPhysicsObjects.cpp)
add_executable(ped_objects_behavior tests/ped_objects_behavior.cpp)
target_link_libraries(ped_objects_behavior PRIVATE SaGameCore)
add_test(NAME ped_objects_behavior COMMAND ped_objects_behavior)

set(SA_PED_OBJECTS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the ped against objects comparisons")
set(SA_PED_OBJECTS_CONTENT "" CACHE PATH "Local converted content directory (collision, maps, data) for the ped against objects")
if(SA_PED_OBJECTS_EXE AND SA_PED_OBJECTS_CONTENT)
    set(ped_objects_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_objects_oracle/steps.txt")
    sa_add_oracle(ped_objects SCRIPT tools/prepare_ped_objects_oracle.py OUTPUT "${ped_objects_fixture}"
        ARGS "${SA_PED_OBJECTS_EXE}" "${SA_PED_OBJECTS_CONTENT}" "${ped_objects_fixture}"
        DEPENDS "${SA_PED_OBJECTS_EXE}" FOR ped_objects_behavior)
    add_test(NAME ped_objects_executable_comparison COMMAND ped_objects_behavior
        "${ped_objects_fixture}" "${SA_PED_OBJECTS_CONTENT}")
elseif(SA_PED_OBJECTS_EXE OR SA_PED_OBJECTS_CONTENT)
    message(FATAL_ERROR "Ped against objects comparisons require both SA_PED_OBJECTS_EXE and SA_PED_OBJECTS_CONTENT")
endif()

# The fall and the get-up of a ped, the in-air event and the landing damage events (PedFall).
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/PedFallTasks.cpp
    Source/SaGameCore/Private/PedFallEvents.cpp
    Source/SaGameCore/Private/PedFallDamage.cpp)
add_executable(ped_fall_behavior tests/ped_fall_behavior.cpp tests/ped_fall_comparison.cpp)
target_link_libraries(ped_fall_behavior PRIVATE SaGameCore)
add_test(NAME ped_fall_behavior COMMAND ped_fall_behavior)

set(SA_FALL_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for fall comparisons")
set(SA_FALL_DATA "" CACHE PATH "Local converted content directory (data, anims, peds, collision) for fall comparisons")
if(SA_FALL_EXE AND SA_FALL_DATA)
    set(ped_fall_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_fall_oracle/fixture.txt")
    sa_add_oracle(ped_fall SCRIPT tools/prepare_ped_fall_oracle.py OUTPUT "${ped_fall_fixture}"
        ARGS "${SA_FALL_EXE}" "${SA_FALL_DATA}" "${ped_fall_fixture}"
        DEPENDS "${SA_FALL_EXE}" UPSTREAM FOR ped_fall_behavior)
    add_test(NAME ped_fall_executable_comparison COMMAND ped_fall_behavior "${ped_fall_fixture}" "${SA_FALL_DATA}")
elseif(SA_FALL_EXE OR SA_FALL_DATA)
    message(FATAL_ERROR "Fall comparisons require both SA_FALL_EXE and SA_FALL_DATA")
endif()

# Objects that move: CObject's own physics and the CWorld::Process step over the moving list
# (ObjectPhysics*.cpp, CollisionWorldMoving.cpp) and its executable comparison.
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/CollisionWorldMoving.cpp
    Source/SaGameCore/Private/ObjectPhysicsForces.cpp
    Source/SaGameCore/Private/ObjectPhysicsCollision.cpp
    Source/SaGameCore/Private/ObjectPhysicsWorld.cpp)
add_executable(objects_move_behavior tests/objects_move_behavior.cpp)
target_link_libraries(objects_move_behavior PRIVATE SaGameCore)
add_test(NAME objects_move_behavior COMMAND objects_move_behavior)

set(SA_OBJECTS_MOVE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the moving objects comparisons")
set(SA_OBJECTS_MOVE_CONTENT "" CACHE PATH "Local converted content directory (collision, maps, data) for the moving objects comparisons")
if(SA_OBJECTS_MOVE_EXE AND SA_OBJECTS_MOVE_CONTENT)
    set(objects_move_fixture "${CMAKE_CURRENT_BINARY_DIR}/objects_move_oracle/steps.txt")
    sa_add_oracle(objects_move SCRIPT tools/prepare_objects_move_oracle.py OUTPUT "${objects_move_fixture}"
        ARGS "${SA_OBJECTS_MOVE_EXE}" "${SA_OBJECTS_MOVE_CONTENT}" "${objects_move_fixture}"
        DEPENDS "${SA_OBJECTS_MOVE_EXE}" FOR objects_move_behavior)
    add_test(NAME objects_move_executable_comparison COMMAND objects_move_behavior
        "${objects_move_fixture}" "${SA_OBJECTS_MOVE_CONTENT}")
elseif(SA_OBJECTS_MOVE_EXE OR SA_OBJECTS_MOVE_CONTENT)
    message(FATAL_ERROR "Moving objects comparisons require both SA_OBJECTS_MOVE_EXE and SA_OBJECTS_MOVE_CONTENT")
endif()

# Climbing: CTaskSimpleClimb and the climb branches of the jump (PedClimb).
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/PedClimbScan.cpp
    Source/SaGameCore/Private/PedClimbTask.cpp)
add_executable(ped_climb_behavior tests/ped_climb_behavior.cpp tests/ped_climb_comparison.cpp)
target_link_libraries(ped_climb_behavior PRIVATE SaGameCore)
add_test(NAME ped_climb_behavior COMMAND ped_climb_behavior)

set(SA_CLIMB_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for climb comparisons")
set(SA_CLIMB_DATA "" CACHE PATH "Local converted content directory (data, anims, peds, collision) for climb comparisons")
if(SA_CLIMB_EXE AND SA_CLIMB_DATA)
    set(ped_climb_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_climb_oracle/fixture.txt")
    sa_add_oracle(ped_climb SCRIPT tools/prepare_ped_climb_oracle.py OUTPUT "${ped_climb_fixture}"
        ARGS "${SA_CLIMB_EXE}" "${SA_CLIMB_DATA}" "${ped_climb_fixture}"
        DEPENDS "${SA_CLIMB_EXE}" UPSTREAM FOR ped_climb_behavior)
    add_test(NAME ped_climb_executable_comparison COMMAND ped_climb_behavior "${ped_climb_fixture}" "${SA_CLIMB_DATA}")
elseif(SA_CLIMB_EXE OR SA_CLIMB_DATA)
    message(FATAL_ERROR "Climb comparisons require both SA_CLIMB_EXE and SA_CLIMB_DATA")
endif()

# Automobile physics (VehiclePhysics*) and its executable comparison.
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/VehiclePhysicsControl.cpp
    Source/SaGameCore/Private/VehicleBuoyancy.cpp
    Source/SaGameCore/Private/VehiclePhysicsWheels.cpp
    Source/SaGameCore/Private/VehiclePhysicsCollision.cpp)
add_executable(vehicle_physics_behavior tests/vehicle_physics_behavior.cpp)
target_link_libraries(vehicle_physics_behavior PRIVATE SaGameCore)
add_test(NAME vehicle_physics_behavior COMMAND vehicle_physics_behavior)

set(SA_VEHICLE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the automobile physics comparisons")
set(SA_VEHICLE_CONTENT "" CACHE PATH "Local converted content directory (vehicles, collision, maps, paths, data) for the automobile physics")
if(SA_VEHICLE_EXE AND SA_VEHICLE_CONTENT)
    set(vehicle_fixture "${CMAKE_CURRENT_BINARY_DIR}/vehicle_oracle/steps.txt")
    sa_add_oracle(vehicle SCRIPT tools/prepare_vehicle_oracle.py OUTPUT "${vehicle_fixture}"
        ARGS "${SA_VEHICLE_EXE}" "${SA_VEHICLE_CONTENT}" "${vehicle_fixture}"
        DEPENDS "${SA_VEHICLE_EXE}" FOR vehicle_physics_behavior)
    add_test(NAME vehicle_physics_executable_comparison COMMAND vehicle_physics_behavior
        "${vehicle_fixture}" "${SA_VEHICLE_CONTENT}")
elseif(SA_VEHICLE_EXE OR SA_VEHICLE_CONTENT)
    message(FATAL_ERROR "Automobile physics comparisons require both SA_VEHICLE_EXE and SA_VEHICLE_CONTENT")
endif()

# An automobile in water (VehicleBuoyancy.cpp, docs/notes/vehicle-water.ru.md): the automobile
# comparison over scenes in the sea with cBuoyancy::ProcessBuoyancy running.
set(SA_CAR_WATER_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the car in water comparison")
set(SA_CAR_WATER_CONTENT "" CACHE PATH "Local converted content directory (vehicles, collision, maps, data with water.dat) for the car in water")
if(SA_CAR_WATER_EXE AND SA_CAR_WATER_CONTENT)
    set(car_water_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_water_oracle/steps.txt")
    sa_add_oracle(car_water SCRIPT tools/prepare_car_water_oracle.py OUTPUT "${car_water_fixture}"
        ARGS "${SA_CAR_WATER_EXE}" "${SA_CAR_WATER_CONTENT}" "${car_water_fixture}"
        DEPENDS "${SA_CAR_WATER_EXE}" "${SA_CAR_WATER_CONTENT}/data/water.dat" FOR vehicle_physics_behavior)
    add_test(NAME car_water_executable_comparison COMMAND vehicle_physics_behavior
        "${car_water_fixture}" "${SA_CAR_WATER_CONTENT}")
elseif(SA_CAR_WATER_EXE OR SA_CAR_WATER_CONTENT)
    message(FATAL_ERROR "Car in water comparisons require both SA_CAR_WATER_EXE and SA_CAR_WATER_CONTENT")
endif()

# The interface: CFont, CHud, CRadar and the pause menu (CMenuManager) as 2D draw lists.
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/UiDraw.cpp
    Source/SaGameCore/Private/UiMips.cpp
    Source/SaGameCore/Private/GxtText.cpp
    Source/SaGameCore/Private/Font.cpp
    Source/SaGameCore/Private/Radar.cpp
    Source/SaGameCore/Private/Hud.cpp
    Source/SaGameCore/Private/FrontendMenu.cpp
    Source/SaGameCore/Private/FrontendScreens.cpp
    Source/SaGameCore/Private/StatsDisplay.cpp
    Source/SaGameCore/Private/PreviousBriefs.cpp
    Source/SaGameCore/Private/PauseMapZones.cpp
    Source/SaGameCore/Private/GameMenu.cpp
    Source/SaGameCore/Private/GameMenuDraw.cpp
    Source/SaGameCore/Private/GameMenuSettings.cpp)
# The port's game menu (GameMenu.h, docs/notes/game-menu.ru.md): pages, navigation, mouse, settings.
add_executable(game_menu_behavior tests/game_menu_behavior.cpp)
target_link_libraries(game_menu_behavior PRIVATE SaGameCore)
add_test(NAME game_menu_behavior COMMAND game_menu_behavior)
add_executable(interface_behavior tests/interface_behavior.cpp)
target_link_libraries(interface_behavior PRIVATE SaGameCore)
add_test(NAME interface_behavior COMMAND interface_behavior)
# The round radar, crosshair and scope of sa-aspect-ratio-fixes: docs/notes/hd-assets.ru.md.
add_executable(round_hud_behavior tests/round_hud_behavior.cpp)
target_link_libraries(round_hud_behavior PRIVATE SaGameCore)
add_test(NAME round_hud_behavior COMMAND round_hud_behavior)

# CRadar::DrawMap's range and centre (0x586B00): docs/notes/radar-brightness.ru.md.
add_executable(radar_range_comparison tests/radar_range_comparison.cpp)
target_link_libraries(radar_range_comparison PRIVATE SaGameCore)
add_test(NAME radar_range_behavior COMMAND radar_range_comparison)
set(SA_RADAR_RANGE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the radar range comparison")
if(SA_RADAR_RANGE_EXE)
    set(radar_range_fixture "${CMAKE_CURRENT_BINARY_DIR}/radar_range_oracle/fixture.txt")
    sa_add_oracle(radar_range SCRIPT tools/prepare_radar_range_oracle.py OUTPUT "${radar_range_fixture}"
        ARGS "${SA_RADAR_RANGE_EXE}" "${radar_range_fixture}"
        DEPENDS "${SA_RADAR_RANGE_EXE}" FOR radar_range_comparison)
    add_test(NAME radar_range_executable_comparison COMMAND radar_range_comparison "${radar_range_fixture}")
else()
    add_test(NAME radar_range_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_RADAR_RANGE_EXE is empty")
    set_tests_properties(radar_range_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# CRadar::DrawBlips and the blips (0x588050, 0x586D60, 0x587000): docs/notes/radar-blips.ru.md.
# Bug 308: mip maps for the HD radar textures (ADR 0172).
add_executable(ui_mips_behavior tests/ui_mips_behavior.cpp)
target_link_libraries(ui_mips_behavior PRIVATE SaGameCore)
add_test(NAME ui_mips_behavior COMMAND ui_mips_behavior)

add_executable(radar_blips_comparison tests/radar_blips_comparison.cpp)
target_link_libraries(radar_blips_comparison PRIVATE SaGameCore)
add_test(NAME radar_blips_behavior COMMAND radar_blips_comparison)
set(SA_RADAR_BLIPS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the radar blips comparison")
if(SA_RADAR_BLIPS_EXE)
    set(radar_blips_fixture "${CMAKE_CURRENT_BINARY_DIR}/radar_blips_oracle/fixture.txt")
    sa_add_oracle(radar_blips SCRIPT tools/prepare_radar_blips_oracle.py OUTPUT "${radar_blips_fixture}"
        ARGS "${SA_RADAR_BLIPS_EXE}" "${radar_blips_fixture}"
        DEPENDS "${SA_RADAR_BLIPS_EXE}" FOR radar_blips_comparison)
    add_test(NAME radar_blips_executable_comparison COMMAND radar_blips_comparison "${radar_blips_fixture}")
else()
    add_test(NAME radar_blips_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_RADAR_BLIPS_EXE is empty")
    set_tests_properties(radar_blips_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The front end before a game exists, its transitions and save slots: FrontendMenu.h,
# docs/notes/frontend-menu.ru.md.
add_executable(frontend_menu_comparison tests/frontend_menu_comparison.cpp)
target_link_libraries(frontend_menu_comparison PRIVATE SaGameCore)
add_test(NAME frontend_menu_behavior COMMAND frontend_menu_comparison)
set(SA_FRONTEND_MENU_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the front-end menu comparison")
if(SA_FRONTEND_MENU_EXE)
    set(frontend_menu_fixture "${CMAKE_CURRENT_BINARY_DIR}/frontend_menu_oracle/fixture.txt")
    sa_add_oracle(frontend_menu SCRIPT tools/prepare_frontend_menu_oracle.py OUTPUT "${frontend_menu_fixture}"
        ARGS "${SA_FRONTEND_MENU_EXE}" "${frontend_menu_fixture}"
        DEPENDS "${SA_FRONTEND_MENU_EXE}" FOR frontend_menu_comparison)
    add_test(NAME frontend_menu_executable_comparison COMMAND frontend_menu_comparison "${frontend_menu_fixture}")
endif()
# The pause menu's input (map panning and zoom, UserInput) and row placement against the
# executable (tools/prepare_frontend_input_oracle.py).
add_executable(frontend_input_comparison tests/frontend_input_comparison.cpp)
target_link_libraries(frontend_input_comparison PRIVATE SaGameCore)
set(SA_FRONTEND_INPUT_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the pause menu input comparison")
if(SA_FRONTEND_INPUT_EXE)
    set(frontend_input_fixture "${CMAKE_CURRENT_BINARY_DIR}/frontend_input_oracle/fixture.txt")
    sa_add_oracle(frontend_input SCRIPT tools/prepare_frontend_input_oracle.py OUTPUT "${frontend_input_fixture}"
        ARGS "${SA_FRONTEND_INPUT_EXE}" "${frontend_input_fixture}"
        DEPENDS "${SA_FRONTEND_INPUT_EXE}" FOR frontend_input_comparison)
    add_test(NAME frontend_input_executable_comparison COMMAND frontend_input_comparison "${frontend_input_fixture}")
else()
    add_test(NAME frontend_input_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_FRONTEND_INPUT_EXE is empty")
endif()
set_tests_properties(frontend_input_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")

# The pause menu's pages (stats, brief history, map overlay): StatsDisplay.h, PreviousBriefs.h,
# docs/notes/pause-menu-pages.ru.md.
add_executable(stats_display_comparison tests/stats_display_comparison.cpp)
target_link_libraries(stats_display_comparison PRIVATE SaGameCore)
add_test(NAME stats_display_behavior COMMAND stats_display_comparison)
set(SA_STATS_DISPLAY_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the stats page comparison")
if(SA_STATS_DISPLAY_EXE)
    set(stats_display_fixture "${CMAKE_CURRENT_BINARY_DIR}/stats_display_oracle/fixture.txt")
    sa_add_oracle(stats_display SCRIPT tools/prepare_stats_display_oracle.py OUTPUT "${stats_display_fixture}"
        ARGS "${SA_STATS_DISPLAY_EXE}" "${stats_display_fixture}"
        DEPENDS "${SA_STATS_DISPLAY_EXE}" FOR stats_display_comparison)
    add_test(NAME stats_display_executable_comparison COMMAND stats_display_comparison "${stats_display_fixture}")
endif()

# Damage to a ped from the world (PedDamage): CEventDamage::AffectsPed and the damage response
# calculator, and their executable comparison.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedDamage.cpp Source/SaGameCore/Private/PedDeath.cpp
    Source/SaGameCore/Private/PedBuoyancy.cpp Source/SaGameCore/Private/PedSwim.cpp)
add_executable(ped_damage_behavior tests/ped_damage_behavior.cpp)
target_link_libraries(ped_damage_behavior PRIVATE SaGameCore)
add_test(NAME ped_damage_behavior COMMAND ped_damage_behavior)

set(SA_DAMAGE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the ped damage comparisons")
if(SA_DAMAGE_EXE)
    set(ped_damage_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_damage_oracle/fixture.txt")
    sa_add_oracle(ped_damage SCRIPT tools/prepare_ped_damage_oracle.py OUTPUT "${ped_damage_fixture}"
        ARGS "${SA_DAMAGE_EXE}" "${ped_damage_fixture}"
        DEPENDS "${SA_DAMAGE_EXE}" UPSTREAM FOR ped_damage_behavior)
    add_test(NAME ped_damage_executable_comparison COMMAND ped_damage_behavior "${ped_damage_fixture}")
endif()
add_executable(ped_water_behavior tests/ped_water_behavior.cpp)
target_link_libraries(ped_water_behavior PRIVATE SaGameCore)
add_test(NAME ped_water_behavior COMMAND ped_water_behavior)

# The swim's water physics (CTaskSimpleSwim::ProcessSwimmingResistance, CPlayerPed::HandlePlayerBreath)
# against the executable, bit for bit (docs/notes/ped-water.ru.md).
add_executable(ped_swim_comparison tests/ped_swim_comparison.cpp)
target_link_libraries(ped_swim_comparison PRIVATE SaGameCore)
set(SA_SWIM_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for swim physics comparisons")
if(SA_SWIM_EXE)
    set(ped_swim_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_swim_oracle/fixture.txt")
    sa_add_oracle(ped_swim SCRIPT tools/prepare_ped_swim_oracle.py OUTPUT "${ped_swim_fixture}"
        ARGS "${SA_SWIM_EXE}" "${ped_swim_fixture}"
        DEPENDS "${SA_SWIM_EXE}" FOR ped_swim_comparison)
    add_test(NAME ped_swim_executable_comparison COMMAND ped_swim_comparison "${ped_swim_fixture}")
endif()

# CPopulation's dummy objects: dummies become CObjects near the player and back (DummyObjects).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/DummyObjects.cpp)
# CObject::ObjectDamage and the lamp post model test (docs/notes/breakable-objects.ru.md).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/ObjectDamage.cpp)
add_executable(object_damage_behavior tests/object_damage_behavior.cpp)
target_link_libraries(object_damage_behavior PRIVATE SaGameCore)
add_test(NAME object_damage_behavior COMMAND object_damage_behavior)
add_executable(object_damage_comparison tests/object_damage_comparison.cpp)
target_link_libraries(object_damage_comparison PRIVATE SaGameCore)
set(SA_OBJECT_DAMAGE_EXE "" CACHE FILEPATH "Original gta_sa.exe 1.0 US for the ObjectDamage oracle")
if(SA_OBJECT_DAMAGE_EXE)
    set(object_damage_fixture "${CMAKE_CURRENT_BINARY_DIR}/object_damage_oracle/object_damage.txt")
    sa_add_oracle(object_damage SCRIPT tools/prepare_object_damage_oracle.py OUTPUT "${object_damage_fixture}"
        ARGS "${SA_OBJECT_DAMAGE_EXE}" "${object_damage_fixture}"
        DEPENDS "${SA_OBJECT_DAMAGE_EXE}" FOR object_damage_comparison)
    add_test(NAME object_damage_executable_comparison COMMAND object_damage_comparison "${object_damage_fixture}")
endif()
add_executable(dummy_objects_behavior tests/dummy_objects_behavior.cpp)
target_link_libraries(dummy_objects_behavior PRIVATE SaGameCore)
add_test(NAME dummy_objects_behavior COMMAND dummy_objects_behavior)

# P7 world streaming (MapData: CFileLoader level/IDE/IPL; WorldStreaming: CStreaming, CIplStore).
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/MapData.cpp
    Source/SaGameCore/Private/WorldStreaming.cpp
    Source/SaGameCore/Private/WorldStreamingRequests.cpp
    Source/SaGameCore/Private/CollisionWorldStreaming.cpp
    Source/SaGameCore/Private/EntryExits.cpp
    Source/SaGameCore/Private/Population.cpp
    Source/SaGameCore/Private/PedAttractors.cpp
    Source/SaGameCore/Private/PedAttractorsWorld.cpp)
add_executable(world_streaming_behavior tests/world_streaming_behavior.cpp)
target_link_libraries(world_streaming_behavior PRIVATE SaGameCore)
add_test(NAME world_streaming_behavior COMMAND world_streaming_behavior)
add_executable(lod_swap_meter_behavior tests/lod_swap_meter_behavior.cpp)
target_link_libraries(lod_swap_meter_behavior PRIVATE SaGameCore)
add_test(NAME lod_swap_meter_behavior COMMAND lod_swap_meter_behavior)
add_executable(world_hlod_behavior tests/world_hlod_behavior.cpp)
target_link_libraries(world_hlod_behavior PRIVATE SaGameCore)
add_test(NAME world_hlod_behavior COMMAND world_hlod_behavior)
add_executable(world_slod_behavior tests/world_slod_behavior.cpp)
target_link_libraries(world_slod_behavior PRIVATE SaGameCore)
add_test(NAME world_slod_behavior COMMAND world_slod_behavior)
add_executable(entity_fade_behavior tests/entity_fade_behavior.cpp)
target_link_libraries(entity_fade_behavior PRIVATE SaGameCore)
add_test(NAME entity_fade_behavior COMMAND entity_fade_behavior)
add_executable(population_spawn_behavior tests/population_spawn_behavior.cpp)
target_link_libraries(population_spawn_behavior PRIVATE SaGameCore)
add_test(NAME population_spawn_behavior COMMAND population_spawn_behavior)
# CPopulation::AddToPopulation (0x614720) against the executable, with SA_POPULATION_EXE.
add_executable(add_to_population_comparison tests/add_to_population_comparison.cpp)
target_link_libraries(add_to_population_comparison PRIVATE SaGameCore)
if(SA_POPULATION_EXE)
    set(add_to_population_fixture "${CMAKE_CURRENT_BINARY_DIR}/add_to_population_oracle/fixture.txt")
    sa_add_oracle(add_to_population SCRIPT tools/prepare_add_to_population_oracle.py
        OUTPUT "${add_to_population_fixture}"
        ARGS "${SA_POPULATION_EXE}" "${add_to_population_fixture}"
        DEPENDS "${SA_POPULATION_EXE}" UPSTREAM FOR add_to_population_comparison)
    add_test(NAME add_to_population_executable_comparison COMMAND add_to_population_comparison
        "${add_to_population_fixture}")
endif()
# The ped attractor population (bug 290): GeneratePedsAtAttractors (0x615970), AddPedAtAttractor
# (0x614210), PlacePedAtEffect (0x5EA390), PedMICanBeCreatedAtThisAttractor (0x6110E0) against the
# executable, with SA_POPULATION_EXE.
add_executable(ped_attractors_comparison tests/ped_attractors_comparison.cpp)
target_link_libraries(ped_attractors_comparison PRIVATE SaGameCore)
add_test(NAME ped_attractors_behavior COMMAND ped_attractors_comparison)
if(SA_POPULATION_EXE)
    set(ped_attractors_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_attractors_oracle/fixture.txt")
    sa_add_oracle(ped_attractors SCRIPT tools/prepare_ped_attractors_oracle.py
        OUTPUT "${ped_attractors_fixture}"
        ARGS "${SA_POPULATION_EXE}" "${ped_attractors_fixture}"
        DEPENDS "${SA_POPULATION_EXE}" FOR ped_attractors_comparison)
    add_test(NAME ped_attractors_executable_comparison COMMAND ped_attractors_comparison "${ped_attractors_fixture}")
endif()
# Queue/placement queries need only the executable, unlike the population content oracle.
set(SA_ATTRACTOR_QUERIES_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for attractor queue and placement queries")
if(SA_ATTRACTOR_QUERIES_EXE)
    set(attractor_queries_fixture "${CMAKE_CURRENT_BINARY_DIR}/attractor_queries.txt")
    sa_add_oracle(attractor_queries SCRIPT tools/prepare_attractor_queries_oracle.py
        OUTPUT "${attractor_queries_fixture}" ARGS "${SA_ATTRACTOR_QUERIES_EXE}" "${attractor_queries_fixture}"
        DEPENDS "${SA_ATTRACTOR_QUERIES_EXE}" FOR ped_attractors_comparison)
    add_test(NAME attractor_queries_executable_comparison COMMAND ped_attractors_comparison --queries "${attractor_queries_fixture}")
else()
    add_test(NAME attractor_queries_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_ATTRACTOR_QUERIES_EXE is empty")
    set_tests_properties(attractor_queries_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
# Number plates (CCustomCarPlateMgr, bug 292): CarPlates.h; checked against the executable with
# SA_POPULATION_EXE (the same reviewed gta_sa.exe).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarPlates.cpp)
add_executable(car_plates_comparison tests/car_plates_comparison.cpp)
target_link_libraries(car_plates_comparison PRIVATE SaGameCore)
add_test(NAME car_plates_behavior COMMAND car_plates_comparison)
if(SA_POPULATION_EXE)
    set(car_plates_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_plates_oracle/fixture.txt")
    sa_add_oracle(car_plates SCRIPT tools/prepare_car_plates_oracle.py
        OUTPUT "${car_plates_fixture}"
        ARGS "${SA_POPULATION_EXE}" "${car_plates_fixture}"
        DEPENDS "${SA_POPULATION_EXE}" FOR car_plates_comparison)
    add_test(NAME car_plates_executable_comparison COMMAND car_plates_comparison "${car_plates_fixture}")
endif()
# CPathFind::GeneratePedCreationCoors (0x44E790) against the executable over the real nodes
# files (bug 290), with SA_POPULATION_EXE and SA_PATHFIND_DATA.
add_executable(ped_creation_coors_comparison tests/ped_creation_coors_comparison.cpp)
target_link_libraries(ped_creation_coors_comparison PRIVATE SaGameCore)
if(SA_POPULATION_EXE AND SA_PATHFIND_DATA)
    set(ped_creation_coors_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_creation_coors_oracle/fixture.txt")
    set(ped_creation_coors_nodes)
    foreach(ped_creation_coors_area RANGE 0 63)
        list(APPEND ped_creation_coors_nodes "${SA_PATHFIND_DATA}/nodes${ped_creation_coors_area}.dat")
    endforeach()
    sa_add_oracle(ped_creation_coors SCRIPT tools/prepare_ped_creation_coors_oracle.py
        OUTPUT "${ped_creation_coors_fixture}"
        ARGS "${SA_POPULATION_EXE}" "${SA_PATHFIND_DATA}" "${ped_creation_coors_fixture}"
        DEPENDS "${SA_POPULATION_EXE}" ${ped_creation_coors_nodes} FOR ped_creation_coors_comparison)
    add_test(NAME ped_creation_coors_executable_comparison COMMAND ped_creation_coors_comparison
        "${ped_creation_coors_fixture}" "${SA_PATHFIND_DATA}")
endif()
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarCtrl.cpp Source/SaGameCore/Private/VehicleFade.cpp)
# Traffic AI (CarAI.h): CAutoPilot cruising, the next node, steering and speed in traffic.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarAI.cpp Source/SaGameCore/Private/CarAIRoute.cpp
    Source/SaGameCore/Private/PedWander.cpp)
add_executable(traffic_ai_behavior tests/traffic_ai_behavior.cpp)
target_link_libraries(traffic_ai_behavior PRIVATE SaGameCore)
add_test(NAME traffic_ai_behavior COMMAND traffic_ai_behavior)
add_executable(vehicle_fade_comparison tests/vehicle_fade_comparison.cpp)
target_link_libraries(vehicle_fade_comparison PRIVATE SaGameCore)
add_test(NAME vehicle_fade_behavior COMMAND vehicle_fade_comparison)
set(SA_VEHICLE_FADE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for vehicle fade comparisons")
if(SA_VEHICLE_FADE_EXE)
    set(vehicle_fade_fixture "${CMAKE_CURRENT_BINARY_DIR}/vehicle_fade_oracle/fixture.txt")
    sa_add_oracle(vehicle_fade SCRIPT tools/prepare_vehicle_fade_oracle.py OUTPUT "${vehicle_fade_fixture}"
        ARGS "${SA_VEHICLE_FADE_EXE}" "${vehicle_fade_fixture}"
        DEPENDS "${SA_VEHICLE_FADE_EXE}" FOR vehicle_fade_comparison)
    add_test(NAME vehicle_fade_executable_comparison COMMAND vehicle_fade_comparison "${vehicle_fade_fixture}")
else()
    add_test(NAME vehicle_fade_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_VEHICLE_FADE_EXE is empty")
    set_tests_properties(vehicle_fade_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
add_executable(car_population_behavior tests/car_population_behavior.cpp)
target_link_libraries(car_population_behavior PRIVATE SaGameCore)
add_test(NAME car_population_behavior COMMAND car_population_behavior)

# Weapons (P8): CWeaponInfo, melee.dat, CWeapon and the player's weapons. cmake/Weapons.cmake.
include(cmake/Weapons.cmake)
# CBulletTraces (bug 319). cmake/BulletTraces.cmake.
include(cmake/BulletTraces.cmake)

# Pickups: CPickups and CPickup. cmake/Pickups.cmake.
include(cmake/Pickups.cmake)
include(cmake/PickupShot.cmake)
include(cmake/Shops.cmake)
# Garages: CGarages and CGarage. cmake/Garages.cmake.
include(cmake/Garages.cmake)
include(cmake/Brains.cmake)
include(cmake/ScriptDrawing.cmake)
include(cmake/Scripted2dEffects.cmake)
# Wanted level: CWanted. cmake/Wanted.cmake.
include(cmake/Wanted.cmake)
# Police cars, cops, chases and the arrest. cmake/Police.cmake.
include(cmake/Police.cmake)
# The player's controls: CControllerConfigManager and the CPad queries. cmake/Controls.cmake.
include(cmake/Controls.cmake)
include(cmake/CameraZoom.cmake)
include(cmake/FollowCar.cmake)
include(cmake/HeliSearchLight.cmake)
include(cmake/ObbeCamera.cmake)
# Taking an occupied car (CCarEnterExit door choice, slow pull-out). cmake/CarJack.cmake.
include(cmake/CarJack.cmake)
include(cmake/DummyLifecycle.cmake)
include(cmake/SaveGame.cmake)

# Cutscenes (Cutscene.h): CCutsceneMgr, the .cut/.dat files and the FlyBy spline camera. With
# SA_CUTSCENE_EXE and SA_CUTSCENE_DATA the camera is compared with the executable's code.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CutsceneFiles.cpp
    Source/SaGameCore/Private/CutsceneCamera.cpp Source/SaGameCore/Private/CutsceneMgr.cpp
    Source/SaGameCore/Private/CutsceneUi.cpp)
add_executable(cutscene_behavior tests/cutscene_behavior.cpp)
target_link_libraries(cutscene_behavior PRIVATE SaGameCore)
target_include_directories(cutscene_behavior PRIVATE Source/SaGameCore/Private)
add_test(NAME cutscene_behavior COMMAND cutscene_behavior)
set(SA_CUTSCENE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for cutscene camera comparisons")
set(SA_CUTSCENE_DATA "" CACHE PATH "Local content directory (cutscene/<name>/<name>.dat) for cutscene comparisons")
if(SA_CUTSCENE_EXE AND SA_CUTSCENE_DATA)
    set(cutscene_fixture "${CMAKE_CURRENT_BINARY_DIR}/cutscene_oracle.txt")
    sa_add_oracle(cutscene SCRIPT tools/prepare_cutscene_oracle.py OUTPUT "${cutscene_fixture}"
        ARGS "${SA_CUTSCENE_EXE}" "${SA_CUTSCENE_DATA}" "${cutscene_fixture}"
        DEPENDS "${SA_CUTSCENE_EXE}" FOR cutscene_behavior)
    add_test(NAME cutscene_executable_comparison COMMAND cutscene_behavior "${cutscene_fixture}")
endif()
if(SA_CUTSCENE_DATA)
    add_test(NAME cutscene_content COMMAND cutscene_behavior --content "${SA_CUTSCENE_DATA}")
endif()

# The game side of vehicles (VehicleModel, VehiclePad): collision compile, wheel frames,
# carcols palette, the driver's pad.
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/VehicleModel.cpp
    Source/SaGameCore/Private/VehiclePad.cpp
    Source/SaGameCore/Private/FollowCameraFollowCar.cpp
    Source/SaGameCore/Private/FollowCameraLook.cpp
    Source/SaGameCore/Private/CameraZoom.cpp
    Source/SaGameCore/Private/ObbeCamera.cpp
    Source/SaGameCore/Private/VehiclePhysicsObjects.cpp
    Source/SaGameCore/Private/CarEnterExit.cpp)
add_executable(vehicle_ingame_behavior tests/vehicle_ingame_behavior.cpp)
target_link_libraries(vehicle_ingame_behavior PRIVATE SaGameCore)
add_test(NAME vehicle_ingame_behavior COMMAND vehicle_ingame_behavior)

add_executable(collision_reports_behavior tests/collision_reports_behavior.cpp)
target_link_libraries(collision_reports_behavior PRIVATE SaGameCore)
add_test(NAME collision_reports_behavior COMMAND collision_reports_behavior)

# The contact surface brightness (CPhysical::m_fContactSurfaceBrightness) of peds and vehicles:
# EntityLighting.h, docs/notes/dynamic-light.ru.md.
add_executable(contact_lighting_comparison tests/contact_lighting_comparison.cpp)
target_link_libraries(contact_lighting_comparison PRIVATE SaGameCore)
add_test(NAME contact_lighting_behavior COMMAND contact_lighting_comparison)
set(SA_CONTACT_LIGHTING_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the contact surface brightness comparisons")
set(SA_CONTACT_LIGHTING_CONTENT "" CACHE PATH "Local converted content directory (collision, data) for the contact surface brightness")
if(SA_CONTACT_LIGHTING_EXE AND SA_CONTACT_LIGHTING_CONTENT)
    set(contact_lighting_fixture "${CMAKE_CURRENT_BINARY_DIR}/contact_lighting_oracle/fixture.txt")
    sa_add_oracle(contact_lighting SCRIPT tools/prepare_contact_lighting_oracle.py
        OUTPUT "${contact_lighting_fixture}"
        ARGS "${SA_CONTACT_LIGHTING_EXE}" "${SA_CONTACT_LIGHTING_CONTENT}" "${contact_lighting_fixture}"
        DEPENDS "${SA_CONTACT_LIGHTING_EXE}" FOR contact_lighting_comparison)
    add_test(NAME contact_lighting_executable_comparison COMMAND contact_lighting_comparison
        "${contact_lighting_fixture}" "${SA_CONTACT_LIGHTING_CONTENT}")
elseif(SA_CONTACT_LIGHTING_EXE OR SA_CONTACT_LIGHTING_CONTENT)
    message(FATAL_ERROR "Contact surface brightness comparisons require both SA_CONTACT_LIGHTING_EXE and SA_CONTACT_LIGHTING_CONTENT")
endif()

# The light colours of peds, vehicles and objects (SetLightsWithTimeOfDayColour,
# CRenderer::SetupLightingForEntity): EntityLighting.h, docs/notes/vehicle-lighting.ru.md.
add_executable(entity_lighting_comparison tests/entity_lighting_comparison.cpp)
target_link_libraries(entity_lighting_comparison PRIVATE SaGameCore)
add_test(NAME entity_lighting_comparison_behavior COMMAND entity_lighting_comparison)
set(SA_ENTITY_LIGHTING_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the entity light colour comparison")
if(SA_ENTITY_LIGHTING_EXE)
    set(entity_lighting_fixture "${CMAKE_CURRENT_BINARY_DIR}/entity_lighting_oracle/fixture.txt")
    sa_add_oracle(entity_lighting SCRIPT tools/prepare_entity_lighting_oracle.py OUTPUT "${entity_lighting_fixture}"
        ARGS "${SA_ENTITY_LIGHTING_EXE}" "${entity_lighting_fixture}"
        DEPENDS "${SA_ENTITY_LIGHTING_EXE}" FOR entity_lighting_comparison)
    add_test(NAME entity_lighting_executable_comparison COMMAND entity_lighting_comparison "${entity_lighting_fixture}")
endif()

# The vehicle reflection and specular pipeline (CCustomCarEnvMapPipeline): CarEnvMap.h,
# docs/notes/car-envmap.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarEnvMap.cpp)
add_executable(car_envmap_comparison tests/car_envmap_comparison.cpp)
target_link_libraries(car_envmap_comparison PRIVATE SaGameCore)
add_test(NAME car_envmap_behavior COMMAND car_envmap_comparison)
set(SA_CAR_ENVMAP_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the vehicle env map comparison")
if(SA_CAR_ENVMAP_EXE)
    set(car_envmap_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_envmap_oracle/fixture.txt")
    sa_add_oracle(car_envmap SCRIPT tools/prepare_car_envmap_oracle.py OUTPUT "${car_envmap_fixture}"
        ARGS "${SA_CAR_ENVMAP_EXE}" "${car_envmap_fixture}"
        DEPENDS "${SA_CAR_ENVMAP_EXE}" FOR car_envmap_comparison)
    add_test(NAME car_envmap_executable_comparison COMMAND car_envmap_comparison "${car_envmap_fixture}")
endif()

# Cheats (CCheat): Cheat.h, docs/notes/cheats.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Cheat.cpp)
add_executable(cheat_comparison tests/cheat_comparison.cpp)
target_link_libraries(cheat_comparison PRIVATE SaGameCore)
add_test(NAME cheat_behavior COMMAND cheat_comparison)
set(SA_CHEAT_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the cheat comparison")
if(SA_CHEAT_EXE)
    set(cheat_fixture "${CMAKE_CURRENT_BINARY_DIR}/cheat_oracle/fixture.txt")
    sa_add_oracle(cheat SCRIPT tools/prepare_cheat_oracle.py OUTPUT "${cheat_fixture}"
        ARGS "${SA_CHEAT_EXE}" "${cheat_fixture}"
        DEPENDS "${SA_CHEAT_EXE}" FOR cheat_comparison)
    add_test(NAME cheat_executable_comparison COMMAND cheat_comparison "${cheat_fixture}")
endif()

# Gang tags (CTagManager): TagManager.h, docs/notes/story.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/TagManager.cpp)
add_executable(tags_comparison tests/tags_comparison.cpp)
target_link_libraries(tags_comparison PRIVATE SaGameCore)
add_test(NAME tags_behavior COMMAND tags_comparison)
set(SA_TAGS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the tag manager comparison")
if(SA_TAGS_EXE)
    set(tags_fixture "${CMAKE_CURRENT_BINARY_DIR}/tags_oracle/fixture.txt")
    sa_add_oracle(tags SCRIPT tools/prepare_tags_oracle.py OUTPUT "${tags_fixture}"
        ARGS "${SA_TAGS_EXE}" "${tags_fixture}"
        DEPENDS "${SA_TAGS_EXE}" FOR tags_comparison)
    add_test(NAME tags_executable_comparison COMMAND tags_comparison "${tags_fixture}")
endif()

# Mission script VM (ScriptVm): CTheScripts / CRunningScript and the core commands.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/ScriptVm.cpp
    Source/SaGameCore/Private/ScriptCommandsCore.cpp Source/SaGameCore/Private/ScriptCommandsMission.cpp
    Source/SaGameCore/Private/ScriptCommandsWorld.cpp Source/SaGameCore/Private/ScriptWorld.cpp
    Source/SaGameCore/Private/ScriptCommandsCharacters.cpp Source/SaGameCore/Private/ScriptCommandsEntities.cpp
    Source/SaGameCore/Private/ScriptCommandsTasks.cpp Source/SaGameCore/Private/ScriptCommandsPresentation.cpp
    Source/SaGameCore/Private/ScriptWorldGame.cpp Source/SaGameCore/Private/ScriptWorldEntities.cpp
    Source/SaGameCore/Private/ScriptWorldPresentation.cpp Source/SaGameCore/Private/ScriptCommandsPeds.cpp
    Source/SaGameCore/Private/ScriptCommandsMap.cpp Source/SaGameCore/Private/ScriptCommandsStory.cpp
    Source/SaGameCore/Private/ScriptCommandsStorySweet.cpp
    Source/SaGameCore/Private/ScriptCommandsAirborne.cpp
    Source/SaGameCore/Private/ScriptCommandsVehicleMods.cpp

    Source/SaGameCore/Private/ScriptCommandsStoryLs.cpp Source/SaGameCore/Private/ScriptWorldStory.cpp
    Source/SaGameCore/Private/ScriptCommandsRange.cpp)
add_executable(script_vm_behavior tests/script_vm_behavior.cpp)
target_link_libraries(script_vm_behavior PRIVATE SaGameCore)
add_test(NAME script_vm_behavior COMMAND script_vm_behavior)
add_executable(script_vm_main tests/script_vm_main.cpp)
target_link_libraries(script_vm_main PRIVATE SaGameCore)
set(SA_SCRIPT_CONTENT "" CACHE PATH "Converted Resource System content with data/script/main.scm")
if(SA_SCRIPT_CONTENT)
    add_test(NAME script_vm_main_scm COMMAND script_vm_main "${SA_SCRIPT_CONTENT}" 600)
    # Headless copy of the game-launch scenario story-sweet1b (docs/notes/testing-flow.ru.md):
    # the test launch of mission 14 at 90 s with the game's answers; the mission runs at 200 s,
    # no script faulted and no unported command was reached.
    add_test(NAME scenario_story_sweet1b COMMAND script_vm_main "${SA_SCRIPT_CONTENT}" 10000
        --live --launch 14@4500 --expect-mission sweet1b --require-clean)
    # Story missions played through by the headless story pilot (tests/script_story_pilot.h,
    # docs/notes/story.ru.md): launched at 90 s, passed (REGISTER_MISSION_PASSED), never failed,
    # no script halted.
    add_test(NAME scenario_story_sweet1 COMMAND script_vm_main "${SA_SCRIPT_CONTENT}" 16000
        --pilot --launch 13@4500 --expect-passed SWEET_1 --forbid-big M_FAIL --require-clean)
    add_test(NAME scenario_story_sweet1b_pass COMMAND script_vm_main "${SA_SCRIPT_CONTENT}" 16000
        --pilot --launch 14@4500 --expect-passed SWEET1B --forbid-big M_FAIL --require-clean)
    add_test(NAME scenario_story_sweet2 COMMAND script_vm_main "${SA_SCRIPT_CONTENT}" 18000
        --pilot --launch 16@4500 --expect-passed SWEET_2 --forbid-big M_FAIL --require-clean)
    add_test(NAME scenario_story_sweet3 COMMAND script_vm_main "${SA_SCRIPT_CONTENT}" 16000
        --pilot --launch 15@4500 --expect-passed SWEET_3 --forbid-big M_FAIL --require-clean)
    add_test(NAME scenario_story_sweet4 COMMAND script_vm_main "${SA_SCRIPT_CONTENT}" 16000
        --pilot --launch 17@4500 --expect-passed SWEET_4 --forbid-big M_FAIL --require-clean)
    add_test(NAME scenario_story_smoke1 COMMAND script_vm_main "${SA_SCRIPT_CONTENT}" 18000
        --pilot --launch 27@4500 --expect-passed SMOKE_1 --forbid-big M_FAIL --require-clean)
endif()
add_executable(script_vm_layouts tests/script_vm_layouts.cpp)
target_link_libraries(script_vm_layouts PRIVATE SaGameCore)
add_test(NAME script_vm_list_without_exe COMMAND "${CMAKE_COMMAND}" -E env --unset=SA_GAME_EXE
    $<TARGET_FILE:script_vm_layouts> --list)
set_tests_properties(script_vm_list_without_exe PROPERTIES PASS_REGULAR_EXPRESSION "^0000[
]")
add_executable(script_vm_comparison tests/script_vm_comparison.cpp)
target_link_libraries(script_vm_comparison PRIVATE SaGameCore)

set(SA_SCRIPT_VM_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the script VM comparison")
if(SA_SCRIPT_VM_EXE)
    set(script_vm_fixture "${CMAKE_CURRENT_BINARY_DIR}/script_vm_oracle/fixture.txt")
    sa_add_oracle(script_vm SCRIPT tools/prepare_script_vm_oracle.py OUTPUT "${script_vm_fixture}"
        ARGS "${SA_SCRIPT_VM_EXE}" "${script_vm_fixture}"
        DEPENDS "${SA_SCRIPT_VM_EXE}" UPSTREAM FOR script_vm_comparison)
    add_test(NAME script_vm_executable_comparison COMMAND script_vm_comparison "${script_vm_fixture}")
    # The parameter layout of every command, read from the executable's handlers.
    set(script_commands "${CMAKE_CURRENT_BINARY_DIR}/script_vm_oracle/commands.tsv")
    sa_add_oracle(script_commands SCRIPT tools/scm_exe_commands.py OUTPUT "${script_commands}"
        ARGS "${SA_SCRIPT_VM_EXE}" "${script_commands}"
        DEPENDS "${SA_SCRIPT_VM_EXE}" FOR script_vm_layouts script_vm_main)
    add_test(NAME script_vm_executable_layouts COMMAND script_vm_layouts "${script_commands}")
    if(SA_SCRIPT_CONTENT)
        add_test(NAME script_vm_main_scm_survey COMMAND script_vm_main "${SA_SCRIPT_CONTENT}" 3000
            --survey "${script_commands}")
    endif()
endif()

# P8 audio.
include(cmake/Audio.cmake)

# Bike physics (CBike, CBmx: BikePhysics*) and its executable comparison.
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/BikePhysicsControl.cpp
    Source/SaGameCore/Private/BikePhysicsWheels.cpp)
add_executable(bike_physics_behavior tests/bike_physics_behavior.cpp)
target_link_libraries(bike_physics_behavior PRIVATE SaGameCore)
add_test(NAME bike_physics_behavior COMMAND bike_physics_behavior)
set(SA_BIKE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the bike physics comparisons")
set(SA_BIKE_CONTENT "" CACHE PATH "Local converted content directory (vehicles, collision, maps, paths, data) for the bike physics")
if(SA_BIKE_EXE AND SA_BIKE_CONTENT)
    set(bike_fixture "${CMAKE_CURRENT_BINARY_DIR}/bike_oracle/steps.txt")
    sa_add_oracle(bike SCRIPT tools/prepare_bike_oracle.py OUTPUT "${bike_fixture}"
        ARGS "${SA_BIKE_EXE}" "${SA_BIKE_CONTENT}" "${bike_fixture}"
        DEPENDS "${SA_BIKE_EXE}" FOR bike_physics_behavior)
    add_test(NAME bike_physics_executable_comparison COMMAND bike_physics_behavior
        "${bike_fixture}" "${SA_BIKE_CONTENT}")
elseif(SA_BIKE_EXE OR SA_BIKE_CONTENT)
    message(FATAL_ERROR "Bike physics comparisons require both SA_BIKE_EXE and SA_BIKE_CONTENT")
endif()

# CVehicleRecording (VehicleRecording.h, docs/notes/vehicle-recording.ru.md). With
# SA_VEHICLE_RECORDING_EXE and SA_VEHICLE_RECORDING_CONTENT the playback is compared with the
# executable's code run in Unicorn on the player's own content/recordings.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/VehicleRecording.cpp
    Source/SaGameCore/Private/VehicleRecordingScript.cpp)
# SET_CAR_FORWARD_SPEED and FREEZE_CAR_POSITION_AND_DONT_LOAD_COLLISION (ScriptCarCommands.h).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/ScriptCarCommands.cpp)
add_executable(script_car_commands_behavior tests/script_car_commands_behavior.cpp)
target_link_libraries(script_car_commands_behavior PRIVATE SaGameCore)
add_test(NAME script_car_commands_behavior COMMAND script_car_commands_behavior)
add_executable(vehicle_recording_comparison tests/vehicle_recording_comparison.cpp)
target_link_libraries(vehicle_recording_comparison PRIVATE SaGameCore)
add_test(NAME vehicle_recording_behavior COMMAND vehicle_recording_comparison)
set(SA_VEHICLE_RECORDING_QUERY_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the recording status query")
if(SA_VEHICLE_RECORDING_QUERY_EXE)
    set(vehicle_recording_query_fixture "${CMAKE_CURRENT_BINARY_DIR}/vehicle_recording_query_oracle.txt")
    sa_add_oracle(vehicle_recording_query SCRIPT tools/prepare_vehicle_recording_oracle.py
        OUTPUT "${vehicle_recording_query_fixture}"
        ARGS --query-only "${SA_VEHICLE_RECORDING_QUERY_EXE}" "${vehicle_recording_query_fixture}"
        DEPENDS "${SA_VEHICLE_RECORDING_QUERY_EXE}" FOR vehicle_recording_comparison)
    add_test(NAME vehicle_recording_query_executable_comparison
        COMMAND vehicle_recording_comparison --query-fixture "${vehicle_recording_query_fixture}")
endif()
set(vehicle_recording_empty_fixture "${CMAKE_CURRENT_BINARY_DIR}/vehicle_recording_empty_fixture.txt")
file(GENERATE OUTPUT "${vehicle_recording_empty_fixture}" CONTENT "files 0\n")
add_test(NAME vehicle_recording_rejects_empty_fixture COMMAND vehicle_recording_comparison "${vehicle_recording_empty_fixture}")
set_tests_properties(vehicle_recording_rejects_empty_fixture PROPERTIES WILL_FAIL TRUE)
set(SA_VEHICLE_RECORDING_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for vehicle recording comparisons")
set(SA_VEHICLE_RECORDING_CONTENT "" CACHE PATH "Local converted content directory (recordings/carrecNNN.rrr)")
if(SA_VEHICLE_RECORDING_EXE AND SA_VEHICLE_RECORDING_CONTENT)
    set(vehicle_recording_fixture "${CMAKE_CURRENT_BINARY_DIR}/vehicle_recording_oracle.txt")
    sa_add_oracle(vehicle_recording SCRIPT tools/prepare_vehicle_recording_oracle.py
        OUTPUT "${vehicle_recording_fixture}"
        ARGS "${SA_VEHICLE_RECORDING_EXE}" "${SA_VEHICLE_RECORDING_CONTENT}" "${vehicle_recording_fixture}"
        DEPENDS "${SA_VEHICLE_RECORDING_EXE}" FOR vehicle_recording_comparison)
    add_test(NAME vehicle_recording_executable_comparison COMMAND vehicle_recording_comparison "${vehicle_recording_fixture}")
elseif(SA_VEHICLE_RECORDING_EXE OR SA_VEHICLE_RECORDING_CONTENT)
    message(FATAL_ERROR "Vehicle recording comparisons require both SA_VEHICLE_RECORDING_EXE and SA_VEHICLE_RECORDING_CONTENT")
endif()

# CTrain (Train.h, docs/notes/trains.ru.md): tracks, stations, ProcessControl on the rails and
# train generation. With SA_TRAIN_EXE and SA_TRAIN_CONTENT the track files, the track queries
# and ProcessControl are compared with the executable's code run in Unicorn.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Train.cpp
    Source/SaGameCore/Private/TrainTracks.cpp)
add_executable(train_comparison tests/train_comparison.cpp)
target_link_libraries(train_comparison PRIVATE SaGameCore)
add_test(NAME train_behavior COMMAND train_comparison)
include(cmake/TrainNode.cmake)
set(SA_TRAIN_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for train comparisons")
set(SA_TRAIN_CONTENT "" CACHE PATH "Local converted content directory (data/Paths/tracks*.dat)")
if(SA_TRAIN_EXE AND SA_TRAIN_CONTENT)
    set(train_fixture "${CMAKE_CURRENT_BINARY_DIR}/train_oracle.txt")
    sa_add_oracle(train SCRIPT tools/prepare_train_oracle.py OUTPUT "${train_fixture}"
        ARGS "${SA_TRAIN_EXE}" "${SA_TRAIN_CONTENT}" "${train_fixture}"
        DEPENDS "${SA_TRAIN_EXE}" FOR train_comparison)
    add_test(NAME train_executable_comparison COMMAND train_comparison "${train_fixture}")
elseif(SA_TRAIN_EXE OR SA_TRAIN_CONTENT)
    message(FATAL_ERROR "Train comparisons require both SA_TRAIN_EXE and SA_TRAIN_CONTENT")
endif()

# The other vehicle classes (VehiclePhysics.h VehicleKind): CBoat (BoatPhysics.cpp) on the
# water of WaterLevel.h. docs/notes/vehicles-other.ru.md. With SA_VEHICLES_OTHER_EXE and
# SA_VEHICLES_OTHER_CONTENT the boats are compared with the executable's code.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/BoatPhysics.cpp)
add_executable(vehicles_other_behavior tests/vehicles_other_behavior.cpp)
target_link_libraries(vehicles_other_behavior PRIVATE SaGameCore)
add_test(NAME vehicles_other_behavior COMMAND vehicles_other_behavior)
set(SA_VEHICLES_OTHER_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the boat comparisons")
set(SA_VEHICLES_OTHER_CONTENT "" CACHE PATH "Local converted content directory (vehicles, data, maps) for the boat comparisons")
if(SA_VEHICLES_OTHER_EXE AND SA_VEHICLES_OTHER_CONTENT)
    set(boat_fixture "${CMAKE_CURRENT_BINARY_DIR}/boat_oracle/steps.txt")
    sa_add_oracle(boat SCRIPT tools/prepare_boat_oracle.py OUTPUT "${boat_fixture}"
        ARGS "${SA_VEHICLES_OTHER_EXE}" "${SA_VEHICLES_OTHER_CONTENT}" "${boat_fixture}"
        DEPENDS "${SA_VEHICLES_OTHER_EXE}" FOR vehicles_other_behavior)
    add_test(NAME boat_physics_executable_comparison COMMAND vehicles_other_behavior
        "${boat_fixture}" "${SA_VEHICLES_OTHER_CONTENT}")
elseif(SA_VEHICLES_OTHER_EXE OR SA_VEHICLES_OTHER_CONTENT)
    message(FATAL_ERROR "Boat comparisons require both SA_VEHICLES_OTHER_EXE and SA_VEHICLES_OTHER_CONTENT")
endif()

# The walking ped against vehicles (PedPhysicsObjects, PedVehicles) and its executable comparison.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedVehicles.cpp)
add_executable(ped_vehicles_behavior tests/ped_vehicles_behavior.cpp)
target_link_libraries(ped_vehicles_behavior PRIVATE SaGameCore)
add_test(NAME ped_vehicles_behavior COMMAND ped_vehicles_behavior)

set(SA_PED_VEHICLES_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the ped against vehicles comparisons")
set(SA_PED_VEHICLES_CONTENT "" CACHE PATH "Local converted content directory (collision, maps, vehicles, data) for the ped against vehicles")
if(SA_PED_VEHICLES_EXE AND SA_PED_VEHICLES_CONTENT)
    set(ped_vehicles_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_vehicles_oracle/steps.txt")
    sa_add_oracle(ped_vehicles SCRIPT tools/prepare_ped_vehicles_oracle.py OUTPUT "${ped_vehicles_fixture}"
        ARGS "${SA_PED_VEHICLES_EXE}" "${SA_PED_VEHICLES_CONTENT}" "${ped_vehicles_fixture}"
        DEPENDS "${SA_PED_VEHICLES_EXE}" FOR ped_vehicles_behavior)
    add_test(NAME ped_vehicles_executable_comparison COMMAND ped_vehicles_behavior
        "${ped_vehicles_fixture}" "${SA_PED_VEHICLES_CONTENT}")
elseif(SA_PED_VEHICLES_EXE OR SA_PED_VEHICLES_CONTENT)
    message(FATAL_ERROR "Ped against vehicles comparisons require both SA_PED_VEHICLES_EXE and SA_PED_VEHICLES_CONTENT")
endif()


# A vehicle knocks a ped down (CarHitsPed) and its executable comparison: the fall comparison's
# replay with the vehicle lines of tools/prepare_car_hits_ped_oracle.py.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarHitsPed.cpp
    Source/SaGameCore/Private/VehiclePhysicsPeds.cpp
    Source/SaGameCore/Private/PedPhysicsPeds.cpp)
add_executable(car_hits_ped_behavior tests/car_hits_ped_behavior.cpp tests/ped_fall_comparison.cpp)
target_link_libraries(car_hits_ped_behavior PRIVATE SaGameCore)
add_test(NAME car_hits_ped_behavior COMMAND car_hits_ped_behavior)

set(SA_CAR_HITS_PED_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the vehicle against ped comparisons")
set(SA_CAR_HITS_PED_CONTENT "" CACHE PATH "Local converted content directory (data, anims, peds, collision, maps, vehicles) for the vehicle against ped comparisons")
if(SA_CAR_HITS_PED_EXE AND SA_CAR_HITS_PED_CONTENT)
    set(car_hits_ped_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_hits_ped_oracle/fixture.txt")
    sa_add_oracle(car_hits_ped SCRIPT tools/prepare_car_hits_ped_oracle.py OUTPUT "${car_hits_ped_fixture}"
        ARGS "${SA_CAR_HITS_PED_EXE}" "${SA_CAR_HITS_PED_CONTENT}" "${car_hits_ped_fixture}"
        DEPENDS "${SA_CAR_HITS_PED_EXE}" UPSTREAM FOR car_hits_ped_behavior)
    add_test(NAME car_hits_ped_executable_comparison COMMAND car_hits_ped_behavior
        "${car_hits_ped_fixture}" "${SA_CAR_HITS_PED_CONTENT}")
    # The vehicle's own collision passes against the ped (VehiclePhysicsPeds): a real CAutomobile
    # in the ped-against-vehicles scenes, replayed by the ped-against-vehicles test.
    set(car_ped_pass_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_ped_pass_oracle/steps.txt")
    sa_add_oracle(car_ped_pass SCRIPT tools/prepare_car_ped_pass_oracle.py OUTPUT "${car_ped_pass_fixture}"
        ARGS "${SA_CAR_HITS_PED_EXE}" "${SA_CAR_HITS_PED_CONTENT}" "${car_ped_pass_fixture}"
        DEPENDS "${SA_CAR_HITS_PED_EXE}" FOR ped_vehicles_behavior)
    add_test(NAME car_ped_pass_executable_comparison COMMAND ped_vehicles_behavior
        "${car_ped_pass_fixture}" "${SA_CAR_HITS_PED_CONTENT}")
elseif(SA_CAR_HITS_PED_EXE OR SA_CAR_HITS_PED_CONTENT)
    message(FATAL_ERROR "Vehicle against ped comparisons require both SA_CAR_HITS_PED_EXE and SA_CAR_HITS_PED_CONTENT")
endif()

# Automobiles against each other (VehiclePhysicsVehicles): two real CAutomobiles running the
# collision passes of CWorld::Process in the executable, replayed by car_car_behavior.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/VehiclePhysicsVehicles.cpp)
add_executable(car_car_behavior tests/car_car_behavior.cpp)
target_link_libraries(car_car_behavior PRIVATE SaGameCore)
add_test(NAME car_car_behavior COMMAND car_car_behavior)
set(SA_CAR_CAR_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the vehicle against vehicle comparison")
set(SA_CAR_CAR_CONTENT "" CACHE PATH "Local converted content directory (data, collision, maps, paths, vehicles) for the vehicle against vehicle comparison")
if(SA_CAR_CAR_EXE AND SA_CAR_CAR_CONTENT)
    set(car_car_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_car_oracle/steps.txt")
    sa_add_oracle(car_car SCRIPT tools/prepare_car_car_oracle.py OUTPUT "${car_car_fixture}"
        ARGS "${SA_CAR_CAR_EXE}" "${SA_CAR_CAR_CONTENT}" "${car_car_fixture}"
        DEPENDS "${SA_CAR_CAR_EXE}" FOR car_car_behavior)
    add_test(NAME car_car_executable_comparison COMMAND car_car_behavior
        "${car_car_fixture}" "${SA_CAR_CAR_CONTENT}")
elseif(SA_CAR_CAR_EXE OR SA_CAR_CAR_CONTENT)
    message(FATAL_ERROR "The vehicle against vehicle comparison requires both SA_CAR_CAR_EXE and SA_CAR_CAR_CONTENT")
endif()

# CCarCtrl::SlowCarDownForOtherCar against the executable (the car ahead that slows a traffic car).
add_executable(traffic_slow_comparison tests/traffic_slow_comparison.cpp)
target_link_libraries(traffic_slow_comparison PRIVATE SaGameCore)
if(SA_CAR_CAR_EXE AND SA_CAR_CAR_CONTENT)
    set(traffic_slow_fixture "${CMAKE_CURRENT_BINARY_DIR}/traffic_slow_oracle/cases.txt")
    sa_add_oracle(traffic_slow SCRIPT tools/prepare_traffic_slow_oracle.py OUTPUT "${traffic_slow_fixture}"
        ARGS "${SA_CAR_CAR_EXE}" "${SA_CAR_CAR_CONTENT}" "${traffic_slow_fixture}"
        DEPENDS "${SA_CAR_CAR_EXE}" FOR traffic_slow_comparison)
    add_test(NAME traffic_slow_executable_comparison COMMAND traffic_slow_comparison "${traffic_slow_fixture}")
endif()

# CCarCtrl::SteerAICarWithPhysicsFollowPath against the executable on the real car nodes.
add_executable(traffic_follow_comparison tests/traffic_follow_comparison.cpp)
target_link_libraries(traffic_follow_comparison PRIVATE SaGameCore)
if(SA_CAR_CAR_EXE AND SA_CAR_CAR_CONTENT)
    set(traffic_follow_fixture "${CMAKE_CURRENT_BINARY_DIR}/traffic_follow_oracle/calls.txt")
    sa_add_oracle(traffic_follow SCRIPT tools/prepare_traffic_follow_oracle.py OUTPUT "${traffic_follow_fixture}"
        ARGS "${SA_CAR_CAR_EXE}" "${SA_CAR_CAR_CONTENT}" "${traffic_follow_fixture}"
        DEPENDS "${SA_CAR_CAR_EXE}" FOR traffic_follow_comparison)
    add_test(NAME traffic_follow_executable_comparison COMMAND traffic_follow_comparison
        "${traffic_follow_fixture}" "${SA_CAR_CAR_CONTENT}")
endif()

# The script's car missions (CarAIMission.h): CCarCtrl's mission steering against the executable.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarAIMission.cpp
    Source/SaGameCore/Private/CarAIMissionRoad.cpp Source/SaGameCore/Private/CarDriveTasks.cpp
    Source/SaGameCore/Private/CarAIPoliceChase.cpp)
set(SA_CAR_MISSION_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the car mission steering comparisons")
set(SA_CAR_MISSION_CONTENT "" CACHE PATH "Local converted content directory (data, paths, vehicles) for the car mission steering comparisons")
add_executable(car_drive_tasks_behavior tests/car_drive_tasks_behavior.cpp)
target_link_libraries(car_drive_tasks_behavior PRIVATE SaGameCore)
add_test(NAME car_drive_tasks_behavior COMMAND car_drive_tasks_behavior)
add_executable(car_heading_comparison tests/car_heading_comparison.cpp)
target_link_libraries(car_heading_comparison PRIVATE SaGameCore)
if(SA_CAR_MISSION_EXE AND SA_CAR_MISSION_CONTENT)
    set(car_heading_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_heading_oracle/cases.txt")
    sa_add_oracle(car_heading SCRIPT tools/prepare_car_heading_oracle.py OUTPUT "${car_heading_fixture}"
        ARGS "${SA_CAR_MISSION_EXE}" "${SA_CAR_MISSION_CONTENT}" "${car_heading_fixture}"
        DEPENDS "${SA_CAR_MISSION_EXE}" FOR car_heading_comparison)
    add_test(NAME car_heading_executable_comparison COMMAND car_heading_comparison "${car_heading_fixture}")
endif()
add_executable(car_escort_comparison tests/car_escort_comparison.cpp)
target_link_libraries(car_escort_comparison PRIVATE SaGameCore)
if(SA_CAR_MISSION_EXE AND SA_CAR_MISSION_CONTENT)
    set(car_escort_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_escort_oracle/cases.txt")
    sa_add_oracle(car_escort SCRIPT tools/prepare_car_escort_oracle.py OUTPUT "${car_escort_fixture}"
        ARGS "${SA_CAR_MISSION_EXE}" "${SA_CAR_MISSION_CONTENT}" "${car_escort_fixture}"
        DEPENDS "${SA_CAR_MISSION_EXE}" FOR car_escort_comparison)
    add_test(NAME car_escort_executable_comparison COMMAND car_escort_comparison "${car_escort_fixture}")
endif()
add_executable(car_join_comparison tests/car_join_comparison.cpp)
target_link_libraries(car_join_comparison PRIVATE SaGameCore)
if(SA_CAR_MISSION_EXE AND SA_CAR_MISSION_CONTENT)
    set(car_join_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_join_oracle/cases.txt")
    sa_add_oracle(car_join SCRIPT tools/prepare_car_join_oracle.py OUTPUT "${car_join_fixture}"
        ARGS "${SA_CAR_MISSION_EXE}" "${SA_CAR_MISSION_CONTENT}" "${car_join_fixture}"
        DEPENDS "${SA_CAR_MISSION_EXE}" FOR car_join_comparison)
    add_test(NAME car_join_executable_comparison COMMAND car_join_comparison "${car_join_fixture}"
        "${SA_CAR_MISSION_CONTENT}")
endif()
add_executable(car_route_comparison tests/car_route_comparison.cpp)
target_link_libraries(car_route_comparison PRIVATE SaGameCore)
if(SA_CAR_MISSION_EXE AND SA_CAR_MISSION_CONTENT)
    set(car_route_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_route_oracle/calls.txt")
    sa_add_oracle(car_route SCRIPT tools/prepare_car_route_oracle.py OUTPUT "${car_route_fixture}"
        ARGS "${SA_CAR_MISSION_EXE}" "${SA_CAR_MISSION_CONTENT}" "${car_route_fixture}"
        DEPENDS "${SA_CAR_MISSION_EXE}" FOR car_route_comparison)
    add_test(NAME car_route_executable_comparison COMMAND car_route_comparison "${car_route_fixture}"
        "${SA_CAR_MISSION_CONTENT}")
endif()
add_executable(car_chase_comparison tests/car_chase_comparison.cpp)
target_link_libraries(car_chase_comparison PRIVATE SaGameCore)
if(SA_CAR_MISSION_EXE AND SA_CAR_MISSION_CONTENT)
    set(car_chase_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_chase_oracle/calls.txt")
    sa_add_oracle(car_chase SCRIPT tools/prepare_car_chase_oracle.py OUTPUT "${car_chase_fixture}"
        ARGS "${SA_CAR_MISSION_EXE}" "${SA_CAR_MISSION_CONTENT}" "${car_chase_fixture}"
        DEPENDS "${SA_CAR_MISSION_EXE}" FOR car_chase_comparison)
    add_test(NAME car_chase_executable_comparison COMMAND car_chase_comparison "${car_chase_fixture}"
        "${SA_CAR_MISSION_CONTENT}")
endif()

# CCarCtrl::FindAngleToWeaveThroughTraffic (CarWeave.h): the weave around vehicles, peds and
# objects of the AI cars under driving styles 2, 5 and 6, against the executable.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarWeave.cpp)
set(SA_CAR_WEAVE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the car weave comparison")
set(SA_CAR_WEAVE_CONTENT "" CACHE PATH "Local converted content directory (vehicles) for the car weave comparison")
add_executable(car_weave_comparison tests/car_weave_comparison.cpp)
target_link_libraries(car_weave_comparison PRIVATE SaGameCore)
if(SA_CAR_WEAVE_EXE AND SA_CAR_WEAVE_CONTENT)
    set(car_weave_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_weave_oracle/cases.txt")
    sa_add_oracle(car_weave SCRIPT tools/prepare_car_weave_oracle.py OUTPUT "${car_weave_fixture}"
        ARGS "${SA_CAR_WEAVE_EXE}" "${SA_CAR_WEAVE_CONTENT}" "${car_weave_fixture}"
        DEPENDS "${SA_CAR_WEAVE_EXE}" FOR car_weave_comparison)
    add_test(NAME car_weave_executable_comparison COMMAND car_weave_comparison "${car_weave_fixture}")
endif()

# CCurves (the path of a car on rails) against the executable.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Curves.cpp)
add_executable(curves_comparison tests/curves_comparison.cpp)
target_link_libraries(curves_comparison PRIVATE SaGameCore)
if(SA_CAR_CAR_EXE AND SA_CAR_CAR_CONTENT)
    set(curves_fixture "${CMAKE_CURRENT_BINARY_DIR}/curves_oracle/curves.txt")
    sa_add_oracle(curves SCRIPT tools/prepare_curves_oracle.py OUTPUT "${curves_fixture}"
        ARGS "${SA_CAR_CAR_EXE}" "${curves_fixture}"
        DEPENDS "${SA_CAR_CAR_EXE}" FOR curves_comparison)
    add_test(NAME curves_executable_comparison COMMAND curves_comparison "${curves_fixture}")
endif()

# A traffic car on rails (CarRails: CCarCtrl::UpdateCarOnRails) against the executable on the real
# car nodes and the collision of the map.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarRails.cpp)
add_executable(traffic_rails_comparison tests/traffic_rails_comparison.cpp)
target_link_libraries(traffic_rails_comparison PRIVATE SaGameCore)
if(SA_CAR_CAR_EXE AND SA_CAR_CAR_CONTENT)
    set(traffic_rails_fixture "${CMAKE_CURRENT_BINARY_DIR}/traffic_rails_oracle/calls.txt")
    sa_add_oracle(traffic_rails SCRIPT tools/prepare_traffic_rails_oracle.py OUTPUT "${traffic_rails_fixture}"
        ARGS "${SA_CAR_CAR_EXE}" "${SA_CAR_CAR_CONTENT}" "${traffic_rails_fixture}"
        DEPENDS "${SA_CAR_CAR_EXE}" FOR traffic_rails_comparison)
    add_test(NAME traffic_rails_executable_comparison COMMAND traffic_rails_comparison
        "${traffic_rails_fixture}" "${SA_CAR_CAR_CONTENT}")
endif()

target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/TrafficOccupants.cpp
    Source/SaGameCore/Private/TrafficOccupantModels.cpp)
add_executable(traffic_occupants_behavior tests/traffic_occupants_behavior.cpp)
target_link_libraries(traffic_occupants_behavior PRIVATE SaGameCore)
add_test(NAME traffic_occupants_behavior COMMAND traffic_occupants_behavior)
set(SA_TRAFFIC_DRIVERS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for traffic occupants")
if(SA_TRAFFIC_DRIVERS_EXE)
    set(traffic_drivers_fixture "${CMAKE_CURRENT_BINARY_DIR}/traffic_drivers_oracle/fixture.txt")
    sa_add_oracle(traffic_drivers SCRIPT tools/prepare_traffic_drivers_oracle.py OUTPUT "${traffic_drivers_fixture}"
        ARGS "${SA_TRAFFIC_DRIVERS_EXE}" "${traffic_drivers_fixture}"
        DEPENDS "${SA_TRAFFIC_DRIVERS_EXE}" UPSTREAM FOR traffic_occupants_behavior)
    add_test(NAME traffic_drivers_executable_comparison COMMAND traffic_occupants_behavior
        "${traffic_drivers_fixture}")
endif()

# Rider animation selection and handlebar correction, with an optional executable oracle.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/BikeRiderAnims.cpp
    Source/SaGameCore/Private/BmxDrivingAnims.cpp Source/SaGameCore/Private/BikeHands.cpp)
add_executable(bike_rider_behavior tests/bike_rider_behavior.cpp)
target_link_libraries(bike_rider_behavior PRIVATE SaGameCore)
add_test(NAME bike_rider_behavior COMMAND bike_rider_behavior)
set(SA_BIKE_RIDER_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for rider animations")
if(SA_BIKE_RIDER_EXE)
    set(bike_rider_fixture "${CMAKE_CURRENT_BINARY_DIR}/bike_rider_oracle/fixture.txt")
    sa_add_oracle(bike_rider SCRIPT tools/prepare_bike_rider_oracle.py OUTPUT "${bike_rider_fixture}"
        ARGS "${SA_BIKE_RIDER_EXE}" "${bike_rider_fixture}"
        DEPENDS "${SA_BIKE_RIDER_EXE}" UPSTREAM FOR bike_rider_behavior)
    add_test(NAME bike_rider_executable_comparison COMMAND bike_rider_behavior "${bike_rider_fixture}")
endif()

# BMX crank and pedal frames (CBmx::PreRender's end) over generated rides, with an optional
# executable oracle that carries the crank through CBmx::ProcessDrivingAnims step by step.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/BmxPedals.cpp)
add_executable(bmx_pedals_comparison tests/bmx_pedals_comparison.cpp)
target_link_libraries(bmx_pedals_comparison PRIVATE SaGameCore)
add_test(NAME bmx_pedals_behavior COMMAND bmx_pedals_comparison)
set(SA_BMX_PEDALS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the BMX crank and pedal frames")
if(SA_BMX_PEDALS_EXE)
    set(bmx_pedals_fixture "${CMAKE_CURRENT_BINARY_DIR}/bmx_pedals_oracle/fixture.txt")
    sa_add_oracle(bmx_pedals SCRIPT tools/prepare_bmx_pedals_oracle.py OUTPUT "${bmx_pedals_fixture}"
        ARGS "${SA_BMX_PEDALS_EXE}" "${bmx_pedals_fixture}"
        DEPENDS "${SA_BMX_PEDALS_EXE}" UPSTREAM FOR bmx_pedals_comparison)
    add_test(NAME bmx_pedals_executable_comparison COMMAND bmx_pedals_comparison "${bmx_pedals_fixture}")
endif()

# A rider thrown off a bike (KnockOffBike): CBike::VehicleDamage, DamageKnockOffRider and the
# CEventKnockOffBike response, with the executable comparison of
# tools/prepare_knock_off_bike_oracle.py.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/KnockOffBike.cpp)
add_executable(knock_off_bike_comparison tests/knock_off_bike_comparison.cpp)
target_link_libraries(knock_off_bike_comparison PRIVATE SaGameCore)
add_test(NAME knock_off_bike_behavior COMMAND knock_off_bike_comparison)
set(SA_KNOCK_OFF_BIKE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the bike knock-off")
if(SA_KNOCK_OFF_BIKE_EXE)
    set(knock_off_bike_fixture "${CMAKE_CURRENT_BINARY_DIR}/knock_off_bike_oracle/fixture.txt")
    sa_add_oracle(knock_off_bike SCRIPT tools/prepare_knock_off_bike_oracle.py OUTPUT "${knock_off_bike_fixture}"
        ARGS "${SA_KNOCK_OFF_BIKE_EXE}" "${knock_off_bike_fixture}"
        DEPENDS "${SA_KNOCK_OFF_BIKE_EXE}" FOR knock_off_bike_comparison)
    add_test(NAME knock_off_bike_executable_comparison COMMAND knock_off_bike_comparison
        "${knock_off_bike_fixture}")
endif()

# A ped leaving a vehicle put out of the walls (PedOutOfCollision, bug 317):
# CTaskSimpleCarSetPedOut::PositionPedOutOfCollision and CPed::PositionPedOutOfCollision, with the
# executable comparison of tools/prepare_ped_out_of_collision_oracle.py.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedOutOfCollision.cpp)
add_executable(ped_out_of_collision_comparison tests/ped_out_of_collision_comparison.cpp)
target_link_libraries(ped_out_of_collision_comparison PRIVATE SaGameCore)
add_test(NAME ped_out_of_collision_behavior COMMAND ped_out_of_collision_comparison)
set(SA_PED_OUT_OF_COLLISION_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the ped out of collision")
if(SA_PED_OUT_OF_COLLISION_EXE)
    set(ped_out_of_collision_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_out_of_collision_oracle/fixture.txt")
    sa_add_oracle(ped_out_of_collision SCRIPT tools/prepare_ped_out_of_collision_oracle.py
        OUTPUT "${ped_out_of_collision_fixture}"
        ARGS "${SA_PED_OUT_OF_COLLISION_EXE}" "${ped_out_of_collision_fixture}"
        DEPENDS "${SA_PED_OUT_OF_COLLISION_EXE}" FOR ped_out_of_collision_comparison)
    add_test(NAME ped_out_of_collision_executable_comparison COMMAND ped_out_of_collision_comparison
        "${ped_out_of_collision_fixture}")
endif()

# The loading screens (LoadingScreen): CLoadingScreen's splashes, fades and bar, with the
# executable comparison of tools/prepare_loading_screen_oracle.py.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/LoadingScreen.cpp)
add_executable(loading_screen_comparison tests/loading_screen_comparison.cpp)
target_link_libraries(loading_screen_comparison PRIVATE SaGameCore)
add_test(NAME loading_screen_behavior COMMAND loading_screen_comparison)
set(SA_LOADING_SCREEN_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the loading screens")
if(SA_LOADING_SCREEN_EXE)
    set(loading_screen_fixture "${CMAKE_CURRENT_BINARY_DIR}/loading_screen_oracle/fixture.txt")
    sa_add_oracle(loading_screen SCRIPT tools/prepare_loading_screen_oracle.py OUTPUT "${loading_screen_fixture}"
        ARGS "${SA_LOADING_SCREEN_EXE}" "${loading_screen_fixture}"
        DEPENDS "${SA_LOADING_SCREEN_EXE}" FOR loading_screen_comparison)
    add_test(NAME loading_screen_executable_comparison COMMAND loading_screen_comparison
        "${loading_screen_fixture}")
endif()

# Car damage (CarDamage): CDamageManager, CDoor, CAutomobile::VehicleDamage, the fire and
# BlowUpCar, with the executable comparison of tools/prepare_car_damage_oracle.py.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarDamage.cpp)
add_executable(car_damage_behavior tests/car_damage_behavior.cpp)
target_link_libraries(car_damage_behavior PRIVATE SaGameCore)
add_test(NAME car_damage_behavior COMMAND car_damage_behavior)

set(SA_CAR_DAMAGE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the car damage comparisons")
if(SA_CAR_DAMAGE_EXE)
    set(car_damage_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_damage_oracle/fixture.txt")
    sa_add_oracle(car_damage SCRIPT tools/prepare_car_damage_oracle.py OUTPUT "${car_damage_fixture}"
        ARGS "${SA_CAR_DAMAGE_EXE}" "${car_damage_fixture}"
        DEPENDS "${SA_CAR_DAMAGE_EXE}" FOR car_damage_behavior)
    add_test(NAME car_damage_executable_comparison COMMAND car_damage_behavior "${car_damage_fixture}")
endif()

# Shooting tyres out (CarTyres): the wheel spheres of a shot's line test, CAutomobile::BurstTyre
# and a burst tyre's handling and wheel, with the executable comparison of
# tools/prepare_car_tyres_oracle.py. docs/notes/car-tyres.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarTyres.cpp)
add_executable(car_tyres_comparison tests/car_tyres_comparison.cpp)
target_link_libraries(car_tyres_comparison PRIVATE SaGameCore)
add_test(NAME car_tyres_behavior COMMAND car_tyres_comparison)
set(SA_CAR_TYRES_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the car tyres comparison")
if(SA_CAR_TYRES_EXE)
    set(car_tyres_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_tyres_oracle/fixture.txt")
    sa_add_oracle(car_tyres SCRIPT tools/prepare_car_tyres_oracle.py OUTPUT "${car_tyres_fixture}"
        ARGS "${SA_CAR_TYRES_EXE}" "${car_tyres_fixture}"
        DEPENDS "${SA_CAR_TYRES_EXE}" FOR car_tyres_comparison)
    add_test(NAME car_tyres_executable_comparison COMMAND car_tyres_comparison "${car_tyres_fixture}")
else()
    add_test(NAME car_tyres_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_CAR_TYRES_EXE is empty")
    set_tests_properties(car_tyres_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# Helicopter flight, keyboard controls and rotors, with an optional executable oracle.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/HeliPhysics.cpp
    Source/SaGameCore/Private/HeliFlyingControl.cpp Source/SaGameCore/Private/VehiclePhysicsHeli.cpp
    Source/SaGameCore/Private/HeliSearchLight.cpp)
add_executable(heli_behavior tests/heli_behavior.cpp)
target_link_libraries(heli_behavior PRIVATE SaGameCore)
add_test(NAME heli_behavior COMMAND heli_behavior)
set(SA_HELI_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for helicopter comparisons")
if(SA_HELI_EXE)
    set(heli_fixture "${CMAKE_CURRENT_BINARY_DIR}/heli_oracle/fixture.txt")
    sa_add_oracle(heli SCRIPT tools/prepare_heli_oracle.py OUTPUT "${heli_fixture}"
        ARGS "${SA_HELI_EXE}" "${heli_fixture}"
        DEPENDS "${SA_HELI_EXE}" UPSTREAM FOR heli_behavior)
    add_test(NAME heli_executable_comparison COMMAND heli_behavior "${heli_fixture}")
endif()

# Ordinary player planes, original x86 oracle optional.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/FlyingResistance.cpp
    Source/SaGameCore/Private/PlaneFlyingControl.cpp Source/SaGameCore/Private/PlanePhysics.cpp
    Source/SaGameCore/Private/PlanePhysicsWorld.cpp)
add_executable(plane_behavior tests/plane_behavior.cpp)
target_link_libraries(plane_behavior PRIVATE SaGameCore)
add_test(NAME plane_behavior COMMAND plane_behavior)
set(SA_PLANE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for plane comparisons")
if(SA_PLANE_EXE)
    set(plane_fixture "${CMAKE_CURRENT_BINARY_DIR}/plane_oracle/fixture.txt")
    sa_add_oracle(plane SCRIPT tools/prepare_plane_oracle.py OUTPUT "${plane_fixture}"
        ARGS "${SA_PLANE_EXE}" "${plane_fixture}"
        DEPENDS "${SA_PLANE_EXE}" UPSTREAM FOR plane_behavior)
    add_test(NAME plane_executable_comparison COMMAND plane_behavior "${plane_fixture}")
else()
    add_test(NAME plane_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PLANE_EXE is empty")
    set_tests_properties(plane_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

set(SA_PLANE_CONTENT "" CACHE PATH "User converted content for headless aircraft runway checks")
if(SA_PLANE_CONTENT)
    set(plane_runway "${CMAKE_CURRENT_BINARY_DIR}/plane_oracle/runway.txt")
    sa_add_oracle(plane_runway SCRIPT tools/prepare_plane_runway.py OUTPUT "${plane_runway}"
        ARGS "${SA_PLANE_CONTENT}" "${plane_runway}"
        DEPENDS "${SA_PLANE_CONTENT}/vehicles/rustler.glb" "${SA_PLANE_CONTENT}/vehicles/dodo.glb"
        FOR plane_behavior)
    add_test(NAME plane_runway_behavior COMMAND plane_behavior --runway "${plane_runway}" "${SA_PLANE_CONTENT}")
endif()

# Ped shadows (PedShadows.h, docs/notes/ped-shadows.ru.md), with an optional executable oracle.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedShadows.cpp)
add_executable(ped_alpha_comparison tests/ped_alpha_comparison.cpp)
target_link_libraries(ped_alpha_comparison PRIVATE SaGameCore)
add_test(NAME ped_alpha_behavior COMMAND ped_alpha_comparison)
set(SA_PED_ALPHA_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for ped fade and placement comparisons")
if(SA_PED_ALPHA_EXE)
    set(ped_alpha_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_alpha_oracle/fixture.txt")
    sa_add_oracle(ped_alpha SCRIPT tools/prepare_ped_alpha_oracle.py OUTPUT "${ped_alpha_fixture}"
        ARGS "${SA_PED_ALPHA_EXE}" "${ped_alpha_fixture}"
        DEPENDS "${SA_PED_ALPHA_EXE}" FOR ped_alpha_comparison)
    add_test(NAME ped_alpha_executable_comparison COMMAND ped_alpha_comparison "${ped_alpha_fixture}")
else()
    add_test(NAME ped_alpha_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_ALPHA_EXE is empty")
    set_tests_properties(ped_alpha_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
add_executable(ped_speech_comparison tests/ped_speech_comparison.cpp)
target_link_libraries(ped_speech_comparison PRIVATE SaGameCore)
add_test(NAME ped_speech_behavior COMMAND ped_speech_comparison)
set(SA_PED_SPEECH_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for ped speech comparisons")
if(SA_PED_SPEECH_EXE)
    set(ped_speech_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_speech_oracle/fixture.txt")
    sa_add_oracle(ped_speech SCRIPT tools/prepare_ped_speech_oracle.py OUTPUT "${ped_speech_fixture}"
        ARGS "${SA_PED_SPEECH_EXE}" "${ped_speech_fixture}"
        DEPENDS "${SA_PED_SPEECH_EXE}" FOR ped_speech_comparison)
    add_test(NAME ped_speech_executable_comparison COMMAND ped_speech_comparison "${ped_speech_fixture}")
else()
    add_test(NAME ped_speech_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_SPEECH_EXE is empty")
    set_tests_properties(ped_speech_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
add_executable(ped_shadows_behavior tests/ped_shadows_behavior.cpp)
target_link_libraries(ped_shadows_behavior PRIVATE SaGameCore)
add_test(NAME ped_shadows_behavior COMMAND ped_shadows_behavior)
set(SA_PED_SHADOWS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for ped shadow comparisons")
if(SA_PED_SHADOWS_EXE)
    set(ped_shadows_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_shadows_oracle/fixture.txt")
    sa_add_oracle(ped_shadows SCRIPT tools/prepare_ped_shadows_oracle.py OUTPUT "${ped_shadows_fixture}"
        ARGS "${SA_PED_SHADOWS_EXE}" "${ped_shadows_fixture}"
        DEPENDS "${SA_PED_SHADOWS_EXE}" FOR ped_shadows_behavior)
    add_test(NAME ped_shadows_executable_comparison COMMAND ped_shadows_behavior "${ped_shadows_fixture}")
else()
    add_test(NAME ped_shadows_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_SHADOWS_EXE is empty")
    set_tests_properties(ped_shadows_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# Stencil shadows of vehicles and objects (StencilShadows.h, docs/notes/stencil-shadows.ru.md),
# with an optional executable oracle over the content's COL3 shadow meshes.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/StencilShadows.cpp)
add_executable(stencil_shadows_behavior tests/stencil_shadows_behavior.cpp)
target_link_libraries(stencil_shadows_behavior PRIVATE SaGameCore)
add_test(NAME stencil_shadows_behavior COMMAND stencil_shadows_behavior)
set(SA_STENCIL_SHADOWS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for stencil shadow comparisons")
set(SA_STENCIL_SHADOWS_CONTENT "" CACHE PATH "Converted content directory with collision/*.col")
if(SA_STENCIL_SHADOWS_EXE AND SA_STENCIL_SHADOWS_CONTENT)
    set(stencil_shadows_fixture "${CMAKE_CURRENT_BINARY_DIR}/stencil_shadows_oracle/fixture.txt")
    sa_add_oracle(stencil_shadows SCRIPT tools/prepare_stencil_shadows_oracle.py OUTPUT "${stencil_shadows_fixture}"
        ARGS "${SA_STENCIL_SHADOWS_EXE}" "${SA_STENCIL_SHADOWS_CONTENT}" "${stencil_shadows_fixture}"
        DEPENDS "${SA_STENCIL_SHADOWS_EXE}" FOR stencil_shadows_behavior)
    add_test(NAME stencil_shadows_executable_comparison COMMAND stencil_shadows_behavior "${stencil_shadows_fixture}")
else()
    add_test(NAME stencil_shadows_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_STENCIL_SHADOWS_EXE is empty")
    set_tests_properties(stencil_shadows_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The "Modern" sun and its raster shadows (SunLight.h, docs/notes/sun-light.ru.md, ADR 0155): a
# deviation behind an option, not a port, so behaviour checks only.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/SunLight.cpp)
add_executable(sun_light_behavior tests/sun_light_behavior.cpp)
target_link_libraries(sun_light_behavior PRIVATE SaGameCore)
add_test(NAME sun_light_behavior COMMAND sun_light_behavior)

# Ray-traced reflections of the "Modern" graphics (Reflections.h, docs/notes/ray-tracing.ru.md
# stage 2, ADR 0184): a deviation behind an option, not a port, so behaviour checks only.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Reflections.cpp)
add_executable(reflections_behavior tests/reflections_behavior.cpp)
target_link_libraries(reflections_behavior PRIVATE SaGameCore)
add_test(NAME reflections_behavior COMMAND reflections_behavior)

# Ray-traced shadows of local lights (LocalLightShadows.h, docs/notes/ray-tracing.ru.md stage 3b,
# ADR 0197): a deviation behind an option, not a port, so behaviour checks only.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/LocalLightShadows.cpp)
add_executable(local_light_shadows_behavior tests/local_light_shadows_behavior.cpp)
target_link_libraries(local_light_shadows_behavior PRIVATE SaGameCore)
add_test(NAME local_light_shadows_behavior COMMAND local_light_shadows_behavior)
# Ray-traced GI and AO of the "Modern" graphics (GlobalIllumination.h, docs/notes/ray-tracing.ru.md
# stage 3a, ADR 0196): a deviation behind two options, not a port, so behaviour checks only.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/GlobalIllumination.cpp)
add_executable(gi_behavior tests/gi_behavior.cpp)
target_link_libraries(gi_behavior PRIVATE SaGameCore)
add_test(NAME gi_behavior COMMAND gi_behavior)

# Peds walking round cars (PedGeometry.h, PedWalkRoundCar.h, docs/notes/ped-avoidance.ru.md),
# with an optional executable oracle.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedGeometry.cpp
    Source/SaGameCore/Private/PedWalkRoundCar.cpp)
add_executable(ped_avoidance_comparison tests/ped_avoidance_comparison.cpp)
target_link_libraries(ped_avoidance_comparison PRIVATE SaGameCore)
add_test(NAME ped_avoidance_behavior COMMAND ped_avoidance_comparison)
set(SA_PED_AVOIDANCE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for ped avoidance comparisons")
if(SA_PED_AVOIDANCE_EXE)
    set(ped_avoidance_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_avoidance_oracle/fixture.txt")
    sa_add_oracle(ped_avoidance SCRIPT tools/prepare_ped_avoidance_oracle.py OUTPUT "${ped_avoidance_fixture}"
        ARGS "${SA_PED_AVOIDANCE_EXE}" "${ped_avoidance_fixture}"
        DEPENDS "${SA_PED_AVOIDANCE_EXE}" FOR ped_avoidance_comparison)
    add_test(NAME ped_avoidance_executable_comparison COMMAND ped_avoidance_comparison "${ped_avoidance_fixture}")
else()
    add_test(NAME ped_avoidance_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_AVOIDANCE_EXE is empty")
    set_tests_properties(ped_avoidance_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The heading turn of a ped that is not the player (PedHeading.h, CPed::CalculateNewVelocity, bug 320,
# docs/notes/ped-heading.ru.md), with an optional executable oracle.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedHeading.cpp)
add_executable(ped_heading_comparison tests/ped_heading_comparison.cpp)
target_link_libraries(ped_heading_comparison PRIVATE SaGameCore)
add_test(NAME ped_heading_behavior COMMAND ped_heading_comparison)
set(SA_PED_HEADING_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the ped heading comparison")
if(SA_PED_HEADING_EXE)
    set(ped_heading_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_heading_oracle/fixture.txt")
    sa_add_oracle(ped_heading SCRIPT tools/prepare_ped_heading_oracle.py OUTPUT "${ped_heading_fixture}"
        ARGS "${SA_PED_HEADING_EXE}" "${ped_heading_fixture}"
        DEPENDS "${SA_PED_HEADING_EXE}" FOR ped_heading_comparison)
    add_test(NAME ped_heading_executable_comparison COMMAND ped_heading_comparison "${ped_heading_fixture}")
else()
    add_test(NAME ped_heading_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_HEADING_EXE is empty")
    set_tests_properties(ped_heading_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# Peds getting round other peds while they wander (PedAvoidOtherPed.h, bug 247,
# docs/notes/ped-avoidance.ru.md), with an optional executable oracle.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedAvoidOtherPed.cpp)
add_executable(ped_avoid_ped_comparison tests/ped_avoid_ped_comparison.cpp)
target_link_libraries(ped_avoid_ped_comparison PRIVATE SaGameCore)
add_test(NAME ped_avoid_ped_behavior COMMAND ped_avoid_ped_comparison)
set(SA_PED_AVOID_PED_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the ped-ped avoidance comparison")
if(SA_PED_AVOID_PED_EXE)
    set(ped_avoid_ped_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_avoid_ped_oracle/fixture.txt")
    sa_add_oracle(ped_avoid_ped SCRIPT tools/prepare_ped_avoid_ped_oracle.py OUTPUT "${ped_avoid_ped_fixture}"
        ARGS "${SA_PED_AVOID_PED_EXE}" "${ped_avoid_ped_fixture}"
        DEPENDS "${SA_PED_AVOID_PED_EXE}" FOR ped_avoid_ped_comparison)
    add_test(NAME ped_avoid_ped_executable_comparison COMMAND ped_avoid_ped_comparison "${ped_avoid_ped_fixture}")
else()
    add_test(NAME ped_avoid_ped_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_AVOID_PED_EXE is empty")
    set_tests_properties(ped_avoid_ped_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# Peds walking round objects, the ped's own response to touching a car or an object, and the
# wander's blocked nodes (PedWalkRoundObject.h, bug 247, docs/notes/ped-avoidance.ru.md), with an
# optional executable oracle.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedWalkRoundObject.cpp)
add_executable(ped_walk_round_object_comparison tests/ped_walk_round_object_comparison.cpp)
target_link_libraries(ped_walk_round_object_comparison PRIVATE SaGameCore)
add_test(NAME ped_walk_round_object_behavior COMMAND ped_walk_round_object_comparison)
set(SA_PED_WALK_ROUND_OBJECT_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the walk-round-object comparison")
if(SA_PED_WALK_ROUND_OBJECT_EXE)
    set(ped_walk_round_object_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_walk_round_object_oracle/fixture.txt")
    sa_add_oracle(ped_walk_round_object SCRIPT tools/prepare_ped_walk_round_object_oracle.py
        OUTPUT "${ped_walk_round_object_fixture}"
        ARGS "${SA_PED_WALK_ROUND_OBJECT_EXE}" "${ped_walk_round_object_fixture}"
        DEPENDS "${SA_PED_WALK_ROUND_OBJECT_EXE}" tools/prepare_ped_avoidance_oracle.py
        FOR ped_walk_round_object_comparison)
    add_test(NAME ped_walk_round_object_executable_comparison
        COMMAND ped_walk_round_object_comparison "${ped_walk_round_object_fixture}")
else()
    add_test(NAME ped_walk_round_object_executable_comparison
        COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_WALK_ROUND_OBJECT_EXE is empty")
    set_tests_properties(ped_walk_round_object_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# CHud help boxes, with an optional original-executable oracle.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/HelpBox.cpp)
add_executable(help_box_behavior tests/help_box_behavior.cpp)
target_link_libraries(help_box_behavior PRIVATE SaGameCore)
add_test(NAME help_box_behavior COMMAND help_box_behavior)
set(SA_HELP_BOX_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for help box comparisons")
if(SA_HELP_BOX_EXE)
    set(help_box_fixture "${CMAKE_CURRENT_BINARY_DIR}/help_box_oracle/fixture.txt")
    sa_add_oracle(help_box SCRIPT tools/prepare_help_box_oracle.py OUTPUT "${help_box_fixture}"
        ARGS "${SA_HELP_BOX_EXE}" "${help_box_fixture}"
        DEPENDS "${SA_HELP_BOX_EXE}" UPSTREAM FOR help_box_behavior)
    add_test(NAME help_box_executable_comparison COMMAND help_box_behavior "${help_box_fixture}")
else()
    add_test(NAME help_box_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_HELP_BOX_EXE is empty")
    set_tests_properties(help_box_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# CFont layout and font buffer against the executable (tools/prepare_font_oracle.py).
add_executable(font_comparison tests/font_comparison.cpp)
target_link_libraries(font_comparison PRIVATE SaGameCore)
set(SA_FONT_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the CFont comparison")
if(SA_FONT_EXE)
    set(font_fixture "${CMAKE_CURRENT_BINARY_DIR}/font_oracle/fixture.txt")
    sa_add_oracle(font SCRIPT tools/prepare_font_oracle.py OUTPUT "${font_fixture}"
        ARGS "${SA_FONT_EXE}" "${font_fixture}"
        DEPENDS "${SA_FONT_EXE}" FOR font_comparison)
    add_test(NAME font_executable_comparison COMMAND font_comparison "${font_fixture}")
else()
    add_test(NAME font_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_FONT_EXE is empty")
endif()
set_tests_properties(font_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")

# Ped reactions to threats (PedDecision.h, PedReactions.h, docs/notes/ped-reactions.ru.md): the
# decision makers, the gun shot / gun aimed / run-over events and the flee and evasion tasks.
# The comparison runs the pure parts in the executable (tools/prepare_ped_events_oracle.py).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedDecision.cpp
    Source/SaGameCore/Private/PedReactions.cpp Source/SaGameCore/Private/PedReactionTasks.cpp)
add_executable(ped_reactions_behavior tests/ped_reactions_behavior.cpp)
target_link_libraries(ped_reactions_behavior PRIVATE SaGameCore)
add_test(NAME ped_reactions_behavior COMMAND ped_reactions_behavior)
set(SA_PED_EVENTS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the ped reactions comparison")
if(SA_PED_EVENTS_EXE)
    set(ped_events_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_events_oracle/fixture.txt")
    sa_add_oracle(ped_events SCRIPT tools/prepare_ped_events_oracle.py OUTPUT "${ped_events_fixture}"
        ARGS "${SA_PED_EVENTS_EXE}" "${ped_events_fixture}"
        DEPENDS "${SA_PED_EVENTS_EXE}" FOR ped_reactions_behavior)
    add_test(NAME ped_events_executable_comparison COMMAND ped_reactions_behavior "${ped_events_fixture}")
else()
    add_test(NAME ped_events_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_EVENTS_EXE is empty")
    set_tests_properties(ped_events_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# Ped combat (PedCombat.h, docs/notes/ped-combat.ru.md): the answer to damage from a ped and the
# melee AI of CTaskComplexKillPedOnFoot. tools/prepare_ped_combat_oracle.py runs the decision,
# the attack choice and the fighting control's timing in the executable.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedCombat.cpp Source/SaGameCore/Private/PedCombatTasks.cpp
    Source/SaGameCore/Private/PedCheats.cpp)
add_executable(ped_combat_comparison tests/ped_combat_comparison.cpp)
target_link_libraries(ped_combat_comparison PRIVATE SaGameCore)
set(SA_PED_COMBAT_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the ped combat comparison")
if(SA_PED_COMBAT_EXE)
    set(ped_combat_fixture "${CMAKE_CURRENT_BINARY_DIR}/ped_combat_oracle/fixture.txt")
    sa_add_oracle(ped_combat SCRIPT tools/prepare_ped_combat_oracle.py OUTPUT "${ped_combat_fixture}"
        ARGS "${SA_PED_COMBAT_EXE}" "${ped_combat_fixture}"
        DEPENDS "${SA_PED_COMBAT_EXE}" FOR ped_combat_comparison)
    add_test(NAME ped_combat_executable_comparison COMMAND ped_combat_comparison "${ped_combat_fixture}")
else()
    add_test(NAME ped_combat_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PED_COMBAT_EXE is empty")
    set_tests_properties(ped_combat_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
add_test(NAME ped_combat_behavior COMMAND ped_combat_comparison)

# Player melee task.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Fight.cpp Source/SaGameCore/Private/FightAudio.cpp)
add_executable(fight_behavior tests/fight_behavior.cpp)
target_link_libraries(fight_behavior PRIVATE SaGameCore)
set(SA_FIGHT_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for fight comparisons")
if(SA_FIGHT_EXE)
    set(fight_fixture "${CMAKE_CURRENT_BINARY_DIR}/fight_oracle/fixture.txt")
    sa_add_oracle(fight SCRIPT tools/prepare_fight_oracle.py OUTPUT "${fight_fixture}"
        ARGS "${SA_FIGHT_EXE}" "${fight_fixture}"
        DEPENDS "${SA_FIGHT_EXE}" FOR fight_behavior)
    add_test(NAME fight_executable_comparison COMMAND fight_behavior "${fight_fixture}")
else()
    add_test(NAME fight_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_FIGHT_EXE is empty")
    set_tests_properties(fight_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
# The player's control in the fight stance (PlayerControlFighter, 0x687530).
add_executable(fighter_behavior tests/fighter_behavior.cpp)
target_link_libraries(fighter_behavior PRIVATE SaGameCore)
add_test(NAME fighter_behavior COMMAND fighter_behavior)
if(SA_FIGHT_EXE)
    set(fighter_fixture "${CMAKE_CURRENT_BINARY_DIR}/fighter_oracle/fixture.txt")
    sa_add_oracle(fighter SCRIPT tools/prepare_fighter_oracle.py OUTPUT "${fighter_fixture}"
        ARGS "${SA_FIGHT_EXE}" "${fighter_fixture}"
        DEPENDS "${SA_FIGHT_EXE}" FOR fighter_behavior)
    add_test(NAME fighter_executable_comparison COMMAND fighter_behavior "${fighter_fixture}")
else()
    add_test(NAME fighter_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_FIGHT_EXE is empty")
    set_tests_properties(fighter_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# Explosions (Explosion): CExplosion, CWorld::TriggerExplosion and CBike::BlowUpCar, with the
# executable comparison of tools/prepare_explosion_oracle.py.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Explosion.cpp)
add_executable(explosion_behavior tests/explosion_behavior.cpp)
target_link_libraries(explosion_behavior PRIVATE SaGameCore)
add_test(NAME explosion_behavior COMMAND explosion_behavior)

set(SA_EXPLOSION_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the explosion comparisons")
if(SA_EXPLOSION_EXE)
    set(explosion_fixture "${CMAKE_CURRENT_BINARY_DIR}/explosion_oracle/fixture.txt")
    sa_add_oracle(explosion SCRIPT tools/prepare_explosion_oracle.py OUTPUT "${explosion_fixture}"
        ARGS "${SA_EXPLOSION_EXE}" "${explosion_fixture}"
        DEPENDS "${SA_EXPLOSION_EXE}" FOR explosion_behavior)
    add_test(NAME explosion_executable_comparison COMMAND explosion_behavior "${explosion_fixture}")
    set(explosion_queries_fixture "${CMAKE_CURRENT_BINARY_DIR}/explosion_queries.txt")
    sa_add_oracle(explosion_queries SCRIPT tools/prepare_explosion_queries_oracle.py
        OUTPUT "${explosion_queries_fixture}" ARGS "${SA_EXPLOSION_EXE}" "${explosion_queries_fixture}"
        DEPENDS "${SA_EXPLOSION_EXE}" tools/prepare_explosion_oracle.py FOR explosion_behavior)
    add_test(NAME explosion_queries_executable_comparison COMMAND explosion_behavior --queries "${explosion_queries_fixture}")
endif()

# Projectiles (Projectile): the thrown launch of CProjectileInfo::AddProjectile, with the
# executable comparison of tools/prepare_projectile_oracle.py.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Projectile.cpp)
add_executable(projectile_comparison tests/projectile_comparison.cpp)
target_link_libraries(projectile_comparison PRIVATE SaGameCore)
add_test(NAME projectile_behavior COMMAND projectile_comparison)

set(SA_PROJECTILE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the projectile comparison")
if(SA_PROJECTILE_EXE)
    set(projectile_fixture "${CMAKE_CURRENT_BINARY_DIR}/projectile_oracle/fixture.txt")
    sa_add_oracle(projectile SCRIPT tools/prepare_projectile_oracle.py OUTPUT "${projectile_fixture}"
        ARGS "${SA_PROJECTILE_EXE}" "${projectile_fixture}"
        DEPENDS "${SA_PROJECTILE_EXE}" FOR projectile_comparison)
    add_test(NAME projectile_executable_comparison COMMAND projectile_comparison "${projectile_fixture}")
endif()

# Fires (Fire): CFireManager, CFire, CCreepingFire and the burning ped's damage, with the
# executable comparison of tools/prepare_fire_oracle.py.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Fire.cpp)
add_executable(fire_behavior tests/fire_behavior.cpp)
target_link_libraries(fire_behavior PRIVATE SaGameCore)
add_test(NAME fire_behavior COMMAND fire_behavior)

set(SA_FIRE_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the fire comparisons")
if(SA_FIRE_EXE)
    set(fire_fixture "${CMAKE_CURRENT_BINARY_DIR}/fire_oracle/fixture.txt")
    sa_add_oracle(fire SCRIPT tools/prepare_fire_oracle.py OUTPUT "${fire_fixture}"
        ARGS "${SA_FIRE_EXE}" "${fire_fixture}"
        DEPENDS "${SA_FIRE_EXE}" FOR fire_behavior)
    add_test(NAME fire_executable_comparison COMMAND fire_behavior "${fire_fixture}")
endif()

# CTaskSimpleDuck.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Duck.cpp)
add_executable(duck_behavior tests/duck_behavior.cpp)
target_link_libraries(duck_behavior PRIVATE SaGameCore)
set(SA_DUCK_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for duck comparisons")
if(SA_DUCK_EXE)
    set(duck_fixture "${CMAKE_CURRENT_BINARY_DIR}/duck_oracle/fixture.txt")
    get_filename_component(duck_reference_dir "${SA_DUCK_EXE}" DIRECTORY)
    set(duck_reference_data)
    foreach(duck_input content/data/weapon.dat content/data/melee.dat content/anims/ped.glb content/anims/python.glb)
        if(EXISTS "${duck_reference_dir}/${duck_input}")
            list(APPEND duck_reference_data "${duck_reference_dir}/${duck_input}")
        endif()
    endforeach()
    sa_add_oracle(duck SCRIPT tools/prepare_duck_oracle.py OUTPUT "${duck_fixture}"
        ARGS "${SA_DUCK_EXE}" "${duck_fixture}"
        DEPENDS "${SA_DUCK_EXE}" ${duck_reference_data} FOR duck_behavior)
    add_test(NAME duck_executable_comparison COMMAND duck_behavior "${duck_fixture}")
else()
    add_test(NAME duck_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_DUCK_EXE is empty")
    set_tests_properties(duck_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# Player statistics (CStats).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Stats.cpp)
add_executable(stats_behavior tests/stats_behavior.cpp)
target_link_libraries(stats_behavior PRIVATE SaGameCore)
add_test(NAME stats_hunger_behavior COMMAND stats_behavior --hunger)
set(SA_STATS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for CStats comparisons")
if(SA_STATS_EXE)
    get_filename_component(stats_reference_dir "${SA_STATS_EXE}" DIRECTORY)
    set(stats_fixture "${CMAKE_CURRENT_BINARY_DIR}/stats_oracle/fixture.txt")
    sa_add_oracle(stats SCRIPT tools/prepare_stats_oracle.py OUTPUT "${stats_fixture}"
        ARGS "${SA_STATS_EXE}" "${stats_fixture}"
        DEPENDS "${SA_STATS_EXE}" "${stats_reference_dir}/content/data/ar_stats.dat"
            "${stats_reference_dir}/content/data/statdisp.dat" FOR stats_behavior)
    add_test(NAME stats_executable_comparison COMMAND stats_behavior "${stats_fixture}")
else()
    add_test(NAME stats_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_STATS_EXE is empty")
    set_tests_properties(stats_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The camera transition between modes (CameraTransition.h). cmake/CameraTransition.cmake.
include(cmake/CameraTransition.cmake)

# Thrown, area-effect and first-person weapons. cmake/WeaponEffects.cmake.
include(cmake/WeaponEffects.cmake)

add_executable(script_ped_tasks_behavior tests/script_ped_tasks_behavior.cpp)
target_link_libraries(script_ped_tasks_behavior PRIVATE SaGameCore)
add_test(NAME script_ped_tasks_behavior COMMAND script_ped_tasks_behavior)
# Headless probe of the ped's sphere contacts along a trace (docs/notes/trace-parity.ru.md).
add_executable(ped_contact_probe tools/ped_contact_probe.cpp)
target_link_libraries(ped_contact_probe PRIVATE SaGameCore)
# Headless probe of the sun corona's line of sight in the port's and the executable's collision
# (docs/notes/dawn-colours.ru.md).
add_executable(sun_los_probe tools/sun_los_probe.cpp)
target_link_libraries(sun_los_probe PRIVATE SaGameCore)

add_executable(ped_spawn_probe tools/ped_spawn_probe.cpp)
target_link_libraries(ped_spawn_probe PRIVATE SaGameCore)
include(cmake/Fx.cmake)

# The extra components of a vehicle (VehicleComponents: CVehicleModelInfo::ChooseComponent and
# ChooseSecondComponent, the choice of CreateInstance) against the executable.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/VehicleComponents.cpp)
add_executable(vehicle_components_comparison tests/vehicle_components_comparison.cpp)
target_link_libraries(vehicle_components_comparison PRIVATE SaGameCore)
add_test(NAME vehicle_components_behavior COMMAND vehicle_components_comparison)
set(SA_VEHICLE_COMPONENTS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the vehicle component comparison")
if(SA_VEHICLE_COMPONENTS_EXE)
    set(vehicle_components_fixture "${CMAKE_CURRENT_BINARY_DIR}/vehicle_components_oracle/fixture.txt")
    sa_add_oracle(vehicle_components SCRIPT tools/prepare_vehicle_components_oracle.py
        OUTPUT "${vehicle_components_fixture}"
        ARGS "${SA_VEHICLE_COMPONENTS_EXE}" "${vehicle_components_fixture}"
        DEPENDS "${SA_VEHICLE_COMPONENTS_EXE}" FOR vehicle_components_comparison)
    add_test(NAME vehicle_components_executable_comparison
        COMMAND vehicle_components_comparison "${vehicle_components_fixture}")
else()
    add_test(NAME vehicle_components_executable_comparison
        COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_VEHICLE_COMPONENTS_EXE is empty")
    set_tests_properties(vehicle_components_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
include(cmake/Blood.cmake)
include(cmake/Money.cmake)
include(cmake/Occlusion.cmake)
include(cmake/BreakObject.cmake)

include(cmake/Bodies.cmake)
include(cmake/LeaveCar.cmake)
include(cmake/CarLineUp.cmake)
include(cmake/WaitPedOutCar.cmake)

include(cmake/VehicleFx.cmake)
include(cmake/WeaponFx.cmake)
include(cmake/SniperHud.cmake)

# The coronas of the sun, the 2dfx lights and the vehicle lights (CCoronas,
# CEntity::ProcessLightsForEntity, CVehicle::DoVehicleLights): Coronas.h, EntityLights.h,
# VehicleLights.h, docs/notes/lights.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Coronas.cpp
    Source/SaGameCore/Private/EntityLights.cpp
    Source/SaGameCore/Private/VehicleLights.cpp
    Source/SaGameCore/Private/ShadowCast.cpp)
add_executable(coronas_comparison tests/coronas_comparison.cpp)
target_link_libraries(coronas_comparison PRIVATE SaGameCore)
add_test(NAME coronas_comparison_behavior COMMAND coronas_comparison)
set(SA_CORONAS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the coronas and lights comparison")
if(SA_CORONAS_EXE)
    set(coronas_fixture "${CMAKE_CURRENT_BINARY_DIR}/coronas_oracle/fixture.txt")
    sa_add_oracle(coronas SCRIPT tools/prepare_coronas_oracle.py OUTPUT "${coronas_fixture}"
        ARGS "${SA_CORONAS_EXE}" "${coronas_fixture}"
        DEPENDS "${SA_CORONAS_EXE}" FOR coronas_comparison)
    add_test(NAME coronas_executable_comparison COMMAND coronas_comparison "${coronas_fixture}")
endif()

# The traffic lights' lamps, coronas and pedestrian signs (CTrafficLights::DisplayActualLight,
# CBrightLights, CShinyTexts): TrafficLights.h, docs/notes/traffic-lights.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/TrafficLights.cpp)
add_executable(traffic_lights_comparison tests/traffic_lights_comparison.cpp)
target_link_libraries(traffic_lights_comparison PRIVATE SaGameCore)
add_test(NAME traffic_lights_behavior COMMAND traffic_lights_comparison)
set(SA_TRAFFIC_LIGHTS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the traffic lights comparison")
if(SA_TRAFFIC_LIGHTS_EXE)
    set(traffic_lights_fixture "${CMAKE_CURRENT_BINARY_DIR}/traffic_lights_oracle/fixture.txt")
    sa_add_oracle(traffic_lights SCRIPT tools/prepare_traffic_lights_oracle.py OUTPUT "${traffic_lights_fixture}"
        ARGS "${SA_TRAFFIC_LIGHTS_EXE}" "${traffic_lights_fixture}"
        DEPENDS "${SA_TRAFFIC_LIGHTS_EXE}" FOR traffic_lights_comparison)
    add_test(NAME traffic_lights_executable_comparison COMMAND traffic_lights_comparison "${traffic_lights_fixture}")
endif()

# The player's death (GameLogic): CRestart, CGameLogic's wasted path and PassTime, CMessages' big
# messages and CHud::DrawBustedWastedMessage, with the executable comparison of
# tools/prepare_player_death_oracle.py.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/GameLogic.cpp)
add_executable(player_death_comparison tests/player_death_comparison.cpp)
target_link_libraries(player_death_comparison PRIVATE SaGameCore)
add_test(NAME player_death_behavior COMMAND player_death_comparison)
set(SA_PLAYER_DEATH_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the player's death")
if(SA_PLAYER_DEATH_EXE)
    set(player_death_fixture "${CMAKE_CURRENT_BINARY_DIR}/player_death_oracle/fixture.txt")
    sa_add_oracle(player_death SCRIPT tools/prepare_player_death_oracle.py OUTPUT "${player_death_fixture}"
        ARGS "${SA_PLAYER_DEATH_EXE}" "${player_death_fixture}"
        DEPENDS "${SA_PLAYER_DEATH_EXE}" FOR player_death_comparison)
    add_test(NAME player_death_executable_comparison COMMAND player_death_comparison
        "${player_death_fixture}")
endif()

include(cmake/WeatherFx.cmake)
include(cmake/Sky.cmake)
include(cmake/PointLights.cmake)
include(cmake/ColourFilter.cmake)
include(cmake/AreaName.cmake)

# C3dMarkers and CRadar::Draw3dMarkers (Markers3d.h, docs/notes/markers.ru.md): the cylinders,
# cones and arrows of locates, blips and checkpoints. tools/prepare_markers_oracle.py runs the
# executable's PlaceMarker, Update and Render over generated cases.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Markers3d.cpp
    Source/SaGameCore/Private/MissionText.cpp
    Source/SaGameCore/Private/PedGroups.cpp
    Source/SaGameCore/Private/ScriptCommandsMissionSystems.cpp)
add_executable(markers_comparison tests/markers_comparison.cpp)
target_link_libraries(markers_comparison PRIVATE SaGameCore)
add_test(NAME markers_behavior COMMAND markers_comparison)
set(SA_MARKERS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the 3D marker comparison")
if(SA_MARKERS_EXE)
    set(markers_fixture "${CMAKE_CURRENT_BINARY_DIR}/markers_oracle/fixture.txt")
    sa_add_oracle(markers SCRIPT tools/prepare_markers_oracle.py OUTPUT "${markers_fixture}"
        ARGS "${SA_MARKERS_EXE}" "${markers_fixture}"
        DEPENDS "${SA_MARKERS_EXE}" FOR markers_comparison)
    add_test(NAME markers_executable_comparison COMMAND markers_comparison "${markers_fixture}")
else()
    add_test(NAME markers_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_MARKERS_EXE is empty")
    set_tests_properties(markers_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
add_executable(mission_systems_behavior tests/mission_systems_behavior.cpp)
target_link_libraries(mission_systems_behavior PRIVATE SaGameCore)
add_test(NAME mission_systems_behavior COMMAND mission_systems_behavior)
include(cmake/PlayerGroup.cmake)
include(cmake/ProjectileRegistry.cmake)
include(cmake/ColourOctree.cmake)
include(cmake/ScriptedTaskRecords.cmake)
include(cmake/IkBoneLifecycle.cmake)
include(cmake/PedGroupMembership.cmake)
include(cmake/PedList.cmake)
include(cmake/Accidents.cmake)
include(cmake/TagOperations.cmake)

include(cmake/Interiors.cmake)
include(cmake/CoreGeometry.cmake)
include(cmake/AudioSmoothFades.cmake)
include(cmake/PoolSlots.cmake)
include(cmake/MemoryManager.cmake)
include(cmake/ShelterAttractor.cmake)
include(cmake/VehicleAnimGroupData.cmake)
include(cmake/VehicleCheckTransmission.cmake)
include(cmake/TypedPools.cmake)
include(cmake/MatrixLinkLists.cmake)
include(cmake/BoneNodeManager.cmake)
include(cmake/EntitySeekPositions.cmake)
include(cmake/BuildingLifecycle.cmake)
include(cmake/InputDeviceState.cmake)
include(cmake/PadSupport.cmake)
include(cmake/FurnitureSubgroups.cmake)

# Clothes shops, barbers, tattoo parlours, wardrobes. cmake/ClothesShops.cmake.
include(cmake/ClothesShops.cmake)

# The jetpack (JetPack): CTaskSimpleJetPack's flight, steering, drop and audio parameters, with
# the executable comparison of tools/prepare_jetpack_oracle.py.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/JetPack.cpp)
add_executable(jetpack_comparison tests/jetpack_comparison.cpp)
target_link_libraries(jetpack_comparison PRIVATE SaGameCore)
add_test(NAME jetpack_behavior COMMAND jetpack_comparison)
set(SA_JETPACK_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the jetpack")
if(SA_JETPACK_EXE)
    set(jetpack_fixture "${CMAKE_CURRENT_BINARY_DIR}/jetpack_oracle/fixture.txt")
    sa_add_oracle(jetpack SCRIPT tools/prepare_jetpack_oracle.py OUTPUT "${jetpack_fixture}"
        ARGS "${SA_JETPACK_EXE}" "${jetpack_fixture}" UPSTREAM
        DEPENDS "${SA_JETPACK_EXE}" FOR jetpack_comparison)
    add_test(NAME jetpack_executable_comparison COMMAND jetpack_comparison "${jetpack_fixture}")
endif()

include(cmake/PedSitDown.cmake)
include(cmake/OddJobs.cmake)
include(cmake/TextureMips.cmake)
include(cmake/PedStandUp.cmake)
include(cmake/StuckCarCheck.cmake)
include(cmake/PedWaitingTasks.cmake)
include(cmake/MatrixPrimitives.cmake)
include(cmake/StatsQueries.cmake)

# New feature modules register themselves with a "# sa-feature" line instead of an include here
# (cmake/Features.cmake, tools/new_oracle.py).
include(cmake/Features.cmake)

# The data tables the core reads from the player's gta_sa.exe when the game starts (ExeTables.h,
# docs/adr/0134-exe-tables-at-runtime.ru.md). The tests that need them list themselves there;
# with SA_GAME_EXE empty they skip. Keep this last: it sets properties of tests defined above.
include(cmake/ExeTables.cmake)
