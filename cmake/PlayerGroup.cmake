# The player's gang (PlayerGroup.h, docs/notes/player-group.ru.md): recruiting, the follow and
# wait orders, the follower's formation, the passengers of the leader's car and the attack
# order. tools/prepare_player_group_oracle.py runs the executable's CalculateOffsetPosition,
# FindPedToAttack, ProcessGroupBehaviour and MakeThisPedJoinOurGroup over generated cases.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PlayerGroup.cpp)
add_executable(player_group_comparison tests/player_group_comparison.cpp)
target_link_libraries(player_group_comparison PRIVATE SaGameCore)
add_test(NAME player_group_behavior COMMAND player_group_comparison)
set(SA_PLAYER_GROUP_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the player group comparison")
if(SA_PLAYER_GROUP_EXE)
    set(player_group_fixture "${CMAKE_CURRENT_BINARY_DIR}/player_group_oracle/fixture.txt")
    sa_add_oracle(player_group SCRIPT tools/prepare_player_group_oracle.py OUTPUT "${player_group_fixture}"
        ARGS "${SA_PLAYER_GROUP_EXE}" "${player_group_fixture}"
        DEPENDS "${SA_PLAYER_GROUP_EXE}" FOR player_group_comparison)
    add_test(NAME player_group_executable_comparison COMMAND player_group_comparison "${player_group_fixture}")
else()
    add_test(NAME player_group_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PLAYER_GROUP_EXE is empty")
    set_tests_properties(player_group_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
