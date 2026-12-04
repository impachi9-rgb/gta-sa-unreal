# История событий и простые события ped

## Источники и адреса

Первым прочитан gtasa-pc-matching `b9840f3f9d4783aeb12f178732f70dabe4159495`
(GPL-3.0), `src/Game/EventHandler/EventHandler.cpp`, `src/Game/Event/Events.{cpp,h}`.
Затем проверены инструкции собственного `gta_sa.exe` 1.0 US, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`, и
соответствующие EventHandlerHistory/EventHealthReallyLow/EventHitByWaterCannon
в gta-reversed `7beed6d04dc4a113dcce06e096c1d432882896de`.
Порядок источников — ADR 0181 и 0174, разделение core/host — ADR 0001.

Перенесены:

- `0x4B8B90 IsRespondingToEvent`: учитываются non-temporary и stored, временное
  событие не учитывается даже для запроса `-1` («любое»).
- `0x4B8C40 ClearTempEvent`, `0x4B8C60 ClearNonTempEvent`,
  `0x4BC550 ClearAllEvents`: последний очищает temporary, затем non-temporary,
  но сохраняет stored.
- `0x4B8C80 GetCurrentEventPriority`, `0x4B8CA0 GetCurrentEvent`: temporary
  имеет преимущество; stored не участвует; пустой приоритет равен `-1`.
- `0x4B0CB0 CEventInAir::Constructor`: нулевые timeActive и valid.
- `0x4B1290 CEventHitByWaterCannon::Constructor`: те же базовые поля и точное
  копирование двух векторов; `0x4B1330 AffectsPed`: живой ped, у которого нет
  активной задачи FallAndGetUp (208).
- `0x4B0E80 CEventHealthReallyLow::AffectsPed`: живой ped;
  `0x5FF530 GetEventType` = 52, `0x5FF8E0 GetEventPriority` = 69,
  `0x5FF540 GetLifeTime` = 0, `0x5FF550 CloneEditable`: при успехе выделения
  создаётся новое editable response, а не копия загрязнённых полей источника.

## Потребитель и границы

`PedIntelligence` уже хранил три необязательных **значения** HistoryEvent.
Теперь тот же состав полей и значения enum вынесены в `PedEventHistory.h`;
это не новая очередь или реестр событий. `PedFallEvents.cpp` использует общие
CurrentEvent, ClearTemporaryEvent, ClearNonTemporaryEvent и ClearCurrentEvents;
ScanInAir получает базовое время из MakeInAirEvent. Сведения об источнике,
оружии и владельце остаются в существующих значениях, без новых heap-объектов.

`PedIntelligence::IsRespondingToEvent` делегирует проверенный запрос.
`FSaScriptWorld::FPeds` и `FSaScriptPedHost` передают ему существующий opcode
`IS_CHAR_RESPONDING_TO_EVENT` (0x074F): история игрока либо materialized ambient
physics по существующему DrawId. Для отсутствующего handle ответ false; для существующего ped без materialized physics
возвращается false с однократным сообщением о неперенесённой истории через LogSaScriptPeds.
Это точное подключение истории, а не реализация нового планировщика.

Самостоятельные HealthReallyLow и WaterCannon helpers не подключены к генерации
и обработке этих событий в host. Их AffectsPed принимают уже вычисленные alive
и activeTask; исходный IsAlive/GetActiveTask выполняется в oracle. Здесь нет
заявления о готовой реакции ped на воду или низкое здоровье в игре.

Нативный CEvent — объект в 32-битном пуле с vtable и deleting destructor.
Core сохраняет прежнюю value ownership: удаление проецируется в reset optional,
успешный CloneEditable — в новое значение, отказ allocation — в nullopt.
ABI, адреса, padding, vptr и физическое освобождение памяти не переносятся.
Oracle отдельно наблюдает исходный порядок освобождения; portable values
не имеют наблюдаемого пользовательского деструктора. Нового решения об ownership
здесь нет: сохранён существующий контракт PedIntelligence.

## Проверка

`tools/prepare_ped_event_history_oracle.py`, созданный `new_oracle.py`, использует
общий ExeOracle с x87 CW `0x7F`. `tests/ped_event_history_comparison.cpp` читает
общий OracleFixture.h. Модуль CMake зарегистрирован `# sa-feature`.

В истории используются реальные InAir, WaterCannon и HealthReallyLow vtables,
их getters и deleting destructors; нативные конструкторы и inlined pool-free
код исполняются. Пул имеет синтетические backing objects/bitmap. Записи в bitmap
показывают порядок удаления temporary → non-temporary и сохранение stored.
Подменяется только `CEvent::operator new` (0x4B5620): контролируемые success/failure.
GetEventType/GetEventPriority/AffectsPed не подменены. Для WaterCannon выполняются
`CPed::IsAlive` (0x5E0170), `CTaskManager::GetActiveTask` (0x681720), реальные
конструкторы StandStill (0x62F310) и FallAndGetUp (0x6786C0), их vtable getters.

Наборы: все комбинации отсутствия и трёх конкретных событий в трёх слотах,
оба порядка приоритетов, запросы -1/типов/крайних int32, отдельные и общая очистки;
все пять primary-task слотов, состояния ped 54/55 и соседние/крайние int32;
вектора с signed zero, subnormal, infinities, qNaN/sNaN и случайными raw bits;
dirty source clone, крайние int16/int32 и отказ allocation.
Передача nonfinite payload проверена только под Unicorn и C++ копированием,
а не на исходном физическом x86 оборудовании. Арифметики над этими векторами нет.

`ped_event_history_behavior` проверяет сохранение существующих value-полей,
хранимое событие после ClearAll и пустой public PedIntelligence без friend hooks.
`tools/ped_event_history_mutations.json` воспроизводит пять компилируемых поломок:
учёт temporary в wildcard, неверный выбор текущего приоритета, удаление stored,
неверная проверка активной задачи воды, копирование dirty source при clone.

Финальная проверка на базе `fca4367c`: headless core, все targets и DLL-interface
собраны MSVC Release. Oracle: 3340 случаев (1728 history, 108 affects, 1024
constructors, 480 clone), 0 расхождений; behavior пройден. Пять компилируемых
мутаций пойманы (9 / 648 / 432 / 70 / 772 расхождения), исходник восстановлен
и пересобран. Полный ctest: 388 тестов, 380 passed, 8 skipped, 0 failed,
135.54 с. Пропущены сравнения timecycle, plane, stencil_shadows, occlusion,
gun_aimed_event, ik_chain_manager, ik_chain_operations, matrix_operations:
для них в существующем CMake cache не заданы необходимые входы. Fetch перед PR
показал только несвязанный `docs/bugs.ru.md`; проверенная база сохранена.
Unreal не собирался, runtime/визуальные/performance проверки не выполнялись.
