# Происхождение кода: что взято из gta-reversed

У gta-reversed нет лицензии, поэтому в публичный репозиторий код, адаптированный из него, идти не
может (этап 1 `docs/plan-public-launch.ru.md`). Здесь каждый файл `Source/`, который упоминает
gta-reversed или назван в `THIRD_PARTY_NOTICES.md`, сверен с закреплённой ревизией
`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` (`_refs/gta-reversed-pinned`).

## Как проверялось

`tools/upstream_similarity.py` (новый) режет каждый файл порта и все `.cpp`/`.h` upstream на
токены без комментариев и директив и ищет общие последовательности:

- **точные** — 14 токенов подряд с теми же именами (копия текста);
- **структурные** — 28 токенов подряд, где каждый идентификатор заменён на `I`, а литералы и
  операторы сохранены (перевод с переименованием).

Окна, встречающиеся больше чем в трёх файлах upstream, и окна-списки (меньше 8 разных токенов)
не считаются. Шумовой порог измерен на хост-коде `SaUnreal`, который точно ничего не берёт:
до 58 структурных токенов, и всегда против посторонних файлов (`SetPiece.h`, `Camera.cpp`). Поэтому
совпадение считается уликой, только когда оно ≥ 45 токенов **и** с файлом того же класса; каждое
такое место открыто глазами (строки в таблице).

```
python tools/upstream_similarity.py --json build/similarity.json       # весь Source
python tools/upstream_similarity.py Source/SaGameCore/Private/Stats.cpp
```

Ограничение: перевод, переписанный мелкими кусками короче 28 токенов, инструмент не видит. Вердикт
(a) значит «заявлено как карта имён и длинных общих фрагментов нет», а не доказательство. Для
файлов с вердиктом (b)/(c) решает заявление в `THIRD_PARTY_NOTICES.md` («adapt») или найденный
фрагмент.

## Вердикты

- **a** — карта имён: имена, адреса, комментарии; кода upstream нет. Общие фрагменты, если есть,
  заданы самим exe (константы, порядок обнулений, формула интерполяции) — сверено с exe там, где
  указано.
- **a-data** — таблица данных exe (имена, числа). Текст совпадает с upstream, потому что совпадают
  данные; источник — exe (`.inl` из exe ведёт сессия exe-tables).
- **b** — адаптировано: структура или выражения переведены из upstream, оракула exe нет (или есть
  только сравнение с самим upstream).
- **b-data** — таблица, скопированная из файла upstream дословно.
- **c** — адаптировано, но порт уже доказан оракулом exe бит в бит: переписать из exe механически.
- **удалён** — файла больше нет: таблицу порт читает из exe игрока при запуске (ADR 0134).

Трудоёмкость переписывания: **S** — до 2 часов, **M** — до дня, **L** — несколько дней. Для (b)
сюда входит написание оракула exe.

## Итог

| Вердикт | Файлов |
|---|---|
| a | 340 |
| a-data | 8 |
| b | 0 |
| c | 0 |
| удалён | 8 |

Адаптированного кода gta-reversed в порте не осталось (ADR 0144): `Font.cpp` и `FrontendMenu.cpp`
переписаны по exe под оракулами `font` и `frontend_input`, плашек Plugin-SDK нет ни в одном файле,
раздела «adapt» в `THIRD_PARTY_NOTICES.md` нет. `python tools/public_audit.py --tree` — 0 находок,
`tools/upstream_similarity.py` не находит у этих файлов общих структурных прогонов длиннее 30
токенов.

## Переписано по exe

Каждая строка — оракул exe (`tools/prepare_<имя>_oracle.py`, `tests/<имя>_comparison.cpp`,
`SA_<ИМЯ>_EXE`), который запускает функцию exe в Unicorn и сравнивает порт бит в бит.

| Что | Функция exe | Оракул | Совпадает | Было до | Поломки | Что было не так |
|---|---|---|---|---|---|---|
| `AudioVehicle`: GetPiecewiseLinear, кривая холостого хода | 0x4D9D90, 0x8CC164 | `piecewise_linear` | ≈ 66 000 / 66 000 | — | 3 / 3 | верхний конец `>=`; последняя точка 1.0 вместо 1.0001 |
| `Stats`: FindMaxNumberOfGroupMembers | 0x559A50 | `stats` | все | все | 3 / 3 | — (форма upstream) |
| `CameraCollision`: GetPrincipleAxis | 0x4156D0 | `camera_collision` (+512 нормалей) | все | все | 3 / 3 | — |
| `ScriptVm`: UseSwitchJumpTable | 0x1561B80 | `script_vm` | все | все | 2 / 2 | — |
| `GameClock` (CClock целиком) | 0x52CD90..0x52D18F | `clock_exe` | 60 000 / 60 000 | — | 7 / 7 | сравнение тика без знака (в exe JG); MinutesUntil 16 бит вместо 32 |
| `CullZones` (CCullZones) | 0x72D6B0..0x72DF70 | `cullzones_exe` | 72 105 / 72 105 | — | 8 / 9 | — (было только сравнение с upstream) |
| `AnimBlendClump`: ShoulderBoneMatrix | 0x5DF560 | `shoulder_bone` | 10 000 / 10 000 | 159 | 5 / 6 | транспонирование вместо CMatrix::Invert, группировка произведений, флаги UpdateRW |
| `WorldStreamingRequests`: обход DeleteRwObjectsBehindCamera | 0x40D7C0 | `behind_camera` | 4 000 / 4 000 | — | 6 / 6 | сектор `x/50` вместо `x*0.02f`; NaN; выход за массив у края карты |
| `PedSwim`: ProcessControlInput | 0x688A90 | `swim_control` | 20 000 / 20 000 | 13 781 | 7 / 7 | угол < -π, торс брасса по |stick x|, asin, pow, `ts/1000` |
| `Font` (CFont целиком) | 0x7187C0..0x71A820 | `font` (новый, 1000 шрифтов), `help_box` | 285 427 квадов | зависал | 8 / 10 | буфер 460 байт не моделировался; пустая запись рисует терминатор; перенос тега обрывает строку (strcat в тот же буфер) |
| `FrontendMenu`: подсказки | 0x57E240 | `menu_helper` | 5 000 / 5 000 | — | 5 / 5 | — |
| `FrontendMenu`: карта, ввод, места строк, курсор | 0x5773D0, 0x57FD70, 0x5794A0 | `frontend_input` (новый: 600 карты, 600 ввода, 400 мест) | все | 702 + 523 расхождения | 8 / 8 | нет звука метки; выбор строки по нажатию (в exe по отпусканию); нестрогая проверка наведения; таймер повтора; StretchX в double; y строки по умолчанию 122 вместо 130 |
| `AudioWeather` (CAEWeatherAudioEntity) | 0x5052F0, 0x505A00, 0x506800 | `weather_audio` (новый) | 16 000 / 16 000 | — | 4 / 6 | цель дождя через AudioLog10 вместо log10 (−∞), NaN в ограничениях, pow/FILD при PC=24 |
| `AudioSoundManager` (CAESound, CAESoundManager, окружение) | 0x4EF1A0.. (CAESound, CAESoundManager), CAEAudioEnvironment | `sound_manager` (новый) | 11 222 / 11 222 | 9 454 | 10 / 10 | индекс затухания `d/0.1`, порядок сумм, проценты `/100`, случайные числа в double |
| `AudioEntities`: выстрел, петли | 0x4F28A0.. (петли), WeaponFire | `gun_audio` (новый) | 5 096 звуков | — | 10 / 12 | доплер 0, 2/3 вместо 0.66, порядок звуков, константы 0.2929/0.7071 |
| `AudioRadio` (CAERadioTrackManager) | 0x4E7F80..0x4EB9A0 | `radio` (+StopRadio, StartRadio машины, ток-шоу, старт в Service) | 3 369 / 3 369 | — | 45 / 45 | имя станции при выключении, StopRadio, дни месяцев, выбор ток-шоу |
| `AudioVehicle` (CAEVehicleAudioEntity) | 0x4F4xxx..0x502xxx, 0x4FBB10 | `traffic_audio` (+двигатель игрока, 21 000 шагов) | все | — | 16 / 16 | холостой ход −3.5, таймеры разгона, `/5` вместо `*0.2`, порядок x87, банки события |
| `AudioDecoder`, `AudioData` | 0x5024D0.., 0x4DFBD0.. | `audio_game_data` (данные игрока) | все | — | 2 / 3 | `/1000` вместо `*0.001f`, проверка каналов, PakFiles необязателен |

Сверены с exe без переписывания (фрагмент задан самим exe): AnimBlendAssociation (SetBlend/SetBlendTo),
EntityLights (таблица переходов 0x6FCD35), AudioCutscene (0x4DBFB0), Garages, PedPhysicsObjects.
PopCycle/PopulationGroups оказались картой имён: общего кода нет, оракулы popcycle и population есть.

Отклонения (ADR 0138): камера дальше ~9 секторов за картой — порт не крутит 2^32 строк обхода.
Не портировано: у пловца взгляд назад и управление с пэда; подсказки меню 4–6 (сканирование
пользовательских треков, статистика сохранена) порт не выставляет.

## Что осталось

Ничего: адаптированного кода не осталось. Не портировано (и не входит в кейсы оракула меню):
пэд на карте и в меню, панель легенды (Space), флаги скрипта HideAllFrontEndMapBlips и
bPlayerIsOffTheMap, стрелки слайдеров под удерживаемой кнопкой мыши, экран переназначения
клавиш; кнопочные символы CFont размечаются, но не рисуются.

### Что пригодится тем, кто переписывает по exe

- Сначала `python tools/upstream_similarity.py <файл>`: он показывает строки, где перевод
  upstream ещё виден; после переписывания прогоны против файла того же класса должны уйти ниже
  ~30 структурных токенов.
- Оракулы находят ошибки, которые порт унаследовал от upstream вместе с текстом: так уже нашлись
  кривая частоты холостого хода (1.0 вместо 1.0001), беззнаковое сравнение в CClock::Update (в exe
  знаковое JG), 16-битный результат GetGameClockMinutesUntil (скрипт берёт все 32 бита) и
  `ts / 1000` вместо умножения на сохранённую 0.001f в CTaskSimpleSwim, транспонирование вместо
  CMatrix::Invert и чужая группировка произведений в ShoulderBoneRotation (159 из 10 000), сектор
  камеры `x / 50` вместо `x * 0.02f` в DeleteRwObjectsBehindCamera.
- Сравнение с upstream само по себе ничего не доказывает: CullZones и GameClock проходили его,
  оставаясь копией upstream с его ошибками.
- CRT-функции exe считают по-своему: `_CIasin` (0x821E70) — FPATAN(x, FSQRT((1+x)(1-x))) при PC=24
  (сумма, разность, произведение и корень — во float), pow (0x822130) оставляет на стеке binary64
  (`pedphys::MulPow`). `std::asin`/`std::pow` во float дают другие биты (PedSwim: 13 781 из 20 000).
- Оракул может молча не покрывать функцию: проверять намеренной поломкой именно переписанного
  места (frontend_menu не вызывает DisplayHelperText; ped_swim не вызывал ProcessControlInput).
- Трансцендентные инструкции x87 (FSIN, FCOS, FPATAN) не округляются по PC=24: значение, которое
  остаётся на стеке, участвует в следующих операциях неокруглённым (ShoulderBoneRotation). Upstream часто заменяет
  сохранённую константу выражением (деление, `PI / 720`, `/ 400`), и float от этого меняется.
- У upstream бывают NOTSA-добавки (`gbFreezeTime` в CClock); в порту их надо либо убрать, либо
  явно назвать опцией порта.
- Если функция почти целиком в защищённой секции (UseSwitchJumpTable 0x4703C0 → 0x1561B80,
  GetIsTimeInRange), дизассемблировать по адресу перехода: `sa-exe` его читает.
- Проверять оракул намеренными поломками: в первой сессии старые фикстуры не ловили граничные
  случаи (равенства, порог, нижний конец поиска), их пришлось добавить в генераторы.

После всех пунктов: убрать из `THIRD_PARTY_NOTICES.md` разделы «adapt» и плашки Plugin-SDK
(их 291, и в большинстве файлов кода upstream нет — плашка стоит по привычке), удалить
`*_upstream_comparison` и ключ `UPSTREAM` у оракулов.

## Инструменты и тесты, которые читают gta-reversed во время сборки или проверки

Это допустимо: они читают отдельный checkout (`SA_GTA_REVERSED_ROOT`), в репозиторий ничего не
копируется.

- Сравнение с upstream (компилируют код upstream): `tests/weather_upstream_comparison.cpp`; адаптер `tools/prepare_weather_oracle.py`
  (`CMakeLists.txt`, блок `SA_GTA_REVERSED_ROOT`).
- Оракулы с ключом `UPSTREAM` (проверяют SHA-256 прочитанных файлов upstream или берут имена):
  waterlevel, pathfind, surfaces, handling, zone peds, popcycle, population, anim, anim_manager,
  ped_jump, ped_fall, ped_climb, ped_damage, add_to_population, script_vm, car_hits_ped,
  traffic_drivers, bike_rider, bmx_pedals, heli, plane.
- Карта имён: `tools/exe_names.py`, `exe_mcp.py`, `exe_case.py`, `exe_find_insn.py`,
  `port_coverage.py`, `progress_report.py`, `samp_dll_refs.py`, `scm_decode.py`,
  `scm_mission_commands.py`, `scm_script_coverage.py`, `story_coverage.py`, `audit_reversed.py`,
  `update_refs.ps1`, `configure_oracles.ps1`; новый `upstream_similarity.py`.

## Таблица

Оракулы — тесты `*_comparison`/`*_behavior`, к которым привязан `sa_add_oracle`, найденные по
`#include` заголовка файла (приближённо: файл без своего заголовка может быть покрыт косвенно).

| Файл | Класс | Вердикт | Оракул | Труд | Доказательство |
|---|---|---|---|---|---|
| `SaGameCore/Private/AnimBlendAssociation.cpp` | CAnimBlendAssociation | a | anim | — | SetBlend/SetBlendTo — две записи, их форму задают 0x4CEBA0/0x4CEB80 (сверено, адреса проставлены) |
| `SaGameCore/Private/AnimBlendClump.cpp` | CAnimBlendClumpData | a | anim, shoulder_bone | — | ShoulderBoneMatrix переписан по 0x5DF560; оракул shoulder_bone (10 000 из 10 000; было 159) |
| `SaGameCore/Private/AnimBlendHierarchy.cpp` | CAnimBlendSequence | a | clothes, cutscene, frontend_menu, script_anim, stats_display | — | общих прогонов нет |
| `SaGameCore/Private/AnimBlendNode.cpp` | CAnimBlendNode | a | — | — | общих прогонов нет |
| `SaGameCore/Private/AnimManager.cpp` | CAnimManager, CAnimBlendAssocGroup, CFileMgr | a | anim_manager, drive_by, gang_drive_by, pickups, player_anim_groups, weapon, weapon_fire, weapon_info | — | общих прогонов нет |
| `SaGameCore/Private/AnimManagerClump.cpp` | CAnimManager, CAnimBlendAssocGroup, CAnimBlendAssociation | a | anim_manager, drive_by, gang_drive_by, pickups, player_anim_groups, weapon, weapon_fire, weapon_info | — | общих прогонов нет |
| `SaGameCore/Private/AnimManagerMoveAnims.cpp` |  | a | anim_manager | — | общих структурных прогонов нет (макс. 28 ток.) |
| `SaGameCore/Private/AnimManagerNames.cpp` | | удалён | — | — | файла больше нет (таблицы читаются из exe игрока, сессия exe-tables) |
| `SaGameCore/Private/AnimManagerTables.cpp` | CAnimManager | a-data | anim_manager, drive_by, gang_drive_by, pickups, player_anim_groups, weapon, weapon_fire, weapon_info | — | таблица данных exe: дескрипторы анимаций 0x8AA5A8 |
| `SaGameCore/Private/AnimManagerTables.h` | | удалён | — | — | файла больше нет (таблицы читаются из exe игрока, сессия exe-tables) |
| `SaGameCore/Private/AudioAttenuationTable.inl` | | удалён | — | — | файла больше нет (таблицы читаются из exe игрока, сессия exe-tables) |
| `SaGameCore/Private/AudioBicycle.cpp` | CAEAudioUtility | a | bicycle_audio | — | переписано: общие строки — формула интерполяции, которую задаёт 0x4F60B0 (сверено) |
| `SaGameCore/Private/AudioCollisionTable.inl` | | удалён | — | — | файла больше нет (таблицы читаются из exe игрока, сессия exe-tables) |
| `SaGameCore/Private/AudioCutscene.cpp` |  | a | cutscene_audio | — | общий фрагмент задан exe: Service L124–141 ≈ AECutsceneTrackManager.cpp:92–108 — переходы состояний те же, что в таблице переходов 0x4DBFB0 (сверено по инструкциям) |
| `SaGameCore/Private/AudioCutsceneTracks.inl` | | удалён | — | — | файла больше нет (таблицы читаются из exe игрока, сессия exe-tables) |
| `SaGameCore/Private/AudioData.cpp` | CAEStreamTransformer | a | audio_game_data | — | переписано по 0x4DFBD0, 0x4E0590, 0x4DFC70, 0x4E0970, 0x4E09F0, 0x4E0A70, 0x4E0D20, 0x4F1750 (ADR 0141); макс. 35 ток. (ключ потока, теперь из затравки) |
| `SaGameCore/Private/AudioDecoder.cpp` |  | a | audio_game_data | — | переписано по 0x5023F0..0x5026B0 (ADR 0141); общих прогонов нет |
| `SaGameCore/Private/AudioEngine.cpp` |  | a | audio_engine_behavior | — | переписано по 0x5B9C60, 0x5078F0, 0x507750, 0x507E30, 0x507080 (ADR 0141); макс. 29 ток. |
| `SaGameCore/Private/AudioEntities.cpp` | CAETwinLoopSoundEntity | a | gun_audio, weapon_audio | — | переписано по exe (ADR 0141): петли 0x4F28A0..0x4F2E90, выстрел — таблица аргументов exe; общих прогонов ≥ 28 ток. нет |
| `SaGameCore/Private/AudioHardware.cpp` | CAEAudioHardware, CAEAudioUtility, каналы | a | audio_hardware | — | таблица каналов, RescaleChannelVolumes, преобразования и частота переписаны по exe (оракул audio_hardware); обёртка устройства описана по exe; макс. общий прогон с тем же классом 43 ток. |
| `SaGameCore/Private/AudioRadio.cpp` |  | a | radio | — | переписано по exe целиком (ADR 0141); макс. 31 ток. (Clock.cpp, таблица месяцев) |
| `SaGameCore/Private/AudioRadioTables.inl` | | удалён | — | — | файла больше нет (таблицы читаются из exe игрока, сессия exe-tables) |
| `SaGameCore/Private/AudioScript.cpp` | CAEScriptAudioEntity, CAEAudioUtility | a | mission_audio | — | общих прогонов нет |
| `SaGameCore/Private/AudioSoundManager.cpp` |  | a | sound_manager, jack_explosion_audio, vehicle_ped_hit_audio | — | переписано по exe (ADR 0141); макс. 38 ток. против BreakManager_c.cpp (шум) |
| `SaGameCore/Private/AudioSpeech.cpp` |  | a | ped_speech | — | общих структурных прогонов нет (макс. 28 ток.) |
| `SaGameCore/Private/AudioSpeechTables.inl` | | удалён | — | — | файла больше нет (таблицы читаются из exe игрока, сессия exe-tables) |
| `SaGameCore/Private/AudioVehicle.cpp` | CAEVehicleAudioEntity | a | traffic_audio, vehicle_ped_hit_audio | — | переписано по exe (ADR 0141), двигатель игрока под traffic_audio; макс. 30 ток. |
| `SaGameCore/Private/AudioVehicleSettings.inl` | | удалён | — | — | файла больше нет (таблицы читаются из exe игрока, сессия exe-tables) |
| `SaGameCore/Private/AudioWeather.cpp` |  | a | weather_audio | — | переписано по 0x5052F0, 0x505A00, 0x506800 под новым оракулом (ADR 0141); макс. 34 ток. против EventKnockOffBike.cpp (шум) |
| `SaGameCore/Private/BikePhysicsControl.cpp` | CBike | a | — | — | общих структурных прогонов нет (макс. 33 ток.) |
| `SaGameCore/Private/BikePhysicsWheels.cpp` | CBike | a | — | — | общих прогонов нет |
| `SaGameCore/Private/BoatPhysics.cpp` | CBoat, CVehicle, CPhysical | a | — | — | общих структурных прогонов нет (макс. 32 ток.) |
| `SaGameCore/Private/BreakObject.cpp` | BreakManager_c, BreakObject_c | a | break_objects | — | общих прогонов нет |
| `SaGameCore/Private/BulletImpact.cpp` | CWeapon | a | bullet_impact | — | общих прогонов нет |
| `SaGameCore/Private/BulletInfo.cpp` | CBulletInfo, CWeapon | a | sniper_hud | — | общих прогонов нет |
| `SaGameCore/Private/CameraCollision.cpp` | CColSphere | a | camera_collision, camera_near_clip | — | переписано: GetPrincipleAxis (L85–89 ≈ Collision.cpp:2685–2691) переписан по 0x4156D0 в этой ветке |
| `SaGameCore/Private/CameraZoom.cpp` | CCamera | a | camera_zoom, follow_car | — | общих прогонов нет |
| `SaGameCore/Private/CarAI.cpp` | CCarCtrl, CTrafficLights, CGeneral | a | car_chase, car_escort, car_heading, car_join, car_route, police_cars, traffic_follow, traffic_lights, traffic_slow | — | общих структурных прогонов нет (макс. 29 ток.) |
| `SaGameCore/Private/CarAIPoliceChase.cpp` | CCarCtrl, CVector | a | — | — | общих прогонов нет |
| `SaGameCore/Private/CarAIRoute.cpp` | CCarCtrl | a | police_cars, traffic_follow, traffic_lights, traffic_slow | — | общих прогонов нет |
| `SaGameCore/Private/CarCtrl.cpp` | CCarCtrl, CPathFind, CCarPathLink | a | cheat, vehicle_fade | — | общих прогонов нет |
| `SaGameCore/Private/CarDamage.cpp` |  | a | car_damage | — | общих структурных прогонов нет (макс. 35 ток.) |
| `SaGameCore/Private/CarEnterExit.cpp` |  | a | carjack | — | общих прогонов нет |
| `SaGameCore/Private/CarHorn.cpp` | CAutomobile | a | traffic_audio | — | общих прогонов нет |
| `SaGameCore/Private/Cheat.cpp` | CCheat | a | cheat | — | общих прогонов нет |
| `SaGameCore/Private/Clothes.cpp` | CFileMgr, CFileLoader | a | clothes | — | общих структурных прогонов нет (макс. 32 ток.) |
| `SaGameCore/Private/ClothesBuilder.cpp` |  | a | clothes | — | общих прогонов нет |
| `SaGameCore/Private/ClothesTextures.cpp` | CClothesBuilder | a | — | — | общих структурных прогонов нет (макс. 32 ток.) |
| `SaGameCore/Private/ColModel.cpp` |  | a | traffic_rails | — | общих прогонов нет |
| `SaGameCore/Private/Collision.cpp` | CVector | a | collision | — | общих структурных прогонов нет (макс. 35 ток.) |
| `SaGameCore/Private/CollisionModels.cpp` |  | a | collision | — | общий фрагмент задан exe: только сигнатура ProcessColModels |
| `SaGameCore/Private/CollisionTests.cpp` |  | a | lines | — | общих прогонов нет |
| `SaGameCore/Private/CollisionWorld.cpp` |  | a | camera_collision, camera_near_clip, collision, lines | — | общих прогонов нет |
| `SaGameCore/Private/CollisionWorldMoving.cpp` | CPhysical | a | camera_collision, camera_near_clip, collision, lines | — | общих прогонов нет |
| `SaGameCore/Private/CollisionWorldQueries.cpp` | CWorld, CRepeatSector | a | camera_collision, camera_near_clip, collision, lines | — | общих структурных прогонов нет (макс. 72 ток.) |
| `SaGameCore/Private/CollisionWorldStreaming.cpp` | CEntity | a | camera_collision, camera_near_clip, collision, lines | — | общих прогонов нет |
| `SaGameCore/Private/CopPed.cpp` | CCopPed | a | — | — | общих прогонов нет |
| `SaGameCore/Private/CullZones.cpp` | CCullZones | a | cullzones_exe | — | переписан и проверен оракулом exe (72 105 случаев); сравнение с upstream удалено |
| `SaGameCore/Private/CutsceneCamera.cpp` | CCam | a | cutscene | — | общих структурных прогонов нет (макс. 28 ток.) |
| `SaGameCore/Private/CutsceneFiles.cpp` | CFileLoader | a | cutscene | — | общих прогонов нет |
| `SaGameCore/Private/CutsceneMgr.cpp` | CCutsceneMgr, CCutsceneObject, CMessages | a | cutscene | — | общих структурных прогонов нет (макс. 32 ток.) |
| `SaGameCore/Private/CutsceneUi.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/DamageAnim.cpp` | CEventDamage, CVector2D, CGeneral | a | damage_anim | — | общих прогонов нет |
| `SaGameCore/Private/DataScan.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/DataScan.h` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/DummyObjects.cpp` | CPopulation, CEntity | a | — | — | общих прогонов нет |
| `SaGameCore/Private/EntityLighting.cpp` | CTimeCycle | a | contact_lighting, entity_lighting | — | общих прогонов нет |
| `SaGameCore/Private/EntityLights.cpp` |  | a | coronas | — | общий фрагмент задан exe: switch L202–224 — таблица переходов 0x6FCD35..0x6FCD7F (режимы 0..3, выше — свет выключен) |
| `SaGameCore/Private/EntryExits.cpp` | CEntryExitManager, CEntryExit, CClock | a | — | — | общих структурных прогонов нет (макс. 31 ток.) |
| `SaGameCore/Private/FollowCamera.cpp` |  | a | aim_camera, camera_near_clip, camera_zoom, follow_camera, follow_car | — | общих прогонов нет |
| `SaGameCore/Private/FollowCameraAimWeapon.cpp` | CCam, CTheScripts | a | aim_camera, camera_near_clip, camera_zoom, follow_camera, follow_car | — | общих структурных прогонов нет (макс. 28 ток.) |
| `SaGameCore/Private/FollowCameraFollowCar.cpp` | CCam, CCamera | a | aim_camera, camera_near_clip, camera_zoom, follow_camera, follow_car | — | общих структурных прогонов нет (макс. 40 ток.) |
| `SaGameCore/Private/FollowCameraFollowPed.cpp` | CCam | a | aim_camera, camera_near_clip, camera_zoom, follow_camera, follow_car | — | общих структурных прогонов нет (макс. 35 ток.) |
| `SaGameCore/Private/FollowCameraLook.cpp` | CCam, CGeneral | a | aim_camera, camera_near_clip, camera_zoom, follow_camera, follow_car | — | общих прогонов нет |
| `SaGameCore/Private/FollowCameraMath.h` | CGame | a | — | — | общих прогонов нет |
| `SaGameCore/Private/Font.cpp` | CFont | a | font, help_box | — | переписан по exe целиком (ADR 0144): оракул `font` — 196 222 квада бит в бит; самый длинный структурный прогон 30 токенов (сигнатура ParseToken) |
| `SaGameCore/Private/FrontendMenu.cpp` | CMenuManager | a | frontend_menu, frontend_input, menu_helper | — | панорама карты (0x5773D0), клики и повтор опций (0x57FD70), места строк (0x5794A0) и курсор переписаны по exe под новым оракулом `frontend_input` (ADR 0144); самый длинный структурный прогон 28 токенов |
| `SaGameCore/Private/FrontendScreens.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/GameClock.cpp` | CClock | a | clock_exe | — | переписан по 0x52CD90..0x52D18F; оракул exe clock_exe (60 000 случаев) |
| `SaGameCore/Private/GameTimer.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/GangWars.cpp` | CGangWars, CTimer, CTheZones | a | gang_wars | — | общих прогонов нет |
| `SaGameCore/Private/Gangs.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/Garages.cpp` | CGarages, CGarage | a | garages | — | общий фрагмент задан exe: Init L378–391 ≈ Garages.cpp:52–66 — список обнулений полей |
| `SaGameCore/Private/GxtText.cpp` |  | a | cutscene | — | общих прогонов нет |
| `SaGameCore/Private/HandlingConversions.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/HandlingData.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/HandlingNames.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/HeliSearchLight.cpp` | CHeli, CMatrix, CVector | a | heli_searchlight | — | общих прогонов нет |
| `SaGameCore/Private/Hud.cpp` | CPlayerInfo | a | money, player_death, radio | — | общих прогонов нет |
| `SaGameCore/Private/MapData.cpp` |  | a | — | — | общих структурных прогонов нет (макс. 36 ток.) |
| `SaGameCore/Private/MeleeData.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/MenuSystem.cpp` | CMenuSystem, CHudColours | a | shops | — | общих прогонов нет |
| `SaGameCore/Private/MouseTarget.cpp` | CPlayerPed | a | sniper_hud | — | общих прогонов нет |
| `SaGameCore/Private/ObjectPhysicsCollision.cpp` | CPhysical, CObject | a | — | — | общих структурных прогонов нет (макс. 36 ток.) |
| `SaGameCore/Private/ObjectPhysicsForces.cpp` | CPhysical, CTimer | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ObjectPhysicsWorld.cpp` | CObject, CWorld, CPhysical | a | — | — | общих прогонов нет |
| `SaGameCore/Private/PathFind.cpp` |  | a | pathfind, ped_creation_coors, save, traffic_audio | — | общих структурных прогонов нет (макс. 37 ток.) |
| `SaGameCore/Private/PathFindQueries.cpp` |  | a | pathfind, ped_creation_coors, save, traffic_audio | — | общих структурных прогонов нет (макс. 36 ток.) |
| `SaGameCore/Private/PathFindSearch.cpp` |  | a | pathfind, ped_creation_coors, save, traffic_audio | — | общих прогонов нет |
| `SaGameCore/Private/PedBuoyancy.cpp` | CPed, CPlayerPed, CStats | a | — | — | общих структурных прогонов нет (макс. 30 ток.) |
| `SaGameCore/Private/PedDamage.cpp` | CEventDamage, CPedDamageResponseCalculator, CPhysical | a | ped_damage | — | общих прогонов нет |
| `SaGameCore/Private/PedDeath.cpp` | CTaskComplexDie, CTaskSimpleDie, CTaskSimpleDrown | a | — | — | общих структурных прогонов нет (макс. 32 ток.) |
| `SaGameCore/Private/PedFallDamage.cpp` | CPed | a | — | — | общих прогонов нет |
| `SaGameCore/Private/PedFallEvents.cpp` | CPedIntelligence, CEvent, CEventDamage | a | car_hits_ped, ped_combat, ped_events, ped_fall | — | общих прогонов нет |
| `SaGameCore/Private/PedFallTasks.cpp` | CTaskSimpleFall, CTaskSimpleGetUp | a | — | — | общих структурных прогонов нет (макс. 38 ток.) |
| `SaGameCore/Private/PedJumpInternal.h` | CTask, CEvent, CEventInAir | a | — | — | общих структурных прогонов нет (макс. 30 ток.) |
| `SaGameCore/Private/PedJumpSimple.cpp` |  | a | — | — | общих структурных прогонов нет (макс. 39 ток.) |
| `SaGameCore/Private/PedJumpTasks.cpp` | CTaskComplexJump, CTaskComplexInAirAndLand, CTaskManager | a | — | — | общих прогонов нет |
| `SaGameCore/Private/PedPhysicsCollision.cpp` | CPed, CVector | a | — | — | общих структурных прогонов нет (макс. 29 ток.) |
| `SaGameCore/Private/PedPhysicsControl.cpp` | CVector2D, CPhysical | a | — | — | общих прогонов нет |
| `SaGameCore/Private/PedPhysicsInternal.h` | CPhysical, CTimer | a | — | — | общих прогонов нет |
| `SaGameCore/Private/PedPhysicsObjects.cpp` | CObjects, CObject, CPhysical | a | — | — | общий фрагмент задан exe: L351–359 ≈ Physical.cpp:3676–3689 — x + x и z<0 задаёт exe |
| `SaGameCore/Private/PedPhysicsPeds.cpp` | CPhysical | a | — | — | общих прогонов нет |
| `SaGameCore/Private/PedPhysicsWorld.cpp` | CPed | a | — | — | общих прогонов нет |
| `SaGameCore/Private/PedReactionTasks.cpp` | CTaskComplexSmartFleePoint | a | — | — | общих структурных прогонов нет (макс. 35 ток.) |
| `SaGameCore/Private/PedReactions.cpp` | CEventHandler, CVector2D, CGeneral | a | ped_combat, ped_events | — | общих структурных прогонов нет (макс. 36 ток.) |
| `SaGameCore/Private/PedShadows.cpp` |  | a | ped_shadows | — | общих прогонов нет |
| `SaGameCore/Private/PedStats.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/PedStatsTypes.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/PedSwim.cpp` | CTaskComplexInWater, CTaskSimpleSwim | a | ped_swim, swim_control | — | ProcessControlInput переписан по 0x688A90; оракул swim_control (20 000 из 20 000; было 13 781) |
| `SaGameCore/Private/PedWander.cpp` | CPathFind, CTrafficLights, CTaskComplexWander | a | ped_walk_round_object, traffic_lights | — | общих прогонов нет |
| `SaGameCore/Private/PedWeapons.cpp` | CWeapon | a | weapon | — | общих прогонов нет |
| `SaGameCore/Private/Pickups.cpp` | CPickups, CPickup, CWeapon | a-data | pickups | — | таблица данных exe: патроны оружия на улице |
| `SaGameCore/Private/PlanePhysics.cpp` | CPlane | a | boat, plane, plane_runway | — | общих прогонов нет |
| `SaGameCore/Private/PlantMgr.cpp` | CMatrix, CCollisionData | a | plants | — | общий фрагмент задан exe: GenPointInTriangle L176–180 (три строки) |
| `SaGameCore/Private/PlayerControl.cpp` | CPad | a-data | bike, controls, fighter, player_control | — | таблица данных exe: параметры спринта 0x8D2458.. |
| `SaGameCore/Private/PlayerControlMoveAnim.cpp` | CPlayerPed | a | bike, controls, fighter, player_control | — | общих прогонов нет |
| `SaGameCore/Private/PoliceCars.cpp` | CCarAI, CCarCtrl, CGeneral | a | police_cars | — | общих прогонов нет |
| `SaGameCore/Private/PoliceHelis.cpp` | CHeli | a | — | — | общих прогонов нет |
| `SaGameCore/Private/PopCycle.cpp` | CPopCycle, CPopulation | a | popcycle, population | — | общих прогонов нет (макс. 34 токена — таблица exe); проверен оракулами; плашка снята |
| `SaGameCore/Private/PopCycleCars.cpp` | CPopCycle, CPopulation | a | popcycle, population | — | общих прогонов нет (макс. 34 токена — таблица exe); проверен оракулами; плашка снята |
| `SaGameCore/Private/PopCycleSelection.cpp` | CPopCycle, CPopulation | a | popcycle, population | — | общих прогонов нет (макс. 34 токена — таблица exe); проверен оракулами; плашка снята |
| `SaGameCore/Private/Population.cpp` | CPopulation | a | add_to_population, ped_alpha, ped_creation_coors, player_group | — | общих прогонов нет |
| `SaGameCore/Private/PopulationGroups.cpp` | CPopCycle, CPopulation | a | popcycle, population | — | общих прогонов нет (макс. 34 токена — таблица exe); проверен оракулами; плашка снята |
| `SaGameCore/Private/PopulationGroupsCars.cpp` | CPopCycle, CPopulation | a | popcycle, population | — | общих прогонов нет (макс. 34 токена — таблица exe); проверен оракулами; плашка снята |
| `SaGameCore/Private/PopulationGroupsPeds.cpp` | CPopCycle, CPopulation | a | popcycle, population | — | общих прогонов нет (макс. 34 токена — таблица exe); проверен оракулами; плашка снята |
| `SaGameCore/Private/PreviousBriefs.cpp` |  | a | stats_display | — | общих прогонов нет |
| `SaGameCore/Private/Radar.cpp` | CRadar | a | radar_blips, radar_range, stats_display | — | общий фрагмент задан exe: вызов Sprite с теми же аргументами |
| `SaGameCore/Private/RemoveBodyPart.cpp` | CEventDamage, CPed, CGeneral | a | damage_anim | — | общих прогонов нет |
| `SaGameCore/Private/RoadBlocks.cpp` | CRoadBlocks, CVector | a | — | — | общих структурных прогонов нет (макс. 36 ток.) |
| `SaGameCore/Private/ScriptCommandHelpers.h` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsAirborne.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsCharacters.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsCore.cpp` | CRunningScript | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsDrawing.cpp` | CTheScripts, CRGBA, CText | a | — | — | общих структурных прогонов нет (макс. 35 ток.) |
| `SaGameCore/Private/ScriptCommandsEntities.cpp` | CTheScripts | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsInteriors.cpp` | CAudioEngine | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsMap.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsMission.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsMissionSystems.cpp` | CPedGroups, CPedPool, CMessages | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsOddJobs.cpp` | COPCAR, CGeneral | a | — | — | общих структурных прогонов нет (макс. 70 ток.) |
| `SaGameCore/Private/ScriptCommandsPeds.cpp` | CRunningScript | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsPickups.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsPresentation.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsRange.cpp` | CPopulation, CCivilianPed | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsShopScripts.cpp` | CScriptsForBrains, CMissionCleanup, CStreamedScripts | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsShops.cpp` | CMenuSystem, CShopping | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsStory.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsStoryLs.cpp` | CClock | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsStorySweet.cpp` | CPlayerInfo, CWanted | a | — | — | общих структурных прогонов нет (макс. 29 ток.) |
| `SaGameCore/Private/ScriptCommandsTasks.cpp` | CRunningScript | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptCommandsWorld.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptVm.cpp` |  | a | brains, help_box, script_commands, script_drawing, script_vm, shops | — | переписано: UseSwitchJumpTable (L921–930 ≈ TheScripts.cpp:1623–1634, лямбда CheckEntryAndJump) переписан по 0x1561B80 в этой ветке |
| `SaGameCore/Private/ScriptWorld.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptWorldEntities.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptWorldGame.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptWorldOddJobs.cpp` |  | a | odd_jobs | — | общих прогонов нет |
| `SaGameCore/Private/ScriptWorldPresentation.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptWorldShopScripts.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ScriptWorldStory.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/Shopping.cpp` | CShopping | a | shops | — | общих прогонов нет |
| `SaGameCore/Private/Sky.cpp` | CClouds, CBirds, CGeneral | a-data | sky | — | таблица данных exe: вершины птиц 0x8D5280.. |
| `SaGameCore/Private/SpeedFx.cpp` | CPostEffects | a | sniper_hud | — | общих прогонов нет |
| `SaGameCore/Private/Stats.cpp` |  | a | player_group, shops, stats | — | переписано: FindMaxNumberOfGroupMembers (L523–538 ≈ Stats.cpp:333–352) переписан по 0x559A50 в этой ветке |
| `SaGameCore/Private/StatsDisplay.cpp` |  | a-data | stats_display | — | таблица данных exe: 0x55B6F8 |
| `SaGameCore/Private/SurfaceHandlingText.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/SurfaceHandlingText.h` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/SurfaceInfos.cpp` |  | a | lines, vehicle_fx, weapon_fx | — | общих прогонов нет |
| `SaGameCore/Private/SurfaceInfosQueries.cpp` |  | a | lines, vehicle_fx, weapon_fx | — | общих прогонов нет |
| `SaGameCore/Private/TheZones.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/TheZonesQueries.cpp` |  | a | — | — | общих структурных прогонов нет (макс. 28 ток.) |
| `SaGameCore/Private/TheZonesState.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/ThirdParty/stb_vorbis.inl` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/TimeCycle.cpp` | CTimeCycle, CColourSet | a | timecycle_exe, timecycle_frames_comparison | — | переписан по 0x55F4B0..0x5616E0, 0x5BBAC0; оракул timecycle_exe (23 412 случаев); timecycle_upstream_comparison удалён; макс. общий прогон 32 ток. |
| `SaGameCore/Private/TrafficLights.cpp` |  | a | traffic_lights | — | общих структурных прогонов нет (макс. 31 ток.) |
| `SaGameCore/Private/TrafficOccupantModels.cpp` |  | a | — | — | общих структурных прогонов нет (макс. 28 ток.) |
| `SaGameCore/Private/TrafficOccupants.cpp` |  | a | traffic_drivers | — | общих прогонов нет |
| `SaGameCore/Private/VehicleBuoyancy.cpp` | CAutomobile | a | — | — | общих прогонов нет |
| `SaGameCore/Private/VehicleDamage.cpp` | CVehicle | a | vehicle_damage | — | общих прогонов нет |
| `SaGameCore/Private/VehicleFx.cpp` | CGeneral, CVector | a | vehicle_fx | — | общих структурных прогонов нет (макс. 36 ток.) |
| `SaGameCore/Private/VehicleModel.cpp` |  | a | car_car, car_ped_pass, car_tyres, ped_vehicles | — | общих прогонов нет |
| `SaGameCore/Private/VehiclePad.cpp` |  | a | bike_rider, plane, plane_runway | — | общих прогонов нет |
| `SaGameCore/Private/VehiclePhysicsCollision.cpp` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Private/VehiclePhysicsControl.cpp` |  | a | — | — | общих структурных прогонов нет (макс. 29 ток.) |
| `SaGameCore/Private/VehiclePhysicsInternal.h` | CPhysical | a | — | — | общих структурных прогонов нет (макс. 42 ток.) |
| `SaGameCore/Private/VehiclePhysicsObjects.cpp` | CObjects, CPhysical, CVehicle | a | — | — | общих прогонов нет |
| `SaGameCore/Private/VehiclePhysicsPeds.cpp` | CPhysical, CVehicle, CAutomobile | a | — | — | общих прогонов нет |
| `SaGameCore/Private/VehiclePhysicsVehicles.cpp` | CPhysical, CVehicle, CAutomobile | a | — | — | общих прогонов нет |
| `SaGameCore/Private/VehiclePhysicsWheels.cpp` | CPhysical | a | — | — | общих прогонов нет |
| `SaGameCore/Private/VehicleRecording.cpp` |  | a | vehicle_recording | — | общих структурных прогонов нет (макс. 33 ток.) |
| `SaGameCore/Private/VehicleRecordingScript.cpp` |  | a | vehicle_recording | — | общих прогонов нет |
| `SaGameCore/Private/VehicleUpgrades.cpp` | CFileLoader | a-data | — | — | таблица данных exe: префиксы деталей тюнинга |
| `SaGameCore/Private/Wanted.cpp` | CWanted | a | police_pursuit, wanted | — | общих прогонов нет |
| `SaGameCore/Private/WaterLevel.cpp` |  | a | car_water, vehicle | — | общих структурных прогонов нет (макс. 112 ток.) |
| `SaGameCore/Private/WaterRender.cpp` | CWaterLevel | a | water_render, water_render_synthetic | — | общих структурных прогонов нет (макс. 42 ток.) |
| `SaGameCore/Private/Weapon.cpp` | CWeaponInfo | a | weapon_fire | — | общих структурных прогонов нет (макс. 40 ток.) |
| `SaGameCore/Private/WeaponFire.cpp` |  | a | aim_camera, follow_camera, weapon_fire | — | общих структурных прогонов нет (макс. 36 ток.) |
| `SaGameCore/Private/WeaponInfo.cpp` | CAnimManager | a-data | aim_camera, follow_camera, weapon_fx, weapon_info | — | таблица данных exe: ms_aWeaponNames 0x8D6150 |
| `SaGameCore/Private/Weather.cpp` |  | a-data | car_plates, car_tyres, knock_off_bike, loading_screen, ped_creation_coors, ped_speech, police_cars, radio | — | таблица данных exe: ветер по погоде 0x8D5E50.. |
| `SaGameCore/Private/WeatherFx.cpp` | CGeneral, CVector | a | weather_fx | — | общих структурных прогонов нет (макс. 28 ток.) |
| `SaGameCore/Private/WorldRenderer.cpp` |  | a | ped_alpha | — | общих прогонов нет |
| `SaGameCore/Private/WorldScan.cpp` | CWorldScan, CGeneral | a | — | — | общих структурных прогонов нет (макс. 28 ток.) |
| `SaGameCore/Private/WorldStreaming.cpp` | CWorld, CFileLoader, CIplStore | a | — | — | общих прогонов нет |
| `SaGameCore/Private/WorldStreamingRequests.cpp` | CStreaming | a | behind_camera | — | обход DeleteRwObjectsBehindCamera — функция BehindCameraWalk по 0x40D7C0; оракул behind_camera (4 000 из 4 000) |
| `SaGameCore/Public/AnimBlendClump.h` | CAnimBlendClumpData | a | anim, shoulder_bone | — | то же |
| `SaGameCore/Public/AnimBlendHierarchy.h` | CAnimBlendSequence, CAnimBlendHierarchy | a | clothes, cutscene, frontend_menu, script_anim, stats_display | — | общих прогонов нет |
| `SaGameCore/Public/AnimManager.h` | CAnimManager, CAnimBlendAssocGroup | a | anim_manager, drive_by, gang_drive_by, pickups, player_anim_groups, weapon, weapon_fire, weapon_info | — | общих прогонов нет |
| `SaGameCore/Public/AnimManagerMoveAnims.h` | CPlayerPed, CAnimManager, CVehicle | a | anim_manager | — | общих прогонов нет |
| `SaGameCore/Public/AudioBicycle.h` | CAEVehicleAudioEntity | a | bicycle_audio | — | общих прогонов нет |
| `SaGameCore/Public/AudioCollision.h` | CAECollisionAudioEntity, CAudioEngine, CEntity | a | collision_audio | — | общих прогонов нет |
| `SaGameCore/Public/AudioData.h` | CONFIG, CAEBankLoader, CAEBankSlotItem | a | audio_game_data | — | переписано (ADR 0141) |
| `SaGameCore/Public/AudioDecoder.h` | CAEStreamingDecoder, CAEVorbisDecoder | a | audio_game_data | — | переписано (ADR 0141) |
| `SaGameCore/Public/AudioEngine.h` | CAudioEngine | a | audio_engine_behavior | — | макс. 52 ток. против PedIntelligence.h (список геттеров, шум) |
| `SaGameCore/Public/AudioEntities.h` |  | a | gun_audio, weapon_audio | — | переписано (ADR 0141) |
| `SaGameCore/Public/AudioHardware.h` | CAEAudioHardware | a | audio_hardware | — | плашка Plugin-SDK снята |
| `SaGameCore/Public/AudioJackExplosion.h` | CTaskComplexCarSlowBeDraggedOutAndStandUp, CAEPedAudioEntity, CAutomobile | a | jack_explosion_audio | — | общих прогонов нет |
| `SaGameCore/Public/AudioRadio.h` |  | a | radio | — | переписано (ADR 0141); общих прогонов нет |
| `SaGameCore/Public/AudioSoundManager.h` | CAESound, CEntity, CAEAudioEntity | a | sound_manager | — | переписано (ADR 0141) |
| `SaGameCore/Public/AudioSpeech.h` | CAEPedSpeechAudioEntity | a | ped_speech | — | общих структурных прогонов нет (макс. 29 ток.) |
| `SaGameCore/Public/AudioVehicle.h` |  | a | traffic_audio | — | переписано (ADR 0141); общих прогонов ≥ 30 ток. нет |
| `SaGameCore/Public/AudioVehiclePedHit.h` | CPed, CAEVehicleAudioEntity, CAESoundManager | a | vehicle_ped_hit_audio | — | общих прогонов нет |
| `SaGameCore/Public/AudioWeather.h` | CAEWeatherAudioEntity, CWeather, CCullZones | a | weather_audio | — | переписано (ADR 0141) |
| `SaGameCore/Public/Blood.h` | Fx_c, CTaskSimpleDead, CShadows | a | blood, bodies, weapon_fx | — | общих прогонов нет |
| `SaGameCore/Public/BreakObject.h` | BreakManager_c, BreakObject_c, CObject | a | break_objects | — | общих прогонов нет |
| `SaGameCore/Public/BulletImpact.h` | CWeapon | a | bullet_impact | — | общих прогонов нет |
| `SaGameCore/Public/CameraCollision.h` | CCollision, CColCacheEntry | a | camera_collision, camera_near_clip | — | общих прогонов нет |
| `SaGameCore/Public/CameraNearClip.h` | CCamera, CWorld | a | camera_near_clip | — | общих прогонов нет |
| `SaGameCore/Public/CameraTransition.h` | CCamera, CCam, CTimer | a | aim_camera, camera_transition, follow_camera | — | общих прогонов нет |
| `SaGameCore/Public/CarAIMission.h` | CCarCtrl, CAutoPilot | a | car_chase, car_escort, car_heading, car_join, car_route | — | общих структурных прогонов нет (макс. 37 ток.) |
| `SaGameCore/Public/CarCtrl.h` | CFileLoader, CVehicleModelInfo, CCarPathLink | a | cheat, vehicle_fade | — | общих прогонов нет |
| `SaGameCore/Public/CarEnterExit.h` | CVehicle, CVehicleAnimGroup, CTaskSimpleCarOpenDoorFromOutside | a | carjack | — | общих прогонов нет |
| `SaGameCore/Public/CarGenerators.h` | CTheCarGenerators, CCarGenerator | a | — | — | общих прогонов нет |
| `SaGameCore/Public/CarHitsPed.h` | CPed, CCollisionEventScanner, CPedIntelligence | a | car_hits_ped, ped_fall | — | общих прогонов нет |
| `SaGameCore/Public/CarJack.h` | CCarEnterExit, CEventHandler | a | car_line_up, carjack, ped_avoidance | — | общих прогонов нет |
| `SaGameCore/Public/CarLineUp.h` | CTaskUtilityLineUpPedWithCar, CUpsideDownCarCheck, CTaskSimpleCarGetOut | a | car_line_up | — | общих прогонов нет |
| `SaGameCore/Public/CarWeave.h` | CCarCtrl, CVehicle, CRepeatSector | a | car_weave | — | общих структурных прогонов нет (макс. 29 ток.) |
| `SaGameCore/Public/Cheat.h` | CCheat | a | cheat | — | общих прогонов нет |
| `SaGameCore/Public/Clothes.h` | CPedClothesDesc, CClothes | a | clothes | — | общих структурных прогонов нет (макс. 29 ток.) |
| `SaGameCore/Public/ClothesBuilder.h` | CClothesBuilder | a | clothes | — | общих прогонов нет |
| `SaGameCore/Public/ColModel.h` | CColSurface | a | traffic_rails | — | общих прогонов нет |
| `SaGameCore/Public/Collision.h` | CMatrix, CVector, CColPoint | a | collision | — | общий фрагмент задан exe: только сигнатура ProcessColModels |
| `SaGameCore/Public/CollisionTests.h` | CCollision | a | lines | — | общих прогонов нет |
| `SaGameCore/Public/CollisionWorld.h` | CWorld, CSector, CEntity | a | camera_collision, camera_near_clip, collision, lines | — | общих структурных прогонов нет (макс. 32 ток.) |
| `SaGameCore/Public/ControllerConfig.h` | CControllerConfigManager, CPad | a | controls | — | общих прогонов нет |
| `SaGameCore/Public/CopPed.h` | CCopPed, CTaskComplexArrestPed, CTaskSimpleArrestPed | a | — | — | общих структурных прогонов нет (макс. 28 ток.) |
| `SaGameCore/Public/CullZones.h` | CCullZones | a | cullzones_exe | — | общих структурных прогонов нет |
| `SaGameCore/Public/Curves.h` | CCurves, CCollision | a | curves | — | общий фрагмент задан exe: объявления CCurves |
| `SaGameCore/Public/Cutscene.h` | CCutsceneMgr, CCamera, CCam | a | cutscene | — | общих структурных прогонов нет (макс. 33 ток.) |
| `SaGameCore/Public/CutsceneUi.h` | CCamera, CHud, CDraw | a | — | — | общих прогонов нет |
| `SaGameCore/Public/DamageEvent.h` | CWeapon, CEventDamage, CWeaponInfo | a | damage_event | — | общих прогонов нет |
| `SaGameCore/Public/DummyObjects.h` | CDummyObject, CObject, CPopulation | a | — | — | общих прогонов нет |
| `SaGameCore/Public/EntryExits.h` | CEntryExit, CVehicle | a | — | — | общих прогонов нет |
| `SaGameCore/Public/Explosion.h` | CExplosion, CWorld, CBike | a | explosion | — | общих прогонов нет |
| `SaGameCore/Public/Fire.h` | CFire, CFireManager, CCreepingFire | a | area_effect, fire, odd_jobs | — | общих прогонов нет |
| `SaGameCore/Public/FirstPersonCamera.h` | CCam, CTaskSimplePlayerOnFoot, CCamera | a | sniper_camera | — | общих прогонов нет |
| `SaGameCore/Public/FollowCamera.h` | CCam, CCamera, CCollision | a | aim_camera, camera_near_clip, camera_zoom, follow_camera, follow_car | — | общих прогонов нет |
| `SaGameCore/Public/Font.h` | CFont, CSprite2d | a | — | — | общих структурных прогонов нет (макс. 60 ток.) |
| `SaGameCore/Public/FrontendMenu.h` |  | a | frontend_menu, stats_display | — | общих структурных прогонов нет (макс. 37 ток.) |
| `SaGameCore/Public/Fx.h` | FxManager_c, FxSystemBP_c, FxSystem_c | a | fx | — | общий фрагмент задан exe: перечисление имён eFxInfoType |
| `SaGameCore/Public/GameClock.h` | CClock | a | clock_exe | — | переписан; плашка Plugin-SDK снята |
| `SaGameCore/Public/GameLogic.h` | CRestart, CGameLogic, CPlayerInfo | a | ped_events, player_death | — | общих прогонов нет |
| `SaGameCore/Public/GameTimer.h` | CTimer | a | — | — | общих структурных прогонов нет (макс. 31 ток.) |
| `SaGameCore/Public/GangDriveBy.h` | CTaskSimpleGangDriveBy, CCarCtrl, CGangWars | a | gang_drive_by | — | общих структурных прогонов нет (макс. 29 ток.) |
| `SaGameCore/Public/GangWars.h` | CGangWars, CStats | a | gang_wars | — | общих прогонов нет |
| `SaGameCore/Public/Gangs.h` | CGangs, CGangInfo | a | — | — | общих прогонов нет |
| `SaGameCore/Public/GarageCamera.h` | CCamera, CGarages, CGarage | a | garages | — | общих прогонов нет |
| `SaGameCore/Public/Garages.h` | CGarages, CGarage, CStoredCar | a | garages | — | общих структурных прогонов нет (макс. 35 ток.) |
| `SaGameCore/Public/HandlingData.h` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Public/Hud.h` | CHud, CPlayerInfo | a | money, player_death, radio | — | общих прогонов нет |
| `SaGameCore/Public/IkChain.h` | BoneNode_c, IKChain_c, CTaskSimpleIKChain | a | use_gun | — | общих прогонов нет |
| `SaGameCore/Public/JetPack.h` | CTaskSimpleJetPack, CPad | a | jetpack | — | общих прогонов нет |
| `SaGameCore/Public/KnockOffBike.h` | CBike, CEventKnockOffBike, CEventHandler | a | knock_off_bike | — | общих прогонов нет |
| `SaGameCore/Public/LeaveCar.h` | CPlayerInfo, CVehicle, CTaskComplexLeaveCar | a | leave_car | — | общих прогонов нет |
| `SaGameCore/Public/LoadingScreen.h` | CLoadingScreen, CAudioEngine | a | loading_screen | — | общих прогонов нет |
| `SaGameCore/Public/MapData.h` | CFileLoader | a | — | — | общих прогонов нет |
| `SaGameCore/Public/ObbeCamera.h` | CCamera, CCam, CHandShaker | a | obbe_camera | — | общих прогонов нет |
| `SaGameCore/Public/ObjectDamage.h` | CObject, CBaseModelInfo, CAtomicModelInfo | a | object_damage | — | общих прогонов нет |
| `SaGameCore/Public/PathFind.h` |  | a | pathfind, ped_creation_coors, save, traffic_audio | — | общих прогонов нет |
| `SaGameCore/Public/PedAvoidOtherPed.h` | CEventScanner, CEventPotentialWalkIntoPed, CEventHandler | a | ped_avoid_ped | — | общих прогонов нет |
| `SaGameCore/Public/PedClimb.h` | CTaskSimpleClimb, CTaskComplexJump | a | ped_climb | — | общих прогонов нет |
| `SaGameCore/Public/PedCombat.h` | CEventGroup, CEventDamage, CEventHandler | a | ped_combat, ped_events | — | общих прогонов нет |
| `SaGameCore/Public/PedDamage.h` | CEventDamage, CPedDamageResponseCalculator, CPlayerPed | a | ped_damage | — | общих прогонов нет |
| `SaGameCore/Public/PedDecision.h` | CDecisionMakerTypes, CDecision, CDecisionSimple | a | — | — | общих прогонов нет |
| `SaGameCore/Public/PedFall.h` | CPedIntelligence, CEventScanner, CPedGeometryAnalyser | a | car_hits_ped, ped_combat, ped_events, ped_fall | — | общих структурных прогонов нет (макс. 28 ток.) |
| `SaGameCore/Public/PedGeometry.h` | CPedGeometryAnalyser, CTaskComplexWalkRoundCar, CEntity | a | ped_avoid_ped, ped_avoidance | — | общих прогонов нет |
| `SaGameCore/Public/PedJump.h` | CTaskComplexJump, CTaskSimpleJump, CTaskSimpleHitHead | a | bodies, knock_off_bike, ped_climb, ped_jump, ped_swim | — | общих прогонов нет |
| `SaGameCore/Public/PedPhysics.h` | CPed, CPhysical, CWorld | a | bike, car_car, car_ped_pass, contact_lighting, knock_off_bike, objects_move, ped_objects, ped_physics, ped_swim, ped_vehicles | — | общих структурных прогонов нет (макс. 31 ток.) |
| `SaGameCore/Public/PedReactions.h` | CEventGroup, CEventHandler, CEntity | a | ped_combat, ped_events | — | общих прогонов нет |
| `SaGameCore/Public/PedStats.h` |  | a | — | — | общих прогонов нет |
| `SaGameCore/Public/PedWalkRoundObject.h` | CObjectPotentialCollisionScanner, CEventPotentialWalkIntoObject, CEventHandler | a | ped_walk_round_object | — | общих прогонов нет |
| `SaGameCore/Public/PedWander.h` | CPathFind, CTaskComplexWander | a | ped_walk_round_object, traffic_lights | — | общих прогонов нет |
| `SaGameCore/Public/PedWeapons.h` | CPed, CPlayerPed, CPlayerPedData | a | weapon | — | общих прогонов нет |
| `SaGameCore/Public/Pickups.h` | CPickups, CPickup, CPlayerPed | a | pickups | — | общих структурных прогонов нет (макс. 30 ток.) |
| `SaGameCore/Public/PlayerControl.h` | CPad, CTaskSimplePlayerOnFoot, CPlayerPed | a | bike, controls, fighter, player_control | — | общих структурных прогонов нет (макс. 29 ток.) |
| `SaGameCore/Public/PopCycle.h` | CPopCycle, CPopulation | a | popcycle, population | — | общих прогонов нет; плашка снята |
| `SaGameCore/Public/Population.h` | CCamera, CWorld, CPedPlacement | a | add_to_population, ped_alpha, ped_creation_coors, player_group | — | общих прогонов нет |
| `SaGameCore/Public/PopulationGroups.h` | CPopCycle, CPopulation | a | popcycle, population | — | общих прогонов нет; плашка снята |
| `SaGameCore/Public/Radar.h` | CRadar | a | radar_blips, radar_range, stats_display | — | общих структурных прогонов нет (макс. 29 ток.) |
| `SaGameCore/Public/RemoveBodyPart.h` | CEventDamage, CPed, CGeneral | a | damage_anim | — | общих прогонов нет |
| `SaGameCore/Public/SaveGame.h` | CGenericGameStorage | a | save, stats | — | общих прогонов нет |
| `SaGameCore/Public/SaveSystems.h` | CStuntJumpManager, CHudColours | a | — | — | общих прогонов нет |
| `SaGameCore/Public/ScriptVm.h` | CTheScripts, CRunningScript | a | brains, help_box, script_commands, script_drawing, script_vm, shops | — | общих прогонов нет |
| `SaGameCore/Public/ScriptWorld.h` |  | a | brains, shops | — | общих прогонов нет |
| `SaGameCore/Public/ScriptWorldAirborne.h` | CPlaceable, CPhysical, CWorld | a | — | — | общих прогонов нет |
| `SaGameCore/Public/ScriptWorldBase.h` | CMissionCleanup, CTheScripts | a | — | — | общих прогонов нет |
| `SaGameCore/Public/ScriptWorldEntities.h` | CPool, CPlayerInfo, CPlayerPed | a | — | — | общих прогонов нет |
| `SaGameCore/Public/ScriptWorldGame.h` | CMissionCleanup | a | — | — | общих прогонов нет |
| `SaGameCore/Public/ScriptWorldMission.h` | CPlayerPed, CWanted | a | — | — | общих прогонов нет |
| `SaGameCore/Public/ScriptWorldOddJobs.h` | COPCAR, CUserDisplay, CFireManager | a | odd_jobs | — | общих прогонов нет |
| `SaGameCore/Public/ScriptWorldPresentation.h` | CTheScripts | a | — | — | общих прогонов нет |
| `SaGameCore/Public/ScriptWorldShopScripts.h` | CPlayerInfo, CWorld, CPad | a | — | — | общих прогонов нет |
| `SaGameCore/Public/ScriptWorldShops.h` | CMenuSystem, CShopping, CPhysical | a | — | — | общих прогонов нет |
| `SaGameCore/Public/ScriptWorldStory.h` | CTheScripts, CPlayerPed, CVehicle | a | — | — | общих прогонов нет |
| `SaGameCore/Public/ShotInfo.h` | CShotInfo, CWeapon, CPedIntelligence | a | area_effect | — | общих прогонов нет |
| `SaGameCore/Public/SurfaceInfos.h` |  | a | lines, vehicle_fx, weapon_fx | — | общих прогонов нет |
| `SaGameCore/Public/TheZones.h` |  | a | — | — | общих структурных прогонов нет (макс. 34 ток.) |
| `SaGameCore/Public/ThrowProjectile.h` | CTaskSimpleThrowProjectile, CTaskSimplePlayerOnFoot, CWeapon | a | area_effect | — | общих прогонов нет |
| `SaGameCore/Public/TimeCycle.h` | CTimeCycle | a | timecycle_exe | — | переписан; плашка Plugin-SDK снята |
| `SaGameCore/Public/TrafficOccupants.h` | CPopulation, CCarCtrl, CPed | a | traffic_drivers | — | общих прогонов нет |
| `SaGameCore/Public/UseGun.h` | CTaskSimpleUseGun, CPedIK, CTaskSimplePlayerOnFoot | a | use_gun, zelda_weapon | — | общих прогонов нет |
| `SaGameCore/Public/VehicleComponents.h` | CVehicleModelInfo, CWeather | a | vehicle_components | — | общих прогонов нет |
| `SaGameCore/Public/VehicleDamage.h` | CVehicle, CPhysical | a | vehicle_damage | — | общих прогонов нет |
| `SaGameCore/Public/VehicleFx.h` | CSkidmarks, CVehicle, Fx_c | a | vehicle_fx | — | общих прогонов нет |
| `SaGameCore/Public/VehicleModel.h` | CAutomobile, CColSurface | a | car_car, car_ped_pass, car_tyres, ped_vehicles | — | общих прогонов нет |
| `SaGameCore/Public/VehicleOccupantShot.h` | CWeapon, CVehicle, CTaskComplexDieInCar | a | bodies, car_line_up | — | общих прогонов нет |
| `SaGameCore/Public/VehiclePad.h` | CPad, CControllerConfigManager | a | bike_rider, plane, plane_runway | — | общих прогонов нет |
| `SaGameCore/Public/VehiclePhysics.h` | CAutomobile, CVehicle, CPhysical | a | bike, boat, car_car, car_ped_pass, car_tyres, car_water, contact_lighting, ped_vehicles, vehicle, vehicle_fx | — | общих структурных прогонов нет (макс. 33 ток.) |
| `SaGameCore/Public/VehicleRecording.h` | CVehicleStateEachFrame, CVehicle, CVehicleRecording | a | vehicle_recording | — | общих структурных прогонов нет (макс. 30 ток.) |
| `SaGameCore/Public/VehicleRecordingScript.h` | CVehicleRecording, CTheScripts | a | vehicle_recording | — | общих прогонов нет |
| `SaGameCore/Public/WaterLevel.h` |  | a | car_water, vehicle | — | общих прогонов нет |
| `SaGameCore/Public/Weapon.h` | CWeapon, CPed, CAEPedWeaponAudioEntity | a | weapon_fire | — | общих структурных прогонов нет (макс. 32 ток.) |
| `SaGameCore/Public/WeaponFire.h` | CWeapon, CCamera, CGeneral | a | aim_camera, follow_camera, weapon_fire | — | общих прогонов нет |
| `SaGameCore/Public/WeaponFx.h` | Fx_c, CWeapon, CMatrix | a | weapon_fx | — | общих прогонов нет |
| `SaGameCore/Public/WeaponInfo.h` | CWeaponInfo, CTaskSimpleFight | a | aim_camera, follow_camera, weapon_fx, weapon_info | — | общий фрагмент задан exe: имена флагов eWeaponFlags |
| `SaGameCore/Public/Weather.h` | CWeather | a | car_plates, car_tyres, knock_off_bike, loading_screen, ped_creation_coors, ped_speech, police_cars, radio | — | общих прогонов нет |
| `SaGameCore/Public/WorldRenderer.h` | CCamera, CDraw, CRenderer | a | ped_alpha | — | общих структурных прогонов нет (макс. 39 ток.) |
| `SaGameCore/Public/WorldStreaming.h` |  | a | — | — | общих прогонов нет |
| `SaUnreal/Private/SaBootstrapTraffic.cpp` | CStreaming, CCarCtrl | a | — | — | общих прогонов нет |
| `SaUnreal/Private/SaBootstrapVehicle.cpp` | CPad, CCamera | a | — | — | общих структурных прогонов нет (макс. 30 ток.) |
| `SaUnreal/Private/SaCutscene.cpp` |  | a | — | — | общих структурных прогонов нет (макс. 28 ток.) |
| `SaUnreal/Private/SaScriptWorld.cpp` |  | a | — | — | общих структурных прогонов нет (макс. 46 ток.) |
| `SaUnreal/Private/SaVehicle.cpp` | CCustomCarEnvMapPipeline | a | — | — | общих прогонов нет |
| `SaUnreal/Private/SaVehicleContent.cpp` |  | a | — | — | общих прогонов нет |
| `SaUnreal/Public/SaCutscene.h` | CCutsceneMgr | a | — | — | общих прогонов нет |
| `SaUnreal/Public/SaVehicle.h` | CAutomobile | a | — | — | общих прогонов нет |
| `SaUnreal/Public/SaVehicleContent.h` | CBike, CBmx, CDamageManager | a | — | — | общих структурных прогонов нет (макс. 28 ток.) |
