# Money roll-up (Hud.h StepDisplayMoney / ClampPlayerMoney, CPlayerInfo::Process 0x56F8D0, bug 89):
# docs/notes/money.ru.md. The comparison runs the executable's instructions in Unicorn.

add_executable(money_comparison tests/money_comparison.cpp)
target_link_libraries(money_comparison PRIVATE SaGameCore)
set(SA_MONEY_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the money comparison")
if(SA_MONEY_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(money_fixture "${CMAKE_CURRENT_BINARY_DIR}/money_oracle/fixture.txt")
    sa_add_oracle(money SCRIPT tools/prepare_money_oracle.py OUTPUT "${money_fixture}"
        ARGS "${SA_MONEY_EXE}" "${money_fixture}"
        DEPENDS "${SA_MONEY_EXE}" FOR money_comparison)
    add_test(NAME money_executable_comparison COMMAND money_comparison "${money_fixture}")
else()
    add_test(NAME money_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_MONEY_EXE is empty")
    set_tests_properties(money_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
