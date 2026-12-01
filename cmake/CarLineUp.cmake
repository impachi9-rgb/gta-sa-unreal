# The ped lined up at a car door while it gets in or out (CTaskUtilityLineUpPedWithCar) and the crawl
# out of an upside-down car (CarLineUp.h): docs/notes/car-line-up.ru.md. The comparison runs the
# executable's own ProcessPed, IsCarUpsideDown and CTaskSimpleCarGetOut::ComputeAnimID in Unicorn.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarLineUp.cpp)
add_executable(car_line_up_behavior tests/car_line_up_behavior.cpp)
target_link_libraries(car_line_up_behavior PRIVATE SaGameCore)
add_test(NAME car_line_up_behavior COMMAND car_line_up_behavior)

add_executable(car_line_up_comparison tests/car_line_up_comparison.cpp)
target_link_libraries(car_line_up_comparison PRIVATE SaGameCore)
set(SA_CAR_LINE_UP_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the car line-up comparison")
if(SA_CAR_LINE_UP_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(car_line_up_fixture "${CMAKE_CURRENT_BINARY_DIR}/car_line_up_oracle/fixture.txt")
    sa_add_oracle(car_line_up SCRIPT tools/prepare_car_line_up_oracle.py OUTPUT "${car_line_up_fixture}"
        ARGS "${SA_CAR_LINE_UP_EXE}" "${car_line_up_fixture}"
        DEPENDS "${SA_CAR_LINE_UP_EXE}" FOR car_line_up_comparison)
    add_test(NAME car_line_up_executable_comparison COMMAND car_line_up_comparison "${car_line_up_fixture}")
else()
    add_test(NAME car_line_up_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_CAR_LINE_UP_EXE is empty")
    set_tests_properties(car_line_up_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
