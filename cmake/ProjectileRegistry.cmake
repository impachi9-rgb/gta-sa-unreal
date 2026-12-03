target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/ProjectileRegistry.cpp)
add_executable(projectile_registry_comparison tests/projectile_registry_comparison.cpp)
target_link_libraries(projectile_registry_comparison PRIVATE SaGameCore)
set(SA_PROJECTILE_REGISTRY_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for projectile lifecycle")
if(SA_PROJECTILE_REGISTRY_EXE)
    set(registry_fixture "${CMAKE_CURRENT_BINARY_DIR}/projectile_registry_oracle/fixture.txt")
    sa_add_oracle(projectile_registry SCRIPT tools/prepare_projectile_registry_oracle.py OUTPUT "${registry_fixture}"
        ARGS "${SA_PROJECTILE_REGISTRY_EXE}" "${registry_fixture}"
        DEPENDS "${SA_PROJECTILE_REGISTRY_EXE}" FOR projectile_registry_comparison)
    add_test(NAME projectile_registry_executable_comparison COMMAND projectile_registry_comparison "${registry_fixture}")
else()
    add_test(NAME projectile_registry_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PROJECTILE_REGISTRY_EXE is empty")
    set_tests_properties(projectile_registry_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
