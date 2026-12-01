# Байки INTRO1: баги 237, 239, 240, 241

Эталон — gta_sa.exe 1.0 US. gta-reversed — только карта имён.

## 237: Свит и Райдер сидят на BMX как в машине

- Было: скриптовые педы и педы трафика в любом транспорте получали `CAR_sit` группы 0
  (`AddInCarAnimation` без группы езды) и место из автомобильной ветки `SetPedPositionInCar`.
- `CCarEnterExit::AddInCarAnim` (0x64F720) у байка берёт `BIKE_RIDE` (194) из
  `CRideAnimData::m_nAnimGroup`. Группу ставят конструкторы `CBike` (0x6BF4B5..0x6BF4C7,
  группы 2..6) и `CBmx` (0x6BF87C..0x6BF896, 7..9) по первому блоку модели; у BMX это 7 (`bmx`),
  а не 9 из handling.cfg.
- Хост: `ASaBootstrapGameMode::BikeRideGroup` (группа с загрузкой блока, общая с игроком),
  `OccupantInCarAnimation`, `OccupantSeatTransform`. Скриптовые педы (`SaScriptPeds.cpp`) и
  педы трафика (`SaBootstrapTrafficOccupants.cpp`) идут через них; `SpawnAmbientPed` принимает
  группу клипа.
- Ядро: `PedPositionOnBike` — байковая ветка `CPed::SetPedPositionInCar` (0x5DF910): водитель
  в `ped_frontseat` без зеркала x (`BikeDriverSeat`, у BMX z минус 0.001·|controlJump|),
  пассажиры 0 и 2 — `ped_backseat`, пассажир 1 — `ped_backseat` с −x; кадр — матрица наклона
  (`CBike::CalculateLeanMatrix`), её рисует `DrawnChassis`.
- Не перенесено: `CBike::ProcessDrivingAnims` для седоков-не-игроков (наклоны, педали BMX):
  они сидят в позе `BIKE_RIDE`; пишется в лог один раз (`Bike occupant: ... is not ported`).
  Последователи группы игрока (`SaBootstrapPlayerGroup.cpp`) по-прежнему садятся автомобильной
  веткой — файл правят другие сессии.

## 239: велик CJ лежит на боку

- `CCarCtrl::GetNewVehicleDependingOnCarModel` (0x421440), которую вызывает
  `CreateCarForScript`, после конструкторов делает `m_nBikeFlags |= 0x10` (`bOnSideStand`):
  0x42151B для `CBike`, 0x42155C для `CBmx`. Конструктор флаги обнуляет, фабрика ставит
  подножку. Порт (ae0d571) снимал её: без подножки BMX без седока по физике exe падает.
- Проверено: оракул байка (Unicorn, `CBike::ProcessControl` exe) — BMX без седока и без
  подножки у 971.8,−1108 с курсом 0/140/180 падает за ~1 с (курс 90 устоял), в том числе после
  `CBike::PlaceOnRoadProperly`. Кадр оригинала (FrameCapture `car=481,971.8,-1108,23.1,140`,
  тот же `CreateCarForScript`): велик стоит, `+0x614 = 0x10`, покачивается (right.z ±0.027),
  `moveSpeed` 0 — `build/original-frames/239/bmx-parked-971.png` главного checkout.
- FrameCapture теперь пишет состояние машины сцены каждые 30 кадров (up.z, right.z, z,
  скорости, `m_nFakePhysics`, флаги, статус, `m_pMovingList`, флаги байка).
- Не перенесено: `CMissionCleanup::CheckIfCollisionHasLoadedForMissionObjects` (защищённый
  код 0x4652D0 → 0x1569D40) после загрузки коллизии вызывает `PlaceOnRoadProperly`
  (`CAutomobile` 0x6AF420, `CBike` 0x6BEEB0) для машин миссии; порт только снимает ожидание.

## 241: Райдер едет лёжа, маркер трясётся

- После кат-сцены байки Свита и Райдера едут по записям (`START_PLAYBACK_RECORDED_CAR 205/206`,
  без CarAI). В exe `CBike::ProcessControl` не проверяет запись (вызовов 0x45A280 нет): машина
  проходит обычный ProcessControl в `CWorld::Process`, затем `CVehicleRecording::
  SaveOrRetrieveDataForThisFrame` (после проходов столкновений) ставит кадр записи.
- В порту записанная машина не проходила ProcessControl: наклон байка (`leanAngle`, им рисуется
  рама и седок) оставался от последнего шага ИИ. Байк без водителя-педа (`hasRider` не
  выставлялся в шаге «припаркованных») проходил физику без седока поверх записи, и снимок
  отрисовки делался дважды за шаг (после физики и после записи) — отсюда дрожание маркера,
  который следует за `DrawnMatrix`.
- Теперь: `StepCarMissions` и `StepParkedScriptBikes` гоняют ProcessControl записанной машины
  (`FSaScriptWorld::IsCarPlayingRecording`) без своего снимка; `PreRender` (`FinishStep`) и
  единственный снимок — после кадра записи (`FSaScriptWorld::Step`, `RecordedCarsStepped`).
  У припаркованного байка с педом на месте водителя `hasRider` = есть водитель
  (`CarHasScriptDriver`).
- Лог: `Scripts: recorded bike <car> at ...: up.z, right.z, lean, stepped, driver` раз в секунду.

## 240: посадка на лежащий велик

- `CTaskComplexEnterCar::CreateNextSubTask` (0x6400C8..0x640119): у брошенного
  (`STATUS_ABANDONED`) байка с |right.z| ≥ 0.5 или up.z ≤ 0 — `TASK_SIMPLE_BIKE_PICK_UP` (804),
  иначе `bGettingPickedUp` (`m_nBikeFlags` 0x08) и `TASK_SIMPLE_CAR_GET_IN`.
- `CTaskSimplePickUpBike::StartAnim` (0x64AE90): `CAR_alignHI_LHS` (353) / `_RHS` (354) на
  ту сторону, куда лежит байк, иначе `CAR_align_LHS/RHS`; группа — `CVehicleAnimGroup::GetGroup`
  (бит 0 для 351..354), дельта 8. `ProcessPed` (0x64D910): после 0.4667 с (0x86F0DC) байк
  `bGettingPickedUp`, его поднимает `CBike::ProcessControl` (ядро уже это умеет).
  После анимации (0x63EDAB): байк быстрее 0.2 (2D) — игрок бросает посадку, иначе снова ветка
  у двери. `CCarEnterExit::QuitEnteringCar` (0x650256) снимает 0x08.
- Хост: `ESaCarTask::PickUpBike`, лог `Bike pick-up: ...`. Положение педа — та же подстройка
  `CTaskUtilityLineUpPedWithCar`, что у посадки на байк (общая лямбда `LineUpBikePed`).

## Проверено / не проверено

- Ядро: `traffic_occupants_behavior` (места на байке, группа езды) проходит.
- Unreal: `SaUnreal Win64 Development` ветки собирается; пакет ветки (`build/package-bikes212`),
  сценарии `intro-bike-marker` и `intro1-bikes` прошли.
- 239 доказан кадром: `build/original-frames/239/port-intro1-bikes-216000.png` — четыре BMX у
  971,−1108 стоят, как на кадре оригинала `bmx-parked-971.png`.
- 237: лог `Bike occupant: bmx ride group 7, BIKE_RIDE` (педы банды на BMX берут группу 7);
  кадра едущих Свита и Райдера нет.
- 241 и 240 в игре не проверены: пилот сюжета (`-SaStoryPilot`) после телепорта велика CJ к
  1644,−1051 уронил его сквозь незагруженную землю, до записей 205/206 прогон не дошёл; велик
  не лежал, ветка подъёма не сработала. Нужен способ запустить INTRO1 с адреса записи (запуск
  миссии с метки скрипта) — такого инструмента нет.
- Замечено, не исследовано: когда пилот ставит CJ в 1,5 м от стоящего велика (973.29,−1108.01),
  CJ подбрасывает на крышу (z 30, урон от падения) — столкновение педа с байком; раньше велик
  лежал и этого не было видно.
