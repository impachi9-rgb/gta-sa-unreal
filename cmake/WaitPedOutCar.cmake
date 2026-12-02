target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/WaitPedOutCar.cpp)
set(SA_WAIT_PED_OUT_CAR_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for waiting on another ped's car exit")
if(SA_WAIT_PED_OUT_CAR_EXE)
    add_executable(wait_ped_out_car_comparison tests/wait_ped_out_car_comparison.cpp)
    target_link_libraries(wait_ped_out_car_comparison PRIVATE SaGameCore)
    set(wait_ped_fixture "${CMAKE_CURRENT_BINARY_DIR}/wait_ped_out_car.txt")
    sa_add_oracle(wait_ped_out_car SCRIPT tools/prepare_wait_ped_out_car_oracle.py
        OUTPUT "${wait_ped_fixture}" ARGS "${SA_WAIT_PED_OUT_CAR_EXE}" "${wait_ped_fixture}"
        DEPENDS "${SA_WAIT_PED_OUT_CAR_EXE}" FOR wait_ped_out_car_comparison)
    add_test(NAME wait_ped_out_car_comparison COMMAND wait_ped_out_car_comparison "${wait_ped_fixture}")
else()
    add_test(NAME wait_ped_out_car_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_WAIT_PED_OUT_CAR_EXE is empty")
    set_tests_properties(wait_ped_out_car_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
