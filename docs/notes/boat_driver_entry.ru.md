# Вход на место водителя лодки

Issue #298, quick path. В `BoatDriverEntry.h/.cpp` перенесены восемь операций
CTaskComplexEnterBoatAsDriver из GTA SA 1.0 US. Это перенос ядра: новые API пока
не вызываются host, законченная игровая механика не заявляется.

## Источники и адреса

Первым прочитан Almamu/gtasa-pc-matching, GPL-3.0, revision
`ac29aa596db878bc989dfff109052c0ed3f5845b`, `src/Game/Task/TaskCar.cpp/.h`.
Также прочитан gta-reversed, revision `7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/Tasks/TaskTypes/TaskComplexEnterBoatAsDriver.cpp/.h`.
Ширины, ветвления и порядок подтверждены инструкциями собственного hash-pinned
gta_sa.exe 1.0 US. Ожидаемые значения fixture происходят только из EXE.

| Адрес | Функция |
| --- | --- |
| 0x63B5E0 | Constructor |
| 0x63B640 | GetTaskType (715) |
| 0x63B650 | Destructor |
| 0x63B6B0 | ControlSubTask |
| 0x63B6C0 | CreateSubTask |
| 0x63D920 | Clone |
| 0x640E60 | CreateNextSubTask |
| 0x640ED0 | CreateFirstSubTask |

Helpers, исполняемые oracle: CTaskComplex ctor/dtor 0x61A3B0/0x61A3D0,
RegisterReference/CleanUpReference 0x571B70/0x571A00, дочерние ctor
CTaskSimpleCarSetPedInAsDriver 0x6470E0,
CTaskComplexGoToBoatSteeringWheel 0x649090,
CTaskComplexGetOnBoatSeat 0x649210. CreateSubTask проходит исходный trampoline
0x40A221, ничего в нём не заменяется и не пропускается.

## Поведение

- Конструктор очищает parent/subtask и сохраняет vehicle. Непустой vehicle
  регистрируется по стабильному адресу самого поля.
- Destructor сначала очищает vehicle-reference, затем удаляет принадлежащую
  subtask и обнуляет subtask. Vehicle при снятии ссылки сам не обнуляется.
- ControlSubTask возвращает текущую subtask без проверок vehicle.
- CreateSubTask создаёт типы 812 (назначить водителем, lineup utility=null),
  830 (идти к рулю) и 831 (залезть на сиденье). Для Finished=1302 и неизвестных
  int32 типов возвращается null без аллокации.
- Clone заново конструирует состояние с тем же vehicle; parent/subtask не
  копируются, регистрируется новый собственный slot. Неудачная аллокация
  возвращает null и не вызывает конструктор/регистрацию.
- First выбирает подход к рулю при равенстве contactEntity или standingOnEntity
  целевой лодке. Проверки target!=null в EXE нет: null-контакт и null-цель тоже
  равны и создают подход с vehicle=null. Порт сохраняет это поведение.
- Next: достигнутый руль (любой ненулевой achieved-byte) ведёт к сиденью,
  недостигнутый — к завершению; сиденье ведёт к назначению водителем; затем
  завершение. Неизвестный тип текущей subtask тоже завершает цепочку.

## Граница host

32-битные handles, явные reference/allocation-сервисы и стабильный адрес поля
следуют ADR 0202. Нового ADR не требуется. Initialize вызывается на свежем
хранилище; зарегистрированное состояние нельзя копировать/перемещать. Пустой
handle — 0. Destructor вызывается до освобождения хранилища. Reference owner
может обнулить vehicle между операциями при удалении entity.

Callbacks синхронны и не бросают исключения; allocation/destruction не меняют
другие поля текущего состояния. Все аллокации допускают отказ и возвращают
null/0. Созданные ресурсы принадлежат вызывающему планировщику; возврат First,
Next и factory не записывается в state.subTask. При назначении новой subtask
планировщик обновляет её parent и освобождает прежнюю задачу. Clone возвращает
новое стабильное хранилище; Destroy освобождает reference/subtask, но не само
хранилище outer task.

Next получает согласованный снимок типа живой subtask и её achieved-byte.
Поля contactEntity/standingOnEntity — handles соответствующих entity педа;
сравнение с target выполняется без разыменования. Результаты child creation
проверены до завершения конструирования, их дальнейшее движение/анимации и
фактическое назначение ped водителем не выполнялись.

Предлагаемый consumer — логика входа игрока в транспорт SaBootstrapVehicle.cpp
и соответствующий vehicle flow SaBootstrapGameMode.cpp. Host уже различает
лодку, но эта цепочка задач там пока не подключена. Новых production callers нет.
Unreal, runtime, визуализация и производительность этим quick path не проверены.

## Oracle и результаты

Набор создан tools/new_oracle.py: `tools/prepare_boat_driver_entry_oracle.py`,
`tests/boat_driver_entry_comparison.cpp`, `cmake/BoatDriverEntry.cmake`.
Используются ExeOracle/OracleFixture и sa-feature, CMakeLists не меняется.
Новая cache-опция сначала обнаружена ZERO_CHECK перед configure_oracles.ps1.

2048 случаев, по 256 на каждую операцию: null и две живые vehicle-цели,
все сочетания двух контактных полей, пустая/живая subtask, parent context,
допустимые/неизвестные/граничные signed-int32 типы, achieved bytes 0/1/2/255,
отказ/успех всех четырёх видов аллокации (outer Clone и три children).
Сравниваются три поля source и Clone, возвращаемая идентичность, тип и
инициализированные параметры child, ordered trace с промежуточными снимками
и адрес живого reference-slot.

Подменены только task allocator 0x61A5A0 и виртуальный Delete синтетической
subtask. GetTaskType синтетической subtask — простой метод чтения её типа;
сами переходы/проверки исполняются в оригинальном коде. Все три дочерних ctor
и их реальные reference registrations исполняются, тип child читается вызовом
его оригинального GetTaskType. Неинициализированные/неиспользуемые поля child
не включаются в доказательство. Защита не пропускается; EXE и fixture не коммитятся.

C++-сравнение: 2048 случаев, 0 расхождений. Пять намеренных ошибок
компилировались и были пойманы:

- Лишний null-guard перед сравнениями First: 84 расхождения.
- Проверка achieved==1 вместо ненулевого байта: 28 расхождений.
- Переход с сиденья снова к рулю вместо назначения водителем: 38 расхождений.
- Копирование runtime parent/subtask в Clone: 117 расхождений.
- Удаление subtask до очистки vehicle-reference: 589 расхождений.

Исходник восстановлен: 2048 случаев, 0 расхождений. Полная headless Release-сборка,
включая sa_core_dll_interface_check, прошла за 157,61 с. Весь ctest: 395 всего,
387 прошли, 0 ошибок, 8 пропущены, 78,59 с. Пропуски из-за отсутствующего
converted content: timecycle, plane, stencil_shadows, stats, fx, occlusion,
vehicle_fx, weapon_fx. Unreal и host wiring не проверялись.
