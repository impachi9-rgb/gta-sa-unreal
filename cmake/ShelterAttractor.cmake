target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/ShelterAttractor.cpp)
set(SA_SHELTER_ATTRACTOR_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for shelter attractors")
if(SA_SHELTER_ATTRACTOR_EXE)
    add_executable(shelter_attractor_comparison tests/shelter_attractor_comparison.cpp)
    target_link_libraries(shelter_attractor_comparison PRIVATE SaGameCore)
    set(shelter_attractor_fixture "${CMAKE_CURRENT_BINARY_DIR}/shelter_attractor.txt")
    sa_add_oracle(shelter_attractor SCRIPT tools/prepare_shelter_attractor_oracle.py
        OUTPUT "${shelter_attractor_fixture}"
        ARGS "${SA_SHELTER_ATTRACTOR_EXE}" "${shelter_attractor_fixture}"
        DEPENDS "${SA_SHELTER_ATTRACTOR_EXE}" FOR shelter_attractor_comparison)
    add_test(NAME shelter_attractor_comparison COMMAND shelter_attractor_comparison "${shelter_attractor_fixture}")
else()
    add_test(NAME shelter_attractor_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_SHELTER_ATTRACTOR_EXE is empty")
    set_tests_properties(shelter_attractor_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
