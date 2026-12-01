# P8 audio: the player's SFX packs and streams, CAEAudioHardware as a software mixer, the sound
# manager, audio entities and the radio. Data checks run when SA_AUDIO_GAME_DIR names a game folder.
target_sources(SaGameCore PRIVATE
    Source/SaGameCore/Private/AudioData.cpp
    Source/SaGameCore/Private/AudioDecoder.cpp
    Source/SaGameCore/Private/AudioHardware.cpp
    Source/SaGameCore/Private/AudioSoundManager.cpp
    Source/SaGameCore/Private/AudioEntities.cpp
    Source/SaGameCore/Private/AudioAreaWeapon.cpp
    Source/SaGameCore/Private/AudioJackExplosion.cpp
    Source/SaGameCore/Private/AudioVehiclePedHit.cpp
    Source/SaGameCore/Private/AudioCollision.cpp
    Source/SaGameCore/Private/AudioBicycle.cpp
    Source/SaGameCore/Private/AudioRadio.cpp
    Source/SaGameCore/Private/AudioUserTracks.cpp
    Source/SaGameCore/Private/HudRadio.cpp
    Source/SaGameCore/Private/AudioEngine.cpp
    Source/SaGameCore/Private/AudioVehicle.cpp
    Source/SaGameCore/Private/AudioVehicleSkid.cpp
    Source/SaGameCore/Private/AudioCutscene.cpp
    Source/SaGameCore/Private/AudioSpeech.cpp
    Source/SaGameCore/Private/AudioWeather.cpp)
set(SA_AUDIO_GAME_DIR "" CACHE PATH "Player's GTA SA folder for the audio data checks (read only)")
add_executable(audio_behavior tests/audio_behavior.cpp)
target_link_libraries(audio_behavior PRIVATE SaGameCore)
add_test(NAME audio_behavior COMMAND audio_behavior)
if(SA_AUDIO_GAME_DIR)
    add_test(NAME audio_game_data COMMAND audio_behavior "${SA_AUDIO_GAME_DIR}")
endif()
add_executable(radio_user_tracks_behavior tests/radio_user_tracks_behavior.cpp)
target_link_libraries(radio_user_tracks_behavior PRIVATE SaGameCore)
add_test(NAME radio_user_tracks_behavior COMMAND radio_user_tracks_behavior)
add_executable(audio_engine_behavior tests/audio_engine_behavior.cpp)
target_link_libraries(audio_engine_behavior PRIVATE SaGameCore)
add_test(NAME audio_engine_behavior COMMAND audio_engine_behavior)
if(SA_AUDIO_GAME_DIR)
    add_test(NAME audio_engine_game_data COMMAND audio_engine_behavior "${SA_AUDIO_GAME_DIR}")
endif()
add_executable(audio_speech_behavior tests/audio_speech_behavior.cpp)
target_link_libraries(audio_speech_behavior PRIVATE SaGameCore)
add_test(NAME audio_speech_behavior COMMAND audio_speech_behavior)
if(SA_AUDIO_GAME_DIR)
    add_test(NAME audio_speech_game_data COMMAND audio_speech_behavior "${SA_AUDIO_GAME_DIR}")
endif()
add_executable(audio_weather_behavior tests/audio_weather_behavior.cpp)
target_link_libraries(audio_weather_behavior PRIVATE SaGameCore)
add_test(NAME audio_weather_behavior COMMAND audio_weather_behavior)
if(SA_AUDIO_GAME_DIR)
    add_test(NAME audio_weather_game_data COMMAND audio_weather_behavior "${SA_AUDIO_GAME_DIR}")
endif()

# CAEAudioEnvironment, the CAEAudioUtility helpers and the per-sound CAESound functions against the
# executable (tools/prepare_sound_manager_oracle.py); the port reads the distance table from it too.
add_executable(sound_manager_comparison tests/sound_manager_comparison.cpp)
target_link_libraries(sound_manager_comparison PRIVATE SaGameCore)
set(SA_SOUND_MANAGER_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the sound manager comparison")
if(SA_SOUND_MANAGER_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(sound_manager_fixture "${CMAKE_CURRENT_BINARY_DIR}/sound_manager_oracle/fixture.txt")
    sa_add_oracle(sound_manager SCRIPT tools/prepare_sound_manager_oracle.py OUTPUT "${sound_manager_fixture}"
        ARGS "${SA_SOUND_MANAGER_EXE}" "${sound_manager_fixture}"
        DEPENDS "${SA_SOUND_MANAGER_EXE}" FOR sound_manager_comparison)
    add_test(NAME sound_manager_executable_comparison
        COMMAND sound_manager_comparison "${sound_manager_fixture}" "${SA_SOUND_MANAGER_EXE}")
else()
    add_test(NAME sound_manager_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_SOUND_MANAGER_EXE is empty")
    set_tests_properties(sound_manager_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# CAEWeaponAudioEntity::WeaponReload against the executable (tools/prepare_weapon_audio_oracle.py).
add_executable(weapon_audio_comparison tests/weapon_audio_comparison.cpp)
target_link_libraries(weapon_audio_comparison PRIVATE SaGameCore)
set(SA_WEAPON_AUDIO_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the weapon audio comparison")
if(SA_WEAPON_AUDIO_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(weapon_audio_fixture "${CMAKE_CURRENT_BINARY_DIR}/weapon_audio_oracle/fixture.txt")
    sa_add_oracle(weapon_audio SCRIPT tools/prepare_weapon_audio_oracle.py OUTPUT "${weapon_audio_fixture}"
        ARGS "${SA_WEAPON_AUDIO_EXE}" "${weapon_audio_fixture}"
        DEPENDS "${SA_WEAPON_AUDIO_EXE}" FOR weapon_audio_comparison)
    add_test(NAME weapon_audio_executable_comparison COMMAND weapon_audio_comparison "${weapon_audio_fixture}")
else()
    add_test(NAME weapon_audio_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_WEAPON_AUDIO_EXE is empty")
    set_tests_properties(weapon_audio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The area-effect weapon sounds of CAEWeaponAudioEntity against the executable
# (tools/prepare_area_weapon_audio_oracle.py), with the same executable path.
add_executable(area_weapon_audio_comparison tests/area_weapon_audio_comparison.cpp)
target_link_libraries(area_weapon_audio_comparison PRIVATE SaGameCore)
if(SA_WEAPON_AUDIO_EXE)
    set(area_weapon_audio_fixture "${CMAKE_CURRENT_BINARY_DIR}/area_weapon_audio_oracle/fixture.txt")
    sa_add_oracle(area_weapon_audio SCRIPT tools/prepare_area_weapon_audio_oracle.py OUTPUT "${area_weapon_audio_fixture}"
        ARGS "${SA_WEAPON_AUDIO_EXE}" "${area_weapon_audio_fixture}"
        DEPENDS "${SA_WEAPON_AUDIO_EXE}" FOR area_weapon_audio_comparison)
    add_test(NAME area_weapon_audio_executable_comparison
        COMMAND area_weapon_audio_comparison "${area_weapon_audio_fixture}")
else()
    add_test(NAME area_weapon_audio_executable_comparison
        COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_WEAPON_AUDIO_EXE is empty")
    set_tests_properties(area_weapon_audio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The firearm shots of CAEWeaponAudioEntity (WeaponFire, PlayGunSounds) against the executable
# (tools/prepare_gun_audio_oracle.py), with the same executable path.
add_executable(gun_audio_comparison tests/gun_audio_comparison.cpp)
target_link_libraries(gun_audio_comparison PRIVATE SaGameCore)
if(SA_WEAPON_AUDIO_EXE)
    set(gun_audio_fixture "${CMAKE_CURRENT_BINARY_DIR}/gun_audio_oracle/fixture.txt")
    sa_add_oracle(gun_audio SCRIPT tools/prepare_gun_audio_oracle.py OUTPUT "${gun_audio_fixture}"
        ARGS "${SA_WEAPON_AUDIO_EXE}" "${gun_audio_fixture}"
        DEPENDS "${SA_WEAPON_AUDIO_EXE}" FOR gun_audio_comparison)
    add_test(NAME gun_audio_executable_comparison
        COMMAND gun_audio_comparison "${gun_audio_fixture}" "${SA_WEAPON_AUDIO_EXE}")
else()
    add_test(NAME gun_audio_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_WEAPON_AUDIO_EXE is empty")
    set_tests_properties(gun_audio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

add_executable(audio_jack_explosion_behavior tests/audio_jack_explosion_behavior.cpp)
target_link_libraries(audio_jack_explosion_behavior PRIVATE SaGameCore)
add_test(NAME audio_jack_explosion_behavior COMMAND audio_jack_explosion_behavior)
if(SA_AUDIO_GAME_DIR)
    add_test(NAME audio_jack_explosion_game_data COMMAND audio_jack_explosion_behavior "${SA_AUDIO_GAME_DIR}")
endif()

# The jetpack's three loops on CJ's ped audio entity (docs/notes/jetpack.ru.md); needs the banks.
add_executable(jetpack_audio_behavior tests/jetpack_audio_behavior.cpp)
target_link_libraries(jetpack_audio_behavior PRIVATE SaGameCore)
if(SA_AUDIO_GAME_DIR)
    add_test(NAME jetpack_audio_game_data COMMAND jetpack_audio_behavior "${SA_AUDIO_GAME_DIR}")
endif()

# Car jack, car door and explosion sounds against the executable
# (tools/prepare_jack_explosion_audio_oracle.py).
add_executable(jack_explosion_audio_comparison tests/jack_explosion_audio_comparison.cpp)
target_link_libraries(jack_explosion_audio_comparison PRIVATE SaGameCore)
set(SA_JACK_EXPLOSION_AUDIO_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the jack and explosion audio comparison")
if(SA_JACK_EXPLOSION_AUDIO_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(jack_explosion_audio_fixture "${CMAKE_CURRENT_BINARY_DIR}/jack_explosion_audio_oracle/fixture.txt")
    sa_add_oracle(jack_explosion_audio SCRIPT tools/prepare_jack_explosion_audio_oracle.py OUTPUT "${jack_explosion_audio_fixture}"
        ARGS "${SA_JACK_EXPLOSION_AUDIO_EXE}" "${jack_explosion_audio_fixture}"
        DEPENDS "${SA_JACK_EXPLOSION_AUDIO_EXE}" FOR jack_explosion_audio_comparison)
    add_test(NAME jack_explosion_audio_executable_comparison
        COMMAND jack_explosion_audio_comparison "${jack_explosion_audio_fixture}")
else()
    add_test(NAME jack_explosion_audio_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_JACK_EXPLOSION_AUDIO_EXE is empty")
    set_tests_properties(jack_explosion_audio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The sounds of a vehicle hitting a ped against the executable
# (tools/prepare_vehicle_ped_hit_audio_oracle.py).
add_executable(vehicle_ped_hit_audio_comparison tests/vehicle_ped_hit_audio_comparison.cpp)
target_link_libraries(vehicle_ped_hit_audio_comparison PRIVATE SaGameCore)
set(SA_VEHICLE_PED_HIT_AUDIO_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the vehicle ped hit audio comparison")
if(SA_VEHICLE_PED_HIT_AUDIO_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(vehicle_ped_hit_audio_fixture "${CMAKE_CURRENT_BINARY_DIR}/vehicle_ped_hit_audio_oracle/fixture.txt")
    sa_add_oracle(vehicle_ped_hit_audio SCRIPT tools/prepare_vehicle_ped_hit_audio_oracle.py OUTPUT "${vehicle_ped_hit_audio_fixture}"
        ARGS "${SA_VEHICLE_PED_HIT_AUDIO_EXE}" "${vehicle_ped_hit_audio_fixture}"
        DEPENDS "${SA_VEHICLE_PED_HIT_AUDIO_EXE}" FOR vehicle_ped_hit_audio_comparison)
    add_test(NAME vehicle_ped_hit_audio_executable_comparison
        COMMAND vehicle_ped_hit_audio_comparison "${vehicle_ped_hit_audio_fixture}")
else()
    add_test(NAME vehicle_ped_hit_audio_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_VEHICLE_PED_HIT_AUDIO_EXE is empty")
    set_tests_properties(vehicle_ped_hit_audio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The collision sounds (CAECollisionAudioEntity) against the executable
# (tools/prepare_collision_audio_oracle.py).
add_executable(collision_audio_comparison tests/collision_audio_comparison.cpp)
target_link_libraries(collision_audio_comparison PRIVATE SaGameCore)
set(SA_COLLISION_AUDIO_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the collision audio comparison")
if(SA_COLLISION_AUDIO_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(collision_audio_fixture "${CMAKE_CURRENT_BINARY_DIR}/collision_audio_oracle/fixture.txt")
    sa_add_oracle(collision_audio SCRIPT tools/prepare_collision_audio_oracle.py OUTPUT "${collision_audio_fixture}"
        ARGS "${SA_COLLISION_AUDIO_EXE}" "${collision_audio_fixture}"
        DEPENDS "${SA_COLLISION_AUDIO_EXE}" FOR collision_audio_comparison)
    add_test(NAME collision_audio_executable_comparison
        COMMAND collision_audio_comparison "${collision_audio_fixture}")
else()
    add_test(NAME collision_audio_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_COLLISION_AUDIO_EXE is empty")
    set_tests_properties(collision_audio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# CAEAudioUtility::GetPiecewiseLinear, the curve reader of the audio code, against the executable
# (tools/prepare_piecewise_linear_oracle.py).
add_executable(piecewise_linear_comparison tests/piecewise_linear_comparison.cpp)
target_link_libraries(piecewise_linear_comparison PRIVATE SaGameCore)
set(SA_PIECEWISE_LINEAR_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the GetPiecewiseLinear comparison")
if(SA_PIECEWISE_LINEAR_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(piecewise_linear_fixture "${CMAKE_CURRENT_BINARY_DIR}/piecewise_linear_oracle/fixture.txt")
    sa_add_oracle(piecewise_linear SCRIPT tools/prepare_piecewise_linear_oracle.py OUTPUT "${piecewise_linear_fixture}"
        ARGS "${SA_PIECEWISE_LINEAR_EXE}" "${piecewise_linear_fixture}"
        DEPENDS "${SA_PIECEWISE_LINEAR_EXE}" FOR piecewise_linear_comparison)
    add_test(NAME piecewise_linear_executable_comparison
        COMMAND piecewise_linear_comparison "${piecewise_linear_fixture}")
else()
    add_test(NAME piecewise_linear_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_PIECEWISE_LINEAR_EXE is empty")
    set_tests_properties(piecewise_linear_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The bicycle sounds (CAEVehicleAudioEntity's AE_BMX branch) against the executable
# (tools/prepare_bicycle_audio_oracle.py).
add_executable(bicycle_audio_comparison tests/bicycle_audio_comparison.cpp)
target_link_libraries(bicycle_audio_comparison PRIVATE SaGameCore)
set(SA_BICYCLE_AUDIO_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the bicycle audio comparison")
if(SA_BICYCLE_AUDIO_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(bicycle_audio_fixture "${CMAKE_CURRENT_BINARY_DIR}/bicycle_audio_oracle/fixture.txt")
    sa_add_oracle(bicycle_audio SCRIPT tools/prepare_bicycle_audio_oracle.py OUTPUT "${bicycle_audio_fixture}"
        ARGS "${SA_BICYCLE_AUDIO_EXE}" "${bicycle_audio_fixture}"
        DEPENDS "${SA_BICYCLE_AUDIO_EXE}" FOR bicycle_audio_comparison)
    add_test(NAME bicycle_audio_executable_comparison
        COMMAND bicycle_audio_comparison "${bicycle_audio_fixture}")
else()
    add_test(NAME bicycle_audio_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_BICYCLE_AUDIO_EXE is empty")
    set_tests_properties(bicycle_audio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The cutscene track: the name -> track table and CAECutsceneTrackManager against the executable
# (tools/prepare_cutscene_audio_oracle.py).
add_executable(cutscene_audio_comparison tests/cutscene_audio_comparison.cpp)
target_link_libraries(cutscene_audio_comparison PRIVATE SaGameCore)
set(SA_CUTSCENE_AUDIO_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the cutscene audio comparison")
if(SA_CUTSCENE_AUDIO_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(cutscene_audio_fixture "${CMAKE_CURRENT_BINARY_DIR}/cutscene_audio_oracle/fixture.txt")
    sa_add_oracle(cutscene_audio SCRIPT tools/prepare_cutscene_audio_oracle.py OUTPUT "${cutscene_audio_fixture}"
        ARGS "${SA_CUTSCENE_AUDIO_EXE}" "${cutscene_audio_fixture}"
        DEPENDS "${SA_CUTSCENE_AUDIO_EXE}" FOR cutscene_audio_comparison)
    add_test(NAME cutscene_audio_executable_comparison COMMAND cutscene_audio_comparison "${cutscene_audio_fixture}")
else()
    add_test(NAME cutscene_audio_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_CUTSCENE_AUDIO_EXE is empty")
    set_tests_properties(cutscene_audio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The horn decisions of AI vehicles (CarHorn.h) and the traffic's engine and horn sounds against
# the executable (tools/prepare_traffic_audio_oracle.py).
target_sources(SaGameCore PRIVATE Source/SaGameCore/Private/CarHorn.cpp)
add_executable(traffic_audio_comparison tests/traffic_audio_comparison.cpp)
target_link_libraries(traffic_audio_comparison PRIVATE SaGameCore)
set(SA_TRAFFIC_AUDIO_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the traffic audio comparison")
if(SA_TRAFFIC_AUDIO_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(traffic_audio_fixture "${CMAKE_CURRENT_BINARY_DIR}/traffic_audio_oracle/fixture.txt")
    sa_add_oracle(traffic_audio SCRIPT tools/prepare_traffic_audio_oracle.py OUTPUT "${traffic_audio_fixture}"
        ARGS "${SA_TRAFFIC_AUDIO_EXE}" "${traffic_audio_fixture}"
        DEPENDS "${SA_TRAFFIC_AUDIO_EXE}" FOR traffic_audio_comparison)
    add_test(NAME traffic_audio_executable_comparison COMMAND traffic_audio_comparison "${traffic_audio_fixture}")
else()
    add_test(NAME traffic_audio_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_TRAFFIC_AUDIO_EXE is empty")
    set_tests_properties(traffic_audio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The radio's track choice, retuning and station name against the executable
# (tools/prepare_radio_oracle.py, docs/notes/radio.ru.md).
add_executable(radio_comparison tests/radio_comparison.cpp)
target_link_libraries(radio_comparison PRIVATE SaGameCore)
set(SA_RADIO_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the radio comparison")
if(SA_RADIO_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(radio_fixture "${CMAKE_CURRENT_BINARY_DIR}/radio_oracle/fixture.txt")
    sa_add_oracle(radio SCRIPT tools/prepare_radio_oracle.py OUTPUT "${radio_fixture}"
        ARGS "${SA_RADIO_EXE}" "${radio_fixture}"
        DEPENDS "${SA_RADIO_EXE}" FOR radio_comparison)
    add_test(NAME radio_executable_comparison COMMAND radio_comparison "${radio_fixture}")
else()
    add_test(NAME radio_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_RADIO_EXE is empty")
    set_tests_properties(radio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The vehicle skid and engine damage sounds (AudioVehicleSkid): UpdateGasPedalAudio,
# ProcessEngineDamage and ProcessVehicleSkidding against tools/prepare_vehicle_skid_audio_oracle.py.
# docs/notes/vehicle-audio-damage.ru.md.
add_executable(vehicle_skid_audio_comparison tests/vehicle_skid_audio_comparison.cpp)
target_link_libraries(vehicle_skid_audio_comparison PRIVATE SaGameCore)
add_test(NAME vehicle_skid_audio_behavior COMMAND vehicle_skid_audio_comparison)
set(SA_VEHICLE_SKID_AUDIO_EXE "" CACHE FILEPATH "Reviewed gta_sa.exe for the vehicle skid audio comparison")
if(SA_VEHICLE_SKID_AUDIO_EXE)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(vehicle_skid_audio_fixture "${CMAKE_CURRENT_BINARY_DIR}/vehicle_skid_audio_oracle/fixture.txt")
    sa_add_oracle(vehicle_skid_audio SCRIPT tools/prepare_vehicle_skid_audio_oracle.py OUTPUT "${vehicle_skid_audio_fixture}"
        ARGS "${SA_VEHICLE_SKID_AUDIO_EXE}" "${vehicle_skid_audio_fixture}"
        FOR vehicle_skid_audio_comparison)
    add_test(NAME vehicle_skid_audio_executable_comparison
        COMMAND vehicle_skid_audio_comparison "${vehicle_skid_audio_fixture}")
else()
    add_test(NAME vehicle_skid_audio_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo
        "SKIP: SA_VEHICLE_SKID_AUDIO_EXE is empty")
    set_tests_properties(vehicle_skid_audio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()

# The weather sounds (CAEWeatherAudioEntity) against the executable
# (tools/prepare_weather_audio_oracle.py).
add_executable(weather_audio_comparison tests/weather_audio_comparison.cpp)
target_link_libraries(weather_audio_comparison PRIVATE SaGameCore)
set(SA_WEATHER_AUDIO_EXE "" CACHE FILEPATH "Reviewed local gta_sa.exe for the weather audio comparison")
if(SA_WEATHER_AUDIO_EXE)
    set(weather_audio_fixture "${CMAKE_CURRENT_BINARY_DIR}/weather_audio_oracle/fixture.txt")
    sa_add_oracle(weather_audio SCRIPT tools/prepare_weather_audio_oracle.py OUTPUT "${weather_audio_fixture}"
        ARGS "${SA_WEATHER_AUDIO_EXE}" "${weather_audio_fixture}"
        DEPENDS "${SA_WEATHER_AUDIO_EXE}" FOR weather_audio_comparison)
    add_test(NAME weather_audio_executable_comparison
        COMMAND weather_audio_comparison "${weather_audio_fixture}")
else()
    add_test(NAME weather_audio_executable_comparison COMMAND "${CMAKE_COMMAND}" -E echo "SKIP: SA_WEATHER_AUDIO_EXE is empty")
    set_tests_properties(weather_audio_executable_comparison PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:")
endif()
