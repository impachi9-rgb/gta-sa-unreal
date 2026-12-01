# The vehicle odd jobs (taxi, paramedic, firefighter, vigilante: missions TAXIODD, AMBULAN,
# FIRETRU, COPCAR of main.scm): the commands they reach, CUserDisplay::OnscnTimer, the script
# fires of CFireManager (Fire.cpp), and a headless drive of each job with the user's main.scm.
# docs/notes/odd-jobs.ru.md.

target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/OnscreenTimer.cpp
    Source/SaGameCore/Private/ScriptWorldOddJobs.cpp
    Source/SaGameCore/Private/ScriptCommandsOddJobs.cpp)
add_executable(odd_jobs_behavior tests/odd_jobs_behavior.cpp)
target_link_libraries(odd_jobs_behavior PRIVATE SaGameCore)
add_test(NAME odd_jobs_behavior COMMAND odd_jobs_behavior)

# odd_jobs_drive <content dir> <job>: the job launched as the 2 key does it, played by a test
# driver that answers like the game (docs/notes/odd-jobs.ru.md says what it fakes).
add_executable(odd_jobs_drive tests/odd_jobs_drive.cpp)
target_link_libraries(odd_jobs_drive PRIVATE SaGameCore)
if(SA_SCRIPT_CONTENT)
    foreach(job taxi ambulance firetruck copcar)
        add_test(NAME odd_jobs_drive_${job} COMMAND odd_jobs_drive "${SA_SCRIPT_CONTENT}" ${job})
    endforeach()
endif()

# The oracle: GetATanOfXY, COnscreenTimerEntry::Process and StartScriptFire of the executable in
# Unicorn (tools/prepare_odd_jobs_oracle.py), compared bit for bit.
add_executable(odd_jobs_comparison tests/odd_jobs_comparison.cpp)
target_link_libraries(odd_jobs_comparison PRIVATE SaGameCore)
set(SA_ODD_JOBS_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the odd jobs comparison")
if(SA_ODD_JOBS_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(odd_jobs_fixture "${CMAKE_CURRENT_BINARY_DIR}/odd_jobs_oracle/fixture.txt")
    sa_add_oracle(odd_jobs SCRIPT tools/prepare_odd_jobs_oracle.py OUTPUT "${odd_jobs_fixture}"
        ARGS "${SA_ODD_JOBS_EXE}" "${odd_jobs_fixture}"
        DEPENDS "${SA_ODD_JOBS_EXE}" FOR odd_jobs_comparison)
    add_test(NAME odd_jobs_executable_comparison COMMAND odd_jobs_comparison "${odd_jobs_fixture}")
else()
    add_test(NAME odd_jobs_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_ODD_JOBS_EXE is empty")
    set_tests_properties(odd_jobs_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
