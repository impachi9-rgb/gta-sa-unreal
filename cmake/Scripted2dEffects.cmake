target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Scripted2dEffects.cpp)
set(SA_SCRIPTED_2D_EFFECTS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for scripted 2D effects")
if(SA_SCRIPTED_2D_EFFECTS_EXE)
    add_executable(scripted_2d_effects_comparison tests/scripted_2d_effects_comparison.cpp)
    target_link_libraries(scripted_2d_effects_comparison PRIVATE SaGameCore)
    set(scripted_effects_fixture "${CMAKE_CURRENT_BINARY_DIR}/scripted_2d_effects.txt")
    sa_add_oracle(scripted_2d_effects SCRIPT tools/prepare_scripted_2d_effects_oracle.py
        OUTPUT "${scripted_effects_fixture}"
        ARGS "${SA_SCRIPTED_2D_EFFECTS_EXE}" "${scripted_effects_fixture}"
        DEPENDS "${SA_SCRIPTED_2D_EFFECTS_EXE}" FOR scripted_2d_effects_comparison)
    add_test(NAME scripted_2d_effects_comparison COMMAND scripted_2d_effects_comparison "${scripted_effects_fixture}")
else()
    add_test(NAME scripted_2d_effects_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_SCRIPTED_2D_EFFECTS_EXE is empty")
    set_tests_properties(scripted_2d_effects_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
