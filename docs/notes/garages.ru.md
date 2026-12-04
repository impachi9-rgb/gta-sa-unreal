# Гаражи (CGarages, CGarage): Pay'n'Spray, двери, хост

Источник истины — gta_sa.exe 1.0 US (sha256 `237dcd1b…e059`); gta-reversed — только карта имён.
Ядро: `Source/SaGameCore/Public/Garages.h`, `Private/Garages.cpp`, `Private/HudGarageMessage.cpp`.
Хост: `Source/SaUnreal/Private/SaBootstrapGarages.cpp`, `Public/SaGarages.h`.

## Адреса

| Функция | Адрес | Где |
| --- | --- | --- |
| CGarages::Init / Init_AfterRestart | 0x447120 / 0x448B60 | ядро; хост на первом шаге (CGame::Init2) |
| CFileLoader::LoadGarage → CGarages::AddOne | 0x5B4530 / 0x4471E0 | строки `grge` текстовых IPL (MapData `IplFile::garages`, `WorldStreaming::GarageLines` в порядке LoadScene) |
| CGarages::Update / CGarage::Update | 0x44C8C0 / 0x44AA50 | ядро; хост — после CPickups::Update, как в CGame::Process (0x53C0B7) |
| CGarages::FindGarageForObject | 0x44A240 | ядро, оракул `find` |
| CObject::ProcessGarageDoorBehaviour | 0x44A4D0 | ядро (поза и m_bUsesCollision), оракул `dpose`; хост ставит матрицу, коллизию и рисует |
| CGarage::BuildRotatedDoorMatrix | 0x4479F0 | ядро, через `dpose` |
| CGarages::IsModelIndexADoor | 0x448AF0 | хост: атомарная модель со спецтипом 0x3800 (флаг IDE 0x800), `AtomicSpecialTypeBits` |
| CGarages::PrintMessages | 0x447790 | `sa::ui::DrawGarageMessage`, рисуется из Render2dStuff (0x53E522) перед затемнением |

Двери: CObject::Init (0x59FB0A) ставит двери в список объектов с управляющим кодом, так что
ProcessGarageDoorBehaviour идёт каждый кадр в CWorld::Process (0x568727), до CGarages::Update.
Хост повторяет порядок: сначала двери по положению, оставленному прошлым Update, потом Update.
Индекс гаража двери (+0x147) у нового CObject −1 и ищется лениво; dummy снова — сброс.

Pay'n'Spray Айдлвуда — `sprLAe` (LAe.IPL, тип 5, флаги 1 = DoorOpensUp), дверь `laespraydoor1`
(5422, флаги IDE 0x880, в object.dat — CDummyObject) из lae_stream4.ipl в (2071.48, −1831.42,
14.56). main.scm этот гараж не трогает: он активен с начала, InitDoorsAtStart открывает его.
Причина бага 273 — хоста не было: дверь стояла на месте dummy, то есть закрытой.

CGarage::Update держит управление игрока битом `CPad::DisablePlayerControls |= 4`
(`OR byte [pad+0x10E], 4` в 0x44ACCC и др.); помощь — `CHud::SetHelpMessage(text, false, false, true)`
(0x44B773).

## Камера и звуки Pay'n'Spray (баг 294)

Ядро: `Source/SaGameCore/Public/GarageCamera.h`, `Private/GarageCamera.cpp`; звук —
`Private/AudioEntities.cpp`. Хост: `SaBootstrapGarages.cpp` (`StepGarageCamera`,
`DrawGarageCameraView`), `SaBootstrapVehicle.cpp` (`StepVehicleCamera`).

| Функция | Адрес | Что перенесено |
| --- | --- | --- |
| CCamera::CamControl, ветка гаража для машины | 0x5282F7..0x528ABF | `ProcessGarageCamera`, `GarageFixedCameraSource` |
| CGarage::FindDoorsWithGarage | 0x449FF0 | `FindDoorsWithGarage` (им же пользуется CGarage::Update) |
| CCam::Process_Fixed | 0x51D470 | `ProcessFixedCam` из ObbeCamera.cpp |
| CAEFrontendAudioEntity::AddAudioEvent, случаи 0xC..0x11 | 0x4DD4A0 | звук покраски 0x10 и пары 0xE/0xF/0x11 |
| CAEFrontendAudioEntity::UpdateParameters | 0x4DEDA0 | покраска глушится через 1900 мс |
| CAEDoorAudioEntity: StaticInitialise, AddAudioEvent, PlayDoorSound, UpdateParameters | 0x5B9A80, 0x4DC860, 0x4DC6D0, 0x4DCA60 | звуки двери гаража 0x9F..0xA2 |

Камера. Пока машина игрока в зоне камеры гаража (`IsPointInAGarageCameraZone`, гараж с запасом
0,5 м), CamControl один раз за визит берёт точку: середина между закрытыми дверями (позиции
CDummyObject двери, `CObject +0x170`), минус 10 м по правому вектору матрицы dummy, плюс 2 м по
высоте (константы 0x8CCF1C = −10, 0x8CCF18 = 2). Без дверей — от центра прямоугольника гаража
через машину. Когда CGarage::Update ставит `bCamShouldBeOutside` (дверь закрывается), режим
MODE_FIXED (15): камера стоит в этой точке и смотрит на машину; переход из MODE_CAM_ON_A_STRING —
обычный StartTransition (1350 мс, не склейка: 0x52A994), без отсечения линией взгляда
(`m_bPlayerIsInGarage`, 0x52C53D). Когда флаг снят — обратно MODE_CAM_ON_A_STRING с
`m_bJustCameOutOfGarage` на один кадр (StartTransition не ставит transition beta). В гараже нулевой
зум машины не даёт вида от первого лица, кинокамера (зум 5) выключена, и в кадр выхода тоже.
Нормализованный вектор «дверь − центр» и FindGroundZFor3DCoord в той же ветке exe считает и не
читает — не перенесены.

Звук. В порте не было случая 0x10 (AE_FRONTEND_CAR_RESPRAY): Closing → Closed гаража шлёт его, а
порт молчал. Теперь: звук 28 банка 143 (GENRL_WEAPONS, слот 5), слева и справа, скорости 1,0 и
1,1892 в случайном порядке (ResolveProbability 0,5), флаги 0x110F; UpdateParameters останавливает
его, когда с последнего события прошло больше 1900 мс. Попутно исправлено: случаи 0xE, 0xF, 0x11
(«нет денег», «нельзя покрасить», бомба) в exe — пара 27/28 банка фронтенда со скоростью 0,841 и
защитой lastFrameGeneral, а порт играл на них джингл «часть миссии» 18/19; этот джингл в exe —
случаи 0xC, 0xD, 0x2B. Двери гаража теперь звучат: у каждого гаража свой CAEDoorAudioEntity
(`AudioEngine::GarageDoor`), банк 51 в слоте 31 грузится при инициализации (0x5B9DE4).

Отличия и не перенесено (в лог один раз):
- Порядок дверей для FindDoorsWithGarage — порядок карты дверей хоста, а не пула объектов (пула
  нет); при двух дверях на равном расстоянии может выбраться другая.
- `m_nWhoIsInControlOfTheCamera == 2` (кинокамера) не передаётся: хост не хранит, кто управляет
  камерой. Кинокамера в гараже выключена, разница — только у визита, начатого под ней.
- Камера гаража для игрока пешком (ветка педа в CamControl, проверка зоны 0x5291AA) и камера
  лестниц CCullZones для мотоцикла не перенесены: пешком поля гаража сбрасываются
  (`Garages: not ported, the garage camera of a player on foot`).
- Вход-выход двери CAEDoorAudioEntity::AddAudioEvent(event, CPhysical*) (0x4DC9F0) не перенесён.

## Мод-шопы: апгрейды машин (VehicleUpgrades) в игре

Ядро — `sa::upgrades` (`VehicleUpgrades.h`): флаги моделей (0x4C4570), carmods.dat (0x5B65A0),
CVehicle::AddVehicleUpgrade (0x6E3290) и RemoveVehicleUpgrade (0x6DF930) доказаны
`garages_behavior`. Для хоста добавлены (gtasa-pc-matching, адреса 1.0 US): GetUpgrade (0x6D3650,
без атома гидравлика/стерео/нитро отвечают флагами), GetReplacementUpgrade (0x6D3A50),
SetupUpgradesAfterLoad (0x6E3400), NitrousControl(count ≠ 0) (0x6A3EA0), CShopping::
StoreVehicleMods / RestoreVehicleMods (0x49B280 / 0x49B3C0, часть с апгрейдами), узел ремонта
BuyCarMod (0x49B0E0) и слот GET_CURRENT_CAR_MOD.

Где exe зовёт AddVehicleUpgrade/RemoveVehicleUpgrade и что из этого подключено
(`Source/SaUnreal/Private/SaVehicleUpgrades.cpp`, лог `LogSaVehicleUpgrades`):

- Скрипты (`ScriptCommandsVehicleMods.cpp`, мир `ScriptWorldVehicleMods.h`): 06E5–06ED
  (доступные моды, тип мода, добавить/убрать, стриминг, покраски), 07FF SET_CAR_HYDRAULICS,
  0803 DOES_CAR_HAVE_HYDRAULICS, 096B/096C STORE/RESTORE_CAR_MOD_STATE, 096D GET_CURRENT_CAR_MOD,
  0988, 09E9 GIVE_NON_PLAYER_CAR_NITRO, 09FE. 0720–0722 (классы колёс) в 1.0 — пустые case без
  чтения параметров, не регистрируются. Подключено.
- BuyCarMod (магазин, `carModBought`): апгрейд на машину игрока и FixTyre четырёх колёс для колёс.
  Подключено; FixPanel/FixDoor бамперов, капота и багажника не перенесены (лог один раз).
- Конструктор CAutomobile (0x6B0BD7): HF_HYDRAULICS_GEOMETRY и `(rand() & 3) == 0` → гидравлика.
  Подключено для машин трафика (после rand семени CEntity, как идут конструкторы) и CREATE_CAR;
  машины генераторов, блокпостов и проверочные машины его пока не вызывают.
- Чит Funhouse в GenerateOneRandomCar (0x431998): гидравлика каждой новой машине трафика.
  Подключено.
- CStoredCar::RestoreCar → SetupUpgradesAfterLoad: в хосте нет StoreCar/RestoreCar (см. ниже),
  `FSaVehicleUpgrades::SetupAfterLoad` готов для них. Сохранение машин с апгрейдами — там же.

Как хост держит состояние: `VehicleUpgradeState` на каждую ASaVehicle; m_nHandlingFlags, число
нитро и m_fTyreTemp — у физики машины: читаются перед вызовом и пишутся обратно после. Когда шаг
физики сжёг последний заряд нитро (NitrousControl снимает NOS_INST и RemoveUpgrade(15)), атом
бутылки снимается в состоянии при следующем обращении. Точки крепления `ug_*` берутся из glb
(роль `upgradeMount`): есть ли `ug_nitro` (без него нитро ставится без атома: SetVehicleUpgradeFlags, parentCompId < 0) и parentCompId для
ремонта BuyCarMod — узел подвижного кадра, на котором висит точка, 1 (шасси) иначе.

Не перенесено (каждое — строка в логе один раз):

- **Атомы апгрейдов не рисуются**: CVehicle::AddUpgrade / AddReplacementUpgrade (модели
  `vehicles/upgrades/*.glb` на точках `ug_*`, замена колёс/выхлопа/бамперов, повреждённые копии,
  m_wheelScale колёс) требуют, чтобы ASaVehicle брала дополнительные атомы на свои кадры со своим
  освещением и затуханием. Состояние, флаги управляемости, нитро и масштаб колёс ведутся.
- **data/carmods.dat**: конвертер не кладёт его в content. Хост ищет `content/data/carmods.dat`,
  затем `<SaGameDir>/data/carmods.dat`; без него ни одна модель не апгрейд (флаги ставит только
  LoadVehicleUpgrades), моды и гидравлика лоурайдеров ничего не делают — предупреждение в логе.
  На машине владельца сейчас файла нет ни там, ни там: нужен шаг копирования в
  `tools/setup_content.ps1`.
- Меню мод-гаража — скриптовое (carmod1.scm); у машины игрока, созданной не скриптом, нет
  скриптового хэндла (GET_CAR_CHAR_IS_IN даёт −1), поэтому команды модов на ней пока не
  работают — лог `a car handle without a host vehicle`.
- Покраски (ремапы, 06EC/06ED/0988): GetNumRemaps 0, как и раньше (ремапов в порте нет).
- Басы стерео (CAudioEngine::SetRadioBassSetting), сброс гидравлики в ClearVehicleUpgradeFlags
  (m_aSpecialColVehicle, SetupSuspensionLines), 09FE m_nSuspensionHydraulics, компоненты
  повреждений в Store/RestoreVehicleMods, StopNitroEffect.
- Стриминг апгрейдов: модели читаются с контентом машины, REQUEST/HAS_VEHICLE_MOD_LOADED сразу
  «загружено».

Проверено: `vehicle_mods_behavior` (ядро и команды VM на одной машине); нарочные поломки пойманы
все 6: модель нитро в GetUpgrade, очистка слота в SetupUpgradesAfterLoad, снятие апгрейдов в
RestoreVehicleMods, освобождение парного апгрейда в 06EB, вкл/выкл 07FF, узел выхлопа в 096D.
Сценарий `vehicle-upgrades-funhouse` (чит CRAZYTOWN в трафике у Гроув-стрит, ждёт `+ 1087`)
добавлен, не запускался; без carmods.dat он упадёт — это и есть проверка данных.
Сборка Unreal — одна, `tools\build_branch.ps1`. Игра не запускалась.

## Отличия и что не перенесено (каждое пишется в лог один раз: `Garages: not ported, …`)

- Пул машин: в хосте нет CVehiclePool; порядок — машина игрока, трафик, машины скриптов. Слот 0
  (который TidyUp пропускает) не выдаётся никому.
- CWorld::Remove машины гаражами (TidyUpGarage, хранение в укрытиях и штрафстоянках), StoreCar /
  RestoreCar с машинами хоста, дробилка, бомбы и детонатор, CallOffChaseForArea (погонь нет),
  цветной дым перекраски, флаги bDisableParticles и
  bHasBeenResprayed (их никто в порте не читает), объекты в FindObjectsIntersectingCube (машины и
  пед проверяются по ограничивающей сфере).
- Ремапов в порте нет: GetRemapIndex −1. Цвета 3 и 4 — 0 (carcols — пары). ChooseVehicleColour при
  перекраске — тот же выбор, что при создании машины (второй взгляд «как у машины игрока» не
  перенесён, как и при создании).
- Запись +0x8E4 закрывающейся покрасочной у мотоцикла (за пределами CBike) не повторяется.
- Сообщение гаража рисуется по состоянию последнего шага (шаг 30 Гц), а не по таймеру кадра.
- Деньги: скриптовый игрок, без скриптов — собственные деньги читов.

## Проверено

- Баг 294: оракул `garages_comparison` с новым случаем `doors` (2000 пулов объектов до 12 слотов,
  свободные слоты, чужие гаражи, с матрицей и без) — 47292 случая, 0 расхождений. Нарочные
  поломки: `<=` → `<` в сравнении расстояний (114), половина высоты (752), обход пула с начала
  (148) — пойманы все 3. Камера (`TestGarageCamera` в `garages_behavior`) и звук
  (`GarageFrontendChecks` в `audio_engine_behavior`) — поведенческие тесты, не оракул: ветка
  CamControl встроена в функцию на 2400 строк и в Unicorn не запускается. Из трёх поломок звука
  пойманы 2 (порог 1900 мс, 300 мс у двери); номера звуков тест не проверяет.
- Баг 294 в игре: сценарий `payspray-idlewood` на пакете ветки (`build\package-branch2`,
  off-screen, кадры каждые 0,5 с через `tools\capture_scenario_series.ps1`, звук в WAV). Лог: точка
  камеры (2081,48; −1831,42; 16,56) от одной двери, переход 18 → 15 за 1350 мс ещё до закрытия двери
  (как в exe: флаг ставится, когда машина целиком внутри, 0x44AB04), событие 0x10 запросило звуки
  покраски, звуки двери closed/opened запрошены, после выезда задним ходом — переход 15 → 18 с
  m_bJustCameOutOfGarage. Кадры (контактный лист `bug-294-camera.png` в общей папке заметок сессий):
  камера снаружи, закрытая дверь, надпись GA_2, дверь поднимается, камера возвращается к машине.
  Не проверено: слышимость звука на слух (в WAV его не выделить на фоне двигателя), кадры оригинала
  для сравнения точки камеры, камера гаража пешком.

- Оракул `garages_comparison` (45292 случая, 0 расхождений), включая новые `find` (600 групп по
  2–5 гаражей) и `dpose` (3000 поз дверей). Нарочные поломки: радиус 7→6 (150 расхождений),
  порядок умножений в высоте двери (20), знак угла поворота (1508) — пойманы все 3.
- Сценарий `payspray-idlewood` на пакете ветки (`build\package-branch5`, off-screen) прошёл: 50
  гаражей из 52 строк `grge` (две строки SFe.IPL без имени отбрасывает sscanf, как в exe), дверь
  `sprLAe` найдена, машина въехала и встала: дверь 1→2→0, через 2 с перекраска (цвета 81 27),
  розыск 2→0, деньги 250000→249900, сообщение GA_2, дверь 0→3→4. Кадры не снимались: как выглядят
  поднятая дверь и надпись, на глаз не проверено. Не проверено также: остальные типы гаражей в игре,
  сохранение блока GARAGES из хоста, кадры оригинала.
