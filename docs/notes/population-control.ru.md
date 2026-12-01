# Население во время сюжетных сцен (баги 222, 225)

Источник истины — gta_sa.exe 1.0 US. Ядро: `Population.cpp`, `CarCtrl.cpp`, `PathFind.cpp`;
хост: `SaBootstrapPopulationControl.cpp`, `SaScriptWorld.cpp` (блок «Population control»),
`SaBootstrapScripts.cpp`.

## Что делает exe

- `CCutsceneMgr::LoadCutsceneData_preload` (0x5B0653, 0x5B0664) запоминает
  `CPopulation::PedDensityMultiplier` (0x8D2530) и `CCarCtrl::CarDensityMultiplier` (0x8A5B20) в
  0xBC1D6C/0xBC1D68; `LoadCutsceneData_postload` (0x5AFBD4) ставит обе в 0;
  `DeleteCutsceneData_overlay` (0x5AFD83, 0x5AFD8F) возвращает сохранённые. Поэтому INTRO1 после
  CLEAR_CUTSCENE сам задаёт 01EB 0.0 и 03DE 0.2.
- `CPopulation::Update` (0x61673B) не вызывает `AddToPopulation`, пока
  `ms_cutsceneProcessing` (0xB5F852).
- `CCarCtrl::GenerateRandomCars` (0x4341C0): пока `ms_running` (0xB5F851), машин нет, а
  `CountDownToCarsAtStart` = 2.
- Очистка миссии (0x468560, 0x4685C3/0x4685CD): обе плотности = 1.0.
- CLEAR_AREA (0x0395) → `CWorld::ClearExcitingStuffFromArea` (0x56A0D0): педы, кроме игрока и
  последователей его группы, при `(y−cy)² + (x−cx)² < r²` (высота не важна) — `RemovePed`;
  машины в том же круге, не запертые, `CanBeDeleted`, вне гаража-укрытия — с водителем и
  пассажирами; затем временные объекты, огонь, взрывы, снаряды (по флагу), пикапы.
- CLEAR_AREA_OF_CARS (0x03BA) → `CWorld::ClearCarsFromArea` (0x566610): `min ≤ p ≤ max` по
  трём осям.
- SWITCH_ROADS_ON/OFF (0x01E7/0x01E8, вызовы 0x47DC30/0x47DD14) и SWITCH_PED_ROADS_ON/OFF
  (0x022A/0x022B, 0x47EBB6/0x47ECA7), 091E (0x476B8E): углы меняются местами только при
  `a > b` (FCOMP, `TEST AH,0x41`), затем `SwitchRoadsOffInArea` / `SwitchPedRoadsOffInArea`.

## Перенесено

- Ядро: `CarCreationInputs::cutsceneRunning`; `IsInClearAreaRadius`, `Population::ClearArea`
  (снятые педы уходят через `TakeRemoved`, ссылки моделей отпускаются); `IsInClearCarsBox`;
  `ScriptRoadSwitch` (сортировка углов как в exe).
- Хост: плотности в игровом режиме (`PedDensityMultiplier`, `CarDensityMultiplier`) идут во входы
  населения и трафика; сохранение/обнуление/возврат при LOAD/CLEAR_CUTSCENE (и в тестовом
  `-SaCutscene=`); `In.cutscene` = `IsProcessing()`, `cutsceneRunning` = `IsRunning()`;
  сброс в 1 в `MissionCleanup`; CLEAR_AREA и CLEAR_AREA_OF_CARS снимают педов населения и
  машины трафика (машина игрока остаётся); переключатели дорог — в `Streamed->Paths`.
- `-SaGameShots=ms,ms` — кадры по игровому времени (скриптовые сцены между роликами),
  `<SaCaptureName|game>_game_<ms>.png`, в логе камера и позиция игрока.

## Не перенесено

- CLEAR_AREA: временные объекты, огонь, взрывы, снаряды, тени, пикапы (в лог один раз).
- Последователи группы игрока среди педов населения не учитываются (население в группы не
  вступает); запертые машины и гараж-укрытие для трафика не проверяются (в трафике их нет).
- Возврат переключателей дорог после миссии (`TidyUpNodeSwitchesAfterMission`) хост не зовёт.

## Проверки

- `population_spawn_behavior`, `car_population_behavior`, `pathfind_behavior`: радиус (строго
  меньше, высота, NaN), последователь остаётся, ссылки моделей, нет педов при кат-сцене; коробка
  включительно, NaN; нет машин при кат-сцене и счётчик 2; сортировка углов (включая +0/−0).
  Намеренные поломки: `<`→`<=` радиуса, отключение проверки кат-сцены, `<=`→`<` коробки,
  `>`→`>=` сортировки — поймано 4 из 4.

## Баг 222: сцена после INTRO1A (разбор по main.scm и exe, в игре не проверено)

Миссия 11 (INTRO1), 0x03134D–0x031531 (адреса VM): после CLEAR_CUTSCENE — 01EB 0.0,
03DE 0.2, CLEAR_AREA 2494.9,−1682.2 r 50, камера 015F/0160 у двери дома CJ, затем
`SKIP_CUTSCENE_START` (0707) с меткой 0x031531 и движение камеры 0936/0920 за 9 с с
persist (092F/0930 = 1). Камера в конце смотрит на запад вдоль Grove Street — так задано
скриптом, это не ошибка. Дальше скрипт ждёт: CJ и Smoke в машине 41 (05CA/05CB, 00DB), езду
05D1 к 2414.7,−1656.4 и четыре реплики диалога ($86 = 4: 03CF/03D0/03D1/03D2, подпрограмма
0x035D30). Конец — 0x031531: SKIP_CUTSCENE_END, затемнение, FUNERAL, INTRO1B.
Клик мышью — кнопка пропуска (`IsCutsceneSkipButtonBeingPressed`): он прыгает на 0x031531.
Значит, в игре сцена застряла на одном из ожиданий, а клик её пропустил. Какое именно
ожидание не выполняется, покажет сценарий `intro1-scene` (`-SaScriptTrace=intro1`, адрес
скрипта миссии раз в 10 с, кадры `-SaGameShots`); его не запускал (правило «пишем сейчас,
проверяем один раз»).

## Баг 270: после кат-сцены у дома CJ нет машин, но слышен двигатель

Жалоба (пользователь, 2026-11-24, пакет 8831637e): на кольце Grove Street нет машин, но вокруг
звуки машин; на соседней улице машины есть.

### Что нашлось

- Трафика на кольце нет и в оригинале: MAIN выключает дороги кольца при старте —
  `SWITCH_ROADS_OFF 2430..2500, −1677..−1653, 0..20` по адресу VM 0x00E259 (лог: «car roads off in
  2430.0..2500.0 −1677.0..−1653.0»), и ни MAIN, ни одна из 135 миссий их не включает
  (`tools/scm_decode.py` по всему main.scm, поиск 01E7/01E8 с этими углами). Плотность после
  кат-сцены возвращается (см. выше), CLEAR_AREA_OF_CARS тут ни при чём. Кадром оригинала не
  проверялось: вывод по main.scm.
- Звук — аудиосущность машины, которая больше не обслуживается. INTRO1 даёт CJ машину 41 (peren,
  CREATE_CAR у дома 2494.9,−1682.2), переносит его из неё (0362 по 0x0315BA), отпускает её
  (MARK_CAR_AS_NO_LONGER_NEEDED по 0x032483) и сажает на BMX. В порте: команда отпуска была пустой,
  машина навсегда стояла у дома; при смене машины игрока прежняя выпадала из обслуживания звука,
  и её `CAEVehicleAudioEntity` продолжала последние петли (двигатель игрока или холостой ход) на
  месте. Удалённые машины (DELETE_CAR, Destroy) свою сущность тоже не закрывали.

### Что делает exe

- `CTheScripts::CleanUpThisVehicle` (0x486670 → 0x1565CA0; MARK_CAR_AS_NO_LONGER_NEEDED и
  `CMissionCleanup::Process`): только для машины миссии (+0x4A4 == 2) — снимает bIsLocked,
  bDontApplySpeed, bDisableCollisionForce, `RemoveFromInterestingVehicleList` (0x423ED0 →
  0x1561040), `StopPlaybackRecordedCar` (0x45A280), `SetVehicleCreatedBy(1)` (0x6D5D70).
- `CCarCtrl::apCarsToKeep` / `aCarsToKeepTime` (0x969084 / 0x96907C, два места):
  `RegisterVehicleOfInterest` (0x423DE0) из `CPlayerPed::ProcessControl` (0x60F5B0) каждый шаг,
  пока игрок в машине; `PruneVehiclesOfInterest` (0x423F10, из `CGame::Process` 0x53C0B2) на кадрах
  `(frame & 63) == 19` при z игрока < 950 (FCOMP, NaN не чистит) убирает записи старше 180000 мс.
- `CCarCtrl::PossiblyRemoveVehicle` (0x424F80) для любой машины, которую `CanBeDeleted` (0x6D1180:
  никто не садится/выходит, водитель и пассажиры не миссии, машина не миссии и не постоянная):
  вдали — на экране bFadeOut, вне экрана удаление; «интересная» машина вдали остаётся.
- `CVehicle::RemoveDriver` (0x6D1950): статус ABANDONED; двигатель гаснет, если водитель не
  игрок. Брошенная игроком машина с работающим двигателем слышна на холостом ходу, пока существует.
- Деструкторы всех классов машин зовут `CAEVehicleAudioEntity::Terminate` (0x4FB8C0).

### Перенесено

- Ядро (`CarCtrl.h/.cpp`): `VehiclesOfInterest` — Register / IsInteresting / Remove / Prune.
- Хост: MARK_CAR_AS_NO_LONGER_NEEDED и очистка миссии делают машину скрипта случайной
  (`FCar::Released`, `ReleaseScriptCar`); машина, которую игрок сменил на другую, тоже случайная,
  если её не держит скрипт. `RemoveDistantParkedCars` (после прохода трафика в `UpdateTraffic`)
  удаляет их по правилу расстояния `PossiblyRemoveVehicle` с затуханием на экране; держат машину
  игрок (своя машина), педы скрипта внутри, «интересность». `StepParkedCars`: регистрация машины
  игрока, Prune, обслуживание звука припаркованных машин, у которых уже есть сущность (без игрока,
  статус из `SyncPedVehicles`). `ASaVehicle::EndPlay` → `VehicleEndPlay`: Terminate сущности.
- Лог раз в 10 с: «Vehicles: traffic …, random parked … (removed …), within 50 m …; vehicle audio
  entities … (traffic …), without a vehicle N» — N > 0 значит звук без машины.

### Не перенесено, отличия

- Текущая машина игрока (`Vehicle`) не удаляется, даже если exe удалил бы её вдали: хост держит её
  сессию (отличие).
- Второе и третье правила `PossiblyRemoveVehicle` (застрявшая машина, сгоревшая через 60 с), гараж-
  укрытие, кран, конвой и расширенные дальности удаления (полиция, m_nTimeTillWeNeedThisCar,
  createdBy 3) для отпущенных машин не проверяются; CLEAR_AREA их не убирает.
- bIsLocked, bDontApplySpeed, bDisableCollisionForce хост не хранит.
- Машины скриптов под ИИ или записью по-прежнему без звука двигателя (их сущность не заводится).
- Педы скрипта после MARK_CHAR_AS_NO_LONGER_NEEDED случайными не становятся, поэтому машина с
  таким педом внутри остаётся.

### Проверки

- `car_population_behavior`, раздел `VehiclesOfInterestList`: обновление времени, вытеснение
  старейшей (равные — первая), удаление, Prune (ровно 180000 мс держится, только кадр 19 из 64,
  z 950 и NaN не чистят, перенос суммы времени). Намеренные поломки (`<`→`<=` старейшей и времени,
  `<`→`<=` z, без проверки кадра, Remove не очищает) — поймано 5 из 5.
- Сценарий `cutscene-parked-cars-270` (INTRO1: peren отпущена и удалена, «without a vehicle 0»).
