target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/VehicleCheckTransmission.cpp)
set(SA_VEHICLE_CHECK_TRANSMISSION_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for car checks and transmission")
if(SA_VEHICLE_CHECK_TRANSMISSION_EXE)
    add_executable(vehicle_check_transmission_comparison tests/vehicle_check_transmission_comparison.cpp)
    target_link_libraries(vehicle_check_transmission_comparison PRIVATE SaGameCore)
    set(vehicle_check_transmission_fixture "${CMAKE_CURRENT_BINARY_DIR}/vehicle_check_transmission.txt")
    sa_add_oracle(vehicle_check_transmission SCRIPT tools/prepare_vehicle_check_transmission_oracle.py
        OUTPUT "${vehicle_check_transmission_fixture}"
        ARGS "${SA_VEHICLE_CHECK_TRANSMISSION_EXE}" "${vehicle_check_transmission_fixture}"
        DEPENDS "${SA_VEHICLE_CHECK_TRANSMISSION_EXE}" FOR vehicle_check_transmission_comparison)
    add_test(NAME vehicle_check_transmission_comparison COMMAND vehicle_check_transmission_comparison "${vehicle_check_transmission_fixture}")
else()
    add_test(NAME vehicle_check_transmission_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_VEHICLE_CHECK_TRANSMISSION_EXE is empty")
    set_tests_properties(vehicle_check_transmission_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
