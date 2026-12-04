# Угон занятой машины (CCarEnterExit, CTaskComplexEnterCar, CEventDraggedOutCar)

Источник — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`), Ghidra-анализ (`sa-exe`) и дизассемблер; gta-reversed —
только карта имён. Где gta-reversed расходится с exe, ниже сказано, что взято из exe.

## Файлы

- Ядро: `Source/SaGameCore/Public/CarJack.h`, `Private/CarJack.cpp`; одна новая функция в `PedFall.h` /
  `PedFallEvents.cpp` (`PedIntelligence::StartReactionResponse`), приоритеты двух событий в `PedReactions.cpp`.
- Оракул: `tools/prepare_carjack_oracle.py` → `tests/carjack_comparison.cpp`, CMake `SA_CARJACK_EXE`
  (`cmake/CarJack.cmake`); порча — `tests/data/carjack_mutations.json`.
- Хост: `Source/SaUnreal/Private/SaBootstrapCarJack.cpp` (категория лога `LogSaCarJack`), правки в
  `SaBootstrapVehicle.cpp` (`UpdatePedCarTask`, `PedCarStick`), `SaBootstrapControls.cpp`
  (`ChoosePlayerVehicle`), `SaVehicleSession.h`, `SaBootstrapGameMode.h`.
- Сценарий `carjack` в `tools/scenarios.json`.
- Путь к двери (баг 35): `Source/SaGameCore/Public/PlayerGoToPoint.h`, `Private/PlayerGoToPoint.cpp`,
  `IsPathToDoorBlockedByVehicleCollisionModel` и константы `go_to_car_door` в `CarJack.h`; хост —
  `PedGoToCarDoor` и ветка `GoToDoor` в `SaBootstrapVehicle.cpp`; сценарий `car-door-walk`.

## Что перенесено (ядро)

| Функция exe | Адрес | Что в порте |
| --- | --- | --- |
| CCarEnterExit::GetPositionToOpenCarDoor | 0x64E740 | все двери автомобиля (8, 9, 10, 11; 18 и прочие — место сиденья без смещения), высота двери у монстр-траков и «больших» (флаг 8, не самолёт): `0.95 − GetHeightAboveRoad`; ветка тандемных сидений (0x64EAEF: у всех дверей смещение передней двери, без зеркала, `seatOffset` двигает правые наружу, левые внутрь); причуда группы анимаций 0x65 у задних дверей |
| CVehicleAnimGroup::ComputeAnimDoorOffsets | 0x6E3D10 | смещения — вход функции (хост берёт последний перенос корня CAR_getin_LHS / _LHS_1 / CAR_jumpin_LHS) |
| CCarEnterExit::IsRoomForPedToLeaveCar | 0x6504C0 | сиденье за дверью, линия от сиденья на 0.35 м дальше места двери (у мотоцикла — к двери на 0.2 м выше), подъём на 0.5 м у перевёрнутой машины, смещение выброшенного педа (зеркально справа), сфера 0.35 м (поезд — без зданий; исключения AT-400 / модель 608 и прикреплённый объект), потолок ближе 0.6 м над дверью, земля внизу (лодки и гидропланы 460/539/447/417 — «потолок − 1»), итоговое сравнение «потолка» и земли с особым случаем нулевой высоты |
| CCarEnterExit::ms_vecPedQuickDraggedOutCarAnimOffset | 0x64F8D9 | три константы 0xBFEBC001, 0xBEA70001, 0xBC4FFFFD |
| CCarEnterExit::GetNearestCarDoor | 0x6528F0 | автомобили: смещения выброшенного водителя / пассажира 0 (нет у автобуса и низкой машины), проверка пути при прицепе, принудительная проверка дверей по узлам `m_aCarNodes[8/10]`, уже выбранная дверь, группа и `bDontDragMeOutCar` водителя, автобус и ближняя дверь, правая дверь с отказом в пользу левой (пассажир 0 своей группы, «не вытаскивать», машина миссии; флаг посадки 4) |
| CCarEnterExit::IsCarDoorInUse | 0x64EC90 | флаги посадки/высадки |
| CCarEnterExit::IsCarSlowJackRequired / ComputeSlowJackedPed | 0x64EF70 / 0x64F070 | чьё место за дверью (мотоцикл и тандем — свои правила, группы 15/16 — только водительская дверь) |
| CCarEnterExit::ComputePassengerIndexFromCarDoor | 0x64F1E0 | |
| CCarEnterExit::ComputeTargetDoorToExit | 0x64F110 | по месту (пустое место не совпадает ни с одним, как пед вне машины в exe) |
| CCarEnterExit::MakeUndraggedPassengerPedsLeaveCar | 0x64F540 | кому из пассажиров уйти и через какую дверь (флаг +0x470 бит 23 пропускает) |
| CVehicleAnimGroup::GetGroup | 0x6E3B00 | таблица битов 0x6E3C58 / 0x6E3C0C; вне таблицы — `_ftol(pow(2, id))`, у id ≥ 32 младшая половина 0 → первая группа |
| CTaskSimpleCarSlowDragPedOut::ComputeAnimID | 0x648100 | CAR_pulloutL_LHS 364 / _RHS 365 / мотоцикл 366 |
| CTaskSimpleCarSlowBeDraggedOut::ComputeAnimID | 0x648330 | CAR_jackedLHS 378 / RHS 379 |
| CTaskSimpleCarSetPedSlowDraggedOut::ProcessPed | 0x64C220 | место выброшенного: матрица педа, сдвинутая на последний перенос корня CAR_jacked* минус первый перенос анимации 0x70 группы 0, плоско |
| CEventDraggedOutCar | 0x4AD250 | тип 7, приоритет 40 (0x4AD320), не временное |
| CEventHandler::ComputeDraggedOutCarResponse | 0x4BCC30 | все ветки: группа 15 — бегство; 200, 700 (сесть обратно), 702 (стоять 500..1500 мс или кулак, сесть / угнать обратно), 911 (бегство: без крика, 60 м, 1000000 мс, 1000 мс, 1.0), 1000 (бой или бегство по `IsKillTaskAppropriate`), 1003, 1105; `CTaskComplexLeaveCar` впереди, если пед ещё водитель или пассажир 0; rand() в том же порядке |
| CEventPedEnteredMyVehicle | 0x4AEAC0 | тип 17, приоритет 39 (0x4AEB80) |
| CEventHandler::ComputePedEnteredVehicleResponse | 0x4C1590 | решение (выйти, выйти и бежать, выйти и бродить, кричать и выйти, бой, разбить машину) и задержка 300..600 мс |
| CEventGroup::Add (решение decision maker) | 0x4AB420 | `DecideEditableEventTask`: три решения ComputeResponseTaskOfType и основное, как `PedIntelligence::AddReactionEvent` |
| CCarEnterExit::IsPlayerToQuitCarEnter | 0x64F240 | целиком (в gta-reversed не перенесена): угол — курс машины ± π/2 к стороне педа (0x64F2FB, у перевёрнутой ещё + π) для подзадач 0x2C0, 0xCB, 0xD0, 0x321..0x325, 0x327, 0x328, 0x32C, 0x330, 0x331, 0x334, 0x33D, иначе — `m_fCurrentRotation` педа; машина горит (`m_pFire`, +0x490) — выйти; `DisablePlayerControls` — нет; подзадачи 0x2C0, 0x322..0x324, 0x331, 0x334 читают `MeleeAttackJustDown(0)` и не ждут, прочие ждут > 500 мс (0x8D2ED8) от начала; стик (`GetRadianAngleBetweenPoints(0, 0, −LR, UD)` − `TheCamera.m_fOrientation`) длиннее 0.75 и дальше π/4 от угла |

Порядок `CTaskComplexEnterCar::CreateNextSubTask` (0x63E990) и `CreateNextSubTask_AfterSimpleCarAlign`
(0x63F970) для игрока-водителя автомобиля: подойти к двери → выровняться → открыть → если место за дверью
занято (`IsCarSlowJackRequired`, пед не своей группы и не «не вытаскивать») — `CTaskSimpleCarSlowDragPedOut`,
жертве `CTaskComplexCarSlowBeDraggedOutAndStandUp` и `CEventDraggedOutCar` → сесть → в конце посадки
`MakeUndraggedPassengerPedsLeaveCar` → закрыть дверь изнутри → через дверь 8 (не тандем): водителю
`CEventDraggedOutCar(водитель)` и `CTaskComplexLeaveCar`, игроку `CTaskSimpleCarShuffle` → за руль.
Этот порядок воспроизводит хост; ядро даёт решения в каждой точке.

### Путь к двери (CTaskComplexGoToCarDoorAndStandStill, баг 35)

| Функция exe | Адрес | Что в порте |
| --- | --- | --- |
| CTaskComplexEnterCar::CreateSubTask, подзадача 800 | 0x63E351 | параметры задачи: шаг задачи входа `m_nMoveState` = 6 (бег, конструктор 0x63A220), радиус 0.5, замедление 4, дальность 50 м, время 30000 мс (0x86EC30..0x86EC3C) |
| CTaskComplexGoToCarDoorAndStandStill::CreateFirstSubTask | 0x64D440 | водитель без заданной двери: `GetNearestCarDoor`, затем `IsPathToDoorBlockedByVehicleCollisionModel` выбирает прямой путь (900) или обход (0x389, `ComputeRouteToDoor`, docs/notes/car-line-up.ru.md) |
| CTaskComplexGoToCarDoorAndStandStill::CreateSubTask | 0x64A5F0 | 900: `CTaskSimpleGoToPoint(moveState, дверь, радиус, 1, 0)` — флаг 1 «замедляться у цели» |
| CTaskComplexGoToCarDoorAndStandStill::ControlSubTask | 0x64A820 | для 900 каждый шаг: `IsVehicleInRange`, ближайшая дверь заново (`GetNearestCarDoor`, у `CTaskComplexEnterCarAsDriver` двери нет), `CTaskSimpleGoToPoint::UpdatePoint` |
| CTaskComplexGoToCarDoorAndStandStill::CreateNextSubTask | 0x64D2B0 | дошёл, если цель достигнута (флаг 4) и высота двери ближе 3 м (0x858B3C); иначе `CTaskComplexEnterCar` (0x63E990, ветка 800) кончается |
| CTaskComplexGoToCarDoorAndStandStill::IsVehicleInRange | 0x6458A0 | квадрат расстояния в 3D меньше квадрата дальности |
| CCarEnterExit::IsPathToDoorBlockedByVehicleCollisionModel | 0x651210 | в системе машины (`CMatrix::Invert` 0x59B920, `CVector::FromMultiply` 0x59C670) линия от педа к двери на высоте педа против сфер модели на той же высоте (`TestLineSphere` 0x417470); AT-400 (577) — никогда |
| CTaskSimpleGoToPoint (конструктор, ProcessPed, UpdatePoint) | 0x667CD0, 0x66D710, 0x645700 | ветка игрока: состояние движения задачи, спринт по кнопке (`ControlButtonSprint` ≥ 1, не тяжёлое оружие, не держит предмет с анимацией, спринт не запрещён, поверхность, анимация бега ≠ спринта), иначе 7 → 6; `SetPlayerMoveBlendRatio` с целью или без и затем ещё раз `SetRealMoveAnim` (как в exe — дважды); при `DisablePlayerControls` — без цели; дошёл: внутри радиуса, высота ближе 2 м (или `bIgnoreHeightCheckOnGotoPointTask`), с флагом 8 — пройдя цель; без флага 8 — если следующий шаг (`ms_fTimeStep · m_vecMoveSpeed`) за целью; флаг 2 — стоп; иначе желаемый курс `LimitRadianAngle(GetRadianAngleBetweenPoints(норм. dx, dy, 0, 0))` |
| CTaskSimpleGoTo::HasCircledTarget | 0x667A10 | четыре стороны цели (биты 1, 2, 4, 8), проверка высоты 2 м |
| CPlayerPed::SetPlayerMoveBlendRatio | 0x60C520 | с целью: 2·плоское расстояние, не больше 2; без цели: ходьба 1, бег 1.8, спринт 2.5, иначе 0; затем `SetRealMoveAnim` |

Поворот к желаемому курсу и энергия — те же `CalculateNewHeading` и `UpdateSprintEnergy`, что у пешего
игрока (`CPed::ProcessControl`, `CPlayerPed::ProcessControl`).

Причина бага 35. Хост вёл CJ к двери не задачей, а подставным стиком (`PedCarStick`): угол к двери минус
ориентация камеры, причём `PlayerControlZelda` ещё раз вычитает ориентацию камеры. Курс уходил от двери
на −2·`m_fOrientation`: при камере ровно на север или на юг (как в сценариях `carjack*`) ошибки не было,
при камере под 45° CJ шёл под прямым углом к двери и описывал круг. Кроме того, стик ставил `pedWalk` —
CJ шёл шагом, а в exe бежит (`m_nMoveState` 6), и у хоста был свой отказ через 10 с. Воспроизведено на
exe из main: CJ у (2486, −1668) с курсом 45°, машина у (2491, −1662), F на 35-й секунде: 10 секунд CJ
обходит дверь по кругу на расстоянии 7.2 м и встаёт, не дойдя (`build/repro/walk-before*` ветки). Стик
удалён; ход к двери — перенос `CTaskSimpleGoToPoint` для игрока, пад игрока только для спринта и
прерывания (`IsPlayerToQuitCarEnter`). 10-секундный отказ удалён (в exe его нет; задача кончается вне
50 м, без свободной двери или вводом игрока).

### Расхождения exe с gta-reversed (взято из exe)

- `GetNearestCarDoor`, прицеп: проверяется путь к **правой** двери, если она не дальше левой, иначе к левой;
  в gta-reversed — наоборот и с цепочкой «если не правая, то левая».
- `GetNearestCarDoor`, принудительная проверка дверей: при обоих узлах — общий выбор; только левый — дверь 10;
  только правый — дверь 8, но **с местом левой двери** (0x652C5D); в gta-reversed условие перевёрнуто и место
  своё.
- Правая дверь проверяется со смещением пассажира 0, а не водителя.

Прерывание вводом — `CTaskComplexEnterCar::ControlSubTask` (0x63A890): каждый шаг, пока флаг «выйти после
вытаскивания» не стоит, `IsPlayerToQuitCarEnter` ставит его (или «выйти после открытия двери», если пед за дверью
`bDontDragMeOutCar`, 0x63A9B0); подзадачи 800 (подход к двери), 200, 0x2CB, 0x32A при этом кончаются сразу.
Флаги читает `CreateNextSubTask`: после открытия двери (0x63EE4E) — выйти; иначе вытащить сидящего за дверью
и выйти (0x63F034, 0x63F2ED); у `CTaskSimpleCarGetIn` (0x63F3AF) и дальше флаг уже ничего не меняет.
`PreparePedForVehicleEnter` (0x63AC80) выключает коллизию педа, когда он дошёл до двери; `TASK_FINISHED`
(0x63E67A) и `CTaskSimpleCarSetPedOut` включают её обратно.

## Хост

- F рядом с машиной трафика: `ChoosePlayerVehicle` оценивает `EvaluateCarPosition` и машины трафика.
  Выбранная машина уходит из трафика вместе с экипажем (`TakeTrafficCar`, `numRandomCars` − 1).
- Дверь — `GetNearestCarDoor` с запросами мира порта (`GetIsLineOfSightClear`, `TestSphereAgainstWorld` с
  машинами, `ProcessVerticalLine`). Нет места — лог `Car jack: no door ... has room`, нажатие ничего не делает.
- Двери 10 и 8: анимации LHS/RHS (группа по `GetGroup`), угол своей двери (`lf` / `rf`).
- Вытаскивание: игрок играет CAR_pulloutL_*, жертва (пед-пассажир трафика) — CAR_jacked* у двери; по концу
  анимации она становится пешим педом популяции (`SpawnAmbientPed` с физикой и реакциями) на месте
  `SlowDraggedOutPosition`, играет GETUP_0 (112), затем получает ответ на `CEventDraggedOutCar`
  (`StartReactionResponse`).
- Пассажиры: решение по событию 17, через задержку — CAR_getout_* своей двери, затем пешком: бегство или брожение;
  ответ 200 — остаются сидеть в машине игрока.
- Через дверь 8 водитель выходит через свою дверь (CAR_getout_LHS) и отвечает на `CEventDraggedOutCar`.
- `-SaCarJackCarAt=x,y,heading[,simple[,speed]]` — машина трафика с экипажем, стоящая (для проверок без окна);
  с `simple` она на рельсах (STATUS_SIMPLE, без маршрута: `StopCarIfNodesAreInvalid`) со скоростью машины на
  рельсах `speed` вдоль курса (единицы за 1/50 с).
- Машина трафика на рельсах (STATUS_SIMPLE), выбранная по F, сразу переходит на настоящую физику
  (`CCarCtrl::SwitchVehicleToRealPhysics`, лог `Car jack: traffic car N was on rails, now under real physics`).
  Раньше она оставалась со статусом 2, а её шагал шаг машины игрока: при STATUS_SIMPLE
  `CPhysical::ProcessControl` (0x5485E0) выходит сразу — ни гравитации, ни тормоза, — а `ProcessCollision`
  всё равно двигает машину её скоростью и отвечает на столкновения. Стоящая машина замирала (в неё нельзя было
  уехать), а ехавшая скользила дальше, и первый же ответ земли толкал её вверх без гравитации: машина уходила
  в небо и висела там (баг 23). Воспроизведено (`build
epro` сессии, сценарий `carjack-rails` без правки):
  скорость 0.1 — после F машина поднимается с постоянной `vz` 0.0104 с 13.15 до 22.1 м и падает, только когда
  CJ садится (статус меняется); если не садиться, она уходит выше. С правкой — высота не выше начальной.
- Прерывание посадки: `UpdatePedCarTask` переводит шаги хоста в типы подзадач (подход 800, выравнивание 801,
  открыть дверь 802, вытаскивание 820, сесть 807, закрыть дверь изнутри 805, пересесть 808) и читает свой пад
  `CarEnterPad` (стик игрока, а не тот, которым `PedCarStick` ведёт педа к двери). Выход — лог
  `Car task quit (...)`, флаг — `Car task: the player quits entering during subtask N`.
- Коллизия педа (`kUsesCollision`) выключена от выравнивания до посадки или выхода.

### Педы скрипта в машине скрипта (баг 309)

Раньше `CarDoorVehicleOf` знал только экипаж машины трафика: в машине скрипта места были пустыми для
`GetNearestCarDoor` / `IsCarSlowJackRequired`, вытаскивания не было, и CJ садился сквозь педов (INTRO1, машина
балласов). Теперь (`SaScriptCarJack.cpp`, `FSaScriptWorld::CarOccupants`):

- места `m_pDriver` / `m_apPassengers` — педы скрипта с `Car` этой машины; `bDontDragMeOutCar` — команда
  0x039E, `bStayInCarOnJack` (+0x470 бит 23, его читает `MakeUndraggedPassengerPedsLeaveCar`; что 0x0526 ставит
  именно этот бит — по порядку полей gta-reversed, в exe не сверено) — 0x0526,
  «та же группа» — `CPedGroups` скриптов (группа игрока); `m_nMaxPassengers` — по числу дверей модели;
  `m_nCreatedBy` 2 у машины миссии (правая дверь отдаётся левой, если впереди сидит пассажир, 0x652D3A);
- вытаскивание (`CreateDragPedOutSubTask`): `AddTaskPrimaryMaybeInGroup` заменяет задачу скрипта
  (`ClearTasks`), CAR_jacked* у двери, затем тот же пед скрипта (тот же хэндл) пешком на месте
  `SlowDraggedOutPosition`, GETUP_0; убитый на сиденье ложится (FLOOR_HIT*);
- решение decision maker: у педа миссии тип −1 (`CPed::SetCharCreatedBy` 0x5E47E0) — `m_norm` миссии
  (`PedDecisionMakers::kDefault` с `createdByMission`);
- пассажиры — `CEventPedEnteredMyVehicle` и `ComputePedEnteredVehicleResponse` (задача скрипта остаётся:
  ответ — задача ответа на событие); через дверь 8 водитель скрипта выходит через свою дверь;
- пед своей группы или «не вытаскивать» за дверью при посадке (0x63EEBE / 0x63FC41): посадка кончается у
  открытой двери (`CTaskSimpleCarCloseDoorFromOutside` не перенесена).

Не перенесено для педов скрипта: ответы на события (`FSaScriptPedHost` исполняет только задачи скрипта) —
лог `Car jack: script ped N answers event E with task T; the script peds' event responses are not run`,
пед стоит, где вышел; `SET_CHAR_DECISION_MAKER` (0x060B) не читается — отвечает decision maker миссии по
умолчанию (лог один раз); речь и звук педа скрипта (`PedSay`) при вытаскивании.

Проверка: сценарии `carjack-script-left` (CJ с правой стороны, водитель и пассажир: правая дверь отдана
левой, водитель вытащен, пассажир получает событие 17) и `carjack-script-right` (только водитель: дверь 8,
пересаживание, водитель выходит через дверь 10). Тестовая машина — `-SaScriptJackCarAt` (docs/bootstrap.md).

## Отклонения (записаны и в коде)

- Автопилот выбранной машины трафика останавливается сразу при выборе (машина стоит на ручнике). В exe водитель
  едет дальше, пока не начнётся вытаскивание; машина быстрее 0.2 заставляет игрока бросить посадку у двери.
  Поэтому машина на рельсах сразу переходит на физику (в exe она остаётся STATUS_SIMPLE, пока её не коснётся пед,
  0x54C91B, или `CTaskSimpleCarSetPedInAsDriver` не сделает её машиной игрока).
- Выход после вытаскивания: `CTaskSimpleWaitUntilPedIsOutCar` подключён (docs/notes/wait-ped-out-car.ru.md):
  игрок стоит лицом от машины, пока вытащенный пед не выйдет из неё.
- Решение decision maker для `CEventDraggedOutCar` берётся при начале вытаскивания (как `CEventGroup::Add`), а
  ответ — когда пед встал (в exe `HandleEvents` ждёт, пока `MakeAbortable` задачи вытаскивания не согласится —
  она отказывает всему, кроме срочного). Порядок rand() относительно других педов может отличаться.
- Бой с угонщиком (`CTaskComplexKillPedOnFoot`), сесть обратно, угнать обратно, разбить машину, `KillCriminal`:
  не перенесены (сессия боевого ИИ ещё не на `main`). Пед бежит от игрока, лог
  `Car jack: CEventDraggedOutCar response task N is not ported ... flees instead`. То же у пассажиров.
- `CTaskComplexLeaveCarAndFlee` бежит от места машины (`SmartFleePoint`, в реакциях порта нет) — в порте бежит от
  игрока.
- `CTaskUtilityLineUpPedWithCar` перенесён для автомобилей (docs/notes/car-line-up.ru.md); у вытаскиваемого педа — нет.
- `CPedPlacement::FindZCoorForPed` не перенесён: высота выброшенного — земля под точкой + 1 м.
- Во время пересаживания (shuffle) пед стоит в месте правого переднего сиденья; анимация двигает его к рулю.

## Не перенесено

- Обход машины по пути к двери: когда `IsPathToDoorBlockedByVehicleCollisionModel` говорит, что машина
  мешает, exe строит маршрут вокруг её коробки (`ComputeRouteToDoor` 0x645910,
  `CPedGeometryAnalyser::ComputeRouteRoundEntityBoundingBox` 0x5F3DD0 с `ProcessLineOfSight` обеих сторон,
  `ComputeEntityHitSide`, `ComputeEntityBoundingSphere`, `CColSphere::IntersectRay`) и идёт по нему
  (`CTaskComplexFollowPointRoute` 0x671510, подзадача 0x389; `ControlSubTask` пересчитывает дверь и
  переключается на прямой путь, когда машина перестала мешать). Порт пишет
  `Car door walk: the car is in the way ...` и идёт прямо (упирается в машину и скользит вдоль неё).
- У `CTaskSimpleGoToPoint` не перенесены: ветка приседа (`CTaskSimpleDuck::ControlDuckMove`), запрос
  немедленного поиска событий (`CEventScanner::ScanForEventsNow`, флаги педа +0x474 & 8 / & 0x80), IK
  взгляда (`SetUpIK`, `QuitIK`, `IKChainManager_c`) — флаги IK задача хранит, как exe.

- `IsPlayerToQuitCarEnter` в хосте не видит `CVehicle::m_pFire` (огонь хранится в хосте взрывов): горящая
  машина не заставляет CJ бросить посадку; лог один раз. `PositionPedOutOfCollision` при выходе, события
  группы (`CEventLeaderQuitEnteringCarAsDriver`), справка `JCK_HLP`, скорость машины > 0.2 (0x63EDAB).

- Мотоциклы и квадроциклы: прыжок на ходу (дверь 18, `CTaskSimpleBikeJacked`, 0x63F970 ветка байка),
  `CBike::GetCorrectedWorldDoorPosition` в выборе двери. `GetNearestCarDoor` порта для них возвращает false;
  хост садится на мотоцикл по-старому (без угона).
- Быстрый угон (`IsCarQuickJackPossible`, `CTaskSimpleCarQuickDragPedOut`), задние двери как пассажир
  (`GetNearestCarPassengerDoor`), запертые двери, «дверь занята» (ожидание), падение с машины на ходу.
- `IsPathToDoorBlockedByVehicleCollisionModel` (только с прицепом; прицепов в хосте нет).
- Речь (`CPed::Say(0x78)`), IK-взгляд на водителя (`IKChainManager_c::LookAt`), `CInterestingEvents`,
  радио выброшенного, события группы лидера.
- Полиция: `ChangeLawEnforcerState`, звёзды за угон.
- Экипаж машины, которую игрок бросил с пассажирами внутри, не обновляется (стоит с последней позой).

## Проверено

- Оракул (Unicorn, сам exe): `GetNearestCarDoor`, `IsRoomForPedToLeaveCar`, `GetPositionToOpenCarDoor`,
  `IsCarDoorInUse`, `IsCarSlowJackRequired`, `ComputeSlowJackedPed`, `ComputePassengerIndexFromCarDoor`,
  `ComputeTargetDoorToExit`, `MakeUndraggedPassengerPedsLeaveCar`, `GetGroup`, обе `ComputeAnimID`. Запросы
  мира заменены сценарием ответов; сравниваются и результат, и аргументы каждого запроса по порядку. Зерно 7417:
  15245 строк, зерно 99173: 20319 строк — всё совпадает побитово. Мотоциклы в выборе двери не проверяются
  (не перенесены).
- Порча (`tools/mutation_check.py tests/data/carjack_mutations.json`): 22 из 22 поймано. Одна прежняя поломка
  (`<=` → `<` при сравнении расстояний у прицепа) оказалась равносильной (разница только при точном равенстве)
  и заменена.
- Поведенческие проверки без exe: передние двери совпадают со старой функцией хоста, ответы
  `ComputeDraggedOutCarResponse`.
- Сборка ядра, сборка `SaUnreal Win64 Development`.

- `IsPlayerToQuitCarEnter`: в том же оракуле 6000 случаев на зерно (машина в любом крене, ped у машины, все
  ветки подзадач, время вокруг 500 мс и через переполнение, стик ±128 и ±32768, камера, огонь, запрет управления);
  сравниваются результат и то, спрашивался ли `MeleeAttackJustDown`. Зерна 7417 (21245 строк) и 99173 (21267) —
  побитово. Порча: 13 новых из 13 пойманы, всего 35 из 35. Заглушка `GetTaskType` — хук на RET: код, переписанный
  на каждый случай, Unicorn держит в кэше трансляции (первый вариант оракула из-за этого врал).

- Путь к двери: оракул `tools/prepare_player_control_oracle.py` (строки `goto`): `CTaskSimpleGoToPoint::ProcessPed`
  exe в Unicorn на поддельной задаче вместо `PlayerControlZelda`, затем поворот и энергия; 1500 одиночных
  случаев (цель внутри/вне радиуса, высота, флаги 1/2/8/0x10, обход сторон, запрет управления, спринт) и
  30 проходов к двери (Python двигает педа по курсу) — 9448 строк вместе со старыми, из них 2848 `goto`,
  693 из них кончают задачу; всё побитово. Порча (`tests/data/player_go_to_point_mutations.json`): 14 из 14.
- `IsPathToDoorBlockedByVehicleCollisionModel`: строки `pathblock` оракула угона, зерно 7417 — 6000 случаев
  (машина в крене, 0..19 сфер, AT-400), 2310 «мешает»; побитово. Порча
  (`tests/data/carjack_path_mutations.json`): 4 из 4.
- За кадром на своей сборке (пакет main со своим exe): тот же случай, что выше, — CJ бежит к двери и
  садится (`build/repro/walk-after*`); сценарий `car-door-walk`.

- Сценарий `carjack-quit` (баг 141): с прежней точки (2488, −1666) CJ добегал до двери за 0,92 с
  (на 30 и на 60 Гц), и S через 1 с после F попадала в выравнивание (801). Там отмена, как в
  `ControlSubTask`, только ставит «выйти после вытаскивания», и угон шёл до конца — это поведение
  exe, ошибка была в сценарии. CJ теперь стоит в 7,3 м к югу от двери (2491.4, −1671, лицом к ней):
  S попадает в подход (800), задача кончается сразу.

## Не проверено

- Игра не запускалась: ни сценарий `carjack`, ни вид анимаций (корневой перенос CAR_jacked у пеших педов,
  место после вытаскивания, пересаживание), ни бегство выброшенного.
- `ComputeDraggedOutCarResponse` и `ComputePedEnteredVehicleResponse` оракулом не сверены (только чтение
  кода exe и поведенческие проверки).

## Мёртвый водитель после вытаскивания (ошибка 200)

Раньше хост после `CAR_jacked*` всегда ставил вытащенного педа на ноги (`GETUP_0`) и давал ответ на
`CEventDraggedOutCar` (бегство). Водитель, убитый на сиденье (`CTaskComplexDieInCar`, здоровье 0, в том числе
без головы), вставал и убегал.

Как в exe:

- `CTaskComplexEnterCar::CreateNextSubTask` (0x63F03F..0x63F08E) кладёт жертве
  `CTaskComplexCarSlowBeDraggedOutAndStandUp` через `AddTaskPrimaryMaybeInGroup(task, 1)` —
  `CEventScriptCommand` с флагом «действует и на мёртвых», поэтому мёртвого тоже вытаскивают. Сам
  `CEventDraggedOutCar` (0x4AD3A0 `AffectsPed`) на мёртвого не действует: ответа (бегства, драки) нет.
- `CTaskSimpleCarSlowBeDraggedOut::ProcessPed` (0x64E180): когда анимация кончилась, пед лежит в
  `FLOOR_HIT` (36) или `FLOOR_HIT_F` (39, если у ассоциации `CAR_jacked*` флаг 0x800), группа 0, 1000.
- `CTaskSimpleCarSetPedSlowDraggedOut::ProcessPed` (0x64C220) ставит `PEDSTATE_IDLE`, место — как раньше.
- `CTaskComplexCarSlowBeDraggedOutAndStandUp::CreateNextSubTask` (0x6488F0) после 0x337: `CPed::IsAlive` и
  здоровье не `<= 0.0` (`FCOMP` с 0x858B50 = 0.0, `TEST AH,0x41`, `JNP`; NaN встаёт) →
  `CTaskComplexGetUpAndStandStill`; иначе `CEventDeath(false)` в группу событий педа и конец задачи.
  Ответ — `CTaskSimpleDead` со временем события (`ComputeDeathResponse` 0x4B9400).

В порте: `sa::CarSlowBeDraggedOutNext` и `sa::SlowBeDraggedOutFloorAnim` (`CarJack.h`); хост
(`SaBootstrapCarJack.cpp`) для мёртвого ставит `FLOOR_HIT*`, `bDead` и `StartDeadPedBlood` (тело:
`ProcessDeadPedBody` — `PEDSTATE_DEAD`, без коллизии, скорость 0, лужа крови через 2 с), ответа на событие нет.
У пешего педа без дерева задач `bDead` означает `CTaskSimpleDead`: ни блуждания, ни анимации шага
(`SaBootstrapAmbientPeds.cpp`). Голова остаётся снятой (177).

Отличия и не перенесено:

- `CEventDeath` в exe отвечается на следующем `HandleEvents`; здесь тело мёртво в тот же шаг.
- Позу держит `FLOOR_HIT*` нового клампа (пеший пед порта — новый актёр), а не ассоциация старого.
- Мёртвый пассажир (`StartPassengersLeaving`, `CEventPedEnteredMyVehicle`) и мёртвый водитель, когда CJ
  садится через пассажирскую дверь (`StartDriverLeaving`), — не разобраны: туда правка не распространяется.

Проверено: `carjack_behavior` (новые проверки: 0, −0, 1e−30, отрицательное, NaN, состояния 0x36/0x37, флаг
0x800); порча 5 из 5 поймана. Оракула для 0x6488F0 нет — сравнение прочитано по листингу. Сценарий
`dead-driver-jacked` (`-SaPedStopAtDeadDriver`) — см. отчёт ветки.
