target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/EntitySeekPositions.cpp)
set(SA_ENTITY_SEEK_POSITIONS_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for entity seek positions")
if(SA_ENTITY_SEEK_POSITIONS_EXE)
    add_executable(entity_seek_positions_comparison tests/entity_seek_positions_comparison.cpp)
    target_link_libraries(entity_seek_positions_comparison PRIVATE SaGameCore)
    set(entity_seek_positions_fixture "${CMAKE_CURRENT_BINARY_DIR}/entity_seek_positions.txt")
    sa_add_oracle(entity_seek_positions SCRIPT tools/prepare_entity_seek_positions_oracle.py
        OUTPUT "${entity_seek_positions_fixture}"
        ARGS "${SA_ENTITY_SEEK_POSITIONS_EXE}" "${entity_seek_positions_fixture}"
        DEPENDS "${SA_ENTITY_SEEK_POSITIONS_EXE}" FOR entity_seek_positions_comparison)
    add_test(NAME entity_seek_positions_comparison COMMAND entity_seek_positions_comparison "${entity_seek_positions_fixture}")
else()
    add_test(NAME entity_seek_positions_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_ENTITY_SEEK_POSITIONS_EXE is empty")
    set_tests_properties(entity_seek_positions_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
