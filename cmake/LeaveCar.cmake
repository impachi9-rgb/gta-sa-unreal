# The player getting out of a moving car (LeaveCar.h): docs/notes/leave-car.ru.md. The comparison
# runs the executable's own CanPedJumpOutCar and CTaskSimpleCarWaitToSlowDown::ProcessPed in Unicorn.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/LeaveCar.cpp)
add_executable(leave_car_behavior tests/leave_car_behavior.cpp)
target_link_libraries(leave_car_behavior PRIVATE SaGameCore)
add_test(NAME leave_car_behavior COMMAND leave_car_behavior)

add_executable(leave_car_comparison tests/leave_car_comparison.cpp)
target_link_libraries(leave_car_comparison PRIVATE SaGameCore)
set(SA_LEAVE_CAR_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the leave-car comparison")
if(SA_LEAVE_CAR_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(leave_car_fixture "${CMAKE_CURRENT_BINARY_DIR}/leave_car_oracle/fixture.txt")
    sa_add_oracle(leave_car SCRIPT tools/prepare_leave_car_oracle.py OUTPUT "${leave_car_fixture}"
        ARGS "${SA_LEAVE_CAR_EXE}" "${leave_car_fixture}"
        DEPENDS "${SA_LEAVE_CAR_EXE}" FOR leave_car_comparison)
    add_test(NAME leave_car_executable_comparison COMMAND leave_car_comparison "${leave_car_fixture}")
else()
    add_test(NAME leave_car_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_LEAVE_CAR_EXE is empty")
    set_tests_properties(leave_car_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
