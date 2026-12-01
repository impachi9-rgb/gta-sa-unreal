# Shops, script menus and save points (CShopping, CMenuSystem and their script commands).
# docs/notes/shops.ru.md. SA_SHOPS_EXE (gta_sa.exe 1.0 US) and SA_SHOPS_DATA (the player's
# data/shopping.dat) run tools/prepare_shops_oracle.py; without them only the behaviour runs.
set(SA_SHOPS_EXE "" CACHE FILEPATH "gta_sa.exe 1.0 US for the shops oracle")
set(SA_SHOPS_DATA "" CACHE FILEPATH "data/shopping.dat of the player's content for the shops oracle")
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/MenuSystem.cpp Source/SaGameCore/Private/Shopping.cpp
    Source/SaGameCore/Private/ScriptCommandsShops.cpp)
add_executable(shops_behavior tests/shops_behavior.cpp)
target_link_libraries(shops_behavior PRIVATE SaGameCore)
add_test(NAME shops_behavior COMMAND shops_behavior)
if(SA_SHOPS_EXE AND SA_SHOPS_DATA)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(shops_fixture "${CMAKE_CURRENT_BINARY_DIR}/shops_oracle/fixture.txt")
    sa_add_oracle(shops SCRIPT tools/prepare_shops_oracle.py OUTPUT "${shops_fixture}"
        ARGS "${SA_SHOPS_EXE}" "${SA_SHOPS_DATA}" "${shops_fixture}"
        DEPENDS "${SA_SHOPS_EXE}" "${SA_SHOPS_DATA}" FOR shops_behavior)
    add_test(NAME shops_executable_comparison COMMAND shops_behavior "${SA_SHOPS_DATA}" "${shops_fixture}")
endif()
