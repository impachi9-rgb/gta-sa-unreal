target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/ColourOctree.cpp)
add_executable(colour_octree_comparison tests/colour_octree_comparison.cpp)
target_link_libraries(colour_octree_comparison PRIVATE SaGameCore)
set(SA_COLOUR_OCTREE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for colour octree comparison")
if(SA_COLOUR_OCTREE_EXE)
    set(octree_fixture "${CMAKE_CURRENT_BINARY_DIR}/colour_octree_oracle/fixture.txt")
    sa_add_oracle(colour_octree SCRIPT tools/prepare_colour_octree_oracle.py OUTPUT "${octree_fixture}"
        ARGS "${SA_COLOUR_OCTREE_EXE}" "${octree_fixture}"
        DEPENDS "${SA_COLOUR_OCTREE_EXE}" FOR colour_octree_comparison)
    add_test(NAME colour_octree_executable_comparison COMMAND colour_octree_comparison "${octree_fixture}")
else()
    add_test(NAME colour_octree_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_COLOUR_OCTREE_EXE is empty")
    set_tests_properties(colour_octree_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
