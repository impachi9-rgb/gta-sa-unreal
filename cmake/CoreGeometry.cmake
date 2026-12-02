target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CoreGeometry.cpp)
set(SA_CORE_GEOMETRY_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for core geometry comparison")
if(SA_CORE_GEOMETRY_EXE)
    add_executable(core_geometry_comparison tests/core_geometry_comparison.cpp)
    target_link_libraries(core_geometry_comparison PRIVATE SaGameCore)
    set(geometry_fixture "${CMAKE_CURRENT_BINARY_DIR}/core_geometry.txt")
    sa_add_oracle(core_geometry SCRIPT tools/prepare_core_geometry_oracle.py
        OUTPUT "${geometry_fixture}" ARGS "${SA_CORE_GEOMETRY_EXE}" "${geometry_fixture}"
        DEPENDS "${SA_CORE_GEOMETRY_EXE}" FOR core_geometry_comparison)
    add_test(NAME core_geometry_comparison COMMAND core_geometry_comparison "${geometry_fixture}")
else()
    add_test(NAME core_geometry_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_CORE_GEOMETRY_EXE is empty")
    set_tests_properties(core_geometry_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
