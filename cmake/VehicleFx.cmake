# The vehicles' particles and skidmarks (VehicleFx.h): docs/notes/vehicle-fx.ru.md. The comparison
# runs the executable's own functions in Unicorn with g_surfaceInfos loaded from the user's
# content/data beside the executable.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/VehicleFx.cpp)
add_executable(vehicle_fx_comparison tests/vehicle_fx_comparison.cpp)
target_link_libraries(vehicle_fx_comparison PRIVATE SaGameCore)
add_test(NAME vehicle_fx_behavior COMMAND vehicle_fx_comparison)

set(SA_VEHICLE_FX_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the vehicle FX comparison")
if(SA_VEHICLE_FX_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    get_filename_component(vehicle_fx_reference_dir "${SA_VEHICLE_FX_EXE}" DIRECTORY)
    set(vehicle_fx_data "${vehicle_fx_reference_dir}/content/data")
    set(vehicle_fx_fixture "${CMAKE_CURRENT_BINARY_DIR}/vehicle_fx_oracle/fixture.txt")
    sa_add_oracle(vehicle_fx SCRIPT tools/prepare_vehicle_fx_oracle.py OUTPUT "${vehicle_fx_fixture}"
        ARGS "${SA_VEHICLE_FX_EXE}" "${vehicle_fx_data}" "${vehicle_fx_fixture}"
        DEPENDS "${SA_VEHICLE_FX_EXE}" FOR vehicle_fx_comparison)
    add_test(NAME vehicle_fx_executable_comparison
        COMMAND vehicle_fx_comparison "${vehicle_fx_fixture}" "${vehicle_fx_data}")
else()
    add_test(NAME vehicle_fx_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_VEHICLE_FX_EXE is empty")
    set_tests_properties(vehicle_fx_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
