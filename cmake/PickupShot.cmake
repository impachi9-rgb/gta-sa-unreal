# CPickup::SetPosn, CPickup::GetRidOfObjects and CShotInfo::GetFlameThrowerShotPosn against the
# executable (docs/notes/pickups.ru.md). Needs gta_sa.exe only, no converted content.

add_executable(pickup_shot_comparison tests/pickup_shot_comparison.cpp)
target_link_libraries(pickup_shot_comparison PRIVATE SaGameCore)
set(SA_PICKUP_SHOT_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the pickup and shot comparison")
if(SA_PICKUP_SHOT_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(pickup_shot_fixture "${CMAKE_CURRENT_BINARY_DIR}/pickup_shot_oracle/fixture.txt")
    sa_add_oracle(pickup_shot SCRIPT tools/prepare_pickup_shot_oracle.py OUTPUT "${pickup_shot_fixture}"
        ARGS "${SA_PICKUP_SHOT_EXE}" "${pickup_shot_fixture}"
        DEPENDS "${SA_PICKUP_SHOT_EXE}" FOR pickup_shot_comparison)
    add_test(NAME pickup_shot_executable_comparison COMMAND pickup_shot_comparison "${pickup_shot_fixture}")
else()
    add_test(NAME pickup_shot_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo
        "SKIP: SA_PICKUP_SHOT_EXE is empty")
    set_tests_properties(pickup_shot_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
