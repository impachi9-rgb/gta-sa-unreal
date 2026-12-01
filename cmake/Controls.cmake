# The player's controls: CControllerConfigManager's action table, the keyboard and mouse as the
# controller state, CPad::Update and the CPad queries. docs/notes/controls.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/ControllerConfig.cpp
    Source/SaGameCore/Private/PadQueries.cpp)
add_executable(controls_comparison tests/controls_comparison.cpp)
target_link_libraries(controls_comparison PRIVATE SaGameCore)
add_test(NAME controls_behavior COMMAND controls_comparison)
set(SA_CONTROLS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the controls comparison")
if(SA_CONTROLS_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(controls_fixture "${CMAKE_CURRENT_BINARY_DIR}/controls_oracle/fixture.txt")
    sa_add_oracle(controls SCRIPT tools/prepare_controls_oracle.py OUTPUT "${controls_fixture}"
        ARGS "${SA_CONTROLS_EXE}" "${controls_fixture}"
        DEPENDS "${SA_CONTROLS_EXE}" FOR controls_comparison)
    add_test(NAME controls_executable_comparison COMMAND controls_comparison "${controls_fixture}")
endif()
# Bug 97: the settings readers against the player's real files (SA_SETTINGS_FILES, a list; none
# given: only the synthetic, truncated and garbage files), every truncation and corruption of them.
# SA_SANITIZE_SETTINGS builds this test and the core it links with AddressSanitizer (MSVC/clang).
set(SA_SETTINGS_FILES "" CACHE STRING "gta_sa.set / sa_unreal.set files for settings_file_robustness (;-list)")
option(SA_SANITIZE_SETTINGS "Build settings_file_robustness with AddressSanitizer" OFF)
add_executable(settings_file_robustness tests/settings_file_robustness.cpp)
target_link_libraries(settings_file_robustness PRIVATE SaGameCore)
if(SA_SANITIZE_SETTINGS)
    if(MSVC)
        target_compile_options(SaGameCore PRIVATE /fsanitize=address /Zi)
        target_compile_options(settings_file_robustness PRIVATE /fsanitize=address /Zi)
    else()
        target_compile_options(SaGameCore PRIVATE -fsanitize=address)
        target_compile_options(settings_file_robustness PRIVATE -fsanitize=address)
        target_link_options(settings_file_robustness PRIVATE -fsanitize=address)
    endif()
endif()
add_test(NAME settings_file_robustness COMMAND settings_file_robustness ${SA_SETTINGS_FILES})
