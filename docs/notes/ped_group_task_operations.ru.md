# Операции задач CPedGroupIntelligence

Issue #248, quick path. `PedGroupTaskOperations.h/.cpp` переносит 13 операций
поверх четырёх таблиц по восемь пар ped/task. Это дополнение переносимого ядра;
новые API пока не вызываются host и не означают завершённую механику группы.

## Источники и адреса

Первым прочитан Almamu/gtasa-pc-matching (GPL-3.0), revision
`ac29aa596db878bc989dfff109052c0ed3f5845b`, `src/Game/Peds/PedGroup.cpp`.
Также прочитан gta-reversed, revision `7beed6d04dc4a113dcce06e096c1d432882896de`,
`source/game_sa/PedGroupIntelligence.cpp/.h`, блок Plugin-SDK сохранён.
Порядок действий подтверждён инструкциями собственного gta_sa.exe 1.0 US;
fixture генерируется только из оригинального кода hash-pinned EXE.

| Адрес | Операция |
| --- | --- |
| 0x5F8560 | SetScriptCommandTask |
| 0x5F85A0 | GetTaskMain |
| 0x5F8620 | GetTaskSecondary |
| 0x5F8650 | GetTaskSecondarySlot |
| 0x5F8690 | GetTaskScriptCommand |
| 0x5F86C0 | GetTaskDefault |
| 0x5F86F0 | ReportFinishedTask |
| 0x5F8780 | ReportAllBarScriptTasksFinished |
| 0x5F87A0 | ProcessIgnorePlayerGroup |
| 0x5F88D0 | ComputeDefaultTasks |
| 0x5FB280 | SetDefaultTaskAllocator |
| 0x5FBB70 | SetDefaultTaskAllocatorType |
| 0x5FC440 | ComputeEventResponseTasks |

Связанные helpers: SetTask 0x5F7540 (в этом wrapper всегда force=true),
GetTask 0x5F7660, ReportFinishedTask 0x5F76C0, FlushTasks 0x5F79C0,
ReportAllTasksFinished 0x5F7730, GetDefaultTaskAllocator 0x5F7200,
FindPlayerPed 0x56E210, FindPlayerWanted 0x56E230, GetPedsGroup 0x5F7E80,
CGroupEventHandler::ComputeEventResponseTasks 0x5FC200.

## Поведение

- Поиск возвращает первое совпадение ped, даже если его task пуст и дальше есть
  совпадение с непустой задачей. Main пробует script, main, default именно в этом
  порядке; secondary slot читается независимо от наличия task.
- Script-task всегда клонируется при наличии пары. Новый handle и slot=-1
  записываются до удаления прежнего task; результат Clone может быть null.
- ReportFinishedTask сравнивает типы задач, а не идентичность handle. Script/main
  дают true при первом удалении; secondary и default обрабатываются оба, но
  результат wrapper остаётся false. Поля пары кроме task сохраняются.
- ReportAllBarScriptTasksFinished очищает main и secondary, сохраняя script и
  default. ComputeDefaultTasks очищает все default-пары данного ped, или все при
  ped=0, затем вызывает текущий allocator.
- SetDefaultTaskAllocator сначала записывает заимствованный allocator, затем
  удаляет все default-задачи и вызывает его с ped=0. Это делается и при том же
  allocator. Setter типа разрешает шесть статических instances в порядке EXE.
- IgnorePlayerGroup учитывает everybody-back-off, события 77/54, собственного
  лидера и группу source-ped; тип source проверяется с маской 7. При отмене
  удаляются currentEvent, responseAllocator, main и secondary по порядку;
  обнуление каждого handle происходит после destructor, script/default сохраняются.
- ComputeEventResponseTasks сначала очищает main/secondary, затем передаёт
  currentEvent/group диспетчеру и возвращает его handle, не сохраняя его в state.

## Граница host и владение

32-битные handles, явные сервисы и стабильное состояние следуют ADR 0202;
нового ADR не требуется. Точное размещение x86-пар не переносится в ядро.
Четыре таблицы сохраняют остальные поля пары как opaque context.
State владеет task/event/response-allocator handles; default allocator заимствован.
Копировать живое состояние с принадлежащими ему ресурсами нельзя.

Type/Clone/destructor-сервисы синхронны, не бросают исключения и не меняют state.
Типы задач стабильны; Clone возвращает отдельный ресурс либо null. Аллокаторы
могут назначать задачи через host context после очистки таблиц. Настоящие
алгоритмы статических allocator, фабрик ответов и derived-task Clone/destructor
не являются реализацией этого модуля.

Вход IgnorePlayerGroup — согласованный снимок FindPlayerWanted/FindPlayerPed,
текущего event/source и членства source в группе. Отсутствие source-группы
передаётся отдельно от её leader. Нулевые/повторяющиеся ped в таблицах
поддерживают исходное правило поиска; задачи и события должны быть живыми.
Тип allocator допустим только 0..5: оригинал возвращает null вне диапазона,
а setter затем разыменовывает его; недопустимые типы не проверялись.

PedGroups уже вызывается из SaBootstrapPedGroupMembership.cpp,
SaBootstrapPlayerGroup.cpp и SaScriptWorld.cpp. Предлагаемый consumer новых API —
планировщик follow/formation/command в SaBootstrapPlayerGroup.cpp, который пока
не использует четыре оригинальные таблицы задач. Host wiring в PR не входит.

## Доказательство и ограничения

Генератор tools/new_oracle.py создал отдельный набор
`tools/prepare_ped_group_task_operations_oracle.py`,
`tests/ped_group_task_operations_comparison.cpp`,
`cmake/PedGroupTaskOperations.cmake`; общие ExeOracle/OracleFixture,
маркер sa-feature, CMakeLists не меняется. Локальный configure_oracles читает
cache, поэтому новая опция сначала обнаружена через ZERO_CHECK.

1664 случая, по 128 для каждой операции. Проверяются null/отсутствующий/
повторяющийся ped, совпадение типов разных tasks, первый пустой результат,
приоритеты таблиц, null Clone, signed-int32 slots, все шесть allocator,
фильтр default по ped и по всему набору, защитные события и source type/status.
Для каждого callback сравнивается полный снимок таблиц и управляющих handles,
а также точная последовательность вызовов; после операции сравнивается весь state.

В EXE заменены только виртуальные allocation/destruction и allocator callbacks
синтетических ресурсов. Dynamic type/source getters — простые методы синтетических
объектов; алгоритмы поиска/очистки/приоритетов выполняются оригиналом. Поиск игрока,
поиск группы, getter статического allocator и dispatch 0x5FC200 не заменяются.
В последнем проверена только default-ветка для unhandled event types >=1000
(результат null); фабрики конкретных событий и nonnull возвращаемые allocator
этим oracle не проверены. Borrowed default allocators проверены на границе
виртуального вызова, их политика назначения задач не проверяется.
Trampoline SetDefaultTaskAllocator 0x4018FD и GetPedsGroup выполняются неизменно,
пропуска инструкций защиты нет. EXE и fixture остаются вне Git.

1664 случая совпали без расхождений. Пять намеренных ошибок компилировались и
были пойманы:

- Main раньше script в GetTaskMain: 28 расхождений.
- True после завершения secondary/default: 26 расхождений.
- Удаление старого script-task до Clone/записи нового: 313 расхождений.
- Очистка всех default-пар вместо фильтра ped: 19472 расхождения.
- Проверка sourceTypeStatus без маски 7: 16 расхождений.

Исходник восстановлен: 1664 случая, 0 расхождений. Полная headless Release-сборка,
включая sa_core_dll_interface_check, прошла за 338,99 с. Весь ctest: 395 всего,
387 прошли, 0 ошибок, 8 пропущены, 127,65 с. Пропуски из-за отсутствующего
converted content: timecycle, plane, stencil_shadows, stats, fx, occlusion,
vehicle_fx, weapon_fx. Unreal, игровой результат, визуализация и
производительность не проверялись.
