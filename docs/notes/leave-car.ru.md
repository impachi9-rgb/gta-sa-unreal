# Выход из машины: резкая поза (баг 95) и выход на скорости (баг 96)

Ядро: `Source/SaGameCore/Public/LeaveCar.h`, `Private/LeaveCar.cpp`. Хост:
`SaBootstrapVehicle.cpp` (`UpdatePedCarTask`, `PedCarRollOut`, `LogDrawnLeaveCar`),
`SaBootstrapGameMode.cpp` (вызов `PedCarRollOut` вместо `CTaskSimplePlayerOnFoot`).
Оракул: `tools/prepare_leave_car_oracle.py` → `tests/leave_car_comparison.cpp`
(CMake `SA_LEAVE_CAR_EXE`); поведение — `tests/leave_car_behavior.cpp`;
мутации — `tests/data/leave_car_mutations.json`.

## Баг 95: «сидячая» поза у двери перед выходом

Причина (порт): `Begin(GetOut)` смешивал `CAR_getout_LHS` с дельтой 4, а `CAR_sit`
уходил с той же скоростью. Со следующего шага пед уже стоит у двери (`PlacePed(Door)`),
а клип сидения ещё четверть секунды имел заметный вес: сидящий CJ висел у двери снаружи
машины и только потом начинался плавный выход.

Exe: `CTaskSimpleCarGetOut::StartAnim` (0x64BDE0) сначала зовёт
`CCarEnterExit::RemoveCarSitAnim` (0x64F680: у всех клипов с флагом 0x1000 —
auto-remove и `blendDelta = -1000`, затем `BlendAnimation(группа педа, IDLE, 1000)`),
потом `BlendAnimation(группа машины, CAR_getout_*, 1000)` — смена мгновенная.
`SetPedPosition` (0x6472F0) держит педа в кресле, пока вес клипа 0 (первый кадр),
дальше — у двери (`CTaskUtilityLineUpPedWithCar`, в порте упрощено до точки двери, как и раньше).

Исправление: то же для всех машин (раньше так было только у байков). В шаге, где
задача начинается, пед ещё в кресле и клип выхода имеет вес 0; со следующего шага вес 1
и пед у двери — промежуточной позы нет.

## Баг 96: выход на скорости

### Что делает exe

1. `CPlayerInfo::Process` (0x5702B6..0x5704D0). Кнопка срабатывает при
   `ExitVehicleJustDown` или (флаг `m_bTryingToExitCar` (+0xD5) и кнопка удерживается
   и пед в машине), только если не зажата `GetTarget` (в машине это ручник, RS1),
   есть `bCanExitCar` (+0x474 & 0x4000000) и нет +0x478 & 2. Флаг сбрасывается.
   Дальше (если активная задача согласна на `MakeAbortable(URGENT)`): лодку покидают сразу;
   иначе, если `CanPedStepOutCar(false)` или `CanPedJumpOutCar(ped)` —
   `CTaskComplexLeaveCar(veh, 0, 0, sensible=true, force=false)` и флаг снова 1;
   если ни то ни другое и статус машины `STATUS_PLAYER` — флаг 1 (ждать, пока кнопка держится).
2. `CAutomobile::ProcessControlInputs` (0x6AD6CB): автоматический ручник + полный тормоз,
   пока кнопка выхода удерживается (если пед не в `CTaskSimpleCarJumpOut`), пед арестован,
   его вытаскивают или он в `CTaskSimpleCarWaitToSlowDown`. Педали игрока читаются, пока
   состояние педа не `EXIT_CAR`.
3. `CTaskComplexLeaveCar`: `CTaskSimpleCarDriveTimed(0)`, затем
   `CTaskSimpleCarWaitToSlowDown` типа, который выбирает `CreateSubTask` (0x641696):
   `m_bDie` → не ждать (2); sensible и игрок → «шаг или прыжок» (0); sensible и не игрок →
   «шаг» (1); иначе 2. `ProcessPed` (0x646AD0): тип 0 — готово при
   `CanPedStepOutCar(0) || CanPedJumpOutCar(ped)`, тип 1 — `CanPedStepOutCar(0)`.
4. После ожидания `CreateNextSubTask` (0x641B68): `CanPedStepOutCar(false)` →
   `CTaskSimpleCarGetOut` (обычный выход), иначе `CTaskSimpleCarJumpOut` (кувырок).

### Пороги (CVehicle::CanPedStepOutCar 0x6D1F30, CanPedJumpOutCar 0x6D2030)

Скорость в exe — в единицах за шаг 1/50 с; v² — квадрат горизонтальной скорости.

| Машина в нормальном положении | v², ед/шаг | м/с | Что будет по F |
|---|---|---|---|
| почти стоит: \|v\| ≤ 0.01, \|vz\| ≤ 0.05, квадрат вращения ≤ 0.0004 | ≤ 0.0001 | ≤ 0.5 | обычный выход |
| медленно | 0.0001 … 0.1 | 0.5 … 15.81 | ничего, пока F держится: ручник и тормоз, выход, как только станет ≤ 0.5 м/с |
| быстро | 0.1 … 0.5 (включительно) | 15.81 … 35.36 | прыжок с кувырком |
| очень быстро | > 0.5 | > 35.36 | ничего, пока F держится: ручник, прыжок, когда скорость упадёт ниже 35.36 |

Байк: прыжок при v² ≥ 0.07 (13.23 м/с), верхнего предела нет; если на заднем сиденье
кто-то другой — нельзя. Самолёт, вертолёт и машина с up.z < 0.3, ударившаяся в последнюю
секунду (`m_nLastCollisionTime > now - 1000`, беззнаково): прыжок при v² ≥ 0.1, ниже —
если сойти ещё нельзя, машина тормозится (вращение × 0.9; скорость × 0.9 или к нулю на
`timeStep / |v| · 0.016`) и ответ «нет».

Скорости из задания: 5 м/с и 15 м/с — по F машина тормозит ручником, пока F держится, и CJ
выходит обычным образом после остановки (отпустить F — ничего не произойдёт); 30 м/с —
сразу кувырок; 50 м/с — тормозит, пока F держится, при 35.36 м/с — кувырок. То есть
«не даёт выйти и подтормаживает» и «выпрыгивает кубарем» из бага 96 — поведение оригинала.

### CTaskSimpleCarJumpOut (0x64BE40, 0x64BF00, 0x64DD60, 0x647590)

- Конструктор: скорость задачи (+0x14) = |v| машины (z², y², x²).
- `StartAnim`: `CAR_rollout_LHS` (384) для дверей 10/11, `_RHS` (385) для 8/9, дельта 8.
- `ProcessPed`: пока клип не дольше 0.45 с у автомобиля (0.7333 у байка и квадроцикла)
  или клипа нет: скорость × pow(0.96, timeStep), `m_vecAnimMovingShiftLocal.y += скорость ·
  timeStep` — так CJ катится вперёд. В кресле до времени клипа 0.07 (0.35 байк/квадроцикл,
  0.15 самолёт) и дверь открывается по `CVehicle::ProcessOpenDoor` (0x6D56C0) для
  `CAR_rollout`: 0.01 … 0.1 с. Потом пед выходит: `RemoveCarSitAnim`, курс машины (+π,
  если она вверх колёсами), скорость машины, `m_pEntityIgnoredCollision` = машина,
  `bKnockedOffBike`, статус двери 0/2 → +1.
- После клипа `CreateNextSubTask` (0x641DCC): не в воздухе и не тонет →
  `CTaskComplexGetUpAndStandStill`: `CTaskSimpleGetUp::StartAnim` (0x67C770) — GETUP_front
  (115), если на клампе есть клип с флагом 0x800, иначе GETUP (112), дельта 1000.

## Что перенесено

- Ядро: `CPedPlacement::FindZCoorForPed` (0x616920) на `CollisionWorld::ProcessVerticalLine`;
  `CanPedJumpOutCar` с изменением скоростей, `WaitToSlowDownDone`,
  `LeaveCarWaitType`, `LeaveCarAfterWait`, решение кнопки `DecidePlayerExit`,
  `LeaveCarAutomaticHandbrake`, части `CTaskSimpleCarJumpOut` (клип, время выхода, курс,
  затухание скорости кувырка, подтягивание z, дверь при `CAR_rollout`).
- Хост: для автомобилей — кнопка выхода по `CPlayerInfo::Process` (с удержанием),
  ручник по `ProcessControlInputs`, этапы `WaitToSlowDown` → `GetOut` / `JumpOut` →
  `RollOut` (кувырок на ногах, физика педа) → `GetUp`. Выход с мгновенной сменой клипов (95).
- `-SaLeaveCarLog`: строка на каждый нарисованный кадр от нажатия до вставания (задача,
  нарисованная позиция педа и в системе машины, скорость, клипы с весами и временем).

Выход из перевёрнутой машины (ползком, CAR_crawloutRHS) и место педа во время выхода
(`CTaskUtilityLineUpPedWithCar`) — docs/notes/car-line-up.ru.md.

## Баг 317: после выхода с байка у стены CJ оказался на крыше

Причина (порт): при сходе с байка хост ставил педа в точку двери
(`GetPositionToOpenCarDoor`) и сразу возвращал его в мир. Байк стоял левым боком к стене,
точка левой двери оказывалась внутри здания, и сдвиг из коллизии педа выталкивал CJ вверх, на
крышу (972.7, -1108.2, 30.5 при байке на высоте ~23.9). Поиск земли тут ни при чём: в exe его в
этом пути нет.

Что делает exe (`CTaskSimpleCarSetPedOut::ProcessPed`, 0x647D10, вызов 0x647D65):
`CTaskSimpleCarSetPedOut::PositionPedOutOfCollision` (0x6479B0) поворачивает педа по курсу
машины и проверяет две сферы 0.4 на 0.2 ниже и выше педа (`TestSphereAgainstWorld`, машина
игнорируется, попадание в `m_pAttachedTo` не считается) и линию от центра машины до педа. Если
что-то мешает — `CPed::PositionPedOutOfCollision` (0x5E0820, `findClosestNode` = 1):
точка двери; у байка при двери 10/11 — другая сторона (8/9); затем место педа, перенесённое на
боковую плоскость коробки (`|right.z|·max(-min.z, max.z) + min.x - 0.355`, для дверей 8/9
`max.x + 0.355`); четыре точки вдоль этого бока; сзади и спереди (`min.y - 0.355`,
`max.y + 0.355`); две точки с другого бока; у автомобиля — на крыше (`max.z` по `up` + 1).
Каждая точка — `CPhysical::CheckCollision` педа (без `bUsesCollision`, с
`bForceHitReturnFalse`) и чистая линия от машины (`CWorld::pIgnoreEntity` = машина). Найдено —
скорости педа обнуляются, у машины (кроме байка без `findClosestNode`) скорость (0, 0, -0.05).
Не найдено — ближайший узел путей (пеший, затем автомобильный, если он ближе в плоскости),
`CPedPlacement::FindZCoorForPed`, курс машины; скорость машины (0, 0, 0.02).
`CVehicle::IsOnItsSide` (0x6D1DD0) — `|right.z| >= 0.8`; у лежащей на боку машины (не байка)
первая проба — над машиной. `bDonePositionOutOfCollision` (+0x474 бит 0) снимает
`CPed::ProcessControl` каждый шаг (0x5E8FDF); в порте флаг снимается перед вызовом.

Порт: `Source/SaGameCore/Public/PedOutOfCollision.h` (`PositionPedOutOfCollision`,
`CarSetPedOutPositionPedOutOfCollision`, `VehicleIsOnItsSide`, `CheckPedCollision`), хост —
`ASaBootstrapGameMode::PositionPlayerOutOfVehicleCollision` (`SaBootstrapVehicle.cpp`). Вызывается
при сходе с байка, при выходе из машины (`SetPedOut`), при выпрыгивании (0x64DEE0 зовёт тот же
`ProcessPed`), при выходе по скрипту (`CLEAR_CHAR_TASKS_IMMEDIATELY`: там хост по-прежнему сначала
ставит педа на землю у двери) и из `CEventKnockOffBike::SetPedSafePosition` (раньше заглушка).
Лог: `Car exit (<путь>): out of collision by door N, до -> после (K tests)`; через секунду после
схода с байка — `Bike exit check: ... m above the bike's centre at the exit`.

Оракул: `tools/prepare_ped_out_of_collision_oracle.py` → `tests/ped_out_of_collision_comparison.cpp`
(CMake `SA_PED_OUT_OF_COLLISION_EXE`). Exe 0x5E0820 и 0x6479B0 исполняются в Unicorn, проверки мира,
двери, узлы путей и `FindZCoorForPed` отвечают ответами случая и записываются; сравниваются
матрица педа, флаги, скорости педа и машины, курс и последовательность всех запросов мира.
12000 случаев (seed 0x317), 0 расхождений. Нарочные поломки: 7 из 7 пойманы (зазор 0.355,
выбор другой двери байка, число точек вдоль бока, скорость машины, сравнение узлов, высота
сферы, +1 над крышей). Возвращаемое значение 0x6479B0 не сравнивается: функция `void`.

Не перенесено: ветка лодки в 0x6479B0 (пед встаёт на лодку, лог один раз);
`CTaskComplexEnterCar::CreateSubTask` (0x63E1C1, 0x63E6A0) — отказ от посадки не зовёт эту
функцию. Сценарий `bike-off-at-wall` (logic): BMX левым боком у стены в месте из баг-репорта,
выход; падает, если через секунду CJ выше центра байка на 1.5 м и больше.

## Что не перенесено (пишется в лог один раз)

- Байки, лодки, вертолёты, самолёты: правило скорости в хосте только для автомобилей,
  остальные покидаются как раньше на любой скорости.
- `IsRoomForPedToLeaveCar`, выбор другой двери, ожидание занятой двери: всегда дверь водителя.
- Статус двери после прыжка (`SetDoorStatus`, качающаяся дверь) — дверь остаётся на угле,
  до которого её открыл клип.
- Часть `CTaskSimpleGetUp`, которая держит педа под машиной (`IsPositionClearOfCars`,
  `bStuckUnderCar`) — в этом пути не перенесена.
- `CTaskSimpleCarDriveTimed(0)` как отдельный кадр: ожидание начинается со следующего шага.
- `bKnockedOffBike` после кувырка остаётся поднятым (в exe его снимает остальная часть
  `CTaskSimpleCarSetPedOut::ProcessPed`, которая в порте не перенесена; перенесён только
  `PositionPedOutOfCollision`, баг 317).

## Частота шага

`CanPedJumpOutCar` в ветке разбитой машины умножает скорости на 0.9 за вызов — в exe это
зависит от частоты кадров; при 60 Гц в порте торможение такой машины вдвое сильнее, чем при
30 FPS оригинала. Ветка редкая (машина на боку после удара), не исправлено.
`pow(0.96, timeStep)` в кувырке от частоты не зависит.

## Отличие хоста, найденное прогоном

Сессия, начатая сразу в машине (`-SaDrive`), не добавляла машину в мир педов до первого шага
на ногах: у выпрыгнувшего педа `m_pVehicle` был -1, правило `bKnockedOffBike` не срабатывало,
пед и машина сталкивались (машина 28 → 1 м/с за шаг, CJ подбрасывало на 1.5 м). Перед выходом
хост теперь зовёт `SyncPedVehicles` (CWorld::Add машины, как у exe, где она всегда в мире).

## Проверки

- Оракул (Unicorn, exe 1.0 US sha256 237dcd1b…): `CanPedJumpOutCar` и
  `CTaskSimpleCarWaitToSlowDown::ProcessPed` — 8000 случаев (seed 20261117), 0 расхождений,
  включая изменённые скорости. Мутации: 16 из 16 пойманы (`tools/mutation_check.py`).
- `tests/leave_car_behavior.cpp`: пороги в м/с, удержание кнопки, ручник, части кувырка.
- Не оракулом: решение кнопки `CPlayerInfo::Process` (внутри огромной функции, сверено по
  дизассемблеру), `JumpOutSpeedDecay` (pow из CRT), `FindZCoorForPed`.
- Сборки: ядро `cmake --build build/headless --config Release`, `SaUnreal Win64 Development`.
- Без окна, своя сборка + пакет main, полоса аэропорта LS (`-SaVehiclePushAt`, F держится 8 с):
  - 5 м/с: `trying at 3.98`, машина встаёт, `leave task at 0.28`, `get out`;
  - 15 м/с: `trying at 13.91`, `leave task at 0.32`, `get out`;
  - 30 м/с: `leave task at 28.66`, `jump out`, пед выходит при времени клипа 0.083, z поднят
    до 13.54 (`FindZCoorForPed`), катится ~10.9 м, `GETUP_front`, встаёт; в воздух не уходит;
  - 50 м/с: `trying at 48.08`, ручник до 35.34 м/с, `jump out at 34.98`, катится ~12.3 м.
  - Баг 95 (`-SaLeaveCarLog`, 5 м/с): кадр начала — пед в кресле, `CAR_getout` с весом 0,
    `CAR_sit` с весом 1 (дельта -1000); следующий шаг — `CAR_getout` с весом 1, `CAR_sit`
    убран, пед у двери. Промежуточной сидячей позы у двери больше нет.
- Не проверено: сравнение с кадрами оригинала (дальность кувырка, вид вставания), байки и
  прочие машины, выход через пассажирскую дверь, машина на боку после удара, полный `ctest`.

## Баг 332: с движущегося байка CJ спрыгивал стоя, без кувырка

Причина: для байков порт пропускал `CPlayerInfo::Process` / `CTaskComplexLeaveCar` и на любой
скорости запускал `CAR_getout_LHS`. Кроме того, `JumpOutVehicleOf` давал BMX тип 10, а у exe
`m_nVehicleType` BMX — 9 (`CBike`), 10 — это `m_nVehicleSubType`.

Что делает exe:

- `CVehicle::CanPedJumpOutCar` (0x6D2039): у байка прыжок, если квадрат скорости по земле не
  меньше 0.07 (≈13 м/с), иначе `CTaskSimpleCarWaitToSlowDown` ждёт и ездок сходит.
- `CTaskSimpleCarJumpOut::StartAnim` (0x64BF00): `CAR_rollout_LHS/RHS` (0x180/0x181) в группе
  `CVehicleAnimGroup::GetGroup`, blend 8, как у машины.
- `ProcessPed` (0x64DD60): скорость затухает до времени анимации 0.7333 у байка и квадроцикла
  (0.45 у автомобиля), ездок покидает байк после 0.35 (у машины 0.07, у самолёта 0.15);
  `ProcessOpenDoor` только для типа 0. Педу передаётся скорость байка, ставится `bKnockedOffBike`.
- `CTaskSimpleCarJumpOut::SetPedPosition` (0x647590): z тянется к земле за первые 0.27 с у байка.
- `CTaskComplexLeaveCar::CreateNextSubTask` (0x641DB0): после прыжка с байка или квадроцикла
  задача кончается, `CTaskComplexGetUpAndStandStill` не создаётся (у автомобиля — вставание).
- Урона в этом пути exe не считает.
- Пока ездок ждёт и прыгает, `CBike::ProcessRiderAnims` (его вызывает задача езды) не работает:
  байк едет без анимаций ездока.

Что в порте (`SaBootstrapVehicle.cpp`): байки идут через `DecidePlayerExit` и
`WaitToSlowDown`; медленный байк — прежний `CAR_getout_LHS` из группы байка; быстрый — `JumpOut`
с типами байка в `JumpOutSpeedDecays` / `JumpOutLeaveTime` / `JumpOutPulledZ` (арифметика уже
сверена оракулом `leave_car`); после кувырка — пешком без вставания. Ездок ставится на байк после
шага байка в `SetPedPositionInCarAfterStep` (`PlaceBikeRider`).

Не перенесено и не проверено:

- автоматический тормоз байка, пока ездок ждёт (`LeaveCarAutomaticHandbrake` подключён только
  к автомобилям; путь `CBike::ProcessControlInputs` не сверялся);
- проверка места у двери (`IsRoomForPedToLeaveCar`), как и у машины;
- сценарий `bike-jump-off` и сборка Unreal на момент коммита не запускались.
