# INTRO1: байки банды (баги 258, 259, 260) и машина балласов (257)

Эталон — gta_sa.exe 1.0 US (`sa-exe`); gta-reversed — карта имён. Скрипт миссии —
`tools/scm_decode.py <main.scm> <commands.tsv> --mission 11 --names eScriptCommands.h`.

## Что делает скрипт

- После катсцены под мостом Смок (67/78), Свит (65/76), Райдер (66/77) сидят на BMX
  (`WARP_CHAR_INTO_CAR`), Райдер играет `TASK_PLAY_ANIM BMX_COMEON MISC 4.0 0 0 0 0 -1`
  (0x0336E4, «Keep up, motherfucker»), затем `PERFORM_SEQUENCE_TASK` 72 / 111: цепочки
  `TASK_CAR_DRIVE_TO_COORD` (режим 0, модель 481, стиль 2) до Гроув-стрит. Записи 205/206 — только
  в конце, у дома Свита.
- Voodoo балласов (51): водитель 50 `TASK_CAR_MISSION 29` за байком CJ, пассажир 52
  `TASK_DRIVE_BY` по CJ (стиль 4, только справа, частота 40) с `GIVE_WEAPON_TO_CHAR 28`
  (MICRO_UZI, 30000).

## 258: байки проезжают друг сквозь друга

Причина: в ядре байк не был `this` в столкновениях с машинами. `VisitVehicle` / `ShiftVehicle`
(`VehiclePhysicsVehicles.cpp`) пропускали всё, кроме `VehicleKind::Automobile`, — байк скрипта
не видел ни другие байки, ни байк CJ, ни машины; автомобиль байк видел (поэтому Voodoo байк
толкала). Фикс 242 (объезд ИИ) столкновений не касался.

Перенесено: `CBike::ProcessEntityCollision` (0x6BDEA0) против машины (тип сущности 2):
`BikeProcessVehicleCollision` (`BikePhysicsWheels.cpp`) — коллизия байка (без линий при
пропуске/сдвиге), сферы седока (`ms_colModelPed1` у переднего сиденья, `m_nTestPedCollision`),
линии подвески, вставшие на машину (освещение колеса — от машины, 0x6BE1F4), `contactSurface`;
обе машины записывают друг друга (0x6BE24A..0x6BE25E); машина — не стена. Тело байка из
`BikeProcessEntityCollision` вынесено в общую `BikeColModels`. Ответ (два тела, трение, сдвиг) —
общий `CPhysical`, тот же, что у автомобиля.

Не перенесено (счётчик `unportedPaths`): `m_apWheelCollisionEntity` и
`m_avTouchPointsLocalSpace` колеса на другой машине (0x6BE19A..0x6BE1D9) — как и у автомобиля.
Байк против педа и лодка против машины — по-прежнему нет.

## 259: Райдер ложится на бок после BMX_COMEON

Причина: хост педов скрипта (`SaScriptPeds.cpp`, `TASK_PLAY_ANIM`) клал именной клип как полный
(`kAnimPlaying | looped`), без флагов `CRunningScript::PlayAnimScriptCommand`. В exe все клипы
скрипта частичные (`PlayAnimScriptFlags`, 0x1569513..0x1569570: 0x10, без lockFinal — 0x8
FinishAutoRemove). Полный клип гасил `BIKE_RIDE`; когда `BMX_COMEON` кончался, кости, которых
он не анимирует, оставались в позе привязки — Райдер лежал горизонтально. Теперь флаги — из
`PlayAnimScriptFlags`, как у игрока; `EndNamedAnim` отпускает клип как `~CTaskSimpleAnim`
(0x61A6F0, `ReleaseNamedAnim`: BLEND_AUTO_REMOVE и −4 без lockFinal).

## 260: не крутят педали

Причина: `CTaskSimpleCarDrive::ProcessPed` (0x644470) вызывает `ProcessDrivingAnims` машины
(vtable +0xB8) для любого водителя, хост — только для CJ. Теперь `StepBikeDriverAnims` гоняет
для водителя-педа скрипта на байке `CBmx::ProcessDrivingAnims` (0x6BFB50: педали по скорости,
кривошип и педали рамы) или `CBike::ProcessRiderAnims` (0x6B7280) — ядро то же, что у игрока
(`BmxDrivingAnims.cpp`). Не игрок: навык `CPed::GetBikeRidingSkill` (0x5DF510) = 1 у педа миссии;
`bOffscreen` (+0x1C & 0x20000) — актёр байка не рисовался последние 0.1 с.
`AnimManagerMoveAnims` получил конструктор без `PlayerControl` (у не-игрока
`SetRestoreHeadingRateOnDelete` ничего не делает — колбэк пишет в CPlayerPed).

Не перенесено (лог один раз): события падения с байка, тряска торса и `FixHandsToBars` для
седока-не-игрока.

Лог: `Scripts: bike rider <ped> (car <car>): speed, gas, ride, pedal (rate), sprint, named, crank,
lean, offscreen` раз в секунду на седока.

## 257: машина балласов не стреляет и не таранит

Сделано (сессия 257): `TASK_DRIVE_BY` педов скрипта, их оружие и выстрел не игрока —
`drive-by.ru.md`, раздел «Педы скрипта»; пилот сюжета едет к далёкой области сам (ADR 0127), и
сценарий `intro1-ballas-escort` проходит. Ниже — исходный разбор.

Причина стрельбы: `TASK_DRIVE_BY` для педа скрипта в хосте — заглушка (задача стоит, пед не
стреляет). Ядро `CTaskSimpleGangDriveBy` (`GangDriveBy.h`, оракул) есть, но у порта нет пути
выстрела NPC: у педов скрипта нет состояния оружия (`sa::Weapon`, обойма, перезарядка), модели
оружия в руке, IK-прицела, а `FireInstantHit` с NPC-стрелком по CJ не подключён. Это отдельная
работа (сессия по 257), здесь не сделана.

Таран: миссия 29 — `MISSION_ESCORT_LEFT` (`OnlyMission` 0x437700: держаться сбоку в
(max.x цели + max.x своей + 2)), не таран. «Подрезание» в оригинале — вероятно, езда вплотную
слева от байка; без кадра оригинала и без прогона этой погони это не проверено, причину в exe
здесь не нашёл.

## 277: маркер над седоком дрожит и отстаёт

Причина: хост (`StepMissionSystems`, `SaBootstrapMarkers.cpp`) искал конусы, которые только что
поставил `CRadar::Draw3dMarkers`, по `mustBeRenderedThisFrame`. Этот флаг ставит только
`C3dMarkers::Update` следующего шага, а `Render` его снимает, поэтому ни один конус не получал
привязку к сущности: он рисовался там, где его поставил шаг (30 Гц, с альфой прошлого кадра), —
ступеньками и с отставанием. Теперь проверяется `isUsed`, который ставит `PlaceMarker`; конус
каждый кадр сдвигается на разницу между отрисованной (интерполированной) матрицей сущности и
точкой постановки — для педа в машине это `DrawnMatrix` машины.

Инструменты проверки (не игровые): `-SaSpectateBlip` — камера в 7 м позади и 3 м выше сущности
первого конуса blip; `-SaMarkerLog` — каждый кадр сущность, точка постановки и конус.

## Проверки

- Ядро: `bike_physics_behavior` (новый `BikeAgainstBike`), `car_car_behavior`,
  `car_car_executable_comparison`, `bike_rider_behavior`, `traffic_occupants_behavior` проходят.
  Мутация: без байка в `CollidesWithVehicles` — `BikeAgainstBike` падает по 3 проверкам. Оракула
  в Unicorn для байка против машины нет (`prepare_car_car_oracle.py` создаёт только
  `CAutomobile`) — нужен второй вид машины в этом оракуле.
- Unreal ветки собран, пакет `build\package-branch2`. `intro1-bike-riders` прошёл: лог
  `bike rider`: на ходу `pedal 1.00`, темп педалей 0.06–0.28 по скорости, `ride 1.00`; кадр
  226000 — седоки сидят на BMX ровно, Райдер не лежит. `intro1-rider-marker` прошёл: 82 кадра
  с blip на Смоке — смещение конуса от отрисованной сущности по x/y 0.00, по z 2.46–2.72
  (покачивание exe); серия кадров 228116..228483 — конус над едущим Смоком
  (`build\original-frames\277\port-rider-marker-*.png` главного checkout).
- Не проверено в игре: момент «Keep up, motherfucker» (BMX_COMEON) — пилот сюжета после
  телепорта к 1645,−1051 роняет CJ сквозь землю, прогон туда не доходит; столкновение байков
  между собой на кадрах не снято. На кадре 228233 велосипед Смока на один кадр не нарисован
  (седок в позе езды без велосипеда) — не исследовано.
