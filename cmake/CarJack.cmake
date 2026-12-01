# Taking an occupied car: the door choice of CCarEnterExit, the slow pull-out and the response of
# the ped pulled out. docs/notes/carjack.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarJack.cpp)
add_executable(carjack_comparison tests/carjack_comparison.cpp)
target_link_libraries(carjack_comparison PRIVATE SaGameCore)
add_test(NAME carjack_behavior COMMAND carjack_comparison)
set(SA_CARJACK_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the carjack comparison")
if(SA_CARJACK_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(carjack_fixture "${CMAKE_CURRENT_BINARY_DIR}/carjack_oracle/fixture.txt")
    sa_add_oracle(carjack SCRIPT tools/prepare_carjack_oracle.py OUTPUT "${carjack_fixture}"
        ARGS "${SA_CARJACK_EXE}" "${carjack_fixture}"
        DEPENDS "${SA_CARJACK_EXE}" FOR carjack_comparison)
    add_test(NAME carjack_executable_comparison COMMAND carjack_comparison "${carjack_fixture}")
endif()
