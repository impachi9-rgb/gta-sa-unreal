target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/VehicleAnimGroupData.cpp)
set(SA_VEHICLE_ANIM_GROUP_DATA_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for vehicle animation groups")
if(SA_VEHICLE_ANIM_GROUP_DATA_EXE)
    add_executable(vehicle_anim_group_data_comparison tests/vehicle_anim_group_data_comparison.cpp)
    target_link_libraries(vehicle_anim_group_data_comparison PRIVATE SaGameCore)
    set(vehicle_anim_group_data_fixture "${CMAKE_CURRENT_BINARY_DIR}/vehicle_anim_group_data.txt")
    sa_add_oracle(vehicle_anim_group_data SCRIPT tools/prepare_vehicle_anim_group_data_oracle.py
        OUTPUT "${vehicle_anim_group_data_fixture}"
        ARGS "${SA_VEHICLE_ANIM_GROUP_DATA_EXE}" "${vehicle_anim_group_data_fixture}"
        DEPENDS "${SA_VEHICLE_ANIM_GROUP_DATA_EXE}" FOR vehicle_anim_group_data_comparison)
    add_test(NAME vehicle_anim_group_data_comparison COMMAND vehicle_anim_group_data_comparison "${vehicle_anim_group_data_fixture}")
else()
    add_test(NAME vehicle_anim_group_data_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_VEHICLE_ANIM_GROUP_DATA_EXE is empty")
    set_tests_properties(vehicle_anim_group_data_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
