# sa-feature after MatrixLinkLists
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Placeable.cpp)
add_executable(placeable_behavior tests/placeable_behavior.cpp)
target_link_libraries(placeable_behavior PRIVATE SaGameCore)
add_test(NAME placeable_behavior COMMAND placeable_behavior)
add_executable(placeable_comparison tests/placeable_comparison.cpp)
target_link_libraries(placeable_comparison PRIVATE SaGameCore)
set(SA_PLACEABLE_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for CPlaceable")
if(SA_PLACEABLE_EXE)
    set(placeable_fixture "${CMAKE_CURRENT_BINARY_DIR}/placeable_oracle/fixture.txt")
    sa_add_oracle(placeable SCRIPT tools/prepare_placeable_oracle.py OUTPUT "${placeable_fixture}"
        ARGS "${SA_PLACEABLE_EXE}" "${placeable_fixture}"
        DEPENDS "${SA_PLACEABLE_EXE}" FOR placeable_comparison)
    add_test(NAME placeable_executable_comparison COMMAND placeable_comparison "${placeable_fixture}")
else()
    add_test(NAME placeable_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PLACEABLE_EXE is empty")
    set_tests_properties(placeable_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
