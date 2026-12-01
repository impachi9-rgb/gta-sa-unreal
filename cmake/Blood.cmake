# Blood (Blood.h: Fx_c::AddBlood, CShadows' permanent and static shadows, CTaskSimpleDead's pool):
# docs/notes/blood.ru.md. The comparison runs the executable's own functions in Unicorn.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Blood.cpp)
add_executable(blood_behavior tests/blood_behavior.cpp)
target_link_libraries(blood_behavior PRIVATE SaGameCore)
add_test(NAME blood_behavior COMMAND blood_behavior)

add_executable(blood_comparison tests/blood_comparison.cpp)
target_link_libraries(blood_comparison PRIVATE SaGameCore)
set(SA_BLOOD_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the blood comparison")
if(SA_BLOOD_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(blood_fixture "${CMAKE_CURRENT_BINARY_DIR}/blood_oracle/fixture.txt")
    sa_add_oracle(blood SCRIPT tools/prepare_blood_oracle.py OUTPUT "${blood_fixture}"
        ARGS "${SA_BLOOD_EXE}" "${blood_fixture}"
        DEPENDS "${SA_BLOOD_EXE}" FOR blood_comparison)
    add_test(NAME blood_executable_comparison COMMAND blood_comparison "${blood_fixture}")
else()
    add_test(NAME blood_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_BLOOD_EXE is empty")
    set_tests_properties(blood_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
