# Машины и велосипед: баги 98, 107, 110, 119, 123, 125, 128, 136

Ветка `agent/vehicle-bugs-98` (волна 2, `plan-98-139.ru.md`). Источник истины — gta_sa.exe
1.0 US (MCP `sa-exe`); gta-reversed — карта имён.

| Баг | Итог |
|---|---|
| 98 | исправлен: подтип 1 монстра — ширина колеса и двери у дороги |
| 107 | исправлен частично: дельты смешивания и доля смещения сиденья по exe |
| 110 | не воспроизведён: формула совпадает с exe; нужен кадр оригинала |
| 119 | исправлен: `ProcessEngineDamage` (`vehicle-audio-damage.ru.md`) |
| 123 | перенесён позже: `knock-off-bike.ru.md` |
| 125 | исправлен: `ProcessVehicleSkidding` (`vehicle-audio-damage.ru.md`) |
| 128 | исправлен: брошенный байк падает и засыпает |
| 136 | не воспроизведён: проверка бензобака совпадает с exe |

## 98: Monster (MONSTERMASH)

`CMonsterTruck` по-прежнему не перенесён (`cheats.ru.md`), модель `mtruck` идёт как
`CAutomobile`. Но два места exe смотрят на `m_nVehicleSubType == 1` (`VEHICLE_MTRUCK`), а хост
его не задавал:

- `CAutomobile::UpdateWheelMatrix` (0x6AA5A8): у подтипа 1 (монстр) и 2 (квадроцикл) ширина
  колеса 1.0 (0x858624) без флагов ширины шин, то есть колесо такое же широкое, как высокое. Порт
  брал `wheelSizeFront / (wheelScale · 0.7)` = 2.14 при размере 1.5 — «слишком широкие колёса».
- `CCarEnterExit::GetPositionToOpenCarDoor` (0x64E94F): у подтипа 1 точка двери стоит на высоте
  дороги (`0.95 − heightAboveRoad`). Без этого точка была у сиденья — на высоте кабины, и посадка
  обрывалась («дверь не достигнута»).

Порт: `VehiclePhysicsState::subTypeOverride` (1 для монстра, ставит `ASaVehicle` по
`FSaVehicleModel::MonsterTruck`), `VehicleWheelMatrix` и `CarDoorVehicleOf`, физика педов
(`SyncPedPhysicsVehicle`). Оракул `prepare_car_tyres_oracle.py`, случаи `S`: участок
0x6AA4AF..0x6AA670 (аргументы `SetScale`) — 3000 случаев побитно (подтипы 0/1/2/3/5, флаги шин,
масштаб колеса). Сценарий `monster-enter`.

## 107: посадка дёргается

По `StartAnim` задач посадки (`CAnimManager::BlendAnimation`, дельта):
`CTaskSimpleCarAlign` 0x64AC00, `CTaskSimpleCarOpenDoorFromOutside` 0x64AD90,
`CTaskSimpleCarGetIn` 0x64B2D0 — 4; `CTaskSimpleCarSlowDragPedOut` 0x64C010,
`CTaskSimpleCarCloseDoorFromInside` 0x64AFB0, `CTaskSimpleCarShuffle` 0x64B3E0 — 1000;
`CCarEnterExit::AddInCarAnim` 0x64F720 (CAR_sit, BIKE_RIDE) — 1000. Хост закрывал дверь,
вытаскивал, пересаживался и садился с дельтой 4 — четверть секунды смешивания с прошлой позой.
Пересадка играет анимацию 0x174, а не 0x173.

`CTaskUtilityLineUpPedWithCar::ProcessPed` (0x6513A0) ставит педа у двери с долей смещения
сиденья (`GetLocalPositionToOpenCarDoor` 0x64FC10 умножает `m_fSeatOffsetDistance`): полностью при
выравнивании и открывании, `1 − прогресс` за CAR_getin, 0 при закрывании изнутри и пересадке,
`прогресс` за CAR_getout. Хост держал педа на полном смещении до самого CAR_sit — пед прыгал на
смещение сиденья в момент посадки. Ядро: `LineUpSeatOffsetShare` (тесты в
`vehicle_ingame_behavior`), хост — `DoorWithAnim` в `UpdatePedCarTask`.

Не перенесено из `ProcessPed`: высота по критическому времени смешивания
(`CVehicleAnimGroup::ComputeCriticalBlendTime`, `CPedPlacement::FindZCoorForPed`), сферическая
интерполяция ориентации к машине при CAR_getin (видна на склонах), выравнивание по времени
(конструктор 0x64FBB0 задаёт время; хост ведёт по анимации CAR_align), выбор высокой анимации
выравнивания (0x15F/0x161 при разнице высот, `0x86EC44`). Оракула нет: `ComputeAnimDoorOffsets`
читает иерархию анимации; доля проверена тестом по switch 0x65173F. Сценарий `car-enter-seat`
(последовательность задач). Кадром не сверялось.

## 110: мерцание освещения машин

`CVehicle::CalculateLightingFromCollision` (0x6D0CF0, из `CVehicle::PreRender`) — среднее
освещённости четырёх точек колёс за день/ночь, без сглаживания, в порядке колёс 0..3; порт
(`VehicleContactSurfaceBrightness`) совпадает, точки колёс пишутся там же, где в exe
(0x6AD0FE и др.). Сглаживание (`0.1·шаг`) в exe есть только у педа-игрока. Резкие скачки
значит идут от данных коллизии (освещённость треугольников) или от другого источника
(точечный свет `GenerateLightsAffectingObject`). Без кадра оригинала в том же месте вывод
делать нельзя (`AGENTS.md`). Нужен инструмент: запись `contactSurfaceBrightness` машины по
кадрам в порте и снятие того же в оригинале.

## 123: CJ не падает с велосипеда

Ядро уже выдаёт `knockOffRider` (`ProcessRiderAnims` 0x6B7280: угловая скорость выше
`(навык + 1) · 0.3`, быстрый задний ход), хост его только логирует. Удар о землю при сильном
наклоне идёт через `CBike::VehicleDamage` (0x6B8EC0) → `CBike::DamageKnockOffRider`
(0x6B5A10; прочитана: порог по импульсу на массу, навык езды, направление удара, лестницы,
`CantBeKnockedOffBike`) → событие `CEventKnockOffBike` в группу событий седока. Ответ —
`CEventHandler::ComputeKnockOffBikeResponse` (0x4B9FF0, урон через
`CPedDamageResponseCalculator`), `CEventKnockOffBike::SetPedSafePosition` (0x4B4AC0, тесты линий
мира), `SetPedOutCar` (0x4AFF60), `CalcForcesAndAnims` (0x4B0020: скорость педа, толчок, анимации
0x16..0x1A по направлению). Это отдельная работа; в этой ветке не начата. Байк после сброса
станет брошенным (см. 128).

## 128: брошенный велосипед едет прямо

Хост держал все машины в `STATUS_PLAYER` (`vehicle-ingame.ru.md`), и `CBike::ProcessAI` для
игрока каждый шаг добавлял бит 2 — момент, держащий байк вертикально. В exe
`CVehicle::RemoveDriver` (0x6D1950) делает машину `STATUS_ABANDONED`, а
`CTaskSimpleCarSetPedOut` (0x647EF9) ставит почти стоящий байк (|vx|, |vy| < 0.1) на подножку.
Порт, ядро (`BikePhysicsControl.cpp`, `VehiclePhysicsControl.cpp`, `VehiclePhysicsCollision.cpp`):

- `CBike::ProcessAI` / `CBmx::ProcessAI`, ветки `STATUS_ABANDONED` (0x6BCDFB / 0x6C1D33) и
  `STATUS_WRECKED` (0x6BCF29 / 0x6C1E87): без седока бит 2 не ставится, газ 0, ручной тормоз при
  |v|² < 0.01 или на подножке. `0x406DA0` — квадрат длины, не длина.
- `CBike::ProcessControl`: руль без седока поворачивается к крену по 0.5° за шаг до 25°
  (0x6B9C5C); на подножке руль к 20° (0x6BA9F9); крен без седока затухает (`0.95^шаг`, 0x6BB9CD),
  на подножке тянется к наклону рамы + 15° (0x6BB96E); «сон» остановившегося брошенного байка
  (0x6B97C9: средние скорости в `m_vecForce`/`m_vecTorque`, `m_nFakePhysics` > 10; `FUN_00424100`
  всегда 0) и пропуск физики спящего (0x6B9B3B, `SkipPhysics`).
- `CPhysical::ApplyFriction` (0x548540): лежащий на боку брошенный байк почти без скорости теряет
  половину скорости за шаг 50 Гц (`0.5^шаг`).
- `CPhysical::ApplyCollisionAlt` (0x54503E): брошенный или разбитый байк — свой вид удара (3,
  предел ×1.7, импульс −0.95) до проверки «вверх колёсами».
- `MulPow`: произведение x87 при PC=24 округляется до 24 бит с расширенным порядком, а
  `fstp` в float — второй раз; для денормалов это даёт другой бит (скорость затухающего байка).
  Остальные оракулы с `MulPow` в этой ветке не перезапускались — см. «Проверка».

Хост (`SaBootstrapVehicle.cpp`): `LeaveBike` при выходе и выпрыгивании (статус 4, без седока,
подножка по скорости), `MountBike` при посадке. Машины остаются в `STATUS_PLAYER`, как раньше.
Лог: `Bike left: STATUS_ABANDONED ...`, `Bike: the abandoned bike fell over ...`.
Сценарий `bike-abandon-falls`.

Оракул байка (`prepare_bike_oracle.py --abandoned 16`, по умолчанию): 16 сцен, где седок уходит
на 25..90 кадре (статус 4 или 5, иногда на подножке), к прежним 48. 64 сцены, 12800 кадров —
побитно (`bike_physics_executable_comparison`).

Не перенесено: объекты, на которых лежит байк (`m_aGroundPhysicalPtrs`, 0x6B9A44),
`bIsBeingCarJacked` (+0x42A бит 3) в ветке 4, счётчик гудка (+0x514).

## 136: бензобак трудно поджечь

`CVehicle::InflictDamage` (0x6D7E92..0x6D7FB2): точка `petrolcap` модели (`m_avDummyPos[8]`),
повёрнутая матрицей машины; попадание ближе 0.25 м (0x858C84) от неё — урон `min(здоровье, 1100)`.
Порт (`VehicleDamage.cpp`) совпадает, точка берётся из glb (`petrolCap`, в корне модели).
`tools/petrol_cap_check.py` меряет, куда приходится боковой луч в точку бензобака на сферах
коллизии: у 126 из 147 машин точка попадания ближе 0.25 м, данные в порядке. Остаётся прицел
(разброс, смещение луча от прицела) — это группа «HUD и прицел» (106, 126, 130). Кадром
оригинала не сверялось.

## Проверка

- Ядро собрано (`cmake --build build/headless --config Release`).
- Оракулы этой ветки: шины `S` 3000/3000; звук 21000/21000; байк 64 сцены / 12800 кадров —
  побитно.
- Мутации: звук 7/7 неэквивалентных; байк без седока 6/6 (условие бита 2, порог сна, затухание
  крена, предел руля, предел удара лежащего байка, трение лежащего байка).
- Изменены общие функции (`MulPow`, `ApplyCollisionAlt`, `ApplyFriction`): с путями к exe из
  кэша main прошли `vehicle_physics`, `vehicle_damage`, `ped_physics`, `ped_objects`,
  `objects_move`, `ped_vehicles`, `bike_rider`, `boat_physics`, `heli`, `train`, `traffic_drivers`,
  `car_hits_ped`, `car_ped_pass`, `car_damage` (executable comparison) и поведенческие тесты рядом
  (64 + 16 тестов). Полный `ctest` не запускался.
- Unreal: `SaUnreal Win64 Development` собран `toolsuild_branch.ps1` после слияния main.
- Сценарии (`monster-enter`, `car-enter-seat`, `bike-abandon-falls`, `engine-damage-sound`,
  `bicycle-skid`) добавлены, за кадром не запускались; в игре не проверялось.

## 98, повторно: CJ бежит в Monster (пакет волн 1–2)

Сценарий `monster-enter` за кадром показал причину: у `monstera` группа анимаций машины 108
(`mtrkcaranims`) лежит в блоке `truck`, а хост грузил только блок `ped`. `GetDoorOffset` не
находил `CAR_getin_LHS` этой группы, смещение двери было нулевым, точка двери — в 0.98 м от оси,
внутри кузова между огромными колёсами; обхода машины нет, и CJ упирался в неё. Теперь перед посадкой
блок группы машины загружается (`LoadVehicleEntryAnimations`, как `CTaskComplexEnterCar` требует
блок группы): смещение 1.249, −0.165, 0.789, точка двери −0.27, 3.74; задачи 1→6, CJ сидит.
Сценарий `monster-enter` прошёл на exe ветки (cb06f30). `car-enter-seat` падает и на main
(задачи 4–6 не начинаются) — не связано, не исследовалось.
