# sa-feature after PedSitDown PedStandUp ShelterAttractor PedWaitingTasks
# The use of seat, step and shelter attractors (docs/notes/ped-attractor-use.ru.md).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/PedAttractorUse.cpp)
add_executable(ped_attractor_use_behavior tests/ped_attractor_use_behavior.cpp)
target_link_libraries(ped_attractor_use_behavior PRIVATE SaGameCore)
add_test(NAME ped_attractor_use_behavior COMMAND ped_attractor_use_behavior)
