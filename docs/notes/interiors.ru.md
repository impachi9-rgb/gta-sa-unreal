# Интерьеры: входы/выходы (CEntryExit) и звук миссий

Ветка `agent/interiors`. Источник истины — дизассемблер `gta_sa.exe` 1.0 US; gta-reversed — карта
имён. Часть функций менеджера входов прыгает в защищённую секцию exe (0x156xxxx), Ghidra их не
декомпилирует; они прочитаны дизассемблером там, где это указано.

## Входы/выходы (`Source/SaGameCore/Private/EntryExits.cpp`)

| Функция exe | Адрес | Что перенесено |
|---|---|---|
| CEntryExitManager::Init | 0x43F880 → 0x156A6F0 | сброс состояния, глубины стека и доступа к домам для краж, пустой пул на 400 записей |
| CEntryExitManager::Update | 0x440D10 | конусы маркеров (список для C3dMarkers), запуск перехода, ход перехода, состояния 3 → 4 → 0 |
| CEntryExit::TransitionStarted | 0x43FFD0 | проверки доступа, машины (`+0x590`: 0 — весь род автомобилей, включая вертолёты и самолёты; 9 — мотоциклы и BMX), флаг IS_BIG (`+0xCC & 8`), точка появления и обратная ссылка до `CanPlayerStartMission`, `bEnteredWithoutExit`, `ms_bWarping`, подход и фиксированная камера |
| CEntryExit::TransitionFinished | 0x4404A0 | обе ветки: «пара/машина» (затемнение 0,5 с) и «пешком» (смена area сразу, ждёт конца подхода, затемнение 1 с), телепорт, `m_pEnex`, extra colour неба, курс, возврат картинки за 1 с, награда-магазин, `bDeleteEnex`, food date |
| CTaskComplexGotoDoorAndOpen (без двери) | 0x66BD40, 0x66C1F0 | `CTaskSimpleGoToPoint(PEDMOVE_WALK, точка, 0.5)`, прерывание через 1000 мс |
| CEntryExitManager::LinkEntryExit / встроенная копия в AddOne | 0x43F050 / 0x43FCEC | обратная ссылка ставится, только если у партнёра **нет** ссылки |
| CEntryExitManager::PostEntryExitsCreation | 0x43F0A0 → 0x15631C0 | связывание пар, чей партнёр загружен позже (CGame::Init2) |
| SWITCH_ENTRY_EXIT | 0x156AE10 → 0x43EF20 → 0x15615C0 | `bEnableAccess` у всех входов с именем (`_strnicmp`, 8 символов) |
| AddEntryExitToStack, GetEntryExitToDisplayNameOf | 0x43E410, 0x43E650 | по gta-reversed (тела в защищённой секции); имя зоны интерьера |

Как это выглядит у дома CJ: уличный маркер `CARLS` (LAe2.IPL, флаг 4) связан с интерьерным
(int_LA.IPL, area 3, небо 12). До выхода больше 10 м, поэтому `TransitionStarted` сразу ставит
маркеру `bUnknownPairing` навсегда и выходит **до** флага пэда: управление не блокируется, подхода
и камеры нет. Дальше шаги: затемнение 0,5 с (состояние 2) → конец затемнения (3) → телепорт.
Подход к двери и фиксированная камера бывают только у пар ближе 10 м.

### Отличия от exe и что не перенесено

- Порядок обхода: exe берёт маркеры из списков quad tree, порт — пул по индексам. Если игрок стоит
  в двух маркерах сразу, переход может начаться с другого.
- Двери (`FindNearestDoor`, 10 м) не перенесены: у порта нет объектов-дверей, всегда ветка без двери
  (логируется один раз).
- Конусы маркеров ставятся через `markers3d::PlaceMarkerCone` (баг 249, docs/notes/collision-probe.ru.md).
- Хост не делает: `SetAreaCodeForVisibleObjects`
  (объекты старой area пропадают сразу при смене), `CHud::SetZoneName`, `FindValidTeleportPoint`,
  `CPopulation::RemoveAllRandomPeds`, `RequestAmbientPeds/GenerateAmbientPeds`, `InteriorManager_c`,
  `CAudioZones::Update`, `CGarages::CloseHideOutGaragesBeforeSave`, `CRubbish::SetVisibility`,
  `CShopping::LoadShop` у наградных интерьеров, `WarpGangWithPlayer`, `ProcessStealableObjects`,
  предмет в руках, `CEventAreaCodes` группе. Каждое пишется в лог один раз (`LogSaInteriors`).
- `CanPlayerStartMission` на хосте — «игрок есть» (без проверки розыска; CWanted у сессии миссий).
- `ms_bDisabled` нет: ни одна команда его ещё не ставит.
- Предупреждение: gta-reversed ставит обратную ссылку в `LinkEntryExit` при обратном условии;
  прежний порт повторял эту ошибку — исправлено по exe.

## Звук миссий (`Source/SaGameCore/Private/AudioScript.cpp`)

- `CAEAudioUtility::GetBankAndSoundFromScriptSlotAudioEvent` (0x4D9CC0): id < 1800 — нет звука;
  1800..1999 — весь банк из таблицы 0x8AD890 (200 значений как в exe: только первые 30 — банки,
  дальше exe читает соседние данные); id ≥ 2000 — банк `floor((id − 2000) · 0.005f) + 0x93`,
  звук `(id − 2000) % 200`; 0xFFFF — банк 0x123 со звуком `2 · (slot % 2)`. Произведение
  округляется один раз до 24 бит (FILD + FMUL при PC24), как в игре: перевод в float до умножения
  давал 177 расхождений на больших id.
- `CAEScriptAudioEntity` — слоты 0..3 = банковые слоты 26..29: `PreloadMissionAudio` (только
  если слот свободен), `GetMissionAudioLoadingStatus` (1 и для пустого слота), `PlayLoadedMissionAudio`
  (громкость из EventVol.dat, −100 для 0xFFFF; у слотов 0–1 −128 → 6 дБ и флаги unduckable,
  incompressible, smooth ducking; без позиции и при (0,0,0) — front end в (0,1,0); max distance 2),
  `IsMissionAudioSampleFinished` (слоты 0–1 — по концу звука, 2–3 — по банковому слоту),
  `ClearMissionAudio`, позиция и привязка к педу, часть `UpdateParameters` для слотов.
- Команды передают слот 1..4, exe берёт `(uint8)slot − 1` (0x4851B2): слот 0 — 255, игнорируется.
- 0x03D7 SET_MISSION_AUDIO_POSITION — новая команда (`ScriptCommandsInteriors.cpp`, C4, case 0x4853E2).
- Не перенесено: звуки скрипта по событиям (`ProcessMissionAudioEvent`, гудки, `PlayResidentSoundEvent`,
  `Service` с петлёй мини-игры), `REPORT_MISSION_AUDIO_EVENT_*`. Отличие: `SetMissionAudioPosition` и
  привязка в exe не проверяют номер слота (запись за массив при 255), порт такой слот пропускает.
- Субтитры диалогов: время показа задаёт сам скрипт (PRINT_NOW с длительностью, затем ожидание
  HAS_MISSION_AUDIO_FINISHED); раньше слоты отвечали «загружено и кончилось» сразу, теперь скрипт
  ждёт реальный звук.

## Проверки

- `entry_exit_init_executable_comparison` проверяет уже реализованный `Init`
  ([задача #15](https://github.com/sonochiwa/gta-sa-unreal/issues/15)). В Unicorn исполнены
  обе исходные функции создания пула и квадродерева, выделение памяти заменено буфером оракула.
  Для состояния перехода, глубины стека, флага доступа к домам, числа занятых записей и
  вместимости получено `0 0 0 0 400`. Ядро проверено после запуска синтетического перехода
  и заполнения стека. Пойманы три намеренные ошибки: сохранение старого пула, сохранение
  глубины стека и вместимость 401. Флаг `ms_bDisabled` и внутренности квадродерева не сравнивались.
  Достаточно `SA_ENTRY_EXIT_INIT_EXE`, сконвертированные данные и Unreal не нужны.



- `entry_exit_behavior`: пары, связывание (в т. ч. PostEntryExitsCreation и обратная ссылка по exe),
  SWITCH_ENTRY_EXIT, дальняя пара дома CJ шаг за шагом, ближняя пара (подход, камера, 1000 мс,
  смена area до затемнения), машины, отказы, конусы, food date и `bDeleteEnex`. Ожидания из
  дизассемблера; оракула Unicorn нет — функции зовут мир.
- `mission_audio_behavior`: таблица, слоты на синтетической установке (загрузка, игра, конец, громкость,
  флаги, привязка, очистка).
- `mission_audio_executable_comparison` (`SA_MISSION_AUDIO_EXE`, `tools/prepare_mission_audio_oracle.py`):
  12 697 случаев побитно; 4 намеренные поломки (база банка, модуль, граница 2000, двойное
  округление) — пойманы все 4. CRT `floor` в Unicorn заменён `math.floor`.
- Сценарии `enter-cj-house` (вход в дом CJ без скриптов, кадр интерьера) и `cutscene-interior`
  (intro1a в area 3, кадры 3, 15, 40 с) — добавлены, координатор запускает их пакетом.

## Баг 203 (чёрный экран в кат-сцене с фото матери, intro1a)

Что проверено за кадром (пакет ветки, `-SaCutsceneShots` теперь снимает и кат-сцены скриптов):

- intro1a в area 3 без скриптов: днём (12:00) интерьер дома CJ, CJ с фото — рисуется; без педа и
  с CJ-педом на улице у дома (стриминг от позиции игрока, как в игре) — одинаково.
- В 21:00 (время из лога пользователя) интерьер темнее (ночной prelight зданий), но не чёрный.
  С оригиналом не сверено.
- Со скриптами интерьерная кат-сцена prolog1 (area 14) рисуется.
- Лог пользователя: перед intro1a скрипт ставит area 3 и LOAD_SCENE в интерьере (1655 инстансов),
  DO_FADE 0 → цвет, затем DO_FADE 1 с → картинка — как перед prolog1.

Не воспроизведено: сам скриптовый путь intro1a (после поездки на BMX миссия INTRO ждёт игрока, без
ввода за кадром до неё не дойти; `-SaLaunchMission` не запускает миссию, пока идёт INTRO). Причина
чёрного кадра у пользователя не найдена; бага в стриминге интерьера и в рендере кат-сцены при этих
условиях нет. Нужен инструмент: запуск с точки сюжета (сохранение перед intro1a или
`-SaLaunchMission`, прерывающий текущую миссию), чтобы снять кадры настоящего пути.

## Баг 265 (камера за дверью в доме CJ)

Кадр пользователя (`build\user-frames\265-camera-door.webp`): CJ на точке появления CARLS
(2496.1, −1692.9, 1014.7), камера в 1,5 м к северу (−1691.4), смотрит на юг, весь экран —
увеличенная вплотную текстура. Между ними в `int_la_stream1.ipl` стоит дверь, модель 1498, area 3,
(2496.73, −1691.63, 1013.73), поворот 180°: камера в 0,23 м перед её полотном.

Причины в хосте (ядро было верным):

- **Dummy интерьера не становились объектами.** `ManageDummyPopulation` и `ManageAll` при старте не
  передавали `DummyObjects::Inputs::currArea` (0 по умолчанию), а `CPopulation::ManageDummy`
  превращает только dummy текущей area или 13 (0x616008). В area 3 дверь оставалась dummy, а
  конус камеры проверяет здания и объекты, но не dummy (`CheckCameraCollisionObjects` 0x41AB20),
  — камера проходила сквозь дверь. Теперь `currArea = CurrArea`. Побочно в интерьерах начинают
  жить объекты вообще (двери, мебель с физикой) — как в exe.
- **Камера педа не знала, что она в интерьере.** `Process_FollowPed_SA` читает `CGame::currArea`
  (0x522DA8): в интерьере другие настройки (0x8CC584: история 3 м вместо 4 и др.) и ряд
  коллизии `SetColVarsPed` 6 + зум вместо 3 + зум. Хост не ставил `FollowCameraInputs::interior`;
  теперь `CurrArea != 0`.

Размещение камеры после входа (`TransitionFinished` → `RestoreWithJumpCut`, 0x440775) уже было
перенесено и не менялось. Коллизия интерьера (здания area 3) в мире камеры была и раньше.

Проверки: `camera_collision_behavior` — `InteriorFollowCameraChecks` (CJ на точке CARLS, стена
двери 1,5 м позади, 60 кадров камера перед стеной, ряд 6 + зум); `dummy_objects_behavior` уже
проверяет, что dummy чужой area не превращается. Кадры до/после — сценарий `enter-cj-house` на
пакете ветки (см. отчёт сессии).

Не сделано: ближняя плоскость камеры педа в третьем лице по-прежнему Unreal (`ImproveNearClip`
педа не подключён хостом, см. camera-near-clip.ru.md). `CTaskSimpleClimb` у игрока и окружающих
педов получает `currArea = 0` всегда (`SaBootstrapGameMode.cpp`, `SaBootstrapAmbientPeds.cpp`) —
та же ошибка, отдельная задача.
