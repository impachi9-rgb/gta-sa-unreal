# Подход к рулю лодки

Issue #310, quick path. `BoatSteeringApproach.h/.cpp` переносит восемь операций
CTaskComplexGoToBoatSteeringWheel. Это отдельный перенос ядра, без новых вызовов
из host и без заявления о готовой игровой механике.

## Источники и адреса

Первым прочитан Almamu/gtasa-pc-matching (GPL-3.0), revision
`ac29aa596db878bc989dfff109052c0ed3f5845b`,
`src/Game/Task/TaskCarAccessories.cpp/.h`, `TaskGoTo.cpp/.h`.
Также прочитан gta-reversed, revision `7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Tasks/TaskTypes/TaskComplexGoToBoatSteeringWheel.cpp/.h`.
Ветвления, float-порядок и ширины сверены с собственным hash-pinned gta_sa.exe
1.0 US; fixture получает результаты только из оригинальных инструкций.

| Адрес | Функция |
| --- | --- |
| 0x649090 | Constructor |
| 0x649100 | Destructor |
| 0x649160 | ComputeTargetPos |
| 0x64A350 | Clone |
| 0x64CDA0 | CreateSubTask |
| 0x64E350 | CreateNextSubTask |
| 0x64E390 | CreateFirstSubTask |
| 0x64E3B0 | ControlSubTask |

Зависимости: CTaskComplex ctor/dtor 0x61A3B0/0x61A3D0,
RegisterReference/CleanUpReference 0x571B70/0x571A00,
Multiply3x3 0x59C790, CPed::IsPlayer 0x5DF8F0,
IsPlayerToQuitCarEnter 0x64F240, GetPadFromPlayer 0x609560/GetPad 0x53FB70,
CTaskSimpleStandStill ctor 0x62F310,
CTaskComplexGoToPointAndStandStill ctor 0x668120/SetTarget 0x46FE60.

## Поведение и численные детали

- Constructor сохраняет vehicle и регистрирует живой slot, очищает parent/subtask,
  achieved и startTime. Target в EXE остаётся неинициализированным: порт держит
  optional без значения до ComputeTarget; неопределённые байты не читаются и не
  копируются в доказательство.
- Destructor снимает vehicle-reference до удаления принадлежащей subtask, после
  чего обнуляет subtask. Сам vehicle при очистке ссылки не обнуляется.
- ComputeTarget выбирает dummy по **типу model info**: 5 берёт boatDummy, остальные
  frontSeat. Выполняется исходный Multiply3x3 с его порядком округлений, затем
  отдельно прибавляется matrix.position. Требуются живой vehicle и его matrix.
- Clone заново конструирует state и reference-slot, не копирует runtime target,
  achieved, parent/subtask и время. Отказ allocation безопасно возвращает null.
- Factory: StandStill(203) с duration=-1, двумя false-флагами и blend=8; либо
  GoToPointAndStandStill(903) с walk=4, target, radius=0.5, slow=2 и двумя false.
  Для Finished=1302 и неизвестных signed-int32 типов возвращается null. Target
  вычисляется до попытки аллокации GoTo, даже если аллокация затем не удалась.
- First записывает now в startTime и создаёт GoTo. Next выставляет achieved=1
  только после GoTo; после StandStill или неизвестного типа возвращает null,
  не очищая ранее установленный achieved-byte.
- Control для игрока с живой целью применяет уже существующий
  IsPlayerToQuitCarEnter, передавая настоящее startTime этой задачи. При отмене
  создаётся StandStill без изменения target. Иначе, если у root subtask есть
  внутренняя задача и это не StandStill, точка вычисляется заново.
- Квадрат расстояния считается как `(dz*dz + dy*dy) + dx*dx` в float32. Порог
  0x863244 имеет bits 0x3D23D70B: float32(0.2f*0.2f), а не литерал 0.04f
  (который на один ULP меньше). Только строгое превышение вызывает SetTarget.
  При этом новая точка, radius=0.5 и slow=2 записываются, а флаг NewTarget
  добавляется OR 4 с сохранением остальных bits. NaN-расстояние не обновляет goal.

## Контракт host

Используются существующие Matrix/Multiply3x3 и PlayerQuitCarEnterInputs/helper.
Handles и reference-сервисы следуют ADR 0202, нового ADR не требуется.
Initialize вызывается только на свежем хранилище; до Destroy оно остаётся по
стабильному адресу и не копируется/не перемещается. Reference owner может очистить
vehicle между вызовами. Возвращаемый child не назначается в state.subTask:
это ответственность планировщика, включая parent и удаление прежнего ресурса.
Destroy снимает reference/subtask, но освобождение outer storage выполняет владелец.

Model-info lookup выполняет host: оба dummy и modelInfoType должны соответствовать
model index текущего vehicle. Next/Control требуют живой root subtask. Views и quitInputs описывают один кадр,
включая согласованные matrix, root type и inner task. При retarget требуется
живой vehicle/matrix даже для неигрового ped. Allocation допускает null/0.
Callbacks синхронны, не бросают исключения и не меняют другие поля state.
Неинициализированный target не является отклонением в определённой области EXE:
до вычисления original не предоставляет определённого значения.

Предлагаемый consumer — boat-entry scheduler в SaBootstrapVehicle.cpp и vehicle
flow SaBootstrapGameMode.cpp, перед переходом на лодочное сиденье. Новых host
callers пока нет. Рендер, movement/animation execution дочерних задач, фактическая
посадка, Unreal build и производительность не проверяются quick path.

## Oracle и ограничения доказательства

Набор создан tools/new_oracle.py: `tools/prepare_boat_steering_approach_oracle.py`,
`tests/boat_steering_approach_comparison.cpp`, `cmake/BoatSteeringApproach.cmake`.
Используются ExeOracle/OracleFixture и sa-feature; CMakeLists не меняется.
Новая cache-опция обнаружена ZERO_CHECK перед configure_oracles.ps1.

4096 случаев, по 512 на операцию. Матрицы не обязательно ортонормальны;
компоненты rotation в [-4,4], position в [-100,100], оба dummy в [-5,5].
Проверены типы model info 5/0/9/-1, signed model-index границы, состояния root/inner,
allocation failure/success, raw achieved/flags, uint32 время, точное расстояние
0.2f и соседние float32, NaN старой точки/radius/slow. После retarget сравниваются
все координаты, radius/slow и весь flags-byte. Большие/нечисловые matrix/dummy
inputs не заявлены как проверенные.

Тесты cancellation намеренно используют fire и disabled-player-controls: helper
0x64F240 выполняется целиком, но его ветви движения стиком/камерой здесь не
расширяются (основной helper уже перенесён в CarJack). Для non-player helper не
вызывается. В oracle заменены только task allocator 0x61A5A0 и виртуальный Delete
синтетической subtask. Virtual type/inner getters читают её синтетическое состояние.
Все чистые вычисления, модельный lookup, reference operations, child constructors
и SetTarget выполняются оригинальным кодом, без пропуска инструкций защиты.

Сравниваются source/Clone с явной определённостью target, параметры инициализированных
children и ordered resource trace с промежуточными снимками. Неопределённые target
байты constructor/Clone исключены. EXE, fixtures и converted data не коммитятся.
C++-сравнение: 4096 случаев, 0 расхождений. Шесть намеренных ошибок
компилировались и были пойманы:

- Выбор boat dummy для modelInfoType=0 вместо 5: 3180 расхождений.
- Пропуск мировой трансляции после Multiply3x3: 6327 расхождений.
- Литерал 0.04f вместо точного порога: 178 расхождений.
- Перезапись flags=4 вместо OR 4: 133 расхождения.
- Копирование runtime target/achieved/startTime в Clone: 1464 расхождения.
- Удаление subtask перед очисткой vehicle-reference: 1729 расхождений.

Исходник восстановлен: 4096 случаев, 0 расхождений. Полная headless Release-сборка,
включая sa_core_dll_interface_check, прошла за 196,97 с. Весь ctest: 395 всего,
387 прошли, 0 ошибок, 8 пропущены, 93,38 с. Пропуски из-за отсутствующего
converted content: timecycle, plane, stencil_shadows, stats, fx, occlusion,
vehicle_fx, weapon_fx. Unreal и host wiring не проверялись.
