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
- CRoadBlocks (0x4629E0 и др.), CHeli (прожектор, стрельба), FBI/армия на 5–6 сверх выбора модели.
- CreateRoadBlockBetween2Points (0x4619C0): машины, копы и шипы блокпоста — ядро отдаёт отрезки, хост их не строит.
- CHeli::GenerateHeli (0x6C6520), прожектор (SearchLightCone 0x6C58E0), стрельба вертолёта, SendDownSwat.
- CTaskComplexCopInCar, CTaskComplexArrestPed целиком (кроме первой подзадачи), стрельба копов пешком,
  камера ареста, CPed::Say. Копы трафика сидят в машине, но задач не получают.
- Хост не сообщает преступлений (CrimeReportCrime не вызывается) и не ведёт список копов в погоне.

## Проверено / не проверено

Собрано headless-ядро; `wanted_comparison`, `police_pursuit_executable_comparison`,
`police_cars_executable_comparison`, `car_drive_tasks_behavior` проходят. Unreal не собирался,
игра не запускалась. Оракулы берут путь из `SA_WANTED_EXE`.
