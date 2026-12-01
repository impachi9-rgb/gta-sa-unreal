# Мотоциклы и BMX (CBike, CBmx)

Ветка `agent/bikes`. Источник истины — gta_sa.exe 1.0 US; в gta-reversed почти весь CBike
не разобран (ProcessControl, ProcessAI, ProcessControlInputs, PreRender, SetupSuspensionLines),
он использован только как карта имён и смещений.

## Сделано (ядро)

- `BikePhysicsControl.cpp`: CBike::ProcessControl (0x6B9250) для игрока, ProcessAI (0x6BC930),
  ProcessControlInputs (0x6BE310); CBmx::ProcessAI (0x6C1470), ProcessBunnyHop (0x6C0590),
  хвост CBmx::ProcessControl (0x6BFA30), LaunchBunnyHopCB (0x6C0390).
- `BikePhysicsWheels.cpp`: CVehicle::ProcessBikeWheel (0x6D73B0), CPhysical::ApplySpringCollision
  (0x543C90), CBike::SetupSuspensionLines (0x6B89B0), ProcessEntityCollision (0x6BDEA0, со
  сферами седока), DoSoftGroundResistance (0x6B6D40), DoBurstAndSoftGroundRatios (0x6B6950),
  физическая часть PreRender (0x6BD090 / CBmx 0x6C0810), `MakeBike` (конструкторы).
- Общие проходы столкновений автомобиля переиспользуются; для байка — свои шаги столкновений
  (0x6D0EF9: ×6.6667 и ×1.5).
- Особенности exe, повторённые как есть: в ProcessBikeWheel разложение момента идёт по точке
  контакта (регистр переиспользован); бернаут передаёт в ApplyTurnForce точку и силу местами;
  статики 0xC1C27C/0xC1C26C/0xC1CDAF живут в `VehiclePhysicsWorld`.

## Хост UE

- `SaVehicleContent`: загрузчик принимает `vehicleType` bike/bmx (кадры wheel/forks/handlebars,
  `pedFrontSeat`, `bikeSteerAngle`) → `FSaVehicleModel::Bike`; `ASaVehicle::Spawn` строит байк
  через `MakeBike` с байковым handling.
- Шаг: тот же путь, что у машины (`UpdateVehicle` на фиксированном шаге 30 Гц, клавиши W/S/A/D,
  пробел, ↑/↓ — наклон седока, камера за машиной, отрисовка между шагами).
- Отрисовка: корпус по `CBike::CalculateLeanMatrix` (0x6B7150); вилка, руль и переднее колесо
  поворачиваются на `barSteerAngle` вокруг своей оси z, колёса крутятся и ходят по подвеске.
  Это приближение кадров `CBike::PreRender` (ось вилки с `m_fSteerAngleTan`, маятник не
  повторены).
- Байк, созданный скриптом (CREATE_CAR bmx в INTRO), становится машиной игрока, когда игрок в
  10 м от него: посадка по F идёт тем же заданием, что у машины.
- Запуск: `-SaVehicle=pcj600|bmx [-SaDrive] [-SaVehicleRoute=...]`; со скриптами — `-SaNoScripts`
  для чистой проверки.

## Проверка

`tools/prepare_bike_oracle.py` (Unicorn, x87 PC=24, реальная карта; 8 мотоциклов и bmx/mtbike/bike;
сценарии: прямо, повороты, наклон, бернаут, случайный ввод; для BMX — скриптовые результаты
спринта, энергия, кнопка прыжка, анимации педалей/спринта/прыжка и вызов LaunchBunnyHopCB).
Опции CMake `SA_BIKE_EXE`, `SA_BIKE_CONTENT`, тест `bike_physics_executable_comparison`.
Результат после слияния с main: 48 сцен × 200 кадров (32 мотоциклетных, 16 BMX), 9600 кадров —
все побитно, 344 кадра у стен. ctest 61/61, игровая цель UE собирается.

Offscreen (`-RenderOffscreen`, Grove, маршрут «газ, влево, газ»): pcj600 и bmx едут, держат
равновесие, CJ сидит, камера следует (`up.z` ≥ 0.99 по логу `-SaVehicleLog`).

## Не сделано

- Камера: байковые ветви `Process_FollowCar_SA` не сверялись.
- Урон/опрокидывание седока (VehicleDamage, DamageKnockOffRider), вода, лопнувшие шины,
  опора на объекты (ground physicals). Байк без игрока (подножка, крен, сон брошенного байка)
  перенесён в `agent/vehicle-bugs-98` (баг 128, `vehicle-bugs-98.ru.md`).

## Седок и BMX: codex/bike-rider

База `2c61931` (main при создании worktree). Эталон — gta_sa.exe 1.0 US,
SHA-256 `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`;
gta-reversed `afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` — карта имён/структур.
Установка игры только читалась; ассеты и производные фикстуры не коммитятся.

### Перенос

- `BikeRiderAnims`, `BmxDrivingAnims`: **ProcessRiderAnims 0x6B7280** и
  **ProcessDrivingAnims 0x6BFB50**: выбор STILL/WALKBACK, смешивание статических
  LEFT/RIGHT/BACK/FWD, скорости/фазы педалей и спринта, crank/pedal angles,
  влияние стрельбы/прыжка, сглаживание наклона, расход RNG. Knock-off и случайные
  повороты torso — явные выходы ядра.
- `BikeHands`: **FixHandsToBars 0x6B7F90** с отдельными весами кистей, предплечий
  и плеч, включая CJ; штатные запасные точки при отсутствующем dummy. В
  **0x6B7FEB** читается **BIKE_CHASSIS, node 1 (+0x5A4)**, а не handlebars node 7:
  barGrip уже в пространстве модели, смещение рамы руля добавлять нельзя.
  Нулевой dummy проверяется по всем трём координатам; учтён сдвиг ESP в 0x6B8077.
- Группа езды выбирается по блоку модели, с ограничениями конструкторов
  **0x6BF4B5..0x6BF4C7 / 0x6BF87C..0x6BF896**. Handling anim group — другая
  величина: у BMX 9, а ride group блока bmx — 7.
- Сиденье водителя **0x5DF98B..0x5DF9E4**: x байка не зеркалится, BMX опускает
  z на `0.001 * abs(controlJump)`. Пед следует **CalculateLeanMatrix 0x6B7150**,
  уже существовавшей в хосте, а не только heading.
- **GetCorrectedWorldDoorPosition 0x6BF230**, используемый байковой веткой
  GetPositionToOpenCarDoor **0x64EA16..0x64EBB8**: точка подхода/выхода при
  наклоне. В **0x6BF2AE..0x6BF2C0** exe читает max.z и max.x коробки (не min.z);
  эта особенность сохранена и проверена. Выбор getin/getout group — биты 3/9
  **CVehicleAnimGroup::GetGroup 0x6E3B00**.
- `BmxPlayerRider` соединяет существующий PlayerControl с BmxRider:
  **ControlButtonSprint 0x60A610**, **GetButtonSprintResults 0x60A820**,
  **HandleSprintEnergy 0x60A550**. Новый расчёт ускорения/энергии не добавлен.

### Хост

Нужный anims/*.glb загружается по блоку модели через AnimManager; определения
берутся из таблицы exe и animgrp.dat. Вместо CAR_sit используется BIKE_RIDE (194)
и байковые частичные клипы. Положение, наклон и поправка рук интерполируются;
руки исправляются после плеч CJ, перед skinning. Ошибка загрузки блока явно
пишется в лог. Материалы и BuildMeshes не изменялись.

VehicleFrameInput получает реальные ассоциации, BmxRider и кнопки шага.
**W держать — педали, W часто нажимать — спринт**, как один Cross у exe;
**Left Ctrl / Num0 держать и отпустить — прыжок** (LeftShoulder1,
VEHICLE_FIRE_WEAPON_ALT), Space — ручной тормоз, стрелки — наклон. Конец
BIKE_BUNNYHOP вызывает существующий **LaunchBunnyHopCB 0x6C0390**. Модификаторы
статистики хоста остаются 1, cheat huge hop не включён.

Исправлен обычный водительский путь стоящего байка: без автомобильных Align и
открывания/закрывания дверей, с getin/getout его группы. Перед выходом secondary
clips удаляются и возвращается Idle, как **RemoveCarSitAnim 0x64F680**.
Смешивание getin — 4 (**StartAnim 0x64B2D0**), getout — 1000 (**0x64BDE0**).
Это доработка существующего bootstrap-задания, а не полный CTaskComplexEnter/LeaveCar.

### Проверки

`SA_BIKE_RIDER_EXE` включает `bike_rider_executable_comparison`. Генератор
`prepare_bike_rider_oracle.py` исполняет оригинальные инструкции в Unicorn,
проверяет SHA-256 exe, а при SA_GTA_REVERSED_ROOT — ревизию и хэши upstream;
рядом с игнорируемой фикстурой пишет identity.json.

- **1400** сцен выбора/смешивания (700 Bike, 700 BMX), **400** исправлений рук,
  **298** фрагментов конструкторов, **300** сидений, **300** выборов getin/getout
  group, **400** наклонённых точек подхода и **400** кнопок в режимах CPad.
  Float сравниваются побитово, включая
  знаковый ноль: расширение сценариев поймало `-(phase)` вместо нативного
  `0.0f - phase` при нулевом crank angle; исправлено без ослабления сравнения.
- Allocation/blend/get/set анимаций, поиск костей, статистика и события —
  граница оракула. Это не полный CPed/RenderWare и не сравнение окончательного
  skinned CJ с оригиналом. AnimManager и PlayerControl имеют прежние отдельные
  тесты; адаптер дополнительно проверен последовательностями W и прыжка.
- Мутации на копиях исходников: **20/20** неэквивалентных изменений пойманы,
  немутированный baseline проходит. Для reverse и создания отсутствующего sprint
  добавлены направленные native-сцены. Проверялись наклоны, knock-off, выбор
  клипов, фазы, скорости, веса рук, группы, сиденье и геометрия входа.
- Полный Release CTest **110/110** с прежними оракулами; игровая цель
  **SaUnreal Win64 Development** собрана BelowNormal, редактор не собирался.
- Offscreen DX11, WorldStream, CJ, bmx/pcj600: просмотрены `rider-bmx.png` и
  `rider-pcj600.png`, седок в байковой позе, руки на руле. `-SaEnterCarAt=2,5`
  для обоих: выход (task 7), возврат в мир, подход (1), посадка (4), езда (6),
  без автомобильных дверных задач.
- Один маршрут, W держать: max speed **0.244805**, counter 4, controlPedaling 4.9,
  sprint blend 0; W чередовать каждые 100 мс: **0.370775**, counter/controlPedaling
  10, sprint blend 1. Это функциональная проверка, не бенчмарк FPS и не
  универсальная максимальная скорость. Прыжок: controlJump 25, hop blend 1,
  callback дал вертикальную скорость **0.119407**.

Логи/CSV — build/bike-rider-analysis, снимки —
build/package-check/Windows/SaUnreal/Saved/Screenshots. Cooked Content/Engine
переиспользуются из готовой сборки через junction только для чтения; staged exe
лежит в build/package-check. Повторного cook не было; package-play не изменялся.
Запуск: `-RenderOffscreen -SaBootstrapCapture -SaCaptureBurst=N -SaVehicle=bmx|pcj600
-SaDrive -SaNoScripts -SaPed=cj`. `-SaRiderLog=<csv>` пишет энергию, counter, веса
клипов и скорость. Маршруты -SaVehicleRoute дополнительно понимают CTRL, UP, DOWN.

### Расхождения и оставшееся

ProcessRiderAnims, FixHandsToBars и BMX ProcessDrivingAnims в закреплённом
upstream — заглушки. Обёртка CBike::ProcessDrivingAnims **0x6BF400** в upstream
ошибочно пропускает offscreen игрока; exe **0x6BF400..0x6BF40D** пропускает
offscreen **не-игрока**. Здесь игрок обновляется, как exe.

Knock-off и случайная тряска torso вычисляются и проверены, но обработчик
сбивания седока и прямой RenderWare frame rotate хостом ещё не выполняются;
первый запрос даёт явный Warning. Камера, повреждения, вода и брошенный байк
из списка выше остаются отдельной работой. Полный lineup
**CTaskUtilityLineUpPedWithCar 0x6513A0**, поднятие лежащего байка, вход спереди,
пассажир, вытаскивание другого водителя и импульс BMX при getin (**0x64DB30**,
после 1 с) не перенесены. Для getin/getout остаётся bootstrap-установка педа
у точки подхода; побитовая сверка всей траектории посадки/выхода не заявляется.
Навык езды хоста пока 1, без полноценного развития статистики. Итоговая поза
использует прежнее приближение кадров вилки/колёс, описанное выше.


Уточнено старое имя входа `VehiclePadInput::sprint`: ветка исчерпанной энергии
BMX читает **GetAccelerateJustDown 0x540440**, а не GetSprint 0x5407A0. Хост
передаёт фронт нажатия газа; режим 3 проверяет фронт ненулевого rightStickY.
Имя поля сохранено для совместимости прежних оракулов, комментарии исправлены.

## INTRO: баги 213–215

**213, байки висят над землёй.** `CCarCtrl::CreateCarForScript` (0x431F80) ставит центр на
`z + GetDistanceFromCentreOfMassToBaseOfModel`; с флагом mission cleanup (CREATE_CAR) не зовёт
`PlaceOnRoadProperly`, делает `STATUS_ABANDONED` и `m_bIsStaticWaitingForCollision`; конструктор
CBike (0x6BF430) обнуляет `m_nBikeFlags` (без подножки). Дальше байк опускается физикой. INTRO даёт
z 23.1–23.3 при земле ≈22.9, а хост не шагал припаркованные скриптовые машины. Теперь байки скрипта
(`StepParkedScriptBikes`, SaBootstrapScripts.cpp) идут через `ProcessControl` без водителя и общие
проходы столкновений, как машины трафика, когда под ними есть коллизия (вместо
`CColStore::HasCollisionLoaded`). Припаркованные автомобили по-прежнему не шагаются (лог один раз).
Фикс highfpsfixes про байк в прыжке к этому не относится: поза задаётся физикой, а её не было.

**214, справа CJ обегает байк.** Хост всегда брал левую дверь байка. Ядро: `GetPositionToOpenCarDoor`
(0x64E740) для байка — ветка 0x64EA16..0x64EC5B через `GetCorrectedWorldDoorPosition`, правые двери
(8, 9) с `offset.x * -1`, задние — заднее сиденье, jump-on (18) — смещение jump-in от переднего
сиденья; `GetNearestCarDoor` (0x6528F0) выбирает ближнюю сторону и для байка. Jump-on для мотоцикла и
квадроцикла (0x652955, игрок бежит сзади) не перенесён — сразу идут боковые двери, лог один раз.
Выход с байка — по-прежнему левая сторона (`ComputeTargetDoorToExit` для байка не перенесён).

**215, рывок при посадке.** `CTaskComplexEnterCar::CreateTaskUtilityLineUpPedWithCar` (0x63ACC0)
запоминает «дверь − пед», а `CTaskUtilityLineUpPedWithCar::ProcessPed` (0x6513A0, 0x651BFE..0x651D07)
гасит это смещение за 600 мс (`m_fTime = now + 600`, конструктор 0x64FBB0; множитель 1/600 0x865060)
и поворачивает текущий угол к углу байка на `(1 − доля)` за кадр. Хост ставил педа на точку двери
сразу (сдвиг до 0.5 м). Перенесено для посадки на байк; поворот — раз в кадр 30 FPS (`Rate.Tick`),
не чаще. Не перенесено: slerp матрицы педа к наклону байка по ходу анимации (0x651D21..), поиск z
(`FindZCoorForPed`).

Проверка: оракул carjack (`SA_CARJACK_EXE`) теперь включает байки — позиции дверей 8–11 и 18,
`IsRoomForPedToLeaveCar` для байков и `GetNearestCarDoor` для BMX: 27605 строк, все побитно;
мутации 4/4 пойманы. Сценарии `bike-enter-right` (посадка справа) и `intro-bike-marker`.
Рывок (215) глазами в игре не проверялся.
