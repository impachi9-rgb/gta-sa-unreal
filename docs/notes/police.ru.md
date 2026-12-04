# Полиция и розыск 1–6 (ветка claude/blissful-sammet-ecbff3)

Источник истины — gta_sa.exe 1.0 US (`sa-exe`); gta-reversed — карта имён. Розыск из скриптов и
читов был влит раньше (`wanted.ru.md`).

## Портировано (ядро)

| Что | Адреса | Где | Проверка |
|---|---|---|---|
| Список полицейских в погоне: SetPursuitCop, CanCopJoinPursuit (оба), ComputePursuitCopToDisplace, RemovePursuitCop (оба), RemoveExcessPursuitCops, IsClosestCop, IsInPursuit, починка списка в конце Update | 0x563060, 0x562FB0, 0x562F60, 0x562B00, 0x562C10, 0x562300, 0x562C40, 0x5627D0, 0x562330, 0x562DE0 | `Wanted.h/.cpp` | оракул `police_pursuit`: 4633 шага бит в бит, 14/14 мутаций |
| WorkOutPolicePresence, ClearWantedLevelAndGoOnParole, UpdateEachFrame | 0x5625F0, 0x5625A0, 0x562360 | `Wanted.h/.cpp` | тот же оракул (пулы — поддельные CPool) |
| CCrime::ReportCrime, FindImmediateDetectionRange, PoliceDontCareAboutCrimesAgainstPedType | 0x532010, 0x531FC0, 0x608A40 | `Wanted.h/.cpp` | тот же оракул |
| CCarAI: FindPoliceCarMission/Bike/Speed, MellowOutChaseSpeed(Boat), TellCarToRam/Block/Follow, AddPoliceCarOccupants | 0x41C9D0, 0x41CA40, 0x41CAA0, 0x41D3D0, 0x41CB70, 0x41C8A0, 0x41C900, 0x41C960, 0x41C070 | `PoliceCars.h/.cpp` | оракул `police_cars`: 6000 случаев, 12/13 мутаций (пропущена: бросок 1 из 100) |
| Решение «полицейская машина» в GenerateOneRandomCar, отказ классов 13/24 при розыске, полиция бунта | 0x43016A..0x43020C, 0x430243, 0x430263 | `PoliceCars.h/.cpp` | поведенческий тест в `police_cars_comparison` |
| Погоня: RAMPLAYER_CLOSE (3), BLOCKPLAYER_CLOSE (5, SteerAICarWithPhysicsTryingToBlockTarget), HANDBRAKESTOP (6, …_Stop); 2 и 4 идут в FollowPath, как exe | 0x436ABF, 0x4335E0, 0x428990, таблица 0x437BD4 | `CarAIPoliceChase.cpp`, `CarAIMission.cpp` | **оракула нет** (план: копия `prepare_car_escort_oracle.py`, вторая машина — машина игрока через хуки FindPlayerVehicle/Speed/Coors/Entity); только сборка |

## Второй заход (арест, копы, блокпосты, вертолёт, хост)

| Что | Адреса | Где | Проверка |
|---|---|---|---|
| Путь BUSTED CGameLogic::Update (case 2), CPlayerInfo::ArrestPlayer | 0x4430C3, 0x442D20, 0x56E5D0 | `GameLogic.h/.cpp` | `busted_behavior` |
| CCopPed::CCopPed (модель, оружие, броня, дальность, меткость по типу), GetDefaultCopModel, CanBeArrested, тип копа по машине (AddPedInCar) | 0x5DDC60, 0x407C00 (тело 0x156C9E0), 0x5DF060, 0x613A00 | `CopPed.h/.cpp` | `cop_ped_behavior` |
| Задачи ареста: первый подзадача CTaskComplexArrestPed, CTaskSimpleArrestPed ProcessPed/StartAnim/FinishAnim | 0x6907A0, 0x68B8A0, 0x68B7E0, 0x68B7D0 | `CopPed.h/.cpp` | `cop_ped_behavior` |
| CRoadBlocks: Init (roadblox.dat), GetRoadBlockNodeInfo, GenerateRoadBlocks, Register/ClearScriptRoadBlocks | 0x1568D90, 0x460EE0, 0x4629E0, 0x156AB70, 0x156EF70 | `RoadBlocks.h/.cpp` | `roadblocks_behavior` (+ ROADBLOX.DAT контента: 325 узлов) |
| CHeli::UpdateHelis | 0x6C79A0 | `PoliceHelis.h/.cpp` | `police_helis_behavior` |
| Полицейская машина в GenerateOneRandomCar: решение, отказ классов 13/24, бунт, миссия/скорость/стиль (0x43080B), счётчики | 0x43016A, 0x430243, 0x430263, 0x43080B, 0x431C4B | `CarCtrl.cpp` | `car_population_behavior`, `traffic_ai_behavior` без изменений |
| CVehicle::IsLawEnforcementVehicle | 0x6D2370 | `PoliceCars.h` | — |

Хост (не компилировался):
- `SaBootstrapPlayerDeath.cpp`: арест по PEDSTATE_ARRESTED, STAT 0x85, конец войны банд, текст BUSTED (5 с, стиль 2),
  штраф по уровню, воскрешение у FindClosestPoliceRestartPoint, `-SaArrestAt=<с>` ставит PEDSTATE_ARRESTED.
- `SaBootstrapTraffic.cpp`: CWanted игрока в CarCreationInputs (уровень, пределы погони, SWAT/FBI/армия для модели),
  `modelIsBike`, `modelMaxVelocity` (трансмиссия handling), тип машины в FTrafficCar, numLawEnforcerCars вниз при удалении.
- `SaBootstrapTrafficOccupants.cpp`: экипаж полицейской машины — AddPoliceCarOccupants и копы CopPedForType.
- `SaBootstrapWanted.cpp`: WorkOutPolicePresence(игрок, 18) по полицейским машинам трафика и их копам; «уходит»
  на машине полиции, вертолёте или самолёте.
- Сценарии (добавлены, не запускались): `busted-police-station`, `police-traffic-cars`.

## Блокпосты в игре (ветка claude/wire-roadblocks-heli-955009)

| Что | Адреса | Где | Проверка |
|---|---|---|---|
| CRoadBlocks::CreateRoadBlockBetween2Points: модель (армия/FBI/SWAT/бунт/машина копа по умолчанию), число машин, поворот к игроку, место на дороге, PlaceOnRoadProperly, проверка места, сохранение машины (up.z > 0.94), копы в машине, барьеры roadworkbarrier1 (до 8, TEMP_OBJECT на 600 с) | 0x4619C0 | `RoadBlocks.h/.cpp` (`CreateRoadBlockBetween2Points`, `RoadBlockWorld`, `RoadBlockLayout`) | оракул `roadblock_executable_comparison`: 3000/3000 случаев, 12996 машин/обломков/барьеров бит в бит, сид rand в конце совпадает |
| CRoadBlocks::GenerateRoadBlockPedsForCar: смещения копов у машины и фургона, присед | 0x461170 | `RoadBlocks::RoadBlockPedsForCar` | поведенческий тест `roadblock_comparison` (оракула нет: функция без вызовов, таблицы смещений проверены по exe вручную) |
| GenerateRoadBlocks создаёт блок сразу при выборе (порядок rand как в exe) | 0x4629E0 | `RoadBlocks::Inputs::create` | тот же оракул через сид; `roadblocks_behavior` |

Оракул: `tools/prepare_roadblock_oracle.py` запускает 0x4619C0 в Unicorn с хуками (rand, ClearSpace,
PlaceOnRoadProperly, FindGroundZFor3DCoord, конструкторы машин и объектов, CWorld::Add, StartFire)
на детерминированном «мире» и пишет созданные сущности. Намеренные поломки: 6 из 8 пойманы; не пойманы
`numObjects > 7` вместо `> 8` (эквивалентна: зажим всё равно даёт 8) и `dot <= 0` (точный ноль
в случаях не встречается).

Хост (`SaBootstrapRoadBlocks.cpp`, категория `LogSaRoadBlocks`, выключатель `-SaNoRoadBlocks`):
- читает `data/paths/ROADBLOX.DAT`; раз в кадр после GenerateRandomCars (как CGame::Process 0x53C1C6)
  вызывает GenerateRoadBlocks с уровнем розыска, машиной и скоростью игрока;
- машина блокпоста — `ASaVehicle` из моделей трафика; высота над дорогой и
  PlaceOnRoadProperly — через `sa::scriptcar::PlaceAutomobileOnRoadProperly` и вертикальные лучи коллизии;
  сохранённые машины проявляются как припаркованные (альфа 0→255) и держатся в машинах скриптов
  до `keepUntil`, остальные удаляются, как в exe;
- ClearSpaceForRoadBlockObject: сферы машин трафика, машин блокпостов, игрока и педов против коробки;
  не больше двух удаляемых, игрок и его машина не удаляются;
- барьер — объект скрипта модели 1228 (roadworkbarrier1 из dynamic.IDE), матрица из ядра;
  старые барьеры в зоне удаления нового блока убираются; по истечении 600 с барьер удаляется;
- копы (RemoveDistantCars 0x42CD10, ближе 54.5 м по 2D): RoadBlockPedsForCar, модель CopPedForType,
  FindZCoorForPed, амбиентный пед типа 6 (коп) стоит на месте; в WorkOutPolicePresence машины и копы
  блокпоста считаются полицией;
- `-SaRoadBlockChance=N` (диагностика) подменяет шанс блокпоста уровня розыска, чтобы сценарий
  не ждал броска.

Не перенесено (лог один раз при чтении ROADBLOX.DAT):
- задачи и оружие копов блокпоста (CTaskComplexWanderCop, CTaskSimpleStandStill, пистолет, присед
  при стрельбе — флаг посчитан, но не применяется), сирены, открытые двери машин, повернутых к игроку;
- коллизия барьеров (объект скрипта рисуется, физики нет), ожидание «вне поля зрения» перед удалением
  TEMP_OBJECT;
- блокпосты банд из скриптов (обломки MI_ROADBLOCKFUCKEDCAR1 — модели нет ни в одном IDE, огонь,
  педы банд): ядро их считает, хост пишет в лог и не строит.

Отклонения: нет. Шанс блокпоста меняется только по `-SaRoadBlockChance` (диагностика).

Проверено: headless-ядро, `roadblock_comparison` и `roadblock_executable_comparison`
(`SA_WANTED_EXE`), `roadblocks_behavior`. Сценарий `police-roadblocks` (logic): розыск 4 читом,
игрок едет на машине от Грув-стрит на запад, ожидаются строки блока, машины и копа.
Прогон off-screen (exe слота ветки поверх пака main, `toolsranch_package.ps1`; слоту на время
сборки дан junction `Plugins\Vendor` на плагины main, иначе DLSS не грузится): за 110 с — 5 блоков,
первые два пустые (модель 596 ещё не загружена: exe так же ничего не ставит), блоки 3–5 по 2–3
машины 596 и по 8 барьеров, копы -300000…-300004 (модель 280, присед); код выхода 777003 после
остановки движка — известный, не от этой ветки. Не проверено глазами: как блок выглядит, стоят
ли барьеры и копы на земле.

## ИИ полицейского вертолёта (ядро; ветка claude/wire-roadblocks-heli-955009)

| Что | Адреса | Где | Проверка |
|---|---|---|---|
| CHeli::GenerateHeli: место (250 м по случайному углу, разворот за ±3000, +50 м, гора Чилиад — над целью не ниже 560, не ниже земли + 20), миссия 40/41, скорость 70/35, высоты 20/12 и 30/27, ротор 0.165, матрица на цель | 0x6C6520 | `PoliceHelis.h/.cpp` (`PoliceHeliAI::GenerateHeli`) | оракул `police_heli_executable_comparison` |
| CCarCtrl::FlyAIHeliInCertainDirection: дважды в секунду высота по лучу вниз-вперёд и обход препятствия креном, газ по высоте, рысканье, тангаж (торможение у цели, разворот, крейсерская скорость, SpeedCheat, «стоп») | 0x429A70 | `PoliceHeliAI::FlyAIHeliInCertainDirection` | тот же оракул |
| SteerAIHeliAsPoliceHeli (высота не ниже цели и 6 м, дальше 50 м — не ниже 25 м; при здоровье < 230 — миссия 42), SteerAIHeliFlyingAwayFromPlayer | 0x42AAD0, 0x42ACB0 | `PoliceHeliAI::SteerAIHeliAsPoliceHeli/FlyingAwayFromPlayer` | тот же оракул |

Оракул: `tools/prepare_police_heli_oracle.py` вызывает четыре функции exe в Unicorn (GetATanOfXY,
Normalise, SetTranslate — родной код; rand, ProcessLineOfSight, FindGroundZForCoord, FindPlayerCoors,
конструктор CHeli — заглушки); 3000/3000 случаев (582 GenerateHeli, 1181 полёт, 578 погоня, 659 отлёт)
бит в бит вместе с сидом rand. Время 0..2^32, чтобы ловить знак остатка. Намеренные поломки:
4 из 5 пойманы — 0.2 вместо 0.1 в газе (127 случаев), остаток времени в int32 (285), cos в float
вместо x87 (16), `>=` вместо `>` в выборе крена (41); не поймана сумма квадратов в другом порядке
в расстоянии до препятствия (влияет только на равенство сторон).

Хост (`SaBootstrapPoliceHelis.cpp`, категория `LogSaPoliceHelis`, выключатель `-SaNoPoliceHeli`):
- раз в кадр (после шага скриптовых машин) — `PoliceHelis::Update` (CHeli::UpdateHelis) с
  NumOfHelisRequired уровня розыска, PlayerNoRain, currArea и погодой; модель polmav (497)
  запрашивается, когда вертолёт нужен (в таблице машин трафика только строки `car` VEHICLES.IDE,
  поэтому хост добавляет имя polmav и держит модель вне списка зоны — трафик её не берёт);
- `generateHeli` — `PoliceHeliAI::GenerateHeli` (земля — CWorld::FindGroundZForCoord), `ASaVehicle`
  со STATUS_PHYSICS и ротором 0.165; m_nRandomSeed — бросок rand при создании;
- каждый шаг 30 Гц — миссия 40: SteerAIHeliAsPoliceHeli по игроку, 42: SteerAIHeliFlyingAwayFromPlayer;
  лучи — CollisionWorld::ProcessLineOfSight (здания, shoot-through); четыре управления идут в
  `VehicleFrameInput::aiHeliYaw/Pitch/Roll/Throttle`, которые ветка STATUS_PHYSICS
  `ProcessAI` кладёт в `heli.lateral/pitch/roll/throttle` (как SteerAICarWithPhysics в exe, а не
  клавиатурный `HeliProcessControlInputs`), дальше `HeliFlyingControl` как у игрока;
- удаление по `remove` (улетел дальше 170 м) и сброс слота по `drop` (разбит). Сброшенный вертолёт
  в exe — обычная машина, которую убирает CCarCtrl::RemoveDistantCars; хост вместо этого удаляет его
  дальше тех же 170 м (подмена, пишется в лог);
- в WorkOutPolicePresence вертолёт не считается, пилота-педа нет (SetUpDriver не перенесён).

Не перенесено (лог один раз): новостной вертолёт (флаг новостей CWanted::UpdateEachFrame хосту не
подаётся, SteerAIHeliAsNewsHeli нет), прожектор (SearchLightCone 0x6C58E0), стрельба, SendDownSwat,
столкновения лопастей.

Прогон off-screen `police-heli` (logic, 100 с; exe слота поверх пака main, junction `Plugins\Vendor`
на время сборки): розыск 4 читом, polmav загрузился, «heli 1 (model 497, mission 40) made at …, 250.0 m
from the player», дальше вертолёт снижается к высоте 25 м и подлетает: 209.8 → 169.4 → 129.2 → 89.0 →
48.7 → 8.4 м, затем кружит над игроком (8–48 м, желаемая высота 14.1 м по лучу вниз). Второй
вертолёт не появился: розыск сам упал до 3 (нужен один). Код выхода 777003 после остановки движка —
известный. Не проверено глазами: как вертолёт выглядит и крутится ли ротор; разбитый вертолёт и отлёт
(миссия 42) в прогоне не случились.

## Модели полиции (баг 233)

- `CStreaming::StreamCopModels` (0x40A150, тело 0x156C100 под SecuROM; ветка мотоцикла-копа
  обфусцирована и идёт по gta-reversed): `sa::cop::StreamCopModels` в `CopPed.cpp`. Вызывается из
  `LoadInitialPeds` (0x40D3D0, игрока ещё нет: уровень LS, без мотоцикла) и в начале
  `StreamVehiclesAndPeds` (0x40B700) раз в шаг 30 Гц. Мотоцикл-коп переключается каждые 30–50 с
  (GetRandomNumberInRange(30000, 50000)) при розыске ниже 3 вне деревни. Тест `cop_ped_behavior`.
- Хост (`SaBootstrapTraffic.cpp`): копа и машину читает как остальные модели; машина полиции не
  попадает в список загруженных машин зоны (в exe — m_InAppropriateLoadedCars). SetModelIsDeletable
  не нужен: хост не выгружает модели машин и педов. Мотоцикл-коп 523 не грузится (мотоциклы трафика
  не портированы, лог один раз), ChoosePoliceCarModel тогда берёт машину уровня.
- `m_bDisableCopBikes` (0x072C) хост не хранит: всегда false.

## Отклонения

- SetPursuitCop / RemoveExcessPursuitCops: если ни один слот не совпал (10 живых полицейских ближе 1 м),
  exe зацикливается навсегда; порт выходит из цикла.
- IsClosestCop: count > 10 обрезается до 10 (в exe — запись за массив).
- ReportCrime: при crime 2 exe читает жертву без проверки на null; порт считает null «не педом».
  Бонус «GOODBOY» +50 $ идёт игроку в фокусе без проверки типа педа (gta-reversed проверяет PLAYER1).
- FindAngleToWeaveThroughTraffic в погоне не получает целевую сущность (порт не различает).
- Текст BUSTED в exe у первого игрока показывает камера ареста (CCam::ProcessArrestCamOne 0x518705), которая не
  перенесена; хост добавляет текст сам при аресте (лог один раз).
- Нет резидентной модели копа: exe создаст копа с моделью -1; хост просит модель копа уровня (лог).
- GetDefaultCopModel: уровень > 4 exe не проверяет; порт берёт только 0..4.

## Не портировано (осталось)

- PickNextNodeToChaseCar (0x426EF0): миссии 2/4 вдали выбирают узлы случайно (`unportedMission`).
- Переключения far↔close в CCarAI::UpdateCarAI (0x41DA30), BackToCruisingIfNoWantedLevel (0x41BFA0,
  заглушка защиты — читать `tools/exe_trace_car_call.py`), FindPoliceBoatMission (0x41CA50, заглушка).
- CCarCtrl::GenerateOneEmergencyServicesCar / CreatePoliceChase (0x42B7D0, 0x42C2B0), пешие копы
  CPopulation, CCopPed (0x5DDC60…), задачи ареста и стрельбы (CTaskComplexCopInCar, ArrestPed, KillCriminal).
- CHeli (прожектор, стрельба), FBI/армия на 5–6 сверх выбора модели.
- Блокпосты: см. «Блокпосты в игре» ниже (что не перенесено).
- Вертолёт в игре (ядро есть, хост нет — см. «ИИ полицейского вертолёта»), прожектор (SearchLightCone 0x6C58E0), стрельба вертолёта, SendDownSwat.
- CTaskComplexCopInCar, CTaskComplexArrestPed целиком (кроме первой подзадачи), стрельба копов пешком,
  камера ареста, CPed::Say. Копы трафика сидят в машине, но задач не получают.
- Хост не сообщает преступлений (CrimeReportCrime не вызывается) и не ведёт список копов в погоне.

## Проверено / не проверено

Собрано headless-ядро; `wanted_comparison`, `police_pursuit_executable_comparison`,
`police_cars_executable_comparison`, `car_drive_tasks_behavior` проходят. Unreal не собирался,
игра не запускалась. Оракулы берут путь из `SA_WANTED_EXE`.
