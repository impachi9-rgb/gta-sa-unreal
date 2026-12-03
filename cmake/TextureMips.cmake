# CPU mip chains of the host's run-time textures (TextureMips.h, ADR 0031, docs/notes/texture-mips.ru.md).
# Not a port of the executable: a behaviour test, no oracle.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/TextureMips.cpp)
add_executable(texture_mips_behavior tests/texture_mips_behavior.cpp)
target_link_libraries(texture_mips_behavior PRIVATE SaGameCore)
add_test(NAME texture_mips_behavior COMMAND texture_mips_behavior)
