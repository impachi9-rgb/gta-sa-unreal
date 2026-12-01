# Мозги скриптов (CScriptsForBrains) и команды скриптов магазинов

Ветка `agent/brain-scripts`. Источник истины — дизассемблер `gta_sa.exe` 1.0 US; gta-reversed почти
всё в `ScriptsForBrains.cpp` не реверсировал (там вызовы exe), функции прочитаны по exe.

## Важная находка: магазины — не мозги объектов

`ammu.scm`, `clothes.scm`, `barber.scm`, `tattoo.scm`, `wardrobe.scm`, `junkfud.scm` запускает поток
MAIN `INTMAN` (main.scm 0x25D00…0x26830) командой START_NEW_STREAMED_SCRIPT (0913, порт уже был), когда
GET_NAME_OF_ENTRY_EXIT_CHAR_USED (094B) даёт `AMMUN1…5`, `CHANGER` и т. д. Значит, магазины начинаются с
входа в интерьер (CEntryExit) и команд самих скриптов, а не с мозгов. Мозги объектов (0929) в main.scm —
это тренажёры (`gymbike/bench/tread/dumb`), автоматы с едой и газировкой, аркады, казино (слоты,
рулетка, блэкджек, колесо), ворота, бильярд, баскетбол. Мозги педов (0928): `dealer` (модели 28, 29,
30, 254), `hotdog` (168). Мозги для кода (07D3/0884): `HOUSE` и аттракторы (`PCHAIR`, `OTBWTCH`, …).

## Что перенесено

### Ядро (`Source/SaGameCore/Public/ScriptBrains.h`, `ScriptVm::brains`)

- `tScriptForBrains` (20 байт): скрипт, тип, группа, активность, радиус, модель/шанс или имя (одни и
  те же байты +0xC, как union в exe).
- `Init` 0x46A8C0, `AddNewScriptBrain` 0x46A930 (первая запись со скриптом −1; радиус ≤ 0, и −0 тоже, → 5.0,
  0x859D9C), `AddNewStreamedScriptBrainForCodeUse` 0x46A9C0→0x15628A0 (имя копируется в +0xC, группа −1, радиус 5),
  `SwitchAllObjectBrainsWithThisID` 0x46A900→0x156FA50 (отрицательная группа — ничего),
  `GetIndexOfScriptBrainWithThisName` 0x46AA30→0x1569100 (`_stricmp`),
  `CheckIfNewEntityNeedsScript` 0x46FF20 (на каждую запись модели — `rand()`, `(r & 0xFFFF) / 32768 *
  100` с усечением, `< шанс`; первая удача заканчивает поиск), `StartOrRequestNewStreamedScriptBrain`
  0x46CD80, `StartNewStreamedScriptBrain` 0x46B270, `IsObjectWithinBrainActivationRange` 0x46B3D0
  (только тип 1; расстояние sqrt в float < радиуса), `CTheScripts::ProcessWaitingForScriptBrainArray`
  0x46CF00 (в `ScriptVm::Process` в том же месте, что 0x46A067), `AddToWaitingForScriptBrainArray`
  0x46AB60→0x1565010, `RemoveFromWaitingForScriptBrainArray` 0x46ABC0→0x1569CD0.
- Часть `CRunningScript::ShutdownThisScript` 0x465AA0: мозг педа снимает `bHasAScriptBrain`
  (аттрактору — `CTaskSimpleFinishBrain` через хост), мозг объекта возвращает статус 1, поэтому скрипт
  объекта снова стартует, когда игрок вернётся в радиус. Часть `CObject::~CObject` 0x59F660
  (`ObjectRemoved`): скрипт отпускается в стриминге, объект уходит из массива ожидания.
- `CStreamedScripts::StartNewStreamedScript` 0x156BFB0 — `ScriptVm::StartNewStreamedScript` (им же
  теперь пользуется 0913).
- Состояние на сущностях (CPed +0x794 и флаги 0x474 биты 23/24, CObject +0x168 и биты 20–21 флагов
  +0x140) — в `PedBrainState`/`ObjectBrainState`, хранятся хостом по хэндлу пула; ядро получает их через
  `ScriptBrainEntities` (`ScriptWorld::brains`). Статусы объекта: 0 нет, 1 ждёт игрока, 2 в радиусе,
  скрипт запрошен, 3 скрипт идёт.

### Команды (`ScriptCommandsShopScripts.cpp`, интерфейс `ScriptShopScripts`)

Мозги: 0928, 0929, 07D3 (тип 3), 0884 (тип 5), 0977, 0A46 (перенесены из `ScriptCommandsWorld.cpp`,
старые методы `ScriptGame` удалены). Индекс стримового скрипта идёт через
`GetProperIndexFromIndexUsedByScript` 0x470810; порт держит скрипты в порядке main.scm, индекс тот же.

Скрипты магазинов, спортзалов, тату и автоматов (все 59 команд, которых им не хватало по
`tools/scm_script_coverage.py`): 010A, 010B, 0151, 0159, 015B, 018C, 018D, 01C4, 0226, 02E0, 02F6, 02F7,
031D, 0382, 038D, 038E, 038F, 0390, 0391, 0393, 03E3, 0457, 0465, 0489, 0494, 04B8, 04DD, 04F4, 04F7,
0581, 05C4, 0612, 0614, 0619, 0638, 0650, 0682, 075A, 07CC, 07E4, 0804, 0835, 0836, 0837, 0839, 0844,
08C7, 0945, 0985, 09A0, 09A1, 09A9, 09BC, 09CC, 09D5, 0A0C, 0A0F, 0A1A. Чтение параметров — по
обработчикам exe (адреса у каждой команды). Считаются в ядре: SIN/COS (float × 0x8595EC, FSIN/FCOS,
округление до float), 018D (exe ничего не создаёт и пишет ScriptParams[0] — биты x), 0844 (первый байт 0),
09A9 (`GetUppercaseKey` метки в 15 байт), 031D (`CDarkel::CheckDamagedWeaponType` 0x43D9E0 для 56/57),
04B8 (модель — `CPickups::ModelForWeapon` 0x1568BD0 = `GetWeaponInfo(type,1)->m_nModelId1`), усечения
здоровья/брони (`_ftol`), −1/−2 у TASK_HANDS_UP, градусы → радианы у 04F4/0804.

### Хост (`Source/SaUnreal/Private/SaBootstrapBrains.cpp`)

- Объекты карты получили ссылки пула (`sa::DummyObjects::ObjectHandle`: слот << 8 | id слота, id
  растёт в 7 битах, как `CPool::New`); `objectEvent` вызывается после превращения пустышки в объект
  (`CDummyObject::CreateObject` → `CheckIfNewEntityNeedsScript(obj, 1)`) и до его удаления.
- Скриптовые объекты (`ScriptObjects`) для этих ссылок: DOES_OBJECT_EXIST, координаты, курс
  (0x441DB0 × 57.2958, в [0, 360]), смещение в мире. Своих объектов скрипты (CREATE_OBJECT) у хоста по-
  прежнему нет.
- `ScriptShopScripts` хоста: деньги, макс. броня (100, как в `BuyingPlayer` магазинов), броня и оружие в
  слоте игрока, перенос игрока без варпа банды (смещение к ногам или без него), модель объекта, дата
  `CClock`, HAS_LANGUAGE_CHANGED (у порта один язык). Остальное — значения по умолчанию с записью в лог.
- BUILD_PLAYER_MODEL (070D) пересобирает тело CJ из описания одежды игрока (`RebuildCjBody`:
  `BuildCjBody` берёт одежду из `PlayerClothesDesc()`, новый меш встаёт корнем актёра вместо старого,
  дочерние компоненты — модель оружия — переносятся). То же после загрузки сохранения
  (`DoGameSpecificStuffAfterSucessLoad` 0x618F17).
- `StepBrains` раз в 30-герцовый шаг после скриптов: `-SaBrainsPlaceAt=ms:x,y,z,heading;...` ставит
  игрока по времени CTimer (для сценариев), строка `Shops: a script menu is open (N in use, entry exit
  NAME)` при открытии меню скрипта.

## Что не перенесено (пишется в лог один раз)

- Мозги педов в хосте: у фоновых педов нет скриптовых хэндлов, `CPopulation::AddToPopulation` и
  `CCarGenerator` не вызывают `CheckIfNewEntityNeedsScript` — дилеры и хот-доги не запускаются. Ядро их
  поддерживает (тест `PedBrain`).
- Аттракторы (`RequestAttractorScriptBrainWithThisName` 0x46AA80, `MarkAttractor…` 0x46AAE0,
  `StartAttractorScriptBrainWithThisName` 0x46B390, `StartOrRequestNewStreamedScriptBrainWithThisName`
  0x46CED0) и `CTaskSimpleFinishBrain`.
- Мозг типа 4 у объекта: exe пишет в CObject поля педа (+0x794, +0x474); в main.scm таких нет, порт
  пишет в лог.
- Игровая сторона большинства новых команд в хосте: анимации объектов (075A, 0836, 0837, 0839),
  анимации и задачи педов (0393, 0612, 0614, 05C4, 0638, 0804, 09A0, 09A1, 0A1A, 04F4, 0465), спрайты и
  прямоугольники (038D…0391, 03E3), экранные счётчики (0151, 04F7), камера на педа (0159), тряска и
  стики геймпада (015B, 0494), кнопка входа в машину (07CC), коллизия (0382, 0619, 0985), отсоединение
  объекта (0682: передаётся как прочитано, вычисление 0x4954E2 не прочитано целиком), FX (0650),
  DISPLAY_RADAR (у HUD нет флага), IS_CHAR_SHOOTING, последнее оружие урона, прицел игрока (0457),
  джетпак, GET_MODEL_DIMENSIONS, реплики (09D5). Они читают параметры как exe и зовут интерфейс; хост
  отвечает значением по умолчанию и пишет в лог.
- Выбор слота пула объектов: `DummyObjects` берёт первый свободный слот, `CPool::New` идёт по кругу от
  последнего выданного; хэндлы поэтому могут отличаться от exe (было и до ветки).

## Отклонения

- Имя мозга для кода длиной 8 символов без нуля exe копирует `strcpy` в следующую запись; порт хранит
  8 байт.
- `StartNewStreamedScriptBrain` с невыгруженным скриптом: exe пишет через null, порт пишет в лог.

## Проверки

- `script_brains_behavior` (headless): регистрация (радиус, группа, имя без учёта регистра, полная
  таблица), мозг объекта (ожидание вне радиуса, статус 2 без скрипта, запуск со скриптом, local 0 —
  хэндл, внешний тип 1, повторно не стартует, конец скрипта → статус 1 и повторный старт, удаление
  объекта), выключенный мозг, шанс 0, мозг педа (ожидание, запуск, конец), команды ядра (SIN, COS, 018D,
  09A9, 0844).
- `script_brains_executable_comparison` (`SA_BRAINS_EXE`; `tools/prepare_brains_oracle.py`): настоящие
  `AddNewScriptBrain`, `AddNewStreamedScriptBrainForCodeUse`, `SwitchAllObjectBrainsWithThisID`,
  `GetIndexOfScriptBrainWithThisName`, `CheckIfNewEntityNeedsScript` (объекты с типом 1, педы с 0, как
  вызывают `CDummyObject::CreateObject` и `CPopulation`), `IsObjectWithinBrainActivationRange`,
  `ProcessWaitingForScriptBrainArray` и часть `ShutdownThisScript` в Unicorn на поддельных пулах
  объектов и педов; 400 последовательностей, 6705 операций, 491 128 строк состояния (таблица, массив
  ожидания, поля сущностей, запущенные скрипты, запросы) совпадают. Заглушки: `rand` (значения
  случая, половина — на границах шансов), `StartNewStreamedScript`, `RequestModel`,
  `FindPlayerCentreOfWorld`, `_stricmp`.
- Оракул нашёл два расхождения с прочитанным: радиус ≤ 0 (не только < 0) даёт 5.0, а массив ожидания
  занимает последнюю свободную запись (gta-reversed — первую).
- Мутации: без выхода после первой удачи шанса, статус 0 вместо 1 после конца скрипта, `<=` с запасом в
  проверке радиуса, масштаб шанса 99 вместо 100, `<=` в сравнении шанса — пойманы все 5.
- Сборка Unreal (`tools\build_branch.ps1`). Игра не запускалась: сценарий `shop-ammu-menu` (вход в
  Ammu-Nation на Market, к прилавку, ожидается меню) прогоняет координатор; время входа (60 с CTimer
  после начала новой игры) и точка у прилавка (296.5, −38.2, 1000.55 из `ammu.scm`) не проверены.
