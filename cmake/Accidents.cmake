target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/AccidentManager.cpp Source/SaGameCore/Private/Bridge.cpp)
add_executable(accidents_comparison tests/accidents_comparison.cpp)
target_link_libraries(accidents_comparison PRIVATE SaGameCore)
set(SA_ACCIDENTS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for accidents, panel reset and PC bridge")
if(SA_ACCIDENTS_EXE)
    set(accidents_fixture "${CMAKE_CURRENT_BINARY_DIR}/accidents_oracle/fixture.txt")
    sa_add_oracle(accidents SCRIPT tools/prepare_accidents_oracle.py OUTPUT "${accidents_fixture}"
        ARGS "${SA_ACCIDENTS_EXE}" "${accidents_fixture}"
        DEPENDS "${SA_ACCIDENTS_EXE}" FOR accidents_comparison)
    add_test(NAME accidents_executable_comparison COMMAND accidents_comparison "${accidents_fixture}")
else()
    add_test(NAME accidents_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_ACCIDENTS_EXE is empty")
    set_tests_properties(accidents_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
