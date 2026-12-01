# The vehicle follow camera CCam::Process_FollowCar_SA for every camera type (cars, bikes,
# helicopters, planes, boats, RC models). docs/notes/aircraft.ru.md.
add_executable(follow_car_comparison tests/follow_car_comparison.cpp)
target_link_libraries(follow_car_comparison PRIVATE SaGameCore)
add_test(NAME follow_car_behavior COMMAND follow_car_comparison)
set(SA_FOLLOW_CAR_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the vehicle follow camera comparison")
if(SA_FOLLOW_CAR_EXE)
    set(follow_car_fixture "${CMAKE_CURRENT_BINARY_DIR}/follow_car_oracle/fixture.txt")
    sa_add_oracle(follow_car SCRIPT tools/prepare_follow_car_oracle.py OUTPUT "${follow_car_fixture}"
        ARGS "${SA_FOLLOW_CAR_EXE}" "${follow_car_fixture}"
        DEPENDS "${SA_FOLLOW_CAR_EXE}" FOR follow_car_comparison)
    add_test(NAME follow_car_executable_comparison COMMAND follow_car_comparison "${follow_car_fixture}")
endif()
