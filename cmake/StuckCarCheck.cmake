target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/StuckCarCheck.cpp)
set(SA_STUCK_CAR_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for stuck-car checks and warp decisions")
if(SA_STUCK_CAR_EXE)
    add_executable(stuck_car_comparison tests/stuck_car_comparison.cpp)
    target_link_libraries(stuck_car_comparison PRIVATE SaGameCore)
    set(stuck_car_fixture "${CMAKE_CURRENT_BINARY_DIR}/stuck_car_oracle.txt")
    sa_add_oracle(stuck_car SCRIPT tools/prepare_stuck_car_oracle.py OUTPUT "${stuck_car_fixture}"
        ARGS "${SA_STUCK_CAR_EXE}" "${stuck_car_fixture}"
        DEPENDS "${SA_STUCK_CAR_EXE}" FOR stuck_car_comparison)
    add_test(NAME stuck_car_executable_comparison COMMAND stuck_car_comparison "${stuck_car_fixture}")
else()
    add_test(NAME stuck_car_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_STUCK_CAR_EXE is empty")
    set_tests_properties(stuck_car_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
