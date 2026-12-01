# Wanted level (CWanted): crimes, chaos level, stars and decay. docs/notes/wanted.ru.md.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/Wanted.cpp)
add_executable(wanted_comparison tests/wanted_comparison.cpp)
target_link_libraries(wanted_comparison PRIVATE SaGameCore)
set(SA_WANTED_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the wanted level comparison")
if(SA_WANTED_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(wanted_fixture "${CMAKE_CURRENT_BINARY_DIR}/wanted_oracle/fixture.txt")
    sa_add_oracle(wanted SCRIPT tools/prepare_wanted_oracle.py OUTPUT "${wanted_fixture}"
        ARGS "${SA_WANTED_EXE}" "${wanted_fixture}"
        DEPENDS "${SA_WANTED_EXE}" FOR wanted_comparison)
    add_test(NAME wanted_executable_comparison COMMAND wanted_comparison "${wanted_fixture}")
else()
    add_test(NAME wanted_comparison COMMAND wanted_comparison)
endif()

# The cop pursuit list, WorkOutPolicePresence, parole and CCrime::ReportCrime.
# docs/notes/police.ru.md. The same SA_WANTED_EXE drives the oracle.
add_executable(police_pursuit_comparison tests/police_pursuit_comparison.cpp)
target_link_libraries(police_pursuit_comparison PRIVATE SaGameCore)
if(SA_WANTED_EXE)
    set(police_pursuit_fixture "${CMAKE_CURRENT_BINARY_DIR}/police_pursuit_oracle/fixture.txt")
    sa_add_oracle(police_pursuit SCRIPT tools/prepare_police_pursuit_oracle.py OUTPUT "${police_pursuit_fixture}"
        ARGS "${SA_WANTED_EXE}" "${police_pursuit_fixture}"
        DEPENDS "${SA_WANTED_EXE}" FOR police_pursuit_comparison)
    add_test(NAME police_pursuit_executable_comparison COMMAND police_pursuit_comparison "${police_pursuit_fixture}")
else()
    add_test(NAME police_pursuit_comparison COMMAND police_pursuit_comparison)
endif()
