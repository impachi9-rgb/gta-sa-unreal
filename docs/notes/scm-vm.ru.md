# P6: виртуальная машина скриптов SCM (ScriptVm)

Ветка `agent/scm-vm`. Источник истины — дизассемблер `gta_sa.exe` 1.0 US (SHA-256
`237dcd1b…e059`); gta-reversed (`afbc26d7…`) — карта имён и адресов.

## Что перенесено

- `CTheScripts` (`Source/SaGameCore/Public/ScriptVm.h`, `Private/ScriptVm.cpp`): script space
  269 000 байт (первые 200 000 байт `main.scm` + блок миссии 69 000), разбор чанков заголовка
  (used objects, смещения миссий, список streamed scripts), пул из 96 `CRunningScript` и списки
  active/idle в порядке exe (голова idle — ScriptsArray[95]), `LocalVariablesForCurrentMission`,
  таблица SWITCH (двоичный поиск 0x4703C0), `CTheScripts::Process` (0x46A000) в части скриптов:
  TIMERA/TIMERB, выход из цикла, если следующий скрипт стал неактивным.
- `CRunningScript`: все читатели параметров — `CollectParameters` (0x464080),
  `CollectNextParameterWithoutIncreasingPC` (0x464250), `StoreParameters` (0x464370),
  `ReadParametersForNewlyStartedScript` (0x464500), `ReadTextLabelFromScript` (0x463D50),
  `GetPointerToScriptVariable` (0x464790), `GetIndexOfGlobalVariable` (0x156F340),
  `ReadArrayInformation` (0x156E350), `UpdateCompareFlag` (0x4859D0), `UpdatePC` (0x15620B0),
  `Process` (0x469F00), `DoDeathArrestCheck`, `Init` (0x15626B0).
- Команды: управление (WAIT, GOTO, GOTO_IF_FALSE, GOSUB/RETURN, ANDOR, SWITCH_START/CONTINUED,
  START_NEW_SCRIPT, TERMINATE_THIS_SCRIPT, TERMINATE_ALL_SCRIPTS_WITH_THIS_NAME, SCRIPT_NAME),
  переменные и математика 0x0004..0x0099, сравнения 0x0018..0x0046, текстовые метки
  (05A9..05AE, 06D1/06D2), биты (08B4..08C1), миссии (0417 LOAD_AND_LAUNCH_MISSION_INTERNAL,
  00D7, 00D8, 0111, 0112, 0180, 0317, 0318), случайные числа в диапазоне (0208, 0209) и мировые
  команды. Всего 582 команды: все, что используют миссии INITIAL, INITIL2, INTRO, INTRO1, INTRO2
  и SWEET1 (статический разбор их кода — 0 неперенесённых), и все, которых достигают MAIN и его
  потоки от старта игры через INTRO.
- Состояние CTheScripts, которое ведёт VM: `CMissionCleanup` (75 записей, 0xA90850;
  AddEntityToList 0x1565D40, RemoveEntityFromList 0x156E810 — удаляет все совпадения, в том
  числе пустые записи при типе 0, у машины/педа/объекта снимает флаг миссии через
  `ScriptGame::ReleaseMissionEntity`), `StoreVehicleIndex`/`StoreVehicleWasRandom`
  (STORE_CAR_CHAR_IS_IN), `bMiniGameInProgress`/`bDisplayNonMiniGameHelpMessages`, адрес
  пропуска катсцены (0701/0707), START_NEW_STREAMED_SCRIPT (0x156BFB0: база — начало
  streamed script, external, +1 пользователь). Сущности, которые создаёт скрипт миссии
  (машины 1, педы 2, эффекты 4, последовательности 8, decision makers 9, чекпоинты 12),
  попадают в список там же, где их кладёт exe; MISSION_HAS_FINISHED отдаёт список
  `ScriptGame::MissionCleanup(entries)` и очищает его.
- Мировые команды идут через интерфейсы `ScriptWorld.h` (по областям: `ScriptWorldGame.h`,
  `ScriptWorldEntities.h`, `ScriptWorldPresentation.h`): `ScriptGame` (часы, погода,
  статистика, стриминг моделей/анимаций/записей машин, зоны, генераторы машин, пикапы, блипы,
  чекпоинты, теги, гаражи, входы, трюки, мозги скриптов), `ScriptPlayers`, `ScriptPeds`,
  `ScriptObjects`, `ScriptVehicles`, `ScriptTasks` (TASK_*, последовательности),
  `ScriptCamera`, `ScriptText`, `ScriptCutscenes`, `ScriptAudio`, `ScriptEffects`.
  Нейтральные умолчания (`ScriptWorld*.cpp`) сгенерированы по заголовкам. Сущности — скриптовые хэндлы (`CPool::GetRef`),
  каждый пед — свой экземпляр, игроков может быть несколько (правило SA-MP). У каждого метода
  нейтральное поведение по умолчанию; первый вызов неподключённого метода пишется в лог.
- Хост UE (`Source/SaUnreal/Private/SaScriptHost.cpp`): грузит `content/data/script/main.scm` и
  `content/scripts/*.scm` по именам из чанка, запускает MAIN; `CTheScripts::Process` вызывается
  в `SimulationStep` после `CClock` и `CWeather` — один раз на фиксированный шаг 30 Гц
  (`docs/notes/fixed-step.ru.md`); WAIT и TIMERA/TIMERB видят CTimer шага: мс 33/33/34,
  `ms_fTimeStepNonClipped = 50/30`, поэтому таймеры скриптов растут на `(int)(1.6667·20) = 33`
  мс за шаг (на 1 % медленнее часов шага — так же, как exe при ровных 30 FPS). Пока открыто меню
  паузы, шагов нет — скрипты стоят. Подключены часы (SET_TIME_OF_DAY, день недели), погода
  (FORCE_WEATHER_NOW/RELEASE_WEATHER), CRT rand, streamed scripts (STREAM_SCRIPT ничего не
  грузит, HAS_STREAMED_SCRIPT_LOADED — файл найден при старте).
  `-SaNoScripts` отключает скрипты.

## Адресация

Вместо указателей x86 — 32-битные адреса скриптов: [0, 269000) — script space, streamed script
N — `0x40000000 + N·0x100000`. Чтение вне всех областей не трогает память хоста: скрипт
останавливается с записью в лог («fault»). В exe такое читает/пишет постороннюю память.

## Проверки

- `script_vm_executable_comparison`: `tools/prepare_script_vm_oracle.py` генерирует случайные
  программы (математика, сравнения с NOT и ANDOR, массивы с глобальным/локальным индексом,
  строки, таймеры, GOSUB, SWITCH на 1..12 случаев, START_NEW_SCRIPT с аргументами,
  TERMINATE, GENERATE_RANDOM_INT/FLOAT_IN_RANGE с диапазонами до ±3e38 и переполнением int,
  неопределённая команда) и гоняет их через настоящий `CTheScripts::Process` exe в Unicorn
  (CRT rand 0x821B1E — заглушка с LCG MSVC, засеянным номером сценария; порт берёт ту же
  последовательность); после каждого кадра сравнивается дайджест всего состояния (script
  space, параметры, таблица switch, 96 скриптов). 2000 программ, 45 238 кадров — побитово
  совпадают.
- `script_vm_executable_layouts`: для каждой из 582 перенесённых команд (кроме переходов и
  0913, которой нужен загруженный streamed script) строится инструкция по раскладке
  параметров из exe (`tools/scm_exe_commands.py`) — порт съедает ровно столько же байт;
  список команд без case в exe совпадает с портом. `--list` печатает перенесённые команды.
- `script_vm_behavior`: поведение ядра по дизассемблеру (арифметика, условия, NaN, GOSUB,
  SWITCH, аргументы новых скриптов, таймеры, timed-математика, массивы, метки, ошибки).
- `script_vm_behavior` дополнительно: список CMissionCleanup (CREATE_CHAR/DELETE_CHAR в
  миссии, DONT_REMOVE_CHAR без флага миссии), STORE_CAR_CHAR_IS_IN вне миссии,
  START_NEW_STREAMED_SCRIPT, SET_MINIGAME_IN_PROGRESS, округление 0208/0209.
- `script_vm_main_scm_survey`: реальный `main.scm` пользователя 3000 кадров; неперенесённые
  команды пропускаются по раскладке exe и перечисляются. Раннер грузит streamed scripts из
  `content/scripts` (79 из 79). `--live` — мир «как в игре»: игрок 0 играет, сущности получают
  хэндлы и живы, стриминг готов сразу, задачи и записи машин выполнены, катсцена кончается
  через 6 с, beat track загружен; игрок стоит на месте (locate — нет). 30 000 кадров (600 с):
  MAIN, его потоки, INTRO целиком и потоки после неё (introst, int, mob_ran, mob_la1 с кадра
  4116) — **0 неперенесённых команд**. `--live --locate` (любой locate успешен, игрок «везде»)
  запускает все триггеры сразу и уходит в побочные занятия: остаётся 03C5
  CREATE_RANDOM_CAR_FOR_CAR_PARK (поток carprk1), а миссия BLOOD, запущенная на кадре 16, ждёт
  землю на высоте арены (02CE в живом мире отвечает 20) и падает на чтении массива — артефакт
  мира, где все условия выполнены одновременно, а не путь игры. Скрипт, выполнивший за кадр
  миллион команд без WAIT, раннер останавливает с записью в лог.
- `tools/scm_decode.py --check-all`: таблица раскладок декодирует MAIN, 135 миссий и 79 streamed
  scripts (417 426 инструкций) без ошибок.

## В игре: скрипты подключены к хосту (`FSaScriptWorld`)

`Source/SaUnreal/{Public/SaScriptWorld.h,Private/SaScriptWorld.cpp}` реализует интерфейсы
ScriptWorld на системах `ASaBootstrapGameMode` (friend), `Private/SaBootstrapScripts.cpp` — то,
что они просят у game mode. Скрипты идут на шаге 30 Гц после CClock/CWeather, затем
`FSaScriptWorld::Step` (ProcessFade, CMessages::Process, оверлей интерфейса).

- Игрок — CJ: CREATE_PLAYER/SET_CHAR_COORDINATES ставят педа (z ≤ −100 — на землю, поза и
  камера без интерполяции), SET_CHAR_HEADING, IS_PLAYER_PLAYING (создан и жив),
  SET_PLAYER_CONTROL (как при катсцене: шаг не получает клавиш и мыши),
  CAN_PLAYER_START_MISSION, locate/area по реальной позиции (в машине — по `PlayerInVehicle`;
  «stopped» — скорость < 0.01 м за 1/50 с, CPed::IsStopped не перенесён), здоровье.
- Камера: DO_FADE/GET_FADING_STATUS (`sa::CameraFade`; направление 1 — FADE_OUT, к картинке),
  SWITCH_WIDESCREEN (рамки и 5:4), SET_FIXED_CAMERA_POSITION + POINT_CAMERA_AT_POINT,
  CAMERA_SET_VECTOR_MOVE/TRACK (лерп с синус-ease 0x50D350/0x50D430), RESTORE_CAMERA*.
  Оверлей: затемнение — большее из скриптового и катсценного, сообщение — скриптовое, иначе
  субтитр катсцены.
- Катсцены: LOAD/START/HAS_*/CLEAR/WAS_CUTSCENE_SKIPPED → `FSaCutscene` с extra colour
  LoadCutsceneData_preload / DeleteCutsceneData; кнопка пропуска шага идёт в
  `cutsceneSkipPressed` VM (SKIP_CUTSCENE_START).
- Текст: LOAD_MISSION_TEXT, PRINT_NOW/PRINT (CMessages BriefMessages, только переднее
  сообщение — PRINT тоже встаёт вперёд), CLEAR_PRINTS, CLEAR_THIS_PRINT. PRINT_BIG, PRINT_HELP,
  DISPLAY_TEXT (титры INTRO) — умолчания с записью в лог (большие сообщения, окно помощи и
  скриптовый текст в интерфейсе не перенесены).
- Стриминг: модели, спецперсонажи, анимации грузятся при загрузке уровня — запрос готов сразу.
- Машины: CREATE_CAR — припаркованный `ASaVehicle` по `maps/VEHICLES.IDE` (тип car), без
  динамики; координаты/курс/locate/IS_VEHICLE_ON_ALL_WHEELS. Педы скрипта — см. ниже. Оружие, которое выдаёт скрипт, —
  только учёт владения (HAS_CHAR_GOT_WEAPON). Блипы — хэндлы без отрисовки.
- Педы скрипта (отрисовка, задачи, последовательности), записи машин, поезд миссии и beat
  track подключены — `docs/notes/script-entities.ru.md`. Не перенесено, с ошибкой в логе:
  прочие не-автомобили в CREATE_CAR, слоты mission audio, задачи вождения и боя педов скрипта.
- Отладка: `-SaScriptTrace=<скрипт>` — каждая команда с адресом; в лог пишутся старт/конец
  потоков скриптов и раз в 10 с адрес скрипта миссии; `-SaLaunchMission=<id>@<мс>` —
  тестовый запуск миссии, как её поток-триггер ($1636 = 1, LOAD_AND_LAUNCH_MISSION_INTERNAL),
  когда миссия не идёт.

### Offscreen (упакованная GroveProbe, `-RenderOffscreen`)

- Старт игры → INTRO целиком: PROLOG1 (22.4 с), PROLOG3 (80.1 с), сцена с машиной Свита
  (машина copcarla создана; записи 706/707, поезд и BMX — «not ported yet»), INTRO кончается
  на 174.4 с, стартуют introst, int, mob_ran, mob_la1. Неперенесённых команд нет (0A03
  IS_GANG_WAR_FIGHTING_GOING_ON и 010F IS_WANTED_LEVEL_GREATER добавлены по exe).
- INTRO1 («Big Smoke») запускается маркером потока INT ($1836..$1844) и сама — поездка на
  BMX: блок — велосипеды. INTRO2 и SWEET1 стоят за ней в цепочке.
- SWEET1 тестовым запуском (`-SaLaunchMission=13@180000`): катсцена SWEET1A, CJ на месте,
  Greenwood Свита создан, управление отдано, миссия ждёт цели «довезти Свита до 2089,−1649»
  (0x031998) и не проваливается 120 с. Дальше нужны посадка игрока в машину скрипта и
  вождение её, Свит как нарисованный пед с ИИ, баллончик в руках CJ и теги (CTagManager).
- Провал/повтор SWEET1 не проверен: смерти и возрождения игрока (CRestart,
  `playerRestartingAfterDeathOrArrest`) в хосте нет; ветка провала по потере баллончика
  отработала (до учёта оружия миссия падала по HAS_CHAR_GOT_WEAPON на M_FAIL и очищалась
  MISSION_HAS_FINISHED).

## Отклонения от exe (явные)

- Чтения/записи вне script space, локальных переменных и streamed scripts, деление на ноль,
  INT_MIN/-1, переполнение стека GOSUB, RETURN с пустым стеком, более 32 параметров,
  неперенесённая команда — скрипт останавливается и пишется в лог (в exe — порча памяти или
  падение). Неперенесённая команда останавливается на своём опкоде.
- `ReadTextLabelFromScript`: pascal-строка длиннее буфера в exe переписывает стек вызывающего;
  порт читает байты и отбрасывает лишние.
- 16-байтная метка из 8-байтного источника без NUL (статическая короткая строка, короткая
  переменная): exe копирует хвост из неинициализированного буфера в стеке обработчика —
  невоспроизводимо; порт копирует нули. Оракул такие случаи не генерирует.
- `LOAD_AND_LAUNCH_MISSION_INTERNAL`: mission packs (`NumberOfExclusiveMissionScripts`,
  MPACK) не поддерживаются — скрипт останавливается с записью в лог.
- ShutdownThisScript: освобождение педа у script brain — задача системы педов (ещё не
  перенесена).
- Script things (последовательности, эффекты, decision makers, чекпоинты): хэндлы
  (`CTheScripts::GetNewUniqueScriptThingIndex`, уникальный id в старших 16 битах) выдаёт
  система-владелец через интерфейс; VM их только хранит и кладёт в список очистки.
- STORE_CAR_CHAR_IS_IN для педа без машины: exe берёт `CPool::GetRef(nullptr)` и читает
  `m_nCreatedBy` по нулевому указателю; порт спрашивает `GetCreatedBy` у мира (умолчание 0 —
  ничего не меняется).
- START_NEW_STREAMED_SCRIPT и GET_NUMBER_OF_INSTANCES_OF_STREAMED_SCRIPT: streamed scripts в
  порте лежат в порядке чанка main.scm, поэтому индекс скрипта и есть «proper index»
  (`CStreamedScripts::GetProperIndexFromIndexUsedByScript`); для незагруженного или
  неизвестного индекса exe читает/пишет мимо массивов — порт останавливает скрипт
  (START_NEW_...) или отвечает 0 (GET_NUMBER_...).
- GENERATE_RANDOM_FLOAT_IN_RANGE считается как x87 с PC=24 (`RoundX87Single`: мантисса 24
  бита, порядок расширенный — 6e38 в промежутке не переполняется), как во всех оракулах проекта.

## Особенности exe, которые порт сохраняет

- TIMERA/TIMERB растут на `(int)(ms_fTimeStepNonClipped · 0.02 · 1000)` — не на ms_fTimeStep
  (gta-reversed пишет GetTimeStepInMS).
- `START_NEW_SCRIPT` с отрицательной меткой запускает скрипт со смещения 79 (номер команды из
  аргумента обработчика).
- `CRunningScript::Init` копирует «noname» вместе с NUL — восьмой байт имени остаётся от
  прошлого скрипта.
- Индекс локального массива усекается до 16 бит, глобального — нет.
- Длина pascal-строки знаковая: 128+ не копирует ничего.
- `ABS` для float меняет знак только у значений меньше нуля (-0.0 и NaN не трогает).
- Команда без case в exe завершает кадр скрипта, IP — сразу после опкода.
- `SET_ON_MISSION_FLAG` пропускает байт типа и берёт 16-битное смещение любой переменной.
- `GET_CITY_PLAYER_IS_IN` читает игрока, но возвращает текущий уровень (0xBA6718).
- `TERMINATE_ALL_SCRIPTS_WITH_THIS_NAME` завершает и сам выполняющий скрипт, который всё равно
  доигрывает кадр.

## Что дальше

- Подключить интерфейсы к системам по мере их переноса: игрок/педы (P4), машины (P5),
  объекты, камера и затемнение, текст (HUD-сессия), катсцены (`agent/cutscenes`), звук
  (`agent/audio`), генераторы машин и население (`agent/world-streaming`).
- Подключить к UE-хосту системы, которых ждут INTRO и INTRO1: катсцены (в игре INTRO стоит на
  HAS_CUTSCENE_LOADED, пока `ScriptCutscenes` — умолчание), стриминг моделей
  (HAS_MODEL_LOADED), педы и машины по хэндлам, задачи, камера, текст.
- Следующие миссии: SWEET1B — 19 неперенесённых команд (01E7 03BA 052C 056D 05C9 0631 06C9
  07B4 07CB 0829 084D 0864 087E 08AD 097A 09A8 09B5 09DD 0A20); побочные потоки — 03C5.
- Сохранение/загрузка (`CTheScripts::Save/Load`) — вместе с новыми saves (P8).
