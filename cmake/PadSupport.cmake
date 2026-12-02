target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PadSupport.cpp)
set(SA_PAD_SUPPORT_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for pad history and feedback")
if(SA_PAD_SUPPORT_EXE)
    add_executable(pad_support_comparison tests/pad_support_comparison.cpp)
    target_link_libraries(pad_support_comparison PRIVATE SaGameCore)
    set(pad_support_fixture "${CMAKE_CURRENT_BINARY_DIR}/pad_support.txt")
    sa_add_oracle(pad_support SCRIPT tools/prepare_pad_support_oracle.py
        OUTPUT "${pad_support_fixture}" ARGS "${SA_PAD_SUPPORT_EXE}" "${pad_support_fixture}"
        DEPENDS "${SA_PAD_SUPPORT_EXE}" FOR pad_support_comparison)
    add_test(NAME pad_support_comparison COMMAND pad_support_comparison "${pad_support_fixture}")
else()
    add_test(NAME pad_support_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PAD_SUPPORT_EXE is empty")
    set_tests_properties(pad_support_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
