# The particle effects (Fx.h: FxManager_c, FxSystem_c, the emitters and the info curves):
# docs/notes/fx.ru.md. The comparison runs the executable's own loader on the user's effects.fxp
# (content/data/effects.fxp beside the executable), so both are needed.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Fx.cpp)
add_executable(fx_comparison tests/fx_comparison.cpp)
target_link_libraries(fx_comparison PRIVATE SaGameCore)
add_test(NAME fx_behavior COMMAND fx_comparison)

set(SA_FX_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the FX comparison")
if(SA_FX_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    get_filename_component(fx_reference_dir "${SA_FX_EXE}" DIRECTORY)
    set(fx_project "${fx_reference_dir}/content/data/effects.fxp")
    set(fx_fixture "${CMAKE_CURRENT_BINARY_DIR}/fx_oracle/fixture.txt")
    sa_add_oracle(fx SCRIPT tools/prepare_fx_oracle.py OUTPUT "${fx_fixture}"
        ARGS "${SA_FX_EXE}" "${fx_project}" "${fx_fixture}"
        DEPENDS "${SA_FX_EXE}" "${fx_project}" FOR fx_comparison)
    add_test(NAME fx_executable_comparison COMMAND fx_comparison "${fx_fixture}" "${fx_project}")
else()
    add_test(NAME fx_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_FX_EXE is empty")
    set_tests_properties(fx_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
