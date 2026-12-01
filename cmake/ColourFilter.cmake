# The colour filter's player lighting factor (CPostEffects::Render 0x704825..0x704D0B, bug 149):
# docs/notes/colour-survey.ru.md. The comparison runs the executable's instructions in Unicorn.

target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/ColourFilter.cpp)
add_executable(colour_filter_comparison tests/colour_filter_comparison.cpp)
target_link_libraries(colour_filter_comparison PRIVATE SaGameCore)
set(SA_COLOUR_FILTER_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the colour filter comparison")
if(SA_COLOUR_FILTER_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(colour_filter_fixture "${CMAKE_CURRENT_BINARY_DIR}/colour_filter_oracle/fixture.txt")
    sa_add_oracle(colour_filter SCRIPT tools/prepare_colour_filter_oracle.py OUTPUT "${colour_filter_fixture}"
        ARGS "${SA_COLOUR_FILTER_EXE}" "${colour_filter_fixture}"
        DEPENDS "${SA_COLOUR_FILTER_EXE}" FOR colour_filter_comparison)
    add_test(NAME colour_filter_executable_comparison COMMAND colour_filter_comparison "${colour_filter_fixture}")
else()
    add_test(NAME colour_filter_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_COLOUR_FILTER_EXE is empty")
    set_tests_properties(colour_filter_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
