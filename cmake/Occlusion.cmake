# COcclusion (occl boxes of the map IPLs, docs/notes/occlusion.ru.md): AddOne, LoadOcclusionVolume,
# ProcessBeforeRendering, IsEntityOccluded and IsPositionOccluded against the executable in Unicorn.
# SA_OCCLUSION_CONTENT (optional) gives the converted content whose occl lines the load part reads;
# without it the load part generates lines.

add_executable(occlusion_comparison tests/occlusion_comparison.cpp)
target_link_libraries(occlusion_comparison PRIVATE SaGameCore)
set(SA_OCCLUSION_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the occlusion comparison")
set(SA_OCCLUSION_CONTENT "" CACHE PATH "Local converted content directory (maps) for the occlusion comparison")
if(SA_OCCLUSION_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(occlusion_fixture "${CMAKE_CURRENT_BINARY_DIR}/occlusion_oracle/fixture.txt")
    set(occlusion_args "${SA_OCCLUSION_EXE}" "${occlusion_fixture}")
    set(occlusion_depends "${SA_OCCLUSION_EXE}")
    if(SA_OCCLUSION_CONTENT)
        list(APPEND occlusion_args --content "${SA_OCCLUSION_CONTENT}")
        foreach(ipl occluSF occluveg occluLA occluint)
            list(APPEND occlusion_depends "${SA_OCCLUSION_CONTENT}/maps/${ipl}.ipl")
        endforeach()
        list(APPEND occlusion_depends "${SA_OCCLUSION_CONTENT}/maps/gta.dat")
    endif()
    sa_add_oracle(occlusion SCRIPT tools/prepare_occlusion_oracle.py OUTPUT "${occlusion_fixture}"
        ARGS ${occlusion_args} DEPENDS ${occlusion_depends} FOR occlusion_comparison)
    add_test(NAME occlusion_executable_comparison COMMAND occlusion_comparison "${occlusion_fixture}")
else()
    add_test(NAME occlusion_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_OCCLUSION_EXE is empty")
    set_tests_properties(occlusion_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
