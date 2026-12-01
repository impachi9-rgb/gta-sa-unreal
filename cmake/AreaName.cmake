# CPlaceName::Process, CHud::SetZoneName and CHud::DrawAreaName (AreaName.h,
# docs/notes/area-name.ru.md): the area name in the bottom right corner. Headless behaviour test.
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/AreaName.cpp)
add_executable(area_name_behavior tests/area_name_behavior.cpp)
target_link_libraries(area_name_behavior PRIVATE SaGameCore)
add_test(NAME area_name_behavior COMMAND area_name_behavior)
