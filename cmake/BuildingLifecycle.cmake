target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/BuildingLifecycle.cpp)
set(SA_BUILDING_LIFECYCLE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for building lifecycle")
if(SA_BUILDING_LIFECYCLE_EXE)
    add_executable(building_lifecycle_comparison tests/building_lifecycle_comparison.cpp)
    target_link_libraries(building_lifecycle_comparison PRIVATE SaGameCore)
    set(building_fixture "${CMAKE_CURRENT_BINARY_DIR}/building_lifecycle.txt")
    sa_add_oracle(building_lifecycle SCRIPT tools/prepare_building_lifecycle_oracle.py
        OUTPUT "${building_fixture}" ARGS "${SA_BUILDING_LIFECYCLE_EXE}" "${building_fixture}"
        DEPENDS "${SA_BUILDING_LIFECYCLE_EXE}" FOR building_lifecycle_comparison)
    add_test(NAME building_lifecycle_comparison COMMAND building_lifecycle_comparison "${building_fixture}")
else()
    add_test(NAME building_lifecycle_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_BUILDING_LIFECYCLE_EXE is empty")
    set_tests_properties(building_lifecycle_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
