target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/FurnitureSubgroups.cpp)
set(SA_FURNITURE_SUBGROUPS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for furniture subgroups")
if(SA_FURNITURE_SUBGROUPS_EXE)
    add_executable(furniture_subgroups_comparison tests/furniture_subgroups_comparison.cpp)
    target_link_libraries(furniture_subgroups_comparison PRIVATE SaGameCore)
    set(furniture_subgroups_fixture "${CMAKE_CURRENT_BINARY_DIR}/furniture_subgroups.txt")
    sa_add_oracle(furniture_subgroups SCRIPT tools/prepare_furniture_subgroups_oracle.py
        OUTPUT "${furniture_subgroups_fixture}"
        ARGS "${SA_FURNITURE_SUBGROUPS_EXE}" "${furniture_subgroups_fixture}"
        DEPENDS "${SA_FURNITURE_SUBGROUPS_EXE}" FOR furniture_subgroups_comparison)
    add_test(NAME furniture_subgroups_comparison COMMAND furniture_subgroups_comparison "${furniture_subgroups_fixture}")
else()
    add_test(NAME furniture_subgroups_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_FURNITURE_SUBGROUPS_EXE is empty")
    set_tests_properties(furniture_subgroups_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
