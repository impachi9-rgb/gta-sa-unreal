# Сущности скриптов: педы, записи машин, поезд миссии, beat track

Ветка `claude/script-entities-081840`. Эталон — gta_sa.exe 1.0 US; gta-reversed — только карта
имён. Цель — чтобы педы, машины и поезд, которые создают INTRO, INTRO1, INTRO2 и SWEET1, были
настоящими: рисовались, двигались и отвечали скриптам по состоянию, а не «сразу готово».

## Какие команды используют первые миссии

Список снят с `main.scm` пользователя, а не угадан: `tools/scm_mission_commands.py <main.scm>
<commands.tsv> <eScriptCommands.h> INTRO INTRO1 INTRO2 SWEET1 --per-mission --filter
'CHAR|TASK|RECORD|TRAIN|MISSION_AUDIO|BEAT|SEQUENCE|PLAYBACK|ANIM'` (линейный разбор блоков
миссий с раскладкой параметров из exe, имена из gta-reversed). Задачи (`TASK_*`), которые
встречаются в этих четырёх миссиях: 04EB, 05BA, 05CA, 05CB, 05CD, 05D1, 05D2, 05D3, 05D8,
05DE, 05E2, 0603, 0605, 0622, 0633, 0634, 0639, 0668, 0673, 0677, 06A8, 06E1, 070A, 0713,
072A, 0812; последовательности 0615/0616/0618/061B/0643/0646; статус 062E; взгляд 05BF,
05C0, 06A9 (это команды педов, не задачи).

## Что перенесено

### Ядро (`Source/SaGameCore`)

- `CAnimManager::BlendAnimation(clump, hierarchy, flags, delta)` (0x4D4410,
  `AnimManagerClump.cpp`) — клип любого загруженного блока по иерархии, как его ставит
  `CTaskSimpleRunNamedAnim`/TASK_PLAY_ANIM. Перенесено по дизассемблеру: последний в списке
  совпавший клип побеждает; остальные клипы того же «частичного» вида гаснут
  (`-(blend·delta)`, не быстрее −0.05; запись только если быстрее текущего гашения, для полного
  клипа или для частичного клипа **того же стримового блока**, блок 0 «ped» исключён —
  0x4D44B7); новый клип получает флаги вызывающего и `kAnimBlockReferenced`
  (ReferenceAnimBlock 0x4CEA50). Для этого у `AnimBlendHierarchy` появилось
  `animBlockId` (+0xC), его ставит `LoadAnimBlock`.
- `ScriptPedTasks.h/.cpp`: запись скриптовой задачи педа (`CPedScriptedTaskRecord`, команда,
  статус), последовательности (`CTaskSequences`: 64 слота по 8 задач, задача с педом −1 — в
  открытую последовательность, повтор, прогресс) и параметры, которые строит case команды:
  `TASK_GO_STRAIGHT_TO_COORD` (0x4907CE) — время −2 без таймера
  (`CTaskComplexGoToPointAndStandStill`, радиус 0.5 из 0x86FC84), −1 → 20 000 мс (0x86FC8C),
  иначе своё время.

### Хост (`Source/SaUnreal`)

- `SaScriptEntities.h` — сущности скриптов (педы, машины, состояние записи каждой машины на
  куче), `SaScriptPeds.cpp` — `FSaScriptPedHost`, `SaScriptWorld.cpp` — интерфейсы ScriptWorld.
- **Педы скрипта** (CREATE_CHAR, CREATE_CHAR_INSIDE_CAR, CREATE_CHAR_AS_PASSENGER): рисуются
  кодом окружающих педов (`SpawnAmbientPed`: меш модели, клумпа, клипы CAnimManager, поза между
  шагами). Позиция — центр педа: z ≤ −100 — земля, плюс 1 м (как у игрока). Педы спецперсонажей:
  LOAD_SPECIAL_CHARACTER регистрирует имя (`sweet`, `smoke`, …) как модель отрисовки с группой
  анимаций слота из PEDS.IDE; HAS_SPECIAL_CHARACTER_LOADED / HAS_MODEL_LOADED ждут меш модели
  педа (асинхронное чтение), остальные модели загружены сразу. В машине пед сидит в кресле с
  клипом посадки (`AddInCarAnimation`), как пассажиры трафика.
  SET_CHAR_COORDINATES, SET_CHAR_HEADING, WARP_CHAR_INTO_CAR(_AS_PASSENGER),
  WARP_CHAR_FROM_CAR_TO_COORD, CLEAR_CHAR_TASKS(_IMMEDIATELY), IS_CHAR_PLAYING_ANIM,
  GET_CHAR_ANIM_CURRENT_TIME, REQUEST_ANIMATION (блок `content/anims/<блок>.glb`).
- **Задачи** выполняет хост на нарисованном педе:
  STAND_STILL (по времени), GO_STRAIGHT_TO_COORD и GO_TO_COORD_ANY_MEANS (шаг/бег/спринт по
  move state, движение — смещение корня клипа, `PedAnimShiftToWorld`), FOLLOW_POINT_ROUTE
  (FLUSH_ROUTE/EXTEND_ROUTE, 8 точек), GOTO_CHAR_OFFSET (по времени), TURN_CHAR_TO_FACE_CHAR,
  PLAY_ANIM и PLAY_ANIM_NON_INTERRUPTABLE (через 0x4D4410, конец по длине клипа или времени,
  lockFinal оставляет последний кадр), ENTER_CAR_AS_DRIVER/PASSENGER (дойти до машины, затем
  в кресло; по истечении времени — сразу в кресло), WARP_CHAR_INTO_CAR_AS_DRIVER, LEAVE_CAR,
  LEAVE_ANY_CAR, LEAVE_CAR_IMMEDIATELY (пед ставится у двери), WANDER_STANDARD
  (`sa::PedWander` по путям педов), последовательности и GET_SCRIPT_TASK_STATUS /
  GET_SEQUENCE_PROGRESS по записи.
- **Записи машин**: REQUEST_CAR_RECORDING, HAS_CAR_RECORDING_BEEN_LOADED, REMOVE_CAR_RECORDING,
  START_PLAYBACK_RECORDED_CAR, STOP_PLAYBACK_RECORDED_CAR, IS_PLAYBACK_GOING_ON_FOR_CAR,
  SET_PLAYBACK_SPEED — через `sa::VehicleRecordingScript` на общем `CarRecordings`
  (`content/recordings/carrecNNN.rrr`, только чтение). У каждой машины скрипта своё
  `VehicleRecordingCar`; `StepCarRecordings` теперь идёт раз в шаг и без тестовой машины
  (`-SaVehicle`). Машина с записью: `PreRender` (колёса), снимок кадра на шаге, отрисовка
  между шагами (`FSaScriptWorld::Draw`). Конец миссии (CMissionCleanup) останавливает
  воспроизведение машин миссии (`CleanUpVehicle`).
- **Поезд миссии**: CREATE_MISSION_TRAIN — case 0x497F85:
  `CTrain::CreateMissionTrain(pos, direction != 0, type, &train, nullptr, -1, -1, true)`, хэндл —
  локомотив; вагоны рисует и ведёт `SaBootstrapTrains.cpp`. DELETE_MISSION_TRAINS
  (`RemoveMissionTrains`), SET_TRAIN_SPEED, SET_TRAIN_CRUISE_SPEED, SWITCH_RANDOM_TRAINS
  (`bRandomTrains`).
- **Beat track**: PRELOAD_BEAT_TRACK (0x507F40), GET_BEAT_TRACK_STATUS (0x507170, MOVSX),
  PLAY_BEAT_TRACK (0x507180, не «mission complete»), STOP_BEAT_TRACK (0x5071A0 →
  StopCutsceneTrack с ожиданием) — `sa::AudioEngine` хоста. Без звука (`-nosound`,
  `-SaNoAudio`) — прежние ответы и одна запись в лог.

## Что не перенесено (лог один раз)

- Задачи, которые хост не выполняет — запись живёт один шаг, затем статус 7, в логе
  «... is not carried out yet»: TASK_CAR_DRIVE_TO_COORD (05D1), TASK_CAR_DRIVE_WANDER (05D2),
  TASK_CAR_MISSION (06E1), TASK_DRIVE_BY (0713), TASK_KILL_CHAR_ON_FOOT (05E2),
  TASK_KILL_CHAR_ON_FOOT_WHILE_DUCKING (0634), TASK_SHOOT_AT_COORD (0668),
  TASK_DIVE_AND_GET_UP (0673), TASK_TOGGLE_DUCK (04EB), TASK_CHAT_WITH_CHAR (0677),
  TASK_PICK_UP_OBJECT (070A). Вождение машин скриптовыми водителями (CCarAI) нет вовсе.
- Задачи игроку (педа 1) не выполняются; WARP_CHAR_INTO_CAR / WARP_CHAR_FROM_CAR_TO_COORD
  для игрока — «not ported yet».
- TASK_LOOK_AT_CHAR/VEHICLE/COORD (IK головы), START/STOP_CHAR_FACIAL_TALK, SET_ANIM_GROUP_FOR_CHAR,
  decision makers, отношения, оружие в руках педа скрипта — умолчания с записью.
- LOAD_MISSION_AUDIO и остальные слоты mission audio (CAEScriptAudioEntity, банки миссий) —
  в ядре звука их нет; отвечают «загружено/закончено», первая запись — ошибка в логе.
- Физика педа скрипта: он не CPed мира педов (нет столкновений, гравитации, событий, урона),
  стоит на земле коллизии. MARK_CHAR_AS_NO_LONGER_NEEDED и конец миссии педа не освобождают
  (в exe он становится случайным и потом удаляется населением).
- Машина с записью не проходит свой ProcessControl/столкновения между восстановлениями (как и
  в `vehicle-recording.ru.md`); режим AI записи стоит. Машины не-автомобили в CREATE_CAR — как
  раньше, без актора и без записи.

## Отклонения (записаны, не тихие)

- Движение к точке: поворот сразу на цель (без скорости поворота PedStats), прибытие — по
  радиусу задачи в плоскости xy; замедление (2.0, 0x86FC88) не перенесено. То же решение, что у
  блуждающих педов.
- Посадка/высадка: без дверей и анимаций, пед ставится в кресло (в радиусе 2.5 м) или у двери
  (1.5 м вбок).
- GOTO_CHAR_OFFSET: точка — смещение на радиус по мировому углу, а не по курсу цели (не
  проверено по exe).
- TASK_PLAY_ANIM: флаги клипа — Playing и Looped по аргументу; как
  `CRunningScript::PlayAnimScriptCommand` (0x1569460, защищённая область) строит остальные
  флаги и lockX/lockY — не прочитано; смещение корня именованного клипа педа не двигает.
- Статус задачи: 0 в шаг выдачи, затем 1 (TASK_ASSOCIATED); состояний PRIMARY/GROUP/BRAIN
  нет. Скрипты сравнивают с 7 — это совпадает.
- SET_CHAR_COORDINATES для педа в машине вынимает его из машины (exe двигает машину).
- Пед, которого нельзя нарисовать (нет cooked-меша, его машина не нарисована, нет стримового
  мира), не может идти клипом: задачи «дойти» ставят его в точку, TASK_PLAY_ANIM кончается
  сразу (запись в лог один раз) — чтобы миссия не ждала вечно.

## Проверки

- `anim_manager_executable_comparison` (оракул `tools/prepare_anim_manager_oracle.py`):
  добавлены блок `gangs`, 7 клипов (3 из «ped», 4 из «gangs», целые и частичные), 12 наборов
  флагов, 40 случайных сценариев и 2 фиксированных на края 0x4D44A8 — 1625 вызовов 0x4D4410 в
  exe через Unicorn; всего 105 сценариев, 11 986 операций, 1 616 693 проверки, 0 расхождений.
  Прежние 60 случайных сценариев идут с прежним генератором (с удалениями в новом потоке
  оракул exe падает в RpAnimBlendClumpUpdateAnimations — не связано с 0x4D4410, новые сценарии
  без удалений).
- Мутации (`tools/mutation_check.py tests/data/anim_named_blend_mutations.json`): 10 из 10
  пойманы.
- `script_ped_tasks_behavior` — поведение записей и последовательностей (без exe).
- Ядро собрано (`cmake --build build/headless --config Release`), цель Unreal
  `SaUnreal Win64 Development` собрана.
- **Не проверено**: игра не запускалась (по брифу). Сценарий `script-entities` добавлен в
  `tools/scenarios.json` (ожидает строки CREATE_CHAR, REQUEST/START_PLAYBACK 706/707,
  CREATE_MISSION_TRAIN и запрещает прежние «not ported yet» этих команд), но не запускался.
  Как выглядят педы, ходьба, посадка и записи в кадре — не видено. Поведение задач хоста
  оракулом не покрыто (нет изолируемой функции exe — задачи держатся на CPedIntelligence).

- Сценарий `script-entities` (баг 142) шёл с `-SaCutsceneSkipAt=3000`. Пропуск PROLOG1 делает
  `WAS_CUTSCENE_SKIPPED` (0x056A) истинным, и сам INTRO (миссия 2, локальный 0x2EA) ставит $21412 = 1
  и прыгает к ожиданию BMX (0x1A33 и цикл 0x2663: `IS_CHAR_IN_CAR` игрока в BMX) — мимо полицейских,
  записей 706/707 и поезда. Это код `main.scm` (оригинал, тот же хеш, что у чистой игры), не порт.
  Сценарий теперь без пропуска: CREATE_CHAR, REQUEST/START_PLAYBACK 706/707 и CREATE_MISSION_TRAIN — на
  ~107 с из 200. Адреса из лога (`mission intro at 0333B6`) разбирает
  `tools/scm_decode.py --mission 2 --from 0333A0`.

## Инструменты

- `tools/scm_mission_commands.py` — команды миссий по именам с числом использований.
- Не хватает: оракула задач педа (CTaskComplexGoToPointAndStandStill и др.) — для него нужен
  перенос CPedIntelligence/CTaskManager для педов скрипта.
