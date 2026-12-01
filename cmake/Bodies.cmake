# Bloody footprints (Blood.h) and shots at peds in vehicles (VehicleOccupantShot.h):
# docs/notes/blood.ru.md, docs/notes/vehicle-occupant-shot.ru.md. The comparison runs the
# executable's own functions in Unicorn.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/VehicleOccupantShot.cpp)
add_executable(bodies_behavior tests/bodies_behavior.cpp)
target_link_libraries(bodies_behavior PRIVATE SaGameCore)
add_test(NAME bodies_behavior COMMAND bodies_behavior)

add_executable(bodies_comparison tests/bodies_comparison.cpp)
target_link_libraries(bodies_comparison PRIVATE SaGameCore)
set(SA_BODIES_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the bodies comparison")
if(SA_BODIES_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(bodies_fixture "${CMAKE_CURRENT_BINARY_DIR}/bodies_oracle/fixture.txt")
    sa_add_oracle(bodies SCRIPT tools/prepare_bodies_oracle.py OUTPUT "${bodies_fixture}"
        ARGS "${SA_BODIES_EXE}" "${bodies_fixture}"
        DEPENDS "${SA_BODIES_EXE}" FOR bodies_comparison)
    add_test(NAME bodies_executable_comparison COMMAND bodies_comparison "${bodies_fixture}")
else()
    add_test(NAME bodies_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_BODIES_EXE is empty")
    set_tests_properties(bodies_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
