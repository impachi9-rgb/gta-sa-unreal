target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/AudioSmoothFades.cpp)
add_executable(audio_smooth_fades_comparison tests/audio_smooth_fades_comparison.cpp)
target_link_libraries(audio_smooth_fades_comparison PRIVATE SaGameCore)
set(SA_AUDIO_SMOOTH_FADES_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for smooth audio fades")
if(SA_AUDIO_SMOOTH_FADES_EXE)
    set(fade_fixture "${CMAKE_CURRENT_BINARY_DIR}/audio_smooth_fades_oracle/fixture.txt")
    sa_add_oracle(audio_smooth_fades SCRIPT tools/prepare_audio_smooth_fades_oracle.py OUTPUT "${fade_fixture}"
        ARGS "${SA_AUDIO_SMOOTH_FADES_EXE}" "${fade_fixture}"
        DEPENDS "${SA_AUDIO_SMOOTH_FADES_EXE}" FOR audio_smooth_fades_comparison)
    add_test(NAME audio_smooth_fades_executable_comparison COMMAND audio_smooth_fades_comparison "${fade_fixture}")
else()
    add_test(NAME audio_smooth_fades_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_AUDIO_SMOOTH_FADES_EXE is empty")
    set_tests_properties(audio_smooth_fades_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
