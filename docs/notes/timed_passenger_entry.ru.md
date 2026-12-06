# Посадка пассажира с ограничением времени

Issue #300. `TimedPassengerEntry.h/.cpp`: девять операций
CTaskComplexEnterCarAsPassengerTimed из GTA SA 1.0 US. Это перенос ядра quick path;
host пока не вызывает новые API, игровая механика в Unreal не заявлена готовой.

## Источники и адреса

Первым прочитан Almamu/gtasa-pc-matching (GPL-3.0), revision
`ac29aa596db878bc989dfff109052c0ed3f5845b`, `src/Game/Task/TaskCar.cpp/.h` и
`src/Game/Task/TaskCarUtils.cpp`. Затем gta-reversed, revision
`7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Tasks/TaskTypes/TaskComplexEnterCarAsPassengerTimed.cpp/.h`.
Ветвления, ширины и порядок действий сверены с инструкциями собственного
hash-pinned gta_sa.exe 1.0 US; fixture получает результаты только из EXE.

| Адрес | Операция |
| --- | --- |
| 0x63B030 | Constructor |
| 0x63B0B0 | GetTaskType (712) |
| 0x63B0C0 | Destructor |
| 0x63B120 | MakeAbortable |
| 0x63B190 | CreateNextSubTask (null) |
| 0x63B1A0 | ControlSubTask |
| 0x63B2E0 | StopTimer |
| 0x63D7E0 | Clone |
| 0x640660 | CreateFirstSubTask |

Зависимости: CTaskComplex ctor/dtor 0x61A3B0/0x61A3D0,
CEventHandler::IsTemporaryEvent 0x4BC370,
CCarEnterExit::ComputePassengerIndexFromCarDoor 0x64F1E0,
CTaskComplexEnterCar ctor 0x63A220 и CTaskSimpleCarSetPedInAsPassenger ctor
0x646FE0, RegisterReference/CleanUpReference 0x571B70/0x571A00.

## Состояние и поведение

Используются существующие TaskTimer, CarDoorVehicle,
ComputePassengerIndexFromCarDoor и IsTemporaryPedEvent. Состояние хранит handles
parent/subtask/vehicle и должно оставаться по стабильному адресу с Initialize
до Destroy: vehicle зарегистрирован как живой слот. Инициализируется только
свежее хранилище; копирование/перемещение зарегистрированного состояния запрещено.
Явные handles и reference/task-сервисы следуют ADR 0202; нового ADR не требуется.

- Конструктор очищает base parent/subtask и таймер, сохраняет полный int32
  door/time, младший carry-byte, moveState=6 и регистрирует непустой vehicle.
- Destructor сначала снимает vehicle-reference, затем удаляет принадлежащую
  subtask и обнуляет subtask. Очистка ссылки сама не обнуляет vehicle в оригинале.
- MakeAbortable всегда передаёт ped, priority и event текущей subtask. Сохраняется
  её raw low-byte результат. Пауза разрешена лишь при ненулевом результате,
  priority=1/2 и отсутствии event либо невременном event.
- StopTimer требует живой event; для невременного event делает ту же паузу.
  Начатый таймер выставляет stopped и вычитает now-start из interval в uint32.
  Повторная пауза повторяет вычитание: специальной защиты от второго Stop нет.
- Control возвращает null без vehicle. Начатый остановленный таймер сначала
  возобновляется: start=now, stopped=false. Истечение сравнивается как
  unsigned now >= uint32(start+interval), с исходным wraparound.
- После истечения требуется успешный urgent-abort subtask и ped вне транспорта.
  При door=0 достаточно numPassengers<maxPassengers. Иначе проверяется occupant
  ComputePassengerIndexFromCarDoor. Его -1 в оригинале читает driver перед массивом
  passengers; порт явно читает driver, сохраняя результат для неизвестных door.
- Свободное место создаёт CTaskSimpleCarSetPedInAsPassenger с null utility и
  warping=true. Иначе остаётся прежняя subtask. Возвращаемая новая задача не
  записывается в state: замену выполняет планировщик.
- First без vehicle возвращает null. При time>=0 начинает таймер, сохраняя
  прежний stopped-byte; отрицательное time не меняет таймер. Создаётся passenger
  enter-task с vehicle/door/carry и moveState. Базовый enter-car ctor упаковывает
  carry через младший бит; сам timed-wrapper передаёт исходный байт.
- Clone заново конструирует состояние и регистрирует собственный slot, затем
  копирует moveState. Parent/subtask и таймер исходной задачи не копируются.

## Сервисы, consumer и ограничения

Callbacks синхронны и не бросают исключения; abort/destruction/allocation не
меняют другие поля текущей задачи. Reference owner может очистить vehicle между
операциями. Abort и истёкший Control требуют живой subtask. Clone и child creation
требуют успешной аллокации: оригинал после null-result обращается к полю null,
поэтому failure-path не заявлен как поддержанный. Удаление ресурсов и закрытие
reference registrations остаются обязанностью host и владельца возвращённой задачи.

Предлагаемые потребители: passenger-entry scheduler группы игрока в
SaBootstrapPlayerGroup.cpp и автобусный passenger path SaBootstrapPedAttractorUse.cpp.
Текущие эти пути используют собственные упрощения, новых вызовов из host нет.
Unreal, runtime анимации/физики entry и фактическая посадка в автомобиль в PR
не проверяются. Это не перенос всей CTaskComplexEnterCar и не замена host-механики.

## Oracle

Отдельный набор создан tools/new_oracle.py:
`tools/prepare_timed_passenger_entry_oracle.py`,
`tests/timed_passenger_entry_comparison.cpp`, `cmake/TimedPassengerEntry.cmake`.
Используются ExeOracle/OracleFixture и sa-feature, CMakeLists не изменяется.
Cache новой опции обнаруживается ZERO_CHECK перед configure_oracles.ps1.

4608 случаев, по 512 для каждой операции: null/live vehicle, raw carry/abort bytes,
int32 door/time/move и priority, все event types 0..255, started/stopped combinations,
повторный Stop, граничные uint32 часы/интервалы, точное истечение, переполнение,
занятые/свободные driver/passenger, bike/tandem и сравнение unsigned byte counts.
Проверяются всё состояние, свежее состояние Clone, параметры созданной задачи,
адрес зарегистрированного slot и ordered trace с промежуточным состоянием.

Подменены только task allocator 0x61A5A0 и виртуальные Abort/Delete синтетической
subtask. RegisterReference, CleanUpReference, event classifier, passenger-index
helper и оба дочерних ctor выполняются оригинальным кодом. Hooks только наблюдают
референсы и аргумент carry; результаты ctor читаются из памяти. Проверяется
warping flag и null utility. Trampoline ctor 0x401BFA исполняется; пропуска защиты
нет. Дочерние задачи не выполняются после конструирования. EXE и fixture не
коммитятся.

Сравнение: 4608 случаев, 0 расхождений. Пять намеренных ошибок компилировались
и были пойманы:

- uint64-сумма deadline вместо uint32 wraparound: 61 расхождение.
- Пропуск повторной паузы остановленного таймера: 190 расхождений.
- Копирование timer/stopped в Clone: 1432 расхождения.
- Отказ от чтения driver при passenger index=-1: 57 расхождений.
- Удаление subtask до очистки vehicle-reference: 2617 расхождений.

Исходник восстановлен, 4608 случаев снова без расхождений. Полная headless
Release-сборка, включая sa_core_dll_interface_check, прошла за 178,90 с.
Весь ctest: 395 всего, 387 прошли, 0 ошибок, 8 пропущены, 81,37 с. Пропуски
из-за отсутствующего converted content: timecycle, plane, stencil_shadows,
stats, fx, occlusion, vehicle_fx, weapon_fx. Unreal и host wiring не проверялись.
